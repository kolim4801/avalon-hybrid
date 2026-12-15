/* SPDX-License-Identifier: GPL-3.0-or-later
 * Clean-room Mega-Avalon setup. Build with SDL2 and pthreads only:
 * cc -std=c11 -O2 -Wall -Wextra -Werror -D_POSIX_C_SOURCE=200809L \
 *    avalon_setup_gui.c -o avalon-setup-gui $(sdl2-config --cflags --libs) -pthread
 * Package setup-gui and install with chmod 755.
 */
#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200809L
#endif
#include <SDL2/SDL.h>
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/utsname.h>
#include <sys/wait.h>
#include <unistd.h>

#ifndef AVALON_SETUP_VERSION
#define AVALON_SETUP_VERSION "1.0.1"
#endif
#define TITLE "Siege of Avalon — Native 64-Bit Port"
enum { WIN_W = 860, WIN_H = 520, PATH_CAP = 4096, ENTRY_CAP = 512,
       LOG_CAP = 11, LINE_CAP = 160 };

/* Eight rows per ASCII glyph, low bit at the left. No external font files. */
static const uint8_t font[95][8] = {
    ['!'-32]={8,8,8,8,8,0,8}, ['"'-32]={20,20,20},
    ['#'-32]={20,20,62,20,62,20,20}, ['$'-32]={8,60,10,28,40,30,8},
    ['%'-32]={38,22,8,8,52,50}, ['&'-32]={12,18,10,4,42,18,44},
    ['\''-32]={8,8,4}, ['('-32]={16,8,4,4,4,8,16},
    [')'-32]={4,8,16,16,16,8,4}, ['*'-32]={0,8,42,28,42,8},
    ['+'-32]={0,8,8,62,8,8}, [','-32]={0,0,0,0,0,8,8,4},
    ['-'-32]={0,0,0,62}, ['.'-32]={0,0,0,0,0,12,12},
    ['/'-32]={32,16,16,8,4,4,2},
    ['0'-32]={28,34,50,42,38,34,28}, ['1'-32]={8,12,8,8,8,8,28},
    ['2'-32]={28,34,32,16,8,4,62}, ['3'-32]={30,32,32,28,32,32,30},
    ['4'-32]={16,24,20,18,62,16,16}, ['5'-32]={62,2,2,30,32,32,30},
    ['6'-32]={28,2,2,30,34,34,28}, ['7'-32]={62,32,16,8,4,4,4},
    ['8'-32]={28,34,34,28,34,34,28}, ['9'-32]={28,34,34,60,32,32,28},
    [':'-32]={0,12,12,0,12,12}, [';'-32]={0,12,12,0,8,8,4},
    ['<'-32]={16,8,4,2,4,8,16}, ['='-32]={0,0,62,0,62},
    ['>'-32]={2,4,8,16,8,4,2}, ['?'-32]={28,34,32,16,8,0,8},
    ['@'-32]={28,34,58,42,58,2,28},
    ['A'-32]={28,34,34,62,34,34,34}, ['B'-32]={30,34,34,30,34,34,30},
    ['C'-32]={28,34,2,2,2,34,28}, ['D'-32]={30,34,34,34,34,34,30},
    ['E'-32]={62,2,2,30,2,2,62}, ['F'-32]={62,2,2,30,2,2,2},
    ['G'-32]={28,34,2,58,34,34,60}, ['H'-32]={34,34,34,62,34,34,34},
    ['I'-32]={28,8,8,8,8,8,28}, ['J'-32]={56,16,16,16,16,18,12},
    ['K'-32]={34,18,10,6,10,18,34}, ['L'-32]={2,2,2,2,2,2,62},
    ['M'-32]={34,54,42,42,34,34,34}, ['N'-32]={34,38,42,50,34,34,34},
    ['O'-32]={28,34,34,34,34,34,28}, ['P'-32]={30,34,34,30,2,2,2},
    ['Q'-32]={28,34,34,34,42,18,44}, ['R'-32]={30,34,34,30,10,18,34},
    ['S'-32]={60,2,2,28,32,32,30}, ['T'-32]={62,8,8,8,8,8,8},
    ['U'-32]={34,34,34,34,34,34,28}, ['V'-32]={34,34,34,34,34,20,8},
    ['W'-32]={34,34,34,42,42,54,34}, ['X'-32]={34,34,20,8,20,34,34},
    ['Y'-32]={34,34,20,8,8,8,8}, ['Z'-32]={62,32,16,8,4,2,62},
    ['['-32]={28,4,4,4,4,4,28}, ['\\'-32]={2,4,4,8,16,16,32},
    [']'-32]={28,16,16,16,16,16,28}, ['^'-32]={8,20,34},
    ['_'-32]={0,0,0,0,0,0,62}, ['`'-32]={4,8,16},
    ['a'-32]={0,0,28,32,60,34,60}, ['b'-32]={2,2,30,34,34,34,30},
    ['c'-32]={0,0,28,34,2,34,28}, ['d'-32]={32,32,60,34,34,34,60},
    ['e'-32]={0,0,28,34,62,2,60}, ['f'-32]={24,4,4,30,4,4,4},
    ['g'-32]={0,0,60,34,34,60,32,30}, ['h'-32]={2,2,30,34,34,34,34},
    ['i'-32]={8,0,12,8,8,8,28}, ['j'-32]={16,0,24,16,16,16,18,12},
    ['k'-32]={2,2,34,18,14,18,34}, ['l'-32]={12,8,8,8,8,8,28},
    ['m'-32]={0,0,22,42,42,42,42}, ['n'-32]={0,0,30,34,34,34,34},
    ['o'-32]={0,0,28,34,34,34,28}, ['p'-32]={0,0,30,34,34,30,2,2},
    ['q'-32]={0,0,60,34,34,60,32,32}, ['r'-32]={0,0,26,38,2,2,2},
    ['s'-32]={0,0,60,2,28,32,30}, ['t'-32]={4,4,30,4,4,36,24},
    ['u'-32]={0,0,34,34,34,50,44}, ['v'-32]={0,0,34,34,34,20,8},
    ['w'-32]={0,0,34,34,42,42,20}, ['x'-32]={0,0,34,20,8,20,34},
    ['y'-32]={0,0,34,34,34,60,32,30}, ['z'-32]={0,0,62,16,8,4,62},
    ['{'-32]={24,8,8,6,8,8,24}, ['|'-32]={8,8,8,8,8,8,8},
    ['}'-32]={6,8,8,48,8,8,6}, ['~'-32]={0,0,0,36,26}
};

