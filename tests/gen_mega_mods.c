#define _POSIX_C_SOURCE 200809L
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

static const char *const MOD_DIRS[20] = {
    "01_anthology_fixes",
    "02_content_mod",
    "03_kundschafter_mod",
    "04_tunnels_extension",
    "05_class_switcher",
    "06_dynamic_tp_scaling",
    "07_shattered_prison",
    "08_warden_vault",
    "09_library_chronicle",
    "10_heritage_rigs",
    "11_pillar_of_magic",
    "12_avalon_armoury",
    "13_extended_quests",
    "14_marauder_patrols",
    "15_german_unification",
    "16_hires_paperdoll",
    "17_sound_remaster",
    "18_merchant_economy",
    "19_quickslot_qol",
    "20_endgame_shrine"
};

static int mkdir_p(const char *path) {
    char tmp[2048];
    size_t len = strlen(path);
    if (len == 0 || len >= sizeof(tmp)) return -1;
    memcpy(tmp, path, len + 1);
    for (char *p = tmp + 1; *p; p++) {
        if (*p == '/') {
            *p = '\0';
            if (mkdir(tmp, 0755) != 0 && errno != EEXIST) return -1;
            *p = '/';
        }
    }
    if (mkdir(tmp, 0755) != 0 && errno != EEXIST) return -1;
    return 0;
}

static void write_u32_le(FILE *f, uint32_t v) {
    uint8_t b[4] = {
        (uint8_t)(v & 0xFFu),
        (uint8_t)((v >> 8) & 0xFFu),
        (uint8_t)((v >> 16) & 0xFFu),
        (uint8_t)((v >> 24) & 0xFFu)
    };
    fwrite(b, 1, 4, f);
}

static void write_i32_le(FILE *f, int32_t v) {
    write_u32_le(f, (uint32_t)v);
}

static void write_lvl_block(FILE *f, int32_t bt, const void *payload, size_t plen) {
    write_i32_le(f, bt);
    write_i32_le(f, (int32_t)(8u + plen));
    if (plen > 0 && payload) fwrite(payload, 1, plen, f);
    write_u32_le(f, 0x0000A0A0u);
}

static void write_lvl_object(FILE *f, int32_t x, int32_t y, int32_t z, const char *attrs) {
    size_t alen = strlen(attrs);
    uint8_t *buf = malloc(24u + alen);
    if (!buf) exit(1);
    int32_t vals[6] = {x, y, z, -1, 0, (int32_t)alen};
    for (int i = 0; i < 6; i++) {
        uint32_t uv = (uint32_t)vals[i];
        buf[i * 4 + 0] = (uint8_t)(uv & 0xFFu);
        buf[i * 4 + 1] = (uint8_t)((uv >> 8) & 0xFFu);
        buf[i * 4 + 2] = (uint8_t)((uv >> 16) & 0xFFu);
        buf[i * 4 + 3] = (uint8_t)((uv >> 24) & 0xFFu);
    }
    memcpy(buf + 24, attrs, alen);
    write_lvl_block(f, 9, buf, 24u + alen);
    free(buf);
}

static int finish_write(FILE *f) {
    int failed = ferror(f);
    if (fclose(f) != 0) failed = 1;
    return failed ? -1 : 0;
}

static int write_bridge_lvl(const char *path, const char *npc_name, const char *cnv_stem, const char *next_map) {
    FILE *f = fopen(path, "wb");
    if (!f) return -1;

    write_u32_le(f, 0x0057F9D3u);
    write_i32_le(f, 3);

    uint8_t b0[4] = {64, 0, 0, 0};
    write_lvl_block(f, 0, b0, sizeof(b0));

    uint8_t b1[20] = {0};
    b1[0] = 32;
    b1[4] = 32;
    write_lvl_block(f, 1, b1, sizeof(b1));

    uint8_t b10[8] = {0xCC, 0xCC, 0xCC, 0x00, 100, 0, 0, 0};
    write_lvl_block(f, 10, b10, sizeof(b10));

    char attrs[512];
    snprintf(attrs, sizeof(attrs),
             "BaseClassAncestor=character\r\n"
             "CharacterName=%s\r\n"
             "HitPoints=300\r\n"
             "Mana=120\r\n"
             "Alliance=castle\r\n"
             "OnActivate=converse(%s)\r\n",
             npc_name, cnv_stem);
    write_lvl_object(f, 320, 240, 0, attrs);

    write_lvl_object(f, 384, 240, 0, "BaseClassAncestor=staticobject\r\n");
    write_lvl_object(f, 320, 240, 0,
                     "BaseClassAncestor=light\r\n"
                     "Color=0x00FFE0\r\n"
                     "Radius=150\r\n"
                     "Intensity=100\r\n");

    if (next_map && next_map[0]) {
        snprintf(attrs, sizeof(attrs),
                 "BaseClassAncestor=gsontrigger\r\n"
                 "OnActivate=loadmap(%s)\r\n",
                 next_map);
        write_lvl_object(f, 640, 640, 0, attrs);
    }

    return finish_write(f);
}

