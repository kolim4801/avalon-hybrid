#include "soa_pack_common.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <stdint.h>
#include <stdbool.h>
#include <strings.h>
#include <limits.h>
#include <math.h>
#include <errno.h>

static uint16_t rd_u16(const uint8_t *p) {
    return (uint16_t)p[0] | ((uint16_t)p[1] << 8);
}

static uint32_t rd_u32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static int32_t rd_i32(const uint8_t *p) {
    return (int32_t)rd_u32(p);
}

static void wr_u16(uint8_t *p, uint16_t v) {
    p[0] = (uint8_t)(v & 0xFF);
    p[1] = (uint8_t)((v >> 8) & 0xFF);
}

static void wr_u32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)(v & 0xFF);
    p[1] = (uint8_t)((v >> 8) & 0xFF);
    p[2] = (uint8_t)((v >> 16) & 0xFF);
    p[3] = (uint8_t)((v >> 24) & 0xFF);
}

static int clamp_val(int val, int min_val, int max_val) {
    if (val < min_val) return min_val;
    if (val > max_val) return max_val;
    return val;
}

static void str_trim(char *s) {
    char *start = s;
    while (*start && isspace((unsigned char)*start)) start++;
    if (start != s) memmove(s, start, strlen(start) + 1);
    size_t len = strlen(s);
    while (len > 0 && isspace((unsigned char)s[len - 1])) {
        s[len - 1] = '\0';
        len--;
    }
}

static void str_tolower(char *s) {
    for (; *s; ++s) *s = (char)tolower((unsigned char)*s);
}

static bool is_truthy_xray(const char *val) {
    return val && val[0] && strcasecmp(val, "no") != 0 && strcasecmp(val, "false") != 0 && strcmp(val, "0") != 0;
}

static void safe_cstr(char *dst, size_t dst_sz, const char *src) {
    if (!dst || dst_sz == 0) return;
    if (!src) { dst[0] = '\0'; return; }
    size_t n = strlen(src);
    if (n >= dst_sz) n = dst_sz - 1;
    memcpy(dst, src, n);
    dst[n] = '\0';
}

static uint16_t mean_pos_csv(const char *val) {
    uint64_t sum = 0;
    unsigned count = 0;
    for (unsigned i = 0; val && *val && i < 64; ++i) {
        char *endp;
        long v = strtol(val, &endp, 10);
        if (endp != val && v > 0) {
            if (v > UINT16_MAX) v = UINT16_MAX;
            sum += (uint64_t)v;
            ++count;
        }
        const char *comma = strchr(val, ',');
        val = comma ? comma + 1 : NULL;
    }
    return count > 0 ? (uint16_t)(sum / count) : 0;
}

static int parse_action_name(const char *name) {
    char buf[64];
    safe_cstr(buf, sizeof(buf), name);
    str_trim(buf);
    str_tolower(buf);
    if (strcmp(buf, "stand") == 0) return SOA_ACT_STAND;
    if (strcmp(buf, "attack1") == 0) return SOA_ACT_ATTACK1;
    if (strcmp(buf, "bowattack") == 0) return SOA_ACT_BOWATTACK;
    if (strcmp(buf, "cast") == 0) return SOA_ACT_CAST;
    if (strcmp(buf, "pain") == 0) return SOA_ACT_PAIN;
    if (strcmp(buf, "death") == 0) return SOA_ACT_DEATH;
    if (strcmp(buf, "walk") == 0) return SOA_ACT_WALK;
    if (strcmp(buf, "run") == 0) return SOA_ACT_RUN;
    if (strcmp(buf, "default") == 0) return SOA_ACT_DEFAULT;
    if (strcmp(buf, "explode") == 0) return SOA_ACT_EXPLODE;
    if (strcmp(buf, "sit") == 0) return SOA_ACT_SIT;
    if (strcmp(buf, "reveal") == 0 || strcmp(buf, "open") == 0) return SOA_ACT_REVEAL;
    if (strcmp(buf, "hide") == 0 || strcmp(buf, "close") == 0) return SOA_ACT_HIDE;
    if (strcmp(buf, "deathspin") == 0) return SOA_ACT_DEATHSPIN;
    return -1;
}

static int parse_dir_name(const char *name) {
    char buf[32];
    safe_cstr(buf, sizeof(buf), name);
    str_trim(buf);
    str_tolower(buf);
    if (strcmp(buf, "nw") == 0 || strcmp(buf, "nwframes") == 0) return 0;
    if (strcmp(buf, "nn") == 0 || strcmp(buf, "nnframes") == 0) return 1;
    if (strcmp(buf, "ne") == 0 || strcmp(buf, "neframes") == 0) return 2;
    if (strcmp(buf, "ee") == 0 || strcmp(buf, "eeframes") == 0) return 3;
    if (strcmp(buf, "se") == 0 || strcmp(buf, "seframes") == 0) return 4;
    if (strcmp(buf, "ss") == 0 || strcmp(buf, "ssframes") == 0) return 5;
    if (strcmp(buf, "sw") == 0 || strcmp(buf, "swframes") == 0) return 6;
    if (strcmp(buf, "ww") == 0 || strcmp(buf, "wwframes") == 0) return 7;
    return -1;
}

