/*
 * SampleBoot - full-screen boot selector UI for the Akai MPC Sample.
 *
 * Lists the stock firmware and every OS folder in <autorun>/mods, shows each
 * one's image (or a generated title screen) on the 320x240 screen (/dev/fb0,
 * or DRM/KMS where there is no fb0, as on firmware 1.4.0.8), reads
 * the surface encoder (raw MIDI) and the power button (evdev), and prints the
 * chosen entry's id ("stock" or the folder name) on stdout. Starting the
 * chosen system is left to the calling script.
 *
 * Controls: turn encoder = browse, push encoder = start,
 *           no input for --timeout seconds = start the shown entry,
 *           POWER = ask whether to switch off (push encoder or POWER again
 *           to confirm, turn encoder to go back; prints "__poweroff").
 *
 * Exit status: 0 with the id (or "__poweroff") on stdout, 1 on a fatal error (the caller then
 * starts the stock app).
 */
#define _GNU_SOURCE
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/input.h>
#include <math.h>
#include <sound/asound.h>
#include <sys/ioctl.h>
#include <sys/mount.h>
#include <linux/fs.h>
#include <sys/mman.h>
#include <drm/drm.h>
#include <drm/drm_mode.h>
#include <poll.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#define STBI_ONLY_PNG
#define STBI_ONLY_JPEG
#define STBI_ONLY_BMP
#define STB_IMAGE_IMPLEMENTATION
#include "stb_image.h"
#include "font_data.h"
#include "shift_keys.h"

#define W 320
#define H 240
#define FRAME_BYTES (W * H * 4)
#define MAX_ENTRIES 64
#define BAR 46        /* height of the top and bottom bars, for laying out their text */
#define BAR_TOP_H 45  /* the top bar covers rows 0-44, its line is row 44 */
#define BAR_BOT_Y 195 /* the bottom bar covers rows 195-239, its line is row 195 */
/* Between them, rows 45-194 (150 px) are the same in every view. */
#define CONFIRM_S 10  /* the switch-off question goes back to the menu after this */
#define VERSION "1.1.0-dev28"
#define ARROW_H 18      /* height of the browse arrows, px */
#define ARROW_X 18.5    /* centre of the left one: 13 px from the edge, as from the bottom (the right one mirrors it) */
#define ARROW_SW 1.2    /* their stroke width, px */
#define SPLASH_REVEAL 0.8  /* seconds the splash takes to appear, line by line */

/* ------------------------------------------------------------------ options */
static const char *opt_autorun, *opt_last = "", *opt_fb = "/dev/fb0";
static const char *opt_cards = "/proc/asound/cards", *opt_snd = "/dev/snd";
static const char *opt_input_class = "/sys/class/input", *opt_input_dir = "/dev/input";
static const char *opt_stock_bin = "/usr/bin/MPC Sample";
static const char *opt_splash = "dark";   /* dark, light or off: autorun/sampleboot/splash-<name>.png */
static double opt_splash_time = 2;
static int opt_splash_bands = 1;            /* SPLASH_STYLE: bands (with the scan line) or lines (1.0) */
#define SPLASH_BANDS 34     /* the bands the logo appears in, as on sampleboot.com */
static void splash_frame_bands(const uint32_t *img, int rows, int beam_a);
static int opt_timeout = 10, opt_timeout_browse = 20, opt_hold_cs = 80, opt_beep = 100;
static const char *opt_state = "/run/sampleboot";   /* where the codec volume is kept while lowered */
static volatile int main_volume = -1;                 /* surface Main Volume knob, 0..127, -1 = unknown */

/* The log: with --log, the boot's log file on the card, opened for each line
 * (no file stays open on the card, so it can be lent to a computer); while
 * the card is lent, lines wait in RAM and go to the card when it is back.
 * Without --log, stderr. */
static const char *opt_log;
static int card_lent;
static char log_wait[16384];
static size_t log_wait_n;
static pthread_mutex_t log_mx = PTHREAD_MUTEX_INITIALIZER;
static void log_line(const char *line, size_t n) {
    pthread_mutex_lock(&log_mx);
    int fd = -1;
    if (opt_log && !card_lent) fd = open(opt_log, O_WRONLY | O_APPEND | O_CREAT | O_CLOEXEC, 0644);
    if (fd >= 0) {
        if (log_wait_n && write(fd, log_wait, log_wait_n) >= 0) log_wait_n = 0;
        if (write(fd, line, n) < 0) { /* nothing to do */ }
        close(fd);
    } else if (opt_log && card_lent) {
        if (log_wait_n + n <= sizeof log_wait) { memcpy(log_wait + log_wait_n, line, n); log_wait_n += n; }
    } else if (write(2, line, n) < 0) { /* nothing to do */ }
    pthread_mutex_unlock(&log_mx);
}
static void logf_(const char *fmt, ...) {   /* one write per line: threads do not mix */
    char line[1024];
    va_list ap; va_start(ap, fmt);
    int n = snprintf(line, sizeof line, "sampleboot-ui: ");
    n += vsnprintf(line + n, sizeof line - n - 1, fmt, ap);
    va_end(ap);
    if (n > (int)sizeof line - 2) n = (int)sizeof line - 2;
    line[n++] = '\n';
    log_line(line, (size_t)n);
}

static double now_s(void) {
    struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec + t.tv_nsec / 1e9;
}

/* ------------------------------------------------------------------ drawing */
static uint32_t fb[W * H];

static inline uint32_t rgb(int r, int g, int b) { return (uint32_t)r << 16 | (uint32_t)g << 8 | (uint32_t)b; }

static inline void blend_px(int x, int y, uint32_t c, int a) { /* a: 0..255 */
    if ((unsigned)x >= W || (unsigned)y >= H || a <= 0) return;
    uint32_t *p = &fb[y * W + x];
    if (a >= 255) { *p = c; return; }
    int r = ((*p >> 16 & 255) * (255 - a) + (c >> 16 & 255) * a) / 255;
    int g = ((*p >> 8 & 255) * (255 - a) + (c >> 8 & 255) * a) / 255;
    int b = ((*p & 255) * (255 - a) + (c & 255) * a) / 255;
    *p = rgb(r, g, b);
}

static void fill(int x0, int y0, int w, int h, uint32_t c, int a) {
    for (int y = y0; y < y0 + h; y++)
        for (int x = x0; x < x0 + w; x++) blend_px(x, y, c, a);
}

/* Open arrow ("<" or ">"): two strokes at 45 degrees meeting at a square tip,
 * antialiased with 4x4 samples per pixel. (cx, cy) is the centre of the arrow,
 * h its height, sw the stroke width; dir -1 points left, +1 right. */
static int in_stroke(double px, double py, double sx, double sy, double ux, double uy, double len, double hw) {
    double dx = px - sx, dy = py - sy, t = dx * ux + dy * uy, d = dx * uy - dy * ux;
    return t >= 0 && t <= len && d >= -hw && d <= hw;
}
static void chevron(double cx, double cy, double h, double sw, int dir, uint32_t c) {
    double half = h / 2, hw = sw / 2, k = 0.70710678118654752;   /* 1/sqrt(2) */
    double tx = cx + dir * half / 2, len = half / k + hw;            /* each arm, + hw past the tip */
    double ux = -dir * k;                                            /* from the tip towards the ends */
    double s1x = tx - ux * hw, s1y = cy + k * hw, s2x = s1x, s2y = cy - k * hw;  /* starts, back past the tip */
    int x0 = (int)floor(cx - half / 2 - sw), x1 = (int)ceil(cx + half / 2 + sw);
    int y0 = (int)floor(cy - half - sw), y1 = (int)ceil(cy + half + sw);
    for (int y = y0; y <= y1; y++)
        for (int x = x0; x <= x1; x++) {
            int n = 0;
            for (int j = 0; j < 4; j++)
                for (int i = 0; i < 4; i++) {
                    double px = x + (i + 0.5) / 4, py = y + (j + 0.5) / 4;
                    n += in_stroke(px, py, s1x, s1y, ux, -k, len, hw) || in_stroke(px, py, s2x, s2y, ux, k, len, hw);
                }
            if (n) blend_px(x, y, c, n * 255 / 16);
        }
}

/* UTF-8 -> code point; advances *s. Invalid bytes become '?'. */
static uint32_t utf8_next(const char **s) {
    const unsigned char *p = (const unsigned char *)*s;
    uint32_t cp; int n;
    if (p[0] < 0x80) { cp = p[0]; n = 1; }
    else if ((p[0] & 0xe0) == 0xc0 && (p[1] & 0xc0) == 0x80) { cp = (p[0] & 0x1f) << 6 | (p[1] & 0x3f); n = 2; }
    else if ((p[0] & 0xf0) == 0xe0 && (p[1] & 0xc0) == 0x80 && (p[2] & 0xc0) == 0x80) {
        cp = (p[0] & 0x0f) << 12 | (p[1] & 0x3f) << 6 | (p[2] & 0x3f); n = 3;
    } else { cp = '?'; n = 1; while (p[n] && (p[n] & 0xc0) == 0x80) n++; }
    *s += n;
    return cp;
}

static const glyph_t *glyph(const font_t *f, uint32_t cp) {
    int i;
    if (cp >= 32 && cp <= 126) i = cp - 32;
    else if (cp >= 160 && cp <= 255) i = 95 + cp - 160;
    else if (cp == 0x2026) i = 191;
    else i = '?' - 32;
    return &f->g[i];
}

static int text_w(const font_t *f, const char *s) {
    int w = 0;
    while (*s) w += glyph(f, utf8_next(&s))->adv;
    return w;
}

static void text(const font_t *f, int x, int baseline, const char *s, uint32_t c) {
    while (*s) {
        const glyph_t *g = glyph(f, utf8_next(&s));
        const uint8_t *px = f->px + g->off;
        for (int yy = 0; yy < g->h; yy++)
            for (int xx = 0; xx < g->w; xx++)
                blend_px(x + g->x + xx, baseline + g->y + yy, c, px[yy * g->w + xx]);
        x += g->adv;
    }
}

/* Copies s into out, cut with an ellipsis so it fits maxw pixels. */
static void fit(const font_t *f, const char *s, int maxw, char *out, size_t outsz) {
    snprintf(out, outsz, "%s", s);
    if (text_w(f, out) <= maxw) return;
    size_t n = strlen(out);
    while (n > 0) {
        do n--; while (n > 0 && ((unsigned char)out[n] & 0xc0) == 0x80);
        char tmp[512];
        snprintf(tmp, sizeof tmp, "%.*s\xe2\x80\xa6", (int)n, out);
        if (text_w(f, tmp) <= maxw || n == 0) { snprintf(out, outsz, "%s", tmp); return; }
    }
}

static void text_center(const font_t *f, int cx, int baseline, const char *s, int maxw, uint32_t c) {
    char buf[512];
    fit(f, s, maxw, buf, sizeof buf);
    text(f, cx - text_w(f, buf) / 2, baseline, buf, c);
}

/* ------------------------------------------------------------------ entries */
typedef struct {
    char id[256];          /* "stock" or the folder name in mods/ */
    char label[160];       /* name shown on screen */
    char image[1024];       /* image file, "" for the generated screen */
    char script[512];      /* the OS's start script, relative to its folder */
    uint32_t *pix;         /* decoded image, W*H, loaded on first view */
    int loaded;
    int fav;               /* a favourite (SHIFT + left button above the screen) */
} entry_t;

/* pool: every entry found; entries: the ones shown, in order (all of them, or
 * the stock firmware and the favourites). */
static entry_t pool[MAX_ENTRIES], entries[MAX_ENTRIES];
static int n_pool, n_entries;
static int fav_only;                       /* SHIFT + middle: show only the favourites */
/* A short message over the menu for a while: two lines. */
static char toast_l1[80], toast_l2[80];
static double toast_until;
static int n_favs(void) { int n = 0; for (int j = 0; j < n_pool; j++) n += pool[j].fav; return n; }
static void toast_for(const char *l1, const char *l2, double s) {
    snprintf(toast_l1, sizeof toast_l1, "%s", l1);
    snprintf(toast_l2, sizeof toast_l2, "%s", l2);
    toast_until = now_s() + s;
}
static void toast(const char *l1, const char *l2) { toast_for(l1, l2, 2.5); }
static char fav_ids[MAX_ENTRIES][256];     /* favourites read from menu.state */
static int n_fav_ids;

/* Menu view and sort order: VIEW and SORT in sampleboot.conf, then the last
 * choice made on the MPC (SHIFT + the buttons above the screen), kept in
 * autorun/sampleboot/menu.state. */
enum { VIEW_CAROUSEL, VIEW_LIST };
enum { SORT_AZ, SORT_ZA };
static int view_mode = VIEW_CAROUSEL, sort_mode = SORT_AZ;

static const char *IMG_EXT[] = {"png", "jpg", "jpeg", "bmp", "raw"};

static int is_file(const char *p, off_t *size) {
    struct stat st;
    if (stat(p, &st) != 0 || !S_ISREG(st.st_mode)) return 0;
    if (size) *size = st.st_size;
    return 1;
}

/* Image for a folder: <base>.png/.jpg/.jpeg/.bmp/.raw (any letter case), else
 * (if any_raw) any top-level file of exactly 320x240x4 bytes, e.g. SampQOL's
 * qol-splash.raw. */
static void find_image(const char *dir, const char *base, int any_raw, char *out, size_t outsz) {
    out[0] = 0;
    DIR *d = opendir(dir);
    if (!d) return;
    struct dirent *e;
    char best[1024] = "", raw[1024] = "";
    int best_rank = 99;
    while ((e = readdir(d))) {
        if (e->d_name[0] == '.') continue;
        char *dot = strrchr(e->d_name, '.');
        if (!dot) continue;
        char path[1024];
        snprintf(path, sizeof path, "%s/%s", dir, e->d_name);
        off_t size;
        if (!is_file(path, &size)) continue;
        size_t bl = strlen(base);
        if ((size_t)(dot - e->d_name) == bl && strncasecmp(e->d_name, base, bl) == 0)
            for (int i = 0; i < 5; i++)
                if (strcasecmp(dot + 1, IMG_EXT[i]) == 0 && i < best_rank) { best_rank = i; snprintf(best, sizeof best, "%s", path); }
        if (any_raw && !raw[0] && strcasecmp(dot + 1, "raw") == 0 && size == FRAME_BYTES)
            snprintf(raw, sizeof raw, "%s", path);
    }
    closedir(d);
    snprintf(out, outsz, "%s", best[0] ? best : raw);
}

static void read_line(const char *path, char *out, size_t outsz) {
    out[0] = 0;
    FILE *f = fopen(path, "r");
    if (!f) return;
    if (fgets(out, (int)outsz, f)) out[strcspn(out, "\r\n")] = 0;
    fclose(f);
    if ((unsigned char)out[0] == 0xef && (unsigned char)out[1] == 0xbb && (unsigned char)out[2] == 0xbf)
        memmove(out, out + 3, strlen(out + 3) + 1);           /* UTF-8 BOM */
    /* trim */
    char *s = out; while (isspace((unsigned char)*s)) s++;
    memmove(out, s, strlen(s) + 1);
    size_t n = strlen(out); while (n && isspace((unsigned char)out[n - 1])) out[--n] = 0;
}

/* Custom menu name: first line of sampleboot.txt in dir. Empty if none. */
static void read_label(const char *dir, char *out, size_t outsz) {
    char p[1100];
    snprintf(p, sizeof p, "%s/sampleboot.txt", dir);
    read_line(p, out, outsz);
}

static int stock_custom;   /* the stock entry was renamed with sampleboot/sampleboot.txt */

/* The script the firmware would run for this OS folder: the first
 * "scripts" path in its autorun.json that names a file in the folder (MPC
 * Simple's is launcher.sh), else autorun.sh (Melodee, SampQOL OS). Writes the
 * name, relative to dir, into out; returns 0 when found. */
static int entry_script(const char *dir, char *out, size_t outsz) {
    char p[1200];
    snprintf(p, sizeof p, "%s/autorun.json", dir);
    FILE *f = fopen(p, "rb");
    if (f) {
        static char js[65536];
        size_t n = fread(js, 1, sizeof js - 1, f);
        fclose(f);
        js[n] = 0;
        for (char *q = js; (q = strstr(q, "\"path\"")); ) {
            q += 6;
            while (isspace((unsigned char)*q)) q++;
            if (*q != ':') continue;
            q++;
            while (isspace((unsigned char)*q)) q++;
            if (*q != '"') continue;
            char *e = strchr(++q, '"');
            if (!e) break;
            size_t len = (size_t)(e - q);
            if (len && len < outsz && *q != '/') {
                char name[512];
                snprintf(name, sizeof name, "%.*s", (int)len, q);
                if (!strstr(name, "..")) {
                    snprintf(p, sizeof p, "%s/%s", dir, name);
                    if (is_file(p, NULL)) { snprintf(out, outsz, "%s", name); return 0; }
                }
            }
            q = e + 1;
        }
    }
    snprintf(p, sizeof p, "%s/autorun.sh", dir);
    if (is_file(p, NULL)) { snprintf(out, outsz, "autorun.sh"); return 0; }
    return -1;
}

static int cmp_entry(const void *a, const void *b) {
    int c = strcasecmp(((const entry_t *)a)->label, ((const entry_t *)b)->label);
    if (!c) c = strcmp(((const entry_t *)a)->id, ((const entry_t *)b)->id);
    return sort_mode == SORT_ZA ? -c : c;
}

/* Sorts the systems after the stock entry, which always stays first. */
static void sort_entries(void) {
    int f = n_entries && !strcmp(entries[0].id, "stock");    /* the stock firmware, when shown, stays first */
    if (n_entries - f > 1) qsort(&entries[f], (size_t)(n_entries - f), sizeof(entry_t), cmp_entry);
}

/* The name filter: letters typed with the pads. Upper and lower case are the
 * same, and so are a space, '-' and '_' (folder names often use them in place
 * of spaces). */
static char name_filter[48];
static void stock_label(char *out, size_t n);
static int norm_ch(int c) {
    c = tolower(c);
    return c == '-' || c == '_' ? ' ' : c;
}
static int name_has(const char *name, const char *f) {
    if (!*f) return 1;
    for (; *name; name++) {
        int k = 0;
        while (f[k] && name[k] && norm_ch((unsigned char)name[k]) == norm_ch((unsigned char)f[k])) k++;
        if (!f[k]) return 1;
    }
    return 0;
}
static int pool_matches(int j, const char *f) {
    if (!*f) return 1;
    if (!strcmp(pool[j].id, "stock")) { char b[160]; stock_label(b, sizeof b); return name_has(b, f); }
    return name_has(pool[j].label, f) || name_has(pool[j].id, f);
}

/* Shows the stock firmware and all the systems, or only the favourites,
 * sorted, and only those whose name has the filter's letters (with a filter,
 * the stock firmware too); returns the position of the entry keep_id, or 0.
 * With a filter nothing may match: then n_entries is 0. */
static int rebuild_view(const char *keep_id) {
    for (int i = 0; i < n_entries; i++)            /* keep images already loaded */
        for (int j = 0; j < n_pool; j++)
            if (!strcmp(entries[i].id, pool[j].id)) { pool[j].pix = entries[i].pix; pool[j].loaded = entries[i].loaded; }
    n_entries = 0;
    for (int j = 0; j < n_pool; j++)
        if ((!fav_only || pool[j].fav) && pool_matches(j, name_filter)) entries[n_entries++] = pool[j];
    sort_entries();
    for (int i = 0; i < n_entries; i++) if (!strcmp(entries[i].id, keep_id)) return i;
    return 0;
}

static int parse_view(const char *v) {
    if (!strcasecmp(v, "list")) return VIEW_LIST;
    if (!strcasecmp(v, "carousel")) return VIEW_CAROUSEL;
    return -1;
}
static int parse_sort(const char *v) {
    if (!strcasecmp(v, "az") || !strcasecmp(v, "a-z")) return SORT_AZ;
    if (!strcasecmp(v, "za") || !strcasecmp(v, "z-a")) return SORT_ZA;
    return -1;
}

/* autorun/sampleboot/menu.state: "VIEW=list" and "SORT=za" lines. */
static void read_menu_state(void) {
    char path[1100], line[128];
    snprintf(path, sizeof path, "%s/sampleboot/menu.state", opt_autorun);
    FILE *f = fopen(path, "r");
    if (!f) return;
    while (fgets(line, sizeof line, f)) {
        line[strcspn(line, "\r\n")] = 0;
        int v;
        if (!strncmp(line, "VIEW=", 5) && (v = parse_view(line + 5)) >= 0) view_mode = v;
        if (!strncmp(line, "SORT=", 5) && (v = parse_sort(line + 5)) >= 0) sort_mode = v;
        if (!strncmp(line, "SHOW=", 5)) fav_only = !strcmp(line + 5, "favourites");
        if (!strncmp(line, "FAV=", 4) && line[4] && n_fav_ids < MAX_ENTRIES)
            snprintf(fav_ids[n_fav_ids++], sizeof fav_ids[0], "%s", line + 4);
    }
    fclose(f);
}

static void write_menu_state(void) {
    char path[1100], tmp[1110];
    snprintf(path, sizeof path, "%s/sampleboot/menu.state", opt_autorun);
    snprintf(tmp, sizeof tmp, "%s.tmp", path);
    FILE *f = fopen(tmp, "w");
    if (!f) { logf_("menu.state: cannot write (%s)", strerror(errno)); return; }
    fprintf(f, "VIEW=%s\nSORT=%s\nSHOW=%s\n", view_mode == VIEW_LIST ? "list" : "carousel",
            sort_mode == SORT_ZA ? "za" : "az", fav_only ? "favourites" : "all");
    for (int i = 0; i < n_pool; i++) if (pool[i].fav) fprintf(f, "FAV=%s\n", pool[i].id);
    if (fclose(f) == 0) rename(tmp, path); else remove(tmp);
}

static void scan_entries(void) {
    char path[1024];
    entry_t *s = &entries[n_entries++];
    snprintf(s->id, sizeof s->id, "stock");
    snprintf(path, sizeof path, "%s/sampleboot", opt_autorun);
    read_label(path, s->label, sizeof s->label);
    stock_custom = s->label[0] != 0;
    if (!stock_custom) snprintf(s->label, sizeof s->label, "AKAI original firmware");
    find_image(path, "sampleboot", 0, s->image, sizeof s->image);           /* sampleboot/sampleboot.png ... */

    snprintf(path, sizeof path, "%s/mods", opt_autorun);
    DIR *d = opendir(path);
    if (!d) { logf_("no mods folder: %s", path); return; }
    struct dirent *e;
    int first = n_entries;
    while ((e = readdir(d)) && n_entries < MAX_ENTRIES) {
        if (e->d_name[0] == '.' || e->d_name[0] == '_') continue;
        char top[1024], dir[1100], script[512];
        snprintf(top, sizeof top, "%s/%s", path, e->d_name);
        /* A release copied as it is: mods/<name>/autorun.sh and
         * mods/<name>/autorun/. The system runs from its autorun folder, so
         * the folder above its own holds the release's top-level files. */
        snprintf(dir, sizeof dir, "%s/autorun", top);
        int release = !entry_script(dir, script, sizeof script);
        if (!release) {
            snprintf(dir, sizeof dir, "%s", top);
            if (entry_script(dir, script, sizeof script)) continue;
        }
        entry_t *m = &entries[n_entries++];
        snprintf(m->id, sizeof m->id, "%s", e->d_name);
        read_label(dir, m->label, sizeof m->label);
        if (!m->label[0] && release) read_label(top, m->label, sizeof m->label);
        if (!m->label[0]) snprintf(m->label, sizeof m->label, "%s", e->d_name);
        find_image(dir, "sampleboot", 1, m->image, sizeof m->image);
        if (!m->image[0] && release) find_image(top, "sampleboot", 0, m->image, sizeof m->image);
        snprintf(m->script, sizeof m->script, "%s%s", release ? "autorun/" : "", script);
    }
    closedir(d);
    (void)first;
    sort_entries();
    for (int i = 0; i < n_entries; i++)
        logf_("entry %d: %s [%s] script: %s, image: %s", i + 1, entries[i].label, entries[i].id,
              entries[i].script[0] ? entries[i].script : "-",
              entries[i].image[0] ? entries[i].image : "(generated)");
}

/* Decodes and fits an image into W x H ("contain", dark letterbox). */
static uint32_t *load_image(const char *path) {
    const char *dot = strrchr(path, '.');
    uint32_t *out = malloc(sizeof(uint32_t) * W * H);
    if (!out) return NULL;
    if (dot && strcasecmp(dot + 1, "raw") == 0) {
        FILE *f = fopen(path, "rb");
        size_t n = f ? fread(out, 1, FRAME_BYTES, f) : 0;
        if (f) fclose(f);
        if (n != FRAME_BYTES) { free(out); return NULL; }
        for (int i = 0; i < W * H; i++) out[i] &= 0xffffff;   /* BGRX in memory = 0x00RRGGBB */
        return out;
    }
    FILE *f = fopen(path, "rb");
    if (!f) { free(out); return NULL; }
    int w, h, n;
    unsigned char *img = stbi_load_from_file(f, &w, &h, &n, 3);
    fclose(f);
    if (!img) { logf_("cannot decode %s: %s", path, stbi_failure_reason()); free(out); return NULL; }
    double sc = (double)W / w < (double)H / h ? (double)W / w : (double)H / h;
    int dw = (int)(w * sc + 0.5), dh = (int)(h * sc + 0.5);
    int ox = (W - dw) / 2, oy = (H - dh) / 2;
    for (int i = 0; i < W * H; i++) out[i] = rgb(10, 10, 12);
    for (int y = 0; y < dh; y++) {
        double sy = (y + 0.5) / sc - 0.5;
        int y0 = sy < 0 ? 0 : (int)sy, y1 = y0 + 1 < h ? y0 + 1 : h - 1;
        double fy = sy - y0; if (fy < 0) fy = 0;
        for (int x = 0; x < dw; x++) {
            double sx = (x + 0.5) / sc - 0.5;
            int x0 = sx < 0 ? 0 : (int)sx, x1 = x0 + 1 < w ? x0 + 1 : w - 1;
            double fx = sx - x0; if (fx < 0) fx = 0;
            int c[3];
            for (int k = 0; k < 3; k++) {
                double a = img[(y0 * w + x0) * 3 + k] * (1 - fx) + img[(y0 * w + x1) * 3 + k] * fx;
                double b = img[(y1 * w + x0) * 3 + k] * (1 - fx) + img[(y1 * w + x1) * 3 + k] * fx;
                c[k] = (int)(a * (1 - fy) + b * fy + 0.5);
            }
            out[(oy + y) * W + ox + x] = rgb(c[0], c[1], c[2]);
        }
    }
    stbi_image_free(img);
    return out;
}

