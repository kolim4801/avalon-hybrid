#include "ui_panels.h"
#include "sav_import.h"
#include "bmp_font.h"
#include "lvl_render.h"
#include "platform_sdl.h"
#include "../abi/soa_abi.h"
#include "../abi/soa_core_api.h"
#include <stdalign.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

enum { SOA_MAX_CNV_CHOICES = 6 };

enum { SAVE_MAGIC = 0x31564153u, SAVE_MAGIC_V2 = 0x32564153u, VAULT_MAGIC = 0x314C5653u };

static alignas(16) uint8_t g_legacy_seed[32768];
static char g_legacy_seed_dir[256];
static bool g_legacy_seed_known;
static bool g_legacy_seed_present;
static const SoaPakMapping *g_ui_pak;

static int32_t menu_ox(const SoaUiState *ui) {
    return ui->fb_w >= 800 ? (ui->fb_w - 800) / 2 : 0;
}

typedef struct {
    bool hud_vis;
    int32_t vp_w, vp_h, sb_x, bb_x, world_w, world_h;
} UiLayout;

static UiLayout in_game_layout(int32_t w, int32_t h) {
    bool hud = w >= 800 && h >= 600;
    return (UiLayout){hud, hud ? w - 117 : w, hud ? 486 : h,
                      hud ? w - 117 : w, hud ? w - 800 : 0,
                      hud ? w - 97 : w, hud ? 511 : h};
}

static int32_t ui_clamp_i32(int64_t value) {
    return value < INT32_MIN ? INT32_MIN : value > INT32_MAX ? INT32_MAX : (int32_t)value;
}

static int touch_bar_btn_hit(const SoaUiState *ui, int32_t vp_w,
                             int32_t vp_h, int32_t mx, int32_t my) {
    if (ui->border_active || !ui->touch_bar_visible || ui->active_panel != SOA_PANEL_NONE ||
        ui->fb_w < 640 || ui->fb_h < 480) return -1;
    int32_t x = mx - (vp_w - (7 * 56 + 6 * 6)) / 2;
    if (my < vp_h - 32 || my >= vp_h - 6 || x < 0 || x >= 7 * 62 - 6 ||
        x % 62 >= 56) return -1;
    return x / 62;
}

/* Feed button actions through the normal platform/core input path next poll. */
void soa_ui_post_action(uint32_t action) {
    SDL_Keycode key = SDLK_UNKNOWN;
    if (action == SOA_IN_PAUSE) key = SDLK_SPACE;
    else if (action == SOA_IN_COMBAT) key = SDLK_c;
    else if (action == SOA_IN_WEAPON_SWAP) key = SDLK_w;
    else if (action == SOA_IN_INTERACT) key = SDLK_e;
    else if (action == SOA_IN_CAST) key = SDLK_q;
    else if (action == SOA_IN_DOCTRINE) key = SDLK_d;
    else if (action == SOA_IN_STEALTH_SYNC) key = SDLK_s;
    else if (action == SOA_IN_LANG_TOGGLE) key = SDLK_l;
    else if (action == SOA_IN_CONFIRM) key = SDLK_RETURN;
    else if (action == SOA_IN_CHOICE_1) key = SDLK_1;
    else if (action == SOA_IN_CHOICE_2) key = SDLK_2;
    else if (action == SOA_IN_CHOICE_3) key = SDLK_3;
    else if (action == SOA_IN_CHOICE_4) key = SDLK_4;
    else if (action == SOA_IN_SKILL_1) key = SDLK_5;
    else if (action == SOA_IN_SKILL_2) key = SDLK_6;
    else if (action == SOA_IN_SKILL_3) key = SDLK_7;
    else if (action == SOA_IN_SKILL_4) key = SDLK_8;
    else if (action == SOA_IN_SAVE) key = SDLK_F5;
    else if (action == SOA_IN_ESCAPE) key = SDLK_ESCAPE;
    if (key == SDLK_UNKNOWN) return;
    SDL_Event event = {0};
    event.type = SDL_KEYDOWN;
    event.key.state = SDL_PRESSED;
    event.key.keysym.sym = key;
    event.key.keysym.scancode = SDL_GetScancodeFromKey(key);
    SDL_PushEvent(&event);
    event.type = SDL_KEYUP;
    event.key.state = SDL_RELEASED;
    SDL_PushEvent(&event);
}

static void refresh_slot_status(SoaUiState *ui);

void soa_ui_set_panel(SoaUiState *ui, SoaPanelId panel) {
    if (ui->active_panel == panel) return;
    if (ui->active_panel == SOA_PANEL_CONTAINER) soa_core_close_container();
    if (ui->active_panel == SOA_PANEL_MERCHANT) soa_core_close_merchant();
    if (ui->active_panel == SOA_PANEL_STATS || ui->active_panel == SOA_PANEL_SPELLBOOK) soa_core_close_trainer();
    if (panel == SOA_PANEL_ESCAPE) {
        refresh_slot_status(ui);
        if (!soa_core_is_paused()) {
            soa_core_set_paused(true);
            ui->escape_auto_paused = true;
        }
    } else if (panel != SOA_PANEL_DISPLAY && ui->escape_auto_paused) {
        ui->escape_auto_paused = false;
        soa_core_set_paused(false);
    }
    ui->active_panel = (uint8_t)panel;
    ui->panel_focus = 0;
    ui->panel_keyboard_focus = false;
    ui->inv_zone = ui->inv_focus = 0;
    ui->cont_zone = ui->cont_focus = 0;
    ui->held_bp_idx = -1;
    ui->mods_page = 0;
    if (panel == SOA_PANEL_JOURNAL) { ui->journal_scroll = 0; ui->journal_max_scroll = 0; ui->journal_max_valid = false; }
    if (panel == SOA_PANEL_HISTORY) ui->history_scroll = 0;
    if (panel == SOA_PANEL_CREDITS) ui->credits_page = 0;
}

static void display_row(SoaUiState *ui, int row, int step) {
    switch (row) {
        case 0: ui->disp_visual = (uint8_t)((ui->disp_visual + 4 + step) % 4); break;
        case 1: ui->disp_aspect = (uint8_t)((ui->disp_aspect + 3 + step) % 3); break;
        case 2: ui->disp_borders_43 = !ui->disp_borders_43; break;
        case 3: ui->disp_stretch = !ui->disp_stretch; break;
        case 4:
            ui->disp_fullscreen = !ui->disp_fullscreen;
            ui->fs_dirty = true;
            break;
        case 5:
            ui->disp_minimap = !ui->disp_minimap;
            ui->minimap_dirty = true;
            break;
        case 6:
            ui->disp_auto_pickup = !ui->disp_auto_pickup;
            ui->autopickup_dirty = true;
            break;
        case 7: ui->disp_touch_bar = (uint8_t)((ui->disp_touch_bar + 3 + step) % 3); break;
        case 8: case 9: {
            uint8_t *v = row == 8 ? &ui->disp_music_vol : &ui->disp_sfx_vol;
            if (*v > 100) *v = 100;
            if (step > 0) *v = (uint8_t)(*v >= 100 ? 0 : (*v + 10 > 100 ? 100 : *v + 10));
            else if (step < 0) *v = (uint8_t)(*v == 0 ? 100 : (*v < 10 ? 0 : *v - 10));
            break;
        }
        case 10: ui->disp_rumble = !ui->disp_rumble; break;
        case 11: if (step > 0) soa_ui_set_panel(ui, SOA_PANEL_NONE); return;
        default: return;
    }
    ui->disp_dirty = true;
}

/* Outline only: keep the original parchment and carved artwork visible. */
static void ui_outline(uint16_t *fb, int32_t w, int32_t h,
                       int32_t x, int32_t y, int32_t rw, int32_t rh, uint16_t color) {
    soa_fill_rect_rgb565(fb, w, h, x, y, rw, 1, color);
    soa_fill_rect_rgb565(fb, w, h, x, y + rh - 1, rw, 1, color);
    soa_fill_rect_rgb565(fb, w, h, x, y, 1, rh, color);
    soa_fill_rect_rgb565(fb, w, h, x + rw - 1, y, 1, rh, color);
}

static bool ui_hover(const SoaUiState *ui, int32_t x, int32_t y, int32_t w, int32_t h) {
    return ui->mouse_x >= x && ui->mouse_x < x + w &&
           ui->mouse_y >= y && ui->mouse_y < y + h;
}

static void draw_hud_flank(const SoaUiState *ui, const SoaPakMapping *pak, uint8_t lang,
                           uint16_t *fb, int32_t w, int32_t h, int32_t x, int32_t width,
                           bool seam_probe) {
    if (width <= 0) return;
    for (int32_t tx = x; tx < x + width; tx += 34) {
        int32_t slice_w = x + width - tx < 34 ? x + width - tx : 34;
        bool drawn = lang == 1 &&
            soa_bmp_blit_subrect(pak, "interface/german/bottombar.bmp", 180, 0, slice_w, 114,
                                 tx, 486, fb, w, h, x, 0, x + width, h, false, 0xF81F);
        if (!drawn)
            drawn = soa_bmp_blit_subrect(pak, "interface/english/bottombar.bmp", 180, 0, slice_w, 114,
                                        tx, 486, fb, w, h, x, 0, x + width, h, false, 0xF81F);
        if (!drawn) {
            soa_draw_box_border_rgb565(fb, w, h, x, 504, width, h - 504, 0x2104, 0x5288);
            break;
        }
    }
    if (width >= 100 && !seam_probe) {
        static const char *const sources_en[3] = {"Mouse", "Pad", "Touch"};
        static const char *const sources_de[3] = {"Maus", "Pad", "Touch"};
        const char *const *sources = (lang == 1) ? sources_de : sources_en;
        static const char *const aspects[3] = {"4:3", "16:10", "16:9"};
        char line[32];
        snprintf(line, sizeof(line), "%s   %s",
                 sources[ui->input_source < 3 ? ui->input_source : 0],
                 aspects[ui->disp_aspect < 3 ? ui->disp_aspect : 0]);
        soa_bmp_font_set_alpha(180);
        soa_bmp_font_draw_centered(pak, lang, SOA_BFNT_13, x + 6, x + width - 6, 518,
                                  line, 0x5288, fb, w, h, x + 6, 518, x + width - 6, h);
        soa_bmp_font_draw_centered(pak, lang, SOA_BFNT_13, x + 6, x + width - 6, 546,
                                  lang == 1 ? "F10: Anzeige   N: Karte" : "F10: Display   N: Map",
                                  0x5288, fb, w, h, x + 6, 546, x + width - 6, h);
        soa_bmp_font_set_alpha(255);
    }
}

/* Missing calligraphy assets use the built-in glyphs as transparent sepia ink. */
static int32_t parchment_fallback(const char *text, int32_t x0, int32_t x1,
                                  int32_t y, int32_t max_y, uint16_t *fb,
                                  int32_t w, int32_t h) {
    const int32_t columns = (x1 - x0) / 8;
    if (columns <= 0) return y;
    while (*text && y + 16 <= max_y) {
        const char *end = text, *space = NULL;
        int32_t n = 0;
        while (*end && *end != '\r' && *end != '\n' && n < columns) {
            if (*end == ' ') space = end;
            ++end;
            while (((uint8_t)*end & 0xC0u) == 0x80u) ++end;
            ++n;
        }
        const char *next = end;
        const char *sp = space;
        if (*end && *end != '\r' && *end != '\n' && sp && sp > text) {
            end = sp;
            next = sp;
        }
        int32_t x = x0;
        while (text < end) {
            char glyph[5] = {0};
            size_t bytes = 1;
            while (text + bytes < end && ((uint8_t)text[bytes] & 0xC0u) == 0x80u) ++bytes;
            if (bytes < sizeof(glyph)) memcpy(glyph, text, bytes);
            else glyph[0] = '?';
            uint16_t pixels[8 * 16];
            soa_sdl_draw_utf8(pixels, 8, 16, 0, 0, glyph, 0x5288, 0);
            for (int32_t gy = 0; gy < 16; ++gy) {
                for (int32_t gx = 0; gx < 8; ++gx) {
                    if (pixels[gy * 8 + gx] && x + gx >= 0 && x + gx < w &&
                        y + gy >= 0 && y + gy < h) {
                        fb[(size_t)(y + gy) * (size_t)w + (size_t)(x + gx)] = 0x5288;
                    }
                }
            }
            text += bytes;
            x += 8;
        }
        if (!next) break;
        text = next;
        while (*text == ' ') ++text;
        if (*text == '\r') { ++text; if (*text == '\n') ++text; }
        else if (*text == '\n') ++text;
        y += 16;
    }
    return y;
}

static int32_t parchment_wrapped(const SoaPakMapping *pak, uint8_t lang,
                                 SoaBmpFontKind font, int32_t x0, int32_t x1,
                                 int32_t y0, int32_t y1, const char *text,
                                 uint16_t tint, uint16_t *fb, int32_t w, int32_t h) {
    int32_t bottom = soa_bmp_font_draw_wrapped(pak, lang, font, x0, x1, y0, y1,
                                              text, tint, fb, w, h, x0, y0, x1, y1);
    return bottom ? bottom : parchment_fallback(text, x0, x1, y0, y1, fb, w, h);
}

static uint32_t fnv1a32_update(uint32_t h, const uint8_t *buf, size_t n) {
    for (size_t i = 0; i < n; ++i) {
        h ^= (uint32_t)buf[i];
        h *= 16777619u;
    }
    return h;
}

static bool write_all_fd(int fd, const void *src, size_t len) {
    const uint8_t *buf = src;
    while (len > 0) {
        ssize_t n = write(fd, buf, len);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) return false;
        buf += (size_t)n;
        len -= (size_t)n;
    }
    return true;
}