static uint32_t resolve_layer_id(const SoaPackCtx *ctx, const char *res_root, const char *naked_dir, const char *val) {
    if (!val || !val[0] || strcmp(val, "0") == 0 || strcasecmp(val, "none") == 0) {
        return SOA_INVALID_ASSET_ID;
    }
    if (res_root[0]) {
        for (unsigned i = 0; i < 4; i++) {
            char path[1024];
            if (i == 0) snprintf(path, sizeof(path), "%s/%s", res_root, val);
            else if (i == 1) snprintf(path, sizeof(path), "%s/engine/layeredimages/%s", res_root, val);
            else if (!naked_dir || !naked_dir[0]) continue;
            else if (i == 2) snprintf(path, sizeof(path), "%s/%s/%s.pox", res_root, naked_dir, val);
            else snprintf(path, sizeof(path), "%s/engine/layeredimages/%s/%s.pox", res_root, naked_dir, val);
            const SoaFileEntry *rfe = soa_ctx_resolve_pox_file(ctx, path);
            if (rfe) {
                uint32_t id = soa_ctx_find_asset(ctx, rfe->rel_norm);
                if (id != SOA_INVALID_ASSET_ID) return id;
            }
        }
    }
    const SoaFileEntry *fe = soa_ctx_resolve_pox_file(ctx, val);
    if (fe) {
        uint32_t id = soa_ctx_find_asset(ctx, fe->rel_norm);
        if (id != SOA_INVALID_ASSET_ID) return id;
    }
    if (naked_dir && naked_dir[0]) {
        char path_buf[512];
        snprintf(path_buf, sizeof(path_buf), "%s/%s.pox", naked_dir, val);
        fe = soa_ctx_resolve_pox_file(ctx, path_buf);
        if (fe) {
            uint32_t id = soa_ctx_find_asset(ctx, fe->rel_norm);
            if (id != SOA_INVALID_ASSET_ID) return id;
        }
        snprintf(path_buf, sizeof(path_buf), "artlib/resources/engine/layeredimages/%s/%s.pox", naked_dir, val);
        fe = soa_ctx_resolve_pox_file(ctx, path_buf);
        if (fe) {
            uint32_t id = soa_ctx_find_asset(ctx, fe->rel_norm);
            if (id != SOA_INVALID_ASSET_ID) return id;
        }
    }
    {
        char path_buf[512];
        snprintf(path_buf, sizeof(path_buf), "artlib/resources/engine/layeredimages/humanmalelayers/%s.pox", val);
        fe = soa_ctx_resolve_pox_file(ctx, path_buf);
        if (fe) {
            uint32_t id = soa_ctx_find_asset(ctx, fe->rel_norm);
            if (id != SOA_INVALID_ASSET_ID) return id;
        }
    }
    return SOA_INVALID_ASSET_ID;
}

static bool parse_long_range(const char *s, long min, long max, long *out) {
    char *end;
    errno = 0;
    long n = strtol(s, &end, 10);
    if (errno == ERANGE || end == s || *end || n < min || n > max) return false;
    *out = n;
    return true;
}

static int cmp_u32(const void *a, const void *b) {
    uint32_t x = *(const uint32_t *)a, y = *(const uint32_t *)b;
    return (x > y) - (x < y);
}

