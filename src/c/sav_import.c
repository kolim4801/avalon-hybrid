#include "sav_import.h"

#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

#define SAV_LIMIT (4u * 1024u * 1024u)
static char scratch[SAV_LIMIT + 1u];

static char *trim(char *s) {
    while (isspace((unsigned char)*s)) ++s;
    char *end = s + strlen(s);
    while (end > s && isspace((unsigned char)end[-1])) --end;
    *end = '\0';
    if (end - s >= 2 && ((*s == '"' && end[-1] == '"') || (*s == '\'' && end[-1] == '\''))) {
        *--end = '\0'; ++s;
    }
    return s;
}

static uint64_t hash_key(const char *s) {
    uint64_t h = UINT64_C(14695981039346656037);
    while (*s) {
        unsigned char c = (unsigned char)*s++;
        if (c >= 'A' && c <= 'Z') c = (unsigned char)(c + ('a' - 'A'));
        h = (h ^ c) * UINT64_C(1099511628211);
    }
    return h;
}

static bool table_ok(const SoaPakMapping *p, uint64_t off, uint32_t count, size_t width) {
    return p && p->base && off <= p->size && count <= (p->size - (size_t)off) / width;
}

static bool resolve(const SoaPakMapping *p, const char *key, int kind, uint32_t *id) {
    if (!p || !*key) return false;
    uint64_t off = kind == 0 ? p->hdr.maps_off : kind == 1 ? p->hdr.titles_off : p->hdr.items_off;
    uint32_t n = kind == 0 ? p->hdr.maps_count : kind == 1 ? p->hdr.titles_count : p->hdr.items_count;
    size_t width = kind == 0 ? sizeof(SoaPakMapCluster) : kind == 1 ? sizeof(SoaTitleRecord) : sizeof(SoaItemRecord);
    if (!table_ok(p, off, n, width)) return false;
    uint64_t hash = hash_key(key);
    for (uint32_t i = 0; i < n; ++i) {
        const uint8_t *ptr = p->base + (size_t)off + (size_t)i * width;
        if (kind == 0) {
            SoaPakMapCluster rec; memcpy(&rec, ptr, sizeof rec);
            if (rec.key_hash == hash) { *id = i; return true; }
        } else if (kind == 1) {
            SoaTitleRecord rec; memcpy(&rec, ptr, sizeof rec);
            if (rec.key_hash == hash) { *id = rec.title_id; return true; }
        } else {
            SoaItemRecord rec; memcpy(&rec, ptr, sizeof rec);
            if (rec.key_hash == hash) { *id = rec.item_id; return true; }
        }
    }
    return false;
}

static bool number(const char *s, int64_t lo, int64_t hi, int64_t *v) {
    char *end; errno = 0;
    long long n = strtoll(s, &end, 10);
    while (isspace((unsigned char)*end)) ++end;
    if (errno || end == s || *end || n < lo || n > hi) return false;
    *v = n; return true;
}

static void copy_text(char *dst, size_t cap, const char *src) {
    size_t n = strlen(src); if (n >= cap) n = cap - 1;
    memcpy(dst, src, n); dst[n] = '\0';
}

static size_t utf8_char_len(const unsigned char *s) {
    unsigned c = s[0];
    if (c < 0x80) return 1;
    if (c < 0xC2 || c > 0xF4 || !s[1] || (s[1] & 0xC0) != 0x80) return 0;
    if (c < 0xE0) return 2;
    if ((c == 0xE0 && s[1] < 0xA0) || (c == 0xED && s[1] >= 0xA0) ||
        !s[2] || (s[2] & 0xC0) != 0x80) return 0;
    if (c < 0xF0) return 3;
    if ((c == 0xF0 && s[1] < 0x90) || (c == 0xF4 && s[1] >= 0x90) ||
        !s[3] || (s[3] & 0xC0) != 0x80) return 0;
    return 4;
}