static void write_pipe_row(FILE *f, const char **cols, size_t n) {
    for (size_t i = 0; i < n; i++) {
        fprintf(f, "%s%s", i > 0 ? "|" : "", cols[i] ? cols[i] : "");
    }
    fprintf(f, "\n");
}

static int write_mod_items(const char *path, int mod_idx, int is_de) {
    FILE *f = fopen(path, "wb");
    if (!f) return -1;

    char key_w[64], key_a[64], desc_w[256], desc_a[256], name_w[128], name_a[128];
    char orig_w[32], orig_a[32], dmg_min[16], dmg_max[16], res_inv[16], res_pct[16];
    snprintf(key_w, sizeof(key_w), "mod%02d_relic_blade", mod_idx);
    snprintf(key_a, sizeof(key_a), "mod%02d_warden_plate", mod_idx);
    snprintf(orig_w, sizeof(orig_w), "%d", 2000 + mod_idx * 10 + 1);
    snprintf(orig_a, sizeof(orig_a), "%d", 2000 + mod_idx * 10 + 2);
    snprintf(dmg_min, sizeof(dmg_min), "%d", 10 + mod_idx);
    snprintf(dmg_max, sizeof(dmg_max), "%d", 20 + mod_idx * 2);
    snprintf(res_inv, sizeof(res_inv), "%d", 5 + mod_idx);
    snprintf(res_pct, sizeof(res_pct), "%d", 8 + mod_idx);

    if (is_de) {
        snprintf(name_w, sizeof(name_w), "Äther-Klinge Mod %02d", mod_idx);
        snprintf(desc_w, sizeof(desc_w),
                 "Geschmiedet für Übergang %02d: Öl-gehärtete Schärfe, größer als gewöhnliche Waffen.",
                 mod_idx);
        snprintf(name_a, sizeof(name_a), "Wächter-Rüstung Mod %02d", mod_idx);
        snprintf(desc_a, sizeof(desc_a),
                 "Schützt vor üblen Flüchen und Stößen im Gewölbe %02d (ÄÖÜäöüß).",
                 mod_idx);
    } else {
        snprintf(name_w, sizeof(name_w), "Aether Relic Blade %02d", mod_idx);
        snprintf(desc_w, sizeof(desc_w),
                 "Forged for Mega-Avalon Mod %02d with precision edge.",
                 mod_idx);
        snprintf(name_a, sizeof(name_a), "Warden Heritage Plate %02d", mod_idx);
        snprintf(desc_a, sizeof(desc_a),
                 "Tempered armor from Mega-Avalon Mod %02d.",
                 mod_idx);
    }

    const char *wcols[83] = {0};
    wcols[0] = key_w;
    wcols[1] = dmg_min;
    wcols[12] = dmg_max;
    wcols[43] = "2";
    wcols[47] = "2";
    wcols[60] = "[Weapon]";
    wcols[61] = desc_w;
    wcols[62] = "350";
    wcols[63] = "4";
    wcols[64] = "true";
    wcols[65] = "Weapon";
    wcols[69] = "key1.gif";
    wcols[71] = name_w;
    wcols[72] = "52";
    wcols[73] = "36";
    wcols[74] = "false";
    wcols[75] = "64";
    wcols[76] = "8";
    wcols[77] = "8";
    wcols[78] = "100";
    wcols[82] = orig_w;
    write_pipe_row(f, wcols, 83);

    const char *acols[83] = {0};
    acols[0] = key_a;
    acols[23] = res_inv;
    acols[33] = res_pct;
    acols[45] = "2";
    acols[56] = "15";
    acols[60] = "[Chest1]";
    acols[61] = desc_a;
    acols[62] = "420";
    acols[63] = "8";
    acols[64] = "true";
    acols[65] = "Armor";
    acols[69] = "key1.gif";
    acols[71] = name_a;
    acols[72] = "52";
    acols[73] = "36";
    acols[74] = "false";
    acols[75] = "0";
    acols[76] = "8";
    acols[77] = "6";
    acols[78] = "100";
    acols[82] = orig_a;
    write_pipe_row(f, acols, 83);

    return finish_write(f);
}

