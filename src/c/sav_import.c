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

static bool resolve_quest(const SoaPakMapping *pak, const char *key, bool want_adventure,
                          uint32_t *name_str_id) {
    if (!pak || !*key ||
        !table_ok(pak, pak->hdr.quests_off, pak->hdr.quests_count, sizeof(SoaPakQuestEntry))) return false;
    const uint8_t *table = pak->base + pak->hdr.quests_off;
    uint32_t preferred_flag = want_adventure ? 1u : 0u;
    int64_t index;
    SoaPakQuestEntry quest;
    if (number(key, 0, (int64_t)pak->hdr.quests_count - 1, &index)) {
        memcpy(&quest, table + (size_t)index * sizeof quest, sizeof quest);
        if ((quest.flags & 1u) != preferred_flag) return false;
        *name_str_id = quest.name_str_id;
        return true;
    }
    size_t key_len = strlen(key);
    for (uint32_t i = 0; i < pak->hdr.quests_count; ++i) {
        memcpy(&quest, table + (size_t)i * sizeof quest, sizeof quest);
        if ((quest.flags & 1u) != preferred_flag) continue;
        uint32_t len;
        const char *name = soa_pak_string_ptr(pak, quest.name_str_id, SOA_LANG_EN, &len);
        if (name && len == key_len && !strncasecmp(key, name, len)) {
            *name_str_id = quest.name_str_id;
            return true;
        }
    }
    return false;
}

static bool add_quest(SoaImportedSav *sav, const SoaPakMapping *pak, const char *key) {
    uint32_t id;
    if (!resolve_quest(pak, key, false, &id) || id == 0) return false;
    for (uint32_t i = 0; i < sav->quest_count; ++i)
        if (sav->quest_ids[i] == id) return true;
    if (sav->quest_count >= 32u) return false;
    sav->quest_ids[sav->quest_count++] = id;
    return true;
}

static bool add_adventure(SoaImportedSav *sav, const SoaPakMapping *pak, const char *key) {
    uint32_t id;
    if (!resolve_quest(pak, key, true, &id) || id == 0) return false;
    for (uint32_t i = 0; i < sav->adventure_count; ++i)
        if (sav->adventure_ids[i] == id) return true;
    if (sav->adventure_count >= 64u) return false;
    sav->adventure_ids[sav->adventure_count++] = id;
    return true;
}

static bool matches(const char *value, const char *const *choices) {
    for (; *choices; ++choices)
        if (!strcasecmp(value, *choices)) return true;
    return false;
}

#define MATCHES(value, ...) matches(value, (const char *const[]){__VA_ARGS__, NULL})

static bool boolean(const char *value, uint8_t *out) {
    if (MATCHES(value, "1", "true", "yes")) *out = 1;
    else if (MATCHES(value, "0", "false", "no", "none")) *out = 0;
    else return false;
    return true;
}

static bool door_mask(const char *value, uint64_t *out) {
    if (*value == '+') ++value;
    if (*value < '0' || *value > '9') return false;
    char *end;
    errno = 0;
    unsigned long long mask = strtoull(value, &end, !strncasecmp(value, "0x", 2) ? 16 : 10);
    if (errno || *end) return false;
    *out = mask;
    return true;
}

static char *map_basename(char *value) {
    char *base = value;
    for (char *p = value; *p; ++p)
        if (*p == '/' || *p == '\\') base = p + 1;
    size_t len = strlen(base);
    if (len >= 4 && !strcasecmp(base + len - 4, ".lvl")) base[len - 4] = '\0';
    return base;
}

static const char *container_suffix(const char *key) {
    if (!strncasecmp(key, "container", 9)) return key + 9;
    if (!strncasecmp(key, "chest", 5)) return key + 5;
    return NULL;
}

static bool index_number(const char *key, int64_t max, int64_t *out) {
    return *key >= '0' && *key <= '9' && number(key, 0, max, out);
}