static bool parse_pox_ini(SoaPackCtx *ctx, SoaPoxHeader *hdr, SoaPoxAnimSeq seqs[SOA_POX_ACTION_COUNT][SOA_POX_DIR_COUNT], const char *ini, size_t ini_len, const char *pox_rel_norm, char *naked_dir_out, size_t naked_dir_out_sz) {
    char res_root[512] = "";
    if (strncmp(pox_rel_norm, "artlib/", 7) == 0) {
        const char *end_root = strchr(pox_rel_norm + 7, '/');
        if (end_root && end_root - (pox_rel_norm + 7) > 9 &&
            strncmp(end_root - 9, "resources", 9) == 0) {
            size_t n = (size_t)(end_root - pox_rel_norm);
            if (n < sizeof(res_root)) {
                memcpy(res_root, pox_rel_norm, n);
                res_root[n] = '\0';
            }
        }
    }
    char current_section[128] = "";
    int current_act = -1;
    int current_act_amult = 1;
    int current_sec_mult = 1;
    bool saw_depth_anchors = false;
    char line_stack[512];
    char *line = line_stack;
    size_t line_capacity = sizeof(line_stack);
    uint16_t nums_stack[256];
    uint16_t *nums = nums_stack;

    const char *end = ini + ini_len;
    if (ini_len >= 3 && memcmp(ini, "\xef\xbb\xbf", 3) == 0) ini += 3;
    const char *p = ini;

    /* Resolve the shared layer directory before processing any layer keys. */
    bool in_layers = false;
    for (const char *q = ini; q < end;) {
        const char *e = memchr(q, '\n', (size_t)(end - q));
        size_t n = e ? (size_t)(e - q) : (size_t)(end - q);
        if (n >= line_capacity) {
            if (n == SIZE_MAX) goto fail;
            char *allocated = malloc(n + 1);
            if (!allocated) goto fail;
            if (line != line_stack) free(line);
            line = allocated;
            line_capacity = n + 1;
        }
        memcpy(line, q, n); line[n] = '\0'; str_trim(line);
        q = e ? e + 1 : end;
        if (line[0] == '[') {
            size_t len = strlen(line);
            in_layers = false;
            if (len >= 2 && line[len - 1] == ']') {
                line[len - 1] = '\0';
                str_trim(line + 1);
                in_layers = strcasecmp(line + 1, "layers") == 0;
            }
            continue;
        }
        char *eq = strchr(line, '=');
        if (!in_layers || !eq) continue;
        *eq++ = '\0'; str_trim(line); str_trim(eq);
        if (strcasecmp(line, "naked") != 0) continue;
        safe_cstr(naked_dir_out, naked_dir_out_sz, eq);
        for (size_t i = 0; naked_dir_out[i]; ++i) if (naked_dir_out[i] == '\\') naked_dir_out[i] = '/';
        char *slash = strrchr(naked_dir_out, '/');
        if (slash) *slash = '\0'; else naked_dir_out[0] = '\0';
    }

    while (p < end) {
        const char *line_end = memchr(p, '\n', (size_t)(end - p));
        size_t line_len = line_end ? (size_t)(line_end - p) : (size_t)(end - p);
        if (line_len >= line_capacity) {
            if (line_len == SIZE_MAX) goto fail;
            char *allocated = malloc(line_len + 1);
            if (!allocated) goto fail;
            if (line != line_stack) free(line);
            line = allocated;
            line_capacity = line_len + 1;
        }
        memcpy(line, p, line_len);
        line[line_len] = '\0';
        if (line_len > 0 && line[line_len - 1] == '\r') line[line_len - 1] = '\0';

        p = line_end ? line_end + 1 : end;

        str_trim(line);
        if (line[0] == '\0' || line[0] == ';' || (line[0] == '/' && line[1] == '/')) continue;

        if (line[0] == '[' && line[strlen(line) - 1] == ']') {
            if (current_act >= 0) {
                for (uint32_t d = 0; d < SOA_POX_DIR_COUNT; ++d) {
                    if (seqs[current_act][d].frame_count > 0 && seqs[current_act][d].multiplier == 1) {
                        seqs[current_act][d].multiplier = (uint8_t)current_sec_mult;
                    }
                }
                current_act = -1;
            }
            char sec[128];
            size_t slen = strlen(line) - 2;
            if (slen >= sizeof(sec)) slen = sizeof(sec) - 1;
            memcpy(sec, line + 1, slen);
            sec[slen] = '\0';
            str_trim(sec);
            snprintf(current_section, sizeof(current_section), "%s", sec);
            current_sec_mult = 1;

            char sec_low[128];
            snprintf(sec_low, sizeof(sec_low), "%s", sec);
            str_tolower(sec_low);
            if (strncmp(sec_low, "action ", 7) == 0) {
                current_act = parse_action_name(sec + 7);
                current_act_amult = 1;
            }
            continue;
        }

        char *eq = strchr(line, '=');
        if (!eq) continue;
        *eq = '\0';
        char key[256];
        char *val = eq + 1;
        safe_cstr(key, sizeof(key), line);
        str_trim(key);
        str_trim(val);

        char sec_low[128];
        safe_cstr(sec_low, sizeof(sec_low), current_section);
        str_tolower(sec_low);

        if (strcmp(sec_low, "header") == 0) {
            char val_low[512];
            safe_cstr(val_low, sizeof(val_low), val);
            str_tolower(val_low);
            if (strcasecmp(key, "blend") == 0) {
                if (strcmp(val_low, "add") == 0) hdr->blend_mode = SOA_BLEND_ADDITIVE;
                else if (strcmp(val_low, "alpha") == 0) hdr->blend_mode = SOA_BLEND_SHADOW50;
                else hdr->blend_mode = SOA_BLEND_OPAQUE;
            } else if (strcasecmp(key, "blendamount") == 0) {
                hdr->alpha = (uint8_t)clamp_val(atoi(val), 0, 255);
            } else if (strcasecmp(key, "shadow") == 0) {
                if (strcmp(val_low, "complex") == 0) hdr->shadow_mode = 2;
                else if (strcmp(val_low, "simple") == 0) hdr->shadow_mode = 1;
                else hdr->shadow_mode = 0;
            } else if (strcasecmp(key, "imagewidth") == 0) {
                long n;
                if (!parse_long_range(val, 0, UINT16_MAX, &n)) goto fail;
                hdr->image_width = (uint16_t)n;
            } else if (strcasecmp(key, "imageheight") == 0) {
                long n;
                if (!parse_long_range(val, 0, UINT16_MAX, &n)) goto fail;
                hdr->image_height = (uint16_t)n;
            } else if (strcasecmp(key, "collisionradius") == 0) {
                long n;
                if (!parse_long_range(val, 0, UINT16_MAX, &n)) goto fail;
                hdr->collision_radius = (uint16_t)n;
            } else if (strcasecmp(key, "collisionoffset") == 0) {
                long n;
                if (!parse_long_range(val, INT16_MIN, INT16_MAX, &n)) goto fail;
                hdr->collision_offset = (int16_t)n;
            } else if (strcasecmp(key, "collisionheight") == 0) {
                long n;
                if (!parse_long_range(val, INT16_MIN, UINT16_MAX, &n)) goto fail;
                hdr->collision_height = (uint16_t)(n < 0 ? 0 : n);
            } else if (hdr->kind == SOA_POX_ST && strcasecmp(key, "depthanchors") == 0 && hdr->collision_height == 0) {
                uint16_t m = mean_pos_csv(val);
                if (m > 0) {
                    hdr->collision_height = m;
                    saw_depth_anchors = true;
                }
            } else if (strcasecmp(key, "framemultiplier") == 0) {
                if (val[0] == '-') goto fail;
                char *tail;
                errno = 0;
                unsigned long n = strtoul(val, &tail, 10);
                if (errno == ERANGE || tail == val || *tail || n > UINT16_MAX) goto fail;
                hdr->frame_multiplier = (uint16_t)n;
            } else if (strcasecmp(key, "gameimageframe") == 0) {
                // ignored
            } else if (strcasecmp(key, "layeredframestoback") == 0) {
                char vbuf[512];
                snprintf(vbuf, sizeof(vbuf), "%s", val);
                char *tok = strtok(vbuf, ",");
                while (tok) {
                    str_trim(tok);
                    if (isdigit((unsigned char)tok[0])) {
                        int idx = atoi(tok);
                        if (idx >= 0 && idx < 1023) {
                            hdr->back_layer_mask[idx >> 3] |= (uint8_t)(1u << (idx & 7));
                        }
                    }
                    tok = strtok(NULL, ",");
                }
            } else if (strcasecmp(key, "xrayable") == 0) {
                if (is_truthy_xray(val)) hdr->flags |= SOA_POX_FLAG_XRAYABLE;
            }
        } else if (strcmp(sec_low, "depthanchors") == 0) {
            if (hdr->kind == SOA_POX_ST && strcasecmp(key, "frame1") == 0 && !saw_depth_anchors && hdr->collision_height == 0) {
                uint16_t m = mean_pos_csv(val);
                if (m > 0) {
                    hdr->collision_height = m;
                    saw_depth_anchors = true;
                }
            }
        } else if (strcmp(sec_low, "xrayable") == 0) {
            if (is_truthy_xray(val)) hdr->flags |= SOA_POX_FLAG_XRAYABLE;
        } else if (strncmp(sec_low, "action ", 7) == 0 && current_act >= 0) {
            char key_low[256];
            snprintf(key_low, sizeof(key_low), "%s", key);
            str_tolower(key_low);

            if (strcmp(key_low, "movementperframe") == 0) {
                char *tail; double mpf = strtod(val, &tail);
                if ((*val && tail == val) || *tail || !isfinite(mpf) || mpf * 256.0 > UINT32_MAX) goto fail;
                if (mpf <= 0) mpf = 0;
                if (current_act == SOA_ACT_WALK) hdr->speed_q8 = (uint32_t)(mpf * 256.0);
                if (current_act == SOA_ACT_RUN) hdr->run_speed_q8 = (uint32_t)(mpf * 256.0);
            } else if (strcmp(key_low, "framemultiplier") == 0) {
                char *tail; long mult = strtol(val, &tail, 10);
                if (tail == val || *tail || mult < 1) goto fail;
                current_act_amult = mult >= 256 ? 255 : (int)mult;
                current_sec_mult = current_act_amult;
            } else if (strcmp(key_low, "triggerframe") == 0) {
                long current_act_trig;
                if (!parse_long_range(val, 0, UINT8_MAX, &current_act_trig)) goto fail;
                if (current_act == SOA_ACT_ATTACK1) hdr->trigger_attack = (uint8_t)current_act_trig;
                else if (current_act == SOA_ACT_BOWATTACK) hdr->trigger_bow = (uint8_t)current_act_trig;
                else if (current_act == SOA_ACT_CAST) hdr->trigger_cast = (uint8_t)current_act_trig;
            } else {
                int dir = parse_dir_name(key);
                bool apply_all = (strcasecmp(key, "frames") == 0);
                if (dir >= 0 || apply_all) {
                    if (line_len >= sizeof(nums_stack) / sizeof(nums_stack[0])) {
                        if (line_len >= SIZE_MAX / sizeof(*nums)) goto fail;
                        nums = malloc((line_len + 1) * sizeof(*nums));
                        if (!nums) goto fail;
                    }
                    size_t count = 0;
                    char *tok = strtok(val, ",");
                    char last_tok[64] = "";
                    while (tok) {
                        str_trim(tok);
                        if (tok[0] != '\0') {
                            snprintf(last_tok, sizeof(last_tok), "%s", tok);
                            if (isdigit((unsigned char)tok[0]) || (tok[0] == '-' && isdigit((unsigned char)tok[1]))) {
                                long n;
                                if (!parse_long_range(tok, 1, 65536, &n)) goto fail;
                                nums[count++] = (uint16_t)(n - 1);
                            }
                        }
                        tok = strtok(NULL, ",");
                    }
                    uint8_t tag = 0;
                    char lt_low[64];
                    snprintf(lt_low, sizeof(lt_low), "%s", last_tok);
                    str_tolower(lt_low);
                    if (strcmp(lt_low, "end") == 0) tag = 0;
                    else if (strcmp(lt_low, "loop") == 0) tag = 1;
                    else if (strcmp(lt_low, "random") == 0) tag = 2;

                    uint16_t first0 = count > 0 ? nums[0] : 0;
                    uint16_t cnt = count <= UINT16_MAX ? (uint16_t)count : 0;

                    // Check ping pong
                    bool is_pingpong = false;
                    if (count >= 4) {
                        bool mirror = true;
                        for (size_t i = 0; i < count / 2; ++i) {
                            if (nums[i] != nums[count - 1 - i]) {
                                mirror = false;
                                break;
                            }
                        }
                        if (mirror) is_pingpong = true;
                    }
                    if (is_pingpong) {
                        tag |= 0x04;
                        cnt = (uint16_t)((count + 1) / 2);
                    }
                    /* The packed representation stores a contiguous range. */
                    if (count > 0) {
                        size_t up = is_pingpong ? (count + 1) / 2 : count;
                        int step = up > 1 && nums[1] < nums[0] ? -1 : 1;
                        bool contiguous = true;
                        uint16_t min_f = nums[0], max_f = nums[0];
                        for (size_t i = 0; i < count; ++i) {
                            if (nums[i] < min_f) min_f = nums[i];
                            if (nums[i] > max_f) max_f = nums[i];
                            if (i > 0 && i < up && (int)nums[i] != (int64_t)nums[0] + step * (int64_t)i)
                                contiguous = false;
                        }
                        if (!contiguous || up > UINT16_MAX) {
                            if ((uint32_t)(max_f - min_f) + 1u > UINT16_MAX) goto fail;
                            first0 = min_f;
                            cnt = (uint16_t)((unsigned)max_f - min_f + 1);
                            tag &= (uint8_t)~0x04u;
                        } else if (step < 0) first0 = nums[up - 1];
                    }

                    SoaPoxAnimSeq seq = {
                        .start_idx = first0,
                        .frame_count = cnt,
                        .tag = tag,
                        .multiplier = (uint8_t)current_act_amult,
                        .reserved = 0
                    };

                    if (apply_all) {
                        for (uint32_t d = 0; d < SOA_POX_DIR_COUNT; ++d) {
                            seqs[current_act][d] = seq;
                        }
                    } else if (dir >= 0) {
                        seqs[current_act][dir] = seq;
                    }
                    if (nums != nums_stack) free(nums);
                    nums = nums_stack;
                }
            }
        } else if (strcmp(sec_low, "layers") == 0) {
            for (char *v = val; *v; ++v) if (*v == '\\') *v = '/';
            char key_low[256];
            snprintf(key_low, sizeof(key_low), "%s", key);
            str_tolower(key_low);

            if (strcmp(key_low, "naked") == 0) {
                hdr->naked_asset_id = resolve_layer_id(ctx, res_root, "", val);
                if (val[0]) {
                    safe_cstr(naked_dir_out, naked_dir_out_sz, val);
                    char *sl = strrchr(naked_dir_out, '/');
                    if (sl) *sl = '\0';
                    else {
                        sl = strrchr(naked_dir_out, '\\');
                        if (sl) *sl = '\0';
                        else naked_dir_out[0] = '\0';
                    }
                    for (int i = 0; naked_dir_out[i]; ++i) if (naked_dir_out[i] == '\\') naked_dir_out[i] = '/';
                }
            } else if (strcmp(key_low, "head") == 0) {
                hdr->head_asset_id = resolve_layer_id(ctx, res_root, naked_dir_out, val);
                hdr->layer_equip_asset_ids[10] = hdr->head_asset_id;
            } else {
                int slot = -1;
                if (strcmp(key_low, "leg1") == 0) slot = 0;
                else if (strcmp(key_low, "boot") == 0) slot = 1;
                else if (strcmp(key_low, "leg2") == 0) slot = 2;
                else if (strcmp(key_low, "chest1") == 0) slot = 3;
                else if (strcmp(key_low, "chest2") == 0) slot = 4;
                else if (strcmp(key_low, "arm") == 0) slot = 5;
                else if (strcmp(key_low, "belt") == 0) slot = 6;
                else if (strcmp(key_low, "chest3") == 0) slot = 7;
                else if (strcmp(key_low, "gauntlet") == 0) slot = 8;
                else if (strcmp(key_low, "outer") == 0) slot = 9;
                else if (strcmp(key_low, "helmet") == 0) slot = 11;
                else if (strcmp(key_low, "weapon") == 0) slot = 12;
                else if (strcmp(key_low, "shield") == 0) slot = 13;
                else if (strcmp(key_low, "misc1") == 0) slot = 14;
                else if (strcmp(key_low, "misc2") == 0) slot = 15;
                else if (strcmp(key_low, "misc3") == 0) slot = 16;

                if (slot >= 0 && slot < 17) {
                    hdr->layer_equip_asset_ids[slot] = resolve_layer_id(ctx, res_root, naked_dir_out, val);
                }
            }
        }
    }

    if (current_act >= 0) {
        for (uint32_t d = 0; d < SOA_POX_DIR_COUNT; ++d) {
            if (seqs[current_act][d].frame_count > 0 && seqs[current_act][d].multiplier == 1) {
                seqs[current_act][d].multiplier = (uint8_t)current_sec_mult;
            }
        }
    }
    if (line != line_stack) free(line);
    return true;
fail:
    if (nums != nums_stack) free(nums);
    if (line != line_stack) free(line);
    return false;
}