static int write_mod_titles(const char *path, int mod_idx, int is_de) {
    FILE *f = fopen(path, "wb");
    if (!f) return -1;

    char key[64], name[160], orig_id[32];
    snprintf(key, sizeof(key), "mod%02d_title", mod_idx);
    snprintf(orig_id, sizeof(orig_id), "%d", 500 + mod_idx);
    if (is_de) {
        snprintf(name, sizeof(name), "Hüter des Gewölbes %02d (Äther-Meister)", mod_idx);
    } else {
        snprintf(name, sizeof(name), "Warden of Chronicle %02d", mod_idx);
    }

    const char *cols[21] = {0};
    cols[0] = key;
    cols[1] = "true";
    cols[2] = "1";
    cols[6] = "1";
    cols[19] = name;
    cols[20] = orig_id;
    write_pipe_row(f, cols, 21);

    return finish_write(f);
}

static int write_mod_cnv(const char *path, int mod_idx, int is_de) {
    FILE *f = fopen(path, "wb");
    if (!f) return -1;

    if (is_de) {
        fprintf(f,
                "[root]\n"
                "say=Grüße aus Erweiterung %02d!\n"
                "else=greet\n\n"
                "[greet]\n"
                "say=Willkommen, Streiter! Eure Rüstung trotzt größeren Übeln im Äther-Gewölbe.\n"
                "rsptxt1=Übergebt mir die Äther-Klinge und tragt mich in die Chronik ein.\n"
                "nxtln1=bye\n"
                "script1=giveitem(mod%02d_relic_blade);addtitle(mod%02d_title)\n\n"
                "[bye]\n"
                "say=Mögen die Schlüssel von Avalon Euch sicher führen.\n",
                mod_idx, mod_idx, mod_idx);
    } else {
        fprintf(f,
                "[root]\n"
                "say=Greetings from Expansion %02d!\n"
                "else=greet\n\n"
                "[greet]\n"
                "say=Welcome, traveler! Your gear stands ready for the expanded trials of Avalon.\n"
                "rsptxt1=Grant me the relic blade and inscribe my title in the chronicle.\n"
                "nxtln1=bye\n"
                "script1=giveitem(mod%02d_relic_blade);addtitle(mod%02d_title)\n\n"
                "[bye]\n"
                "say=May the stars of Avalon guide your path.\n",
                mod_idx, mod_idx, mod_idx);
    }

    return finish_write(f);
}

static int write_text_file(const char *path, const char *content) {
    FILE *f = fopen(path, "wb");
    if (!f) return -1;
    fputs(content, f);
    return finish_write(f);
}