/* ------------------------------------------------------------------ firmware */
typedef struct { uint32_t s[8]; uint64_t len; uint8_t buf[64]; size_t n; } sha_t;
static const uint32_t K[64] = {
    0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,0x923f82a4,0xab1c5ed5,
    0xd807aa98,0x12835b01,0x243185be,0x550c7dc3,0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174,
    0xe49b69c1,0xefbe4786,0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,0x5cb0a9dc,0x76f988da,
    0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,0x06ca6351,0x14292967,
    0x27b70a85,0x2e1b2138,0x4d2c6dfc,0x53380d13,0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85,
    0xa2bfe8a1,0xa81a664b,0xc24b8b70,0xc76c51a3,0xd192e819,0xd6990624,0xf40e3585,0x106aa070,
    0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,0x5b9cca4f,0x682e6ff3,
    0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2};
#define ROR(x, n) ((x) >> (n) | (x) << (32 - (n)))
static void sha_block(sha_t *c, const uint8_t *p) {
    uint32_t w[64], a, b, cc, d, e, f, g, h;
    for (int i = 0; i < 16; i++) w[i] = (uint32_t)p[i*4] << 24 | p[i*4+1] << 16 | p[i*4+2] << 8 | p[i*4+3];
    for (int i = 16; i < 64; i++) {
        uint32_t s0 = ROR(w[i-15], 7) ^ ROR(w[i-15], 18) ^ (w[i-15] >> 3);
        uint32_t s1 = ROR(w[i-2], 17) ^ ROR(w[i-2], 19) ^ (w[i-2] >> 10);
        w[i] = w[i-16] + s0 + w[i-7] + s1;
    }
    a = c->s[0]; b = c->s[1]; cc = c->s[2]; d = c->s[3]; e = c->s[4]; f = c->s[5]; g = c->s[6]; h = c->s[7];
    for (int i = 0; i < 64; i++) {
        uint32_t t1 = h + (ROR(e, 6) ^ ROR(e, 11) ^ ROR(e, 25)) + ((e & f) ^ (~e & g)) + K[i] + w[i];
        uint32_t t2 = (ROR(a, 2) ^ ROR(a, 13) ^ ROR(a, 22)) + ((a & b) ^ (a & cc) ^ (b & cc));
        h = g; g = f; f = e; e = d + t1; d = cc; cc = b; b = a; a = t1 + t2;
    }
    c->s[0] += a; c->s[1] += b; c->s[2] += cc; c->s[3] += d; c->s[4] += e; c->s[5] += f; c->s[6] += g; c->s[7] += h;
}
static void sha_init(sha_t *c) {
    static const uint32_t iv[8] = {0x6a09e667,0xbb67ae85,0x3c6ef372,0xa54ff53a,0x510e527f,0x9b05688c,0x1f83d9ab,0x5be0cd19};
    memcpy(c->s, iv, sizeof iv); c->len = 0; c->n = 0;
}
static void sha_update(sha_t *c, const uint8_t *p, size_t n) {
    c->len += n;
    while (n) {
        size_t k = 64 - c->n < n ? 64 - c->n : n;
        memcpy(c->buf + c->n, p, k); c->n += k; p += k; n -= k;
        if (c->n == 64) { sha_block(c, c->buf); c->n = 0; }
    }
}
static void sha_final(sha_t *c, char hex[65]) {
    uint64_t bits = c->len * 8;
    uint8_t pad = 0x80, z = 0, l[8];
    sha_update(c, &pad, 1);
    while (c->n != 56) sha_update(c, &z, 1);
    for (int i = 0; i < 8; i++) l[i] = (uint8_t)(bits >> (56 - 8 * i));
    sha_update(c, l, 8);
    for (int i = 0; i < 8; i++) sprintf(hex + i * 8, "%08x", c->s[i]);
}

static char fw_version[64];
static volatile int fw_done;

static void *fw_thread(void *arg) {
    (void)arg;
    char hex[65] = "", path[1024], line[256];
    FILE *f = fopen(opt_stock_bin, "rb");
    if (f) {
        sha_t c; sha_init(&c);
        static uint8_t buf[1 << 16];
        size_t n;
        while ((n = fread(buf, 1, sizeof buf, f)) > 0) sha_update(&c, buf, n);
        fclose(f);
        sha_final(&c, hex);
        snprintf(path, sizeof path, "%s/sampleboot/firmware.txt", opt_autorun);
        FILE *t = fopen(path, "r");
        while (t && fgets(line, sizeof line, t)) {
            char h[65], v[64];
            if (sscanf(line, "%64s %63s", h, v) == 2 && strcasecmp(h, hex) == 0) { snprintf(fw_version, sizeof fw_version, "%s", v); break; }
        }
        if (t) fclose(t);
    }
    logf_("stock binary sha256 %s, firmware %s", hex[0] ? hex : "(unreadable)", fw_version[0] ? fw_version : "unknown");
    /* The firmware this MPC runs, for tools that read the card from a
     * computer: "<sha256> <version>", the same shape as firmware.txt lines,
     * rewritten at every boot. firmware.txt itself is the list of known
     * firmwares shipped with SampleBoot, not this MPC's. */
    if (hex[0]) {
        char tmp[1100], dst[1100];
        snprintf(dst, sizeof dst, "%s/sampleboot/detected-firmware.txt", opt_autorun);
        snprintf(tmp, sizeof tmp, "%s.tmp", dst);
        FILE *o = fopen(tmp, "w");
        if (o) {
            fprintf(o, "%s %s\n", hex, fw_version[0] ? fw_version : "unknown");
            if (fclose(o) == 0) rename(tmp, dst); else remove(tmp);
        }
    }
    fw_done = 1;
    return NULL;
}

/* ------------------------------------------------------------------ screens */

static void stock_label(char *out, size_t n) {
    if (stock_custom) snprintf(out, n, "%s", entries[0].label);
    else if (fw_version[0]) snprintf(out, n, "AKAI firmware %s", fw_version);
    else snprintf(out, n, "AKAI original firmware");
}

static const char *entry_label(int i) {
    static char buf[160];
    if (strcmp(entries[i].id, "stock") == 0) { stock_label(buf, sizeof buf); return buf; }
    return entries[i].label;
}

/* Generated title screen: the name in the middle of a plain template. Long
 * names are split over two lines at the space nearest the middle. */
/* ---- theme: every colour of every screen, from sampleboot.conf ----
 * Colours as "#RRGGBB", opacities in percent (0 = invisible, 100 = solid). */
static struct {
    uint32_t top_bg, top_line, top_title, top_countdown;
    uint32_t bot_bg, bot_line, bot_name, bot_info, bot_arrows;
    uint32_t tmpl_bg, tmpl_text, tmpl_sub;
    uint32_t pop_shade, pop_bg, pop_border, pop_title, pop_text, pop_info;
    uint32_t off_bg, off_text;
    int top_opacity, bot_opacity, pop_shade_opacity;
    uint32_t list_bg, list_text, list_sel_bg, list_sel_text, list_info;
    uint32_t shift_bg, shift_text, shift_line, shift_key;
    uint32_t fav_star;
    uint32_t kp_bg, kp_key, kp_text, kp_action, kp_hit, kp_hit_text, kp_field_bg, kp_field_text;
    uint32_t splash_beam;
} th = {
    0x000000, 0x212123, 0xffffff, 0x8a8a94,
    0x000000, 0x212123, 0xffffff, 0x8a8a94, 0xe1e1e4,
    0x000000, 0xff0000, 0xaa0000,
    0x000000, 0x18181c, 0xd62828, 0xffffff, 0xe1e1e4, 0x8a8a94,
    0x000000, 0xffffff,
    73, 73, 78,
    0x000000, 0xe1e1e4, 0xd62828, 0xffffff, 0x8a8a94,
    0x000000, 0xffffff, 0x212123, 0x212121,
    0xffc21a,
    0x000000, 0x212121, 0xffffff, 0x8a8a94, 0xffc21a, 0x000000, 0x111114, 0xffffff,
    0xffa31a,
};

static const struct { const char *key; uint32_t *colour; int *percent; } theme_keys[] = {
    {"TOP_BAR_BG", &th.top_bg, NULL},          {"TOP_BAR_OPACITY", NULL, &th.top_opacity},
    {"TOP_BAR_LINE", &th.top_line, NULL},      {"TOP_BAR_TITLE", &th.top_title, NULL},
    {"TOP_BAR_COUNTDOWN", &th.top_countdown, NULL},
    {"BOTTOM_BAR_BG", &th.bot_bg, NULL},       {"BOTTOM_BAR_OPACITY", NULL, &th.bot_opacity},
    {"BOTTOM_BAR_LINE", &th.bot_line, NULL},   {"BOTTOM_BAR_NAME", &th.bot_name, NULL},
    {"BOTTOM_BAR_INFO", &th.bot_info, NULL},   {"BOTTOM_BAR_ARROWS", &th.bot_arrows, NULL},
    {"TEMPLATE_BG", &th.tmpl_bg, NULL},        {"TEMPLATE_TEXT", &th.tmpl_text, NULL},
    {"TEMPLATE_SUBTEXT", &th.tmpl_sub, NULL},
    {"POPUP_SHADE", &th.pop_shade, NULL},      {"POPUP_SHADE_OPACITY", NULL, &th.pop_shade_opacity},
    {"POPUP_BG", &th.pop_bg, NULL},            {"POPUP_BORDER", &th.pop_border, NULL},
    {"POPUP_TITLE", &th.pop_title, NULL},      {"POPUP_TEXT", &th.pop_text, NULL},
    {"POPUP_INFO", &th.pop_info, NULL},
    {"SWITCHOFF_BG", &th.off_bg, NULL},        {"SWITCHOFF_TEXT", &th.off_text, NULL},
    {"LIST_BG", &th.list_bg, NULL},            {"LIST_TEXT", &th.list_text, NULL},
    {"LIST_SELECTED_BG", &th.list_sel_bg, NULL}, {"LIST_SELECTED_TEXT", &th.list_sel_text, NULL},
    {"LIST_INFO", &th.list_info, NULL},
    {"SHIFT_BAR_BG", &th.shift_bg, NULL},      {"SHIFT_BAR_TEXT", &th.shift_text, NULL},
    {"SHIFT_BAR_LINE", &th.shift_line, NULL},  {"SHIFT_BAR_KEY", &th.shift_key, NULL},
    {"FAVOURITE_STAR", &th.fav_star, NULL},
    {"KEYPAD_BG", &th.kp_bg, NULL},            {"KEYPAD_KEY", &th.kp_key, NULL},
    {"KEYPAD_TEXT", &th.kp_text, NULL},        {"KEYPAD_ACTION", &th.kp_action, NULL},
    {"KEYPAD_PRESSED", &th.kp_hit, NULL},      {"KEYPAD_PRESSED_TEXT", &th.kp_hit_text, NULL},
    {"KEYPAD_FIELD_BG", &th.kp_field_bg, NULL}, {"KEYPAD_FIELD_TEXT", &th.kp_field_text, NULL},
    {"SPLASH_BEAM", &th.splash_beam, NULL},
};

static int pct(int p) { return (p < 0 ? 0 : p > 100 ? 100 : p) * 255 / 100; }

static int parse_colour(const char *s, uint32_t *out) {
    if (*s == '#') s++;
    if (strlen(s) != 6) return -1;
    for (int i = 0; i < 6; i++) if (!isxdigit((unsigned char)s[i])) return -1;
    *out = (uint32_t)strtoul(s, NULL, 16);
    return 0;
}

/* Reads the theme keys from sampleboot.conf (shell syntax: KEY="value" # comment).
 * Unknown keys belong to the start-up script; bad values keep the default. */
static void read_theme_file(const char *path, int colours_only) {
    char line[512];
    const char *name = strrchr(path, '/') ? strrchr(path, '/') + 1 : path;
    FILE *f = fopen(path, "r");
    if (!f) return;
    while (fgets(line, sizeof line, f)) {
        char *p = line;
        while (isspace((unsigned char)*p)) p++;
        char key[64]; int k = 0;
        while ((isupper((unsigned char)*p) || isdigit((unsigned char)*p) || *p == '_') && k < 63) key[k++] = *p++;
        key[k] = 0;
        if (!k || *p != '=') continue;
        p++;
        char val[128]; int n = 0;
        if (*p == '"' || *p == '\'') { char q = *p++; while (*p && *p != q && n < 127) val[n++] = *p++; }
        else while (*p && !isspace((unsigned char)*p) && n < 127) val[n++] = *p++;   /* as the shell: # inside a word is no comment */
        val[n] = 0;
        if (colours_only) goto colours;
        if (!strcmp(key, "VIEW")) {
            int v = parse_view(val);
            if (v >= 0) view_mode = v; else logf_("sampleboot.conf: VIEW=\"%s\" is not carousel or list, default kept", val);
        }
        if (!strcmp(key, "SORT")) {
            int v = parse_sort(val);
            if (v >= 0) sort_mode = v; else logf_("sampleboot.conf: SORT=\"%s\" is not az or za, default kept", val);
        }
    colours:
        for (unsigned i = 0; i < sizeof theme_keys / sizeof theme_keys[0]; i++) {
            if (strcmp(key, theme_keys[i].key)) continue;
            if (theme_keys[i].colour && parse_colour(val, theme_keys[i].colour))
                logf_("%s: %s=\"%s\" is not a #RRGGBB colour, default kept", name, key, val);
            if (theme_keys[i].percent) {
                char *end; long v = strtol(val, &end, 10);
                if (*val && !*end && v >= 0 && v <= 100) *theme_keys[i].percent = (int)v;
                else logf_("%s: %s=%s is not 0-100, default kept", name, key, val);
            }
        }
    }
    fclose(f);
}
static void read_theme(void) {
    char path[1100];
    snprintf(path, sizeof path, "%s/sampleboot/sampleboot.conf", opt_autorun);
    read_theme_file(path, 0);
}

static void draw_template(int i) {
    for (int k = 0; k < W * H; k++) fb[k] = th.tmpl_bg;
    const uint32_t FG = th.tmpl_text, DIM = th.tmpl_sub;
    const char *name = entries[i].label;
    char sub[160] = "";
    if (strcmp(entries[i].id, "stock") == 0 && !stock_custom) {
        name = "AKAI";
        snprintf(sub, sizeof sub, "%s", fw_version[0] ? "" : "Original firmware");
        if (fw_version[0]) snprintf(sub, sizeof sub, "Original firmware %s", fw_version);
    }
    int cy = H / 2 - 6;
    const font_t *f = &FONT_BIG;
    if (text_w(f, name) <= W - 32) {
        text_center(f, W / 2, cy + 10, name, W - 32, FG);
    } else {
        /* two lines */
        char a[160], b[160];
        snprintf(a, sizeof a, "%s", name);
        int len = (int)strlen(a), best = -1;
        for (int k = 0; k < len; k++)
            if (a[k] == ' ' && (best < 0 || abs(k - len / 2) < abs(best - len / 2))) best = k;
        if (best > 0) {
            a[best] = 0; snprintf(b, sizeof b, "%s", a + best + 1);
            f = (text_w(&FONT_BIG, a) <= W - 32 && text_w(&FONT_BIG, b) <= W - 32) ? &FONT_BIG : &FONT_NAME;
            text_center(f, W / 2, cy - 4, a, W - 32, FG);
            text_center(f, W / 2, cy - 4 + f->height, b, W - 32, FG);
            cy += f->height / 2;
        } else text_center(&FONT_NAME, W / 2, cy + 6, name, W - 32, FG);
    }
    if (sub[0]) text_center(&FONT_SMALL, W / 2, cy + 44, sub, W - 32, DIM);
}

static void draw_entry_bg(int i) {
    entry_t *e = &entries[i];
    if (!e->loaded) {
        e->loaded = 1;
        if (e->image[0] && !(e->pix = load_image(e->image))) logf_("image not usable: %s", e->image);
    }
    if (e->pix) memcpy(fb, e->pix, sizeof fb);
    else draw_template(i);
}

static int shift_held;   /* SHIFT is down: the top bar shows what the buttons above the screen do */
static int shift_sel_fav; /* the entry shown is a favourite: the left key's label */

/* A five-pointed star, anti-aliased (4x4 samples per pixel). */
static void draw_star(double cx, double cy, double r, uint32_t c) {
    double px[10], py[10];
    for (int k = 0; k < 10; k++) {
        double a = -M_PI / 2 + k * M_PI / 5, rr = (k & 1) ? r * 0.42 : r;
        px[k] = cx + rr * cos(a); py[k] = cy + rr * sin(a);
    }
    for (int y = (int)(cy - r) - 1; y <= (int)(cy + r) + 1; y++)
        for (int x = (int)(cx - r) - 1; x <= (int)(cx + r) + 1; x++) {
            int n = 0;
            for (int j = 0; j < 4; j++)
                for (int i = 0; i < 4; i++) {
                    double sx = x + (i + 0.5) / 4, sy = y + (j + 0.5) / 4;
                    int in = 0;
                    for (int a = 0, b = 9; a < 10; b = a++)
                        if ((py[a] > sy) != (py[b] > sy) && sx < (px[b] - px[a]) * (sy - py[a]) / (py[b] - py[a]) + px[a]) in = !in;
                    n += in;
                }
            if (n) blend_px(x, y, c, n * 255 / 16);
        }
}

static uint8_t *shift_png;   /* autorun/sampleboot/shift-keys.png, RGBA, 320 px wide: drawn over the keys instead of their usual light and shadow */

static void load_shift_png(void) {
    char path[1100];
    int w, h, n;
    snprintf(path, sizeof path, "%s/sampleboot/shift-keys.png", opt_autorun);
    if (!is_file(path, NULL)) return;
    uint8_t *img = stbi_load(path, &w, &h, &n, 4);
    if (!img) { logf_("shift-keys.png: cannot read it"); return; }
    if (w != W || h < BAR) { logf_("shift-keys.png: %dx%d, should be %d px wide and at least %d high", w, h, W, BAR); stbi_image_free(img); return; }
    shift_png = img;
    logf_("shift-keys.png: used for the keys of the SHIFT bar");
}

/* The top bar as the three buttons above the screen: the keys in mask
 * (1 left, 2 middle, 4 right), as the buttons below the screen. */
static const int kx[3] = {2, 108, 215}, kw[3] = {103, 104, 103};   /* 2 px from the edges, 3 px apart */
static void draw_bar_keys(int mask) {
    fill(0, 0, W, BAR_TOP_H, th.shift_bg, 255);
    fill(0, BAR_TOP_H - 1, W, 1, th.shift_line, 255);
    for (int k = 0; k < 3; k++) {
        if (!(mask >> k & 1)) continue;
        fill(kx[k], 2, kw[k], SKEY_H, th.shift_key, 255);      /* the key's colour */
        if (shift_png) {                                     /* shift-keys.png: its own light and shadow */
            for (int y = 0; y < BAR_TOP_H - 1; y++)
                for (int x = kx[k] - 2; x < kx[k] + kw[k] + 2 && x < W; x++) {
                    const uint8_t *q = shift_png + 4 * (y * W + x);
                    if (q[3]) blend_px(x, y, rgb(q[0], q[1], q[2]), q[3]);
                }
            continue;
        }
        for (int y = 0; y < SKEY_H; y++)                     /* its light and shadow */
            for (int i = 0; i < kw[k]; i++) {
                skey_px q = i < SKEY_EDGE ? skey_left[y][i]
                          : i >= kw[k] - SKEY_EDGE ? skey_right[y][i - (kw[k] - SKEY_EDGE)] : skey_mid[y];
                if (q.a) blend_px(kx[k] + i, 2 + y, rgb(q.v, q.v, q.v), q.a);
            }
    }
}

/* The top bar: "SampleBoot" (or the name filter) and the countdown, or, while
 * SHIFT is held, the three buttons above the screen with what each one does. */
static void draw_top_bar(int countdown) {
    char buf[160];
    if (shift_held) {
        const char *lab[3] = {
            "",   /* a star: white, yellow when the system is a favourite */
            fav_only ? "Show all" : "Favourites",
            view_mode == VIEW_LIST ? "Full screen" : "List view",
        };
        draw_bar_keys(7);
        draw_star(kx[0] + kw[0] / 2.0, 22.5, 9, shift_sel_fav ? th.fav_star : th.shift_text);
        for (int k = 1; k < 3; k++)
            if (lab[k][0]) text_center(&FONT_LABEL, kx[k] + kw[k] / 2, 27, lab[k], kw[k] - 10, th.shift_text);
        return;
    }
    fill(0, 0, W, BAR_TOP_H, th.top_bg, pct(th.top_opacity));
    fill(0, BAR_TOP_H - 1, W, 1, th.top_line, 255);
    int cw = 0;
    if (countdown >= 0) {
        snprintf(buf, sizeof buf, "Auto start in %d s", countdown);
        cw = text_w(&FONT_LABEL, buf);
        text(&FONT_LABEL, W - 14 - cw, 28, buf, th.top_countdown);
    }
    if (name_filter[0]) {                       /* a filter typed with the pads */
        char ff[120];
        int lw = text_w(&FONT_LABEL, "Filter ");
        text(&FONT_LABEL, 14, 28, "Filter ", th.top_countdown);
        fit(&FONT_NAME, name_filter, W - 28 - lw - cw - 10, ff, sizeof ff);
        text(&FONT_NAME, 14 + lw, 28, ff, th.top_title);
    } else
    text(&FONT_NAME, 14, 28, "SampleBoot", th.top_title);
}

#define LIST_ROW 25   /* 6 rows between the bars */

/* The browse arrows, centred in the bottom bar, as far from the sides as from the bottom. */
static void draw_arrows(void) {
    if (n_entries < 2) return;
    double cy = (BAR_BOT_Y + H) / 2.0;   /* the tip on row 217, the middle of rows 196-239 */
    chevron(ARROW_X, cy, ARROW_H, ARROW_SW, -1, th.bot_arrows);
    chevron(W - ARROW_X, cy, ARROW_H, ARROW_SW, +1, th.bot_arrows);
}
/* List view: one system per row, the chosen one highlighted. */
static void draw_list(int sel, int countdown) {
    char buf[160];
    for (int k = 0; k < W * H; k++) fb[k] = th.list_bg;
    int top = BAR_TOP_H, rows = (BAR_BOT_Y - BAR_TOP_H) / LIST_ROW;
    int y_pad = (BAR_BOT_Y - BAR_TOP_H - rows * LIST_ROW) / 2;
    int first = sel - rows / 2;
    if (first > n_entries - rows) first = n_entries - rows;
    if (first < 0) first = 0;
    for (int r = 0; r < rows && first + r < n_entries; r++) {
        int i = first + r, y = top + y_pad + r * LIST_ROW;
        uint32_t c = th.list_text;
        if (i == sel) { fill(0, y, W, LIST_ROW, th.list_sel_bg, 255); c = th.list_sel_text; }
        char name[200];
        fit(&FONT_LABEL, entry_label(i), W - 28 - 26, name, sizeof name);
        text(&FONT_LABEL, 14, y + 18, name, c);
        if (entries[i].fav) draw_star(W - 22.5, y + 12.5, 6.5, i == sel ? th.list_sel_text : th.fav_star);
    }
    if (n_entries > rows) {                             /* scroll bar */
        int track = rows * LIST_ROW, y0 = top + y_pad;
        int h = track * rows / n_entries; if (h < 8) h = 8;
        int y = y0 + (track - h) * first / (n_entries - rows);
        fill(W - 5, y0, 2, track, th.list_info, 90);
        fill(W - 6, y, 4, h, th.list_info, 255);
    }
    fill(0, BAR_BOT_Y, W, H - BAR_BOT_Y, th.bot_bg, 255);
    fill(0, BAR_BOT_Y, W, 1, th.bot_line, 255);
    snprintf(buf, sizeof buf, "%d / %d   \xc2\xb7   turn to browse   \xc2\xb7   push to start", sel + 1, n_entries);
    text_center(&FONT_SMALL, W / 2, H - 19, buf, W - 60, th.bot_info);   /* centred on row 217, as the arrows */
    draw_arrows();
    draw_top_bar(countdown);
}

/* ---- the pad keypad: types the name filter, as on an old phone ----
 * A pad opens it. The 16 keys sit as the pads do; a key with several letters
 * gives the next one when tapped again within a second. The left button
 * above the screen cancels the filter, the right one keeps it. */
enum { KA_CHARS, KA_CLR, KA_DEL, KA_NEXT, KA_MODE };
typedef struct { const char *label, *chars; int act; } kp_key_t;
static const kp_key_t kp_abc[16] = {        /* top row first: pads 13-16, 9-12, 5-8, 1-4 */
    {"CLR", "", KA_CLR},   {"abc", "abc", 0},   {"def", "def", 0},   {"DEL", "", KA_DEL},
    {"ghi", "ghi", 0},     {"jkl", "jkl", 0},   {"mno", "mno", 0},   {"", "", KA_NEXT},
    {"pqrs", "pqrs", 0},   {"tuv", "tuv", 0},   {"wxyz", "wxyz", 0}, {"123", "", KA_MODE},
    {"SPACE", " ", 0},     {"SPACE", " ", 0},   {"SPACE", " ", 0},   {".", ".", 0},
};
static const kp_key_t kp_num[16] = {
    {"1", "1", 0}, {"2", "2", 0}, {"3", "3", 0}, {"DEL", "", KA_DEL},
    {"4", "4", 0}, {"5", "5", 0}, {"6", "6", 0}, {"", "", KA_NEXT},
    {"7", "7", 0}, {"8", "8", 0}, {"9", "9", 0}, {"ABC", "", KA_MODE},
    {"0", "0", 0}, {"0", "0", 0}, {"0", "0", 0}, {".", ".", 0},
};
#define KP_TAP_S 1.0          /* a second tap within this gives the key's next letter */
#define KP_MAX 40
static int kp_open, kp_digits;
static char kp_text[KP_MAX + 1];            /* the letters typed and confirmed */
static int kp_pend = -1, kp_pend_i;         /* the key being tapped and which of its letters */
static double kp_pend_t, kp_hit_until;      /* its last tap; the pressed key shows until then */
static int kp_hit = -1, kp_ver;             /* the key last pressed; changes on every change */