static uint8_t parse_pox_kind_code(const uint8_t magic8[8]) {
    char k0 = (char)toupper((unsigned char)magic8[4]);
    char k1 = (char)toupper((unsigned char)magic8[5]);
    if (k0 == 'S' && k1 == 'T') return SOA_POX_ST;
    if (k0 == 'C' && k1 == 'C') return SOA_POX_CC;
    if (k0 == 'L' && k1 == 'C') return SOA_POX_LC;
    if (k0 == 'D' && k1 == 'S') return SOA_POX_DS;
    if (k0 == 'T' && k1 == 'T') return SOA_POX_TT;
    if (k0 == 'P' && k1 == 'R') return SOA_POX_PR;
    if (k0 == 'S' && k1 == 'C') return SOA_POX_SC;
    if (k0 == 'L' && k1 == 'L') return SOA_POX_LL;
    if (k0 == 'I' && k1 == 'I') return SOA_POX_II;
    if (k0 == 'S' && k1 == 'P') return SOA_POX_SP;
    return SOA_POX_ST;
}

static bool has_pox_ext(const char *s) {
    if (!s) return false;
    size_t len = strlen(s);
    return len >= 4 && strcmp(s + len - 4, ".pox") == 0;
}

static int cmp_str_ptr(const void *a, const void *b) {
    const char *sa = *(const char *const *)a;
    const char *sb = *(const char *const *)b;
    return strcmp(sa, sb);
}