int main(int argc, char **argv) {
    const char *root = (argc > 1 && argv[1][0]) ? argv[1] : "/srv/storage/tmp/mega_mods";
    if (mkdir_p(root) != 0) {
        fprintf(stderr, "Failed to create root mod dir: %s\n", root);
        return 1;
    }

    char path[2048];
    int n;
    for (int i = 0; i < 20; i++) {
        int mod_idx = i + 1;
        const char *mdir = MOD_DIRS[i];

        const char *subdirs[5] = {
            "ArtLib/Resources/Database/English",
            "ArtLib/Resources/Database/German",
            "ArtLib/Resources/Conversations/English",
            "ArtLib/Resources/Conversations/German",
            "Maps"
        };
        for (int s = 0; s < 5; s++) {
            n = snprintf(path, sizeof(path), "%s/%s/%s", root, mdir, subdirs[s]);
            if (n < 0 || (size_t)n >= sizeof(path)) return 1;
            if (mkdir_p(path) != 0) return 1;
        }

        n = snprintf(path, sizeof(path), "%s/%s/ArtLib/Resources/Database/English/items_mod.db", root, mdir);
        if (n < 0 || (size_t)n >= sizeof(path)) return 1;
        if (write_mod_items(path, mod_idx, 0) != 0) return 1;
        n = snprintf(path, sizeof(path), "%s/%s/ArtLib/Resources/Database/German/items_mod.db", root, mdir);
        if (n < 0 || (size_t)n >= sizeof(path)) return 1;
        if (write_mod_items(path, mod_idx, 1) != 0) return 1;

        n = snprintf(path, sizeof(path), "%s/%s/ArtLib/Resources/Database/English/title_mod.db", root, mdir);
        if (n < 0 || (size_t)n >= sizeof(path)) return 1;
        if (write_mod_titles(path, mod_idx, 0) != 0) return 1;
        n = snprintf(path, sizeof(path), "%s/%s/ArtLib/Resources/Database/German/title_mod.db", root, mdir);
        if (n < 0 || (size_t)n >= sizeof(path)) return 1;
        if (write_mod_titles(path, mod_idx, 1) != 0) return 1;

        n = snprintf(path, sizeof(path), "%s/%s/ArtLib/Resources/Conversations/English/mod%02d_npc.cnv", root, mdir, mod_idx);
        if (n < 0 || (size_t)n >= sizeof(path)) return 1;
        if (write_mod_cnv(path, mod_idx, 0) != 0) return 1;
        n = snprintf(path, sizeof(path), "%s/%s/ArtLib/Resources/Conversations/German/mod%02d_npc.cnv", root, mdir, mod_idx);
        if (n < 0 || (size_t)n >= sizeof(path)) return 1;
        if (write_mod_cnv(path, mod_idx, 1) != 0) return 1;
    }

    /* Concurrent 3-way .lvl merge patches targeting base map 6IKeep01 */
    n = snprintf(path, sizeof(path), "%s/%s/Maps/6IKeep01.lvl_patch", root, MOD_DIRS[1]);
    if (n < 0 || (size_t)n >= sizeof(path)) return 1;
    if (write_text_file(path,
            "spawn x=1110 y=1110 z=0 kind=1 hp=240 mana=80 alliance=1 name=\"Content Quartermaster\" name_de=\"Inhalts-Quartiermeister Überwächter\" cnv=mod02_npc\n"
            "prop x=1140 y=1110 z=0 frame=0 flags=1\n"
            "trigger x0=17 y0=17 x1=18 y1=18 kind=1 target=7shatteredprison dest_x=4 dest_y=4 flags=1\n"
            "light x=1110 y=1110 z=0 color=0xFFE0 radius=120 intensity=90\n") != 0) {
        return 1;
    }

    n = snprintf(path, sizeof(path), "%s/%s/Maps/6IKeep01.lvl_patch", root, MOD_DIRS[2]);
    if (n < 0 || (size_t)n >= sizeof(path)) return 1;
    if (write_text_file(path,
            "spawn x=1330 y=1330 z=0 kind=1 hp=210 mana=50 alliance=1 name=\"Scout Master\" name_de=\"Spähermeister Ätherblick\" cnv=mod03_npc\n"
            "prop x=1360 y=1330 z=0 frame=0 flags=1\n"
            "trigger x0=21 y0=21 x1=22 y1=22 kind=1 target=14librarychronicle dest_x=4 dest_y=4 flags=1\n"
            "light x=1330 y=1330 z=0 color=0x07FF radius=140 intensity=95\n") != 0) {
        return 1;
    }

    /* Tier 2 & Tier 3 bridge target .lvl maps matching mods.toml [[bridges]] */
    n = snprintf(path, sizeof(path), "%s/%s/Maps/7shatteredprison.lvl", root, MOD_DIRS[6]);
    if (n < 0 || (size_t)n >= sizeof(path)) return 1;
    if (write_bridge_lvl(path, "Shattered Warden", "mod07_npc", "8wardenvault") != 0) return 1;

    n = snprintf(path, sizeof(path), "%s/%s/Maps/8wardenvault.lvl", root, MOD_DIRS[7]);
    if (n < 0 || (size_t)n >= sizeof(path)) return 1;
    if (write_bridge_lvl(path, "Vault Keeper", "mod08_npc", NULL) != 0) return 1;

    n = snprintf(path, sizeof(path), "%s/%s/Maps/14librarychronicle.lvl", root, MOD_DIRS[8]);
    if (n < 0 || (size_t)n >= sizeof(path)) return 1;
    if (write_bridge_lvl(path, "Archivist Elder", "mod09_npc", "15heritageforge") != 0) return 1;

    n = snprintf(path, sizeof(path), "%s/%s/Maps/15heritageforge.lvl", root, MOD_DIRS[9]);
    if (n < 0 || (size_t)n >= sizeof(path)) return 1;
    if (write_bridge_lvl(path, "Dwarf Forgemaster", "mod10_npc", "22endgameshrine") != 0) return 1;

    n = snprintf(path, sizeof(path), "%s/%s/Maps/22endgameshrine.lvl", root, MOD_DIRS[19]);
    if (n < 0 || (size_t)n >= sizeof(path)) return 1;
    if (write_bridge_lvl(path, "Shrine Sentinel", "mod20_npc", "28astralfinale") != 0) return 1;

    n = snprintf(path, sizeof(path), "%s/%s/Maps/28astralfinale.lvl", root, MOD_DIRS[19]);
    if (n < 0 || (size_t)n >= sizeof(path)) return 1;
    if (write_bridge_lvl(path, "Astral Mithras Herald", "mod20_npc", NULL) != 0) return 1;

    printf("Generated 20 bilingual mega-mods under %s\n", root);
    return 0;
}