static SoaImportedContainer *add_container(SoaImportedContainer *staged, uint32_t *count,
                                           uint32_t capacity, uint16_t index) {
    if (*count >= capacity) return NULL;
    SoaImportedContainer *container = &staged[(*count)++];
    *container = (SoaImportedContainer){
        .map_idx = UINT32_MAX, .spawn_ordinal = UINT16_MAX, .container_idx = index,
        .opened = 2u,
    };
    return container;
}

static void merge_container_details(SoaImportedContainer *container, const SoaImportedContainer *source) {
    if (source->spawn_ordinal != UINT16_MAX) container->spawn_ordinal = source->spawn_ordinal;
    if (source->has_pos) {
        container->x = source->x;
        container->y = source->y;
        container->has_pos = source->has_pos;
    }
    if (source->has_items) {
        memcpy(container->item_ids, source->item_ids, sizeof container->item_ids);
        container->item_count = source->item_count;
        container->has_items = source->has_items;
    }
}

static bool matching_container(const SoaImportedContainer *a, const SoaImportedContainer *b) {
    return a->container_idx != UINT16_MAX && a->container_idx == b->container_idx &&
        (!a->has_pos || !b->has_pos || (a->x == b->x && a->y == b->y)) &&
        (a->spawn_ordinal == UINT16_MAX || b->spawn_ordinal == UINT16_MAX ||
         a->spawn_ordinal == b->spawn_ordinal);
}

static bool commit_pending_container(SoaImportedContainer *staged, bool *staged_explicit,
                                     uint32_t *count, uint32_t capacity,
                                     const SoaImportedContainer *pending, bool pending_explicit_opened) {
    if (*count >= capacity) return false;
    staged[*count] = *pending;
    staged_explicit[(*count)++] = pending_explicit_opened;
    return true;
}

static bool parse_party(SoaImportedSav *sav, const char *key, const char *val,
                        bool in_party, bool *have_x, bool *have_y) {
    int64_t n;
    if (MATCHES(key, "PartyJoined", "InParty", "Joined", "Active")) {
        if (!boolean(val, &sav->party_joined)) return false;
        sav->has_party_joined = 1;
    } else if (MATCHES(key, "Party", "Companion", "Companions", "Member")) {
        if (!*val) return false;
        sav->has_party_joined = 1;
        sav->party_joined = !MATCHES(val, "none", "0", "false", "no");
    } else if (MATCHES(key, "MaxParty", "MaxPartySize")) {
        if (!number(val, 1, 4, &n)) return false;
        sav->max_party_size = (uint8_t)n;
    } else if (MATCHES(key, "Doctrine", "CompanionDoctrine")) {
        if (!number(val, 0, 3, &n)) {
            if (!strcasecmp(val, "hold")) n = 0;
            else if (!strcasecmp(val, "follow")) n = 1;
            else if (!strcasecmp(val, "aggressive")) n = 2;
            else if (MATCHES(val, "cast", "heal")) n = 3;
            else return false;
        }
        sav->doctrine = (uint8_t)n;
        sav->has_doctrine = 1;
    } else if (!strcasecmp(key, "StealthSync")) {
        if (!boolean(val, &sav->stealth_sync)) return false;
        sav->has_stealth_sync = 1;
    } else if (MATCHES(key, "CompanionHP", "CompanionHitPoints") ||
               (in_party && MATCHES(key, "HP", "HitPoints"))) {
        if (!number(val, 0, INT32_MAX, &n)) return false;
        sav->companion_hp = (int32_t)n;
    } else if (MATCHES(key, "CompanionMaxHP", "CompanionMaxHitPoints") ||
               (in_party && MATCHES(key, "MaxHP", "MaxHitPoints"))) {
        if (!number(val, 0, INT32_MAX, &n)) return false;
        sav->companion_max_hp = (int32_t)n;
    } else if (MATCHES(key, "CompanionX", "CompanionPosX") ||
               (in_party && MATCHES(key, "X", "PosX"))) {
        if (!number(val, INT32_MIN, INT32_MAX, &n)) return false;
        *have_x = true;
        sav->companion_x = (int32_t)n;
    } else if (MATCHES(key, "CompanionY", "CompanionPosY") ||
               (in_party && MATCHES(key, "Y", "PosY"))) {
        if (!number(val, INT32_MIN, INT32_MAX, &n)) return false;
        *have_y = true;
        sav->companion_y = (int32_t)n;
    } else return false;
    return true;
}