static const kp_key_t *kp_keys(void) { return kp_digits ? kp_num : kp_abc; }

/* The filter: the letters confirmed and the one being tapped. */
static void kp_filter(void) {
    size_t n = strlen(kp_text);
    snprintf(name_filter, sizeof name_filter, "%s", kp_text);
    if (kp_pend >= 0 && n < sizeof name_filter - 1) {
        name_filter[n] = kp_keys()[kp_pend].chars[kp_pend_i];
        name_filter[n + 1] = 0;
    }
}
static void kp_commit(void) {
    size_t n = strlen(kp_text);
    if (kp_pend >= 0 && n < KP_MAX) { kp_text[n] = kp_keys()[kp_pend].chars[kp_pend_i]; kp_text[n + 1] = 0; }
    kp_pend = -1;
}
/* A pad: key 0-15 on screen, top row first. */
static void kp_press(int key) {
    const kp_key_t *k = &kp_keys()[key];
    double t = now_s();
    kp_hit = key; kp_hit_until = t + 0.25; kp_ver++;
    switch (k->act) {
    case KA_CLR:  kp_text[0] = 0; kp_pend = -1; break;
    case KA_DEL:
        if (kp_pend >= 0) kp_pend = -1;
        else if (kp_text[0]) kp_text[strlen(kp_text) - 1] = 0;
        break;
    case KA_NEXT: kp_commit(); break;
    case KA_MODE: kp_commit(); kp_digits = !kp_digits; break;
    default: {
        int n = (int)strlen(k->chars);
        if (n > 1 && kp_pend == key && t - kp_pend_t < KP_TAP_S) kp_pend_i = (kp_pend_i + 1) % n;
        else {
            kp_commit();
            size_t l = strlen(kp_text);
            if (l >= KP_MAX) break;
            if (n > 1) { kp_pend = key; kp_pend_i = 0; }
            else { kp_text[l] = k->chars[0]; kp_text[l + 1] = 0; }
        }
        kp_pend_t = t;
    }
    }
    kp_filter();
}
/* After a second without taps the letter being tapped is confirmed. */
static void kp_tick(void) {
    double t = now_s();
    if (kp_pend >= 0 && t - kp_pend_t >= KP_TAP_S) { kp_commit(); kp_ver++; }
    if (kp_hit >= 0 && t >= kp_hit_until) { kp_hit = -1; kp_ver++; }
}
static void kp_clear(void) {
    kp_text[0] = 0; kp_pend = -1; kp_digits = 0; kp_hit = -1; name_filter[0] = 0; kp_ver++;
}

/* A right-pointing arrow, for the key that confirms a letter. */
static void draw_kp_arrow(int cx, int cy, uint32_t c) {
    fill(cx - 8, cy - 1, 14, 2, c, 255);
    chevron(cx + 4.5, cy, 10, 1.7, +1, c);
}

/* The bottom bar under the keypad and an empty list: the chosen system. */
static void draw_name_bar(int sel) {
    fill(0, BAR_BOT_Y, W, H - BAR_BOT_Y, th.bot_bg, 255);
    fill(0, BAR_BOT_Y, W, 1, th.bot_line, 255);
    if (!n_entries) { text_center(&FONT_LABEL, W / 2, H - 25, "No system matches", W - 64, th.bot_info); return; }
    if (entries[sel].fav) {
        char nm[200];
        fit(&FONT_TITLE, entry_label(sel), W - 64 - 18, nm, sizeof nm);
        int tw = text_w(&FONT_TITLE, nm), x0 = (W - tw - 16) / 2;
        draw_star(x0 + 6, H - 30, 6.5, th.fav_star);
        text(&FONT_TITLE, x0 + 16, H - 25, nm, th.bot_name);
    } else
    text_center(&FONT_TITLE, W / 2, H - 25, entry_label(sel), W - 64, th.bot_name);
    char buf[120];
    snprintf(buf, sizeof buf, "%d / %d   \xc2\xb7   turn to browse   \xc2\xb7   push to start", sel + 1, n_entries);
    text_center(&FONT_SMALL, W / 2, H - 8, buf, W - 16, th.bot_info);
    draw_arrows();
}

#define KP_FIELD_Y 49   /* the field with the letters typed: rows 49-74 */
#define KP_GRID_Y 79    /* the keys: 4 rows of 27 px, 2 px apart, rows 79-192 */
#define KP_ROW 27
static void draw_keypad(int sel, int countdown) {
    char buf[64];
    for (int k = BAR_TOP_H * W; k < BAR_BOT_Y * W; k++) fb[k] = th.kp_bg;
    /* the field: letters typed, the one being tapped highlighted, a cursor */
    fill(2, KP_FIELD_Y, W - 4, 26, th.kp_field_bg, 255);
    int x = 9, base = KP_FIELD_Y + 18, maxw = W - 9 - 40;
    const char *t = kp_text;
    while (text_w(&FONT_LABEL, t) > maxw - 14) t++;       /* long: show its end */
    text(&FONT_LABEL, x, base, t, th.kp_field_text);
    x += text_w(&FONT_LABEL, t);
    if (kp_pend >= 0) {
        buf[0] = kp_keys()[kp_pend].chars[kp_pend_i]; buf[1] = 0;
        int w = buf[0] == ' ' ? 6 : text_w(&FONT_LABEL, buf);
        fill(x, KP_FIELD_Y + 4, w + 2, 18, th.kp_hit, 255);
        text(&FONT_LABEL, x + 1, base, buf, th.kp_hit_text);
        x += w + 2;
    } else fill(x + 1, KP_FIELD_Y + 5, 2, 16, th.kp_field_text, 255);
    if (!kp_text[0] && kp_pend < 0) text(&FONT_LABEL, x + 8, base, "type with the pads", th.kp_action);
    if (countdown >= 0) {
        snprintf(buf, sizeof buf, "%d s", countdown);
        text(&FONT_SMALL, W - 9 - text_w(&FONT_SMALL, buf), base - 1, buf, th.kp_action);
    }
    /* the keys, as the pads */
    const kp_key_t *keys = kp_keys();
    for (int r = 0; r < 4; r++)
        for (int c = 0; c < 4; c++) {
            int i = r * 4 + c, x0 = 2 + c * 319 / 4, x1 = 2 + (c + 1) * 319 / 4 - 3, y0 = KP_GRID_Y + r * (KP_ROW + 2);
            int hit = i == kp_hit || i == kp_pend;
            uint32_t bg = hit ? th.kp_hit : th.kp_key, fg = hit ? th.kp_hit_text : keys[i].act ? th.kp_action : th.kp_text;
            fill(x0, y0, x1 - x0, KP_ROW, bg, 255);
            if (!hit) fill(x0, y0, x1 - x0, 1, rgb(255, 255, 255), 14);      /* a faint light on the upper edge */
            if (keys[i].act == KA_NEXT) draw_kp_arrow((x0 + x1) / 2, y0 + KP_ROW / 2, fg);
            else text_center(&FONT_LABEL, (x0 + x1) / 2, y0 + 18, keys[i].label, x1 - x0 - 4, fg);
        }
    /* the bars */
    draw_name_bar(sel);
    if (shift_held) { draw_top_bar(countdown); return; }
    draw_bar_keys(5);
    text_center(&FONT_LABEL, kx[0] + kw[0] / 2, 27, "Cancel", kw[0] - 10, th.shift_text);
    text_center(&FONT_LABEL, kx[2] + kw[2] / 2, 27, "Done", kw[2] - 10, th.shift_text);
    if (!n_entries) snprintf(buf, sizeof buf, "none");
    else snprintf(buf, sizeof buf, "%d found", n_entries);
    text_center(&FONT_LABEL, kx[1] + kw[1] / 2, 27, buf, kw[1] - 6, th.kp_action);
}

/* ---- the options: settings of sampleboot.conf, changed on the MPC ----
 * SHIFT + pushing the wheel opens them. The wheel picks a setting, a push
 * lets the wheel change it, another push keeps it. The left button above the
 * screen goes back to the menu and saves what changed into sampleboot.conf,
 * changing only the value on each line (comments stay). */
enum { OP_VIEW, OP_SORT, OP_TIMEOUT, OP_BROWSE, OP_BEEP, OP_SPLASH, OP_SPLASH_STYLE, OP_SPLASH_TIME, OP_GRACE, OP_HISTORY, OP_CARD, OP_N };
static const char *op_label[OP_N] = {
    "View", "Sort order", "Countdown", "Countdown after browsing", "Beeps",
    "Splash screen", "Splash animation", "Splash time", "Wait for a system", "Boot logs kept", "SD card on a computer",
};
static const char *op_key[OP_N] = {
    "VIEW", "SORT", "TIMEOUT", "TIMEOUT_BROWSE", "BEEP", "SPLASH", "SPLASH_STYLE", "SPLASH_TIME", "GRACE", "BOOT_HISTORY", "",
};
static const int op_vals_timeout[] = {0, 3, 5, 10, 15, 20, 30, 60};
static const int op_vals_browse[] = {5, 10, 15, 20, 30, 60, 120};
static const int op_vals_beep[] = {0, 10, 20, 30, 40, 50, 60, 70, 80, 90, 100};
static const int op_vals_stime[] = {1, 2, 3, 4, 5};
static const int op_vals_grace[] = {30, 45, 60, 90, 120, 180};
static const int op_vals_hist[] = {0, 5, 10, 20, 50};
static int opt_grace = 60, opt_history = 10;     /* read from sampleboot.conf: used by sampleboot.sh */
static char op_splash_custom[64];                /* SPLASH set to a name of one's own */
static char op_splash_buf[64];
static int op_open, op_sel, op_edit, op_changed, op_ver;

static void op_value(int i, char *out, size_t n) {
    switch (i) {
    case OP_VIEW: snprintf(out, n, "%s", view_mode == VIEW_LIST ? "List" : "Full screen"); break;
    case OP_SORT: snprintf(out, n, "%s", sort_mode == SORT_ZA ? "Z-A" : "A-Z"); break;
    case OP_TIMEOUT: if (opt_timeout <= 0) snprintf(out, n, "Off"); else snprintf(out, n, "%d s", opt_timeout); break;
    case OP_BROWSE: snprintf(out, n, "%d s", opt_timeout_browse); break;
    case OP_BEEP: if (opt_beep <= 0) snprintf(out, n, "Off"); else snprintf(out, n, "%d %%", opt_beep); break;
    case OP_SPLASH: snprintf(out, n, "%s", !strcmp(opt_splash, "dark") ? "Dark" : !strcmp(opt_splash, "light") ? "Light"
                                         : !strcmp(opt_splash, "off") ? "Off" : opt_splash); break;
    case OP_SPLASH_STYLE: snprintf(out, n, "%s", opt_splash_bands ? "Bands" : "Lines"); break;
    case OP_SPLASH_TIME: snprintf(out, n, "%g s", opt_splash_time); break;
    case OP_GRACE: snprintf(out, n, "%d s", opt_grace); break;
    case OP_HISTORY: if (opt_history <= 0) snprintf(out, n, "None"); else snprintf(out, n, "%d", opt_history); break;
    case OP_CARD: snprintf(out, n, "Push"); break;
    }
}
/* The value as it goes into sampleboot.conf. */
static void op_conf_value(int i, char *out, size_t n) {
    switch (i) {
    case OP_TIMEOUT: snprintf(out, n, "%d", opt_timeout); break;
    case OP_BROWSE: snprintf(out, n, "%d", opt_timeout_browse); break;
    case OP_BEEP: snprintf(out, n, "%d", opt_beep); break;
    case OP_SPLASH: snprintf(out, n, "%s", opt_splash); break;
    case OP_SPLASH_STYLE: snprintf(out, n, "%s", opt_splash_bands ? "bands" : "lines"); break;
    case OP_SPLASH_TIME: snprintf(out, n, "%g", opt_splash_time); break;
    case OP_GRACE: snprintf(out, n, "%d", opt_grace); break;
    case OP_HISTORY: snprintf(out, n, "%d", opt_history); break;
    default: out[0] = 0;
    }
}
/* One step along a list of values; a value not in the list moves to its neighbour. */
static int op_step_int(int cur, const int *v, int nv, int d) {
    int i = 0;
    while (i < nv && v[i] < cur) i++;
    if (d > 0) { if (i < nv && v[i] == cur) i++; if (i >= nv) i = nv - 1; }
    else { i--; if (i < 0) i = 0; }
    return v[i];
}
#define NV(a) (int)(sizeof a / sizeof a[0])
/* Changes setting i by d steps (+1 or -1). Returns 1 if it changed. */
static int op_change(int i, int d) {
    char before[64], after[64];
    op_value(i, before, sizeof before);
    switch (i) {
    case OP_VIEW: view_mode = view_mode == VIEW_LIST ? VIEW_CAROUSEL : VIEW_LIST; break;
    case OP_SORT: sort_mode = sort_mode == SORT_ZA ? SORT_AZ : SORT_ZA; break;
    case OP_TIMEOUT: opt_timeout = op_step_int(opt_timeout, op_vals_timeout, NV(op_vals_timeout), d); break;
    case OP_BROWSE: opt_timeout_browse = op_step_int(opt_timeout_browse, op_vals_browse, NV(op_vals_browse), d); break;
    case OP_BEEP: opt_beep = op_step_int(opt_beep, op_vals_beep, NV(op_vals_beep), d); break;
    case OP_SPLASH: {
        const char *names[4] = {"dark", "light", "off", op_splash_custom};
        int n = op_splash_custom[0] ? 4 : 3, k = 0;
        while (k < n && strcmp(names[k], opt_splash)) k++;
        if (k >= n) k = 0;
        k = k + d < 0 ? 0 : k + d >= n ? n - 1 : k + d;
        snprintf(op_splash_buf, sizeof op_splash_buf, "%s", names[k]);
        opt_splash = op_splash_buf;
        break;
    }
    case OP_SPLASH_STYLE: opt_splash_bands = !opt_splash_bands; break;
    case OP_SPLASH_TIME: opt_splash_time = op_step_int((int)(opt_splash_time + 0.5), op_vals_stime, NV(op_vals_stime), d); break;
    case OP_GRACE: opt_grace = op_step_int(opt_grace, op_vals_grace, NV(op_vals_grace), d); break;
    case OP_HISTORY: opt_history = op_step_int(opt_history, op_vals_hist, NV(op_vals_hist), d); break;
    }
    op_value(i, after, sizeof after);
    if (!strcmp(before, after)) return 0;
    op_changed |= 1 << i; op_ver++;
    return 1;
}

/* A value from sampleboot.conf, as the shell reads it; "" if missing. */
static void conf_get(const char *key, char *out, size_t n) {
    char path[1100], line[512];
    size_t kl = strlen(key);
    out[0] = 0;
    snprintf(path, sizeof path, "%s/sampleboot/sampleboot.conf", opt_autorun);
    FILE *f = fopen(path, "r");
    if (!f) return;
    while (fgets(line, sizeof line, f)) {
        char *p = line;
        while (*p == ' ' || *p == '\t') p++;
        if (strncmp(p, key, kl) || p[kl] != '=') continue;
        p += kl + 1;
        size_t k = 0;
        if (*p == '"' || *p == '\'') { char q = *p++; while (*p && *p != q && k < n - 1) out[k++] = *p++; }
        else while (*p && !isspace((unsigned char)*p) && k < n - 1) out[k++] = *p++;
        out[k] = 0;
    }
    fclose(f);
}
static void read_options(void) {
    char v[64];
    conf_get("GRACE", v, sizeof v); if (v[0]) opt_grace = atoi(v);
    conf_get("BOOT_HISTORY", v, sizeof v); if (v[0]) opt_history = atoi(v);
    conf_get("SPLASH_STYLE", v, sizeof v); if (v[0]) opt_splash_bands = strcmp(v, "lines") != 0;
    if (strcmp(opt_splash, "dark") && strcmp(opt_splash, "light") && strcmp(opt_splash, "off"))
        snprintf(op_splash_custom, sizeof op_splash_custom, "%s", opt_splash);
}

/* Sets KEY's value in sampleboot.conf: the rest of the line (spacing and
 * comment) stays, and so do the quotes if it had them. A missing key is added
 * at the end. Written to a new file, then renamed over the old one. */
static int conf_set_many(const char *const *keys, const char *const *vals, int nk) {
    char path[1100], tmp[1110], line[1024];
    unsigned long long done = 0;          /* one bit per key written */
    snprintf(path, sizeof path, "%s/sampleboot/sampleboot.conf", opt_autorun);
    snprintf(tmp, sizeof tmp, "%s.tmp", path);
    FILE *in = fopen(path, "r"), *out = fopen(tmp, "w");
    if (!out) { if (in) fclose(in); return -1; }
    while (in && fgets(line, sizeof line, in)) {
        char *p = line;
        while (*p == ' ' || *p == '\t') p++;
        int j = 0;
        size_t kl = 0;
        for (; j < nk; j++) { kl = strlen(keys[j]); if (!(done >> j & 1) && !strncmp(p, keys[j], kl) && p[kl] == '=') break; }
        if (j == nk) { fputs(line, out); continue; }
        const char *val = vals[j];
        char *v = p + kl + 1, *e = v;
        char q = (*v == '"' || *v == '\'') ? *v : 0;
        if (q) { e = strchr(v + 1, q); e = e ? e + 1 : v + strlen(v); }
        else while (*e && !isspace((unsigned char)*e)) e++;
        int vl = (int)strlen(val), ol = (int)(e - v) - (q ? 2 : 0);
        char nl[1400];
        int o = snprintf(nl, sizeof nl, "%.*s", (int)(v - line), line);     /* up to "KEY=" */
        if (q) o += snprintf(nl + o, sizeof nl - (size_t)o, "%c%s%c", q, val, q);
        else o += snprintf(nl + o, sizeof nl - (size_t)o, "%s", val);
        int pad = 0;
        while (e[pad] == ' ') pad++;
        if (e[pad] == '#') {                 /* keep the comment where it was */
            int np = pad - (vl - ol);
            if (np < 1) np = 1;
            snprintf(nl + o, sizeof nl - (size_t)o, "%*s%s", np, "", e + pad);
        } else snprintf(nl + o, sizeof nl - (size_t)o, "%s", e);
        fputs(nl, out);
        done |= 1ULL << j;
    }
    for (int j = 0; j < nk; j++)
        if (!(done >> j & 1)) fprintf(out, "%s=\"%s\"\n", keys[j], vals[j]);
    if (in) fclose(in);
    if (fflush(out) || fsync(fileno(out)) || fclose(out)) { unlink(tmp); return -1; }
    return rename(tmp, path);
}
static int conf_set(const char *key, const char *val) { return conf_set_many(&key, &val, 1); }

static const char *op_help[OP_N] = {
    "One system per screen, or a list", "The stock firmware stays first", "Before the system shown starts",
    "The same, once you have browsed", "In the last 5 seconds of the countdown", "From the next start",
    "Bands with a scan line, or line by line", "From the next start", "Then the stock firmware starts", "Kept in boot-history.log",
    "Use it from a computer over USB",
};

/* ---- themes: sampleboot/themes/<name>.conf, chosen in the options ----
 * The middle button above the screen switches the options to the themes.
 * Turning shows each theme at once; a push writes its colours into
 * sampleboot.conf. Leaving without a push keeps the colours as they were.
 * Colours of one's own that match no theme are first saved as a theme
 * ("My colours"), so choosing a theme never loses them. */
#define MAX_THEMES 32
static __typeof__(th) th_default, th_saved;     /* the built-in colours; those of sampleboot.conf */
static char theme_name[MAX_THEMES][64];
static int n_themes, theme_row, theme_inuse = -1, theme_custom;
static int op_page;                             /* 0 the options, 1 the themes, 2 the colours */
#define OP_PAGES 3

static int cmp_name(const void *a, const void *b) { return strcasecmp((const char *)a, (const char *)b); }
static void theme_apply(int i) {
    char path[1200];
    th = th_default;
    snprintf(path, sizeof path, "%s/sampleboot/themes/%s.conf", opt_autorun, theme_name[i]);
    read_theme_file(path, 1);
}
static void load_themes(void) {
    char dir[1100];
    snprintf(dir, sizeof dir, "%s/sampleboot/themes", opt_autorun);
    n_themes = 0; theme_inuse = -1;
    DIR *d = opendir(dir);
    if (d) {
        struct dirent *e;
        while ((e = readdir(d)) && n_themes < MAX_THEMES) {
            size_t l = strlen(e->d_name);
            if (e->d_name[0] == '.' || l < 6 || l - 5 >= sizeof theme_name[0] || strcasecmp(e->d_name + l - 5, ".conf")) continue;
            snprintf(theme_name[n_themes++], sizeof theme_name[0], "%.*s", (int)(l - 5), e->d_name);
        }
        closedir(d);
    }
    qsort(theme_name, (size_t)n_themes, sizeof theme_name[0], cmp_name);
    __typeof__(th) keep = th;
    for (int i = 0; i < n_themes && theme_inuse < 0; i++) {
        theme_apply(i);
        if (!memcmp(&th, &th_saved, sizeof th)) theme_inuse = i;
    }
    th = keep;
    theme_custom = theme_inuse < 0;
}
static int theme_rows(void) { return n_themes + theme_custom; }
static int theme_of_row(int r) { return r - theme_custom; }      /* -1: the colours of one's own */
static void theme_preview(int r) {
    int i = theme_of_row(r);
    if (i < 0) th = th_saved; else theme_apply(i);
    op_ver++;
}
/* Writes the colours shown now, every theme key, into a file. */
static int theme_write(const char *dir_file, int whole_conf) {
    static char vals[64][16];
    const char *keys[64], *vp[64];
    int n = 0;
    for (unsigned i = 0; i < sizeof theme_keys / sizeof theme_keys[0] && n < 64; i++, n++) {
        keys[n] = theme_keys[i].key;
        if (theme_keys[i].colour) snprintf(vals[n], sizeof vals[n], "#%06X", (unsigned)*theme_keys[i].colour);
        else snprintf(vals[n], sizeof vals[n], "%d", *theme_keys[i].percent);
        vp[n] = vals[n];
    }
    if (whole_conf) return conf_set_many(keys, vp, n);
    FILE *f = fopen(dir_file, "w");
    if (!f) return -1;
    fprintf(f, "# SampleBoot theme: the colours of sampleboot.conf, saved before another theme was chosen.\n\n");
    for (int i = 0; i < n; i++) fprintf(f, vals[i][0] == '#' ? "%s=\"%s\"\n" : "%s=%s\n", keys[i], vals[i]);
    return fclose(f);
}
/* A push on a theme: its colours into sampleboot.conf. */
static void theme_use(int r) {
    int i = theme_of_row(r);
    if (i < 0 || i == theme_inuse) return;
    char chosen[64];
    snprintf(chosen, sizeof chosen, "%s", theme_name[i]);
    if (theme_custom) {                         /* keep one's own colours as a theme first */
        char path[1200], dir[1100];
        snprintf(dir, sizeof dir, "%s/sampleboot/themes", opt_autorun);
        mkdir(dir, 0755);
        __typeof__(th) shown = th;
        th = th_saved;
        for (int k = 1; k < 100; k++) {
            if (k == 1) snprintf(path, sizeof path, "%s/My colours.conf", dir);
            else snprintf(path, sizeof path, "%s/My colours %d.conf", dir, k);
            if (is_file(path, NULL)) continue;
            if (theme_write(path, 0)) logf_("could not save the colours of sampleboot.conf as a theme (%s)", strerror(errno));
            else logf_("colours of sampleboot.conf saved as the theme %s", strrchr(path, '/') + 1);
            break;
        }
        th = shown;
    }
    if (theme_write(NULL, 1)) { logf_("could not write the theme into sampleboot.conf (%s)", strerror(errno)); th = th_saved; return; }
    sync();
    logf_("theme: %s", chosen);
    th_saved = th;
    load_themes();
    for (int k = 0; k < theme_rows(); k++)
        if (theme_of_row(k) >= 0 && !strcmp(theme_name[theme_of_row(k)], chosen)) theme_row = k;
    op_ver++;
}