static void copy_hero_name(char *dst, size_t cap, const char *src) {
    static const uint16_t cp1252[32] = {
        0x20AC, 0x0081, 0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021,
        0x02C6, 0x2030, 0x0160, 0x2039, 0x0152, 0x008D, 0x017D, 0x008F,
        0x0090, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014,
        0x02DC, 0x2122, 0x0161, 0x203A, 0x0153, 0x009D, 0x017E, 0x0178
    };
    const unsigned char *s = (const unsigned char *)src;
    bool valid = true;
    for (const unsigned char *p = s; *p;) {
        size_t n = utf8_char_len(p);
        if (!n) { valid = false; break; }
        p += n;
    }
    size_t used = 0;
    while (*s) {
        if (valid) {
            size_t n = utf8_char_len(s);
            if (n >= cap - used) break;
            memcpy(dst + used, s, n); used += n; s += n;
        } else {
            unsigned c = *s++;
            if (c >= 0x80 && c < 0xA0) c = cp1252[c - 0x80];
            size_t n = c < 0x80 ? 1 : c < 0x800 ? 2 : 3;
            if (n >= cap - used) break;
            if (n == 1) dst[used++] = (char)c;
            else {
                if (n == 3) dst[used++] = (char)(0xE0 | (c >> 12));
                dst[used++] = (char)((n == 2 ? 0xC0 : 0x80) | ((c >> 6) & (n == 2 ? 0x1F : 0x3F)));
                dst[used++] = (char)(0x80 | (c & 0x3F));
            }
        }
    }
    dst[used] = '\0';
}

static void add_list(char *value, const SoaPakMapping *pak, int kind, uint16_t *ids, uint32_t *count, uint32_t cap) {
    char *save = NULL;
    for (char *part = strtok_r(value, ",;|\t", &save); part; part = strtok_r(NULL, ",;|\t", &save)) {
        uint32_t id;
        part = trim(part);
        if (*count < cap && resolve(pak, part, kind, &id) && id <= UINT16_MAX) ids[(*count)++] = (uint16_t)id;
    }
}