static bool pack_one_pox(SoaPackCtx *ctx, const SoaFileEntry *fe, bool is_alc) {
    size_t fsize = 0;
    uint8_t *bytes = soa_read_file_bytes(fe->abs_path, &fsize);
    if (!bytes || fsize < 8 || memcmp(bytes, "POXA", 4) != 0) {
        free(bytes);
        return false;
    }

    SoaPoxHeader hdr;
    memset(&hdr, 0, sizeof(hdr));
    hdr.magic = 0x31584F50u;
    hdr.kind = parse_pox_kind_code(bytes);
    hdr.naked_asset_id = SOA_INVALID_ASSET_ID;
    hdr.head_asset_id = SOA_INVALID_ASSET_ID;
    for (int i = 0; i < 17; ++i) {
        hdr.layer_equip_asset_ids[i] = SOA_INVALID_ASSET_ID;
    }
    hdr.frame_multiplier = 2;

    SoaPoxAnimSeq seqs[SOA_POX_ACTION_COUNT][SOA_POX_DIR_COUNT];
    memset(seqs, 0, sizeof(seqs));

    char naked_dir[256] = "";
    size_t ini_len = 0;
    size_t hdr_base = 0;
    size_t pic_cnt = 0;
    size_t rle_base = 0;

    if (is_alc) {
        ini_len = fsize - 8;
        if (!parse_pox_ini(ctx, &hdr, seqs, (const char *)(bytes + 8), ini_len, fe->rel_norm, naked_dir, sizeof(naked_dir))) { free(bytes); return false; }
        pic_cnt = 0;
    } else {
        if (fsize < 16) {
            free(bytes);
            return false;
        }
        ini_len = (size_t)rd_u32(bytes + 8);
        if (ini_len > fsize - 12) {
            free(bytes);
            return false;
        }
        if (!parse_pox_ini(ctx, &hdr, seqs, (const char *)(bytes + 12), ini_len, fe->rel_norm, naked_dir, sizeof(naked_dir))) { free(bytes); return false; }
        if (fsize - 12 - ini_len >= 2 && bytes[12 + ini_len] == 'B' && bytes[12 + ini_len + 1] == 'B') {
            if (fsize - 12 - ini_len < 10) { free(bytes); return false; }
            uint32_t raw_pics = rd_u32(bytes + 12 + ini_len + 2);
            size_t cand_hdr = 12 + ini_len + 10;
            if ((size_t)raw_pics <= 65535u && (size_t)raw_pics <= (fsize - cand_hdr) / 32u) {
                pic_cnt = (size_t)raw_pics;
                hdr_base = cand_hdr;
                rle_base = hdr_base + pic_cnt * 32;
            } else { free(bytes); return false; }
        }
    }

    SoaPackBuf out;
    soa_buf_init(&out);
    uint32_t *offsets = NULL;
    size_t offset_count = 0;

    if (!is_alc && hdr.kind != SOA_POX_CC) {
        for (size_t a = 0; a < SOA_POX_ACTION_COUNT; ++a) {
            for (size_t d = 0; d < SOA_POX_DIR_COUNT; ++d) {
                SoaPoxAnimSeq *seq = &seqs[a][d];
                if (seq->frame_count && (size_t)seq->start_idx + seq->frame_count > pic_cnt) {
                    if (hdr.kind == SOA_POX_LL) {
                        if ((size_t)seq->start_idx >= pic_cnt) {
                            seq->start_idx = 0;
                            seq->frame_count = 0;
                        } else {
                            seq->frame_count = (uint16_t)(pic_cnt - seq->start_idx);
                        }
                    } else {
                        goto fail;
                    }
                }
            }
        }
    }

    if (pic_cnt > 0) hdr.flags |= 1u;
    hdr.action_lut_off = (uint32_t)sizeof(SoaPoxHeader);
    hdr.frames_off = hdr.action_lut_off + (uint32_t)(SOA_POX_ACTION_COUNT * SOA_POX_DIR_COUNT * sizeof(SoaPoxAnimSeq));
    hdr.frame_count = (uint16_t)pic_cnt;

    if (!soa_buf_append(&out, &hdr, sizeof(SoaPoxHeader)) ||
        !soa_buf_append(&out, seqs, sizeof(seqs))) goto fail;

    size_t frames_placeholder_off = out.size;
    if (pic_cnt > 0) {
        if (!soa_buf_append_zero(&out, pic_cnt * sizeof(SoaPoxFrameHeader))) goto fail;
    }

    if (pic_cnt > 0 && hdr_base + pic_cnt * 32 <= fsize && rle_base <= fsize) {
        uint32_t base_ptr = rd_u32(bytes + hdr_base + 28);
        offsets = malloc(pic_cnt * sizeof(*offsets));
        if (!offsets) goto fail;
        for (size_t i = 0; i < pic_cnt; ++i) {
            uint32_t w = rd_u32(bytes + hdr_base + i * 32 + 8);
            uint32_t h = rd_u32(bytes + hdr_base + i * 32 + 12);
            uint32_t ptr = rd_u32(bytes + hdr_base + i * 32 + 28);
            if ((w && h) || ptr) offsets[offset_count++] = ptr;
        }
        qsort(offsets, offset_count, sizeof(*offsets), cmp_u32);
        size_t unique = 0;
        for (size_t i = 0; i < offset_count; ++i)
            if (unique == 0 || offsets[i] != offsets[unique - 1]) offsets[unique++] = offsets[i];
        offset_count = unique;
        for (size_t fi = 0; fi < pic_cnt; ++fi) {
            size_t entry_off = hdr_base + fi * 32;
            uint32_t w = rd_u32(bytes + entry_off + 8);
            uint32_t h = rd_u32(bytes + entry_off + 12);
            int32_t adjx = rd_i32(bytes + entry_off + 16);
            int32_t adjy = rd_i32(bytes + entry_off + 20);
            uint32_t fmt = rd_u32(bytes + entry_off + 24);
            uint32_t dataptr = rd_u32(bytes + entry_off + 28);

            if (((w && h) || dataptr) && (dataptr < base_ptr || (size_t)(dataptr - base_ptr) >= fsize - rle_base)) goto fail;

            SoaPoxFrameHeader fh;
            memset(&fh, 0, sizeof(fh));

            if (w == 0 || h == 0 || w > 2048 || h > 2048 || dataptr < base_ptr || adjx < INT16_MIN || adjx > INT16_MAX || adjy < INT16_MIN || adjy > INT16_MAX) {
                memcpy(out.data + frames_placeholder_off + fi * sizeof(SoaPoxFrameHeader), &fh, sizeof(SoaPoxFrameHeader));
                continue;
            }

            fh.width = (uint16_t)w;
            fh.height = (uint16_t)h;
            fh.adj_x = (int16_t)adjx;
            fh.adj_y = (int16_t)adjy;

            SoaScanlineEntry *slut = malloc(h * sizeof(SoaScanlineEntry));
            if (!slut) goto fail;
            for (size_t yy = 0; yy < h; ++yy) {
                slut[yy].rle_byte_off = SOA_EMPTY_SCANLINE;
                slut[yy].start_x = 0;
                slut[yy].flags = 0;
            }

            SoaPackBuf frle;
            soa_buf_init(&frle);

            size_t pos = (size_t)(dataptr - base_ptr);
            size_t limit = fsize - rle_base;
            size_t lo = 0, hi = offset_count;
            while (lo < hi) {
                size_t mid = lo + (hi - lo) / 2;
                if (offsets[mid] <= dataptr) lo = mid + 1;
                else hi = mid;
            }
            if (lo < offset_count && offsets[lo] >= base_ptr &&
                (size_t)(offsets[lo] - base_ptr) < limit)
                limit = (size_t)(offsets[lo] - base_ptr);
            int64_t x = 0;
            int64_t y = 0;
            bool terminated = false;

            while (pos < limit) {
                uint8_t op = bytes[rle_base + pos];
                pos += 1;
                if (op == 1) {
                    if (limit - pos < 4u) break;
                    uint32_t cnt = rd_u32(bytes + rle_base + pos);
                    pos += 4;
                    if ((size_t)cnt > (limit - pos) / 2u) break;

                    if (y >= 0 && (uint32_t)y < h && slut[y].rle_byte_off == SOA_EMPTY_SCANLINE) {
                        if (x < INT16_MIN || x > INT16_MAX || frle.size > UINT32_MAX) break;
                        slut[y].rle_byte_off = (uint32_t)frle.size;
                        slut[y].start_x = (int16_t)x;
                    }

                    uint8_t op1 = 1;
                    if (!soa_buf_append(&frle, &op1, 1)) goto frame_fail;
                    uint8_t cnt_buf[4];
                    wr_u32(cnt_buf, cnt);
                    if (!soa_buf_append(&frle, cnt_buf, 4)) goto frame_fail;

                    for (uint32_t c = 0; c < cnt; ++c) {
                        uint16_t pval = rd_u16(bytes + rle_base + pos);
                        pos += 2;
                        uint16_t outp = pval;
                        if (fmt == 1) {
                            uint16_t g5 = (pval >> 5) & 0x1F;
                            uint16_t r5 = (pval >> 10) & 0x1F;
                            uint16_t b5 = pval & 0x1F;
                            uint16_t g6 = (uint16_t)((g5 << 1) | (g5 >> 4));
                            outp = (uint16_t)((r5 << 11) | (g6 << 5) | b5);
                        }
                        uint8_t pix_buf[2];
                        wr_u16(pix_buf, outp);
                        if (!soa_buf_append(&frle, pix_buf, 2)) goto frame_fail;
                    }
                    x += cnt;
                } else if (op == 2) {
                    if (limit - pos < 4) break;
                    int32_t skip = rd_i32(bytes + rle_base + pos);
                    pos += 4;
                    x += skip / 2;
                    if (y >= 0 && (uint32_t)y < h && slut[y].rle_byte_off != SOA_EMPTY_SCANLINE) {
                        uint8_t op2 = 2;
                        if (!soa_buf_append(&frle, &op2, 1)) goto frame_fail;
                        uint8_t skip_buf[4];
                        wr_u32(skip_buf, (uint32_t)skip);
                        if (!soa_buf_append(&frle, skip_buf, 4)) goto frame_fail;
                    }
                } else if (op == 3) {
                    if (y >= 0 && (uint32_t)y < h && slut[y].rle_byte_off != SOA_EMPTY_SCANLINE) {
                        uint8_t op3 = 3;
                        if (!soa_buf_append(&frle, &op3, 1)) goto frame_fail;
                    }
                    y += 1;
                } else {
                    uint8_t op0 = 0;
                    if (!soa_buf_append(&frle, &op0, 1)) goto frame_fail;
                    terminated = true;
                    break;
                }
            }

            if (!terminated) goto frame_fail;

            if (!soa_buf_align(&out, 4) || out.size > UINT32_MAX) goto frame_fail;
            if (frle.size > 1) {
                fh.scanline_lut_off = (uint32_t)out.size;
                if (!soa_buf_append(&out, slut, h * sizeof(SoaScanlineEntry)) ||
                    !soa_buf_align(&out, 4) || out.size > UINT32_MAX || frle.size > UINT32_MAX) goto frame_fail;
                fh.rle_off = (uint32_t)out.size;
                fh.rle_size = (uint32_t)frle.size;
                if (!soa_buf_append(&out, frle.data, frle.size)) goto frame_fail;
            }

            soa_buf_free(&frle);
            free(slut);

            memcpy(out.data + frames_placeholder_off + fi * sizeof(SoaPoxFrameHeader), &fh, sizeof(SoaPoxFrameHeader));
            continue;
frame_fail:
            soa_buf_free(&frle);
            free(slut);
            goto fail;
        }
    }

    memcpy(out.data, &hdr, sizeof(SoaPoxHeader));

    uint32_t out_id = 0;
    if (out.size > UINT32_MAX || !soa_ctx_add_asset(ctx, fe->rel_norm, SOA_ASSET_POX, 0, SOA_PAGE_SIZE, out.data, (uint32_t)out.size, &out_id)) goto fail;

    soa_buf_free(&out);
    free(offsets);
    free(bytes);
    return true;
fail:
    soa_buf_free(&out);
    free(offsets);
    free(bytes);
    return false;
}