typedef struct { char name[256]; int directory; } Entry;
typedef struct {
    int open, target, scroll, count; /* target: 0 exe, 1 source folder, 2 mods */
    char path[PATH_CAP];
    Entry entries[ENTRY_CAP];
} Browser;
typedef struct {
    int step, exe, lang, classic, filter, aspect, fullscreen, shortcuts, launch, overwrite_pak;
    char source[PATH_CAP], mods[PATH_CAP], notice[LINE_CAP];
    Browser browser;
    pthread_mutex_t mutex;
    pthread_t worker;
    int thread_created, running, ok, progress, log_count;
    char logs[LOG_CAP][LINE_CAP];
} Wizard;
static const char *const filters[] = {"Linear", "Sharp", "Integer", "CRT Scanlines"};
static const char *const filter_args[] = {"linear", "sharp", "integer", "crt"};
static const char *const aspects[] = {"4:3", "16:10", "16:9"};
static const SDL_Color parchment = {231, 220, 193, 255};
static const SDL_Color gold = {211, 171, 91, 255};
static const SDL_Color muted = {153, 163, 174, 255};

/* Never silently truncate paths, commands, or resource names. */
static int format(char *out, size_t cap, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(out, cap, fmt, ap);
    va_end(ap);
    if (n < 0 || (size_t)n >= cap) { if (cap) out[0] = '\0'; return 0; }
    return 1;
}
static int copy(char *out, size_t cap, const char *src)
{
    size_t n = strlen(src);
    if (n >= cap) { if (cap) out[0] = '\0'; return 0; }
    memcpy(out, src, n + 1);
    return 1;
}
static int join(char *out, size_t cap, const char *dir, const char *name)
{
    return format(out, cap, "%s%s%s", dir, strcmp(dir, "/") ? "/" : "", name);
}
static int is_dir(const char *path)
{
    struct stat st;
    return stat(path, &st) == 0 && S_ISDIR(st.st_mode);
}
static const char *pick_tmp_root(void)
{
    const char *root = getenv("TMPDIR");
    return root && *root && is_dir(root) ? root : "/tmp";
}
static int is_file(const char *path)
{
    struct stat st;
    return stat(path, &st) == 0 && S_ISREG(st.st_mode);
}
static int suffix(const char *s, const char *end)
{
    size_t n = strlen(s), e = strlen(end);
    return n >= e && strcasecmp(s + n - e, end) == 0;
}
static int direct_data(const char *path)
{
    DIR *d = opendir(path);
    if (!d) return 0;
    int art = 0, maps = 0;
    struct dirent *e;
    char full[PATH_CAP];
    while ((e = readdir(d))) {
        if (strcasecmp(e->d_name, "ArtLib") && strcasecmp(e->d_name, "Maps")) continue;
        if (!join(full, sizeof full, path, e->d_name) || !is_dir(full)) continue;
        if (!strcasecmp(e->d_name, "ArtLib")) art = 1;
        else maps = 1;
    }
    closedir(d);
    return art && maps;
}
static int has_data(const char *path)
{
    if (direct_data(path)) return 1;
    DIR *d = opendir(path);
    if (!d) return 0;
    struct dirent *e;
    char full[PATH_CAP];
    int found = 0;
    while ((e = readdir(d))) {
        if (!strcasecmp(e->d_name, "app") && join(full, sizeof full, path, e->d_name) &&
            direct_data(full)) { found = 1; break; }
    }
    closedir(d);
    return found;
}
static int source_ok(const Wizard *w)
{
    return w->source[0] && (w->exe ? is_file(w->source) && suffix(w->source, ".exe") : has_data(w->source));
}
static void detect_in(Wizard *w, const char *root, int installers)
{
    DIR *d = opendir(root);
    if (!d) return;
    struct dirent *e;
    char full[PATH_CAP];
    while ((e = readdir(d))) {
        if (e->d_name[0] == '.' || !join(full, sizeof full, root, e->d_name)) continue;
        if (installers ? (!strncasecmp(e->d_name, "setup_siege_of_avalon", 21) &&
                          suffix(e->d_name, ".exe") && is_file(full)) : has_data(full)) {
            if (copy(w->source, sizeof w->source, full)) w->exe = installers;
            break;
        }
    }
    closedir(d);
}
static void auto_detect(Wizard *w)
{
    const char *home = getenv("HOME");
    if (!home) return;
    const char *const roots[] = {"Downloads", "Games/GOG", "GOG Games",
        ".local/share/Steam/steamapps/common", ".steam/steam/steamapps/common",
        ".steam/root/steamapps/common"};
    char path[PATH_CAP];
    for (size_t i = 0; i < sizeof roots / sizeof roots[0] && !w->source[0]; ++i)
        if (join(path, sizeof path, home, roots[i])) detect_in(w, path, i == 0);
    const char *xdg = getenv("XDG_DATA_HOME");
    if (!w->source[0] && xdg && join(path, sizeof path, xdg, "Steam/steamapps/common"))
        detect_in(w, path, 0);
}
static int entry_compare(const void *a, const void *b)
{
    const Entry *x = a, *y = b;
    if (x->directory != y->directory) return y->directory - x->directory;
    return strcasecmp(x->name, y->name);
}
static void browse_refresh(Browser *b)
{
    b->count = b->scroll = 0;
    DIR *d = opendir(b->path);
    if (!d) return;
    struct dirent *e;
    char path[PATH_CAP];
    while ((e = readdir(d)) && b->count < ENTRY_CAP) {
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
        if (!join(path, sizeof path, b->path, e->d_name)) continue;
        int dir = is_dir(path);
        if (!dir && (b->target != 0 || !suffix(e->d_name, ".exe") || !is_file(path))) continue;
        Entry *dst = &b->entries[b->count];
        if (!copy(dst->name, sizeof dst->name, e->d_name)) continue;
        dst->directory = dir;
        ++b->count;
    }
    closedir(d);
    qsort(b->entries, (size_t)b->count, sizeof b->entries[0], entry_compare);
}
static void browse_open(Wizard *w, int target)
{
    Browser *b = &w->browser;
    const char *home = getenv("HOME");
    if (!home || !is_dir(home)) home = "/";
    if (!copy(b->path, sizeof b->path, home)) copy(b->path, sizeof b->path, "/");
    b->target = target;
    b->open = 1;
    w->notice[0] = '\0';
    browse_refresh(b);
}
static void log_line(Wizard *w, const char *line)
{
    pthread_mutex_lock(&w->mutex);
    if (w->log_count == LOG_CAP) {
        memmove(w->logs[0], w->logs[1], (LOG_CAP - 1) * sizeof w->logs[0]);
        --w->log_count;
    }
    size_t i = 0;
    while (line[i] && line[i] != '\n' && line[i] != '\r' && i + 1 < LINE_CAP) {
        unsigned char c = (unsigned char)line[i];
        w->logs[w->log_count][i] = (c >= 32 && c <= 126) ? (char)c : ' ';
        ++i;
    }
    w->logs[w->log_count++][i] = '\0';
    if (w->progress < 94) w->progress += 2;
    pthread_mutex_unlock(&w->mutex);
}
static void progress(Wizard *w, int value)
{
    pthread_mutex_lock(&w->mutex);
    w->progress = value;
    pthread_mutex_unlock(&w->mutex);
}