static void draw_themes(void) {
    int rows = (BAR_BOT_Y - BAR_TOP_H) / LIST_ROW, y_pad = (BAR_BOT_Y - BAR_TOP_H - rows * LIST_ROW) / 2, nr = theme_rows();
    for (int k = BAR_TOP_H * W; k < BAR_BOT_Y * W; k++) fb[k] = th.list_bg;
    int first = theme_row - rows / 2;
    if (first > nr - rows) first = nr - rows;
    if (first < 0) first = 0;
    for (int r = 0; r < rows && first + r < nr; r++) {
        int i = first + r, t = theme_of_row(i), y = BAR_TOP_H + y_pad + r * LIST_ROW;
        uint32_t c = th.list_text;
        if (i == theme_row) { fill(0, y, W, LIST_ROW, th.list_sel_bg, 255); c = th.list_sel_text; }
        const char *tag = (t < 0 || t == theme_inuse) ? "In use" : "";
        int tw = tag[0] ? text_w(&FONT_SMALL, tag) : 0;
        if (tag[0]) text(&FONT_SMALL, W - 18 - tw, y + 17, tag, i == theme_row ? c : th.list_info);
        char nm[96];
        fit(&FONT_LABEL, t < 0 ? "Your colours" : theme_name[t], W - 14 - 26 - tw - 10, nm, sizeof nm);
        text(&FONT_LABEL, 14, y + 18, nm, c);
    }
    if (!nr) text_center(&FONT_LABEL, W / 2, (BAR_TOP_H + BAR_BOT_Y) / 2 + 5, "No themes in sampleboot/themes", W - 20, th.list_info);
    if (nr > rows) {
        int track = rows * LIST_ROW, y0 = BAR_TOP_H + y_pad;
        int h = track * rows / nr, y = y0 + (track - h) * first / (nr - rows);
        fill(W - 5, y0, 2, track, th.list_info, 90);
        fill(W - 6, y, 4, h, th.list_info, 255);
    }
    fill(0, BAR_BOT_Y, W, H - BAR_BOT_Y, th.bot_bg, 255);
    fill(0, BAR_BOT_Y, W, 1, th.bot_line, 255);
    int t = nr ? theme_of_row(theme_row) : -2;
    text_center(&FONT_LABEL, W / 2, H - 25, t == -1 ? "The colours of sampleboot.conf" : t == theme_inuse ? "The theme in use"
                                            : t >= 0 ? "Push to use this theme" : "", W - 20, th.bot_name);
    text_center(&FONT_SMALL, W / 2, H - 8, "turn to try   \xc2\xb7   push to use", W - 16, th.bot_info);
}

/* ---- colours: every theme key, changed on the MPC ----
 * The wheel picks a colour, a push changes it: K1, K2 and K3 turn its red,
 * green and blue (an opacity turns with the wheel), over the screen that
 * uses it. Another push keeps it and writes it into sampleboot.conf; the
 * middle or left button above the screen leaves it as it was. */
static const char *col_label[] = {
    "Top bar: background", "Top bar: opacity", "Top bar: line", "Top bar: title", "Top bar: countdown",
    "Bottom bar: background", "Bottom bar: opacity", "Bottom bar: line", "Bottom bar: name", "Bottom bar: info",
    "Bottom bar: arrows",
    "Template: background", "Template: name", "Template: second line",
    "Switch-off box: shade", "Switch-off box: shade opacity", "Switch-off box: background", "Switch-off box: border",
    "Switch-off box: title", "Switch-off box: text", "Switch-off box: info",
    "Switching off: background", "Switching off: text",
    "List: background", "List: names", "List: chosen row", "List: chosen name", "List: scroll bar",
    "SHIFT bar: background", "SHIFT bar: labels", "SHIFT bar: line", "SHIFT bar: keys",
    "Favourite star",
    "Keypad: background", "Keypad: keys", "Keypad: letters", "Keypad: CLR, DEL, 123",
    "Keypad: key struck", "Keypad: its text", "Keypad: field", "Keypad: field text",
    "Splash: scan line",
};
#define N_COL (int)(sizeof theme_keys / sizeof theme_keys[0])
_Static_assert(sizeof col_label / sizeof col_label[0] == sizeof theme_keys / sizeof theme_keys[0], "a label for every theme key");
static int col_sel, col_edit;
static double col_strip_until;          /* the K1-K3 strip shows until then */
static int col_menu_sel;                /* the system shown in the menu, for the previews */
static void draw_col_preview(void);

static void col_value(int i, char *out, size_t n) {
    if (theme_keys[i].colour) snprintf(out, n, "#%06X", (unsigned)*theme_keys[i].colour);
    else snprintf(out, n, "%d %%", *theme_keys[i].percent);
}
static void draw_colours(void) {
    char buf[32];
    if (col_edit) { draw_col_preview(); return; }
    int rows = (BAR_BOT_Y - BAR_TOP_H) / LIST_ROW, y_pad = (BAR_BOT_Y - BAR_TOP_H - rows * LIST_ROW) / 2;
    for (int k = BAR_TOP_H * W; k < BAR_BOT_Y * W; k++) fb[k] = th.list_bg;
    int first = col_sel - rows / 2;
    if (first > N_COL - rows) first = N_COL - rows;
    if (first < 0) first = 0;
    for (int r = 0; r < rows && first + r < N_COL; r++) {
        int i = first + r, y = BAR_TOP_H + y_pad + r * LIST_ROW;
        uint32_t c = th.list_text;
        if (i == col_sel) { fill(0, y, W, LIST_ROW, th.list_sel_bg, 255); c = th.list_sel_text; }
        col_value(i, buf, sizeof buf);
        int vw = text_w(&FONT_SMALL, buf), vx = W - 18 - vw;
        text(&FONT_SMALL, vx, y + 17, buf, i == col_sel ? c : th.list_info);
        if (theme_keys[i].colour) {                     /* a swatch, with a thin frame */
            fill(vx - 22, y + 5, 16, 15, i == col_sel ? c : th.list_info, 255);
            fill(vx - 21, y + 6, 14, 13, *theme_keys[i].colour, 255);
        }
        char nm[96];
        fit(&FONT_LABEL, col_label[i], vx - 14 - 30, nm, sizeof nm);
        text(&FONT_LABEL, 14, y + 18, nm, c);
    }
    int track = rows * LIST_ROW, y0 = BAR_TOP_H + y_pad;
    int h = track * rows / N_COL, yb = y0 + (track - h) * first / (N_COL - rows);
    fill(W - 5, y0, 2, track, th.list_info, 90);
    fill(W - 6, yb, 4, h, th.list_info, 255);
    fill(0, BAR_BOT_Y, W, H - BAR_BOT_Y, th.bot_bg, 255);
    fill(0, BAR_BOT_Y, W, 1, th.bot_line, 255);
    text_center(&FONT_LABEL, W / 2, H - 25, theme_keys[col_sel].colour ? "Push, then turn K1, K2 and K3" : "Push, then turn the wheel",
                W - 20, th.bot_name);
    text_center(&FONT_SMALL, W / 2, H - 8, "turn to choose   \xc2\xb7   push to change", W - 16, th.bot_info);
}
/* K1-K3 turned by d (raw knob units): red, green and blue. */
/* K1-K3 moves since the last loop: knob, value before, value after (0-127) */
static struct { unsigned char k, from, to; } k_ev[96];
static int k_nev;
/* K1-K3 are absolute knobs with end stops. The way left to the end of the
 * knob always covers the way left to the end of the channel: turned right,
 * the knob's end is 255; turned left, it is 0. Wherever the knob starts,
 * every value can be reached without turning it back first. The channels are
 * kept as fractions while the same colour is being changed. */
static float col_fch[3];
static uint32_t col_fsrc = 0xffffffff;
static void col_knobs(void) {
    if (!col_edit || !theme_keys[col_sel].colour || !k_nev) return;
    uint32_t c = *theme_keys[col_sel].colour;
    if (c != col_fsrc) {
        col_fch[0] = c >> 16 & 255; col_fch[1] = c >> 8 & 255; col_fch[2] = c & 255;
    }
    for (int i = 0; i < k_nev; i++) {
        float *v = &col_fch[k_ev[i].k];
        int r = k_ev[i].from, n = k_ev[i].to;
        if (n > r) *v = 255.f - (255.f - *v) * (127 - n) / (127 - r);
        else if (n < r) *v = *v * n / r;
        *v = *v < 0 ? 0 : *v > 255 ? 255 : *v;
    }
    int ch[3];
    for (int k = 0; k < 3; k++) ch[k] = (int)(col_fch[k] + 0.5f);
    *theme_keys[col_sel].colour = col_fsrc = rgb(ch[0], ch[1], ch[2]);
    col_strip_until = now_s() + 2.0;
    op_ver++;
}
static void col_wheel(int steps) {
    if (col_edit) {
        if (theme_keys[col_sel].colour || !steps) return;
        int v = *theme_keys[col_sel].percent + steps * 5;
        *theme_keys[col_sel].percent = v < 0 ? 0 : v > 100 ? 100 : v;
        col_strip_until = now_s() + 2.0;
    } else {
        int r = col_sel + steps;
        col_sel = r < 0 ? 0 : r >= N_COL ? N_COL - 1 : r;
    }
    op_ver++;
}
static void col_push(void) {
    if (!col_edit) { col_edit = 1; col_strip_until = now_s() + 2.0; op_ver++; return; }
    char v[16];
    if (theme_keys[col_sel].colour) snprintf(v, sizeof v, "#%06X", (unsigned)*theme_keys[col_sel].colour);
    else snprintf(v, sizeof v, "%d", *theme_keys[col_sel].percent);
    if (conf_set(theme_keys[col_sel].key, v)) { logf_("could not write %s to sampleboot.conf (%s)", theme_keys[col_sel].key, strerror(errno)); th = th_saved; }
    else { sync(); logf_("colour %s: %s", theme_keys[col_sel].key, v); th_saved = th; }
    col_edit = 0; op_ver++;
}
static void col_cancel(void) { if (col_edit) { th = th_saved; col_edit = 0; op_ver++; } }

/* ---- the SD card on a computer, as a USB drive ----
 * Started from the options. The card is unmounted (nothing of SampleBoot's
 * stays open on it: the UI runs from RAM and opens its log for each line), and
 * a mass_storage function lends it to the computer beside what the USB
 * connection already carries (audio, MIDI, networking). It comes back when
 * the computer ejects it, or with a push of the wheel once ejected (SHIFT +
 * push takes it back anyway); then the menu reads the card again.
 * The order of the gadget's links matters on this controller: the drive goes
 * before the network function, whose small endpoint then takes the last
 * transmit FIFO, too small for the drive's (sample-base's measurements,
 * docs/HARDWARE.md "SD card access"). */
static const char *opt_gadget_root = "/sys/kernel/config/usb_gadget";
static const char *opt_mounts = "/proc/mounts";
static char cs_mnt[512], cs_dev[256], cs_disk[256], cs_fstype[32], cs_opts[512];
static char cs_gadget[600], cs_config[700], cs_udc[128], cs_err[96];
static char cs_links[24][128];                  /* the configuration's links, oldest first */
static char cs_targets[24][512];                /* the function each one points to */
static int cs_nlinks, cs_ver, cs_connected, cs_ejected;
static double cs_next_check;
static int cs_lost;                             /* back from the computer but not mounted: nothing can start */
static void cs_log_mounts(void);

static void cs_unescape(char *s) {              /* /proc/mounts writes a space as \040 */
    char *o = s;
    for (; *s; s++) {
        if (s[0] == '\\' && s[1] >= '0' && s[1] <= '7' && s[2] >= '0' && s[2] <= '7' && s[3] >= '0' && s[3] <= '7') {
            *o++ = (char)((s[1] - '0') * 64 + (s[2] - '0') * 8 + (s[3] - '0')); s += 3;
        } else *o++ = *s;
    }
    *o = 0;
}
/* The file system that holds path: its device, mount point, type, options. */
static int cs_find_mount(const char *path) {
    FILE *f = fopen(opt_mounts, "r");
    if (!f) return -1;
    char line[1200], dev[256], mnt[512], type[32], opts[512];
    size_t best = 0;
    while (fgets(line, sizeof line, f)) {
        if (sscanf(line, "%255s %511s %31s %511s", dev, mnt, type, opts) != 4) continue;
        cs_unescape(mnt); cs_unescape(dev);
        size_t l = strlen(mnt);
        if (strncmp(path, mnt, l) || (path[l] && path[l] != '/' && strcmp(mnt, "/")) || l <= best) continue;
        best = l;
        snprintf(cs_dev, sizeof cs_dev, "%s", dev); snprintf(cs_mnt, sizeof cs_mnt, "%s", mnt);
        snprintf(cs_fstype, sizeof cs_fstype, "%s", type); snprintf(cs_opts, sizeof cs_opts, "%s", opts);
    }
    fclose(f);
    return best > 1 ? 0 : -1;
}
static int cs_mounted(void) {
    FILE *f = fopen(opt_mounts, "r");
    if (!f) return 0;
    char line[1200], dev[256], mnt[512];
    int yes = 0;
    while (!yes && fgets(line, sizeof line, f))
        if (sscanf(line, "%255s %511s", dev, mnt) == 2) { cs_unescape(mnt); yes = !strcmp(mnt, cs_mnt); }
    fclose(f);
    return yes;
}
/* The mount point, made again if the system took it away with the mount. */
static void cs_mkdirs(const char *path) {
    char p[512];
    snprintf(p, sizeof p, "%s", path);
    for (char *s = p + 1; *s; s++) if (*s == '/') { *s = 0; mkdir(p, 0755); *s = '/'; }
    mkdir(p, 0755);
}
/* mount(2) takes the flags apart from the file system's own options. */
static int cs_mount(void) {
    struct stat st;
    if (stat(cs_mnt, &st)) { cs_mkdirs(cs_mnt); logf_("card: the mount point was gone, made again: %s", stat(cs_mnt, &st) ? strerror(errno) : "ok"); }
    unsigned long fl = 0;
    char data[512] = "", o[512];
    snprintf(o, sizeof o, "%s", cs_opts);
    for (char *t = strtok(o, ","); t; t = strtok(NULL, ",")) {
        if (!strcmp(t, "ro")) fl |= MS_RDONLY;
        else if (!strcmp(t, "rw")) ;
        else if (!strcmp(t, "nosuid")) fl |= MS_NOSUID;
        else if (!strcmp(t, "nodev")) fl |= MS_NODEV;
        else if (!strcmp(t, "noexec")) fl |= MS_NOEXEC;
        else if (!strcmp(t, "sync")) fl |= MS_SYNCHRONOUS;
        else if (!strcmp(t, "noatime")) fl |= MS_NOATIME;
        else if (!strcmp(t, "nodiratime")) fl |= MS_NODIRATIME;
        else if (!strcmp(t, "relatime")) fl |= MS_RELATIME;
        else if (!strcmp(t, "strictatime")) fl |= MS_STRICTATIME;
        else if (!strcmp(t, "lazytime")) fl |= MS_LAZYTIME;
        else if (!strcmp(t, "dirsync")) fl |= MS_DIRSYNC;
        else if (!strcmp(t, "nosymfollow")) fl |= 256;      /* MS_NOSYMFOLLOW (Linux 5.10) */
        else if (!strcmp(t, "seclabel")) ;
        else { size_t l = strlen(data); snprintf(data + l, sizeof data - l, "%s%s", l ? "," : "", t); }
    }
    if (mount(cs_dev, cs_mnt, cs_fstype, fl, data) == 0) return 0;
    int e = errno;
    logf_("card: mount(2) refused (%s), with flags %#lx and \"%s\"", strerror(e), fl, data);
    /* the system's mount command reads the options itself */
    char cmd[1500];
    snprintf(cmd, sizeof cmd, "mount -t '%s' -o '%s' '%s' '%s' 2>&1", cs_fstype, cs_opts, cs_dev, cs_mnt);
    FILE *p = strchr(cs_opts, '\'') || strchr(cs_dev, '\'') || strchr(cs_mnt, '\'') ? NULL : popen(cmd, "r");
    if (p) {
        char out[300];
        while (fgets(out, sizeof out, p)) { out[strcspn(out, "\n")] = 0; logf_("card: mount: %s", out); }
        int st = pclose(p);
        if (st == 0 || cs_mounted()) return 0;
    }
    if (access(cs_dev, F_OK)) snprintf(cs_err, sizeof cs_err, "%s is missing", cs_dev);
    else snprintf(cs_err, sizeof cs_err, "mount: %s", strerror(e));
    errno = e;
    return -1;
}
static int cs_write(const char *dir, const char *name, const char *val) {
    char p[900];
    snprintf(p, sizeof p, "%s/%s", dir, name);
    int fd = open(p, O_WRONLY | O_CLOEXEC);
    if (fd < 0) return -1;
    ssize_t w = write(fd, val, strlen(val));
    int e = errno;
    close(fd);
    errno = e;
    return w < 0 ? -1 : 0;
}
static int cs_read(const char *path, char *out, size_t n) {
    int fd = open(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0) { out[0] = 0; return -1; }
    ssize_t r = read(fd, out, n - 1);
    close(fd);
    out[r > 0 ? r : 0] = 0;
    out[strcspn(out, "\n")] = 0;
    return 0;
}
/* The gadget that is bound to a controller, its configuration, and the
 * functions linked in it, oldest first (configfs lists the newest first). */
static int cs_find_gadget(void) {
    DIR *d = opendir(opt_gadget_root);
    if (!d) return -1;
    struct dirent *e;
    cs_gadget[0] = 0;
    while ((e = readdir(d))) {
        char p[900], u[128];
        if (e->d_name[0] == '.') continue;
        snprintf(p, sizeof p, "%s/%s/UDC", opt_gadget_root, e->d_name);
        if (cs_read(p, u, sizeof u) || !u[0]) continue;
        snprintf(cs_gadget, sizeof cs_gadget, "%s/%s", opt_gadget_root, e->d_name);
        snprintf(cs_udc, sizeof cs_udc, "%s", u);
        break;
    }
    closedir(d);
    if (!cs_gadget[0]) return -1;
    char p[800];
    snprintf(p, sizeof p, "%s/configs", cs_gadget);
    if (!(d = opendir(p))) return -1;
    cs_config[0] = 0;
    while ((e = readdir(d))) if (e->d_name[0] != '.') { snprintf(cs_config, sizeof cs_config, "%s/%s", p, e->d_name); break; }
    closedir(d);
    if (!cs_config[0] || !(d = opendir(cs_config))) return -1;
    char names[24][128];
    int n = 0;
    while ((e = readdir(d)) && n < 24) {
        char q[900]; struct stat st;
        snprintf(q, sizeof q, "%s/%s", cs_config, e->d_name);
        if (e->d_name[0] == '.' || lstat(q, &st) || !S_ISLNK(st.st_mode)) continue;
        snprintf(names[n++], sizeof names[0], "%s", e->d_name);
    }
    closedir(d);
    cs_nlinks = n;
    for (int i = 0; i < n; i++) {
        char q[900], tg[512];
        snprintf(cs_links[i], sizeof cs_links[0], "%s", names[n - 1 - i]);
        snprintf(q, sizeof q, "%s/%s", cs_config, cs_links[i]);
        ssize_t l = readlink(q, tg, sizeof tg - 1);
        tg[l > 0 ? l : 0] = 0;
        const char *fn = strrchr(tg, '/') ? strrchr(tg, '/') + 1 : tg;   /* absolute: configfs resolves from the caller's directory */
        snprintf(cs_targets[i], sizeof cs_targets[0], "%s/functions/%s", cs_gadget, *fn ? fn : cs_links[i]);
    }
    return 0;
}
/* Links the functions again: the old ones in their old order, the drive (if
 * with) before the network function, or last. */
static void cs_relink(int with_drive) {
    char p[900], t[900];
    cs_write(cs_gadget, "UDC", "\n");
    for (int i = 0; i < cs_nlinks; i++) { snprintf(p, sizeof p, "%s/%s", cs_config, cs_links[i]); unlink(p); }
    snprintf(p, sizeof p, "%s/mass_storage.sd", cs_config); unlink(p);
    int put = !with_drive;
    for (int i = 0; i <= cs_nlinks; i++) {
        const char *fn = i < cs_nlinks ? strrchr(cs_targets[i], '/') + 1 : "";
        if (!put && (i == cs_nlinks || !strncmp(fn, "ncm", 3))) {
            snprintf(t, sizeof t, "%s/functions/mass_storage.sd", cs_gadget);
            snprintf(p, sizeof p, "%s/mass_storage.sd", cs_config);
            if (symlink(t, p)) logf_("card: linking the drive: %s", strerror(errno));
            put = 1;
        }
        if (i == cs_nlinks) break;
        snprintf(p, sizeof p, "%s/%s", cs_config, cs_links[i]);
        if (symlink(cs_targets[i], p)) logf_("card: linking %s: %s", cs_links[i], strerror(errno));
    }
    cs_write(cs_gadget, "UDC", cs_udc);
}
static void cs_state_file(int on) {
    if (!on) { unlink("/run/sampleboot/card-lent"); return; }
    FILE *f = fopen("/run/sampleboot/card-lent", "w");
    if (!f) return;
    fprintf(f, "%s\n%s\n%s\n", cs_dev, cs_mnt, cs_gadget);
    for (int i = 0; i < cs_nlinks; i++) fprintf(f, "%s %s\n", cs_links[i], cs_targets[i]);
    fclose(f);
}

static void cs_lend(void) {
    cs_err[0] = 0;
    if (cs_find_mount(opt_autorun)) { snprintf(cs_err, sizeof cs_err, "The card's file system was not found"); return; }
    snprintf(cs_disk, sizeof cs_disk, "%s", cs_dev);               /* /dev/mmcblk1p1 -> /dev/mmcblk1 */
    char *b = strrchr(cs_disk, '/');
    if (b && !strncmp(b + 1, "mmcblk", 6)) { char *q = strrchr(b, 'p'); if (q && q > b + 7 && isdigit((unsigned char)q[1])) *q = 0; }
    else if (b) { size_t l = strlen(cs_disk); while (l && isdigit((unsigned char)cs_disk[l - 1])) cs_disk[--l] = 0; }
    if (cs_find_gadget()) { snprintf(cs_err, sizeof cs_err, "No USB connection set up on this MPC"); return; }
    for (int i = 0; i < cs_nlinks; i++)
        if (strstr(cs_targets[i], "/mass_storage")) { snprintf(cs_err, sizeof cs_err, "The card is already lent"); return; }
    logf_("card: %s on %s (%s), disk %s; gadget %s, links:", cs_dev, cs_mnt, cs_fstype, cs_disk, cs_gadget);
    for (int i = 0; i < cs_nlinks; i++) logf_("card:   %s -> %s", cs_links[i], cs_targets[i]);
    cs_log_mounts();
    {   /* the system's disk service, for later: its name on D-Bus */
        FILE *b = popen("busctl --no-pager --no-legend list 2>&1 | grep -i -E 'disk|storage|media|mount' | cut -c1-120", "r");
        char out[200];
        if (b) { while (fgets(out, sizeof out, b)) { out[strcspn(out, "\n")] = 0; logf_("card: bus: %s", out); } pclose(b); }
        struct stat st;
        char par[512];
        snprintf(par, sizeof par, "%s", cs_mnt);
        if (strrchr(par, '/')) *strrchr(par, '/') = 0;
        if (!stat(par, &st)) logf_("card: mount point's folder %s: mode %o", par, (unsigned)(st.st_mode & 07777));
    }
    logf_("card: lending it to the computer");
    sync();
    card_lent = 1;                                   /* from here the log waits in RAM */
    sync();
    if (umount2(cs_mnt, 0)) {
        int e = errno;
        card_lent = 0;
        logf_("card: unmount refused: %s", strerror(e));
        snprintf(cs_err, sizeof cs_err, e == EBUSY ? "The card is in use" : "The card could not be unmounted");
        return;
    }
    char f[900];
    snprintf(f, sizeof f, "%s/functions/mass_storage.sd", cs_gadget);
    mkdir(f, 0755);
    snprintf(f, sizeof f, "%s/functions/mass_storage.sd/lun.0", cs_gadget);
    cs_write(f, "removable", "1");
    cs_write(f, "ro", "0");
    if (cs_write(f, "file", cs_disk)) {
        logf_("card: lun file: %s", strerror(errno));
        snprintf(f, sizeof f, "%s/functions/mass_storage.sd", cs_gadget); rmdir(f);
        if (cs_mount()) logf_("card: mounting it again: %s", strerror(errno));
        card_lent = 0;
        snprintf(cs_err, sizeof cs_err, "The card could not be lent");
        return;
    }
    cs_state_file(1);
    cs_relink(1);
    cs_connected = cs_ejected = 0;
    cs_next_check = 0;
    cs_ver++;
}

/* Every mount of the card's disk, in the log: what the MPC sees. */
static void cs_log_mounts(void) {
    FILE *f = fopen(opt_mounts, "r");
    if (!f) return;
    char line[1200], base[64];
    const char *b = strrchr(cs_disk, '/');
    snprintf(base, sizeof base, "%s", b ? b + 1 : cs_disk);
    while (fgets(line, sizeof line, f))
        if (strstr(line, base)) { line[strcspn(line, "\n")] = 0; logf_("card: mounted: %s", line); }
    fclose(f);
}
static void reload_card(void);
/* Takes the card back: 0, or -1 while the computer still holds it. */
static void draw_message(const char *msg);
static void present(void);
static int cs_take_back(int force) {
    char f[900];
    draw_message("Taking the card back\xe2\x80\xa6");
    present();
    snprintf(f, sizeof f, "%s/functions/mass_storage.sd/lun.0", cs_gadget);
    if (cs_write(f, force ? "forced_eject" : "file", force ? "1" : "\n") && !force) {
        logf_("card: the computer still holds it (%s)", strerror(errno));
        return -1;
    }
    if (force) cs_write(f, "file", "\n");
    cs_relink(0);
    snprintf(f, sizeof f, "%s/functions/mass_storage.sd", cs_gadget);
    if (rmdir(f)) logf_("card: removing the drive function: %s", strerror(errno));
    cs_state_file(0);
    /* The computer wrote to the disk: drop what the MPC kept of it. The
     * partitions are not read again (BLKRRPART): that makes them leave and
     * come back for the firmware's disk service, which then hangs at
     * switch-off. The card is mounted again where it was, as it was. */
    int fd = open(cs_disk, O_RDONLY | O_CLOEXEC);
    if (fd >= 0) { ioctl(fd, BLKFLSBUF, 0); close(fd); }
    /* Released by the computer, the card's partitions are read again by the
     * system: /dev/mmcblk1p1 goes away and comes back. Wait for it (up to 15 s),
     * then mount; the system may also mount it by itself. */
    int ok = cs_mounted(), waited = 0, tried = 0, merr = 0;
    double t0 = now_s();
    while (!ok && now_s() - t0 < 15.0) {
        if (access(cs_dev, F_OK)) {
            if (!waited++) logf_("card: waiting for %s to come back", cs_dev);
            usleep(250000);
            continue;
        }
        if (tried++) usleep(400000);
        if (cs_mounted() || cs_mount() == 0) ok = 1;
        else merr = errno;
    }
    if (waited) logf_("card: %s %s after %.1f s", cs_dev, access(cs_dev, F_OK) ? "still missing" : "there", now_s() - t0);
    card_lent = 0;
    if (ok) logf_("card: back on the MPC");
    else { logf_("card: back, but it could not be mounted again (%s)", strerror(merr)); cs_lost = 1; }
    cs_log_mounts();
    if (ok) reload_card();
    sync();                                                  /* these lines too: kept if the MPC is switched off hard */
    cs_ver++;
    return 0;
}
/* While lent: is the computer there, has it ejected the drive? */
static void cs_poll(void) {
    double t = now_s();
    if (t < cs_next_check) return;
    cs_next_check = t + 0.5;
    char p[900], v[256];
    snprintf(p, sizeof p, "/sys/class/udc/%s/state", cs_udc);
    cs_read(p, v, sizeof v);
    int con = !strcmp(v, "configured");
    snprintf(p, sizeof p, "%s/functions/mass_storage.sd/lun.0/file", cs_gadget);
    cs_read(p, v, sizeof v);
    int ej = !v[0];
    if (con != cs_connected || ej != cs_ejected) { cs_connected = con; cs_ejected = ej; cs_ver++; }
}