static int open_dir_locked(const char *dir, bool exclusive) {
    int fd = open(dir, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (fd < 0) return -1;
    unsigned attempts = 0;
    for (;;) {
        if (flock(fd, (exclusive ? LOCK_EX : LOCK_SH) | LOCK_NB) == 0) return fd;
        if (errno == EINTR) continue;
        if (errno != EWOULDBLOCK && errno != EAGAIN) break;
        if (++attempts >= 25) break;
        struct timespec delay = { .tv_sec = 0, .tv_nsec = 4000000 };
        while (nanosleep(&delay, &delay) < 0 && errno == EINTR) {}
    }
    int lock_errno = errno;
    (void)close(fd);
    errno = lock_errno;
    return -1;
}

static bool write_unique_synced_file(int dir_fd, const char *prefix, char *out_name, size_t out_cap,
                                     const void *h_ptr, size_t h_len, const void *b1_ptr, size_t b1_len,
                                     const void *b2_ptr, size_t b2_len) {
    static uint32_t g_tmp_seq;
    struct timespec ts = {0};
    (void)clock_gettime(CLOCK_MONOTONIC, &ts);
    char name[64];
    for (unsigned attempt = 0; attempt < 64; ++attempt) {
        uint32_t seq = ++g_tmp_seq + (uint32_t)ts.tv_sec + (uint32_t)ts.tv_nsec;
        int n = snprintf(name, sizeof(name), ".%.24s.%lu.%u.tmp", prefix,
                         (unsigned long)getpid(), seq);
        if (n < 0 || (size_t)n >= sizeof(name) || (size_t)n >= out_cap) return false;
        int fd = openat(dir_fd, name, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
        if (fd < 0) {
            if (errno == EEXIST) continue;
            return false;
        }
        bool ok = write_all_fd(fd, h_ptr, h_len) && write_all_fd(fd, b1_ptr, b1_len) &&
                  (!b2_ptr || b2_len == 0 || write_all_fd(fd, b2_ptr, b2_len)) &&
                  fsync(fd) == 0;
        if (close(fd) != 0) ok = false;
        if (!ok) {
            (void)unlinkat(dir_fd, name, 0);
            return false;
        }
        memcpy(out_name, name, (size_t)n + 1);
        return true;
    }
    return false;
}

static bool write_verified_blob2_at_ex(int dir_fd, const char *base, uint32_t magic,
                                       const void *b1, uint32_t len1, const void *b2, uint32_t len2,
                                       bool *out_renamed) {
    *out_renamed = false;
    if (len1 > UINT32_MAX - len2 || (!b1 && len1) || (!b2 && len2)) return false;
    uint32_t fnv = fnv1a32_update(2166136261u, b1, len1);
    fnv = fnv1a32_update(fnv, b2, len2);
    const uint32_t hdr[3] = {magic, len1 + len2, fnv};
    char tmp_name[64];
    if (!write_unique_synced_file(dir_fd, base, tmp_name, sizeof(tmp_name),
                                  hdr, sizeof(hdr), b1, len1, b2, len2)) return false;
    if (renameat(dir_fd, tmp_name, dir_fd, base) != 0) {
        (void)unlinkat(dir_fd, tmp_name, 0);
        return false;
    }
    *out_renamed = true;
    return fsync(dir_fd) == 0;
}

static bool read_all_fd_ex(int fd, uint8_t *dst, size_t want, bool *out_io_err) {
    *out_io_err = false;
    size_t off = 0;
    while (off < want) {
        ssize_t n = read(fd, dst + off, want - off);
        if (n < 0) {
            if (errno == EINTR) continue;
            *out_io_err = true;
            return false;
        }
        if (n == 0) return false;
        off += (size_t)n;
    }
    return true;
}

static bool read_all_fd(int fd, uint8_t *dst, size_t want) {
    bool io_err;
    return read_all_fd_ex(fd, dst, want, &io_err);
}

static bool read_verified_at(int dir_fd, const char *name, uint32_t magic, void *ptr, uint32_t bytes,
                             bool *out_io_err) {
    static alignas(16) uint8_t vault_staging[32768];
    if (out_io_err) *out_io_err = false;
    if (magic != VAULT_MAGIC || bytes == 0u || bytes > sizeof(vault_staging)) return false;
    int fd = openat(dir_fd, name, O_RDONLY | O_NONBLOCK | O_NOFOLLOW | O_CLOEXEC);
    if (fd < 0) {
        if (out_io_err && errno != ENOENT && errno != ELOOP) *out_io_err = true;
        return false;
    }
    struct stat sb;
    if (fstat(fd, &sb) != 0) {
        if (out_io_err) *out_io_err = true;
        (void)close(fd);
        return false;
    }
    if (!S_ISREG(sb.st_mode)) {
        (void)close(fd);
        return false;
    }
    uint32_t hdr[3] = {0};
    uint8_t extra;
    bool rd_err;
    bool ok = read_all_fd_ex(fd, (uint8_t *)hdr, sizeof(hdr), &rd_err);
    if (!ok && rd_err && out_io_err) *out_io_err = true;
    if (ok) ok = hdr[0] == magic && hdr[1] == bytes &&
                 (uint64_t)sb.st_size == sizeof(hdr) + (uint64_t)hdr[1];
    if (ok) {
        ok = read_all_fd_ex(fd, vault_staging, bytes, &rd_err);
        if (!ok && rd_err && out_io_err) *out_io_err = true;
    }
    if (ok) {
        ssize_t r;
        do { r = read(fd, &extra, 1); } while (r < 0 && errno == EINTR);
        if (r < 0 && out_io_err) *out_io_err = true;
        ok = r == 0 && fnv1a32_update(2166136261u, vault_staging, bytes) == hdr[2];
    }
    if (close(fd) != 0) {
        if (out_io_err) *out_io_err = true;
        ok = false;
    }
    if (ok) ok = soa_core_validate_vault_buffer(vault_staging, bytes);
    if (ok && ptr) memcpy(ptr, vault_staging, bytes);
    return ok;
}

static bool read_save_verified_at(int dir_fd, const char *name, void *save_dst, uint32_t save_bytes,
                                  void *vault_dst, uint32_t vault_bytes, uint32_t legacy_bytes,
                                  bool *out_has_vault, struct timespec *out_mtim) {
    static alignas(16) uint8_t save_staging[SOA_SAVE_CAP];
    static alignas(16) uint8_t vault_staging[32768];
    *out_has_vault = false;
    if (out_mtim) *out_mtim = (struct timespec){0};
    if (save_bytes == 0u || save_bytes > sizeof(save_staging)) return false;
    int flags = O_RDONLY | O_NONBLOCK | O_NOFOLLOW | O_CLOEXEC;
    int fd = dir_fd >= 0 ? openat(dir_fd, name, flags) : open(name, flags);
    if (fd < 0) return false;
    struct stat sb;
    uint32_t hdr[3] = {0};
    uint8_t extra;
    bool ok = fstat(fd, &sb) == 0 && S_ISREG(sb.st_mode) &&
              read_all_fd(fd, (uint8_t *)hdr, sizeof(hdr)) &&
              (uint64_t)sb.st_size == sizeof(hdr) + (uint64_t)hdr[1];
    bool bundled = ok && hdr[0] == SAVE_MAGIC_V2;
    uint32_t payload = bundled && hdr[1] >= vault_bytes ? hdr[1] - vault_bytes : hdr[1];
    uint32_t legacy_v109 = soa_core_get_legacy_save_bytes_v109();
    uint32_t legacy_v130 = soa_core_get_legacy_save_bytes_v130();
    ok = ok && payload <= save_bytes && (payload == save_bytes ||
         (legacy_bytes > 0u && payload == legacy_bytes) || (legacy_v109 > 0u && payload == legacy_v109) ||
         (legacy_v130 > 0u && payload == legacy_v130));
    if (ok && bundled) {
        ok = vault_bytes > 0u && vault_bytes <= sizeof(vault_staging) &&
             (uint64_t)hdr[1] == (uint64_t)payload + (uint64_t)vault_bytes &&
             read_all_fd(fd, save_staging, payload) && read_all_fd(fd, vault_staging, vault_bytes);
    } else if (ok) {
        ok = hdr[0] == SAVE_MAGIC && read_all_fd(fd, save_staging, payload);
    }
    if (ok) {
        ssize_t r;
        do { r = read(fd, &extra, 1); } while (r < 0 && errno == EINTR);
        uint32_t fnv = fnv1a32_update(2166136261u, save_staging, payload);
        if (bundled) fnv = fnv1a32_update(fnv, vault_staging, vault_bytes);
        ok = r == 0 && fnv == hdr[2];
    }
    if (close(fd) != 0) ok = false;
    if (ok && payload < save_bytes) memset(save_staging + payload, 0, save_bytes - payload);
    if (ok) ok = soa_core_validate_save_buffer(save_staging, save_bytes) &&
                 (!bundled || soa_core_validate_vault_buffer(vault_staging, vault_bytes));
    if (ok) {
        if (save_dst) memcpy(save_dst, save_staging, save_bytes);
        if (bundled && vault_dst) memcpy(vault_dst, vault_staging, vault_bytes);
        *out_has_vault = bundled;
        if (out_mtim) *out_mtim = sb.st_mtim;
    }
    return ok;
}

static const char vault_name[] = "avalon_vault.bin";
static const char *const save_names[4] = {
    "avalon_save.bin", "avalon_save_2.bin", "avalon_save_3.bin", "avalon_autosave.bin"
};
static bool load_vault_stage_locked(int dir_fd, uint8_t *dst, uint32_t bytes, bool *out_present,
                                    bool *out_io_err) {
    struct stat sb;
    *out_present = false;
    if (out_io_err) *out_io_err = false;
    if (fstatat(dir_fd, vault_name, &sb, AT_SYMLINK_NOFOLLOW) < 0) {
        if (errno == ENOENT) return true;
        if (out_io_err) *out_io_err = true;
        return false;
    }
    if (!S_ISREG(sb.st_mode) || bytes == 0u ||
        !read_verified_at(dir_fd, vault_name, VAULT_MAGIC, dst, bytes, out_io_err))
        return false;
    *out_present = true;
    return true;
}

static bool read_slot_with_vault_locked(int dir_fd, uint8_t slot, void *save_dst, uint32_t save_bytes,
                                        void *vault_dst, uint32_t vault_bytes, bool *out_embedded,
                                        bool *out_has_vault, bool *out_vault_ok, struct timespec *out_mtim) {
    bool vault_io_err = false;
    *out_has_vault = false;
    *out_vault_ok = true;
    bool save_ok = read_save_verified_at(dir_fd, save_names[slot], save_dst, save_bytes,
                                         vault_dst, vault_bytes, soa_core_get_legacy_save_bytes(),
                                         out_embedded, out_mtim);
    if (save_ok && !*out_embedded) {
        *out_vault_ok = load_vault_stage_locked(dir_fd, vault_dst, vault_bytes, out_has_vault, &vault_io_err);
        if (!*out_vault_ok && vault_io_err) {
            save_ok = false;
            if (out_mtim) *out_mtim = (struct timespec){0};
        } else if ((!*out_vault_ok || !*out_has_vault) && vault_dst != NULL) {
            memset(vault_dst, 0, vault_bytes);
            *out_has_vault = false;
        }
    }
    return save_ok;
}

static void ui_set_notice(SoaUiState *ui, const char *text) {
    snprintf(ui->ui_notice, sizeof(ui->ui_notice), "%s", text);
    ui->ui_notice_ticks = 125;
}

static bool stage_legacy_vault(const SoaUiState *ui, uint8_t *stage, uint32_t vault_bytes,
                               bool *out_present, bool *out_dir_err, bool *out_busy) {
    *out_present = false;
    *out_dir_err = false;
    *out_busy = false;
    int dir_fd = open_dir_locked(ui->save_dir, false);
    if (dir_fd >= 0) {
        bool io_err = false;
        bool ok = vault_bytes <= 32768u && load_vault_stage_locked(dir_fd, stage, vault_bytes, out_present, &io_err);
        if (!ok && io_err) *out_dir_err = true;
        (void)close(dir_fd);
        return ok;
    }
    if (errno == ENOENT) return true;
    *out_dir_err = true;
    *out_busy = errno == EWOULDBLOCK || errno == EAGAIN;
    return false;
}

static void record_legacy_seed(const SoaUiState *ui, const uint8_t *stage, uint32_t vault_bytes,
                               bool ok, bool present) {
    g_legacy_seed_known = true;
    g_legacy_seed_present = ok && present && vault_bytes > 0u && vault_bytes <= sizeof(g_legacy_seed);
    snprintf(g_legacy_seed_dir, sizeof(g_legacy_seed_dir), "%s", ui->save_dir);
    if (g_legacy_seed_present) memcpy(g_legacy_seed, stage, vault_bytes);
}

static void sync_appearance(const SoaUiState *ui) {
    const SoaHeroAppearance appearance = {
        .shirt_color = ui->shirt_color, .pants_color = ui->pants_color,
        .hair_color = ui->hair_color, .hair_style = ui->hair_style,
        .beard = ui->beard, .preview_dir = ui->preview_dir
    };
    soa_lvl_set_hero_appearance(&appearance);
}

static void load_appearance(SoaUiState *ui) {
    soa_core_get_hero_appearance(&ui->shirt_color, &ui->pants_color, &ui->hair_color,
                                 &ui->hair_style, &ui->beard, ui->hero_name, sizeof(ui->hero_name));
    sync_appearance(ui);
}

void soa_ui_init(SoaUiState *ui, const char *save_dir) {
    g_legacy_seed_known = false;
    g_legacy_seed_present = false;
    g_legacy_seed_dir[0] = '\0';
    memset(ui, 0, sizeof(SoaUiState));
    ui->fb_w = 800;
    ui->fb_h = 600;
    ui->disp_auto_pickup = true;
    ui->disp_music_vol = ui->disp_sfx_vol = 100;
    ui->disp_rumble = true;
    ui->save_slot = 0;
    ui->load_slot = 0;
    ui->load_slot_explicit = false;
    ui->save_slot_unassigned = false;
    ui->skip_next_autosave = false;
    ui->held_bp_idx = -1;
    ui->create_tp = 10;
    ui->preview_dir = 5;
    ui->char_col = 2;
    ui->char_row[1] = 2;
    sync_appearance(ui);
    ui->vault_loaded = 0;
    snprintf(ui->save_dir, sizeof(ui->save_dir), "%s", save_dir ? save_dir : ".");
    ui->has_sav_import = soa_import_find_first_sav(ui->save_dir, ui->sav_import_path, sizeof(ui->sav_import_path));
    ui->slot_last_screen = SOA_SCREEN_MAIN_MENU;
    refresh_slot_status(ui);
    static alignas(16) uint8_t stage[32768];
    void *vault_ptr; uint32_t vault_bytes;
    soa_core_get_vault_span(&vault_ptr, &vault_bytes);
    bool present, dir_err, busy;
    bool ok = stage_legacy_vault(ui, stage, vault_bytes, &present, &dir_err, &busy);
    if (!dir_err) record_legacy_seed(ui, stage, vault_bytes, ok, present);
    if (ok && present && vault_ptr && vault_bytes > 0u) {
        memcpy(vault_ptr, stage, vault_bytes);
        ui->vault_loaded = 1;
    } else if (!ok) {
        ui_set_notice(ui, busy ? "Speicherort belegt / Save dir busy" :
                                "Truhe beschädigt / Vault corrupt");
    }
}

static bool probe_save_slot(const SoaUiState *ui, uint8_t slot, struct timespec *out_mtim) {
    if (!ui || slot >= 4) return false;
    void *ptr; uint32_t bytes;
    soa_core_get_save_span(&ptr, &bytes);
    void *vault_ptr; uint32_t vault_bytes;
    soa_core_get_vault_span(&vault_ptr, &vault_bytes);
    if (!ptr || bytes == 0u || !vault_ptr || vault_bytes == 0u) return false;
    int dir_fd = open_dir_locked(ui->save_dir, false);
    if (dir_fd < 0) return false;
    bool has_embedded, has_vault, vault_ok;
    bool ok = read_slot_with_vault_locked(dir_fd, slot, NULL, bytes, NULL, vault_bytes,
                                          &has_embedded, &has_vault, &vault_ok, out_mtim);
    (void)close(dir_fd);
    return ok;
}

bool soa_ui_slot_exists(const SoaUiState *ui, uint8_t slot) {
    return probe_save_slot(ui, slot, NULL);
}

static bool save_slot_file_ex(SoaUiState *ui, uint8_t slot, bool clear_all_pause,
                              bool pick_empty_unassigned, uint8_t *out_slot,
                              bool *out_no_empty, bool *out_renamed) {
    *out_renamed = false;
    if (out_no_empty) *out_no_empty = false;
    soa_core_set_hero_appearance(ui->shirt_color, ui->pants_color, ui->hair_color,
                                 ui->hair_style, ui->beard, ui->hero_name);
    SoaCoreState pst;
    soa_core_get_state(&pst);
    bool restore_pause = clear_all_pause ? (pst.paused != 0)
                                         : (pst.paused != 0 && ui->escape_auto_paused);
    if (restore_pause) soa_core_set_paused(false);
    void *save_ptr, *vault_ptr;
    uint32_t save_bytes, vault_bytes;
    soa_core_get_save_span(&save_ptr, &save_bytes);
    soa_core_get_vault_span(&vault_ptr, &vault_bytes);
    bool save_ok = false;
    bool valid = save_ptr && save_bytes && vault_ptr && vault_bytes &&
                 soa_core_validate_save_buffer(save_ptr, save_bytes) &&
                 soa_core_validate_vault_buffer(vault_ptr, vault_bytes);
    if (valid) {
        int dir_fd = open_dir_locked(ui->save_dir, true);
        if (dir_fd >= 0) {
            uint8_t target_slot = slot;
            if (pick_empty_unassigned) {
                target_slot = 3;
                for (uint8_t s = 0; s < 3; ++s) {
                    struct stat sb;
                    if (fstatat(dir_fd, save_names[s], &sb, AT_SYMLINK_NOFOLLOW) < 0 && errno == ENOENT) {
                        target_slot = s;
                        break;
                    }
                }
                if (target_slot == 3) {
                    *out_no_empty = true;
                    (void)close(dir_fd);
                    if (restore_pause) soa_core_set_paused(true);
                    return false;
                }
                *out_slot = target_slot;
            }
            save_ok = write_verified_blob2_at_ex(dir_fd, save_names[target_slot], SAVE_MAGIC_V2,
                                                 save_ptr, save_bytes, vault_ptr, vault_bytes, out_renamed);
            (void)close(dir_fd);
        }
    }
    if (restore_pause) soa_core_set_paused(true);
    return save_ok;
}

static bool save_slot_file(SoaUiState *ui, uint8_t slot, bool clear_all_pause,
                           bool *out_renamed) {
    return save_slot_file_ex(ui, slot, clear_all_pause, false, NULL, NULL, out_renamed);
}

static bool save_slot(SoaUiState *ui, uint8_t slot, uint8_t lang) {
    bool renamed = false;
    bool synced = save_slot_file(ui, slot, false, &renamed);
    refresh_slot_status(ui);
    if (renamed) {
        ui->load_slot = slot;
        ui->load_slot_explicit = true;
        if (slot < 3) {
            ui->save_slot = slot;
            ui->save_slot_unassigned = false;
        }
    }
    if (!renamed) {
        ui_set_notice(ui, lang ? "Speichern fehlgeschlagen" : "Save failed");
        return false;
    }
    if (!synced) {
        ui_set_notice(ui, lang ? "Spiel gespeichert (Sync-Warnung)" : "Saved (Sync warning)");
        return false;
    }
    ui_set_notice(ui, lang ? "Spiel & Truhe gespeichert" : "Saved / Vault OK");
    return true;
}

static bool save_unassigned_atomic(SoaUiState *ui, uint8_t lang, bool open_escape_on_prompt) {
    uint8_t chosen = 0;
    bool no_empty = false, renamed = false;
    bool synced = save_slot_file_ex(ui, 0, false, true, &chosen, &no_empty, &renamed);
    refresh_slot_status(ui);
    if (no_empty) {
        ui_set_notice(ui, lang ? "Speicherplatz [1-3] wählen" : "Choose save slot [1-3]");
        if (open_escape_on_prompt) soa_ui_set_panel(ui, SOA_PANEL_ESCAPE);
        return false;
    }
    if (renamed && chosen < 3) {
        ui->save_slot = chosen;
        ui->save_slot_unassigned = false;
        ui->load_slot = chosen;
        ui->load_slot_explicit = true;
    }
    if (!renamed) ui_set_notice(ui, lang ? "Speichern fehlgeschlagen" : "Save failed");
    else if (!synced) ui_set_notice(ui, lang ? "Spiel gespeichert (Sync-Warnung)" : "Saved (Sync warning)");
    else ui_set_notice(ui, lang ? "Spiel & Truhe gespeichert" : "Saved / Vault OK");
    return renamed && synced;
}

static bool load_slot(SoaUiState *ui, uint8_t slot, uint8_t lang) {
    refresh_slot_status(ui);
    /* Each save slot owns an atomic character+vault snapshot; legacy v1 saves optionally import avalon_vault.bin. */
    static alignas(16) uint8_t next_save[SOA_SAVE_CAP];
    static alignas(16) uint8_t next_vault[32768];
    void *save_ptr, *vault_ptr;
    uint32_t save_bytes, vault_bytes;
    soa_core_get_save_span(&save_ptr, &save_bytes);
    soa_core_get_vault_span(&vault_ptr, &vault_bytes);
    if (!save_ptr || save_bytes == 0u || !vault_ptr || vault_bytes == 0u ||
        save_bytes > sizeof(next_save) || vault_bytes > sizeof(next_vault)) {
        ui_set_notice(ui, lang ? "Laden fehlgeschlagen" : "Load failed");
        return false;
    }
    int dir_fd = open_dir_locked(ui->save_dir, false);
    if (dir_fd < 0) {
        ui_set_notice(ui, lang ? "Laden fehlgeschlagen" : "Load failed");
        return false;
    }
    bool has_vault = false, has_embedded_vault = false;
    bool vault_ok;
    bool save_ok = read_slot_with_vault_locked(dir_fd, slot, next_save, save_bytes, next_vault,
                                               vault_bytes, &has_embedded_vault, &has_vault, &vault_ok, NULL);
    (void)close(dir_fd);
    if (save_ok) {
        memcpy(save_ptr, next_save, save_bytes);
        memcpy(vault_ptr, next_vault, vault_bytes);
        ui->vault_loaded = (has_embedded_vault || has_vault) ? 1 : 0;
        ui->load_slot = slot;
        ui->load_slot_explicit = true;
        if (slot < 3) {
            ui->save_slot = slot;
            ui->save_slot_unassigned = false;
        } else {
            ui->save_slot = 0;
            ui->save_slot_unassigned = true;
        }
        ui->skip_next_autosave = true;
        soa_core_post_load_refresh();
        soa_core_set_screen(SOA_SCREEN_IN_GAME);
        ui->cnv_focus = 0;
        ui->cnv_vis_count = 0;
        ui->escape_auto_paused = false;
        soa_ui_set_panel(ui, SOA_PANEL_NONE);
        if (soa_core_is_container_open() != 0) soa_core_close_container();
        if (soa_core_is_merchant_open() != 0) soa_core_close_merchant();
        ui->has_active_game = true;
        load_appearance(ui);
        memset(ui->stats_spent, 0, sizeof(ui->stats_spent));
        ui_set_notice(ui, vault_ok ? (lang ? "Geladen" : "Loaded") :
                      (lang ? "Geladen (Alte Truhe beschädigt/leer)" : "Loaded (Legacy vault corrupt/empty)"));
    } else {
        ui_set_notice(ui, lang ? "Laden fehlgeschlagen" : "Load failed");
    }
    return save_ok;
}

bool soa_ui_save_slot(SoaUiState *ui, uint8_t slot) {
    if (!ui) return false;
    SoaCoreState st; if (slot >= 3) return false;
    soa_core_get_state(&st); return save_slot(ui, slot, st.lang);
}
bool soa_ui_auto_save(SoaUiState *ui) {
    if (!ui) return false;
    bool renamed = false;
    bool synced = save_slot_file(ui, 3, true, &renamed);
    refresh_slot_status(ui);
    if (!renamed || !synced) {
        SoaCoreState st;
        soa_core_get_state(&st);
        if (!renamed) ui_set_notice(ui, st.lang ? "Auto-Speichern fehlgeschlagen" : "Auto-save failed");
        else ui_set_notice(ui, st.lang ? "Auto-Speichern (Sync-Warnung)" : "Auto-save (Sync warning)");
    }
    return synced;
}
bool soa_ui_load_slot(SoaUiState *ui, uint8_t slot) {
    if (!ui) return false;
    SoaCoreState st; if (slot >= 4) return false;
    soa_core_get_state(&st); return load_slot(ui, slot, st.lang);
}
bool soa_ui_save_game(SoaUiState *ui, uint8_t lang) {
    if (!ui) return false;
    if (ui->save_slot_unassigned) return save_unassigned_atomic(ui, lang, true);
    uint8_t slot = ui->save_slot < 3 ? ui->save_slot : 0;
    return save_slot(ui, slot, lang);
}
static bool load_main_menu_slot(SoaUiState *ui, uint8_t lang);
bool soa_ui_load_game(SoaUiState *ui, uint8_t lang) {
    return ui ? load_main_menu_slot(ui, lang) : false;
}

static int click_row(int32_t my, int32_t y0, int32_t stride, int32_t row_h, int32_t count) {
    int64_t dy = (int64_t)my - y0;
    if (dy < 0 || stride <= 0 || row_h <= 0 || row_h > stride || count <= 0) return -1;
    int64_t r = dy / stride;
    return (r < count && (dy % stride) < row_h) ? (int)r : -1;
}

static SoaPanelId panel_from_edge(uint32_t edge) {
    if (edge & SOA_IN_INVENTORY)  return SOA_PANEL_INVENTORY;
    if (edge & SOA_IN_JOURNAL)    return SOA_PANEL_JOURNAL;
    if (edge & SOA_IN_CHAR_SHEET) return SOA_PANEL_STATS;
    if (edge & SOA_IN_RELIQUARY)  return SOA_PANEL_RELIQUARY;
    if (edge & SOA_IN_CRUCIBLE)   return SOA_PANEL_CRUCIBLE;
    if (edge & SOA_IN_VAULT)      return SOA_PANEL_VAULT;
    if (edge & SOA_IN_GAMBLE)     return SOA_PANEL_GAMBLE;
    if (edge & SOA_IN_MODS_MENU)  return SOA_PANEL_MODS;
    if (edge & SOA_IN_ENDGAME)    return SOA_PANEL_ENDGAME;
    return SOA_PANEL_NONE;
}

static int hotkey_row(uint32_t edge) {
    static const uint32_t keys[] = {
        SOA_IN_CHOICE_1, SOA_IN_CHOICE_2, SOA_IN_CHOICE_3, SOA_IN_CHOICE_4,
        SOA_IN_SKILL_1, SOA_IN_SKILL_2, SOA_IN_SKILL_3, SOA_IN_SKILL_4
    };
    for (int i = 0; i < 8; ++i) if (edge & keys[i]) return i;
    return -1;
}

static int nav_step(uint32_t nav, uint32_t prev, uint32_t next) {
    return (nav & next ? 1 : 0) - (nav & prev ? 1 : 0);
}

static uint8_t move_focus(uint8_t focus, uint32_t count, int step) {
    if (count == 0) return 0;
    if (focus >= count) focus = (uint8_t)(count - 1);
    return (uint8_t)(((int)focus + (int)count + step) % (int)count);
}

static void pickup_and_clamp_ground(SoaUiState *ui, uint32_t count) {
    uint8_t cur = move_focus(ui->ground_scroll_idx, count, 0);
    soa_core_pickup_ground_idx(cur);
    SoaItemSnap items[6];
    count = soa_core_get_ground_items(items, 6);
    ui->ground_scroll_idx = move_focus(cur, count, 0);
}

static uint16_t move_scroll(uint16_t scroll, int step, int limit) {
    int next = (int)scroll + step;
    return (uint16_t)(next < 0 ? 0 : next > limit ? limit : next);
}

static uint16_t journal_max_scroll_for(const SoaUiState *ui, const SoaCoreState *st, int32_t vp_h) {
    if (ui->journal_max_valid && ui->journal_max_lang == st->lang && ui->journal_max_vp_h == vp_h)
        return ui->journal_max_scroll;
    char buf[8193];
    uint32_t len = soa_core_get_journal(st->lang, buf, sizeof(buf));
    if (len >= sizeof(buf)) len = sizeof(buf) - 1u;
    int32_t lh = soa_bmp_font_line_height(SOA_BFNT_13);
    int32_t clip_bottom = vp_h < 420 ? vp_h : 420;
    if (ui->fb_h > 0 && ui->fb_h < clip_bottom) clip_bottom = ui->fb_h;
    int32_t visible = lh > 0 && clip_bottom > 108 ? (clip_bottom - 108) / lh : 0;
    uint32_t lines = 0, col = 0;
    for (uint32_t i = 0; i < len; ++i) {
        if (buf[i] == '\r' || buf[i] == '\n') {
            ++lines;
            col = 0;
            if (buf[i] == '\r' && i + 1u < len && buf[i + 1u] == '\n') ++i;
        } else {
            if (col == 58u) { ++lines; col = 0; }
            ++col;
        }
    }
    if (col) ++lines;
    uint32_t max_scroll = lines > (uint32_t)visible ? lines - (uint32_t)visible : 0u;
    return (uint16_t)(max_scroll > UINT16_MAX ? UINT16_MAX : max_scroll);
}

static bool hit(int32_t mx, int32_t my, int32_t x, int32_t y, int32_t w, int32_t h) {
    return mx >= x && mx < x + w && my >= y && my < y + h;
}

static void reset_creation_tp(SoaUiState *ui) {
    ui->create_tp = 10;
    memset(ui->create_bonus, 0, sizeof(ui->create_bonus));
}

static void create_class(SoaUiState *ui, uint8_t cls) {
    if (ui->sel_class == cls) return;
    ui->sel_class = cls;
    reset_creation_tp(ui);
}

static void create_train(SoaUiState *ui, int row, int step) {
    if (step < 0 && ui->create_bonus[row] > 0) {
        --ui->create_bonus[row];
        ++ui->create_tp;
    } else if (step > 0 && ui->create_tp > 0) {
        ++ui->create_bonus[row];
        --ui->create_tp;
    }
}

static void create_appearance_row(SoaUiState *ui, int row, int step) {
    if (step == 0) return;
    uint8_t *const values[] = {
        &ui->preview_dir, &ui->shirt_color, &ui->pants_color,
        &ui->hair_color, &ui->hair_style, &ui->beard
    };
    static const uint8_t counts[] = {8, 6, 6, 4, 4, 2};
    *values[row] = move_focus(*values[row], counts[row], step);
}

static void create_name(SoaUiState *ui, int step) {
    static const char *const names[] = {
        "Hero", "Corvus", "Aldric", "Roland", "Gareth", "Tristan",
        "Cedric", "Wulfgar", "Alistair", "Lukas"
    };
    ui->hero_name_preset = move_focus(ui->hero_name_preset, sizeof(names) / sizeof(names[0]), step);
    snprintf(ui->hero_name, sizeof(ui->hero_name), "%s", names[ui->hero_name_preset]);
}

static void start_created_game(SoaUiState *ui, uint8_t lang) {
    static alignas(16) uint8_t stage[32768];
    void *vault_ptr; uint32_t vault_bytes;
    soa_core_get_vault_span(&vault_ptr, &vault_bytes);
    bool present, dir_err, busy;
    bool ok = stage_legacy_vault(ui, stage, vault_bytes, &present, &dir_err, &busy);
    soa_core_set_hero_appearance(ui->shirt_color, ui->pants_color, ui->hair_color,
                                 ui->hair_style, ui->beard, ui->hero_name);
    sync_appearance(ui);
    soa_core_start_new_game(ui->sel_class, ui->sel_ruleset, ui->sel_diff, lang);
    if (!dir_err) {
        record_legacy_seed(ui, stage, vault_bytes, ok, present);
        if (ok && present && vault_ptr && vault_bytes > 0u) {
            memcpy(vault_ptr, stage, vault_bytes);
            ui->vault_loaded = 1;
        } else {
            if (vault_ptr && vault_bytes > 0u) memset(vault_ptr, 0, vault_bytes);
            ui->vault_loaded = 0;
            if (!ok) ui_set_notice(ui, "Truhe beschädigt / Vault corrupt");
        }
    } else if (g_legacy_seed_known && g_legacy_seed_present &&
               strcmp(g_legacy_seed_dir, ui->save_dir) == 0 && vault_ptr &&
               vault_bytes > 0u && vault_bytes <= sizeof(g_legacy_seed)) {
        memcpy(vault_ptr, g_legacy_seed, vault_bytes);
        ui->vault_loaded = 1;
    } else {
        if (vault_ptr && vault_bytes > 0u) memset(vault_ptr, 0, vault_bytes);
        ui->vault_loaded = 0;
        ui_set_notice(ui, busy ? (lang ? "Neues Spiel (Speicherort belegt)" : "New game (save dir busy)") :
                                 (lang ? "Neues Spiel ohne alten Tresor" : "New game (no legacy vault)"));
    }

    ui->load_slot_explicit = false;
    ui->save_slot = 0;
    ui->save_slot_unassigned = true;
    ui->cnv_focus = 0;
    ui->cnv_vis_count = 0;
    for (uint8_t r = 0; r < 8; ++r)
        for (uint8_t k = 0; k < ui->create_bonus[r]; ++k) soa_core_spend_tp(r);
    ui->has_active_game = true;
    ui->skip_next_autosave = true;
    ui->char_name_editing = false;
    ui->escape_auto_paused = false;
    soa_ui_set_panel(ui, SOA_PANEL_NONE);
    memset(ui->stats_spent, 0, sizeof(ui->stats_spent));
}

static void handle_creation(SoaUiState *ui, uint32_t edge, uint32_t nav, uint8_t typed_count,
                            bool click, bool rclick, int32_t mx, int32_t my, uint8_t lang) {
    bool cancel = (edge & SOA_IN_ESCAPE) || (nav & SOA_NAV_BACK) ||
                  (click && hit(mx, my, 115, 445, 201, 61));
    bool start = (nav & SOA_NAV_START) ||
                 (click && (hit(mx, my, 496, 374, 181, 35) || hit(mx, my, 485, 445, 201, 61)));
    if (!cancel) {
        if (click) ui->char_name_editing = false;
        if ((click || rclick) && hit(mx, my, 298, 90, 173, 35)) {
            if (rclick) {
                create_name(ui, 1);
                ui->char_name_editing = false;
            } else {
                ui->char_name_editing = true;
            }
            ui->char_col = 1;
            ui->char_row[1] = 0;
        }
        if (ui->char_name_editing && typed_count) {
            size_t len = strlen(ui->hero_name);
            for (size_t i = 0; i < typed_count;) {
                if (ui->typed_chars[i] == '\b') {
                    if (len > 0) {
                        do { --len; }
                        while (len > 0 && ((unsigned char)ui->hero_name[len] & 0xC0) == 0x80);
                        ui->hero_name[len] = '\0';
                    }
                    ++i;
                    continue;
                }
                size_t bytes = soa_utf8_text_char_size(ui->typed_chars + i, typed_count - i);
                if (bytes == 0) {
                    ++i;
                    continue;
                }
                if (bytes <= sizeof(ui->hero_name) - 1 - len) {
                    memcpy(ui->hero_name + len, ui->typed_chars + i, bytes);
                    len += bytes;
                    ui->hero_name[len] = '\0';
                }
                i += bytes;
            }
        }
        if (ui->char_name_editing) edge &= (SOA_IN_CONFIRM | SOA_IN_ESCAPE);
        if (!click && (edge & SOA_IN_CONFIRM) && !(nav & SOA_NAV_CONFIRM)) {
            if (ui->char_name_editing) ui->char_name_editing = false;
            else start = true;
        }
        if (click || rclick) {
            static const int32_t appearance_y[5] = {240, 278, 318, 358, 400};
            static const int32_t appearance_h[5] = {35, 37, 37, 39, 39};
            for (int i = 0; i < 5; ++i) {
                if (hit(mx, my, 106, appearance_y[i], 183, appearance_h[i]))
                    create_appearance_row(ui, i + 1, rclick ? -1 : 1);
            }
            for (int r = 0; r < 8; ++r) {
                int y = 240 + r * 24;
                if ((click && hit(mx, my, 378, y, 29, 24)) ||
                    (rclick && hit(mx, my, 300, y, 157, 24))) create_train(ui, r, -1);
                else if (click && hit(mx, my, 407, y, 50, 24)) create_train(ui, r, 1);
            }
        }
        if (click && hit(mx, my, 88, 138, 29, 43)) create_appearance_row(ui, 0, -1);
        if (click && hit(mx, my, 262, 138, 29, 43)) create_appearance_row(ui, 0, 1);
        if (click && hit(mx, my, 298, 130, 173, 35))
            create_class(ui, move_focus(ui->sel_class, 3, 1));
        int row = hotkey_row(edge);
        if (click && mx >= 496 && mx <= 676) {
            for (int i = 0; i < 3; ++i)
                if (hit(mx, my, 496, 172 + i * 34, 181, 28)) row = i;
            if (hit(mx, my, 496, 286, 181, 32)) row = 3;
            if (hit(mx, my, 496, 328, 181, 32)) row = 4;
        }
        if (row >= 0 && row < 3) create_class(ui, (uint8_t)row);
        else if (row == 3) ui->sel_ruleset ^= 1;
        else if (row == 4 || (edge & SOA_IN_DOCTRINE)) ui->sel_diff = move_focus(ui->sel_diff, 3, 1);

        static const uint8_t rows[] = {7, 10, 6};
        ui->char_col = move_focus(ui->char_col, 3, nav_step(nav, SOA_NAV_LB, SOA_NAV_RB));
        uint8_t col = ui->char_col;
        ui->char_row[col] = move_focus(ui->char_row[col], rows[col], nav_step(nav, SOA_NAV_UP, SOA_NAV_DOWN));
        row = ui->char_row[col];
        int step = nav_step(nav, SOA_NAV_LEFT, SOA_NAV_RIGHT | SOA_NAV_CONFIRM);
        if (nav & (SOA_NAV_LB | SOA_NAV_RB | SOA_NAV_UP | SOA_NAV_DOWN)) ui->char_name_editing = false;
        if (col == 0) {
            if (row < 6) create_appearance_row(ui, row, step);
            else if (nav & SOA_NAV_CONFIRM) cancel = true;
            else if (step > 0) ui->char_col = 1;
        } else if (col == 1) {
            if (row == 0) {
                if (ui->char_name_editing) {
                    if (nav & SOA_NAV_CONFIRM) ui->char_name_editing = false;
                } else if (step != 0) {
                    create_name(ui, step);
                }
            } else if (row == 1 && step != 0) create_class(ui, move_focus(ui->sel_class, 3, step));
            else if (row >= 2) create_train(ui, row - 2, (nav & SOA_NAV_X) ? -1 : step);
        } else if (step < 0) ui->char_col = 1;
        else if (step > 0) {
            if (row < 3) create_class(ui, (uint8_t)row);
            else if (row == 3) ui->sel_ruleset ^= 1;
            else if (row == 4) ui->sel_diff = move_focus(ui->sel_diff, 3, 1);
            else if (nav & SOA_NAV_CONFIRM) start = true;
        }
        if ((nav & SOA_NAV_Y) || ((nav & SOA_NAV_X) && (col != 1 || row < 2)))
            reset_creation_tp(ui);
    }
    if (cancel && !(nav & SOA_NAV_START)) {
        ui->char_name_editing = false;
        if (ui->has_active_game) load_appearance(ui);
        else sync_appearance(ui);
        soa_core_set_screen(SOA_SCREEN_MAIN_MENU);
    } else if (start) {
        start_created_game(ui, lang);
    } else if (click || rclick || nav || edge || typed_count) {
        sync_appearance(ui);
    }
}

static void stats_train(SoaUiState *ui, uint8_t row, bool refund) {
    if (refund) {
        if (soa_core_refund_tp(row) && ui->stats_spent[row] > 0) --ui->stats_spent[row];
    } else if (soa_core_spend_tp(row) && ui->stats_spent[row] < UINT8_MAX) {
        ++ui->stats_spent[row];
    }
}

static void activate_panel_row(SoaUiState *ui, const SoaCoreState *st, int row, bool *out_want_quit) {
    if (ui->active_panel == SOA_PANEL_MERCHANT) {
        soa_core_buy_merchant_item((uint8_t)row);
    } else if (ui->active_panel == SOA_PANEL_RELIQUARY) {
        if (row < 3) soa_core_toggle_reliquary_charm((uint8_t)row);
        else if (row == 3) {
            for (uint8_t c = 0; c < 3; ++c) soa_core_toggle_reliquary_charm(c);
        }
    } else if (ui->active_panel == SOA_PANEL_CRUCIBLE) {
        if (row == 0) soa_core_crucible_craft(0);
        else if (row == 1) soa_core_crucible_craft(1);
        else if (row == 2) soa_core_crucible_craft(2);
        else if (row == 3) soa_core_crucible_craft(3);
        else if (row == 4) soa_core_crucible_craft(4);
        else if (row == 5) soa_core_socket_oathword((uint8_t)(st->oathword_id == 1 ? 2 : 1));
    } else if (ui->active_panel == SOA_PANEL_VAULT) {
        bool changed = (row == 0 && soa_core_vault_deposit_first()) ||
                       (row == 1 && soa_core_vault_withdraw_last());
        if (changed) ui_set_notice(ui, st->lang ? "Truhe aktualisiert (Speichern sichert)" : "Vault updated (Save to persist)");
    } else if (ui->active_panel == SOA_PANEL_GAMBLE) {
        if (row == 0) soa_core_gamble_once(&ui->last_gamble_base_id, &ui->last_gamble_rarity, &ui->last_gamble_tint);
    } else if (ui->active_panel == SOA_PANEL_MODS) {
        bool mutates = (ui->mods_page == 0 && row >= 0 && row < 5) ||
                       (ui->mods_page != 0 && row >= 0 && row < 7);
        SoaCoreState cur = *st;
        if (mutates) {
            if (!ui->has_active_game) {
                soa_core_start_new_game(0, 1, 0, st->lang);
                ui->load_slot_explicit = false;
                ui->save_slot = 0;
                ui->save_slot_unassigned = true;
                ui->has_active_game = true;
                memset(ui->stats_spent, 0, sizeof(ui->stats_spent));
                soa_core_get_state(&cur);
            } else if (st->screen_mode == SOA_SCREEN_MAIN_MENU) {
                soa_core_set_screen(SOA_SCREEN_IN_GAME);
            }
        }
        if (ui->mods_page == 0) {
            if (row == 0) soa_core_trigger_campaign_action(1, 0);
            else if (row == 1) soa_core_trigger_campaign_action(1, 1);
            else if (row == 2) soa_core_trigger_campaign_action(2, (uint32_t)((cur.hero_class + 1) % 3));
            else if (row == 3) soa_core_trigger_campaign_action(cur.imprison_trauma ? 4u : 3u, 0);
            else if (row == 4) soa_core_trigger_campaign_action(5, 0);
            else if (row == 5) {
                ui->mods_page = 1;
                ui->panel_focus = 0;
            }
        } else if (row < 7) {
            soa_core_trigger_campaign_action(1, (uint32_t)(2 + row));
            soa_ui_set_panel(ui, SOA_PANEL_NONE);
        } else if (row == 7) {
            ui->mods_page = 0;
            ui->panel_focus = 0;
        }
    } else if (ui->active_panel == SOA_PANEL_ENDGAME) {
        if (row == 0) soa_core_trigger_campaign_action(6, 0);
        else if (row == 1) soa_core_trigger_campaign_action(7, 0);
        else if (row == 2) soa_core_trigger_campaign_action(8, 1);
        else if (row == 3) soa_core_trigger_campaign_action(8, 2);
        else if (row == 4) soa_core_trigger_campaign_action(9, 0);
        else if (row == 5) soa_core_trigger_campaign_action(10, 0);
    } else if (ui->active_panel == SOA_PANEL_ESCAPE) {
        if (row == 0) soa_ui_set_panel(ui, SOA_PANEL_NONE);
        else if (row == 1) {
            if (ui->save_slot_unassigned) (void)save_unassigned_atomic(ui, st->lang, false);
            else soa_ui_save_slot(ui, ui->save_slot < 3 ? ui->save_slot : 0);
        }
        else if (row == 2) soa_ui_load_slot(ui, ui->load_slot < 4 ? ui->load_slot : 0);
        else if (row == 3) soa_ui_set_panel(ui, SOA_PANEL_DISPLAY);
        else if (row == 4) soa_core_set_lang(st->lang ? 0 : 1);
        else if (row == 5) {
            soa_core_set_screen(SOA_SCREEN_MAIN_MENU);
            soa_ui_set_panel(ui, SOA_PANEL_NONE);
        } else if (row == 6 && out_want_quit) {
            *out_want_quit = true;
        }
    }
}

static void clamp_inv_focus(SoaUiState *ui) {
    uint32_t new_c = 0;
    if (ui->inv_zone == 0) {
        SoaItemSnap bp[120];
        new_c = soa_core_get_backpack_items(bp, 120);
        if (new_c > 120u) new_c = 120u;
    } else if (ui->inv_zone == 1) {
        SoaItemSnap eq[17];
        soa_core_get_equip_items(eq);
        for (uint8_t i = 0; i < 17; ++i) if (eq[i].flags & 1u) ++new_c;
    } else {
        return;
    }
    if (new_c == 0) ui->inv_focus = 0;
    else if (ui->inv_focus >= new_c) ui->inv_focus = (uint8_t)(new_c - 1);
}

static bool mtim_is_newer(struct timespec a, uint8_t sa, struct timespec b, uint8_t sb) {
    if (a.tv_sec != b.tv_sec) return a.tv_sec > b.tv_sec;
    if (a.tv_nsec != b.tv_nsec) return a.tv_nsec > b.tv_nsec;
    if (sa == 3 || sb == 3) return sa == 3;
    return sa > sb;
}

static void refresh_slot_status(SoaUiState *ui) {
    uint8_t mask = 0, best = 4;
    struct timespec best_mt = {0};
    for (uint8_t s = 0; s < 4; ++s) {
        struct timespec mt;
        if (probe_save_slot(ui, s, &mt)) {
            mask |= (uint8_t)(1u << s);
            if (best == 4 || mtim_is_newer(mt, s, best_mt, best)) {
                best = s;
                best_mt = mt;
            }
        }
    }
    ui->slot_valid_mask = mask;
    ui->slot_best_load = best < 4 ? best : (ui->load_slot < 4 ? ui->load_slot : 0);
    ui->slots_probed = true;
}

static uint8_t cached_main_load_slot(const SoaUiState *ui) {
    if (ui->load_slot_explicit) return ui->load_slot < 4 ? ui->load_slot : 0;
    return ui->slot_best_load < 4 ? ui->slot_best_load : 0;
}

static bool load_main_menu_slot(SoaUiState *ui, uint8_t lang) {
    if (!ui->load_slot_explicit && !ui->slots_probed)
        refresh_slot_status(ui);
    return load_slot(ui, cached_main_load_slot(ui), lang);
}

static void import_sav(SoaUiState *ui) {
    SoaImportedSav sav;
    char err[128] = "Import failed";
    if (g_ui_pak && soa_import_parse_win32_sav(ui->sav_import_path, g_ui_pak, &sav, err, sizeof(err)) &&
        soa_core_apply_imported_sav(&sav, sizeof(sav))) {
        ui->has_active_game = true;
        ui->save_slot_unassigned = true;
        soa_ui_set_panel(ui, SOA_PANEL_NONE);
        ui_set_notice(ui, "Save imported");
    } else ui_set_notice(ui, err[0] ? err : "Import failed");
}

bool soa_ui_handle_input(SoaUiState *ui, uint32_t edge, bool mouse_clicked, int32_t mx, int32_t my, const SoaCoreState *st, bool *out_want_quit) {
    if (st->screen_mode == SOA_SCREEN_MAIN_MENU) {
        if (!ui->slots_probed || ui->slot_last_screen != SOA_SCREEN_MAIN_MENU)
            refresh_slot_status(ui);
        ui->slot_last_screen = SOA_SCREEN_MAIN_MENU;
    } else {
        ui->slot_last_screen = st->screen_mode;
    }
    if (st->screen_mode != SOA_SCREEN_IN_GAME) ui->cnv_focus = 0;
    uint32_t nav = ui->nav_edges;
    uint8_t typed_count = ui->typed_count;
    ui->nav_edges = 0u;
    ui->typed_count = 0;
    ui->mouse_x = mx;
    ui->mouse_y = my;
    bool click = mouse_clicked || ((edge & SOA_IN_MOUSE_L) != 0);
    bool rclick = (edge & SOA_IN_MOUSE_R) != 0;
    if (click || rclick) ui->panel_keyboard_focus = false;
    if ((nav & (SOA_NAV_UP | SOA_NAV_DOWN | SOA_NAV_LEFT | SOA_NAV_RIGHT | SOA_NAV_LB | SOA_NAV_RB)) != 0u)
        ui->panel_keyboard_focus = true;
    bool clicking_name = st->screen_mode == SOA_SCREEN_CHAR_CREATE && click &&
                         hit(mx - menu_ox(ui), my, 298, 90, 173, 35);
    if ((edge & SOA_IN_LANG_TOGGLE) && !(st->screen_mode == SOA_SCREEN_IN_GAME && st->hp <= 0) && !clicking_name &&
        !(st->screen_mode == SOA_SCREEN_CHAR_CREATE && ui->char_name_editing))
        soa_core_set_lang(st->lang ? 0 : 1);
    if (click && st->screen_mode == SOA_SCREEN_MAIN_MENU) ui->menu_keyboard_focus = false;
    int32_t vp_w = st->screen_mode == SOA_SCREEN_IN_GAME ? in_game_layout(ui->fb_w, ui->fb_h).vp_w : ui->fb_w;
    int32_t pan_x = vp_w > 683 ? (vp_w - 683) / 2 : 0;
    if (ui->has_sav_import && ((st->screen_mode == SOA_SCREEN_MAIN_MENU && ui->active_panel == SOA_PANEL_NONE) ||
        (st->screen_mode == SOA_SCREEN_IN_GAME && ui->active_panel == SOA_PANEL_ESCAPE)) &&
        ((edge & SOA_IN_INVENTORY) || (click && hit(mx, my,
          st->screen_mode == SOA_SCREEN_MAIN_MENU ? menu_ox(ui) + 300 : pan_x + 300, 470, 200, 28)))) {
        import_sav(ui);
        return true;
    }
    if (ui->active_panel == SOA_PANEL_DISPLAY) {
        if ((edge & SOA_IN_ESCAPE) || (nav & SOA_NAV_BACK)) soa_ui_set_panel(ui, SOA_PANEL_NONE);
        else {
            ui->panel_focus = move_focus(ui->panel_focus, 12, nav_step(nav, SOA_NAV_UP, SOA_NAV_DOWN));
            int h = hotkey_row(edge);
            if (h >= 0) display_row(ui, h, 1);
            int cr = (click && mx >= 40 && mx < vp_w - 40) ? click_row(my, 114, 26, 22, 12) : -1; /* 22px rows, 4px gap */
            if (cr >= 0) display_row(ui, cr, 1);
            if (nav & (SOA_NAV_LEFT | SOA_NAV_RIGHT | SOA_NAV_CONFIRM))
                display_row(ui, ui->panel_focus, (nav & SOA_NAV_LEFT) ? -1 : 1);
            if (!click && (edge & SOA_IN_CONFIRM) && !(nav & SOA_NAV_CONFIRM)) display_row(ui, ui->panel_focus, 1);
        }
        return true;
    }
    if (ui->active_panel == SOA_PANEL_HISTORY) {
        if ((edge & SOA_IN_ESCAPE) || (nav & SOA_NAV_BACK) ||
            (click && mx >= pan_x + 80 && mx <= pan_x + 240 && my >= 425 && my <= 468))
            soa_ui_set_panel(ui, SOA_PANEL_NONE);
        else {
            int step = nav_step(nav, SOA_NAV_UP, SOA_NAV_DOWN) + 5 * nav_step(nav, SOA_NAV_LB, SOA_NAV_RB);
            step -= ui->wheel_delta * 3;
            if (click && my >= 425 && my <= 468) {
                if (mx >= pan_x + 350 && mx <= pan_x + 440) step -= 5;
                if (mx >= pan_x + 450 && mx <= pan_x + 540) step += 5;
            }
            ui->history_scroll = move_scroll(ui->history_scroll, step, SOA_HISTORY_LINES - SOA_HISTORY_VISIBLE);
        }
        return true;
    }
    if (ui->active_panel == SOA_PANEL_CREDITS) {
        if ((edge & SOA_IN_ESCAPE) || (nav & SOA_NAV_BACK)) soa_ui_set_panel(ui, SOA_PANEL_NONE);
        else {
            if (ui->wheel_delta > 0 && ui->credits_page > 0) --ui->credits_page;
            else if (ui->wheel_delta < 0 && ui->credits_page < 2) ++ui->credits_page;
            if ((nav & SOA_NAV_LEFT) && ui->credits_page > 0) --ui->credits_page;
            if (click || (nav & (SOA_NAV_RIGHT | SOA_NAV_CONFIRM)) || (!click && (edge & SOA_IN_CONFIRM))) {
                if (ui->credits_page < 2) ++ui->credits_page;
                else soa_ui_set_panel(ui, SOA_PANEL_NONE);
            }
        }
        return true;
    }
    if (st->screen_mode == SOA_SCREEN_MAIN_MENU && ui->active_panel == SOA_PANEL_MODS) {
        if ((edge & SOA_IN_ESCAPE) || (nav & SOA_NAV_BACK)) {
            if (ui->mods_page) { ui->mods_page = 0; ui->panel_focus = 0; }
            else soa_ui_set_panel(ui, SOA_PANEL_NONE);
        } else {
            int count = ui->mods_page ? 8 : 6;
            ui->panel_focus = move_focus(ui->panel_focus, (uint32_t)count, nav_step(nav, SOA_NAV_UP, SOA_NAV_DOWN));
            int row = hotkey_row(edge);
            if (click && mx >= 40 && mx < vp_w - 40) row = click_row(my, 140, 30, 24, count);
            else if (nav & SOA_NAV_CONFIRM) row = ui->panel_focus;
            else if (!click && (edge & SOA_IN_CONFIRM) && !(nav & SOA_NAV_CONFIRM)) row = ui->panel_focus;
            if (row >= 0 && row < count) activate_panel_row(ui, st, row, out_want_quit);
        }
        return true;
    }
    if (st->screen_mode == SOA_SCREEN_MAIN_MENU) {
        int32_t local_mx = mx - menu_ox(ui);
        int ptr_row = (local_mx >= 106 && local_mx < 688 && my >= 41 && my < 457) ? (my - 41) / 52 : -1;
        int r = -1;
        if (click && my >= 504 && my < 534) {
            int32_t load_x_end = 700;
            int32_t load_mid = 400;
            if (ui->has_active_game) {
                load_x_end = 390;
                load_mid = 245;
            }
            if (local_mx >= 100 && local_mx < load_x_end) {
                int step = (local_mx < load_mid) ? -1 : 1;
                uint8_t cur = cached_main_load_slot(ui);
                ui->load_slot = (uint8_t)((cur + 4 + step) % 4);
                ui->load_slot_explicit = true;
                return true;
            }
            if (ui->has_active_game && local_mx >= 410 && local_mx < 700) {
                int step = (local_mx < 555) ? -1 : 1;
                ui->save_slot = (uint8_t)((ui->save_slot + 3 + step) % 3);
                ui->save_slot_unassigned = false;
                return true;
            }
        }
        if (click && (ptr_row == 1 || (ptr_row == 2 && ui->has_active_game)) &&
            local_mx >= 590 && local_mx < 688 &&
            my >= 41 + ptr_row * 52 + 14 && my < 41 + ptr_row * 52 + 38) {
            int step = local_mx < 639 ? -1 : 1;
            if (ptr_row == 1) {
                uint8_t cur = cached_main_load_slot(ui);
                ui->load_slot = (uint8_t)((cur + 4 + step) % 4);
                ui->load_slot_explicit = true;
            } else {
                ui->save_slot = (uint8_t)((ui->save_slot + 3 + step) % 3);
                ui->save_slot_unassigned = false;
            }
            return true;
        }
        if (click && my >= 556 && my < 588) {
            if (local_mx >= 200 && local_mx < 320) soa_core_set_lang(st->lang ? 0 : 1);
            else if (local_mx >= 320 && local_mx < 470) soa_ui_set_panel(ui, SOA_PANEL_DISPLAY);
            else if (local_mx >= 470 && local_mx <= 600) soa_ui_set_panel(ui, SOA_PANEL_MODS);
            return true;
        }
        if (nav & (SOA_NAV_UP | SOA_NAV_DOWN)) {
            ui->menu_focus = move_focus(ui->menu_focus, 8, nav_step(nav, SOA_NAV_UP, SOA_NAV_DOWN));
            ui->menu_keyboard_focus = true;
        }
        int step = nav_step(nav, SOA_NAV_LEFT, SOA_NAV_RIGHT);
        if (step && ui->menu_focus == 1) {
            uint8_t cur = cached_main_load_slot(ui);
            ui->load_slot = (uint8_t)((cur % 4 + 4 + step) % 4);
            ui->load_slot_explicit = true;
        } else if (step && ui->menu_focus == 2 && ui->has_active_game) {
            ui->save_slot = (uint8_t)((ui->save_slot % 3 + 3 + step) % 3);
            ui->save_slot_unassigned = false;
        }
        if (rclick && ptr_row >= 0) {
            if (ptr_row == 1) {
                uint8_t cur = cached_main_load_slot(ui);
                ui->load_slot = (uint8_t)((cur + 1) % 4);
                ui->load_slot_explicit = true;
                return true;
            }
            if (ptr_row == 2 && ui->has_active_game) {
                ui->save_slot = (uint8_t)((ui->save_slot + 1) % 3);
                ui->save_slot_unassigned = false;
                return true;
            }
        }
        if (nav & SOA_NAV_X) { soa_ui_set_panel(ui, SOA_PANEL_DISPLAY); return true; }
        if ((nav & SOA_NAV_Y) || (edge & SOA_IN_CHOICE_4)) { soa_core_set_lang(st->lang ? 0 : 1); return true; }
        if ((nav & SOA_NAV_BACK_BTN) || (edge & (SOA_IN_CHOICE_3 | SOA_IN_MODS_MENU))) {
            soa_ui_set_panel(ui, SOA_PANEL_MODS);
            return true;
        }
        if ((edge & SOA_IN_ESCAPE)) { if (out_want_quit) *out_want_quit = true; return true; }
        if (nav & SOA_NAV_BACK) { if (ui->has_active_game) soa_core_set_screen(SOA_SCREEN_IN_GAME); return true; }
        if (click && ptr_row >= 0) r = ptr_row;
        else if (nav & (SOA_NAV_CONFIRM | SOA_NAV_START)) r = ui->menu_focus;
        else if (!click && (edge & SOA_IN_CONFIRM)) r = ui->menu_keyboard_focus ? ui->menu_focus : 0;
        else if (!click && (edge & SOA_IN_CHOICE_1)) r = 0;
        else if (!click && (edge & (SOA_IN_LOAD | SOA_IN_CHOICE_2))) r = 1;
        if (r == 0) {
            reset_creation_tp(ui); ui->char_col = 0; ui->char_row[0] = 0; ui->char_row[1] = 2; ui->char_row[2] = 0;
            ui->preview_dir = 5; sync_appearance(ui); soa_core_set_screen(SOA_SCREEN_CHAR_CREATE);
        } else if (r == 1) load_main_menu_slot(ui, st->lang);
        else if (r == 2) {
            if (!ui->has_active_game) ui_set_notice(ui, st->lang ? "Kein aktives Spiel" : "No active game");
            else if (ui->save_slot_unassigned) (void)save_unassigned_atomic(ui, st->lang, false);
            else soa_ui_save_slot(ui, ui->save_slot < 3 ? ui->save_slot : 0);
        }
        else if (r == 3) soa_ui_set_panel(ui, SOA_PANEL_DISPLAY);
        else if (r == 4) soa_ui_set_panel(ui, SOA_PANEL_HISTORY);
        else if (r == 5) soa_ui_set_panel(ui, SOA_PANEL_CREDITS);
        else if (r == 6) { if (out_want_quit) *out_want_quit = true; }
        else if (r == 7) { if (ui->has_active_game) soa_core_set_screen(SOA_SCREEN_IN_GAME); else { ui->load_slot_explicit = false; load_main_menu_slot(ui, st->lang); } }
        return true;
    }
    if (st->screen_mode == SOA_SCREEN_CHAR_CREATE) {
        mx -= menu_ox(ui);
        handle_creation(ui, edge, nav, typed_count, click, rclick, mx, my, st->lang);
        return true;
    }

    if (st->screen_mode == SOA_SCREEN_IN_GAME) {
        ui->has_active_game = true;
        const UiLayout layout = in_game_layout(ui->fb_w, ui->fb_h);
        const int32_t vp_w = layout.vp_w, vp_h = layout.vp_h;
        const int32_t sb_x = layout.sb_x, bb_x = layout.bb_x;
        const int32_t pan_x = vp_w > 683 ? (vp_w - 683) / 2 : 0;
        if (st->hp <= 0 && ui->active_panel != SOA_PANEL_ESCAPE && ui->active_panel != SOA_PANEL_DISPLAY) {
            if ((edge & SOA_IN_ESCAPE) || (nav & (SOA_NAV_BACK | SOA_NAV_START))) {
                soa_ui_set_panel(ui, SOA_PANEL_ESCAPE);
                return true;
            }
            if ((edge & (SOA_IN_RELIQUARY | SOA_IN_CONFIRM)) || (nav & SOA_NAV_CONFIRM)) {
                ui_set_notice(ui, soa_core_respawn_hero() ? "Respawned" : "Cannot respawn");
            } else if ((edge & (SOA_IN_LANG_TOGGLE | SOA_IN_LOAD | SOA_IN_COMBAT)) || (nav & SOA_NAV_X)) {
                soa_ui_set_panel(ui, SOA_PANEL_ESCAPE);
            }
            return true;
        }
        if (edge & SOA_IN_SAVE) soa_ui_save_game(ui, st->lang);
        if (edge & SOA_IN_LOAD) soa_ui_load_game(ui, st->lang);

        if (soa_core_is_merchant_open() != 0) soa_ui_set_panel(ui, SOA_PANEL_MERCHANT);
        else if (soa_core_is_container_open() != 0) soa_ui_set_panel(ui, SOA_PANEL_CONTAINER);
        else if (ui->active_panel == SOA_PANEL_MERCHANT || ui->active_panel == SOA_PANEL_CONTAINER)
            soa_ui_set_panel(ui, SOA_PANEL_NONE);
        if (ui->active_panel == SOA_PANEL_NONE && soa_core_is_trainer_open()) soa_ui_set_panel(ui, SOA_PANEL_SPELLBOOK);

        if (st->cnv_active) {
            if ((edge & SOA_IN_ESCAPE) || (nav & SOA_NAV_BACK)) {
                soa_core_cnv_close();
                ui->cnv_focus = 0;
                ui->cnv_vis_count = 0;
                return true;
            }
            uint32_t vis_choices = (st->cnv_choices > SOA_MAX_CNV_CHOICES) ? SOA_MAX_CNV_CHOICES : st->cnv_choices;
            ui->cnv_focus = move_focus(ui->cnv_focus, vis_choices, nav_step(nav, SOA_NAV_UP, SOA_NAV_DOWN));
            if (ui->wheel_delta != 0 && vis_choices > 0)
                ui->cnv_focus = move_focus(ui->cnv_focus, vis_choices, ui->wheel_delta > 0 ? -1 : 1);
            int32_t ch = (nav & SOA_NAV_CONFIRM) ? ui->cnv_focus : -1;
            if (edge & SOA_IN_CHOICE_1) ch = 0;
            else if (edge & SOA_IN_CHOICE_2) ch = 1;
            else if (edge & SOA_IN_CHOICE_3) ch = 2;
            else if (edge & SOA_IN_CHOICE_4) ch = 3;
            else if (edge & SOA_IN_SKILL_1) ch = 4;
            else if (edge & SOA_IN_SKILL_2) ch = 5;
            else if (click && mx >= ui->cnv_x0 && mx <= ui->cnv_x1) {
                for (uint32_t i = 0; i < vis_choices && i < ui->cnv_vis_count; ++i) {
                    if (my >= ui->cnv_y0[i] && my <= ui->cnv_y1[i]) {
                        ch = (int32_t)i;
                        break;
                    }
                }
            }
            if (ch >= 0 && (uint32_t)ch < vis_choices) {
                soa_core_cnv_choose((uint8_t)ch);
                ui->cnv_focus = 0;
                ui->cnv_vis_count = 0;
                if (soa_core_is_merchant_open() != 0) soa_ui_set_panel(ui, SOA_PANEL_MERCHANT);
            }
            return true;
        }
        ui->cnv_focus = 0;
        if (ui->active_panel == SOA_PANEL_MERCHANT) {
            int svc = hotkey_row(edge);
            if (svc >= 0 && svc < 4) { soa_core_buy_merchant_item((uint8_t)svc); return true; }
            bool close_btn = (mx >= 100 + pan_x && mx < 300 + pan_x && my >= 430 && my < 466);
            bool bottom_journal_btn = layout.hud_vis && mx >= 658 + bb_x && mx <= 726 + bb_x && my >= 510 && my <= 582;
            bool sidebar_bag_btn = layout.hud_vis && mx >= sb_x && mx < sb_x + 117 && my >= 396 && my < 486;
            if ((edge & (SOA_IN_ESCAPE | SOA_IN_JOURNAL | SOA_IN_INVENTORY)) ||
                (nav & (SOA_NAV_BACK | SOA_NAV_BACK_BTN)) ||
                (click && (close_btn || bottom_journal_btn || sidebar_bag_btn))) {
                soa_ui_set_panel(ui, SOA_PANEL_NONE);
                return true;
            }
            if ((nav & (SOA_NAV_LB | SOA_NAV_RB)) || (edge & SOA_IN_CLASS_SWITCH)) {
                ui->merch_zone = move_focus(ui->merch_zone, 3, (nav & SOA_NAV_LB) ? -1 : 1);
                ui->merch_focus = 0;
            }
            int cols = ui->merch_zone == 0 ? 8 : ui->merch_zone == 1 ? 12 : 4;
            int count = ui->merch_zone == 0 ? 80 : ui->merch_zone == 1 ? 168 : 4;
            int step = nav_step(nav, SOA_NAV_LEFT, SOA_NAV_RIGHT) + cols * nav_step(nav, SOA_NAV_UP, SOA_NAV_DOWN);
            if (ui->wheel_delta != 0 && ui->merch_zone == 0) {
                int scroll = (int)ui->merch_scroll - (int)ui->wheel_delta * 8;
                if (scroll < 0) scroll = 0;
                if (scroll > 48) scroll = 48;
                ui->merch_scroll = (uint8_t)scroll;
            }
            ui->merch_focus = move_focus(ui->merch_focus, (uint32_t)count, step);
            if (ui->merch_zone == 0 && step != 0)
                ui->merch_scroll = (uint8_t)((ui->merch_focus / 32) * 32);
            bool act = (nav & SOA_NAV_CONFIRM) || (edge & SOA_IN_CONFIRM);
            if (click && hit(mx, my, pan_x + 30, 100, 256, 128)) {
                ui->merch_zone = 0; ui->merch_focus = (uint8_t)(ui->merch_scroll + ((my - 100) / 32) * 8 + (mx - pan_x - 30) / 32); act = true;
            } else if (click && hit(mx, my, pan_x + 320, 70, 216, 252)) {
                ui->merch_zone = 1; ui->merch_focus = (uint8_t)(((my - 70) / 18) * 12 + (mx - pan_x - 320) / 18); act = true;
            } else if (click && hit(mx, my, pan_x + 30, 350, 600, 32)) {
                ui->merch_zone = 2; ui->merch_focus = (uint8_t)((mx - pan_x - 30) / 150); act = true;
            }
            if (act && ui->merch_zone == 0 && ui->merch_focus < 80) soa_core_merchant_buy_idx(ui->merch_focus);
            else if (act && ui->merch_zone == 2) soa_core_buy_merchant_item(ui->merch_focus);
            else if (act && ui->merch_zone == 1) {
                SoaItemSnap bp[120]; uint32_t n = soa_core_get_backpack_items(bp, 120);
                for (uint32_t i = 0; i < n && i < 120; ++i) {
                    unsigned x = ui->merch_focus % 12, y = ui->merch_focus / 12;
                    if (x >= bp[i].slot_or_x && x < (unsigned)(bp[i].slot_or_x + (bp[i].inv_w ? bp[i].inv_w : 1)) &&
                        y >= bp[i].grid_y && y < (unsigned)(bp[i].grid_y + (bp[i].inv_h ? bp[i].inv_h : 1))) {
                        soa_core_merchant_sell_backpack((uint8_t)i); break;
                    }
                }
            }
            return true;
        }
        if (ui->active_panel != SOA_PANEL_ESCAPE && ui->active_panel != SOA_PANEL_DISPLAY &&
            layout.hud_vis && click && mx >= sb_x && mx < ui->fb_w && my >= 0 && my < 486) {
            if (my >= 200 && my < 396) { if (!st->paused) (void)soa_core_toggle_combat(); return true; }
            if (my > 135 && my < 200) return true;
            uint8_t p = my <= 135 ? SOA_PANEL_STATS :
                        my >= 396 ? SOA_PANEL_INVENTORY : SOA_PANEL_NONE;
            if (ui->active_panel == SOA_PANEL_CONTAINER && soa_core_is_container_open() != 0) {
                soa_core_close_container();
            }
            ui->held_bp_idx = -1;
            soa_ui_set_panel(ui, ui->active_panel == p ? SOA_PANEL_NONE : p);
            ui->mods_page = 0;
            return true;
        }
        if (ui->active_panel != SOA_PANEL_ESCAPE && ui->active_panel != SOA_PANEL_DISPLAY &&
            layout.hud_vis && (click || rclick) && my >= 486) {
            int32_t lmx = mx - bb_x;
            uint8_t p = SOA_PANEL_NONE;
            if (lmx >= 326 && lmx <= 384 && my >= 510 && my <= 586) {
                if (rclick) {
                    SoaSpellSnap spells[30] = {0};
                    uint32_t n = soa_core_get_spellbook(st->lang, spells, NULL, NULL, NULL);
                    uint8_t active = soa_core_get_active_spell();
                    for (uint32_t j = 1; j <= n && j <= 30; ++j) {
                        uint32_t i = (active + j - 1) % n;
                        if (spells[i].learned) { soa_core_set_active_spell(spells[i].id); break; }
                    }
                } else if (SDL_GetModState() & KMOD_SHIFT) soa_ui_post_action(SOA_IN_CAST);
                else soa_ui_set_panel(ui, ui->active_panel == SOA_PANEL_SPELLBOOK ? SOA_PANEL_NONE : SOA_PANEL_SPELLBOOK);
                return true;
            }
            if (!click) return true;
            if (lmx >= 600 && lmx <= 656 && my >= 510 && my <= 584) p = SOA_PANEL_STATS;
            else if (lmx >= 658 && lmx <= 726 && my >= 510 && my <= 582) p = SOA_PANEL_JOURNAL;
            else if (lmx >= 728 && lmx <= 795 && my >= 510 && my <= 584) {
                ui->disp_minimap = !ui->disp_minimap;
                ui->minimap_dirty = true;
                return true;
            }
            else if (st->ruleset && lmx >= 140 && lmx < 314 &&
                     ((lmx - 140) % 44) < 42 && my >= 514 && my < 572 &&
                     ((my - 514) % 32) < 26) {
                static const uint8_t panels[6] = {
                    SOA_PANEL_RELIQUARY, SOA_PANEL_CRUCIBLE, SOA_PANEL_VAULT,
                    SOA_PANEL_GAMBLE, SOA_PANEL_MODS, SOA_PANEL_ENDGAME
                };
                int r = ((my - 514) / 32) * 4 + (lmx - 140) / 44;
                if (r < 6) p = panels[r];
                else if (r == 6) soa_ui_save_game(ui, st->lang);
                else {
                    soa_ui_load_game(ui, st->lang);
                }
            }
            if (p) {
                if (ui->active_panel == SOA_PANEL_CONTAINER) soa_core_close_container();
                ui->held_bp_idx = -1;
                soa_ui_set_panel(ui, ui->active_panel == p ? SOA_PANEL_NONE : p);
                if (ui->active_panel == SOA_PANEL_JOURNAL) { ui->journal_scroll = 0; ui->journal_max_valid = false; }
                ui->mods_page = 0;
            }
            return true;
        }
        if (ui->active_panel == SOA_PANEL_CONTAINER) {
            if ((edge & SOA_IN_ESCAPE) || (nav & SOA_NAV_BACK) || (click && mx >= 580 + pan_x && mx <= 670 + pan_x && my >= 405 && my <= 470)) {
                soa_ui_set_panel(ui, SOA_PANEL_NONE);
                return true;
            }
            if (click && mx >= pan_x + 295 && mx <= pan_x + 368 && my >= 190 && my <= 220) {
                soa_core_container_put_all();
                return true;
            }
            if ((click && mx >= pan_x + 295 && mx <= pan_x + 368 && my >= 221 && my <= 251) ||
                (!click && ((edge & SOA_IN_CHOICE_1) || ((edge & SOA_IN_CONFIRM) && !(nav & SOA_NAV_CONFIRM))))) {
                soa_core_container_take_all();
                if (soa_core_is_container_open() == 0) soa_ui_set_panel(ui, SOA_PANEL_NONE);
                return true;
            }
            if (nav) {
                SoaItemSnap items[120];
                uint32_t count;
                ui->cont_zone = move_focus(ui->cont_zone, 3, nav_step(nav, SOA_NAV_LB, SOA_NAV_RB));
                if (nav & (SOA_NAV_LB | SOA_NAV_RB)) ui->cont_focus = 0;
                if (ui->cont_zone == 0) count = soa_core_get_container_items(items, 24);
                else if (ui->cont_zone == 1) count = soa_core_get_backpack_items(items, 120);
                else count = soa_core_get_ground_items(items, 6);
                if (count > (ui->cont_zone == 0 ? 24u : ui->cont_zone == 1 ? 120u : 6u))
                    count = ui->cont_zone == 0 ? 24u : ui->cont_zone == 1 ? 120u : 6u;
                int step = nav_step(nav, SOA_NAV_UP | SOA_NAV_LEFT, SOA_NAV_DOWN | SOA_NAV_RIGHT);
                if (ui->cont_zone == 2) ui->ground_scroll_idx = move_focus(ui->ground_scroll_idx, count, step);
                else ui->cont_focus = move_focus(ui->cont_focus, count, step);
                if (nav & SOA_NAV_X) soa_core_container_take_all();
                else if (nav & SOA_NAV_Y) soa_core_container_put_all();
                else if ((nav & SOA_NAV_CONFIRM) && count) {
                    if (ui->cont_zone == 0) soa_core_container_take(ui->cont_focus);
                    else if (ui->cont_zone == 1) soa_core_container_put_backpack(ui->cont_focus);
                    else pickup_and_clamp_ground(ui, count);
                }
                if (ui->cont_zone < 2) {
                    uint32_t new_c = ui->cont_zone == 0 ? soa_core_get_container_items(items, 24) : soa_core_get_backpack_items(items, 120);
                    if (new_c == 0) ui->cont_focus = 0;
                    else if (ui->cont_focus >= new_c) ui->cont_focus = (uint8_t)(new_c - 1);
                }
                if (!soa_core_is_container_open()) soa_ui_set_panel(ui, SOA_PANEL_NONE);
            }
            if (ui->wheel_delta != 0 && ui->cont_zone == 2) {
                SoaItemSnap gr[6];
                uint32_t gr_c = soa_core_get_ground_items(gr, 6);
                if (gr_c > 6u) gr_c = 6u;
                if (gr_c > 0)
                    ui->ground_scroll_idx = move_focus(ui->ground_scroll_idx, gr_c,
                        ui->wheel_delta > 0 ? -1 : 1);
            }
            if (click) {
                uint8_t cg_w = 14, cg_h = 14;
                soa_core_get_container_grid(&cg_w, &cg_h);
                if (cg_w < 1u) cg_w = 1u; else if (cg_w > 14u) cg_w = 14u;
                if (cg_h < 1u) cg_h = 1u; else if (cg_h > 14u) cg_h = 14u;
                int32_t cg_x = pan_x + 525 - (int32_t)cg_w * 9;
                int32_t cg_y = 222 - (int32_t)cg_h * 13;
                if (cg_y < 40) cg_y = 40;
                SoaItemSnap citems[24];
                uint32_t c_cnt = soa_core_get_container_items(citems, 24);
                if (c_cnt > 24u) c_cnt = 24u;
                for (uint32_t i = 0; i < c_cnt; ++i) {
                    int32_t cx = cg_x + (int32_t)citems[i].slot_or_x * 18;
                    int32_t cy = cg_y + (int32_t)citems[i].grid_y * 26;
                    int32_t cw = (int32_t)(citems[i].inv_w ? citems[i].inv_w : 1u) * 18;
                    int32_t ch = (int32_t)(citems[i].inv_h ? citems[i].inv_h : 1u) * 26;
                    if (mx >= cx && mx < cx + cw && my >= cy && my < cy + ch) {
                        soa_core_container_take((uint8_t)i);
                        return true;
                    }
                }
                SoaItemSnap bp[120];
                uint32_t bp_c = soa_core_get_backpack_items(bp, 120);
                if (bp_c > 120u) bp_c = 120u;
                for (uint32_t i = 0; i < bp_c; ++i) {
                    int32_t bx = pan_x + 27 + (int32_t)bp[i].slot_or_x * 18;
                    int32_t by = 42 + (int32_t)bp[i].grid_y * 26;
                    int32_t bw = (int32_t)(bp[i].inv_w ? bp[i].inv_w : 1u) * 18;
                    int32_t bh = (int32_t)(bp[i].inv_h ? bp[i].inv_h : 1u) * 26;
                    if (mx >= bx && mx < bx + bw && my >= by && my < by + bh) {
                        soa_core_container_put_backpack((uint8_t)i);
                        return true;
                    }
                }
                SoaItemSnap gr[6];
                uint32_t gr_c = soa_core_get_ground_items(gr, 6);
                if (gr_c > 6u) gr_c = 6u;
                if (gr_c > 0) {
                    if (mx >= pan_x + 268 && mx <= pan_x + 286 && my >= 376 && my <= 406) {
                        ui->ground_scroll_idx = move_focus(ui->ground_scroll_idx, gr_c, -1);
                        return true;
                    }
                    if (mx >= pan_x + 364 && mx <= pan_x + 382 && my >= 376 && my <= 406) {
                        ui->ground_scroll_idx = move_focus(ui->ground_scroll_idx, gr_c, 1);
                        return true;
                    }
                    if (mx >= pan_x + 287 && mx < pan_x + 363 && my >= 376 && my < 406) {
                        pickup_and_clamp_ground(ui, gr_c);
                        return true;
                    }
                }
            }
            if (ui->wheel_delta != 0 && ui->cont_zone == 2) {
                SoaItemSnap gr[6];
                uint32_t gr_c = soa_core_get_ground_items(gr, 6);
                if (gr_c > 6u) gr_c = 6u;
                if (gr_c > 0)
                    ui->ground_scroll_idx = move_focus(ui->ground_scroll_idx, gr_c,
                        ui->wheel_delta > 0 ? -1 : 1);
            }
            return true;
        }
        if (ui->active_panel != SOA_PANEL_NONE) {
            if (ui->active_panel == SOA_PANEL_SPELLBOOK) {
                SoaSpellSnap spells[30] = {0};
                uint8_t quick[4] = {0};
                uint32_t n = soa_core_get_spellbook(st->lang, spells, NULL, quick, NULL);
                if (n > 30) n = 30;
                if ((edge & SOA_IN_ESCAPE) || (nav & SOA_NAV_BACK)) { soa_ui_set_panel(ui, SOA_PANEL_NONE); return true; }
                int step = nav_step(nav, SOA_NAV_LEFT, SOA_NAV_RIGHT) + 6 * nav_step(nav, SOA_NAV_UP, SOA_NAV_DOWN);
                ui->spell_sel = move_focus(ui->spell_sel, n, step);
                bool activate = (nav & SOA_NAV_CONFIRM) || (edge & SOA_IN_CONFIRM);
                if (click && hit(mx, my, pan_x + 40, 90, 600, 250)) {
                    uint8_t selected = (uint8_t)(((my - 90) / 50) * 6 + (mx - pan_x - 40) / 100);
                    activate = selected == ui->spell_sel && ui->last_click_ms && ui->now_ms - ui->last_click_ms < 400;
                    ui->spell_sel = selected; ui->last_click_ms = ui->now_ms;
                }
                if (ui->spell_sel < n) {
                    SoaSpellSnap *s = &spells[ui->spell_sel];
                    bool de = st->lang == SOA_LANG_DE;
                    int slot = hotkey_row(edge);
                    if ((nav & SOA_NAV_X) && slot < 0) {
                        slot = 0;
                        for (int q = 0; q < 4; ++q) {
                            if (quick[q] != s->id) continue;
                            slot = (q + 1) % 4;
                            if (quick[slot] != s->id) break;
                        }
                    }
                    if (slot >= 0 && slot < 4 && s->learned) {
                        bool bound = soa_core_bind_quick_spell((uint8_t)slot, s->id);
                        ui_set_notice(ui, bound ? (de ? "Zauber zugewiesen" : "Spell bound")
                                                : (de ? "Zauber kann nicht zugewiesen werden" : "Cannot bind spell"));
                    } else if (activate) {
                        if (s->learned) { soa_core_set_active_spell(s->id); soa_ui_set_panel(ui, SOA_PANEL_NONE); }
                        else {
                            bool learned = soa_core_learn_spell(s->id);
                            ui_set_notice(ui, learned ? (de ? "Zauber gelernt" : "Spell learned")
                                                      : (de ? "Zauber kann nicht gelernt werden" : "Cannot learn spell"));
                        }
                    }
                }
                return true;
            }
            if ((edge & SOA_IN_ESCAPE) || (nav & SOA_NAV_BACK)) {
                if (ui->active_panel == SOA_PANEL_MODS && ui->mods_page) { ui->mods_page = 0; ui->panel_focus = 0; }
                else soa_ui_set_panel(ui, SOA_PANEL_NONE);
                return true;
            }
            if ((nav & SOA_NAV_BACK_BTN) != 0u) {
                soa_ui_set_panel(ui, ui->active_panel == SOA_PANEL_INVENTORY ? SOA_PANEL_NONE : SOA_PANEL_INVENTORY);
                return true;
            }
            if ((nav & SOA_NAV_START) != 0u) {
                soa_ui_set_panel(ui, ui->active_panel == SOA_PANEL_ESCAPE ? SOA_PANEL_NONE : SOA_PANEL_ESCAPE);
                return true;
            }
            uint8_t p = panel_from_edge(edge);
            if (p) {
                soa_ui_set_panel(ui, (p == ui->active_panel) ? SOA_PANEL_NONE : p);
                if (ui->active_panel == SOA_PANEL_JOURNAL) { ui->journal_scroll = 0; ui->journal_max_valid = false; }
                ui->mods_page = 0;
                ui->held_bp_idx = -1;
                return true;
            }
            if ((ui->active_panel == SOA_PANEL_INVENTORY || ui->active_panel == SOA_PANEL_STATS) && click &&
                mx >= 530 + pan_x && mx <= 665 + pan_x && my >= 415 && my <= 475) {
                soa_ui_set_panel(ui, SOA_PANEL_NONE);
                ui->held_bp_idx = -1;
                return true;
            }
            if (ui->active_panel == SOA_PANEL_JOURNAL && click &&
                mx >= 100 + pan_x && mx < 300 + pan_x && my >= 430 && my < 466) {
                soa_ui_set_panel(ui, SOA_PANEL_NONE);
                return true;
            }
            if (ui->active_panel == SOA_PANEL_JOURNAL) {
                int step = nav_step(nav, SOA_NAV_UP, SOA_NAV_DOWN) + 6 * nav_step(nav, SOA_NAV_LB, SOA_NAV_RB);
                step -= ui->wheel_delta * 3;
                if (click && my >= 425 && my <= 468) {
                    if (mx >= pan_x + 350 && mx <= pan_x + 445) step -= 6;
                    if (mx >= pan_x + 450 && mx <= pan_x + 545) step += 6;
                }
                if (edge & SOA_IN_CHOICE_1) --step;
                if (edge & SOA_IN_CHOICE_2) ++step;
                ui->journal_scroll = move_scroll(ui->journal_scroll, step, journal_max_scroll_for(ui, st, vp_h));
                return true;
            }
            if (ui->active_panel == SOA_PANEL_STATS) {
                ui->panel_focus = move_focus(ui->panel_focus, 8, nav_step(nav, SOA_NAV_UP, SOA_NAV_DOWN));
                if (nav & (SOA_NAV_RIGHT | SOA_NAV_CONFIRM)) stats_train(ui, ui->panel_focus, false);
                if (nav & (SOA_NAV_LEFT | SOA_NAV_X)) stats_train(ui, ui->panel_focus, true);
                if (click || rclick) for (int r = 0; r < 8; ++r) {
                    int ry = r < 5 ? 104 + r * 24 : 248 + (r - 5) * 24;
                    if (my >= ry && my < ry + 22 && mx >= pan_x + 96 && mx <= pan_x + 220) {
                        if (rclick || mx <= pan_x + 126) stats_train(ui, (uint8_t)r, true);
                        else if (mx >= pan_x + 184) stats_train(ui, (uint8_t)r, false);
                    }
                }
                if (!click && !rclick) {
                    static const uint8_t map[4] = {0, 1, 5, 6};
                    int h = hotkey_row(edge);
                    if (h >= 0 && h < 4) stats_train(ui, map[h], false);
                    else if ((edge & SOA_IN_CONFIRM) && !(nav & SOA_NAV_CONFIRM)) stats_train(ui, ui->panel_focus, false);
                }
                return true;
            }
            int count = ui->active_panel == SOA_PANEL_RELIQUARY ? 4 :
                        ui->active_panel == SOA_PANEL_CRUCIBLE ? 6 :
                        ui->active_panel == SOA_PANEL_VAULT ? 2 :
                        ui->active_panel == SOA_PANEL_GAMBLE ? 1 :
                        ui->active_panel == SOA_PANEL_MODS ? (ui->mods_page ? 8 : 6) :
                        ui->active_panel == SOA_PANEL_ENDGAME ? 6 :
                        ui->active_panel == SOA_PANEL_ESCAPE ? 7 : 0;
            if (count) {
                ui->panel_focus = move_focus(ui->panel_focus, (uint32_t)count, nav_step(nav, SOA_NAV_UP, SOA_NAV_DOWN));
                if (ui->active_panel == SOA_PANEL_ESCAPE && (ui->panel_focus == 1 || ui->panel_focus == 2)) {
                    int step = nav_step(nav, SOA_NAV_LEFT, SOA_NAV_RIGHT);
                    if (step && ui->panel_focus == 1) {
                        ui->save_slot = (uint8_t)((ui->save_slot % 3 + 3 + step) % 3);
                        ui->save_slot_unassigned = false;
                    }
                    else if (step && ui->panel_focus == 2) {
                        ui->load_slot = (uint8_t)((ui->load_slot % 4 + 4 + step) % 4);
                        ui->load_slot_explicit = true;
                    }
                }
                if (ui->active_panel == SOA_PANEL_ESCAPE && rclick && mx >= 40 && mx < vp_w - 40) {
                    int rrow = click_row(my, 140, 30, 24, count);
                    if (rrow == 1) {
                        ui->save_slot = (uint8_t)((ui->save_slot + 1) % 3);
                        ui->save_slot_unassigned = false;
                    }
                    else if (rrow == 2) {
                        ui->load_slot = (uint8_t)((ui->load_slot + 1) % 4);
                        ui->load_slot_explicit = true;
                    }
                }
                if (nav & SOA_NAV_CONFIRM) { activate_panel_row(ui, st, ui->panel_focus, out_want_quit); return true; }
            }
            int row = -1;
            if (!click && (edge & SOA_IN_CHOICE_1)) row = 0;
            else if (!click && (edge & SOA_IN_CHOICE_2)) row = 1;
            else if (!click && (edge & SOA_IN_CHOICE_3)) row = 2;
            else if (!click && (edge & SOA_IN_CHOICE_4)) row = 3;
            else if (!click && (edge & SOA_IN_SKILL_1)) row = 4;
            else if (!click && (edge & SOA_IN_SKILL_2)) row = 5;
            else if (!click && (edge & SOA_IN_SKILL_3)) row = 6;
            else if (!click && (edge & SOA_IN_SKILL_4)) row = 7;
            else if (click && mx >= 40 && mx < vp_w - 40) {
                row = click_row(my, 140, 30, 24, count);
                if (ui->active_panel == SOA_PANEL_ESCAPE && (row == 1 || row == 2) && mx >= vp_w - 116) {
                    int step = mx < vp_w - 78 ? -1 : 1;
                    if (row == 1) {
                        ui->save_slot = (uint8_t)((ui->save_slot + 3 + step) % 3);
                        ui->save_slot_unassigned = false;
                    }
                    else {
                        ui->load_slot = (uint8_t)((ui->load_slot + 4 + step) % 4);
                        ui->load_slot_explicit = true;
                    }
                    return true;
                }
            } else if (!click && (edge & SOA_IN_CONFIRM) && !(nav & SOA_NAV_CONFIRM)) row = ui->panel_focus;

            if (row >= 0 && row < count) activate_panel_row(ui, st, row, out_want_quit);
            if (ui->active_panel == SOA_PANEL_INVENTORY) {
                if (nav) {
                    if (nav & (SOA_NAV_CONFIRM | SOA_NAV_X)) ui->held_bp_idx = -1;
                    SoaItemSnap bp[120], eq[17], gr_items[6];
                    uint32_t bp_c = soa_core_get_backpack_items(bp, 120);
                    uint32_t gr_count = soa_core_get_ground_items(gr_items, 6);
                    if (bp_c > 120) bp_c = 120;
                    if (gr_count > 6) gr_count = 6;
                    soa_core_get_equip_items(eq);
                    uint8_t slots[17]; uint32_t eq_count = 0;
                    for (uint8_t i = 0; i < 17; ++i) if (eq[i].flags & 1u) slots[eq_count++] = i;
                    ui->inv_zone = move_focus(ui->inv_zone, 3, nav_step(nav, SOA_NAV_LB, SOA_NAV_RB));
                    if (nav & (SOA_NAV_LB | SOA_NAV_RB)) ui->inv_focus = 0;
                    int step = nav_step(nav, SOA_NAV_UP | SOA_NAV_LEFT, SOA_NAV_DOWN | SOA_NAV_RIGHT);
                    uint32_t n = ui->inv_zone == 0 ? bp_c : ui->inv_zone == 1 ? eq_count : gr_count;
                    if (ui->inv_zone == 2) ui->ground_scroll_idx = move_focus(ui->ground_scroll_idx, n, step);
                    else ui->inv_focus = move_focus(ui->inv_focus, n, step);
                    if ((nav & SOA_NAV_CONFIRM) && n) {
                        if (ui->inv_zone == 0) soa_core_inv_equip_backpack(ui->inv_focus);
                        else if (ui->inv_zone == 1) soa_core_inv_unequip_slot(slots[ui->inv_focus]);
                        else pickup_and_clamp_ground(ui, n);
                    } else if ((nav & SOA_NAV_X) && ui->inv_zone == 0 && bp_c) {
                        soa_core_inv_drop_backpack(ui->inv_focus);
                    } else if (!(nav & (SOA_NAV_CONFIRM | SOA_NAV_X)) && (nav & SOA_NAV_Y)) {
                        soa_core_weapon_swap();
                    }
                    clamp_inv_focus(ui);
                }
                SoaItemSnap gr[6];
                uint32_t gr_c = soa_core_get_ground_items(gr, 6);
                if (gr_c > 6u) gr_c = 6u;
                if (ui->wheel_delta != 0 && gr_c > 0)
                    ui->ground_scroll_idx = move_focus(ui->ground_scroll_idx, gr_c, ui->wheel_delta > 0 ? -1 : 1);
                if (click) {
                    if (gr_c > 0 && mx >= pan_x + 258 && mx <= pan_x + 275 && my >= 390 && my <= 416) {
                        ui->ground_scroll_idx = move_focus(ui->ground_scroll_idx, gr_c, -1);
                        return true;
                    }
                    if (gr_c > 0 && mx >= pan_x + 340 && mx <= pan_x + 368 && my >= 390 && my <= 416) {
                        ui->ground_scroll_idx = move_focus(ui->ground_scroll_idx, gr_c, 1);
                        return true;
                    }
                    if (mx >= pan_x + 276 && mx < pan_x + 340 && my >= 390 && my < 416) {
                        if (ui->held_bp_idx >= 0) {
                            soa_core_inv_drop_backpack((uint8_t)ui->held_bp_idx);
                            clamp_inv_focus(ui);
                            ui->held_bp_idx = -1;
                        } else if (gr_c > 0) {
                            pickup_and_clamp_ground(ui, gr_c);
                        }
                        return true;
                    }
                }
                if (click && mx >= pan_x + 24 && mx < pan_x + 270 && my >= 434 && my < 468) {
                    soa_core_weapon_swap();
                    clamp_inv_focus(ui);
                    return true;
                }
                static const int32_t slot_xy[17][2] = {{298,272},{602,272},{298,200},{347,111},{324,144},{364,144},{392,384},{518,384},{449,384},{552,144},{588,326},{602,114},{602,200},{449,48},{449,48},{378,222},{520,206}};
                if (ui->held_bp_idx >= 0) {
                    if (rclick) {
                        ui->held_bp_idx = -1;
                        return true;
                    }
                    if (click) {
                        SoaItemSnap bp[120];
                        uint32_t bp_c = soa_core_get_backpack_items(bp, 120);
                        if (bp_c > 120u) bp_c = 120u;
                        if ((uint32_t)ui->held_bp_idx >= bp_c) {
                            ui->held_bp_idx = -1;
                            return true;
                        }
                        const int32_t bx0 = pan_x + 21, by0 = 57, bx1 = pan_x + 237, by1 = 421;
                        if (mx >= bx0 && mx < bx1 && my >= by0 && my < by1) {
                            int32_t hw = (int32_t)(bp[ui->held_bp_idx].inv_w ? bp[ui->held_bp_idx].inv_w : 1u);
                            int32_t hh = (int32_t)(bp[ui->held_bp_idx].inv_h ? bp[ui->held_bp_idx].inv_h : 1u);
                            if (hw > 12) hw = 12;
                            if (hh > 14) hh = 14;
                            int32_t gx = (mx - bx0) / 18, gy = (my - by0) / 26;
                            if (gx > 12 - hw) gx = 12 - hw;
                            if (gy > 14 - hh) gy = 14 - hh;
                            if (gx == (int32_t)bp[ui->held_bp_idx].slot_or_x &&
                                gy == (int32_t)bp[ui->held_bp_idx].grid_y) {
                                soa_core_inv_equip_backpack((uint8_t)ui->held_bp_idx);
                                clamp_inv_focus(ui);
                            } else {
                                soa_core_inv_move_backpack((uint8_t)ui->held_bp_idx, (uint8_t)gx, (uint8_t)gy);
                            }
                            ui->held_bp_idx = -1;
                            return true;
                        }
                        for (int s = 0; s < 17; ++s) {
                            int32_t dx = mx - (pan_x + slot_xy[s][0]);
                            int32_t dy = my - slot_xy[s][1];
                            if (dx >= -24 && dx <= 24 && dy >= -26 && dy <= 26) {
                                soa_core_inv_equip_backpack((uint8_t)ui->held_bp_idx);
                                clamp_inv_focus(ui);
                                ui->held_bp_idx = -1;
                                return true;
                            }
                        }
                        ui->held_bp_idx = -1;
                        return true;
                    }
                }
                if (click || rclick) {
                    SoaItemSnap bp[120];
                    uint32_t bp_c = soa_core_get_backpack_items(bp, 120);
                    if (bp_c > 120u) bp_c = 120u;
                    for (uint32_t i = 0; i < bp_c; ++i) {
                        int32_t bx = pan_x + 21 + (int32_t)bp[i].slot_or_x * 18, by = 57 + (int32_t)bp[i].grid_y * 26;
                        int32_t bw = (int32_t)(bp[i].inv_w ? bp[i].inv_w : 1u) * 18, bh = (int32_t)(bp[i].inv_h ? bp[i].inv_h : 1u) * 26;
                        if (mx >= bx && mx < bx + bw && my >= by && my < by + bh) {
                            if (rclick) {
                                soa_core_inv_drop_backpack((uint8_t)i);
                                clamp_inv_focus(ui);
                            } else ui->held_bp_idx = (int16_t)i;
                            return true;
                        }
                    }
                }
                if (click) {
                    SoaItemSnap eq[17];
                    soa_core_get_equip_items(eq);
                    for (int s = 16; s >= 0; --s) if ((eq[s].flags & 1u) != 0) {
                        int32_t dx = mx - (pan_x + slot_xy[s][0]);
                        int32_t dy = my - slot_xy[s][1];
                        if (dx >= -20 && dx <= 20 && dy >= -22 && dy <= 22) {
                            soa_core_inv_unequip_slot((uint8_t)s);
                            clamp_inv_focus(ui);
                            return true;
                        }
                    }
                }
                if (edge & SOA_IN_WEAPON_SWAP) {
                    soa_core_weapon_swap();
                    clamp_inv_focus(ui);
                    return true;
                }
                return true;
            }
            return true;
        } else {
            if (nav & SOA_NAV_CONFIRM) {
                if (st->combat_on || !soa_core_interact_nearest()) soa_core_attack_nearest();
            }
            if (nav & SOA_NAV_X) soa_core_attack_nearest();
            if (nav & SOA_NAV_Y) soa_core_interact_nearest();
            if (nav & (SOA_NAV_CONFIRM | SOA_NAV_Y)) {
                if (soa_core_is_merchant_open()) soa_ui_set_panel(ui, SOA_PANEL_MERCHANT);
                if (soa_core_is_container_open()) soa_ui_set_panel(ui, SOA_PANEL_CONTAINER);
            }
            if (nav & SOA_NAV_BACK) soa_ui_post_action(st->paused ? SOA_IN_PAUSE : SOA_IN_COMBAT);
            if (nav & SOA_NAV_LB) soa_core_weapon_swap();
            if (nav & SOA_NAV_RB) soa_ui_post_action(SOA_IN_PAUSE);
            if (nav & SOA_NAV_START) soa_ui_set_panel(ui, SOA_PANEL_ESCAPE);
            if (nav & SOA_NAV_BACK_BTN) soa_ui_set_panel(ui, SOA_PANEL_INVENTORY);
            if (ui->active_panel != SOA_PANEL_NONE) return true;
            int touch = click ? touch_bar_btn_hit(ui, vp_w, vp_h, mx, my) : -1;
            if (touch >= 0) {
                static const uint32_t actions[5] = {
                    SOA_IN_PAUSE, SOA_IN_COMBAT, SOA_IN_WEAPON_SWAP, SOA_IN_INTERACT, SOA_IN_CAST
                };
                if (touch < 5) soa_ui_post_action(actions[touch]);
                else soa_ui_set_panel(ui, touch == 5 ? SOA_PANEL_INVENTORY : SOA_PANEL_DISPLAY);
                return true;
            }
            uint8_t p = panel_from_edge(edge);
            if (p) {
                soa_ui_set_panel(ui, p);
                if (p == SOA_PANEL_JOURNAL) { ui->journal_scroll = 0; ui->journal_max_valid = false; }
                ui->mods_page = 0;
                return true;
            }
            if (edge & SOA_IN_ESCAPE) {
                soa_ui_set_panel(ui, SOA_PANEL_ESCAPE);
                return true;
            }
            if (edge & SOA_IN_INTERACT) {
                soa_core_interact_nearest();
                if (soa_core_is_merchant_open() != 0) soa_ui_set_panel(ui, SOA_PANEL_MERCHANT);
                if (soa_core_is_container_open() != 0) soa_ui_set_panel(ui, SOA_PANEL_CONTAINER);
                return true;
            }
            if (edge & SOA_IN_CLASS_SWITCH) {
                soa_core_trigger_campaign_action(2, (uint32_t)((st->hero_class + 1) % 3));
                return true;
            }
            if (click && !st->paused && mx >= 0 && mx < vp_w && my >= 0 && my < vp_h) {
                int32_t cam_x = ui->has_cam_override ? ui->cam_x : ui_clamp_i32((int64_t)st->player_x - layout.world_w / 2);
                int32_t cam_y = ui->has_cam_override ? ui->cam_y : ui_clamp_i32((int64_t)st->player_y - layout.world_h / 2);
                int32_t wx = ui_clamp_i32((int64_t)cam_x + mx);
                int32_t wy = ui_clamp_i32((int64_t)cam_y + my);
                ui->last_click_wx = wx;
                ui->last_click_wy = wy;
                ui->last_click_ms = ui->now_ms;
                if (!soa_core_interact_at(wx, wy)) {
                    bool interacted = false;
                    if (ui->input_source == SOA_INPUT_SRC_TOUCH) {
                        SoaEntitySnap ents[128];
                        uint32_t ecnt = soa_core_get_entities(ents, 128u);
                        const uint8_t *fog_ptr = NULL;
                        uint16_t fog_w = 0, fog_h = 0;
                        soa_core_get_fog_grid(&fog_ptr, &fog_w, &fog_h);
                        bool tried[128] = {false};
                        for (uint32_t attempt = 0; attempt < 8u; ++attempt) {
                        int64_t best = 96 * 96 + 1;
                        uint32_t best_i = 128u;
                        for (uint32_t i = 0; i < ecnt && i < 128u; ++i) {
                            const SoaEntitySnap *e = &ents[i];
                            if (tried[i]) continue;
                            if (!((e->kind == 3 && e->hp > 0) || e->kind == 2 || e->kind == 5 || e->kind == 6)) continue;
                            uint8_t fog;
                            if (e->x < 0 || e->y < 0) fog = 0u;
                            else if (!fog_ptr || !fog_w || !fog_h) fog = 2u;
                            else {
                                int32_t sx = e->x / 32, sy = e->y / 16;
                                fog = (sx >= 0 && sy >= 0 && sx < (int32_t)fog_w && sy < (int32_t)fog_h)
                                    ? fog_ptr[(size_t)sy * (size_t)fog_w + (size_t)sx] : 0u;
                            }
                            if (fog < 1u || (e->kind == 3 && e->hp > 0 && fog < 2u)) continue;
                            int64_t dx = (int64_t)e->x - wx, dy = (int64_t)e->y - wy;
                            if (dx < -96 || dx > 96 || dy < -96 || dy > 96) continue;
                            int64_t d2 = dx * dx + dy * dy;
                            if (d2 < best) { best = d2; best_i = i; }
                        }
                        if (best_i == 128u) break;
                        tried[best_i] = true;
                        if (soa_core_interact_at(ents[best_i].x, ents[best_i].y)) {
                            interacted = true;
                            break;
                        }
                        }
                    }
                    if (!interacted) soa_core_move_to(wx, wy);
                }
                if (soa_core_is_container_open() != 0) soa_ui_set_panel(ui, SOA_PANEL_CONTAINER);
                return true;
            }
            return (edge & (SOA_IN_SAVE | SOA_IN_LOAD | SOA_IN_LANG_TOGGLE)) != 0;
        }
    }
    return false;
}

static void draw_hud(const SoaUiState *ui, const SoaPakMapping *pak, const SoaCoreState *st,
                     int32_t sb_x, int32_t bb_x, uint16_t *fb_rgb565, int32_t fb_stride,
                     int32_t game_w, int32_t fb_h, unsigned spell, const char *msg,
                     uint8_t tab_hover_mask, bool seam_probe) {
    const bool de = st->lang == 1;
    draw_hud_flank(ui, pak, st->lang, fb_rgb565, fb_stride, fb_h, 0, bb_x, seam_probe);
    soa_ui_draw_bmp_bilingual(pak, st->lang, "sidebar.bmp", sb_x, 0, fb_rgb565, fb_stride, fb_h, game_w, fb_h);
    soa_ui_draw_bmp_bilingual(pak, st->lang, "bottombar.bmp", bb_x, 486, fb_rgb565, fb_stride, fb_h, game_w, fb_h);

    soa_lvl_draw_hero_portrait(pak, st, sb_x + 63, 66, sb_x + 19, 0, sb_x + 107, 118, fb_rgb565, fb_stride, fb_h);
    if (!seam_probe) {
        soa_bmp_font_set_alpha(170);
        soa_bmp_font_draw(pak, st->lang, SOA_BFNT_13, sb_x + 24, 108,
                          ui->hero_name[0] ? ui->hero_name : (de ? "Held" : "Hero"), 0xFFFF,
                          fb_rgb565, fb_stride, fb_h, sb_x + 24, 108, sb_x + 107, 134);
        soa_bmp_font_set_alpha(255);
    }
    if (st->combat_on != 0) {
        soa_bmp_blit(pak, "interface/combat.bmp", sb_x + 21, 0, fb_rgb565, fb_stride, fb_h,
                     sb_x, 0, game_w, 486, false, -1);
    }
    if (st->max_mana > 0 && st->mana < st->max_mana) {
        int64_t empty = 80 * ((int64_t)st->max_mana - st->mana) / st->max_mana;
        int32_t drain_h = empty < 0 ? 0 : empty > 80 ? 80 : (int32_t)empty;
        soa_bmp_blit_subrect(pak, "interface/mana.bmp", 0, 0, 78, drain_h, sb_x + 16, 134,
                             fb_rgb565, fb_stride, fb_h, sb_x, 0, game_w, 486, false, -1);
    }
    if (st->max_hp > 0 && st->hp < st->max_hp) {
        int64_t empty = 107 * ((int64_t)st->max_hp - st->hp) / st->max_hp;
        int32_t wound_h = empty < 0 ? 0 : empty > 107 ? 107 : (int32_t)empty;
        soa_bmp_blit_subrect(pak, "interface/health.bmp", 0, 0, 52, wound_h, sb_x + 26, 248,
                             fb_rgb565, fb_stride, fb_h, sb_x, 0, game_w, 486, false, -1);
    }
    if (seam_probe) return;

    static const char *const spells_en[4] = {"Frost", "Fire", "Heal", "Shad."};
    static const char *const spells_de[4] = {"Eis", "Feuer", "Heil", "Schat."};
    soa_bmp_font_draw_centered(pak, st->lang, SOA_BFNT_MEGA_TINY, bb_x + 332, bb_x + 378, 550,
                               de ? spells_de[spell - 1] : spells_en[spell - 1], 0xFFFF,
                               fb_rgb565, fb_stride, fb_h, bb_x + 332, 550, bb_x + 378, 570);
    soa_bmp_font_set_alpha(170);
    soa_bmp_font_draw_wrapped(pak, st->lang, SOA_BFNT_13, bb_x + 402, bb_x + 590, 514, 580, msg,
                             0xFFFF, fb_rgb565, fb_stride, fb_h, bb_x + 396, 504, bb_x + 596, 582);
    soa_bmp_font_set_alpha(255);
    if (st->ruleset != 0) {
        static const char *const tabs_en[8] = {
            "Rel", "Cru", "Vlt", "Gmb",
            "Mod", "End", "Save", "Load"
        };
        static const char *const tabs_de[8] = {
            "Rel", "Cru", "Vlt", "Gmb",
            "Mod", "End", "Sp.", "Lad."
        };
        const char *const *tabs = (st->lang == 1) ? tabs_de : tabs_en;
        static const uint8_t panels[8] = {
            SOA_PANEL_RELIQUARY, SOA_PANEL_CRUCIBLE, SOA_PANEL_VAULT,
            SOA_PANEL_GAMBLE, SOA_PANEL_MODS, SOA_PANEL_ENDGAME,
            SOA_PANEL_NONE, SOA_PANEL_NONE
        };
        for (int32_t i = 0; i < 8; ++i) {
            int32_t x = bb_x + 140 + (i % 4) * 44;
            int32_t y = 514 + (i / 4) * 32;
            bool active = panels[i] != SOA_PANEL_NONE && ui->active_panel == panels[i];
            ui_outline(fb_rgb565, fb_stride, fb_h, x, y, 42, 26,
                       active || (tab_hover_mask & (1u << i)) ? 0xFFE0 : 0x5288);
            soa_bmp_font_draw_centered(pak, st->lang, SOA_BFNT_MEGA_TINY, x + 1, x + 41, y + 6,
                                      tabs[i], 0x5288, fb_rgb565, fb_stride, fb_h, x + 1, y + 1, x + 41, y + 25);
        }
    }
}

enum {
    HUD_SEAM_Y = 486,
    HUD_RIGHT_SEAM_MAX_W = 20,
    HUD_BOTTOM_SEAM_MAX_H = 25,
    HUD_CACHE_MAX_W = 1064,
    HUD_SEAM_COLORKEY = 0xF81F
};

static uint16_t g_hud_right_seam[HUD_SEAM_Y * HUD_RIGHT_SEAM_MAX_W];
static uint16_t g_hud_bot_seam[HUD_BOTTOM_SEAM_MAX_H * HUD_CACHE_MAX_W];
static uint16_t g_hud_world_right[HUD_SEAM_Y * HUD_RIGHT_SEAM_MAX_W];
static uint16_t g_hud_world_bot[HUD_BOTTOM_SEAM_MAX_H * HUD_CACHE_MAX_W];

typedef struct {
    const uint8_t *pak_base;
    uint64_t mapping_gen;
    int32_t fb_stride, game_w, fb_h;
    uint8_t lang, hero_class, combat_on;
    int32_t hp, max_hp, mana, max_mana;
    uint8_t active_spell;
    uint16_t chapter_id;
    uint32_t cur_map_idx, cur_map_name_str_id;
    uint8_t ruleset, active_panel, input_source, disp_aspect, weapon_swapped;
    uint16_t player_tint;
    uint8_t tab_hover_mask;
    SoaHeroAppearance app;
    uint32_t rig_layers[17];
    char hero_name[25], status_buf[160], ui_notice[128];
} SoaHudKey;

static struct {
    bool valid;
    bool prev_cursor_dirty;
    uint16_t *last_fb;
    SoaHudKey key;
} g_hud_cache;

void soa_ui_invalidate_hud_cache(void) {
    g_hud_cache.valid = false;
}

static bool render_hud(const SoaUiState *ui, const SoaPakMapping *pak, const SoaCoreState *st,
                       UiLayout layout, uint16_t *fb_rgb565, int32_t fb_stride,
                       int32_t game_w, int32_t fb_h) {
    unsigned spell = soa_core_get_active_spell();
    if (spell < 1) spell = 1;
    if (spell > 4) spell = 4;

    SoaHudKey key;
    memset(&key, 0, sizeof(key));
    soa_core_get_status_msg(st->lang, key.status_buf, sizeof(key.status_buf));
    char chapter[128];
    uint32_t map_len = 0;
    const char *map = soa_pak_string_ptr(pak, st->cur_map_name_str_id,
                                        st->lang == 1 ? SOA_LANG_DE : SOA_LANG_EN, &map_len);
    if (map && map_len) {
        int name_len = map_len > 96u ? 96 : (int)map_len;
        snprintf(chapter, sizeof(chapter), "Ch.%u %.*s", (unsigned)st->chapter_id, name_len, map);
    } else {
        snprintf(chapter, sizeof(chapter), "Ch.%u Map %u",
                 (unsigned)st->chapter_id, (unsigned)st->cur_map_idx);
    }
    const char *msg = ui->ui_notice[0] ? ui->ui_notice : key.status_buf[0] ? key.status_buf : chapter;

    uint8_t tab_hover_mask = 0;
    if (st->ruleset != 0) {
        for (int32_t i = 0; i < 8; ++i) {
            int32_t x = layout.bb_x + 140 + (i % 4) * 44;
            int32_t y = 514 + (i / 4) * 32;
            if (ui_hover(ui, x, y, 42, 26)) tab_hover_mask |= (uint8_t)(1u << i);
        }
    }

    const int32_t right_w = layout.world_w - layout.sb_x;
    const int32_t bottom_h = layout.world_h - HUD_SEAM_Y;
    if (game_w > HUD_CACHE_MAX_W || fb_h < 600 ||
        right_w <= 0 || right_w > HUD_RIGHT_SEAM_MAX_W ||
        bottom_h <= 0 || bottom_h > HUD_BOTTOM_SEAM_MAX_H) {
        soa_ui_invalidate_hud_cache();
        draw_hud(ui, pak, st, layout.sb_x, layout.bb_x, fb_rgb565, fb_stride, game_w, fb_h,
                 spell, msg, tab_hover_mask, false);
        return true;
    }

    key.pak_base = pak->base;
    key.mapping_gen = pak->mapping_gen;
    key.fb_stride = fb_stride;
    key.game_w = game_w;
    key.fb_h = fb_h;
    key.lang = st->lang;
    key.hero_class = st->hero_class;
    key.combat_on = st->combat_on;
    key.hp = st->hp;
    key.max_hp = st->max_hp;
    key.mana = st->mana;
    key.max_mana = st->max_mana;
    key.active_spell = (uint8_t)spell;
    key.chapter_id = st->chapter_id;
    key.cur_map_idx = st->cur_map_idx;
    key.cur_map_name_str_id = st->cur_map_name_str_id;
    key.ruleset = st->ruleset;
    key.active_panel = ui->active_panel;
    key.input_source = ui->input_source;
    key.disp_aspect = ui->disp_aspect;
    key.weapon_swapped = st->weapon_swapped;
    key.player_tint = st->player_tint;
    key.tab_hover_mask = tab_hover_mask;
    soa_lvl_get_hero_appearance(&key.app);
    soa_core_get_hero_rig_layers(key.rig_layers);
    memcpy(key.hero_name, ui->hero_name, strnlen(ui->hero_name, sizeof(key.hero_name)));
    memcpy(key.ui_notice, ui->ui_notice, strnlen(ui->ui_notice, sizeof(key.ui_notice)));

    const struct {
        uint16_t *fb, *seam, *world;
        size_t width, height;
    } strips[] = {
        {fb_rgb565 + layout.sb_x, g_hud_right_seam, g_hud_world_right, (size_t)right_w, HUD_SEAM_Y},
        {fb_rgb565 + (size_t)HUD_SEAM_Y * fb_stride, g_hud_bot_seam, g_hud_world_bot,
         (size_t)game_w, (size_t)bottom_h}
    };
    const bool hit = g_hud_cache.valid && !g_hud_cache.prev_cursor_dirty &&
                     g_hud_cache.last_fb == fb_rgb565 &&
                     memcmp(&key, &g_hud_cache.key, sizeof(key)) == 0;
    if (hit) {
        for (size_t i = 0; i < sizeof(strips) / sizeof(strips[0]); ++i) {
            for (size_t y = 0; y < strips[i].height; ++y) {
                uint16_t *row = strips[i].fb + y * fb_stride;
                const uint16_t *seam = strips[i].seam + y * strips[i].width;
                for (size_t x = 0; x < strips[i].width; ++x) {
                    if (seam[x] != HUD_SEAM_COLORKEY) row[x] = seam[x];
                }
            }
        }
        return false;
    }

    /* Mark the world overlap before drawing, then restore pixels left transparent. */
    for (size_t i = 0; i < sizeof(strips) / sizeof(strips[0]); ++i) {
        for (size_t y = 0; y < strips[i].height; ++y) {
            uint16_t *row = strips[i].fb + y * fb_stride;
            uint16_t *world = strips[i].world + y * strips[i].width;
            memcpy(world, row, strips[i].width * sizeof(*row));
            for (size_t x = 0; x < strips[i].width; ++x) row[x] = HUD_SEAM_COLORKEY;
        }
    }
    draw_hud(ui, pak, st, layout.sb_x, layout.bb_x, fb_rgb565, fb_stride, game_w, fb_h,
             spell, msg, tab_hover_mask, false);
    for (size_t i = 0; i < sizeof(strips) / sizeof(strips[0]); ++i) {
        for (size_t y = 0; y < strips[i].height; ++y) {
            uint16_t *row = strips[i].fb + y * fb_stride;
            uint16_t *seam = strips[i].seam + y * strips[i].width;
            const uint16_t *world = strips[i].world + y * strips[i].width;
            memcpy(seam, row, strips[i].width * sizeof(*row));
            for (size_t x = 0; x < strips[i].width; ++x) {
                if (seam[x] == HUD_SEAM_COLORKEY) row[x] = world[x];
            }
        }
    }

    memcpy(&g_hud_cache.key, &key, sizeof(key));
    g_hud_cache.valid = true;
    g_hud_cache.prev_cursor_dirty = false;
    g_hud_cache.last_fb = fb_rgb565;
    return true;
}

void soa_ui_render_strided(SoaUiState *ui, const SoaPakMapping *pak, const SoaCoreState *st, const SoaEntitySnap *entities, uint32_t entity_count, void *scratch_mem, size_t scratch_bytes, uint16_t *fb_rgb565, int32_t fb_stride, int32_t game_w, int32_t fb_h) {
    if (!ui || !pak || !st || !fb_rgb565 || game_w <= 0 || fb_h <= 0) return;
    g_ui_pak = pak;
    ui->fb_w = game_w;
    ui->fb_h = fb_h;
    ui->frame_counter++;
    if (ui->ui_notice_ticks > 0 && --ui->ui_notice_ticks == 0) ui->ui_notice[0] = '\0';
    ui->cnv_vis_count = 0;
    ui->hud_redrawn = false;
    const UiLayout layout = in_game_layout(game_w, fb_h);
    if (st->screen_mode != SOA_SCREEN_IN_GAME || !layout.hud_vis) soa_ui_invalidate_hud_cache();
    if (st->screen_mode != SOA_SCREEN_IN_GAME) {
        soa_fill_rect_rgb565(fb_rgb565, fb_stride, fb_h, 0, 0, game_w, fb_h, 0x0000);
    }

    static bool ids_loaded = false;
    static uint32_t sword_id = SOA_INVALID_ASSET_ID;
    static uint32_t bow_id = SOA_INVALID_ASSET_ID;
    static uint32_t shield_id = SOA_INVALID_ASSET_ID;
    static uint32_t armor_plate = SOA_INVALID_ASSET_ID;
    static uint32_t armor_tunic = SOA_INVALID_ASSET_ID;
    if (!ids_loaded) {
        sword_id = soa_pak_find_asset_by_name(pak, "artlib/resources/engine/layeredimages/humanmalelayers/bastardsword.pox");
        bow_id = soa_pak_find_asset_by_name(pak, "artlib/resources/engine/layeredimages/humanmalelayers/huntingbow.pox");
        if (bow_id == SOA_INVALID_ASSET_ID) {
            bow_id = soa_pak_find_asset_by_name(pak, "artlib/resources/engine/layeredimages/humanmalelayers/bonebow.pox");
        }
        shield_id = soa_pak_find_asset_by_name(pak, "artlib/resources/engine/layeredimages/humanmalelayers/kshieldavalon.pox");
        armor_plate = soa_pak_find_asset_by_name(pak, "artlib/resources/engine/layeredimages/humanmalelayers/breastplate1.pox");
        armor_tunic = soa_pak_find_asset_by_name(pak, "artlib/resources/engine/layeredimages/humanmalelayers/brvhrttunic.pox");
        ids_loaded = true;
    }

    const uint8_t de = (st->lang == 1) ? 1u : 0u;
    const int32_t ox = menu_ox(ui);

    if (st->screen_mode == SOA_SCREEN_MAIN_MENU) {
        soa_ui_draw_bmp_bilingual(pak, st->lang, "gmainmenublank.bmp", ox, 0, fb_rgb565, fb_stride, fb_h, game_w, fb_h);
        soa_ui_draw_bmp_bilingual(pak, st->lang, "gmainmenutext.bmp", ox + 106, 41, fb_rgb565, fb_stride, fb_h, game_w, fb_h);
        for (int32_t r = 0; r < 8; ++r) {
            int32_t y = 41 + r * 52;
            if ((ui_hover(ui, ox + 106, y, 582, 52) || ((ui->menu_keyboard_focus || ui->input_source == 1) && r == ui->menu_focus)) &&
                !soa_bmp_blit_subrect(pak, de ? "interface/german/gmainmenutextbttns.bmp"
                                            : "interface/english/gmainmenutextbttns.bmp",
                                      0, r * 52, 582, 52, ox + 106, y,
                                      fb_rgb565, fb_stride, fb_h, 0, 0, game_w, fb_h, false, 0xF81F)) {
                soa_bmp_blit_subrect(pak, "interface/english/gmainmenutextbttns.bmp",
                                     0, r * 52, 582, 52, ox + 106, y,
                                     fb_rgb565, fb_stride, fb_h, 0, 0, game_w, fb_h, false, 0xF81F);
            }
        }
        static const char *const slot_tags[4] = {"1", "2", "3", "Auto"};
        uint8_t ls = cached_main_load_slot(ui);
        uint8_t ss = ui->save_slot < 3 ? ui->save_slot : 0;
        char slot_line[64];
        for (int i = 0; i < (ui->has_active_game ? 2 : 1); ++i) {
            int32_t x = ox + 590, y = 41 + (i + 1) * 52 + 14;
            bool hover = ui_hover(ui, x, y, 98, 24);
            soa_draw_box_border_rgb565(fb_rgb565, fb_stride, fb_h, x, y, 98, 24, hover ? 0xE6D3u : 0x5A26u, 0xFEA0u);
            snprintf(slot_line, sizeof(slot_line), "[< %s >]", i && ui->save_slot_unassigned ? "?" : slot_tags[i ? ss : ls]);
            soa_bmp_font_draw_centered(pak, st->lang, SOA_BFNT_TINY_GOLD, x, x + 98, y + 6, slot_line, 0xFFFF, fb_rgb565, fb_stride, fb_h, x, y, x + 98, y + 24);
        }
        for (int i = 0; i < (ui->has_active_game ? 2 : 1); ++i) {
            int32_t x, width;
            uint8_t slot;
            const char *label;
            if (i == 0) {
                x = ox + 100;
                width = 600;
                if (ui->has_active_game) width = 290;
                slot = ls;
                label = de ? "Laden" : "Load";
            } else {
                x = ox + 410;
                width = 290;
                slot = ss;
                label = de ? "Speichern" : "Save";
            }
            bool hover = ui_hover(ui, x, 504, width, 30);
            soa_draw_box_border_rgb565(fb_rgb565, fb_stride, fb_h, x, 504, width, 30, hover ? 0x8C6Bu : 0x4184u, 0xFEA0u);
            bool unassigned = i != 0 && ui->save_slot_unassigned;
            snprintf(slot_line, sizeof(slot_line), "<  %s [%s]%s  >", label, unassigned ? "?" : slot_tags[slot], !unassigned && (ui->slot_valid_mask & (1u << slot)) != 0 ? "*" : "");
            soa_bmp_font_draw_centered(pak, st->lang, SOA_BFNT_TINY_GOLD, x, x + width, 512, slot_line, 0xFFFF, fb_rgb565, fb_stride, fb_h, x, 504, x + width, 534);
        }
        soa_bmp_font_draw_centered(pak, st->lang, SOA_BFNT_TINY_GOLD, ox + 200, ox + 600, 564,
                                  de ? "L: DE/EN    F10: Anzeige    M: Mods" : "L: DE/EN    F10: Display    M: Mods", 0xFFFF,
                                  fb_rgb565, fb_stride, fb_h, ox, 556, game_w, 588);
        if (ui->input_source == 1) soa_bmp_font_draw_centered(pak, st->lang, SOA_BFNT_TINY_GOLD, ox + 200, ox + 600, 540, "Pad: Up/Down  A: Select  X: Display", 0xFFFF, fb_rgb565, fb_stride, fb_h, ox, 530, game_w, 556);
        if (ui->active_panel == SOA_PANEL_MODS || ui->active_panel == SOA_PANEL_DISPLAY || ui->active_panel == SOA_PANEL_HISTORY || ui->active_panel == SOA_PANEL_CREDITS) {
            soa_ui_render_panel_overlay(ui, pak, st, fb_rgb565, fb_stride, fb_h, game_w, fb_h);
        }
        goto draw_cursor;
    }

    if (st->screen_mode == SOA_SCREEN_CHAR_CREATE) {
        soa_ui_draw_bmp_bilingual(pak, st->lang, "charcreate.bmp", ox + 0, 0, fb_rgb565, fb_stride, fb_h, game_w, fb_h);
        SoaCoreState prev = *st;
        prev.hero_class = ui->sel_class;
        prev.ruleset = ui->sel_ruleset;
        prev.difficulty = ui->sel_diff;
        prev.combat_on = 0;
        sync_appearance(ui);
        soa_lvl_draw_hero_portrait(pak, &prev, ox + 188, 158, ox + 114, 93, ox + 262, 223, fb_rgb565, fb_stride, fb_h);
        static const uint8_t base_stats[3][8] = {
            {11, 9, 9, 7, 9, 2, 15, 5},
            {8, 12, 8, 12, 9, 4, 10, 14},
            {6, 8, 7, 10, 10, 16, 6, 6}
        };
        uint8_t cls = ui->sel_class < 3 ? ui->sel_class : 0;
        char tp_text[8];
        snprintf(tp_text, sizeof(tp_text), "%u", (unsigned)ui->create_tp);
        soa_bmp_font_draw_centered(pak, st->lang, SOA_BFNT_GOLD, ox + 416, ox + 456, 214,
                                  tp_text, 0xFFFF, fb_rgb565, fb_stride, fb_h, ox + 416, 214, ox + 456, 240);
        for (int32_t row = 0; row < 8; ++row) {
            char value[8];
            snprintf(value, sizeof(value), "%u", (unsigned)base_stats[cls][row] + (unsigned)ui->create_bonus[row]);
            int32_t y = 240 + row * 24;
            soa_bmp_font_draw_centered(pak, st->lang, SOA_BFNT_GOLD, ox + 416, ox + 456, y,
                                      value, 0xFFFF, fb_rgb565, fb_stride, fb_h, ox + 416, y, ox + 456, y + 24);
        }
        const char *cls_en[3] = { "1: Fighter", "2: Scout", "3: Magician" };
        const char *cls_de[3] = { "1: Kämpfer", "2: Kundschafter", "3: Magier" };
        char name[sizeof(ui->hero_name) + 2];
        snprintf(name, sizeof(name), "%s%s", ui->hero_name[0] ? ui->hero_name : (de ? "Held" : "Hero"), ui->char_name_editing ? "_" : "");
        soa_fill_rect_rgb565(fb_rgb565, fb_stride, fb_h, ox + 301, 92, 147, 28, 0x0000);
        soa_bmp_font_draw_centered(pak, st->lang, SOA_BFNT_GOLD, ox + 301, ox + 448, 96,
                                  name, 0xFFFF,
                                  fb_rgb565, fb_stride, fb_h, ox + 301, 92, ox + 448, 120);
        soa_fill_rect_rgb565(fb_rgb565, fb_stride, fb_h, ox + 300, 132, 148, 28, 0x0000);
        soa_bmp_font_draw_centered(pak, st->lang, SOA_BFNT_GOLD, ox + 300, ox + 448, 135,
                                  (de ? cls_de[cls] : cls_en[cls]) + 3, 0xFFFF,
                                  fb_rgb565, fb_stride, fb_h, ox + 300, 132, ox + 448, 160);
        for (int32_t i = 0; i < 3; ++i) {
            int32_t y = 172 + i * 34;
            uint16_t border = (ui->sel_class == (uint8_t)i || ui_hover(ui, ox + 496, y, 181, 28) || (ui->char_col == 2 && ui->char_row[2] == i)) ? 0xFFE0 : 0x0000;
            soa_draw_box_border_rgb565(fb_rgb565, fb_stride, fb_h, ox + 496, y, 181, 28, 0x0000, border);
            soa_bmp_font_draw_centered(pak, st->lang, SOA_BFNT_TINY_GOLD, ox + 498, ox + 675, y + 3,
                                      de ? cls_de[i] : cls_en[i], 0xFFFF,
                                      fb_rgb565, fb_stride, fb_h, ox + 498, y + 1, ox + 675, y + 27);
        }

        const char *rule_lbl = ui->sel_ruleset
            ? "4: ARPG+D2" : (de ? "4: Klassisch 2000" : "4: Classic 2000");
        soa_draw_box_border_rgb565(fb_rgb565, fb_stride, fb_h, ox + 496, 286, 181, 32, 0x0000,
                                 (ui_hover(ui, ox + 496, 286, 181, 32) || (ui->char_col == 2 && ui->char_row[2] == 3)) ? 0xFFE0 : 0x0000);
        soa_bmp_font_draw_centered(pak, st->lang, SOA_BFNT_TINY_GOLD, ox + 498, ox + 675, 291,
                                  rule_lbl, 0xFFFF, fb_rgb565, fb_stride, fb_h, ox + 498, 287, ox + 675, 317);

        const char *diff_en[3] = { "5: Siege", "5: Blood Siege", "5: Doom" };
        const char *diff_de[3] = { "5: Belagerung", "5: Blutbelagerung", "5: Untergang" };
        uint8_t d_idx = (ui->sel_diff < 3) ? ui->sel_diff : 0;
        soa_draw_box_border_rgb565(fb_rgb565, fb_stride, fb_h, ox + 496, 328, 181, 32, 0x0000,
                                 (ui_hover(ui, ox + 496, 328, 181, 32) || (ui->char_col == 2 && ui->char_row[2] == 4)) ? 0xFFE0 : 0x0000);
        soa_bmp_font_draw_centered(pak, st->lang, SOA_BFNT_TINY_GOLD, ox + 498, ox + 675, 333,
                                  de ? diff_de[d_idx] : diff_en[d_idx], 0xFFFF,
                                  fb_rgb565, fb_stride, fb_h, ox + 498, 329, ox + 675, 359);
        soa_draw_box_border_rgb565(fb_rgb565, fb_stride, fb_h, ox + 496, 374, 181, 34, 0x0000,
                                 (ui_hover(ui, ox + 496, 374, 181, 34) || (ui->char_col == 2 && ui->char_row[2] == 5)) ? 0xFFE0 : 0x0000);
        soa_bmp_font_draw_centered(pak, st->lang, SOA_BFNT_TINY_GOLD, ox + 498, ox + 675, 380,
                                  "Enter: Start", 0xFFFF, fb_rgb565, fb_stride, fb_h, ox + 498, 375, ox + 675, 407);
        static const int ay[5] = {240, 278, 318, 358, 400};
        static const int ah[5] = {35, 37, 37, 39, 39};
        static const uint16_t cloth_colors[6] = {0x001Fu, 0x6200u, 0x2104u, 0x0400u, 0xEF7Du, 0xFFE0u};
        static const uint16_t hair_colors[4] = {0xDE88u, 0x3143u, 0xA202u, 0x8410u};
        uint8_t shades[3] = {ui->shirt_color, ui->pants_color, ui->hair_color};
        for (int i = 0; i < 5; ++i) {
            if (i < 3) soa_fill_rect_rgb565(fb_rgb565, fb_stride, fb_h, ox + 114, ay[i] + 9, 10, 18, (i == 2 ? hair_colors[shades[i] % 4] : cloth_colors[shades[i] % 6]));
            if (ui_hover(ui, ox + 106, ay[i], 183, ah[i]) || (ui->char_col == 0 && ui->char_row[0] == i + 1))
                ui_outline(fb_rgb565, fb_stride, fb_h, ox + 106, ay[i], 183, ah[i], 0xFFE0);
        }
        for (int i = 0; i < 2; ++i) {
            int x = ox + (i ? 266 : 90);
            soa_draw_box_border_rgb565(fb_rgb565, fb_stride, fb_h, x, 146, 22, 24, 0x0000,
                (ui_hover(ui, x, 146, 22, 24) || (ui->char_col == 0 && ui->char_row[0] == 0)) ? 0xFFE0 : 0x5288);
            soa_bmp_font_draw_centered(pak, st->lang, SOA_BFNT_TINY_GOLD, x, x + 22, 149, i ? ">" : "<", 0xFFFF, fb_rgb565, fb_stride, fb_h, x, 146, x + 22, 170);
        }
        for (int i = 0; i < 2; ++i) {
            int y = i ? 130 : 90;
            if (ui_hover(ui, ox + 298, y, 173, 35) || (ui->char_col == 1 && ui->char_row[1] == i))
                ui_outline(fb_rgb565, fb_stride, fb_h, ox + 298, y, 173, 35, 0xFFE0);
        }
        for (int i = 0; i < 8; ++i) {
            int y = 240 + i * 24;
            for (int j = 0; j < 2; ++j) {
                int x = ox + (j ? 407 : 378), w = j ? 50 : 29;
                if (ui_hover(ui, x, y, w, 24) || (ui->char_col == 1 && ui->char_row[1] == i + 2))
                    ui_outline(fb_rgb565, fb_stride, fb_h, x, y, w, 24, 0xFFE0);
            }
        }
        if (ui_hover(ui, ox + 115, 445, 201, 61) || (ui->char_col == 0 && ui->char_row[0] == 6))
            ui_outline(fb_rgb565, fb_stride, fb_h, ox + 115, 445, 201, 61, 0xFFE0);
        if (ui_hover(ui, ox + 485, 445, 201, 61) || (ui->char_col == 2 && ui->char_row[2] == 5))
            ui_outline(fb_rgb565, fb_stride, fb_h, ox + 485, 445, 201, 61, 0xFFE0);
        static const char *const cloth[2][6] = {{"Blue", "Brown", "Dark", "Green", "White", "Yellow"}, {"Blau", "Braun", "Dunkel", "Grün", "Weiß", "Gelb"}};
        static const char *const hair[2][4] = {{"Light", "Dark", "Red", "Grey"}, {"Hell", "Dunkel", "Rot", "Grau"}};
        static const char *const style[2][4] = {{"Short", "Long", "Braid", "Bald"}, {"Kurz", "Lang", "Zopf", "Glatze"}};
        static const char *const beard[2][2] = {{"No", "Yes"}, {"Ohne", "Mit"}};
        char summary[160];
        snprintf(summary, sizeof(summary), de ? "Hemd %s  Hose %s  Haar %s  %s  Bart %s" : "Shirt %s  Pants %s  Hair %s  %s  Beard %s", cloth[de][ui->shirt_color % 6], cloth[de][ui->pants_color % 6], hair[de][ui->hair_color % 4], style[de][ui->hair_style % 4], beard[de][ui->beard % 2]);
        soa_bmp_font_draw_centered(pak, st->lang, SOA_BFNT_TINY_GOLD, ox + 40, ox + 760, 516, summary, 0xFFFF, fb_rgb565, fb_stride, fb_h, ox + 40, 516, ox + 760, 540);
        soa_bmp_font_draw_centered(pak, st->lang, SOA_BFNT_TINY_GOLD, ox + 40, ox + 760, 548, de ? "Pad: LB/RB Spalte  Steuerkreuz Auswahl  A ändern" : "Pad: LB/RB column  D-pad select  A change", 0xFFFF, fb_rgb565, fb_stride, fb_h, ox + 40, 548, ox + 760, 572);
        if (ui->active_panel == SOA_PANEL_DISPLAY)
            soa_ui_render_panel_overlay(ui, pak, st, fb_rgb565, fb_stride, fb_h, game_w, fb_h);
        goto draw_cursor;
    }

    const int32_t vp_w = layout.vp_w, vp_h = layout.vp_h;
    const int32_t world_w = layout.world_w, world_h = layout.world_h;
    uint32_t armor_id = (st->hero_class == 0) ? armor_plate : ((st->hero_class == 1) ? armor_tunic : SOA_INVALID_ASSET_ID);
    if (ui->render_view) {
        soa_lvl_render_world_ex(pak, st, entities, entity_count, sword_id, bow_id, shield_id, armor_id, scratch_mem, scratch_bytes, fb_rgb565, fb_stride, fb_h, world_w, world_h, ui->render_view);
    } else {
        soa_lvl_render_world(pak, st, entities, entity_count, sword_id, bow_id, shield_id, armor_id, scratch_mem, scratch_bytes, fb_rgb565, fb_stride, fb_h, world_w, world_h);
    }

    if (layout.hud_vis) {
        ui->hud_redrawn = render_hud(ui, pak, st, layout, fb_rgb565, fb_stride, game_w, fb_h);
    }

    if (st->screen_mode == SOA_SCREEN_IN_GAME && ui->active_panel == SOA_PANEL_NONE && !st->cnv_active &&
        game_w >= 640 && fb_h >= 480) {
        static uint16_t g_hud_buffs[10];
        static uint32_t g_hud_buff_ms;
        static uint8_t g_hud_buff_lang;
        static bool g_hud_buff_valid;
        static const uint8_t buff_glyphs[9] = {0, 25, 1, 27, 26, 2, 15, 16, 23};
        if (!g_hud_buff_valid || g_hud_buff_lang != st->lang ||
            (ui->now_ms - g_hud_buff_ms) >= 40u || ui->hud_redrawn) {
            (void)soa_core_get_spellbook(st->lang, NULL, NULL, NULL, g_hud_buffs);
            g_hud_buff_ms = ui->now_ms;
            g_hud_buff_lang = st->lang;
            g_hud_buff_valid = true;
        }
        int32_t count = 0;
        for (int32_t i = 0; i < 10; ++i) {
            bool shadow = i == 9 && st->shadow_active != 0;
            if (!shadow && (i >= 9 || g_hud_buffs[i] == 0)) continue;
            uint8_t glyph = shadow ? 48 : buff_glyphs[i];
            uint16_t ticks = shadow ? 0 : g_hud_buffs[i];
            int32_t bx = 8 + count * 38;
            int32_t by = 8;
            char tbuf[16];
            soa_draw_box_border_rgb565(fb_rgb565, fb_stride, fb_h, bx, by, 34, 34, 0x1082u, 0xC588u);
            (void)soa_bmp_blit_subrect(pak, "interface/spellglyphs.bmp", (glyph % 25) * 32, (glyph / 25) * 32,
                                       32, 32, bx + 1, by + 1, fb_rgb565, fb_stride, fb_h,
                                       bx + 1, by + 1, bx + 33, by + 33, false, 0xF81F);
            if (ticks == 0) {
                snprintf(tbuf, sizeof(tbuf), "*");
            } else {
                snprintf(tbuf, sizeof(tbuf), "%us", (unsigned)((ticks + 24u) / 25u));
            }
            soa_bmp_font_draw(pak, st->lang, SOA_BFNT_MEGA_TINY, bx + 2, by + 21, tbuf, 0xFFE0u,
                              fb_rgb565, fb_stride, fb_h, bx + 1, by + 1, bx + 33, by + 33);
            ++count;
        }
    }

    if (!ui->border_active && ui->touch_bar_visible && ui->active_panel == SOA_PANEL_NONE && !st->cnv_active &&
        game_w >= 640 && fb_h >= 480) {
        static const char *const labels[7] = {"Pause", "Cbt", "Swap", "Act", "Cast", "Inv", "Disp"};
        for (int32_t i = 0; i < 7; ++i) {
            int32_t x = (vp_w - (7 * 56 + 6 * 6)) / 2 + i * 62;
            int32_t y = vp_h - 32;
            soa_draw_box_border_rgb565(fb_rgb565, fb_stride, fb_h, x, y, 56, 26, 0x1082,
                                       ui_hover(ui, x, y, 56, 26) ? 0xFFE0 : 0x7BEF);
            soa_sdl_draw_utf8(fb_rgb565, fb_stride, fb_h,
                              x + (56 - (int32_t)strlen(labels[i]) * 8) / 2, y + 5,
                              labels[i], 0xFFFF, 0x1082);
        }
    }

    if (st->paused && ui->active_panel != SOA_PANEL_ESCAPE && ui->active_panel != SOA_PANEL_DISPLAY) {
        int32_t px = (vp_w - 73) / 2;
        soa_draw_box_border_rgb565(fb_rgb565, fb_stride, fb_h, px - 12, 10, 97, 26, 0x1082, 0xFFE0);
        if (!soa_ui_draw_bmp_bilingual(pak, st->lang, "paused.bmp", px, 14, fb_rgb565, fb_stride, fb_h, vp_w, vp_h)) {
            soa_sdl_draw_utf8(fb_rgb565, fb_stride, fb_h, px, 15, de ? "PAUSE" : "PAUSED", 0xFFE0, 0x1082);
        }
        if (st->queued_order_valid) {
            char qbuf[64];
            snprintf(qbuf, sizeof(qbuf), de ? "Befehl: %u,%u" : "Queued: %u,%u",
                     (unsigned)st->queued_order_x, (unsigned)st->queued_order_y);
            soa_draw_box_border_rgb565(fb_rgb565, fb_stride, fb_h, px - 36, 38, 160, 22, 0x1082, 0xFFE0);
            soa_sdl_draw_utf8(fb_rgb565, fb_stride, fb_h, px - 30, 41, qbuf, 0xFFE0, 0x1082);
        }
    }

    if (st->cnv_active) {
        int32_t dx = (vp_w > 683 ? (vp_w - 557) / 2 : 65);
        int32_t dy = 40;
        soa_ui_draw_bmp_bilingual(pak, st->lang, "dialoguebox.bmp", dx, dy, fb_rgb565, fb_stride, fb_h, vp_w, vp_h);

        char say_buf[640];
        char choices_buf[6 * 128];
        uint32_t cnt = 0;
        say_buf[0] = '\0';
        memset(choices_buf, 0, sizeof(choices_buf));
        soa_core_get_cnv_texts(st->lang, say_buf, sizeof(say_buf), choices_buf, 128u, 6u, &cnt);

        soa_bmp_font_set_alpha(240);
        int32_t next_y = parchment_wrapped(pak, st->lang, SOA_BFNT_INV,
                                           dx + 64, dx + 492, dy + 42, dy + 190,
                                           say_buf, 0xFFFF, fb_rgb565, fb_stride, fb_h);
        int32_t cy = next_y + 10;
        if (cy < dy + 168) cy = dy + 168;
        if (cnt > SOA_MAX_CNV_CHOICES) cnt = SOA_MAX_CNV_CHOICES;
        ui->cnv_x0 = (int16_t)(dx + 64);
        ui->cnv_x1 = (int16_t)(dx + 491);
        ui->cnv_vis_count = (uint8_t)cnt;
        for (uint32_t i = 0; i < cnt; ++i) {
            const char *c_txt = &choices_buf[i * 128];
            /* Reserve at least one complete line for every remaining choice. */
            int32_t line_h = soa_bmp_font_line_height(SOA_BFNT_INV);
            int32_t max_y = dy + 389 - (int32_t)(cnt - i - 1) * (line_h + 4);
            int32_t bottom = soa_bmp_font_draw_wrapped(pak, st->lang, SOA_BFNT_INV,
                                                      dx + 64, dx + 492, cy, max_y,
                                                      c_txt, 0xFFFF, NULL, fb_stride, fb_h,
                                                      dx + 64, cy, dx + 492, max_y);
            if (!bottom) bottom = cy + line_h;
            ui->cnv_y0[i] = (int16_t)cy;
            ui->cnv_y1[i] = (int16_t)(bottom - 1);
            bool hovered = ui->mouse_x >= ui->cnv_x0 && ui->mouse_x <= ui->cnv_x1 &&
                           ui->mouse_y >= ui->cnv_y0[i] && ui->mouse_y <= ui->cnv_y1[i];
            bool focused = hovered || ((ui->input_source == 1 || ui->panel_keyboard_focus) && ui->cnv_focus == i);
            if (focused) ui_outline(fb_rgb565, fb_stride, fb_h, dx + 62, cy, 432, bottom - cy, 0xFFE0);
            soa_bmp_font_set_alpha(focused ? 250 : 120);
            bottom = parchment_wrapped(pak, st->lang, SOA_BFNT_INV,
                                       dx + 64, dx + 492, cy, max_y,
                                       c_txt, 0xFFFF, fb_rgb565, fb_stride, fb_h);
            ui->cnv_y1[i] = (int16_t)(bottom - 1);
            cy = bottom + 4;
        }
        soa_bmp_font_set_alpha(255);
    } else if (st->screen_mode == SOA_SCREEN_IN_GAME || ui->active_panel != SOA_PANEL_NONE) {
        soa_ui_render_panel_overlay(ui, pak, st, fb_rgb565, fb_stride, fb_h, vp_w, vp_h);
    }

draw_cursor:
    if (ui->has_sav_import && ((st->screen_mode == SOA_SCREEN_MAIN_MENU && ui->active_panel == SOA_PANEL_NONE) ||
        (st->screen_mode == SOA_SCREEN_IN_GAME && ui->active_panel == SOA_PANEL_ESCAPE))) {
        int32_t x = st->screen_mode == SOA_SCREEN_MAIN_MENU ? ox + 300 : (layout.vp_w > 683 ? (layout.vp_w - 683) / 2 : 0) + 300;
        bool hover = ui_hover(ui, x, 470, 200, 28);
        soa_draw_box_border_rgb565(fb_rgb565, fb_stride, fb_h, x, 470, 200, 28, hover ? 0x8C6Bu : 0x4184u, 0xFEA0u);
        soa_bmp_font_draw_centered(pak, st->lang, SOA_BFNT_TINY_GOLD, x, x + 200, 477,
                                  de ? "[I] Win32-.sav importieren" : "[I] Import Win32 .sav", 0xFFFF,
                                  fb_rgb565, fb_stride, fb_h, x, 470, x + 200, 498);
    }
    if (ui->ui_notice[0] && (st->screen_mode != SOA_SCREEN_IN_GAME || !layout.hud_vis)) {
        soa_bmp_font_draw_centered(pak, st->lang, SOA_BFNT_TINY_GOLD, 0, game_w, fb_h - 30,
                                   ui->ui_notice, 0xFFFF, fb_rgb565, fb_stride, fb_h, 0, 0, game_w, fb_h);
    }
    if (ui->hide_sw_cursor || ui->border_active) return;
    if (!layout.hud_vis || (int64_t)ui->mouse_x + 32 > layout.world_w ||
        (int64_t)ui->mouse_y + 32 > layout.world_h) {
        g_hud_cache.prev_cursor_dirty = true;
    }
    if (!soa_bmp_blit_subrect(pak, "interface/siegecursorsheet.bmp", 0, 0, 32, 32,
                              ui->mouse_x, ui->mouse_y, fb_rgb565, fb_stride, fb_h,
                              0, 0, game_w, fb_h, false, 0xF81F)) {
        soa_fill_rect_rgb565(fb_rgb565, fb_stride, fb_h, ui->mouse_x, ui->mouse_y, 9, 2, 0xFFE0);
        soa_fill_rect_rgb565(fb_rgb565, fb_stride, fb_h, ui->mouse_x, ui->mouse_y, 2, 9, 0xFFE0);
    }
}

void soa_ui_render(SoaUiState *ui, const SoaPakMapping *pak, const SoaCoreState *st,
                   const SoaEntitySnap *entities, uint32_t entity_count,
                   void *scratch_mem, size_t scratch_bytes,
                   uint16_t *fb_rgb565, int32_t fb_w, int32_t fb_h) {
    soa_ui_render_strided(ui, pak, st, entities, entity_count, scratch_mem, scratch_bytes,
                          fb_rgb565, fb_w, fb_w, fb_h);
}