bool soa_pack_pox_all(SoaPackCtx *ctx) {
    if (!ctx) return false;
    size_t total_cap = ctx->base_files.count;
    for (size_t m = 0; m < ctx->mod_files_count; ++m) {
        if (ctx->mod_files[m].count > SIZE_MAX - total_cap) return false;
        total_cap += ctx->mod_files[m].count;
    }
    if (total_cap == 0) return true;
    if (total_cap > SIZE_MAX / sizeof(const char *)) return false;

    const char **paths = malloc(total_cap * sizeof(const char *));
    if (!paths) return false;
    size_t count = 0;

    for (size_t i = 0; i < ctx->base_files.count; ++i) {
        if (has_pox_ext(ctx->base_files.entries[i].rel_norm)) {
            paths[count++] = ctx->base_files.entries[i].rel_norm;
        }
    }
    for (size_t m = 0; m < ctx->mod_files_count; ++m) {
        for (size_t i = 0; i < ctx->mod_files[m].count; ++i) {
            if (has_pox_ext(ctx->mod_files[m].entries[i].rel_norm)) {
                paths[count++] = ctx->mod_files[m].entries[i].rel_norm;
            }
        }
    }
    if (count == 0) {
        free(paths);
        return true;
    }

    qsort(paths, count, sizeof(const char *), cmp_str_ptr);
    size_t unique_count = 0;
    for (size_t i = 0; i < count; ++i) {
        if (i == 0 || strcmp(paths[i], paths[unique_count - 1]) != 0) {
            paths[unique_count++] = paths[i];
        }
    }

    typedef struct {
        const SoaFileEntry *fe;
        bool is_alc;
        bool is_layered;
    } ResolvedPox;

    ResolvedPox *resolved = malloc(unique_count * sizeof(ResolvedPox));
    if (!resolved) {
        free(paths);
        return false;
    }

    size_t rcnt = 0;
    for (size_t i = 0; i < unique_count; ++i) {
        const SoaFileEntry *fe = soa_ctx_resolve_file(ctx, paths[i]);
        if (!fe) continue;
        FILE *f = fopen(fe->abs_path, "rb");
        if (!f) { free(resolved); free(paths); return false; }
        uint8_t magic_buf[8];
        size_t n = fread(magic_buf, 1, 8, f);
        bool read_error = ferror(f) != 0;
        if (fclose(f) != 0 || read_error) { free(resolved); free(paths); return false; }
        if (n < 8 || memcmp(magic_buf, "POXA", 4) != 0) { free(resolved); free(paths); return false; }
        bool is_alc = (n >= 6 && memcmp(magic_buf, "POXA", 4) == 0 &&
                       toupper((unsigned char)magic_buf[4]) == 'L' &&
                       toupper((unsigned char)magic_buf[5]) == 'C');
        bool is_cc = (toupper((unsigned char)magic_buf[4]) == 'C' &&
                      toupper((unsigned char)magic_buf[5]) == 'C');
        resolved[rcnt++] = (ResolvedPox){ .fe = fe, .is_alc = is_alc, .is_layered = is_alc || is_cc };
    }

    for (size_t i = 0; i < rcnt; ++i) {
        if (!resolved[i].is_layered && !pack_one_pox(ctx, resolved[i].fe, false)) { free(resolved); free(paths); return false; }
    }
    for (size_t i = 0; i < rcnt; ++i) {
        if (resolved[i].is_layered && !pack_one_pox(ctx, resolved[i].fe, resolved[i].is_alc)) { free(resolved); free(paths); return false; }
    }

    free(resolved);
    free(paths);
    return true;
}