static void draw_card_lost(void) {
    for (int k = 0; k < W * H; k++) fb[k] = th.list_bg;
    draw_bar_keys(0);
    text(&FONT_NAME, 14, 28, "SD card", th.top_title);
    int cy = (BAR_TOP_H + BAR_BOT_Y) / 2;
    text_center(&FONT_LABEL, W / 2, cy - 8, "The card could not be read again", W - 20, th.list_text);
    text_center(&FONT_SMALL, W / 2, cy + 14, cs_err, W - 20, th.list_info);
    text_center(&FONT_SMALL, W / 2, cy + 32, "Push to try again, or switch the MPC off and on", W - 20, th.list_info);
    fill(0, BAR_BOT_Y, W, H - BAR_BOT_Y, th.bot_bg, 255);
    fill(0, BAR_BOT_Y, W, 1, th.bot_line, 255);
    text_center(&FONT_LABEL, W / 2, H - 25, "Push to try again", W - 20, th.bot_name);
    text_center(&FONT_SMALL, W / 2, H - 8, "POWER: switch off", W - 16, th.bot_info);
}
static void draw_card_screen(void) {
    for (int k = 0; k < W * H; k++) fb[k] = th.list_bg;
    draw_bar_keys(0);
    text(&FONT_NAME, 14, 28, "SD card on the computer", th.top_title);
    int cy = (BAR_TOP_H + BAR_BOT_Y) / 2;
    /* a card, drawn */
    int x0 = W / 2 - 20, y0 = cy - 46;
    fill(x0, y0, 40, 50, th.list_info, 255);
    fill(x0 + 2, y0 + 2, 36, 46, th.list_bg, 255);
    for (int i = 0; i < 4; i++) fill(x0 + 7 + i * 7, y0 + 6, 4, 10, th.list_info, 255);
    const char *l1 = cs_ejected ? "Ejected: taking it back\xe2\x80\xa6"
                   : cs_connected ? "Open it on the computer" : "Connect the USB cable";
    const char *l2 = cs_ejected ? "" : cs_connected ? "When done, eject it there" : "to the computer";
    text_center(&FONT_LABEL, W / 2, cy + 26, l1, W - 20, th.list_text);
    text_center(&FONT_SMALL, W / 2, cy + 44, l2, W - 20, th.list_info);
    fill(0, BAR_BOT_Y, W, H - BAR_BOT_Y, th.bot_bg, 255);
    fill(0, BAR_BOT_Y, W, 1, th.bot_line, 255);
    text_center(&FONT_LABEL, W / 2, H - 25, "Push to take the card back", W - 20, th.bot_name);
    text_center(&FONT_SMALL, W / 2, H - 8, "eject it on the computer first   \xc2\xb7   SHIFT + push: now", W - 16, th.bot_info);
}

/* The card is back: read it again, as at start (a computer may have added,
 * changed or removed systems, themes and settings). */
/* SampleBoot's own program on the card, as at start: after the card was on a
 * computer, a change means another version was copied there. */
static struct stat sb_bin_st;
static int sb_bin_known;
static void sb_bin_note(void) {
    char p[1100];
    snprintf(p, sizeof p, "%s/sampleboot/sampleboot-ui", opt_autorun);
    sb_bin_known = stat(p, &sb_bin_st) == 0;
}
/* After the card was on a computer: SampleBoot's folder gone, or another
 * version of SampleBoot copied over it. The menu runs from RAM either way;
 * the next power-on is what changes. */
static void sb_check_card(void) {
    char p[1100];
    struct stat st;
    snprintf(p, sizeof p, "%s/sampleboot", opt_autorun);
    if (stat(p, &st) || !S_ISDIR(st.st_mode)) {
        logf_("card: autorun/sampleboot/ is gone: the MPC will start as stock next time");
        toast_for("SampleBoot's folder is gone", "Put it back, or the MPC starts stock next time", 6);
        return;
    }
    snprintf(p, sizeof p, "%s/sampleboot/sampleboot-ui", opt_autorun);
    if (stat(p, &st)) {
        logf_("card: autorun/sampleboot/sampleboot-ui is gone");
        toast_for("SampleBoot's program is gone", "Put it back, or the MPC starts stock next time", 6);
    } else if (sb_bin_known && (st.st_size != sb_bin_st.st_size || st.st_mtime != sb_bin_st.st_mtime)) {
        logf_("card: sampleboot-ui changed (%lld bytes, was %lld): another version starts next time",
              (long long)st.st_size, (long long)sb_bin_st.st_size);
        toast_for("SampleBoot was updated", "The new version starts at the next power-on", 6);
        sb_bin_st = st;
    }
}
static void reload_card(void) {
    for (int j = 0; j < n_pool; j++) if (pool[j].pix) {
        for (int i = 0; i < n_entries; i++) if (entries[i].pix == pool[j].pix) entries[i].pix = NULL;
        free(pool[j].pix); pool[j].pix = NULL;
    }
    for (int i = 0; i < n_entries; i++) if (entries[i].pix) free(entries[i].pix);
    memset(entries, 0, sizeof entries);
    n_entries = 0;
    scan_entries();
    memcpy(pool, entries, sizeof(entry_t) * (size_t)n_entries);
    n_pool = n_entries;
    n_fav_ids = 0;
    read_menu_state();
    for (int j = 0; j < n_pool; j++)
        for (int k = 0; k < n_fav_ids; k++) if (!strcmp(pool[j].id, fav_ids[k])) pool[j].fav = 1;
    if (fav_only && !n_favs()) fav_only = 0;
    th = th_default; read_theme(); th_saved = th;
    char v[32];
    conf_get("TIMEOUT", v, sizeof v); if (v[0]) opt_timeout = atoi(v);
    conf_get("TIMEOUT_BROWSE", v, sizeof v); if (v[0]) opt_timeout_browse = atoi(v);
    conf_get("BEEP", v, sizeof v); if (v[0]) opt_beep = atoi(v);
    read_options();
    logf_("card read again: %d systems", n_pool - 1);
    sb_check_card();
}

/* The top bar of the options: Back, the page's name with a dash for each
 * page under it (the middle button switches), and the version. */
static void draw_options_bar(void) {
    char buf[64];
    draw_bar_keys(1);
    text_center(&FONT_LABEL, kx[0] + kw[0] / 2, 27, "Back", kw[0] - 10, th.shift_text);
    int cx = kx[1] + kw[1] / 2;
    text_center(&FONT_LABEL, cx, 27, op_page == 2 ? "Colours" : op_page ? "Themes" : "Options", kw[1] - 10, th.shift_text);
    for (int k = 0, x0 = cx - (OP_PAGES * 7 - 2) / 2; k < OP_PAGES; k++)
        fill(x0 + k * 7, 34, 5, 2, th.shift_text, k == op_page ? 255 : 32);   /* the others: faint, on any background */
    snprintf(buf, sizeof buf, "v%s", VERSION);
    text(&FONT_SMALL, W - 12 - text_w(&FONT_SMALL, buf), 27, buf, th.top_countdown);
}
static void draw_options(void) {
    char buf[96];
    if (op_page == 2) { draw_colours(); if (!col_edit) draw_options_bar(); return; }
    if (op_page) { draw_themes(); draw_options_bar(); return; }
    for (int k = BAR_TOP_H * W; k < BAR_BOT_Y * W; k++) fb[k] = th.list_bg;
    int rows = (BAR_BOT_Y - BAR_TOP_H) / LIST_ROW, y_pad = (BAR_BOT_Y - BAR_TOP_H - rows * LIST_ROW) / 2;
    int first = op_sel - rows / 2;
    if (first > OP_N - rows) first = OP_N - rows;
    if (first < 0) first = 0;
    for (int r = 0; r < rows && first + r < OP_N; r++) {
        int i = first + r, y = BAR_TOP_H + y_pad + r * LIST_ROW;
        uint32_t c = th.list_text;
        if (i == op_sel) { fill(0, y, W, LIST_ROW, th.list_sel_bg, 255); c = th.list_sel_text; }
        op_value(i, buf, sizeof buf);
        int vw = text_w(&FONT_LABEL, buf), vx = W - 18 - vw;
        if (i == op_sel && op_edit) {                   /* the value being changed, between arrows */
            vx = W - 32 - vw;
            fill(vx - 18, y + 3, vw + 36, LIST_ROW - 6, th.kp_hit, 255);
            chevron(vx - 10, y + 12.5, 9, 1.4, -1, th.kp_hit_text);
            chevron(vx + vw + 10, y + 12.5, 9, 1.4, +1, th.kp_hit_text);
            text(&FONT_LABEL, vx, y + 18, buf, th.kp_hit_text);
        } else text(&FONT_LABEL, vx, y + 18, buf, i == op_sel ? c : th.list_info);
        char nm[96];
        fit(&FONT_LABEL, op_label[i], vx - 14 - 26, nm, sizeof nm);
        text(&FONT_LABEL, 14, y + 18, nm, c);
    }
    if (OP_N > rows) {                                   /* scroll bar */
        int track = rows * LIST_ROW, y0 = BAR_TOP_H + y_pad;
        int h = track * rows / OP_N, y = y0 + (track - h) * first / (OP_N - rows);
        fill(W - 5, y0, 2, track, th.list_info, 90);
        fill(W - 6, y, 4, h, th.list_info, 255);
    }
    fill(0, BAR_BOT_Y, W, H - BAR_BOT_Y, th.bot_bg, 255);
    fill(0, BAR_BOT_Y, W, 1, th.bot_line, 255);
    text_center(&FONT_LABEL, W / 2, H - 25, op_help[op_sel], W - 20, th.bot_name);
    text_center(&FONT_SMALL, W / 2, H - 8, op_edit ? "turn to change   \xc2\xb7   push to keep"
                                         : op_sel == OP_CARD ? "turn to choose   \xc2\xb7   push to lend it"
                                                   : "turn to choose   \xc2\xb7   push to change", W - 16, th.bot_info);
    draw_options_bar();
}

/* Back to the menu: what changed goes into sampleboot.conf (view and sort
 * into menu.state, as when they change from the menu). */
static void op_save(void) {
    char v[64];
    for (int i = 0; i < OP_N; i++) {
        if (!(op_changed >> i & 1)) continue;
        op_value(i, v, sizeof v);
        logf_("option %s: %s", op_key[i], v);
        if (i == OP_VIEW || i == OP_SORT) continue;
        op_conf_value(i, v, sizeof v);
        if (conf_set(op_key[i], v)) logf_("could not write %s to sampleboot.conf (%s)", op_key[i], strerror(errno));
    }
    if (op_changed & (1 << OP_VIEW | 1 << OP_SORT)) write_menu_state();
    if (op_changed) sync();
    op_changed = 0;
}

static void draw_menu(int sel, int countdown) {
    char buf[160];
    if (cs_lost) { draw_card_lost(); return; }
    if (card_lent) { draw_card_screen(); return; }
    if (op_open) { draw_options(); return; }
    if (kp_open) { draw_keypad(sel, countdown); return; }
    if (!n_entries) {                             /* the filter leaves nothing */
        for (int k = 0; k < W * H; k++) fb[k] = th.list_bg;
        draw_name_bar(0);
        draw_top_bar(countdown);
        return;
    }
    if (view_mode == VIEW_LIST) { draw_list(sel, countdown); return; }
    draw_entry_bg(sel);
    draw_top_bar(countdown);
    /* bottom bar */
    fill(0, BAR_BOT_Y, W, H - BAR_BOT_Y, th.bot_bg, pct(th.bot_opacity));
    fill(0, BAR_BOT_Y, W, 1, th.bot_line, 255);
    if (entries[sel].fav) {
        char nm[200];
        fit(&FONT_TITLE, entry_label(sel), W - 64 - 18, nm, sizeof nm);
        int tw = text_w(&FONT_TITLE, nm), x0 = (W - tw - 16) / 2;
        draw_star(x0 + 6, H - 30, 6.5, th.fav_star);
        text(&FONT_TITLE, x0 + 16, H - 25, nm, th.bot_name);
    } else
    text_center(&FONT_TITLE, W / 2, H - 25, entry_label(sel), W - 64, th.bot_name);
    snprintf(buf, sizeof buf, "%d / %d   \xc2\xb7   turn to browse   \xc2\xb7   push to start", sel + 1, n_entries);
    text_center(&FONT_SMALL, W / 2, H - 8, buf, W - 16, th.bot_info);
    draw_arrows();
}

/* Switch-off question, over the dimmed menu. */
static void draw_confirm(int sel, int left) {
    char buf[96];
    draw_menu(sel, -1);
    fill(0, 0, W, H, th.pop_shade, pct(th.pop_shade_opacity));
    int x0 = 24, y0 = 52, w = W - 48, h = 136;
    fill(x0, y0, w, h, th.pop_border, 255);               /* 2 px border */
    fill(x0 + 2, y0 + 2, w - 4, h - 4, th.pop_bg, 255);
    text_center(&FONT_NAME, W / 2, y0 + 34, "Switch off the MPC?", w - 16, th.pop_title);
    text_center(&FONT_SMALL, W / 2, y0 + 66, "Push ENCODER or press POWER: switch off", w - 12, th.pop_text);
    text_center(&FONT_SMALL, W / 2, y0 + 84, "Turn ENCODER: back to the menu", w - 12, th.pop_text);
    snprintf(buf, sizeof buf, "Back to the menu in %d s", left);
    text_center(&FONT_SMALL, W / 2, y0 + 116, buf, w - 12, th.pop_info);
}

static void draw_toast(void) {
    int x0 = 14, w = W - 28, h = 64, y0 = (BAR_TOP_H + BAR_BOT_Y - h) / 2;
    fill(x0, y0, w, h, th.pop_border, 255);
    fill(x0 + 2, y0 + 2, w - 4, h - 4, th.pop_bg, 255);
    text_center(&FONT_LABEL, W / 2, y0 + 27, toast_l1, w - 16, th.pop_title);
    text_center(&FONT_SMALL, W / 2, y0 + 47, toast_l2, w - 12, th.pop_text);
}

static void draw_message(const char *msg) {
    for (int i = 0; i < W * H; i++) fb[i] = th.off_bg;
    text_center(&FONT_NAME, W / 2, H / 2 + 6, msg, W - 24, th.off_text);
}

/* The screen that uses the colour being changed, and over it, while a knob
 * turns, the colour's name and value with K1, K2 and K3. */
static void draw_col_preview(void) {
    const char *k = theme_keys[col_sel].key;
    int sel = col_menu_sel < n_entries ? col_menu_sel : 0;
    int sv = view_mode, so = op_open, sh = shift_held, kp = kp_open, bar_at_top = 0;
    op_open = 0;
    if (!strncmp(k, "TEMPLATE", 8) || !strncmp(k, "TOP_BAR", 7) || !strncmp(k, "BOTTOM_BAR", 10)) {
        for (int i = 0; i < n_entries; i++) if (!entries[i].image[0]) { sel = i; break; }   /* a generated screen */
        view_mode = VIEW_CAROUSEL; draw_menu(sel, 10);
        bar_at_top = !strncmp(k, "BOTTOM_BAR", 10);
    } else if (!strncmp(k, "POPUP", 5)) draw_confirm(sel, 10);
    else if (!strncmp(k, "SWITCHOFF", 9)) draw_message("Switching off\xe2\x80\xa6");
    else if (!strncmp(k, "LIST", 4) || !strcmp(k, "FAVOURITE_STAR")) {
        view_mode = VIEW_LIST;
        /* a star on a row not chosen: a favourite, or, with none, one marked for the preview only */
        int f = -1, marked = -1;
        for (int i = 1; i < n_entries && f < 0; i++) if (entries[i].fav) f = i;
        if (f < 0 && n_entries > 1) { f = n_entries > 2 ? 2 : 1; entries[f].fav = 1; marked = f; }
        sel = f > 0 ? f - 1 : 0;
        draw_menu(sel, 10);
        if (marked >= 0) entries[marked].fav = 0;
    } else if (!strncmp(k, "SHIFT", 5)) { view_mode = VIEW_CAROUSEL; shift_held = 1; draw_menu(sel, 10); }
    else if (!strcmp(k, "SPLASH_BEAM")) {         /* the splash half drawn, with its scan line */
        static uint32_t *img;
        if (!img) {
            char path[1100];
            snprintf(path, sizeof path, "%s/sampleboot/splash-%s.png", opt_autorun,
                     strcmp(opt_splash, "off") && !strchr(opt_splash, '/') ? opt_splash : "dark");
            img = load_image(path);
        }
        if (img) splash_frame_bands(img, H * 15 / SPLASH_BANDS, 255);
        else for (int i = 0; i < W * H; i++) fb[i] = 0;
    }
    else if (!strncmp(k, "KEYPAD", 6)) {
        char t[sizeof kp_text]; int pd = kp_pend, pi = kp_pend_i, hk = kp_hit;
        memcpy(t, kp_text, sizeof t);
        kp_open = 1; strcpy(kp_text, "sa"); kp_pend = 6; kp_pend_i = 0; kp_hit = 1;
        draw_keypad(0, 10);
        memcpy(kp_text, t, sizeof t); kp_pend = pd; kp_pend_i = pi; kp_hit = hk;
    }
    view_mode = sv; op_open = so; shift_held = sh; kp_open = kp;
    if (now_s() >= col_strip_until) return;
    /* the strip: 50 px at the bottom, or at the top for the bottom bar's colours */
    int y0 = bar_at_top ? 0 : H - 50;
    char buf[64];
    fill(0, y0, W, 50, rgb(0, 0, 0), 255);
    fill(0, bar_at_top ? 49 : y0, W, 1, rgb(80, 80, 84), 255);
    col_value(col_sel, buf, sizeof buf);
    text(&FONT_SMALL, 10, y0 + 15, col_label[col_sel], rgb(225, 225, 228));
    text(&FONT_SMALL, W - 10 - text_w(&FONT_SMALL, buf), y0 + 15, buf, rgb(255, 255, 255));
    if (!theme_keys[col_sel].colour) {
        text_center(&FONT_SMALL, W / 2, y0 + 38, "turn the wheel   \xc2\xb7   push to keep", W - 16, rgb(138, 138, 148));
        return;
    }
    uint32_t c = *theme_keys[col_sel].colour;
    static const char *nm[3] = {"K1  RED", "K2  GREEN", "K3  BLUE"};
    static const uint32_t tint[3] = {0xff5050, 0x50e070, 0x60a0ff};
    for (int j = 0; j < 3; j++) {
        int v = (int)(c >> (16 - 8 * j) & 255), bx = 10 + j * 102, bw = 96;
        text(&FONT_SMALL, bx, y0 + 35, nm[j], tint[j]);
        snprintf(buf, sizeof buf, "%d", v);
        text(&FONT_SMALL, bx + bw - text_w(&FONT_SMALL, buf), y0 + 35, buf, rgb(255, 255, 255));
        fill(bx, y0 + 41, bw, 3, rgb(60, 60, 64), 255);
        fill(bx, y0 + 41, bw * v / 255, 3, tint[j], 255);
    }
}

/* The chosen entry's image, uncovered, with "Starting <name>" in the bottom bar. */
static void draw_starting(int sel) {
    char buf[200];
    draw_entry_bg(sel);
    fill(0, BAR_BOT_Y, W, H - BAR_BOT_Y, th.bot_bg, pct(th.bot_opacity));
    fill(0, BAR_BOT_Y, W, 1, th.bot_line, 255);
    snprintf(buf, sizeof buf, "Starting %s", entry_label(sel));
    text_center(&FONT_NAME, W / 2, H - 17, buf, W - 24, th.bot_name);
}

/* ------------------------------------------------------------------ display */
/* Two ways to the screen:
 *  - /dev/fb0 (firmware 1.3.0.12): one BGRX frame written at offset 0;
 *  - DRM/KMS (firmware 1.4.0.8, whose kernel has no fbdev emulation, so no
 *    /dev/fb0): the SPI panel (panel-mipi-dbi) behind /dev/dri/card*, driven
 *    as the stock app does, with dumb buffers, SETCRTC and page flips. A tiny
 *    SPI panel only refreshes on a commit, so every frame is flipped (or, if
 *    the driver refuses flips, marked dirty, or set again with SETCRTC).
 * Plain kernel ioctls, no libdrm: the binary stays static. */
static int fb_fd = -1;
static const char *opt_dri = NULL;        /* NULL = first usable /dev/dri/card0..7 */
static const char *opt_rotate = "auto";   /* auto, 0, 90, 180, 270 */

static struct {
    int fd, w, h, rot, cur, pending, method;   /* method: 0 flip, 1 dirtyfb, 2 setcrtc */
    int partial;                                /* DIRTYFB of a few rows: -1 not tried, 0 refused, 1 works */
    double flip_t0, flip_sum, flip_max, part_sum, part_max;
    int flips, parts, part_rows;
    uint32_t crtc, conn, fb_id[2], handle[2], pitch;
    uint64_t size;
    uint8_t *map[2];
    struct drm_mode_modeinfo mode;
} kms = {.fd = -1, .partial = -1};

static int xioctl(int fd, unsigned long req, void *arg) {
    int r;
    do r = ioctl(fd, req, arg); while (r < 0 && (errno == EINTR || errno == EAGAIN));
    return r;
}

static void kms_close(void) {
    for (int b = 0; b < 2; b++) {
        if (kms.map[b] && kms.map[b] != MAP_FAILED) munmap(kms.map[b], kms.size);
        if (kms.fb_id[b]) xioctl(kms.fd, DRM_IOCTL_MODE_RMFB, &kms.fb_id[b]);
        if (kms.handle[b]) { struct drm_mode_destroy_dumb d = {.handle = kms.handle[b]}; xioctl(kms.fd, DRM_IOCTL_MODE_DESTROY_DUMB, &d); }
        kms.map[b] = NULL; kms.fb_id[b] = kms.handle[b] = 0;
    }
    if (kms.fd >= 0) close(kms.fd);
    kms.fd = -1;
}

/* Waits up to ms for the pending page flip to complete. */
static void kms_wait_flip(int ms) {
    double until = now_s() + ms / 1000.0;
    while (kms.pending) {
        int left = (int)((until - now_s()) * 1000);
        if (left <= 0) { kms.pending = 0; break; }   /* lost event: go on */
        struct pollfd p = {.fd = kms.fd, .events = POLLIN};
        if (poll(&p, 1, left) <= 0) continue;
        char buf[1024];
        ssize_t n = read(kms.fd, buf, sizeof buf);
        for (ssize_t o = 0; n > 0 && o + (ssize_t)sizeof(struct drm_event) <= n;) {
            struct drm_event *e = (struct drm_event *)(buf + o);
            if (e->type == DRM_EVENT_FLIP_COMPLETE && kms.pending) {
                const struct drm_event_vblank *v = (const struct drm_event_vblank *)e;
                double d = (e->length >= sizeof *v ? v->tv_sec + v->tv_usec / 1e6 : now_s()) - kms.flip_t0;
                if (d >= 0 && d < 10) { kms.flips++; kms.flip_sum += d; if (d > kms.flip_max) kms.flip_max = d; }
                kms.pending = 0;
            }
            if (e->length < sizeof *e) break;
            o += e->length;
        }
    }
}

static const char *conn_type(uint32_t t) {
    static const char *names[] = {"Unknown", "VGA", "DVI-I", "DVI-D", "DVI-A", "Composite", "SVIDEO", "LVDS",
        "Component", "DIN", "DP", "HDMI-A", "HDMI-B", "TV", "eDP", "Virtual", "DSI", "DPI", "Writeback", "SPI", "USB"};
    return t < sizeof names / sizeof names[0] ? names[t] : "?";
}