/* Children touch only file descriptors before exec. No shell interpolation.
 * capture receives the first line (SHA-256); log mode streams backend messages.
 */
static int run(char *const args[], Wizard *logs, char *capture, size_t cap)
{
    int fds[2];
    if (pipe(fds) < 0) return 0;
    pid_t pid = fork();
    if (pid == 0) {
        if (dup2(fds[1], STDOUT_FILENO) < 0 || dup2(fds[1], STDERR_FILENO) < 0) _exit(126);
        close(fds[0]); close(fds[1]);
        execvp(args[0], args);
        _exit(127);
    }
    close(fds[1]);
    if (pid < 0) { close(fds[0]); return 0; }
    FILE *fp = fdopen(fds[0], "r");
    int read_ok = fp != NULL;
    if (fp) {
        char line[512];
        int first = 1;
        while (fgets(line, sizeof line, fp)) {
            if (logs) log_line(logs, line);
            if (capture && first && !copy(capture, cap, line)) read_ok = 0;
            first = 0;
        }
        if (ferror(fp)) read_ok = 0;
        fclose(fp);
    } else close(fds[0]);
    int status = 0;
    pid_t waited;
    do { waited = waitpid(pid, &status, 0); } while (waited < 0 && errno == EINTR);
    return read_ok && waited == pid && WIFEXITED(status) && WEXITSTATUS(status) == 0;
}
static int download(const char *url, const char *path)
{
    if (strncmp(url, "https://", 8) != 0) return 0;
    char *curl[] = {"curl", "-fsSL", "--proto", "=https", "--proto-redir", "=https",
        "--connect-timeout", "20", "--max-time", "300", "-o", (char *)path, (char *)url, NULL};
    if (run(curl, NULL, NULL, 0)) return 1;
    char *wget[] = {"wget", "-q", "--https-only", "--max-redirect=5",
        "--timeout=30", "--tries=1", "-O", (char *)path, (char *)url, NULL};
    return run(wget, NULL, NULL, 0);
}
static int checksum(const char *sums, const char *archive, const char *name)
{
    FILE *fp = fopen(sums, "r");
    if (!fp) return 0;
    char line[1024], wanted[65] = "";
    int count = 0;
    while (fgets(line, sizeof line, fp)) {
        size_t len = strlen(line);
        if (len < 67) continue;
        int valid = 1;
        for (size_t i = 0; i < 64; ++i)
            if (!isxdigit((unsigned char)line[i])) valid = 0;
        if (!valid || line[64] != ' ') continue;
        char *file = line + 65;
        if (*file == ' ' || *file == '*') ++file;
        file[strcspn(file, "\r\n")] = '\0';
        if (!strcmp(file, name)) {
            memcpy(wanted, line, 64); wanted[64] = '\0'; ++count;
        }
    }
    int good = !ferror(fp);
    fclose(fp);
    if (!good || count != 1) return 0;
    char actual[512] = "";
    char *sha[] = {"sha256sum", "--", (char *)archive, NULL};
    if (!run(sha, NULL, actual, sizeof actual)) {
        char *shasum[] = {"shasum", "-a", "256", "--", (char *)archive, NULL};
        actual[0] = '\0';
        if (!run(shasum, NULL, actual, sizeof actual)) return 0;
    }
    return strlen(actual) >= 65 && actual[64] == ' ' && !strncasecmp(actual, wanted, 64);
}
static const char *host_arch(void)
{
    struct utsname u;
    if (uname(&u) < 0) return NULL;
    if (!strcmp(u.machine, "aarch64") || !strcmp(u.machine, "arm64")) return "aarch64";
    if (!strcmp(u.machine, "x86_64") || !strcmp(u.machine, "amd64")) return "x86_64";
    return NULL;
}
static void *install_worker(void *arg)
{
    Wizard *w = arg;
    char work[PATH_CAP] = "", package[PATH_CAP], script[PATH_CAP];
    const char *embedded = getenv("AVALON_PKG_DIR");
    int ok = 0;
    if (embedded && *embedded) {
        if (!copy(package, sizeof package, embedded) ||
            !join(script, sizeof script, package, "install") || !is_file(script)) {
            log_line(w, "ERROR: Embedded native installer is missing."); goto done;
        }
        log_line(w, "Using bundled native Mega-Avalon package.");
    } else {
        const char *arch = host_arch();
        char name[256], dirname[256], archive[PATH_CAP], sums[PATH_CAP], url[512], sum_url[512];
        if (!arch) { log_line(w, "ERROR: Online packages support x86_64 and aarch64."); goto done; }
        if (!join(work, sizeof work, pick_tmp_root(), "avalon-setup.XXXXXX") || !mkdtemp(work)) {
            work[0] = '\0';
            log_line(w, "ERROR: Cannot create private download directory."); goto done;
        }
        if (!format(dirname, sizeof dirname, "avalon-native-port-%s-linux-%s", AVALON_SETUP_VERSION, arch) ||
            !format(name, sizeof name, "%s.tar.gz", dirname) ||
            !join(archive, sizeof archive, work, name) ||
            !join(sums, sizeof sums, work, "SHA256SUMS.txt") ||
            !format(url, sizeof url, "https://goodoldgames.dev/media/%s", name) ||
            !format(sum_url, sizeof sum_url,
                    "https://goodoldgames.dev/media/avalon-native-port-%s-SHA256SUMS-%s.txt", AVALON_SETUP_VERSION, arch)) {
            log_line(w, "ERROR: Package name is too long."); goto done;
        }
        log_line(w, "Downloading native engine from goodoldgames.dev...");
        progress(w, 15);
        if (!download(url, archive) || !download(sum_url, sums)) {
            log_line(w, "ERROR: Download failed; check network access and retry."); goto done;
        }
        log_line(w, "Verifying archive SHA-256...");
        progress(w, 35);
        if (!checksum(sums, archive, name)) {
            log_line(w, "ERROR: Archive checksum verification failed."); goto done;
        }
        log_line(w, "Unpacking verified native package...");
        char *tar[] = {"tar", "--no-same-owner", "--no-same-permissions", "-xzf", archive, "-C", work, NULL};
        if (!run(tar, NULL, NULL, 0) || !join(package, sizeof package, work, dirname)) {
            log_line(w, "ERROR: Could not extract native package."); goto done;
        }
        if (!join(script, sizeof script, package, "install") || !is_file(script)) {
            /* Also accept archives whose contents are directly at the root. */
            if (!copy(package, sizeof package, work) ||
                !join(script, sizeof script, package, "install") || !is_file(script)) {
                log_line(w, "ERROR: Downloaded package has no installer."); goto done;
            }
        }
    }
    progress(w, 50);
    log_line(w, "Installing engine and packing your own game data...");
    /* /bin/sh permits packaged install files without their executable bit. */
    char *args[28];
    size_t n = 0;
    args[n++] = "/bin/sh"; args[n++] = script;
    args[n++] = "--yes";
    if (w->overwrite_pak) args[n++] = "--force";
    args[n++] = w->exe ? "--gog-installer" : "--original";
    args[n++] = w->source;
    if (w->mods[0]) { args[n++] = "--mods-dir"; args[n++] = w->mods; }
    args[n++] = "--lang"; args[n++] = w->lang ? "de" : "en";
    args[n++] = "--ruleset"; args[n++] = w->classic ? "classic" : "arpg";
    args[n++] = "--visual"; args[n++] = (char *)filter_args[w->filter];
    args[n++] = "--aspect"; args[n++] = (char *)aspects[w->aspect];
    args[n++] = "--fullscreen"; args[n++] = w->fullscreen ? "on" : "off";
    if (!w->shortcuts) args[n++] = "--no-launcher";
    args[n] = NULL;
    ok = run(args, w, NULL, 0);
    if (!ok) log_line(w, "ERROR: Installation failed. Use Back to review the source and retry.");
done:
    if (work[0]) {
        char *remove[] = {"rm", "-rf", "--", work, NULL};
        if (!run(remove, NULL, NULL, 0)) log_line(w, "Warning: Could not remove temporary download directory.");
    }
    pthread_mutex_lock(&w->mutex);
    w->ok = ok;
    w->progress = ok ? 100 : w->progress;
    w->running = 0;
    pthread_mutex_unlock(&w->mutex);
    return NULL;
}