bool soa_import_parse_win32_sav(const char *sav_path, const SoaPakMapping *pak, SoaImportedSav *out, char *err_buf, size_t err_cap) {
    const char *error = "invalid argument";
    if (err_buf && err_cap) err_buf[0] = '\0';
    if (!sav_path || !out) goto fail;
    int fd = open(sav_path, O_RDONLY | O_NOFOLLOW | O_NONBLOCK);
    if (fd < 0) { error = "cannot open save"; goto fail; }
    struct stat st;
    if (fstat(fd, &st) || !S_ISREG(st.st_mode) || st.st_size <= 0 || (uintmax_t)st.st_size > SAV_LIMIT) {
        close(fd); error = "invalid save file size or type"; goto fail;
    }
    size_t len = (size_t)st.st_size, used = 0;
    while (used < len) {
        ssize_t n = read(fd, scratch + used, len - used);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) { close(fd); error = "cannot read save"; goto fail; }
        used += (size_t)n;
    }
    close(fd); scratch[len] = '\0';
    if (memchr(scratch, '\0', len)) { error = "save contains NUL bytes"; goto fail; }
    SoaImportedSav result = {0}; result.magic = 0x53415631u; result.map_idx = UINT32_MAX;
    result.hp = result.max_hp = result.mana = result.max_mana = -1;
    for (size_t i = 0; i < 8; ++i) result.base_stats[i] = -1;
    for (size_t i = 0; i < 17; ++i) result.equip_ids[i] = UINT16_MAX;
    static const char *const stats[] = {"Strength", "Coordination", "Constitution", "Mysticism", "Combat", "Stealth", "Perception", "Charm"};
    static const char *const slots[] = {"Chest1", "Chest2", "Chest3", "Misc1", "Misc2", "Misc3", "Leg1", "Leg2", "Boot", "Arm", "Belt", "Gauntlet", "Outer", "Head", "Helmet", "Weapon", "Shield"};
    bool recognized = false, have_x = false, have_y = false;
    enum SavSection { SEC_GLOBAL, SEC_HERO, SEC_INVENTORY, SEC_EQUIP, SEC_TITLES, SEC_IGNORE } sec = SEC_GLOBAL;
    char *save = NULL;
    for (char *line = strtok_r(scratch, "\n", &save); line; line = strtok_r(NULL, "\n", &save)) {
        line = trim(line); if (!*line || *line == ';' || *line == '#') continue;
        if (*line == '[') {
            char *end = strchr(line + 1, ']');
            sec = SEC_IGNORE;
            if (end) {
                *end = '\0'; char *section = trim(line + 1);
                for (char *p = section; *p; ++p) *p = (char)tolower((unsigned char)*p);
                if (!strcmp(section, "player") || !strcmp(section, "hero") ||
                    !strcmp(section, "character") || !strcmp(section, "stats") ||
                    !strcmp(section, "save") || !strcmp(section, "game") ||
                    !strcmp(section, "general")) sec = SEC_HERO;
                else if (!strcmp(section, "inventory") || !strcmp(section, "items") || !strcmp(section, "backpack")) sec = SEC_INVENTORY;
                else if (!strcmp(section, "equipped") || !strcmp(section, "equipment") || !strcmp(section, "gear")) sec = SEC_EQUIP;
                else if (!strcmp(section, "titles") || !strcmp(section, "title")) sec = SEC_TITLES;
            }
            continue;
        }
        if (sec == SEC_IGNORE) continue;
        char *eq = strchr(line, '='); if (!eq) continue;
        *eq++ = '\0'; char *key = trim(line), *val = trim(eq); int64_t n;
        if ((sec == SEC_GLOBAL || sec == SEC_HERO) && (!strcasecmp(key,"CharacterName") || !strcasecmp(key,"Name") || !strcasecmp(key,"PlayerName") || !strcasecmp(key,"HeroName"))) {
            recognized = true; copy_hero_name(result.hero_name, sizeof result.hero_name, val);
        } else if ((sec == SEC_GLOBAL || sec == SEC_HERO) && (!strcasecmp(key,"MapName") || !strcasecmp(key,"CurrentMap") || !strcasecmp(key,"Map") || !strcasecmp(key,"Level"))) {
            recognized = true; char *base = val;
            for (char *p = val; *p; ++p) if (*p == '/' || *p == '\\') base = p + 1;
            size_t l = strlen(base); if (l >= 4 && !strcasecmp(base + l - 4, ".lvl")) base[l - 4] = '\0';
            copy_text(result.map_name, sizeof result.map_name, base);
            result.map_idx = UINT32_MAX; (void)resolve(pak, base, 0, &result.map_idx);
        } else if ((sec == SEC_GLOBAL || sec == SEC_HERO) && (!strcasecmp(key,"Chapter") || !strcasecmp(key,"CurrentChapter"))) {
            recognized = true; if (number(val, 1, 28, &n)) result.chapter_id = (uint16_t)n;
        } else if ((sec == SEC_GLOBAL || sec == SEC_HERO) && (!strcasecmp(key,"X") || !strcasecmp(key,"PosX") || !strcasecmp(key,"PlayerX"))) {
            recognized = true; have_x = number(val, 0, 65535, &n); if (have_x) result.player_x = (int32_t)n;
        } else if ((sec == SEC_GLOBAL || sec == SEC_HERO) && (!strcasecmp(key,"Y") || !strcasecmp(key,"PosY") || !strcasecmp(key,"PlayerY"))) {
            recognized = true; have_y = number(val, 0, 65535, &n); if (have_y) result.player_y = (int32_t)n;
        } else if ((sec == SEC_GLOBAL || sec == SEC_HERO) && (!strcasecmp(key,"Training") || !strcasecmp(key,"Class") || !strcasecmp(key,"HeroClass"))) {
            recognized = true; if (number(val, 0, 2, &n)) result.hero_class = (uint8_t)n;
            else if (!strcasecmp(val,"warrior") || !strcasecmp(val,"fighter") || !strcasecmp(val,"krieger")) result.hero_class = 0;
            else if (!strcasecmp(val,"rogue") || !strcasecmp(val,"scout") || !strcasecmp(val,"kundschafter")) result.hero_class = 1;
            else if (!strcasecmp(val,"mage") || !strcasecmp(val,"battlemage") || !strcasecmp(val,"kampfmagier")) result.hero_class = 2;
        } else if ((sec == SEC_GLOBAL || sec == SEC_HERO || sec == SEC_TITLES) && (!strcasecmp(key,"Titles") || !strcasecmp(key,"Title") || !strcasecmp(key,"AddTitle"))) {
            recognized = true; add_list(val, pak, 1, result.title_ids, &result.title_count, 128);
        } else if (((sec == SEC_GLOBAL || sec == SEC_HERO || sec == SEC_INVENTORY) && (!strcasecmp(key,"Inventory") || !strcasecmp(key,"Inventory.ListOfItems") || !strcasecmp(key,"Items"))) ||
                   ((sec == SEC_GLOBAL || sec == SEC_HERO || sec == SEC_EQUIP) && !strcasecmp(key,"Equipped"))) {
            recognized = true; add_list(val, pak, 2, result.item_ids, &result.item_count, 64);
        } else {
            bool matched = false;
            for (size_t i = 0; (sec == SEC_GLOBAL || sec == SEC_HERO) && i < 8; ++i) if (!strcasecmp(key, stats[i])) {
                recognized = matched = true; if (number(val, INT32_MIN, INT32_MAX, &n)) result.base_stats[i] = (int32_t)(n < 0 ? 0 : n > 250 ? 250 : n); break;
            }
            for (size_t i = 0; (sec == SEC_GLOBAL || sec == SEC_HERO || sec == SEC_EQUIP) && !matched && i < 17; ++i) if (!strcasecmp(key, slots[i])) {
                uint32_t id; recognized = matched = true;
                if (resolve(pak, val, 2, &id) && id <= UINT16_MAX) { result.equip_ids[i] = (uint16_t)id; if (result.equip_count < i + 1) result.equip_count = (uint32_t)i + 1; }
                break;
            }
            if (!matched && (sec == SEC_GLOBAL || sec == SEC_HERO)) {
                int32_t *signed_dst = NULL; uint32_t *unsigned_dst = NULL;
                if (!strcasecmp(key,"HitPoints") || !strcasecmp(key,"HP")) signed_dst = &result.hp;
                else if (!strcasecmp(key,"MaxHitPoints") || !strcasecmp(key,"MaxHP")) signed_dst = &result.max_hp;
                else if (!strcasecmp(key,"Mana") || !strcasecmp(key,"MP")) signed_dst = &result.mana;
                else if (!strcasecmp(key,"MaxMana")) signed_dst = &result.max_mana;
                else if (!strcasecmp(key,"TrainingPoints")) unsigned_dst = &result.training_pts;
                else if (!strcasecmp(key,"Crowns") || !strcasecmp(key,"Gold") || !strcasecmp(key,"Money")) unsigned_dst = &result.crowns;
                if (signed_dst) { recognized = true; if (number(val, INT32_MIN, INT32_MAX, &n)) *signed_dst = (int32_t)(n < 0 ? 0 : n); }
                if (unsigned_dst) { recognized = true; if (number(val, 0, UINT32_MAX, &n)) *unsigned_dst = (uint32_t)n; }
            }
        }
    }
    if (!recognized) { error = "no recognized save keys"; goto fail; }
    if (result.map_name[0] != '\0' && result.map_idx == UINT32_MAX) {
        error = "Unknown map in .sav file"; goto fail;
    }
    result.has_pos = (uint8_t)(have_x && have_y); *out = result; return true;
fail:
    if (err_buf && err_cap) snprintf(err_buf, err_cap, "%s", error);
    return false;
}

bool soa_import_find_first_sav(const char *dir_path, char *out_path, size_t out_cap) {
    if (!dir_path || !out_path || !out_cap) return false;
    DIR *dir = opendir(dir_path); if (!dir) return false;
    bool found = false; struct dirent *entry;
    while ((entry = readdir(dir))) {
        size_t n = strlen(entry->d_name);
        if (n < 4 || strcasecmp(entry->d_name + n - 4, ".sav")) continue;
        int len = snprintf(out_path, out_cap, "%s/%s", dir_path, entry->d_name);
        if (len < 0 || (size_t)len >= out_cap) continue;
        struct stat st;
        if (!fstatat(dirfd(dir), entry->d_name, &st, AT_SYMLINK_NOFOLLOW) && S_ISREG(st.st_mode)) { found = true; break; }
    }
    closedir(dir); if (!found) out_path[0] = '\0'; return found;
}