/* Opens one DRM card and sets the panel up; 0 on success. */
static int kms_open(const char *path) {
    int fd = open(path, O_RDWR | O_CLOEXEC);
    if (fd < 0) { if (errno != ENOENT) logf_("kms: cannot open %s: %s", path, strerror(errno)); return -1; }
    kms.fd = fd;
    char drv[64] = "";
    struct drm_version ver = {.name = drv, .name_len = sizeof drv - 1};
    xioctl(fd, DRM_IOCTL_VERSION, &ver);
    if (xioctl(fd, DRM_IOCTL_SET_MASTER, NULL) < 0 && errno != EINVAL)
        logf_("kms: %s: not DRM master (%s): another program may still hold the screen", path, strerror(errno));
    struct drm_get_cap cap = {.capability = DRM_CAP_DUMB_BUFFER};
    if (xioctl(fd, DRM_IOCTL_GET_CAP, &cap) < 0 || !cap.value) { logf_("kms: %s (%s): no dumb buffers", path, drv); goto fail; }

    struct drm_mode_card_res res = {0};
    if (xioctl(fd, DRM_IOCTL_MODE_GETRESOURCES, &res) < 0 || !res.count_connectors || !res.count_crtcs) {
        logf_("kms: %s (%s): no connectors or CRTCs", path, drv); goto fail;
    }
    uint32_t conns[32], crtcs[32], encs[32], fbs[32];
    if (res.count_connectors > 32) res.count_connectors = 32;
    if (res.count_crtcs > 32) res.count_crtcs = 32;
    if (res.count_encoders > 32) res.count_encoders = 32;
    if (res.count_fbs > 32) res.count_fbs = 32;
    res.connector_id_ptr = (uintptr_t)conns; res.crtc_id_ptr = (uintptr_t)crtcs;
    res.encoder_id_ptr = (uintptr_t)encs; res.fb_id_ptr = (uintptr_t)fbs;
    if (xioctl(fd, DRM_IOCTL_MODE_GETRESOURCES, &res) < 0) { logf_("kms: GETRESOURCES: %s", strerror(errno)); goto fail; }
    if (res.count_connectors > 32) res.count_connectors = 32;
    if (res.count_crtcs > 32) res.count_crtcs = 32;

    for (uint32_t c = 0; c < res.count_connectors && !kms.crtc; c++) {
        struct drm_mode_get_connector gc = {.connector_id = conns[c]};
        if (xioctl(fd, DRM_IOCTL_MODE_GETCONNECTOR, &gc) < 0) continue;   /* probes the modes */
        if (gc.connection != 1 || !gc.count_modes) {
            logf_("kms: connector %u (%s): %s, %u modes", conns[c], conn_type(gc.connector_type),
                  gc.connection == 1 ? "connected" : "not connected", gc.count_modes);
            continue;
        }
        uint32_t nm = gc.count_modes, ne = gc.count_encoders;
        struct drm_mode_modeinfo *modes = calloc(nm, sizeof *modes);
        uint32_t *cencs = calloc(ne ? ne : 1, sizeof *cencs);
        if (!modes || !cencs) { free(modes); free(cencs); continue; }
        struct drm_mode_get_connector g2 = {.connector_id = conns[c], .count_modes = nm, .modes_ptr = (uintptr_t)modes,
                                            .count_encoders = ne, .encoders_ptr = (uintptr_t)cencs};
        if (xioctl(fd, DRM_IOCTL_MODE_GETCONNECTOR, &g2) < 0) { free(modes); free(cencs); continue; }
        if (g2.count_modes < nm) nm = g2.count_modes;
        if (g2.count_encoders < ne) ne = g2.count_encoders;
        if (!nm) { free(modes); free(cencs); continue; }
        int m = 0;
        for (uint32_t i = 0; i < nm; i++) if (modes[i].type & DRM_MODE_TYPE_PREFERRED) { m = (int)i; break; }
        kms.mode = modes[m];

        /* The CRTC: the one already driving this connector, else the first one an encoder can use. */
        uint32_t crtc = 0;
        if (g2.encoder_id) {
            struct drm_mode_get_encoder ge = {.encoder_id = g2.encoder_id};
            if (xioctl(fd, DRM_IOCTL_MODE_GETENCODER, &ge) == 0) crtc = ge.crtc_id;
        }
        for (uint32_t e = 0; e < ne && !crtc; e++) {
            struct drm_mode_get_encoder ge = {.encoder_id = cencs[e]};
            if (xioctl(fd, DRM_IOCTL_MODE_GETENCODER, &ge) < 0) continue;
            for (uint32_t k = 0; k < res.count_crtcs && !crtc; k++) if (ge.possible_crtcs & (1u << k)) crtc = crtcs[k];
        }
        free(modes); free(cencs);
        if (!crtc) { logf_("kms: connector %u: no usable CRTC", conns[c]); continue; }
        kms.crtc = crtc; kms.conn = conns[c];
        logf_("kms: %s (%s), connector %u (%s), CRTC %u, mode %s %ux%u@%u", path, drv, kms.conn,
              conn_type(gc.connector_type), kms.crtc, kms.mode.name, kms.mode.hdisplay, kms.mode.vdisplay, kms.mode.vrefresh);
    }
    if (!kms.crtc) { logf_("kms: %s (%s): no connected display", path, drv); goto fail; }
    kms.w = kms.mode.hdisplay; kms.h = kms.mode.vdisplay;

    for (int b = 0; b < 2; b++) {
        struct drm_mode_create_dumb cd = {.width = (uint32_t)kms.w, .height = (uint32_t)kms.h, .bpp = 32};
        if (xioctl(fd, DRM_IOCTL_MODE_CREATE_DUMB, &cd) < 0) { logf_("kms: CREATE_DUMB: %s", strerror(errno)); goto fail; }
        kms.handle[b] = cd.handle; kms.pitch = cd.pitch; kms.size = cd.size;
        struct drm_mode_fb_cmd fc = {.width = (uint32_t)kms.w, .height = (uint32_t)kms.h, .pitch = cd.pitch,
                                     .bpp = 32, .depth = 24, .handle = cd.handle};   /* XRGB8888 = BGRX in memory */
        if (xioctl(fd, DRM_IOCTL_MODE_ADDFB, &fc) < 0) { logf_("kms: ADDFB: %s", strerror(errno)); goto fail; }
        kms.fb_id[b] = fc.fb_id;
        struct drm_mode_map_dumb md = {.handle = cd.handle};
        if (xioctl(fd, DRM_IOCTL_MODE_MAP_DUMB, &md) < 0) { logf_("kms: MAP_DUMB: %s", strerror(errno)); goto fail; }
        kms.map[b] = mmap(NULL, kms.size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, (off_t)md.offset);
        if (kms.map[b] == MAP_FAILED) { kms.map[b] = NULL; logf_("kms: mmap: %s", strerror(errno)); goto fail; }
        memset(kms.map[b], 0, kms.size);
    }
    struct drm_mode_crtc sc = {.set_connectors_ptr = (uintptr_t)&kms.conn, .count_connectors = 1,
                               .crtc_id = kms.crtc, .fb_id = kms.fb_id[0], .mode_valid = 1, .mode = kms.mode};
    if (xioctl(fd, DRM_IOCTL_MODE_SETCRTC, &sc) < 0) { logf_("kms: SETCRTC: %s", strerror(errno)); goto fail; }
    kms.cur = 0;

    /* 320x240 shown as it is (centred on a larger mode); a portrait 240x320
     * mode is turned a quarter, unless --rotate says otherwise. */
    if (!strcmp(opt_rotate, "auto")) kms.rot = (kms.w < W && kms.h >= W && kms.w >= H) ? 90 : 0;
    else kms.rot = atoi(opt_rotate);
    if (kms.rot != 0 && kms.rot != 90 && kms.rot != 180 && kms.rot != 270) kms.rot = 0;
    logf_("kms: pitch %u, rotation %d", kms.pitch, kms.rot);
    return 0;
fail:
    kms_close();
    memset(&kms, 0, sizeof kms); kms.fd = -1;
    return -1;
}

static void display_open(void) {
    if (opt_dri) { if (kms_open(opt_dri) == 0) return; }
    else {
        fb_fd = open(opt_fb, O_WRONLY | O_CLOEXEC);
        if (fb_fd >= 0) return;
        int e = errno;
        for (int i = 0; i < 8; i++) {
            char p[32]; snprintf(p, sizeof p, "/dev/dri/card%d", i);
            if (kms_open(p) == 0) { logf_("%s: %s, using DRM/KMS", opt_fb, strerror(e)); return; }
        }
        logf_("cannot open %s: %s", opt_fb, strerror(e));
    }
    logf_("no display found (menu not visible)");
}

static void display_close(void) {
    if (fb_fd >= 0) close(fb_fd);
    fb_fd = -1;
    if (kms.fd >= 0) {
        kms_wait_flip(100);
        if (kms.flips) logf_("kms: %d page flips, %.1f ms on average, %.1f ms at most", kms.flips,
                             kms.flip_sum / kms.flips * 1000, kms.flip_max * 1000);
        if (kms.parts) logf_("kms: %d partial updates (%d rows on average), %.1f ms on average, %.1f ms at most",
                             kms.parts, kms.part_rows / kms.parts, kms.part_sum / kms.parts * 1000, kms.part_max * 1000);
        kms_close();
    }
}

/* Copies the rows sy0..sy1-1 of fb[] into buffer b, turned and centred as
 * the mode needs; *bb gets the rectangle they cover on the screen. */
static void kms_copy(int b, int sy0, int sy1, struct drm_clip_rect *bb) {
    int vw = (kms.rot == 90 || kms.rot == 270) ? H : W, vh = (kms.rot == 90 || kms.rot == 270) ? W : H;
    int ox = kms.w > vw ? (kms.w - vw) / 2 : 0, oy = kms.h > vh ? (kms.h - vh) / 2 : 0;
    int x0 = kms.w, y0 = kms.h, x1 = 0, y1 = 0;
    uint8_t *base = kms.map[b];
    for (int sy = sy0; sy < sy1; sy++)
        for (int sx = 0; sx < W; sx++) {
            int dx, dy;
            switch (kms.rot) {
            case 90:  dx = H - 1 - sy; dy = sx;         break;
            case 180: dx = W - 1 - sx; dy = H - 1 - sy; break;
            case 270: dx = sy;         dy = W - 1 - sx; break;
            default:  dx = sx;         dy = sy;
            }
            dx += ox; dy += oy;
            if (dx >= kms.w || dy >= kms.h) continue;
            ((uint32_t *)(base + (size_t)dy * kms.pitch))[dx] = fb[sy * W + sx] & 0xffffff;
            if (dx < x0) x0 = dx;
            if (dx >= x1) x1 = dx + 1;
            if (dy < y0) y0 = dy;
            if (dy >= y1) y1 = dy + 1;
        }
    if (x1 <= x0 || y1 <= y0) x0 = y0 = x1 = y1 = 0;
    *bb = (struct drm_clip_rect){(unsigned short)x0, (unsigned short)y0, (unsigned short)x1, (unsigned short)y1};
}

static void kms_present(void) {
    int b = kms.method == 0 ? !kms.cur : kms.cur;
    kms_wait_flip(100);             /* buffer b may still be on screen until the last flip is done */
    struct drm_clip_rect bb;
    kms_copy(b, 0, H, &bb);
    if (kms.method == 0) {
        struct drm_mode_crtc_page_flip pf = {.crtc_id = kms.crtc, .fb_id = kms.fb_id[b], .flags = DRM_MODE_PAGE_FLIP_EVENT};
        double t0 = now_s();
        if (xioctl(kms.fd, DRM_IOCTL_MODE_PAGE_FLIP, &pf) == 0) { kms.pending = 1; kms.cur = b; kms.flip_t0 = t0; return; }
        logf_("kms: PAGE_FLIP: %s, trying DIRTYFB", strerror(errno));
        kms.method = 1;
        memcpy(kms.map[kms.cur], kms.map[b], kms.size);   /* draw on the buffer on screen from now on */
    }
    if (kms.method == 1) {
        struct drm_clip_rect clip = {0, 0, (unsigned short)kms.w, (unsigned short)kms.h};
        struct drm_mode_fb_dirty_cmd dc = {.fb_id = kms.fb_id[kms.cur], .num_clips = 1, .clips_ptr = (uintptr_t)&clip};
        if (xioctl(kms.fd, DRM_IOCTL_MODE_DIRTYFB, &dc) == 0) return;
        logf_("kms: DIRTYFB: %s, using SETCRTC", strerror(errno));
        kms.method = 2;
    }
    struct drm_mode_crtc sc = {.set_connectors_ptr = (uintptr_t)&kms.conn, .count_connectors = 1,
                               .crtc_id = kms.crtc, .fb_id = kms.fb_id[kms.cur], .mode_valid = 1, .mode = kms.mode};
    if (xioctl(kms.fd, DRM_IOCTL_MODE_SETCRTC, &sc) < 0) logf_("kms: SETCRTC: %s", strerror(errno));
}

static void present(void) {
    if (kms.fd >= 0) { kms_present(); return; }
    static uint8_t out[FRAME_BYTES];
    for (int i = 0; i < W * H; i++) {
        uint32_t p = fb[i];
        out[i * 4] = p & 255; out[i * 4 + 1] = p >> 8 & 255; out[i * 4 + 2] = p >> 16 & 255; out[i * 4 + 3] = 0;
    }
    if (fb_fd < 0) return;
    if (lseek(fb_fd, 0, SEEK_SET) < 0 && errno != ESPIPE) return;
    size_t done = 0;
    while (done < FRAME_BYTES) {
        ssize_t n = write(fb_fd, out + done, FRAME_BYTES - done);
        if (n <= 0) { if (n < 0 && errno == EINTR) continue; break; }
        done += (size_t)n;
    }
}

/* Shows the rows y0..y1-1 of fb[] that changed since the last frame. On an
 * SPI panel a whole frame takes tens of milliseconds to send, so where the
 * driver takes DIRTYFB with a clip, only those rows are drawn, on the buffer
 * on screen, and sent. Otherwise, or on /dev/fb0, the whole frame is shown. */
static void present_rows(int y0, int y1) {
    if (kms.fd < 0 || !kms.partial || y0 >= y1) { present(); return; }
    kms_wait_flip(100);
    struct drm_clip_rect bb;
    kms_copy(kms.cur, y0 < 0 ? 0 : y0, y1 > H ? H : y1, &bb);
    if (bb.x2 <= bb.x1) return;
    struct drm_mode_fb_dirty_cmd dc = {.fb_id = kms.fb_id[kms.cur], .num_clips = 1, .clips_ptr = (uintptr_t)&bb};
    double t0 = now_s();
    if (xioctl(kms.fd, DRM_IOCTL_MODE_DIRTYFB, &dc) < 0) {
        logf_("kms: partial updates refused (DIRTYFB: %s), drawing whole frames", strerror(errno));
        kms.partial = 0;
        present();
        return;
    }
    double d = now_s() - t0;
    kms.partial = 1; kms.parts++; kms.part_rows += y1 - y0; kms.part_sum += d;
    if (d > kms.part_max) kms.part_max = d;
}

/* ------------------------------------------------------------------ splash */
/* One frame of the splash: the first `rows` lines of the image, the rest in
 * its background colour, and a 2-line "beam" at the edge, as an old CRT
 * drawing the picture. */
#define SPLASH_FADE 0.15    /* seconds the scan line takes to fade, once the logo is whole */
/* bands: the logo appears in steps, with a glowing scan line (SPLASH_BEAM) at
 * the edge, which fades out at the bottom. */
static void splash_frame_bands(const uint32_t *img, int rows, int beam_a) {
    uint32_t bg = img[0];
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++) fb[y * W + x] = y < rows ? img[y * W + x] : bg;
    if (beam_a <= 0) return;
    int y0 = rows < H - 3 ? rows : H - 3;
    for (int d = -12; d <= 14; d++) {
        int y = y0 + d;
        if (y < 0 || y >= H) continue;
        int a = d >= 0 && d < 3 ? 255 : (int)(150.0 * exp(-(double)((d < 0 ? -d : d - 2) * (d < 0 ? -d : d - 2)) / 32.0));
        a = a * beam_a / 255;
        for (int x = 0; x < W; x++) blend_px(x, y, th.splash_beam, a);
    }
}
static void splash_frame(const uint32_t *img, int rows) {
    uint32_t bg = img[0];
    int lum = ((bg >> 16 & 255) * 3 + (bg >> 8 & 255) * 6 + (bg & 255)) / 10;
    uint32_t beam = lum > 128 ? 0x000000 : 0xffffff;
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++) fb[y * W + x] = y < rows ? img[y * W + x] : bg;
    for (int y = rows; y < rows + 2 && y < H; y++)
        for (int x = 0; x < W; x++) { fb[y * W + x] = img[y * W + x]; blend_px(x, y, beam, 110); }
}

static int midi_feed(uint8_t b, int *go);
/* Shows the splash for opt_splash_time seconds. Turning or pushing the
 * encoder, or pressing POWER, skips it (without browsing or starting). */
static void splash(int midi, int pwr) {
    if (!strcmp(opt_splash, "off") || !opt_splash[0] || strchr(opt_splash, '/') || opt_splash_time <= 0) return;
    char path[1100];
    snprintf(path, sizeof path, "%s/sampleboot/splash-%s.png", opt_autorun, opt_splash);
    if (!is_file(path, NULL)) { logf_("splash: %s not found", path); return; }
    uint32_t *img = load_image(path);
    if (!img) return;
    double reveal_end = SPLASH_REVEAL + (opt_splash_bands ? SPLASH_FADE : 0);
    double t0 = now_s(), total = opt_splash_time > reveal_end ? opt_splash_time : reveal_end;
    int frames = 0, skipped = 0, shown = -1, shown_a = -1;
    for (;;) {
        double t = now_s() - t0;
        int rows, a = 0;
        if (opt_splash_bands) {
            int step = t >= SPLASH_REVEAL ? SPLASH_BANDS : (int)(t / SPLASH_REVEAL * SPLASH_BANDS);
            rows = H * step / SPLASH_BANDS;
            a = t < SPLASH_REVEAL ? 255 : t < reveal_end ? (int)(255 * (1 - (t - SPLASH_REVEAL) / SPLASH_FADE)) : 0;
            if (a < 0) a = 0;
            if (rows != shown || a != shown_a) { splash_frame_bands(img, rows, a); present(); frames++; shown = rows; shown_a = a; }
        } else {
            rows = t >= SPLASH_REVEAL ? H : (int)(t / SPLASH_REVEAL * H);
            if (rows != shown) {
                splash_frame(img, rows);
                /* Only the band drawn since the last frame changed, with the beam
                 * below it (the old beam is under the new band). */
                if (shown < 0) present(); else present_rows(shown, rows + 2);
                frames++; shown = rows;
            }
        }
        if (t >= total) break;
        int wait = t < reveal_end ? 15 : (int)((total - t) * 1000) + 1;
        struct pollfd p[2]; int np = 0;
        if (midi >= 0) { p[np].fd = midi; p[np].events = POLLIN; np++; }
        if (pwr >= 0) { p[np].fd = pwr; p[np].events = POLLIN; np++; }
        if (poll(p, (nfds_t)np, wait) <= 0) continue;
        for (int k = 0; k < np; k++) {
            if (!(p[k].revents & POLLIN)) continue;
            if (p[k].fd == midi) {
                uint8_t buf[256]; int push = 0, steps = 0;
                ssize_t n = read(midi, buf, sizeof buf);
                for (ssize_t j = 0; j < n; j++) steps += midi_feed(buf[j], &push);
                if (steps || push) skipped = 1;
            } else {
                struct input_event ev[16];
                ssize_t n = read(pwr, ev, sizeof ev);
                for (ssize_t j = 0; j < n / (ssize_t)sizeof ev[0]; j++)
                    if (ev[j].type == EV_KEY && ev[j].code == KEY_POWER && ev[j].value == 1) skipped = 1;
            }
        }
        if (skipped) break;
    }
    free(img);
    logf_("splash %s: %d frames, %.2f s%s", opt_splash, frames, now_s() - t0, skipped ? ", skipped" : "");
}

/* ------------------------------------------------------------------ input */
/* Card number of the ALSA card "Surface" (the MPC's control surface), or -1. */
static int surface_card(void) {
    FILE *f = fopen(opt_cards, "r");
    char line[256];
    int card = -1;
    while (f && fgets(line, sizeof line, f)) {
        int n; char id[64];
        if (sscanf(line, " %d [%63[^]]", &n, id) == 2) {
            char *e = id + strlen(id); while (e > id && e[-1] == ' ') *--e = 0;
            if (strcmp(id, "Surface") == 0 || strstr(line, "Control Surface")) { card = n; break; }
        }
    }
    if (f) fclose(f);
    return card;
}

static void surface_lights_off(int fd);
static int midi_write_all(int fd, const uint8_t *buf, size_t n);

static int open_surface_midi(void) {
    int card = surface_card();
    if (card < 0) { logf_("surface MIDI card not found"); return -1; }
    char path[512];
    for (int dev = 0; dev < 8; dev++) {
        snprintf(path, sizeof path, "%s/midiC%dD%d", opt_snd, card, dev);
        int fd = open(path, O_RDWR | O_NONBLOCK | O_CLOEXEC);
        if (fd >= 0) {
            /* position request (inMusic SysEx 0x42, product 0x5C): the surface answers
             * with CC 19 (Main Volume), 16-18, 20 and the wheel at their positions */
            static const uint8_t req[] = {0xf0, 0x47, 0x7f, 0x5c, 0x42, 0x00, 0x00, 0xf7};
            logf_("encoder: %s", path);
            surface_lights_off(fd);
            if (midi_write_all(fd, req, sizeof req)) logf_("encoder: position request not sent");
            return fd;
        }
        fd = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
        if (fd >= 0) { logf_("encoder: %s (read only, Main Volume unknown until moved)", path); return fd; }
    }
    logf_("cannot open the surface MIDI port of card %d: %s", card, strerror(errno));
    return -1;
}

static int open_power_button(void) {
    DIR *d = opendir(opt_input_class);
    struct dirent *e;
    int fd = -1;
    while (d && (e = readdir(d))) {
        if (strncmp(e->d_name, "event", 5) != 0) continue;
        char path[512], name[128];
        snprintf(path, sizeof path, "%s/%s/device/name", opt_input_class, e->d_name);
        read_line(path, name, sizeof name);
        if (strcmp(name, "rk805 pwrkey") != 0) continue;
        snprintf(path, sizeof path, "%s/%s", opt_input_dir, e->d_name);
        fd = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
        if (fd >= 0) logf_("power button: %s", path);
        break;
    }
    if (d) closedir(d);
    return fd;
}

/* Writes all of buf to the (non-blocking) MIDI port, waiting up to 1 s for room. */
static int midi_write_all(int fd, const uint8_t *buf, size_t n) {
    size_t done = 0;
    double until = now_s() + 1.0;
    while (done < n) {
        ssize_t w = write(fd, buf + done, n - done);
        if (w > 0) { done += (size_t)w; continue; }
        if (w < 0 && errno != EAGAIN && errno != EINTR) return -1;
        if (now_s() > until) return -1;
        struct pollfd p = {fd, POLLOUT, 0};
        poll(&p, 1, 50);
    }
    return 0;
}

/* Every light of the surface off, as sample-base's "led off": the app that
 * ran before (the stock app or an OS, with a project open) leaves its pad and
 * button lights on, and they would stay lit under the menu. The next app sets
 * its own. Messages from sample-base's measurements (docs/HARDWARE.md, Lights). */
static void surface_lights_off(int fd) {
    static const uint8_t buttons[] = {6, 7, 1, 0, 35, 9, 11, 75, 43, 74, 40, 36, 53, 73, 80, 81, 82};
    uint8_t buf[512];
    size_t n = 0;
    for (int i = 0; i <= 16; i++) {                      /* pads 1-16 and the fader light: black */
        const uint8_t m[] = {0xf0, 0x47, 0x7f, 0x5c, 0x65, 0x00, 0x04, (uint8_t)i, 0, 0, 0, 0xf7};
        memcpy(buf + n, m, sizeof m); n += sizeof m;
    }
    for (int cc = 57; cc <= 64; cc++) { buf[n++] = 0xb0; buf[n++] = (uint8_t)cc; buf[n++] = 0; }   /* pad banks A-H */
    for (int cc = 83; cc <= 84; cc++) { buf[n++] = 0xb0; buf[n++] = (uint8_t)cc; buf[n++] = 0; }   /* level meters */
    for (size_t i = 0; i < sizeof buttons; i++) { buf[n++] = 0xb0; buf[n++] = buttons[i]; buf[n++] = 0; }
    if (midi_write_all(fd, buf, n) == 0) logf_("surface lights off");
    else logf_("surface lights: could not send (%s)", strerror(errno));
}

enum { EV_NONE, EV_NEXT, EV_PREV, EV_GO };

/* MIDI parser state */
static int m_status, m_need, m_n, m_sysex;
static uint8_t m_d[2];
static int m_button;   /* a button above the screen pressed with SHIFT held: 1 left, 2 middle, 3 right */
static int m_opts;     /* SHIFT + wheel push: the options */
static int m_kref[3] = {-1, -1, -1}, m_kd[3];   /* K1-K3: last value, turned since the last loop (raw units) */
static int m_plain;    /* a button above the screen pressed without SHIFT: 1 left, 2 middle, 3 right */
static int m_pad[32], m_npad;   /* pads struck: keypad keys 0-15, top row first */
/* The pads' notes on channel 10, pad 1 to pad 16 (sample-base's measurements,
 * docs/HARDWARE.md). Pad 1 is at the bottom left, pad 13 at the top left. */
static const uint8_t pad_notes[16] = {37, 36, 42, 82, 40, 38, 46, 44, 48, 47, 45, 43, 49, 55, 51, 53};