static int inside(int mx, int my, int x, int y, int width, int height)
{
    return mx >= x && my >= y && mx < x + width && my < y + height;
}
static void fill_rect(SDL_Renderer *ren, int x, int y, int width, int height, SDL_Color color)
{
    SDL_Rect r = {x, y, width, height};
    SDL_SetRenderDrawColor(ren, color.r, color.g, color.b, color.a);
    SDL_RenderFillRect(ren, &r);
}
static void draw_box(SDL_Renderer *ren, int x, int y, int width, int height, SDL_Color color)
{
    SDL_Rect r = {x, y, width, height};
    SDL_SetRenderDrawColor(ren, color.r, color.g, color.b, color.a);
    SDL_RenderDrawRect(ren, &r);
}
static void draw_text(SDL_Renderer *ren, int x, int y, const char *text, SDL_Color color, int scale)
{
    int start = x;
    for (const unsigned char *p = (const unsigned char *)text; *p; ++p) {
        if (*p == '\n') { x = start; y += 10 * scale; continue; }
        unsigned c = *p >= 32 && *p <= 126 ? *p : '?';
        for (int row = 0; row < 8; ++row)
            for (int col = 0; col < 8; ++col)
                if (font[c - 32][row] & (1u << col))
                    fill_rect(ren, x + col * scale, y + row * scale, scale, scale, color);
        x += 8 * scale;
    }
}
static void draw_button(SDL_Renderer *ren, int x, int y, int width, const char *label,
                        int mx, int my, int enabled)
{
    SDL_Color bg = {36, 42, 51, 255}, hover = {60, 56, 46, 255};
    fill_rect(ren, x, y, width, 32, enabled && inside(mx, my, x, y, width, 32) ? hover : bg);
    draw_box(ren, x, y, width, 32, enabled ? gold : muted);
    draw_text(ren, x + (width - (int)strlen(label) * 8) / 2, y + 12, label,
              enabled ? parchment : muted, 1);
}
static void draw_checkbox(SDL_Renderer *ren, int x, int y, int checked, const char *label)
{
    draw_box(ren, x, y, 18, 18, gold);
    if (checked) draw_text(ren, x + 1, y + 1, "x", gold, 2);
    draw_text(ren, x + 30, y + 5, label, parchment, 1);
}
static void draw_step_indicator(SDL_Renderer *ren, int step)
{
    const char *const names[] = {"1 Welcome", "2 Game Files", "3 Options", "4 Install", "5 Finish"};
    for (int i = 0; i < 5; ++i) {
        int x = 30 + i * 162;
        fill_rect(ren, x, 91, 150, 2, i <= step ? gold : muted);
        draw_text(ren, x, 105, names[i], i == step ? gold : muted, 1);
    }
}
static void path_box(SDL_Renderer *ren, int x, int y, int width, const char *path)
{
    draw_box(ren, x, y, width, 34, muted);
    SDL_Rect clip = {x + 8, y + 2, width - 16, 30};
    SDL_RenderSetClipRect(ren, &clip);
    draw_text(ren, x + 8, y + 13, path[0] ? path : "(None selected)", parchment, 1);
    SDL_RenderSetClipRect(ren, NULL);
}
static void draw_wizard(SDL_Renderer *ren, const Wizard *w, int mx, int my)
{
    SDL_Color bg = {22, 25, 31, 255};
    fill_rect(ren, 0, 0, WIN_W, WIN_H, bg);
    draw_text(ren, 30, 24, "SIEGE OF AVALON", gold, 3);
    draw_text(ren, 32, 60, "Native 64-bit port  /  Setup " AVALON_SETUP_VERSION, muted, 1);
    draw_step_indicator(ren, w->step);
    switch (w->step) {
    case 0:
        draw_text(ren, 32, 145, "Welcome to Mega-Avalon", parchment, 2);
        draw_text(ren, 32, 183, "Clean-room engine, GPL-3.0-or-later. Ships zero game data.", muted, 1);
        draw_text(ren, 32, 205, "Requires your own GOG Siege of Avalon: Anthology", gold, 1);
        draw_text(ren, 40, 245, "+ Ada 2022 + C23 zero-heap 16 MB slab", parchment, 1);
        draw_text(ren, 40, 273, "+ Chapters 1-6 + 7 bilingual SoAmigos mods", parchment, 1);
        draw_text(ren, 40, 301, "+ Diablo II ARPG mode or Classic Purist rules", parchment, 1);
        draw_text(ren, 40, 329, "+ Linear / Sharp / Integer / CRT display filters", parchment, 1);
        draw_text(ren, 40, 357, "+ 4:3 / 16:10 / 16:9 widescreen", parchment, 1);
        draw_text(ren, 40, 385, "+ Gamepad + Touch", parchment, 1);
        break;
    case 1:
        draw_text(ren, 32, 145, "Your GOG installer or installed game folder", parchment, 1);
        path_box(ren, 32, 168, 796, w->source);
        draw_button(ren, 32, 214, 168, "Browse .exe...", mx, my, 1);
        draw_button(ren, 216, 214, 184, "Browse Folder...", mx, my, 1);
        draw_text(ren, 424, 227, source_ok(w) ? "Source verified" : "Select valid game files",
                  source_ok(w) ? gold : muted, 1);
        draw_text(ren, 32, 275, "Optional SoAmigos mods directory", parchment, 1);
        path_box(ren, 32, 298, 796, w->mods);
        draw_button(ren, 32, 344, 168, "Browse Mods...", mx, my, 1);
        draw_button(ren, 216, 344, 96, "Clear", mx, my, 1);
        draw_text(ren, 32, 401, "Folders must contain ArtLib + Maps (or an app/ subfolder).", muted, 1);
        break;
    case 2: {
        const char *labels[] = {"Language", "Ruleset", "Display Filter", "Aspect Ratio"};
        const char *values[] = {w->lang ? "Deutsch" : "English",
            w->classic ? "Classic Purist" : "ARPG D2 Mode", filters[w->filter], aspects[w->aspect]};
        for (int i = 0; i < 4; ++i) {
            draw_text(ren, 40, 156 + 38 * i, labels[i], parchment, 1);
            draw_button(ren, 360, 144 + 38 * i, 400, values[i], mx, my, 1);
        }
        draw_checkbox(ren, 40, 302, w->fullscreen, "Fullscreen Desktop");
        draw_checkbox(ren, 40, 334, w->shortcuts, "Desktop & App Menu Shortcuts");
        draw_checkbox(ren, 40, 366, w->launch, "Launch after setup");
        draw_checkbox(ren, 40, 398, w->overwrite_pak, "Overwrite existing avalon.pak (if present)");
        break;
    }
    case 3: {
        char label[80];
        format(label, sizeof label, "%s  %d%%", w->running ? "Installing..." :
               (w->ok ? "Installed" : "Installation failed"), w->progress);
        draw_text(ren, 32, 145, label, parchment, 2);
        draw_box(ren, 32, 178, 796, 22, gold);
        int value = w->progress < 0 ? 0 : (w->progress > 100 ? 100 : w->progress);
        fill_rect(ren, 35, 181, 790 * value / 100, 16, gold);
        SDL_Rect clip = {32, 215, 796, 210};
        SDL_RenderSetClipRect(ren, &clip);
        for (int i = 0; i < w->log_count; ++i)
            draw_text(ren, 32, 216 + i * 19, w->logs[i], muted, 1);
        SDL_RenderSetClipRect(ren, NULL);
        break;
    }
    case 4:
        draw_text(ren, 32, 151, "Avalon is ready", gold, 3);
        draw_text(ren, 32, 212, "Start the game:", parchment, 1);
        draw_text(ren, 32, 239, "~/.local/bin/avalon-native", gold, 1);
        draw_text(ren, 32, 284, "Your saves:", parchment, 1);
        draw_text(ren, 32, 311, "~/.local/share/avalon-native-port/saves", gold, 1);
        draw_checkbox(ren, 32, 368, w->launch, "Launch now");
        break;
    }
    if (w->notice[0]) draw_text(ren, 32, 431, w->notice, gold, 1);
    if (w->step < 3) {
        draw_button(ren, 32, 460, 112, "Cancel", mx, my, 1);
        if (w->step) draw_button(ren, 580, 460, 112, "Back", mx, my, 1);
        draw_button(ren, 708, 460, 120, w->step == 2 ? "Install" : "Next", mx, my,
                    w->step != 1 || source_ok(w));
    } else if (w->step == 4) draw_button(ren, 708, 460, 120, "Finish", mx, my, 1);
    else if (!w->running) {
        draw_button(ren, 580, 460, 112, "Back", mx, my, 1);
        draw_button(ren, 708, 460, 120, "Close", mx, my, 1);
    }
    if (w->browser.open) {
        const Browser *b = &w->browser;
        SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_BLEND);
        fill_rect(ren, 0, 0, WIN_W, WIN_H, (SDL_Color){0, 0, 0, 190});
        SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_NONE);
        fill_rect(ren, 50, 100, 760, 344, bg);
        draw_box(ren, 50, 100, 760, 344, gold);
        path_box(ren, 64, 110, 732, b->path);
        draw_button(ren, 64, 150, 144, ".. (Up)", mx, my, 1);
        draw_button(ren, 688, 150, 108, "Scroll Up", mx, my, b->scroll > 0);
        SDL_Rect clip = {64, 190, 720, 192};
        SDL_RenderSetClipRect(ren, &clip);
        for (int row = 0; row < 8 && b->scroll + row < b->count; ++row) {
            const Entry *e = &b->entries[b->scroll + row];
            int y = 190 + row * 24;
            if (inside(mx, my, 64, y, 720, 24))
                fill_rect(ren, 64, y, 720, 24, (SDL_Color){48, 53, 62, 255});
            draw_text(ren, 68, y + 8, e->directory ? "+" : " ", gold, 1);
            draw_text(ren, 88, y + 8, e->name, e->directory ? gold : parchment, 1);
        }
        SDL_RenderSetClipRect(ren, NULL);
        draw_button(ren, 64, 399, 108, "Cancel", mx, my, 1);
        if (b->target != 0) draw_button(ren, 190, 399, 144, "Use Folder", mx, my, 1);
        draw_button(ren, 672, 399, 124, "Scroll Down", mx, my, b->scroll + 8 < b->count);
    }
}
static void browse_scroll(Browser *b, int delta)
{
    int max = b->count > 8 ? b->count - 8 : 0;
    b->scroll += delta;
    if (b->scroll < 0) b->scroll = 0;
    if (b->scroll > max) b->scroll = max;
}
static void browse_select(Wizard *w, const char *path)
{
    int target = w->browser.target;
    char *dest = target == 2 ? w->mods : w->source;
    if (!copy(dest, PATH_CAP, path)) { copy(w->notice, sizeof w->notice, "Path is too long."); return; }
    if (target != 2) w->exe = target == 0;
    w->browser.open = 0;
}
static void browse_click(Wizard *w, int x, int y)
{
    Browser *b = &w->browser;
    if (inside(x, y, 64, 150, 144, 32)) {
        char *slash = strrchr(b->path, '/');
        if (slash == b->path) b->path[1] = '\0';
        else if (slash) *slash = '\0';
        browse_refresh(b);
    } else if (inside(x, y, 64, 399, 108, 32)) b->open = 0;
    else if (b->target != 0 && inside(x, y, 190, 399, 144, 32)) browse_select(w, b->path);
    else if (inside(x, y, 688, 150, 108, 32)) browse_scroll(b, -8);
    else if (inside(x, y, 672, 399, 124, 32)) browse_scroll(b, 8);
    else if (inside(x, y, 64, 190, 720, 192)) {
        int index = b->scroll + (y - 190) / 24;
        char path[PATH_CAP];
        if (index >= b->count || !join(path, sizeof path, b->path, b->entries[index].name)) return;
        if (b->entries[index].directory) {
            copy(b->path, sizeof b->path, path); browse_refresh(b);
        } else browse_select(w, path);
    }
}
static int launch_game(Wizard *w)
{
    char path[PATH_CAP];
    const char *home = getenv("HOME");
    if (!home || !join(path, sizeof path, home, ".local/bin/avalon-native") || access(path, X_OK)) {
        copy(w->notice, sizeof w->notice, "Cannot find executable ~/.local/bin/avalon-native"); return 0;
    }
    pid_t pid = fork();
    if (pid == 0) {
        if (setsid() < 0) _exit(1);
        pid_t child = fork();
        if (child < 0) _exit(1);
        if (child > 0) _exit(0);
        int fd = open("/dev/null", O_RDWR);
        if (fd < 0) _exit(1);
        for (int i = 0; i < 3; ++i) if (dup2(fd, i) < 0) _exit(1);
        if (fd > 2) close(fd);
        execl(path, path, (char *)NULL);
        _exit(127);
    }
    int status = 0;
    pid_t waited = -1;
    if (pid > 0) do { waited = waitpid(pid, &status, 0); } while (waited < 0 && errno == EINTR);
    if (waited == pid && pid > 0 && WIFEXITED(status) && WEXITSTATUS(status) == 0) return 1;
    copy(w->notice, sizeof w->notice, "Could not launch Avalon. Try the launcher manually.");
    return 0;
}
static void wizard_click(Wizard *w, int x, int y, int *quit)
{
    if (w->browser.open) { browse_click(w, x, y); return; }
    w->notice[0] = '\0';
    if (w->step == 4) {
        if (inside(x, y, 32, 368, 300, 22)) w->launch = !w->launch;
        if (inside(x, y, 708, 460, 120, 32) && (!w->launch || launch_game(w))) *quit = 1;
        return;
    }
    if (w->step == 3) {
        if (!w->running && inside(x, y, 580, 460, 112, 32)) w->step = 2;
        if (!w->running && inside(x, y, 708, 460, 120, 32)) *quit = 1;
        return;
    }
    if (inside(x, y, 32, 460, 112, 32)) { *quit = 1; return; }
    if (w->step && inside(x, y, 580, 460, 112, 32)) { --w->step; return; }
    if (w->step == 1) {
        if (inside(x, y, 32, 214, 168, 32)) browse_open(w, 0);
        if (inside(x, y, 216, 214, 184, 32)) browse_open(w, 1);
        if (inside(x, y, 32, 344, 168, 32)) browse_open(w, 2);
        if (inside(x, y, 216, 344, 96, 32)) w->mods[0] = '\0';
    } else if (w->step == 2) {
        if (inside(x, y, 360, 144, 400, 32)) w->lang = !w->lang;
        if (inside(x, y, 360, 182, 400, 32)) w->classic = !w->classic;
        if (inside(x, y, 360, 220, 400, 32)) w->filter = (w->filter + 1) % 4;
        if (inside(x, y, 360, 258, 400, 32)) w->aspect = (w->aspect + 1) % 3;
        if (inside(x, y, 40, 302, 600, 22)) w->fullscreen = !w->fullscreen;
        if (inside(x, y, 40, 334, 600, 22)) w->shortcuts = !w->shortcuts;
        if (inside(x, y, 40, 366, 600, 22)) w->launch = !w->launch;
        if (inside(x, y, 40, 398, 600, 22)) w->overwrite_pak = !w->overwrite_pak;
    }
    if (!inside(x, y, 708, 460, 120, 32)) return;
    if (w->step < 2) { if (w->step == 0 || source_ok(w)) ++w->step; return; }
    if (!source_ok(w)) { w->step = 1; return; }
    w->step = 3; w->running = 1; w->ok = w->progress = w->log_count = 0;
    int error = pthread_create(&w->worker, NULL, install_worker, w);
    if (error) {
        w->running = 0;
        format(w->notice, sizeof w->notice, "Cannot start installer: %s", strerror(error));
    } else w->thread_created = 1;
}
static void wizard_init(Wizard *w)
{
    memset(w, 0, sizeof *w);
    w->filter = 3; w->shortcuts = w->launch = 1;
}
static int dump_ppm(const char *path, int step)
{
    if (SDL_Init(0) < 0) return 1;
    SDL_Surface *surf = SDL_CreateRGBSurfaceWithFormat(0, WIN_W, WIN_H, 24, SDL_PIXELFORMAT_RGB24);
    SDL_Renderer *ren = surf ? SDL_CreateSoftwareRenderer(surf) : NULL;
    int ok = 0;
    if (ren) {
        Wizard w;
        wizard_init(&w); w.step = step;
        draw_wizard(ren, &w, -1, -1); SDL_RenderPresent(ren);
        FILE *fp = fopen(path, "wb");
        if (fp) {
            ok = fprintf(fp, "P6\n%d %d\n255\n", WIN_W, WIN_H) > 0;
            for (int y = 0; y < WIN_H && ok; ++y)
                ok = fwrite((const uint8_t *)surf->pixels + (size_t)y * surf->pitch,
                            1, WIN_W * 3, fp) == WIN_W * 3;
            if (fclose(fp)) ok = 0;
        }
    }
    if (ren) SDL_DestroyRenderer(ren);
    if (surf) SDL_FreeSurface(surf);
    SDL_Quit();
    return ok ? 0 : 1;
}
int main(int argc, char **argv)
{
    const char *dump = NULL;
    int step = 0, have_step = 0;
    for (int i = 1; i < argc; ++i) {
        if (!strcmp(argv[i], "--version")) { printf("avalon-setup-gui v" AVALON_SETUP_VERSION "\n"); return 0; }
        if (!strcmp(argv[i], "--dump-ppm") && i + 1 < argc) dump = argv[++i];
        else if (!strcmp(argv[i], "--step") && i + 1 < argc) {
            const char *value = argv[++i];
            if (strlen(value) != 1 || *value < '0' || *value > '4') goto usage;
            step = *value - '0'; have_step = 1;
        } else goto usage;
    }
    if (dump) return dump_ppm(dump, step);
    if (have_step) goto usage;
    if (SDL_Init(SDL_INIT_VIDEO) < 0) { fprintf(stderr, "SDL: %s\n", SDL_GetError()); return 1; }
    SDL_Window *window = SDL_CreateWindow(TITLE, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, WIN_W, WIN_H, SDL_WINDOW_SHOWN);
    SDL_Renderer *ren = window ? SDL_CreateRenderer(window, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC) : NULL;
    if (!ren && window) ren = SDL_CreateRenderer(window, -1, SDL_RENDERER_SOFTWARE);
    if (!ren) {
        fprintf(stderr, "SDL: %s\n", SDL_GetError());
        if (window) SDL_DestroyWindow(window);
        SDL_Quit(); return 1;
    }
    Wizard w;
    wizard_init(&w);
    if (pthread_mutex_init(&w.mutex, NULL)) {
        fprintf(stderr, "Cannot initialize installer mutex.\n");
        SDL_DestroyRenderer(ren); SDL_DestroyWindow(window); SDL_Quit(); return 1;
    }
    auto_detect(&w);
    int quit = 0;
    while (!quit) {
        pthread_mutex_lock(&w.mutex);
        int running = w.running;
        pthread_mutex_unlock(&w.mutex);
        if (w.thread_created && !running) {
            pthread_join(w.worker, NULL); w.thread_created = 0;
            if (w.ok) w.step = 4;
        }
        SDL_Event event;
        while (!quit && SDL_PollEvent(&event)) {
            if (event.type == SDL_QUIT || (event.type == SDL_KEYDOWN && event.key.keysym.sym == SDLK_ESCAPE)) {
                if (w.browser.open) w.browser.open = 0;
                else if (!running) quit = 1;
                else copy(w.notice, sizeof w.notice, "Please wait for installation to finish.");
            } else if (event.type == SDL_MOUSEWHEEL && w.browser.open)
                browse_scroll(&w.browser, event.wheel.y > 0 ? -3 : (event.wheel.y < 0 ? 3 : 0));
            else if (event.type == SDL_MOUSEBUTTONUP && event.button.button == SDL_BUTTON_LEFT) {
                if (!running) wizard_click(&w, event.button.x, event.button.y, &quit);
                /* Starting the worker blocks further input until the next frame. */
                if (w.thread_created) break;
            }
        }
        int mx, my;
        SDL_GetMouseState(&mx, &my);
        pthread_mutex_lock(&w.mutex);
        draw_wizard(ren, &w, mx, my);
        pthread_mutex_unlock(&w.mutex);
        SDL_RenderPresent(ren); SDL_Delay(16);
    }
    pthread_mutex_destroy(&w.mutex);
    SDL_DestroyRenderer(ren); SDL_DestroyWindow(window); SDL_Quit();
    return 0;
usage:
    fprintf(stderr, "Usage: %s [--version | --dump-ppm PATH [--step 0..4]]\n", argv[0]);
    return 2;
}