static bool parse_map_state(SoaImportedSav *sav, const char *key, char *val, bool in_map) {
    int64_t n;
    if (MATCHES(key, "DoorOpenMask", "DoorMask")) {
        if (!door_mask(val, &sav->door_open_mask)) return false;
        sav->has_door_mask = 1;
    } else if (MATCHES(key, "OpenDoors", "DoorsOpen")) {
        if (!strncasecmp(val, "0x", 2)) {
            if (!door_mask(val, &sav->door_open_mask)) return false;
        } else {
            uint64_t mask = 0;
            char *save = NULL;
            for (char *part = strtok_r(val, ",;|\t", &save); part; part = strtok_r(NULL, ",;|\t", &save)) {
                part = trim(part);
                if (!*part) continue;
                if (!index_number(part, 63, &n)) return false;
                mask |= UINT64_C(1) << n;
            }
            sav->door_open_mask |= mask;
        }
        sav->has_door_mask = 1;
    } else if (MATCHES(key, "FogRevealed", "MapRevealed")) {
        if (!boolean(val, &sav->fog_reveal_all)) return false;
    } else if (!strcasecmp(key, "CombatMode")) {
        if (!boolean(val, &sav->combat_mode)) return false;
        sav->has_combat_mode = 1;
    } else if (!strcasecmp(key, "DeathScreen")) {
        if (!number(val, 0, 4, &n)) {
            if (!strcasecmp(val, "FallofAvalon")) n = 0;
            else if (strlen(val) == 8 && !strncasecmp(val, "ch", 2) &&
                     val[2] >= '3' && val[2] <= '6' && !strcasecmp(val + 3, "death"))
                n = val[2] - '2';
            else return false;
        }
        sav->death_screen_id = (uint8_t)n;
        sav->has_death_screen = 1;
    } else if (MATCHES(key, "ActiveSpell", "CurrentSpell")) {
        if (!number(val, 1, 30, &n)) return false;
        sav->active_spell = (uint8_t)n;
        sav->has_active_spell = 1;
    } else if (in_map && index_number(!strncasecmp(key, "Door", 4) ? key + 4 : key, 63, &n)) {
        uint8_t open = 0;
        if (!strcasecmp(val, "open")) open = 1;
        else if (!strcasecmp(val, "closed")) open = 0;
        else if (!boolean(val, &open)) return false;
        if (open) sav->door_open_mask |= UINT64_C(1) << n;
        else sav->door_open_mask &= ~(UINT64_C(1) << n);
        sav->has_door_mask = 1;
    } else return false;
    return true;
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

static void add_list(char *value, const char *delimiters, const SoaPakMapping *pak, int kind,
                     uint16_t *ids, uint32_t *count, uint32_t cap) {
    char *save = NULL;
    for (char *part = strtok_r(value, delimiters, &save); part; part = strtok_r(NULL, delimiters, &save)) {
        uint32_t id;
        part = trim(part);
        if (*count < cap && resolve(pak, part, kind, &id) && id <= UINT16_MAX) ids[(*count)++] = (uint16_t)id;
    }
}

static bool container_items(SoaImportedContainer *container, const SoaPakMapping *pak, char *value) {
    value = trim(value);
    if (!*value) {
        container->has_items = 1;
        container->item_count = 0;
        return true;
    }
    container->item_count = 0;
    char *save = NULL;
    for (char *part = strtok_r(value, ",;|\t", &save); part; part = strtok_r(NULL, ",;|\t", &save)) {
        uint32_t id;
        part = trim(part);
        if (!*part) continue;
        if (resolve(pak, part, 2, &id) && id <= UINT16_MAX) {
            if (container->item_count >= 24u) return false;
            container->item_ids[container->item_count++] = (uint16_t)id;
        } else {
            return false;
        }
    }
    container->has_items = 1;
    return true;
}

static bool parse_containers(SoaImportedContainer *staged, bool *staged_explicit,
                             uint32_t *count, uint32_t capacity,
                             const SoaPakMapping *pak, const char *key, char *val, const char **err_out) {
    int64_t n;
    if (MATCHES(key, "OpenedContainers", "Opened")) {
        char *save = NULL;
        for (char *part = strtok_r(val, ",;", &save); part; part = strtok_r(NULL, ",;", &save)) {
            if (!index_number(trim(part), 63, &n)) continue;
            SoaImportedContainer *container = add_container(staged, count, capacity, (uint16_t)n);
            if (!container) {
                *err_out = "Too many containers in .sav file";
                return false;
            }
            container->opened = 3u;
        }
        return true;
    }

    const char *suffix = container_suffix(key);
    if (!suffix || !index_number(suffix, 63, &n)) return true;
    char *items = strpbrk(val, ":|");
    if (items) *items++ = '\0';
    uint8_t opened;
    val = trim(val);
    if (!strcasecmp(val, "open")) opened = 1;
    else if (!boolean(val, &opened)) return true;
    SoaImportedContainer *container = add_container(staged, count, capacity, (uint16_t)n);
    if (!container) {
        *err_out = "Too many containers in .sav file";
        return false;
    }
    container->opened = opened;
    staged_explicit[container - staged] = true;
    if (items && !container_items(container, pak, trim(items))) {
        *err_out = "Invalid or too many container items in .sav file";
        return false;
    }
    return true;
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
    result.companion_hp = result.companion_max_hp = -1;
    for (size_t i = 0; i < 16; ++i) {
        result.containers[i].map_idx = UINT32_MAX;
        result.containers[i].spawn_ordinal = UINT16_MAX;
        result.containers[i].container_idx = UINT16_MAX;
        result.containers[i].opened = 2u;
    }
    for (size_t i = 0; i < 8; ++i) result.base_stats[i] = -1;
    for (size_t i = 0; i < 17; ++i) result.equip_ids[i] = UINT16_MAX;
    static const char *const stats[] = {"Strength", "Coordination", "Constitution", "Mysticism", "Combat", "Stealth", "Perception", "Charm"};
    static const char *const slots[] = {"Chest1", "Chest2", "Chest3", "Misc1", "Misc2", "Misc3", "Leg1", "Leg2", "Boot", "Arm", "Belt", "Gauntlet", "Outer", "Head", "Helmet", "Weapon", "Shield"};
    bool recognized = false, have_x = false, have_y = false;
    bool companion_x = false, companion_y = false, container_x = false, container_y = false;
    SoaImportedContainer staged[64];
    bool staged_explicit[64] = {0};
    uint32_t staged_count = 0;
    SoaImportedContainer pending_container;
    bool has_pending_container = false;
    bool pending_has_fields = false;
    bool pending_explicit_opened = false;
    enum SavSection {
        SEC_GLOBAL, SEC_HERO, SEC_INVENTORY, SEC_EQUIP, SEC_TITLES,
        SEC_PARTY, SEC_QUESTS, SEC_ADVENTURES, SEC_MAP, SEC_CONTAINERS, SEC_CONTAINER_ONE, SEC_IGNORE
    } sec = SEC_GLOBAL;
    char *save = NULL;
    for (char *line = strtok_r(scratch, "\n", &save); line; line = strtok_r(NULL, "\n", &save)) {
        line = trim(line); if (!*line || *line == ';' || *line == '#') continue;
        if (*line == '[') {
            if (has_pending_container && pending_has_fields &&
                !commit_pending_container(staged, staged_explicit, &staged_count, 64u,
                                          &pending_container, pending_explicit_opened)) {
                error = "Too many containers in .sav file"; goto fail;
            }
            has_pending_container = false;
            pending_has_fields = false;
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
                else if (MATCHES(section, "party", "companion", "companions", "party1", "companion1")) sec = SEC_PARTY;
                else if (MATCHES(section, "quests", "quest")) sec = SEC_QUESTS;
                else if (MATCHES(section, "journal", "adventures", "adventure")) sec = SEC_ADVENTURES;
                else if (MATCHES(section, "map", "world", "level", "doors")) sec = SEC_MAP;
                else if (MATCHES(section, "containers", "chests")) sec = SEC_CONTAINERS;
                else {
                    const char *suffix = container_suffix(section);
                    int64_t index;
                    bool numbered = suffix && index_number(suffix, 99, &index);
                    if (numbered || !strcmp(section, "container") || (suffix && *suffix == ':')) {
                        sec = SEC_CONTAINER_ONE;
                        pending_container = (SoaImportedContainer){
                            .map_idx = UINT32_MAX,
                            .spawn_ordinal = UINT16_MAX,
                            .container_idx = numbered ? (uint16_t)index : UINT16_MAX,
                            .opened = 2u,
                        };
                        has_pending_container = true;
                        pending_explicit_opened = false;
                        container_x = container_y = false;
                    }
                }
            }
            continue;
        }
        if (sec == SEC_IGNORE) continue;
        char *eq = strchr(line, '='); if (!eq) continue;
        *eq++ = '\0'; char *key = trim(line), *val = trim(eq); int64_t n;
        bool hero_section = sec == SEC_GLOBAL || sec == SEC_HERO;
        if (sec == SEC_CONTAINER_ONE) {
            if (MATCHES(key, "Map", "MapName")) {
                uint32_t map_idx;
                if (!resolve(pak, map_basename(val), 0, &map_idx)) {
                    error = "Unknown container map in .sav file"; goto fail;
                }
                pending_container.map_idx = map_idx;
            } else if (MATCHES(key, "SpawnOrdinal", "Ordinal")) {
                if (!number(val, 0, UINT16_MAX - 1, &n)) continue;
                pending_container.spawn_ordinal = (uint16_t)n;
            } else if (MATCHES(key, "Index", "ContainerIndex", "Id")) {
                if (!number(val, 0, 63, &n)) continue;
                pending_container.container_idx = (uint16_t)n;
            } else if (MATCHES(key, "X", "PosX")) {
                if (!number(val, INT32_MIN, INT32_MAX, &n)) continue;
                pending_container.x = (int32_t)n;
                container_x = true;
            } else if (MATCHES(key, "Y", "PosY")) {
                if (!number(val, INT32_MIN, INT32_MAX, &n)) continue;
                pending_container.y = (int32_t)n;
                container_y = true;
            } else if (MATCHES(key, "Opened", "Open")) {
                if (!boolean(val, &pending_container.opened)) continue;
                pending_explicit_opened = true;
            } else if (MATCHES(key, "Items", "Inventory", "Inventory.ListOfItems", "Contents")) {
                if (!container_items(&pending_container, pak, val)) {
                    error = "Invalid or too many container items in .sav file"; goto fail;
                }
            } else continue;
            pending_container.has_pos = container_x && container_y;
            pending_has_fields = true;
            recognized = true;
        } else if (sec == SEC_CONTAINERS) {
            uint32_t previous = staged_count;
            if (!parse_containers(staged, staged_explicit, &staged_count, 64u,
                                  pak, key, val, &error)) goto fail;
            recognized |= staged_count > previous;
        } else if ((hero_section || sec == SEC_PARTY) &&
                   parse_party(&result, key, val, sec == SEC_PARTY, &companion_x, &companion_y)) {
            recognized = true;
        } else if ((hero_section || sec == SEC_QUESTS) &&
                   MATCHES(key, "Quests", "ActiveQuests", "Quest", "AddQuest")) {
            char *list = NULL;
            for (char *part = strtok_r(val, ",;|\t", &list); part; part = strtok_r(NULL, ",;|\t", &list)) {
                part = trim(part);
                if (*part && !add_quest(&result, pak, part)) {
                    error = "Unknown quest in .sav file"; goto fail;
                }
            }
            recognized = true;
        } else if (sec == SEC_QUESTS && MATCHES(val, "1", "true", "active")) {
            if (!add_quest(&result, pak, key)) {
                error = "Unknown quest in .sav file"; goto fail;
            }
            recognized = true;
        } else if ((hero_section || sec == SEC_ADVENTURES) &&
                   MATCHES(key, "Journal", "Adventures", "Adventure")) {
            char *list = NULL;
            for (char *part = strtok_r(val, ",;|\t", &list); part; part = strtok_r(NULL, ",;|\t", &list)) {
                part = trim(part);
                if (*part && !add_adventure(&result, pak, part)) {
                    error = "Unknown journal entry in .sav file"; goto fail;
                }
            }
            recognized = true;
        } else if (sec == SEC_ADVENTURES && MATCHES(val, "1", "true", "active")) {
            if (!add_adventure(&result, pak, key)) {
                error = "Unknown journal entry in .sav file"; goto fail;
            }
            recognized = true;
        } else if ((hero_section || sec == SEC_MAP) && parse_map_state(&result, key, val, sec == SEC_MAP)) {
            recognized = true;
        } else if (hero_section && (!strcasecmp(key,"CharacterName") || !strcasecmp(key,"Name") || !strcasecmp(key,"PlayerName") || !strcasecmp(key,"HeroName"))) {
            recognized = true; copy_hero_name(result.hero_name, sizeof result.hero_name, val);
        } else if ((hero_section || sec == SEC_MAP) && MATCHES(key, "MapName", "CurrentMap", "Map", "Level")) {
            recognized = true; char *base = map_basename(val);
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
            recognized = true; add_list(val, ",;|\t", pak, 1, result.title_ids, &result.title_count, 128);
        } else if (((sec == SEC_GLOBAL || sec == SEC_HERO || sec == SEC_INVENTORY) && (!strcasecmp(key,"Inventory") || !strcasecmp(key,"Inventory.ListOfItems") || !strcasecmp(key,"Items"))) ||
                   ((sec == SEC_GLOBAL || sec == SEC_HERO || sec == SEC_EQUIP) && !strcasecmp(key,"Equipped"))) {
            recognized = true; add_list(val, ",;|\t", pak, 2, result.item_ids, &result.item_count, 64);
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
    if (has_pending_container && pending_has_fields &&
        !commit_pending_container(staged, staged_explicit, &staged_count, 64u,
                                  &pending_container, pending_explicit_opened)) {
        error = "Too many containers in .sav file"; goto fail;
    }
    bool merged_explicit[16] = {0};
    for (uint32_t i = 0; i < staged_count; ++i) {
        if (staged[i].map_idx == result.map_idx) staged[i].map_idx = UINT32_MAX;
    }
    for (uint32_t i = 0; i < staged_count; ++i) {
        const SoaImportedContainer *src = &staged[i];
        uint32_t k = 0;
        for (; k < result.container_count; ++k) {
            const SoaImportedContainer *dst = &result.containers[k];
            if (dst->map_idx == src->map_idx && matching_container(dst, src)) break;
        }
        if (k == result.container_count) {
            if (result.container_count >= 16u) {
                error = "Too many containers in .sav file"; goto fail;
            }
            result.containers[result.container_count] = *src;
            merged_explicit[result.container_count++] = staged_explicit[i];
        } else {
            SoaImportedContainer *dst = &result.containers[k];
            merge_container_details(dst, src);
            if (staged_explicit[i] && src->opened <= 1u) {
                dst->opened = src->opened;
                merged_explicit[k] = true;
            } else if (!staged_explicit[i] && !merged_explicit[k] && src->opened != 2u) {
                dst->opened = src->opened;
            }
        }
    }
    if (!recognized) { error = "no recognized save keys"; goto fail; }
    if (result.map_name[0] != '\0' && result.map_idx == UINT32_MAX) {
        error = "Unknown map in .sav file"; goto fail;
    }
    result.has_pos = have_x && have_y;
    result.has_companion_pos = companion_x && companion_y;
    *out = result; return true;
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