/* Returns the number of steps (+ next, - previous) and sets *go. */
static int midi_feed(uint8_t b, int *go) {
    if (b >= 0xf8) return 0;                          /* realtime */
    if (b & 0x80) {
        if (b == 0xf0) { m_sysex = 1; m_status = 0; return 0; }
        m_sysex = 0;
        if (b < 0xf0) { m_status = b; m_need = ((b & 0xe0) == 0xc0) ? 1 : 2; m_n = 0; }
        else m_status = 0;
        return 0;
    }
    if (m_sysex || !m_status) return 0;
    m_d[m_n++] = b;
    if (m_n < m_need) return 0;
    m_n = 0;                                          /* running status kept */
    if ((m_status & 0xf0) == 0xb0 && m_d[0] == 19) {  /* Main Volume knob: CC 19, absolute */
        if (main_volume != m_d[1]) { main_volume = m_d[1]; }
        return 0;
    }
    if (m_status == 0xb0 && m_d[0] == 100) {          /* wheel: CC 100 ch 1 */
        if (m_d[1] > 0 && m_d[1] < 64) return m_d[1];
        if (m_d[1] >= 64) return m_d[1] - 128;
    } else if (m_status == 0x90 && m_d[0] == 111 && m_d[1] > 0) {        /* wheel push; with SHIFT: options */
        if (shift_held) m_opts = 1; else *go = 1;
    }
    if (m_status == 0xb0 && m_d[0] >= 16 && m_d[0] <= 18) {                /* K1-K3, absolute 0-127: how far they turn */
        int k = m_d[0] - 16;
        if (m_kref[k] >= 0) {                         /* the first value only takes hold of the knob */
            m_kd[k] += m_d[1] - m_kref[k];
            if (k_nev < (int)(sizeof k_ev / sizeof *k_ev) && m_d[1] != m_kref[k]) {
                k_ev[k_nev].k = (unsigned char)k; k_ev[k_nev].from = (unsigned char)m_kref[k];
                k_ev[k_nev].to = (unsigned char)m_d[1]; k_nev++;
            }
        }
        m_kref[k] = m_d[1];
        return 0;
    }
    if ((m_status == 0x90 || m_status == 0x80) && m_d[0] == 49)        /* SHIFT, held */
        shift_held = m_status == 0x90 && m_d[1] > 0;
    else if (m_status == 0x90 && m_d[1] > 0 && m_d[0] >= 12 && m_d[0] <= 14) {
        if (shift_held) m_button = m_d[0] - 11;       /* the three buttons above the screen */
        else m_plain = m_d[0] - 11;
    } else if (m_status == 0x99 && m_d[1] > 0) {      /* a pad struck */
        for (int i = 0; i < 16; i++)
            if (pad_notes[i] == m_d[0] && m_npad < 32) m_pad[m_npad++] = (3 - i / 4) * 4 + i % 4;
    }
    return 0;
}

/* Exit 0 if another process has the surface MIDI port open (any OS running
 * on the MPC reads the surface, whatever its process is called), 1 if not,
 * 2 if the port cannot be found. Compares device numbers, not paths. */
static int surface_busy(void) {
    int card = surface_card();
    if (card < 0) return 2;
    dev_t devs[8]; int nd = 0;
    char path[512];
    for (int dev = 0; dev < 8; dev++) {
        struct stat st;
        snprintf(path, sizeof path, "%s/midiC%dD%d", opt_snd, card, dev);
        if (stat(path, &st) == 0) devs[nd++] = st.st_rdev;
    }
    if (!nd) return 2;
    pid_t self = getpid();
    DIR *proc = opendir("/proc");
    struct dirent *p;
    while (proc && (p = readdir(proc))) {
        if (!isdigit((unsigned char)p->d_name[0]) || atoi(p->d_name) == self) continue;
        char fdd[300];
        snprintf(fdd, sizeof fdd, "/proc/%s/fd", p->d_name);
        DIR *fds = opendir(fdd);
        struct dirent *f;
        while (fds && (f = readdir(fds))) {
            if (f->d_name[0] == '.') continue;
            char fp[600]; struct stat st;
            snprintf(fp, sizeof fp, "%s/%s", fdd, f->d_name);
            if (stat(fp, &st) != 0 || !S_ISCHR(st.st_mode)) continue;
            for (int k = 0; k < nd; k++)
                if (st.st_rdev == devs[k]) {
                    char comm[64] = "", cp[300];
                    snprintf(cp, sizeof cp, "/proc/%s/comm", p->d_name);
                    read_line(cp, comm, sizeof comm);
                    printf("%s %s\n", p->d_name, comm);
                    closedir(fds); closedir(proc);
                    return 0;
                }
        }
        if (fds) closedir(fds);
    }
    if (proc) closedir(proc);
    return 1;
}

/* ------------------------------------------------------------------ audio */
/* Countdown beeps through the I2S card (AK4558: headphones, line out,
 * speaker), with plain ALSA kernel ioctls, no alsa-lib.
 *
 * The codec clicks when it powers up or changes rate. When the menu starts,
 * the stock app has just closed its 44.1 kHz stream and the kernel keeps the
 * codec powered for 5 s (pmdown_time). So the stream is opened at once, at
 * the rate the codec already runs at, and kept open with silence until the
 * menu ends: no power-up, no rate change, no click. If opening fails, the
 * menu simply stays silent. */
#define PCM_PERIOD 512
static int pcm_fd = -1;
static unsigned pcm_rate = 44100;
static pthread_mutex_t beep_mx = PTHREAD_MUTEX_INITIALIZER;
static double beep_freq, beep_amp;
static int beep_len, beep_pos = -1;
static volatile int audio_stop;
static volatile unsigned long audio_frames, audio_errors;
static volatile int audio_last_errno;
static int audio_card_no = -1;

static void hw_mask(struct snd_pcm_hw_params *p, int n, unsigned bit) {
    struct snd_mask *m = &p->masks[n - SNDRV_PCM_HW_PARAM_FIRST_MASK];
    memset(m->bits, 0, sizeof m->bits);
    m->bits[bit >> 5] |= 1u << (bit & 31);
}
static void hw_int(struct snd_pcm_hw_params *p, int n, unsigned v) {
    struct snd_interval *i = &p->intervals[n - SNDRV_PCM_HW_PARAM_FIRST_INTERVAL];
    i->min = i->max = v; i->integer = 1;
}

static int find_card(const char *want) {
    FILE *f = fopen(opt_cards, "r");
    char line[256]; int card = -1;
    while (f && fgets(line, sizeof line, f)) {
        int n; char id[64];
        if (sscanf(line, " %d [%63[^]]", &n, id) == 2) {
            char *e = id + strlen(id); while (e > id && e[-1] == ' ') *--e = 0;
            if (strcmp(id, want) == 0) { card = n; break; }
        }
    }
    if (f) fclose(f);
    return card;
}

static int audio_open(void) {
    int card = audio_card_no;
    char path[512];
    snprintf(path, sizeof path, "%s/pcmC%dD0p", opt_snd, card);
    int fd = open(path, O_WRONLY | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0) { logf_("audio: cannot open %s: %s, no beeps", path, strerror(errno)); return -1; }
    fcntl(fd, F_SETFL, fcntl(fd, F_GETFL) & ~O_NONBLOCK);
    struct snd_pcm_hw_params hp;
    memset(&hp, 0, sizeof hp);
    for (int n = 0; n <= SNDRV_PCM_HW_PARAM_LAST_MASK - SNDRV_PCM_HW_PARAM_FIRST_MASK; n++)
        memset(hp.masks[n].bits, 0xff, sizeof hp.masks[n].bits);
    for (int n = 0; n <= SNDRV_PCM_HW_PARAM_LAST_INTERVAL - SNDRV_PCM_HW_PARAM_FIRST_INTERVAL; n++) {
        hp.intervals[n].min = 0; hp.intervals[n].max = ~0u;
    }
    hp.rmask = ~0u; hp.cmask = 0; hp.info = ~0u;
    hw_mask(&hp, SNDRV_PCM_HW_PARAM_ACCESS, SNDRV_PCM_ACCESS_RW_INTERLEAVED);
    hw_mask(&hp, SNDRV_PCM_HW_PARAM_FORMAT, SNDRV_PCM_FORMAT_S32_LE);
    hw_mask(&hp, SNDRV_PCM_HW_PARAM_SUBFORMAT, SNDRV_PCM_SUBFORMAT_STD);
    hw_int(&hp, SNDRV_PCM_HW_PARAM_SAMPLE_BITS, 32);
    hw_int(&hp, SNDRV_PCM_HW_PARAM_FRAME_BITS, 64);
    hw_int(&hp, SNDRV_PCM_HW_PARAM_CHANNELS, 2);
    hw_int(&hp, SNDRV_PCM_HW_PARAM_RATE, pcm_rate);
    hw_int(&hp, SNDRV_PCM_HW_PARAM_PERIOD_SIZE, PCM_PERIOD);
    hw_int(&hp, SNDRV_PCM_HW_PARAM_PERIODS, 4);
    if (ioctl(fd, SNDRV_PCM_IOCTL_HW_PARAMS, &hp) < 0) {
        logf_("audio: hw params refused (%s), no beeps", strerror(errno)); close(fd); return -1;
    }
    unsigned long buffer = PCM_PERIOD * 4;
    struct snd_pcm_sw_params sp;
    memset(&sp, 0, sizeof sp);
    sp.tstamp_mode = SNDRV_PCM_TSTAMP_NONE;
    sp.period_step = 1;
    sp.avail_min = PCM_PERIOD;
    sp.start_threshold = PCM_PERIOD * 2;
    sp.stop_threshold = buffer;
    sp.boundary = buffer;
    while (sp.boundary * 2 <= (unsigned long)(~0ul >> 1) - buffer) sp.boundary *= 2;
    if (ioctl(fd, SNDRV_PCM_IOCTL_SW_PARAMS, &sp) < 0 || ioctl(fd, SNDRV_PCM_IOCTL_PREPARE) < 0) {
        logf_("audio: sw params/prepare refused (%s), no beeps", strerror(errno)); close(fd); return -1;
    }
    logf_("audio: %s, %u Hz, beep volume %d", path, pcm_rate, opt_beep);
    return fd;
}

static void *audio_thread(void *arg) {
    (void)arg;
    static int32_t buf[PCM_PERIOD * 2];
    while (!audio_stop) {
        pthread_mutex_lock(&beep_mx);
        for (int i = 0; i < PCM_PERIOD; i++) {
            double v = 0;
            if (beep_pos >= 0 && beep_pos < beep_len) {
                int fade = (int)(pcm_rate / 200);                     /* 5 ms in and out: no click */
                double env = 1.0;
                if (beep_pos < fade) env = (double)beep_pos / fade;
                if (beep_len - beep_pos < fade) env = (double)(beep_len - beep_pos) / fade;
                v = beep_amp * env * sin(2 * M_PI * beep_freq * beep_pos / pcm_rate);
                beep_pos++;
            }
            buf[2 * i] = buf[2 * i + 1] = (int32_t)(v * 2147483647.0);
        }
        pthread_mutex_unlock(&beep_mx);
        struct snd_xferi x = {0, buf, PCM_PERIOD};
        while (!audio_stop && ioctl(pcm_fd, SNDRV_PCM_IOCTL_WRITEI_FRAMES, &x) < 0) {
            audio_errors++; audio_last_errno = errno;
            if (errno == EPIPE || errno == ESTRPIPE) { ioctl(pcm_fd, SNDRV_PCM_IOCTL_PREPARE); continue; }
            if (errno == EINTR || errno == EAGAIN) continue;
            if (!audio_stop) logf_("audio: write failed: %s, stream stopped", strerror(errno));
            audio_stop = 1;
        }
        if (!audio_stop) audio_frames += PCM_PERIOD;
    }
    return NULL;
}

/* ---- mixer: the built-in speaker ----
 * The stock app switches 'Builtin Speaker Switch' on while it runs and off
 * when it closes, so the menu would beep into nothing without headphones or
 * line out. With no jack plugged, the menu switches the speaker on (the stream
 * is already running, so the amplifier does not start on a powering codec)
 * and puts the switch back before the next app starts. */
static int ctl_fd = -1, spk_numid = -1, spk_orig = -1;

static int ctl_find(const char *name, int *value) {     /* numid, or -1 */
    struct snd_ctl_elem_list l;
    memset(&l, 0, sizeof l);
    if (ioctl(ctl_fd, SNDRV_CTL_IOCTL_ELEM_LIST, &l) < 0 || !l.count) return -1;
    struct snd_ctl_elem_id *ids = calloc(l.count, sizeof *ids);
    if (!ids) return -1;
    l.space = l.count; l.pids = ids;
    int numid = -1;
    if (ioctl(ctl_fd, SNDRV_CTL_IOCTL_ELEM_LIST, &l) == 0)
        for (unsigned i = 0; i < l.used; i++)
            if (strcmp((char *)ids[i].name, name) == 0) {
                struct snd_ctl_elem_value v;
                memset(&v, 0, sizeof v);
                v.id = ids[i];
                if (ioctl(ctl_fd, SNDRV_CTL_IOCTL_ELEM_READ, &v) == 0) { numid = (int)ids[i].numid; *value = (int)v.value.integer.value[0]; }
                break;
            }
    free(ids);
    return numid;
}

static int ctl_set(int numid, int value) {
    struct snd_ctl_elem_value v;
    memset(&v, 0, sizeof v);
    v.id.numid = (unsigned)numid;
    if (ioctl(ctl_fd, SNDRV_CTL_IOCTL_ELEM_READ, &v) < 0) return -1;
    v.value.integer.value[0] = value;
    return ioctl(ctl_fd, SNDRV_CTL_IOCTL_ELEM_WRITE, &v);
}

/* ---- codec state (sysfs/debugfs, as documented by sample-base) ----
 * The AK4558's DAPM bias ("PM State" in the link's dapm_widget) tells whether
 * the codec is powered; its master clock (debugfs, 512 fs) tells the rate it
 * is set for. Opening the stream at the rate of a powered codec changes
 * nothing; opening it on a codec that is off powers it up, and the speaker's
 * amplifier would play the outputs settling as a click, so the speaker is
 * held off until they have settled (the jacks are behind the board's mute,
 * which opens 1 s after power-up on its own). */
static const char *opt_sys = "/sys", *opt_clk = "/sys/kernel/debug/clk/i2s1_mclkout_tx/clk_rate";

static void read_small(const char *path, char *out, size_t n) {
    out[0] = 0;
    int fd = open(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0) return;
    ssize_t r = read(fd, out, n - 1);
    close(fd);
    out[r > 0 ? r : 0] = 0;
}

/* 1 powered, 0 off, -1 unknown */
static int codec_powered(int card) {
    char dir[512];
    snprintf(dir, sizeof dir, "%s/class/sound/card%d/device", opt_sys, card);
    DIR *d = opendir(dir);
    struct dirent *e;
    int state = -1;
    while (d && (e = readdir(d))) {
        if (e->d_name[0] == '.') continue;
        char p[1024], text[4096];
        snprintf(p, sizeof p, "%s/%s/dapm_widget", dir, e->d_name);
        read_small(p, text, sizeof text);
        char *at = NULL, *q = text;
        while ((q = strstr(q, "PM State: "))) { at = q; q += 10; }
        if (!at) continue;
        at += 10;
        state = (!strncmp(at, "On", 2) || !strncmp(at, "Prepare", 7) || !strncmp(at, "Standby", 7)) ? 1 : 0;
        break;
    }
    if (d) closedir(d);
    return state;
}

/* the standard rate the master clock is set for, 0 if unknown */
static unsigned codec_rate(void) {
    static const unsigned rates[] = {44100, 48000, 88200, 96000, 32000, 22050, 24000, 16000};
    char t[64];
    read_small(opt_clk, t, sizeof t);
    double fs = strtod(t, NULL) / 512;
    for (unsigned i = 0; i < sizeof rates / sizeof rates[0]; i++)
        if (fabs(fs - rates[i]) <= rates[i] * 0.0005) return rates[i];
    return 0;
}

/* Speaker policy: on with nothing in the headphone and line-out jacks, off
 * with something plugged (no beeps in the room while wearing headphones).
 * spk_held: off for a codec power-up until spk_until. */
static int spk_held, spk_now = -1;
static double spk_until;

static void speaker_apply(int on, const char *why) {
    if (spk_numid < 0 || spk_now == on) return;
    if (ctl_set(spk_numid, on) == 0) { spk_now = on; logf_("audio: speaker %s (%s)", on ? "on" : "off", why); }
    else logf_("audio: cannot switch the speaker: %s", strerror(errno));
}

static int jacks_plugged(void) {
    int hp = 0, lo = 0;
    ctl_find("Headphones Jack", &hp);
    ctl_find("Line Out Jack", &lo);
    return hp || lo;
}

/* called from the menu loop: end of the power-up hold, plugging and unplugging */
static void speaker_poll(void) {
    if (ctl_fd < 0 || spk_numid < 0) return;
    if (spk_held) {
        if (now_s() < spk_until) return;
        spk_held = 0;
    }
    int want = !jacks_plugged();
    speaker_apply(want, want ? "no headphones or line out" : "headphones or line out plugged");
}

static void speaker_restore(void) {
    if (spk_numid >= 0 && spk_orig >= 0 && spk_now != spk_orig) {
        if (ctl_set(spk_numid, spk_orig) == 0) logf_("audio: speaker back %s", spk_orig ? "on" : "off");
        else logf_("audio: cannot restore the speaker switch: %s", strerror(errno));
    }
    if (ctl_fd >= 0) { close(ctl_fd); ctl_fd = -1; }
}

/* ---- codec volume ramp (no click when the stock app is stopped) ----
 * Stopping the stock app cuts its output, scaled by its Main Volume, and the
 * jacks and speaker click. Before the start-up script stops it, "--volume-down"
 * lowers the codec's 'Playback Volume' to 0 in small steps and keeps the old
 * values in <state>/volume; once the menu's own (silent) stream runs, the
 * values come back the same way. "--volume-restore" puts them back at once,
 * for the script's error paths. */
static int vol_open(int *numid, long cur[2], unsigned *count) {
    int card = find_card("I2S");
    if (card < 0) return -1;
    char path[512];
    snprintf(path, sizeof path, "%s/controlC%d", opt_snd, card);
    int fd = open(path, O_RDWR | O_CLOEXEC);
    if (fd < 0) return -1;
    struct snd_ctl_elem_list l; memset(&l, 0, sizeof l);
    *numid = -1;
    if (ioctl(fd, SNDRV_CTL_IOCTL_ELEM_LIST, &l) == 0 && l.count) {
        struct snd_ctl_elem_id *ids = calloc(l.count, sizeof *ids);
        l.space = l.count; l.pids = ids;
        if (ids && ioctl(fd, SNDRV_CTL_IOCTL_ELEM_LIST, &l) == 0)
            for (unsigned i = 0; i < l.used; i++)
                if (strcmp((char *)ids[i].name, "Playback Volume") == 0) { *numid = (int)ids[i].numid; break; }
        free(ids);
    }
    struct snd_ctl_elem_info inf; memset(&inf, 0, sizeof inf);
    inf.id.numid = (unsigned)*numid;
    struct snd_ctl_elem_value v; memset(&v, 0, sizeof v);
    v.id.numid = (unsigned)*numid;
    if (*numid < 0 || ioctl(fd, SNDRV_CTL_IOCTL_ELEM_INFO, &inf) < 0 || ioctl(fd, SNDRV_CTL_IOCTL_ELEM_READ, &v) < 0) {
        close(fd); return -1;
    }
    *count = inf.count > 2 ? 2 : inf.count;
    for (unsigned k = 0; k < *count; k++) cur[k] = v.value.integer.value[k];
    return fd;
}

static void vol_write(int fd, int numid, const long val[2], unsigned count) {
    struct snd_ctl_elem_value v; memset(&v, 0, sizeof v);
    v.id.numid = (unsigned)numid;
    if (ioctl(fd, SNDRV_CTL_IOCTL_ELEM_READ, &v) < 0) return;
    for (unsigned k = 0; k < count; k++) v.value.integer.value[k] = val[k];
    ioctl(fd, SNDRV_CTL_IOCTL_ELEM_WRITE, &v);
}

/* Moves from 'from' to 'to' in about ms milliseconds. */
static void vol_ramp(int fd, int numid, const long from[2], const long to[2], unsigned count, int ms) {
    int steps = 40;
    for (int i = 1; i <= steps; i++) {
        long v[2];
        for (unsigned k = 0; k < count; k++) v[k] = from[k] + (to[k] - from[k]) * i / steps;
        vol_write(fd, numid, v, count);
        usleep((useconds_t)(ms * 1000 / steps));
    }
}

static int volume_down(void) {
    int numid; long cur[2] = {0, 0}, zero[2] = {0, 0}; unsigned count;
    char path[600];
    snprintf(path, sizeof path, "%s/volume", opt_state);
    FILE *f = fopen(path, "r");
    if (f) { fclose(f); logf_("volume: already lowered"); return 0; }   /* keep the first saved values */
    int fd = vol_open(&numid, cur, &count);
    if (fd < 0) { logf_("volume: 'Playback Volume' not found, not lowered"); return 1; }
    f = fopen(path, "w");
    if (!f) { logf_("volume: cannot write %s: %s, not lowered", path, strerror(errno)); close(fd); return 1; }
    fprintf(f, "%u %ld %ld\n", count, cur[0], cur[1]);
    fclose(f);
    vol_ramp(fd, numid, cur, zero, count, 200);
    logf_("volume: codec lowered from %ld,%ld to 0", cur[0], cur[1]);
    close(fd);
    return 0;
}

static int volume_restore(int ms) {
    char path[600];
    snprintf(path, sizeof path, "%s/volume", opt_state);
    FILE *f = fopen(path, "r");
    if (!f) return 0;
    unsigned c = 0; long want[2] = {0, 0};
    int ok = fscanf(f, "%u %ld %ld", &c, &want[0], &want[1]) == 3;
    fclose(f);
    int numid; long cur[2] = {0, 0}; unsigned count;
    int fd = vol_open(&numid, cur, &count);
    if (fd < 0 || !ok) { if (fd >= 0) close(fd); logf_("volume: cannot restore"); return 1; }
    if (ms > 0) vol_ramp(fd, numid, cur, want, count, ms);
    else vol_write(fd, numid, want, count);
    close(fd);
    unlink(path);
    logf_("volume: codec back to %ld,%ld", want[0], want[1]);
    return 0;
}

static void audio_start(void) {
    if (opt_beep <= 0) return;
    int card = find_card("I2S");
    if (card < 0) { logf_("audio: I2S card not found, no beeps"); return; }
    audio_card_no = card;
    char path[512];
    snprintf(path, sizeof path, "%s/controlC%d", opt_snd, card);
    if ((ctl_fd = open(path, O_RDWR | O_CLOEXEC)) >= 0) {
        int v = 0;
        spk_numid = ctl_find("Builtin Speaker Switch", &v);
        if (spk_numid >= 0) spk_orig = spk_now = v;
    } else logf_("audio: cannot open %s: %s", path, strerror(errno));

    int powered = codec_powered(card);
    unsigned rate = codec_rate();
    if (powered == 1 && rate) {
        pcm_rate = rate;
        logf_("audio: codec on at %u Hz, joining it", rate);
    } else {
        pcm_rate = 44100;
        logf_("audio: codec %s, powering it up at 44100 Hz with the speaker held off",
              powered == 0 ? "off" : powered == 1 ? "on at an unknown rate" : "state unknown");
        if (spk_numid >= 0) { speaker_apply(0, "held while the codec powers up"); spk_held = 1; spk_until = now_s() + 10; }
    }
    if ((pcm_fd = audio_open()) < 0) { spk_held = 0; speaker_restore(); return; }
    pthread_t fwt;
    if (pthread_create(&fwt, NULL, audio_thread, NULL) == 0) pthread_detach(fwt);
    else { close(pcm_fd); pcm_fd = -1; spk_held = 0; speaker_restore(); return; }
    usleep(60000);                                   /* the stream starts after 2 periods */
    if (spk_held) spk_until = now_s() + 1.1;         /* outputs settle, the board mute opens */
    speaker_poll();
    volume_restore(250);    /* the stream plays silence: bring the codec volume back */
}

static void audio_end(void) {      /* before leaving: the next app needs the card */
    if (pcm_fd < 0) return;
    logf_("audio: closing after %lu frames, %lu write errors", audio_frames, audio_errors);
    speaker_restore();      /* amplifier off while the stream still plays silence */
    usleep(20000);
    audio_stop = 1;
    ioctl(pcm_fd, SNDRV_PCM_IOCTL_DROP);
    usleep(20000);
    close(pcm_fd);
    pcm_fd = -1;
}

/* Diagnostics for the log: the stream's state at the first beep. */
static void audio_report(void) {
    logf_("audio: Main Volume knob %d/127", main_volume);
    static const char *st[] = {"OPEN", "SETUP", "PREPARED", "RUNNING", "XRUN", "DRAINING", "PAUSED", "SUSPENDED", "DISCONNECTED"};
    struct snd_pcm_status ps;
    memset(&ps, 0, sizeof ps);
    if (pcm_fd >= 0 && ioctl(pcm_fd, SNDRV_PCM_IOCTL_STATUS, &ps) == 0)
        logf_("audio: stream %s, %lu frames written, %lu write errors (last: %s), hw_ptr %lu",
              (unsigned)ps.state < 9 ? st[ps.state] : "?", audio_frames, audio_errors,
              audio_errors ? strerror(audio_last_errno) : "none", (unsigned long)ps.hw_ptr);
    else
        logf_("audio: %lu frames written, %lu write errors, status unavailable (%s)", audio_frames, audio_errors, strerror(errno));

}

/* Beep for "n seconds left" (5..1): louder and higher as 0 gets nearer.
 * With Main Volume at maximum, BEEP=100 puts the last beep at -10 dBFS and
 * BEEP=50 at -25 dBFS; each earlier one is 3 dB quieter. The knob scales it
 * like the apps do (squared taper): at 0 the beeps are silent. */
static void countdown_beep(int n) {
    if (pcm_fd < 0 || n < 1 || n > 5) return;
    int vol = opt_beep > 100 ? 100 : opt_beep;
    double db = -40.0 + 30.0 * vol / 100.0 - 3.0 * (n - 1);
    /* Main Volume, as the apps apply it: squared taper, 0 = silent */
    double knob = main_volume >= 0 ? main_volume / 127.0 : 0.5;
    double amp = pow(10, db / 20) * knob * knob;
    pthread_mutex_lock(&beep_mx);
    beep_freq = n == 1 ? 1320 : 880;
    beep_len = (int)(pcm_rate * (n == 1 ? 0.16 : 0.08));
    beep_amp = amp;
    beep_pos = 0;
    pthread_mutex_unlock(&beep_mx);
}

/* ------------------------------------------------------------------ main */
static void usage(void) {
    fprintf(stderr, "usage: sampleboot-ui --autorun DIR [--last ID] [--timeout S] [--timeout-browse S] [--beep 0-100]\n"
                    "       [--splash dark|light|off] [--splash-time S] [--fb PATH]\n"
                    "       [--dri /dev/dri/cardN] [--rotate auto|0|90|180|270]\n"
                    "       [--cards PATH] [--snd DIR] [--input-class DIR] [--input-dir DIR] [--stock-bin PATH]\n"
                    "       sampleboot-ui --script DIR   (print the start script of an OS folder: autorun.json, else autorun.sh)\n"
                    "       sampleboot-ui --surface-busy   (exit 0 and print \"pid name\" if a process holds the surface port)\n"
                    "       sampleboot-ui --volume-down | --volume-restore   (codec volume ramp around stopping the stock app)\n"
                    "       sampleboot-ui --render DIR --autorun DIR   (writes every screen as .ppm, for testing)\n");
    exit(1);
}

static void save_ppm(const char *path) {
    FILE *f = fopen(path, "wb");
    if (!f) return;
    fprintf(f, "P6\n%d %d\n255\n", W, H);
    for (int i = 0; i < W * H; i++) { uint8_t p[3] = {fb[i] >> 16 & 255, fb[i] >> 8 & 255, fb[i] & 255}; fwrite(p, 1, 3, f); }
    fclose(f);
}

int main(int argc, char **argv) {
    const char *render_dir = NULL;
    int busy_mode = 0, vol_mode = 0;
    for (int i = 1; i < argc; i++) {
        const char *a = argv[i], *v = i + 1 < argc ? argv[i + 1] : NULL;
        if (!strcmp(a, "--version")) { puts(VERSION); return 0; }
        if (!strcmp(a, "--surface-busy")) { busy_mode = 1; continue; }
        if (!strcmp(a, "--script")) {               /* print the start script of an OS folder */
            char out[512];
            if (!v || entry_script(v, out, sizeof out)) return 1;
            puts(out);
            return 0;
        }
        if (!strcmp(a, "--volume-down")) { vol_mode = 1; continue; }
        if (!strcmp(a, "--volume-restore")) { vol_mode = 2; continue; }
        if (!v) usage();
        if (!strcmp(a, "--autorun")) opt_autorun = v;
        else if (!strcmp(a, "--last")) opt_last = v;
        else if (!strcmp(a, "--timeout")) opt_timeout = atoi(v);
        else if (!strcmp(a, "--hold-cs")) opt_hold_cs = atoi(v);
        else if (!strcmp(a, "--timeout-browse")) opt_timeout_browse = atoi(v);
        else if (!strcmp(a, "--beep")) opt_beep = atoi(v);
        else if (!strcmp(a, "--splash")) opt_splash = v;
        else if (!strcmp(a, "--splash-time")) opt_splash_time = atof(v);
        else if (!strcmp(a, "--state")) opt_state = v;
        else if (!strcmp(a, "--sys")) opt_sys = v;
        else if (!strcmp(a, "--codec-clock")) opt_clk = v;
        else if (!strcmp(a, "--fb")) opt_fb = v;
        else if (!strcmp(a, "--dri")) opt_dri = v;
        else if (!strcmp(a, "--rotate")) opt_rotate = v;
        else if (!strcmp(a, "--log")) opt_log = v;
        else if (!strcmp(a, "--gadget-root")) opt_gadget_root = v;
        else if (!strcmp(a, "--mounts")) opt_mounts = v;
        else if (!strcmp(a, "--cards")) opt_cards = v;
        else if (!strcmp(a, "--snd")) opt_snd = v;
        else if (!strcmp(a, "--input-class")) opt_input_class = v;
        else if (!strcmp(a, "--input-dir")) opt_input_dir = v;
        else if (!strcmp(a, "--stock-bin")) opt_stock_bin = v;
        else if (!strcmp(a, "--render")) render_dir = v;
        else usage();
        i++;
    }
    if (busy_mode) return surface_busy();
    if (vol_mode == 1) return volume_down();
    if (vol_mode == 2) return volume_restore(0);
    if (!opt_autorun) usage();
    logf_("SampleBoot %s", VERSION);
    th_default = th;
    read_theme();
    th_saved = th;
    read_menu_state();
    scan_entries();
    memcpy(pool, entries, sizeof(entry_t) * (size_t)n_entries);
    n_pool = n_entries;
    for (int j = 0; j < n_pool; j++)
        for (int k = 0; k < n_fav_ids; k++) if (!strcmp(pool[j].id, fav_ids[k])) pool[j].fav = 1;
    if (fav_only && !n_favs()) fav_only = 0;      /* favourites only, and none: all */
    rebuild_view("");
    load_shift_png();
    read_options();
    sb_bin_note();
    logf_("view: %s, sort: %s, %s", view_mode == VIEW_LIST ? "list" : "carousel", sort_mode == SORT_ZA ? "Z-A" : "A-Z",
          fav_only ? "favourites only" : "all systems");

    if (render_dir) {               /* test mode: every screen to PPM files */
        fw_thread(NULL);
        char p[1024];
        for (int i = 0; i < n_entries; i++) {
            draw_menu(i, opt_timeout); snprintf(p, sizeof p, "%s/menu_%d.ppm", render_dir, i); save_ppm(p);
            draw_starting(i); snprintf(p, sizeof p, "%s/start_%d.ppm", render_dir, i); save_ppm(p);
        }
        draw_confirm(0, CONFIRM_S); snprintf(p, sizeof p, "%s/confirm.ppm", render_dir); save_ppm(p);
        shift_held = 1; draw_menu(0, opt_timeout); snprintf(p, sizeof p, "%s/shift_carousel.ppm", render_dir); save_ppm(p);
        shift_held = 0; view_mode = VIEW_LIST;
        for (int i = 0; i < n_entries; i++) { draw_menu(i, opt_timeout); snprintf(p, sizeof p, "%s/list_%d.ppm", render_dir, i); save_ppm(p); }
        shift_held = 1; draw_menu(n_entries - 1, opt_timeout); snprintf(p, sizeof p, "%s/shift_list.ppm", render_dir); save_ppm(p);
        shift_held = 0; view_mode = VIEW_CAROUSEL;
        shift_sel_fav = entries[2].fav; shift_held = 1; draw_menu(2, opt_timeout); snprintf(p, sizeof p, "%s/shift_fav.ppm", render_dir); save_ppm(p);
        shift_sel_fav = entries[4].fav; draw_menu(4, opt_timeout); snprintf(p, sizeof p, "%s/shift_fav_on.ppm", render_dir); save_ppm(p);
        shift_held = 0;
        /* the pad keypad */
        kp_open = 1; kp_clear(); rebuild_view(""); draw_menu(0, opt_timeout); snprintf(p, sizeof p, "%s/keypad_empty.ppm", render_dir); save_ppm(p);
        strcpy(kp_text, "sa"); kp_pend = 6; kp_pend_i = 0; kp_hit = 6; kp_filter(); rebuild_view("");
        draw_menu(0, 12); snprintf(p, sizeof p, "%s/keypad_sam.ppm", render_dir); save_ppm(p);
        kp_pend = -1; kp_hit = -1; kp_digits = 1; strcpy(kp_text, "0.1"); kp_filter(); rebuild_view("");
        draw_menu(0, -1); snprintf(p, sizeof p, "%s/keypad_123.ppm", render_dir); save_ppm(p);
        kp_digits = 0; strcpy(kp_text, "zzz"); kp_filter(); rebuild_view("");
        draw_menu(0, -1); snprintf(p, sizeof p, "%s/keypad_none.ppm", render_dir); save_ppm(p);
        kp_open = 0; strcpy(kp_text, "mpc"); kp_filter(); rebuild_view("");
        draw_menu(1, opt_timeout); snprintf(p, sizeof p, "%s/filter_carousel.ppm", render_dir); save_ppm(p);
        view_mode = VIEW_LIST; draw_menu(1, opt_timeout); snprintf(p, sizeof p, "%s/filter_list.ppm", render_dir); save_ppm(p);
        view_mode = VIEW_CAROUSEL; kp_clear(); rebuild_view("");
        op_open = 1; op_sel = 0; draw_menu(0, -1); snprintf(p, sizeof p, "%s/options.ppm", render_dir); save_ppm(p);
        op_sel = OP_BEEP; op_edit = 1; draw_menu(0, -1); snprintf(p, sizeof p, "%s/options_edit.ppm", render_dir); save_ppm(p);
        op_sel = OP_HISTORY; op_edit = 0; draw_menu(0, -1); snprintf(p, sizeof p, "%s/options_end.ppm", render_dir); save_ppm(p);
        op_sel = OP_CARD; draw_menu(0, -1); snprintf(p, sizeof p, "%s/options_card.ppm", render_dir); save_ppm(p);
        card_lent = 1; cs_connected = 0; draw_menu(0, -1); snprintf(p, sizeof p, "%s/card_nousb.ppm", render_dir); save_ppm(p);
        cs_connected = 1; draw_menu(0, -1); snprintf(p, sizeof p, "%s/card_lent.ppm", render_dir); save_ppm(p);
        toast("Eject it on the computer first", "or SHIFT + push to take it now"); draw_menu(0, -1); draw_toast();
        snprintf(p, sizeof p, "%s/card_busy.ppm", render_dir); save_ppm(p);
        card_lent = 0; toast_until = 0;
        op_page = 1; load_themes(); theme_row = theme_inuse >= 0 ? theme_inuse + theme_custom : 0;
        draw_menu(0, -1); snprintf(p, sizeof p, "%s/themes.ppm", render_dir); save_ppm(p);
        for (int r = 0; r < theme_rows(); r++) {
            theme_row = r; theme_preview(r); draw_menu(0, -1); snprintf(p, sizeof p, "%s/themes_%d.ppm", render_dir, r); save_ppm(p);
            op_open = 0; draw_menu(3, -1); snprintf(p, sizeof p, "%s/themes_%d_menu.ppm", render_dir, r); save_ppm(p);
            view_mode = VIEW_LIST; draw_menu(3, -1); snprintf(p, sizeof p, "%s/themes_%d_list.ppm", render_dir, r); save_ppm(p);
            view_mode = VIEW_CAROUSEL; op_open = 1;
        }
        th = th_saved; op_page = 2; op_open = 1; col_sel = 0;
        draw_menu(0, -1); snprintf(p, sizeof p, "%s/colours.ppm", render_dir); save_ppm(p);
        static const int show[] = {0, 8, 18, 25, 31, 32, 37, 6, 41};
        for (unsigned j = 0; j < sizeof show / sizeof show[0]; j++) {
            col_sel = show[j]; col_edit = 1; col_strip_until = 1e18; col_menu_sel = 3;
            draw_menu(0, -1); snprintf(p, sizeof p, "%s/colours_edit_%d.ppm", render_dir, show[j]); save_ppm(p);
        }
        op_open = 0; fav_only = 1; rebuild_view(""); view_mode = VIEW_LIST; draw_menu(0, 10);
        snprintf(p, sizeof p, "%s/fav_only_list.ppm", render_dir); save_ppm(p);
        fav_only = 0; rebuild_view(""); view_mode = VIEW_CAROUSEL;
        draw_menu(0, 10); toast("No favourites yet", "SHIFT + B1 adds one"); draw_toast();
        snprintf(p, sizeof p, "%s/toast_fav.ppm", render_dir); save_ppm(p);
        draw_menu(0, 10); toast("SampleBoot's folder is gone", "Put it back, or the MPC starts stock next time"); draw_toast();
        snprintf(p, sizeof p, "%s/toast.ppm", render_dir); save_ppm(p); op_open = 1;
        for (int i = 0; i < n_entries; i++) entries[i].fav = 0;
        col_sel = 32; col_edit = 1; col_menu_sel = 1; draw_menu(0, -1);
        snprintf(p, sizeof p, "%s/colours_edit_star_nofav.ppm", render_dir); save_ppm(p);
        col_edit = 0; th = th_saved; op_page = 0; op_open = 0;
        draw_message("Switching off\xe2\x80\xa6"); snprintf(p, sizeof p, "%s/off.ppm", render_dir); save_ppm(p);
        static const char *styles[] = {"dark", "light"};
        for (int s = 0; s < 2; s++) {
            snprintf(p, sizeof p, "%s/sampleboot/splash-%s.png", opt_autorun, styles[s]);
            uint32_t *img = load_image(p);
            if (!img) continue;
            splash_frame(img, H); snprintf(p, sizeof p, "%s/splash_%s.ppm", render_dir, styles[s]); save_ppm(p);
            splash_frame(img, H / 2); snprintf(p, sizeof p, "%s/splash_%s_half.ppm", render_dir, styles[s]); save_ppm(p);
            splash_frame_bands(img, H * 15 / SPLASH_BANDS, 255); snprintf(p, sizeof p, "%s/splash_%s_bands.ppm", render_dir, styles[s]); save_ppm(p);
            splash_frame_bands(img, H, 128); snprintf(p, sizeof p, "%s/splash_%s_fade.ppm", render_dir, styles[s]); save_ppm(p);
            free(img);
        }
        return 0;
    }

    if (n_entries == 1) { puts("stock"); return 0; }

    pthread_t fwt;
    if (pthread_create(&fwt, NULL, fw_thread, NULL) == 0) pthread_detach(fwt);
    else fw_done = 1;

    int sel = 0;
    for (int i = 0; i < n_entries; i++) if (!strcmp(entries[i].id, opt_last)) sel = i;

    display_open();
    int midi = open_surface_midi(), pwr = open_power_button();
    /* The audio opens with the menu. Opening it can click a little (the
     * speaker's amplifier, the outputs): heard as the menu appears, which is
     * less noticeable than just before the beeps (tried in 1.7.0). */
    splash(midi, pwr);
    if (opt_timeout > 0) audio_start();
    if (pcm_fd < 0) volume_restore(250);    /* no menu stream: restore anyway */
    if (opt_timeout_browse < opt_timeout) opt_timeout_browse = opt_timeout;

    /* POWER no longer browses: during the menu it asks whether to switch off. */
    (void)opt_hold_cs;
    double last_input = now_s(), confirm_since = -1, last_pwr = -10;
    int shown_sel = -1, shown_cd = -2, shown_fw = 0, shown_confirm = -1, go = 0, poweroff = 0;
    int shown_shift = -1, shown_view = -1, shown_sort = -1, shown_favs = -1;
    int browsed = 0, beeped = 0, reported = 0;
    double next_spk_poll = 0;    /* after the first turn the countdown is --timeout-browse */
    while (!go && !poweroff) {
        double t = now_s();
        int confirm = confirm_since >= 0;
        int cd;
        if (confirm) {
            cd = (int)(CONFIRM_S - (t - confirm_since) + 0.999);
            if (t - confirm_since >= CONFIRM_S) {           /* no answer: back to the menu */
                logf_("switch-off question timed out");
                confirm_since = -1; last_input = t; continue;
            }
        } else {
            int limit = browsed ? opt_timeout_browse : opt_timeout;
            cd = opt_timeout > 0 ? (int)(limit - (t - last_input) + 0.999) : -1;
            if (opt_timeout > 0 && t - last_input >= limit) {
                if (!n_entries) { kp_clear(); sel = rebuild_view(opt_last); }   /* nothing shown: the last system */
                logf_("timeout"); break;
            }
            if (cd >= 1 && cd <= 5 && cd != beeped) {
                countdown_beep(cd);
                if (!reported && pcm_fd >= 0) { reported = 1; audio_report(); }
                beeped = cd;
            }
            if (cd > 5) beeped = 0;
        }
        if (kp_open) kp_tick();
        col_menu_sel = sel;
        static int shown_strip = -1;
        int strip = col_edit && t < col_strip_until;
        if (strip != shown_strip) { shown_strip = strip; op_ver++; }
        int has = n_entries > 0;
        int favs = fav_only * 2 + (has && entries[sel].fav);
        shift_sel_fav = has && entries[sel].fav;
        static int shown_n = -1, shown_kp = -1, shown_toast = 0, shown_cs = -1;
        if (sel != shown_sel || cd != shown_cd || fw_done != shown_fw || confirm != shown_confirm ||
            shift_held != shown_shift || view_mode != shown_view || sort_mode != shown_sort ||
            favs != shown_favs || n_entries != shown_n || kp_ver + op_ver * 100000 != shown_kp ||
            (t < toast_until) != shown_toast || cs_ver != shown_cs) {
            if (confirm) draw_confirm(sel, cd); else draw_menu(sel, cd);
            shown_toast = t < toast_until; shown_cs = cs_ver;
            if (shown_toast && !confirm) draw_toast();
            present();
            shown_sel = sel; shown_cd = cd; shown_fw = fw_done; shown_confirm = confirm;
            shown_shift = shift_held; shown_view = view_mode; shown_sort = sort_mode;
            shown_favs = favs; shown_n = n_entries; shown_kp = kp_ver + op_ver * 100000;
        }
        struct pollfd p[2]; int np = 0;
        if (midi >= 0) { p[np].fd = midi; p[np].events = POLLIN; np++; }
        if (pwr >= 0) { p[np].fd = pwr; p[np].events = POLLIN; np++; }
        int r = poll(p, (nfds_t)np, 100);
        if (r < 0 && errno != EINTR) { usleep(100000); continue; }
        int steps = 0, push = 0, power = 0, was_shift = shift_held;
        m_button = 0; m_plain = 0; m_npad = 0; m_opts = 0;
        m_kd[0] = m_kd[1] = m_kd[2] = 0; k_nev = 0;
        for (int k = 0; k < np; k++) {
            if (!(p[k].revents & (POLLIN | POLLERR | POLLHUP))) continue;
            if (p[k].fd == midi) {
                uint8_t buf[256];
                ssize_t n = read(midi, buf, sizeof buf);
                if (n <= 0 && (p[k].revents & (POLLERR | POLLHUP))) { close(midi); midi = -1; continue; }
                for (ssize_t j = 0; j < n; j++) steps += midi_feed(buf[j], &push);
            } else {
                struct input_event ev[16];
                ssize_t n = read(pwr, ev, sizeof ev);
                if (n <= 0 && (p[k].revents & (POLLERR | POLLHUP))) { close(pwr); pwr = -1; continue; }
                for (ssize_t j = 0; j < n / (ssize_t)sizeof ev[0]; j++)
                    if (ev[j].type == EV_KEY && ev[j].code == KEY_POWER && ev[j].value == 1 && now_s() - last_pwr > 0.4) {
                        power = 1; last_pwr = now_s();
                    }
            }
        }
        if (pcm_fd >= 0 && now_s() >= next_spk_poll) { speaker_poll(); next_spk_poll = now_s() + 0.3; }
        if (confirm) {
            if (push || power) { poweroff = 1; logf_("switch off confirmed"); }
            else if (steps) { confirm_since = -1; last_input = now_s(); browsed = 1; logf_("switch off cancelled"); }
            continue;
        }
        if (power) { confirm_since = now_s(); logf_("power button: asking to switch off"); continue; }
        if (shift_held != was_shift) { last_input = now_s(); browsed = 1; }
        if (m_opts && !op_open && !kp_open) {             /* SHIFT + push: the options */
            op_open = 1; op_sel = 0; op_edit = 0; op_changed = 0; op_page = 0; op_ver++;
            logf_("options open");
            m_opts = 0;
        }
        if (cs_lost) {                                     /* only a new try, or POWER */
            if (push) {
                char id[256];
                snprintf(id, sizeof id, "%s", n_entries ? entries[sel].id : "");
                if (cs_mounted() || cs_mount() == 0) {
                    cs_lost = 0; cs_err[0] = 0;
                    logf_("card: mounted again at a new try");
                    cs_log_mounts();
                    reload_card(); sync();
                    sel = rebuild_view(id);
                } else logf_("card: new try failed (%s)", cs_err);
                cs_ver++;
            }
            last_input = now_s(); browsed = 1; continue;
        }
        if (card_lent) {                                   /* the card on a computer */
            char id[256];
            snprintf(id, sizeof id, "%s", n_entries ? entries[sel].id : "");
            cs_poll();
            int back = 0;
            if (m_opts) back = cs_take_back(1) == 0;       /* SHIFT + push: now */
            else if (cs_ejected) back = cs_take_back(0) == 0;
            else if (push && cs_take_back(0)) toast("Eject it on the computer first", "or SHIFT + push to take it now");
            else if (push) back = 1;
            if (back) { sel = rebuild_view(id); op_ver++; }
            last_input = now_s(); browsed = 1;
            continue;
        }
        if (op_open && op_page == 0 && push && !op_edit && op_sel == OP_CARD) {   /* lend the card */
            cs_lend();
            if (cs_err[0]) { toast("The card can't be lent", cs_err); logf_("card: %s", cs_err); }
            push = 0;
        }
        if (op_open && m_plain == 2) {                    /* the middle button: the next page */
            if (op_page == 1) th = th_saved;               /* a theme tried, not chosen */
            col_cancel();
            op_page = (op_page + 1) % OP_PAGES; op_edit = 0; op_ver++;
            if (op_page == 1) {
                load_themes();
                theme_row = theme_inuse >= 0 ? theme_inuse + theme_custom : 0;
            }
        } else if (op_open && op_page == 1) {             /* the themes */
            if (steps && theme_rows()) {
                int r = theme_row + steps;
                r = r < 0 ? 0 : r >= theme_rows() ? theme_rows() - 1 : r;
                if (r != theme_row) { theme_row = r; theme_preview(r); }
            }
            if (push && theme_rows()) theme_use(theme_row);
            steps = 0; push = 0;
        } else if (op_open && op_page == 2) {             /* the colours */
            col_knobs();
            if (steps) col_wheel(steps);
            if (push) col_push();
            steps = 0; push = 0;
        }
        if (op_open) {
            if (push) { op_edit = !op_edit; op_ver++; }
            for (int k = 0; steps && k < (steps < 0 ? -steps : steps); k++) {
                int d = steps > 0 ? 1 : -1;
                if (op_edit) {
                    if (op_change(op_sel, d) && op_sel == OP_BEEP && opt_beep > 0) countdown_beep(1);
                } else if (op_sel + d >= 0 && op_sel + d < OP_N) { op_sel += d; op_ver++; }
            }
            if (m_plain == 1 || m_opts) {                  /* Back, or SHIFT + push again */
                char id[256];
                snprintf(id, sizeof id, "%s", n_entries ? entries[sel].id : "");
                if (op_page == 1) th = th_saved;           /* a theme tried, not chosen */
                col_cancel();
                op_save();
                op_open = 0; op_edit = 0; op_page = 0; op_ver++;
                sel = rebuild_view(id);
                logf_("options closed");
                if (opt_timeout_browse < opt_timeout) opt_timeout_browse = opt_timeout;
            }
            last_input = now_s(); browsed = 1;             /* no countdown in the options */
            continue;
        }
        if (m_button == 3) {                               /* SHIFT + right: carousel or list */
            view_mode = view_mode == VIEW_LIST ? VIEW_CAROUSEL : VIEW_LIST;
            logf_("view: %s", view_mode == VIEW_LIST ? "list" : "carousel");
            write_menu_state(); last_input = now_s(); browsed = 1;
        } else if (m_button == 2) {                        /* SHIFT + middle: favourites only, or all */
            char id[256];
            snprintf(id, sizeof id, "%s", n_entries ? entries[sel].id : "");
            if (!fav_only && !n_favs()) {                  /* none yet: nothing to show */
                toast("No favourites yet", "SHIFT + B1 adds one");
                logf_("favourites only: there are none");
            } else {
                fav_only = !fav_only;
                sel = rebuild_view(id);
                logf_("showing %s (%d entries)", fav_only ? "favourites only" : "all systems", n_entries);
                write_menu_state();
            }
            last_input = now_s(); browsed = 1;
        } else if (m_button == 1 && n_entries) {           /* SHIFT + left: favourite or not */
            char id[256];
            snprintf(id, sizeof id, "%s", n_entries ? entries[sel].id : "");
            for (int j = 0; j < n_pool; j++)
                if (!strcmp(pool[j].id, id)) { pool[j].fav = !pool[j].fav; logf_("%s: %s", id, pool[j].fav ? "favourite" : "no longer a favourite"); }
            if (fav_only && !n_favs()) {                   /* the last one gone: all again */
                fav_only = 0;
                toast("No favourites left", "Showing all the systems");
                logf_("no favourites left, showing all systems");
            }
            sel = rebuild_view(id);
            write_menu_state(); last_input = now_s(); browsed = 1;
        }
        if (m_npad || (kp_open && m_plain)) {             /* the pad keypad and its filter */
            char id[256];
            snprintf(id, sizeof id, "%s", n_entries ? entries[sel].id : "");
            if (m_npad && !kp_open) { kp_open = 1; kp_ver++; logf_("keypad open"); }
            for (int k = 0; k < m_npad; k++) kp_press(m_pad[k]);
            if (m_plain == 1) { kp_clear(); kp_open = 0; logf_("keypad: filter cancelled"); }
            else if (m_plain == 3) {
                kp_commit(); kp_filter(); kp_open = 0; kp_ver++;
                if (name_filter[0]) {
                    sel = rebuild_view(id);
                    if (!n_entries) { kp_clear(); logf_("keypad: nothing matches, filter cleared"); }
                    else logf_("filter: \"%s\" (%d entries)", name_filter, n_entries);
                }
                else logf_("keypad closed, no filter");
            }
            sel = rebuild_view(id);
            last_input = now_s(); browsed = 1;
        }
        if (push && n_entries) go = 1;
        if (steps || push) last_input = now_s();
        if (steps && n_entries) { sel = ((sel + steps) % n_entries + n_entries) % n_entries; browsed = 1; }   /* carousel wraps */
    }
    if (card_lent) cs_take_back(1);                 /* never leave with the card lent */
    if (cs_gadget[0]) { cs_log_mounts(); logf_("leaving the menu"); sync(); }
    audio_end();
    if (poweroff) {
        if (midi >= 0) close(midi);
        if (pwr >= 0) close(pwr);
        draw_message("Switching off\xe2\x80\xa6"); present();
        display_close();
        printf("__poweroff\n");
        fflush(stdout);
        return 0;
    }
    if (midi >= 0) close(midi);
    if (pwr >= 0) close(pwr);
    logf_("selected: %s", entries[sel].id);
    draw_starting(sel); present();
    display_close();
    printf("%s\n", entries[sel].id);
    fflush(stdout);
    return 0;
}
