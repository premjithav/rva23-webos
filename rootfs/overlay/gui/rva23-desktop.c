#define _GNU_SOURCE
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/fb.h>
#include <linux/input.h>
#include <pty.h>
#include <signal.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

/* Resolution comes from the guest framebuffer at runtime (640x480 or
 * 800x600 depending on the DTB the host booted with). */
#define MAXW 800
#define MAXH 600
static int W = 640, H = 480;

static inline uint32_t rgb(uint8_t r, uint8_t g, uint8_t b) {
    return 0xFF000000U | ((uint32_t)b << 16) | ((uint32_t)g << 8) | r;
}

/* Compact 5x7 ASCII font (32..126) stored as 5 column bytes per char */
static const uint8_t FONT5X7[95][5] = {
    {0x00,0x00,0x00,0x00,0x00},{0x00,0x00,0x5f,0x00,0x00},{0x00,0x07,0x00,0x07,0x00},{0x14,0x7f,0x14,0x7f,0x14},
    {0x24,0x2a,0x7f,0x2a,0x12},{0x23,0x13,0x08,0x64,0x62},{0x36,0x49,0x55,0x22,0x50},{0x00,0x05,0x03,0x00,0x00},
    {0x00,0x1c,0x22,0x41,0x00},{0x00,0x41,0x22,0x1c,0x00},{0x14,0x08,0x3e,0x08,0x14},{0x08,0x08,0x3e,0x08,0x08},
    {0x00,0x50,0x30,0x00,0x00},{0x08,0x08,0x08,0x08,0x08},{0x00,0x60,0x60,0x00,0x00},{0x20,0x10,0x08,0x04,0x02},
    {0x3e,0x51,0x49,0x45,0x3e},{0x00,0x42,0x7f,0x40,0x00},{0x42,0x61,0x51,0x49,0x46},{0x21,0x41,0x45,0x4b,0x31},
    {0x18,0x14,0x12,0x7f,0x10},{0x27,0x45,0x45,0x45,0x39},{0x3c,0x4a,0x49,0x49,0x30},{0x01,0x71,0x09,0x05,0x03},
    {0x36,0x49,0x49,0x49,0x36},{0x06,0x49,0x49,0x29,0x1e},{0x00,0x36,0x36,0x00,0x00},{0x00,0x56,0x36,0x00,0x00},
    {0x08,0x14,0x22,0x41,0x00},{0x14,0x14,0x14,0x14,0x14},{0x00,0x41,0x22,0x14,0x08},{0x02,0x01,0x51,0x09,0x06},
    {0x32,0x49,0x79,0x41,0x3e},{0x7e,0x11,0x11,0x11,0x7e},{0x7f,0x49,0x49,0x49,0x36},{0x3e,0x41,0x41,0x41,0x22},
    {0x7f,0x41,0x41,0x22,0x1c},{0x7f,0x49,0x49,0x49,0x41},{0x7f,0x09,0x09,0x09,0x01},{0x3e,0x41,0x49,0x49,0x7a},
    {0x7f,0x08,0x08,0x08,0x7f},{0x00,0x41,0x7f,0x41,0x00},{0x20,0x40,0x41,0x3f,0x01},{0x7f,0x08,0x14,0x22,0x41},
    {0x7f,0x40,0x40,0x40,0x40},{0x7f,0x02,0x0c,0x02,0x7f},{0x7f,0x04,0x08,0x10,0x7f},{0x3e,0x41,0x41,0x41,0x3e},
    {0x7f,0x09,0x09,0x09,0x06},{0x3e,0x41,0x51,0x21,0x5e},{0x7f,0x09,0x19,0x29,0x46},{0x46,0x49,0x49,0x49,0x31},
    {0x01,0x01,0x7f,0x01,0x01},{0x3f,0x40,0x40,0x40,0x3f},{0x1f,0x20,0x40,0x20,0x1f},{0x3f,0x40,0x38,0x40,0x3f},
    {0x63,0x14,0x08,0x14,0x63},{0x07,0x08,0x70,0x08,0x07},{0x61,0x51,0x49,0x45,0x43},{0x00,0x7f,0x41,0x41,0x00},
    {0x02,0x04,0x08,0x10,0x20},{0x00,0x41,0x41,0x7f,0x00},{0x04,0x02,0x01,0x02,0x04},{0x40,0x40,0x40,0x40,0x40},
    {0x00,0x01,0x02,0x04,0x00},{0x20,0x54,0x54,0x54,0x78},{0x7f,0x48,0x44,0x44,0x38},{0x38,0x44,0x44,0x44,0x20},
    {0x38,0x44,0x44,0x48,0x7f},{0x38,0x54,0x54,0x54,0x18},{0x08,0x7e,0x09,0x01,0x02},{0x0c,0x52,0x52,0x52,0x3e},
    {0x7f,0x08,0x04,0x04,0x78},{0x00,0x44,0x7d,0x40,0x00},{0x20,0x40,0x44,0x3d,0x00},{0x7f,0x10,0x28,0x44,0x00},
    {0x00,0x41,0x7f,0x40,0x00},{0x7c,0x04,0x18,0x04,0x78},{0x7c,0x08,0x04,0x04,0x78},{0x38,0x44,0x44,0x44,0x38},
    {0x7c,0x14,0x14,0x14,0x08},{0x08,0x14,0x14,0x18,0x7c},{0x7c,0x08,0x04,0x04,0x08},{0x48,0x54,0x54,0x54,0x20},
    {0x04,0x3f,0x44,0x40,0x20},{0x3c,0x40,0x40,0x20,0x7c},{0x1c,0x20,0x40,0x20,0x1c},{0x3c,0x40,0x30,0x40,0x3c},
    {0x44,0x28,0x10,0x28,0x44},{0x0c,0x50,0x50,0x50,0x3c},{0x44,0x64,0x54,0x4c,0x44},{0x00,0x08,0x36,0x41,0x00},
    {0x00,0x00,0x7f,0x00,0x00},{0x00,0x41,0x36,0x08,0x00},{0x10,0x08,0x08,0x10,0x08}
};

static uint32_t g_back[MAXW * MAXH];
static uint32_t *g_fb = NULL;
static uint32_t g_stride = MAXW;
static int g_light = 0;

/* Theme palette (set by apply_theme) */
static uint32_t C_TOPBAR, C_TASKBAR, C_WINBODY, C_TIFOC, C_TIUNFOC, C_BORFOC, C_BORUNFOC;
static uint32_t C_TEXT, C_MUTED, C_WALL_LO, C_WALL_HI, C_TRACE;
static void apply_theme(void) {
    if (g_light) {
        C_TOPBAR = rgb(232, 238, 250); C_TASKBAR = rgb(220, 228, 245);
        C_WINBODY = rgb(248, 250, 255); C_TIFOC = rgb(46, 111, 191); C_TIUNFOC = rgb(203, 216, 238);
        C_BORFOC = rgb(21, 101, 192); C_BORUNFOC = rgb(148, 175, 210);
        C_TEXT = rgb(16, 25, 45); C_MUTED = rgb(90, 105, 135);
        C_WALL_LO = rgb(214, 228, 248); C_WALL_HI = rgb(240, 246, 255); C_TRACE = rgb(170, 196, 232);
    } else {
        C_TOPBAR = rgb(18, 25, 48); C_TASKBAR = rgb(13, 20, 36);
        C_WINBODY = rgb(10, 14, 26); C_TIFOC = rgb(26, 72, 118); C_TIUNFOC = rgb(22, 30, 52);
        C_BORFOC = rgb(56, 225, 255); C_BORUNFOC = rgb(45, 62, 100);
        C_TEXT = rgb(232, 238, 252); C_MUTED = rgb(154, 167, 199);
        C_WALL_LO = rgb(12, 18, 38); C_WALL_HI = rgb(24, 44, 84); C_TRACE = rgb(30, 58, 96);
    }
}

static void fill_rect(int x, int y, int w, int h, uint32_t col) {
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > W) w = W - x;
    if (y + h > H) h = H - y;
    if (w <= 0 || h <= 0) return;
    for (int yy = y; yy < y + h; yy++)
        for (int xx = x; xx < x + w; xx++)
            g_back[yy * W + xx] = col;
}

static void draw_rect(int x, int y, int w, int h, uint32_t col) {
    fill_rect(x, y, w, 1, col);
    fill_rect(x, y + h - 1, w, 1, col);
    fill_rect(x, y, 1, h, col);
    fill_rect(x + w - 1, y, 1, h, col);
}

static void draw_char(int x, int y, char ch, uint32_t col) {
    if (ch < 32 || ch > 126) ch = ' ';
    const uint8_t *g = FONT5X7[ch - 32];
    for (int cx = 0; cx < 5; cx++) {
        uint8_t bits = g[cx];
        for (int cy = 0; cy < 7; cy++) {
            if ((bits >> cy) & 1) {
                int px = x + cx, py = y + cy;
                if (px >= 0 && px < W && py >= 0 && py < H) g_back[py * W + px] = col;
            }
        }
    }
}

static void draw_text(int x, int y, const char *s, uint32_t col) {
    for (; *s; s++, x += 6) draw_char(x, y, *s, col);
}
static int text_w(const char *s) { return (int)strlen(s) * 6; }

static long now_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec * 1000L + ts.tv_nsec / 1000000L;
}

static char key_to_ascii(uint16_t code, int shift) {
    static const char *unshifted =
        "\0\x1b" "1234567890-=\b\t" "qwertyuiop[]\n\0" "asdfghjkl;'`\0\\" "zxcvbnm,./\0*\0 ";
    static const char *shifted =
        "\0\x1b" "!@#$%^&*()_+\b\t" "QWERTYUIOP{}\n\0" "ASDFGHJKL:\"~\0|" "ZXCVBNM<>?\0*\0 ";
    if (code < 58) return shift ? shifted[code] : unshifted[code];
    return 0;
}

typedef struct {
    int id;
    const char *title;
    int x, y, w, h;
    bool open;
    bool minimized;
    bool maximized;
    int sx, sy, sw, sh;      /* saved rect for maximize restore */
    long anim_ms;             /* open-animation start (monotonic ms), 0 = none */
} Win;

static Win g_wins[3] = {
    {0, "Terminal (/bin/sh)", 56, 36, 346, 254, true, false, false, 0, 0, 0, 0, 0},
    {1, "Files (/root)",      410, 40, 214, 210, true, false, false, 0, 0, 0, 0, 0},
    {2, "Editor",             8, 302, 624, 148, true, false, false, 0, 0, 0, 0, 0},
};
static int g_order[3] = {1, 2, 0}; /* back -> front */
static int g_focus = 0;
static int g_drag = -1, g_dx = 0, g_dy = 0;
static int g_mx = 320, g_my = 240;
static int g_shift = 0;
static int g_menu_open = 0;
static long g_fps_frames = 0, g_fps_last_ms = 0;
static int g_fps = 0;

static void layout_windows(void) {
    /* Tiled, non-overlapping defaults for the current resolution.
     * Files stays at (410,40) so its +New button is at a stable
     * guest position in both 640x480 and 800x600. */
    g_wins[0].x = 56; g_wins[0].y = 36; g_wins[0].w = 346; g_wins[0].h = 254;
    if (W >= 800) g_wins[0].w = 346;
    g_wins[1].x = 410; g_wins[1].y = 40; g_wins[1].w = 214; g_wins[1].h = 210;
    g_wins[2].x = 8; g_wins[2].y = 302; g_wins[2].w = W - 16; g_wins[2].h = H - 302 - 26;
    if (g_wins[2].h < 90) g_wins[2].h = 90;
}

/* Terminal PTY */
static int g_pty = -1;
static pid_t g_sh_pid = -1;
#define TERM_ROWS 20
#define TERM_COLS 58
static char g_term[TERM_ROWS][TERM_COLS + 1];
static int g_trow = 0, g_tcol = 0;

static void term_scroll(void) {
    for (int r = 0; r < TERM_ROWS - 1; r++) memcpy(g_term[r], g_term[r + 1], TERM_COLS + 1);
    memset(g_term[TERM_ROWS - 1], 0, TERM_COLS + 1);
    g_trow = TERM_ROWS - 1;
}

static void term_putc(char ch) {
    if (ch == '\r') { g_tcol = 0; return; }
    if (ch == '\n') { g_tcol = 0; if (++g_trow >= TERM_ROWS) term_scroll(); return; }
    if (ch == '\b' || ch == 127) { if (g_tcol > 0) g_term[g_trow][--g_tcol] = '\0'; return; }
    if ((unsigned char)ch < 32) return;
    if (g_tcol >= TERM_COLS) { g_tcol = 0; if (++g_trow >= TERM_ROWS) term_scroll(); }
    g_term[g_trow][g_tcol++] = ch;
    g_term[g_trow][g_tcol] = '\0';
}

/* File Manager + Editor */
static char g_files[16][64];
static int g_nfiles = 0;
static int g_sel_file = 0;
static char g_ed_path[128] = "/root/welcome.txt";
static char g_ed_buf[1024] = "";
static int g_ed_len = 0;
static char g_ed_status[64] = "Ready";

static void refresh_files(void) {
    g_nfiles = 0;
    DIR *d = opendir("/root");
    if (!d) return;
    struct dirent *de;
    while ((de = readdir(d)) != NULL && g_nfiles < 16) {
        if (de->d_name[0] == '.') continue;
        snprintf(g_files[g_nfiles++], 64, "%s", de->d_name);
    }
    closedir(d);
}

static void load_editor(const char *name) {
    snprintf(g_ed_path, sizeof(g_ed_path), "/root/%s", name);
    int fd = open(g_ed_path, O_RDONLY);
    g_ed_len = 0;
    if (fd >= 0) {
        ssize_t n = read(fd, g_ed_buf, sizeof(g_ed_buf) - 1);
        if (n > 0) g_ed_len = (int)n;
        close(fd);
    }
    g_ed_buf[g_ed_len] = '\0';
    snprintf(g_ed_status, sizeof(g_ed_status), "Loaded %s", name);
}

static void save_editor(void) {
    int fd = open(g_ed_path, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd >= 0) {
        write(fd, g_ed_buf, (size_t)g_ed_len);
        close(fd);
        snprintf(g_ed_status, sizeof(g_ed_status), "Saved (%d B)", g_ed_len);
        refresh_files();
    } else {
        snprintf(g_ed_status, sizeof(g_ed_status), "Save error");
    }
}

static void bring_front(int id) {
    int pos = 0;
    for (int i = 0; i < 3; i++) if (g_order[i] == id) pos = i;
    for (int i = pos; i < 2; i++) g_order[i] = g_order[i + 1];
    g_order[2] = id;
    g_focus = id;
    if (!g_wins[id].open || g_wins[id].minimized) g_wins[id].anim_ms = now_ms();
    g_wins[id].open = true;
    g_wins[id].minimized = false;
}

static void draw_wallpaper(void) {
    for (int y = 0; y < H; y++) {
        int t = H > 1 ? (y * 255) / H : 0;
        /* rgb() packs b<<16|g<<8|r, so extract r from the low byte. */
        uint8_t r = (uint8_t)((C_WALL_LO & 0xff) + ((C_WALL_HI & 0xff) - (C_WALL_LO & 0xff)) * t / 255);
        uint8_t g = (uint8_t)(((C_WALL_LO >> 8) & 0xff) + (((C_WALL_HI >> 8) & 0xff) - ((C_WALL_LO >> 8) & 0xff)) * t / 255);
        uint8_t b = (uint8_t)(((C_WALL_LO >> 16) & 0xff) + (((C_WALL_HI >> 16) & 0xff) - ((C_WALL_LO >> 16) & 0xff)) * t / 255);
        uint32_t c = rgb(r, g, b);
        for (int x = 0; x < W; x++) g_back[y * W + x] = c;
    }
    /* Circuit traces: deterministic orthogonal polylines with node dots. */
    for (int i = 0; i < 22; i++) {
        int x = (i * 173 + 60) % (W - 40);
        int y = 40 + (i * 97 + 30) % (H - 90);
        int len_h = 36 + (i * 53) % 110;
        int len_v = 24 + (i * 37) % 70;
        fill_rect(x, y, len_h, 1, C_TRACE);
        fill_rect(x + len_h, y, 1, len_v, C_TRACE);
        fill_rect(x - 1, y - 1, 3, 3, C_TRACE);
        fill_rect(x + len_h - 1, y + len_v - 1, 3, 3, C_TRACE);
    }
}

static void draw_window(Win *w, long now) {
    if (!w->open || w->minimized) return;
    bool foc = (w->id == g_focus);
    int x = w->x, y = w->y, ww = w->w, hh = w->h;
    if (w->anim_ms) {
        long t = now - w->anim_ms;
        if (t < 160) {
            int inset = (int)(14 * (160 - t) / 160);
            x += inset; y += inset / 2; ww -= inset * 2; hh -= inset;
            if (ww < 40) ww = 40;
            if (hh < 30) hh = 30;
        } else {
            w->anim_ms = 0;
        }
    }
    fill_rect(x, y, ww, hh, w->id == 0 ? rgb(6, 10, 16) : C_WINBODY);
    fill_rect(x, y, ww, 20, foc ? C_TIFOC : C_TIUNFOC);
    draw_rect(x, y, ww, hh, foc ? C_BORFOC : C_BORUNFOC);
    draw_text(x + 8, y + 6, w->title, foc ? rgb(240, 248, 255) : C_MUTED);
    /* chrome buttons: minimize / maximize / close */
    const char *syms[3] = {"_", "+", "X"};
    for (int b = 0; b < 3; b++) {
        int bx = x + ww - 66 + b * 22;
        fill_rect(bx, y + 2, 18, 16, rgb(18, 28, 52));
        draw_text(bx + 6, y + 6, syms[b], C_TEXT);
    }

    if (w->id == 0) { /* Terminal */
        for (int r = 0; r < TERM_ROWS; r++) {
            int ty = y + 26 + r * 11;
            if (ty + 8 >= y + hh) break;
            draw_text(x + 8, ty, g_term[r], rgb(167, 243, 184));
        }
    } else if (w->id == 1) { /* Files */
        fill_rect(x + 8, y + 24, 62, 18, rgb(32, 54, 88));
        draw_text(x + 14, y + 29, "+ New", rgb(56, 225, 255));
        fill_rect(x + 76, y + 24, 68, 18, rgb(32, 54, 88));
        draw_text(x + 82, y + 29, "Refresh", C_TEXT);
        for (int i = 0; i < g_nfiles && i < 11; i++) {
            int fy = y + 48 + i * 14;
            if (fy + 10 >= y + hh) break;
            if (i == g_sel_file) fill_rect(x + 6, fy - 2, ww - 12, 12, rgb(28, 52, 84));
            draw_text(x + 10, fy, g_files[i], C_TEXT);
        }
    } else if (w->id == 2) { /* Editor */
        draw_text(x + 8, y + 27, g_ed_path, rgb(245, 180, 30));
        fill_rect(x + ww - 64, y + 23, 56, 18, rgb(26, 110, 68));
        draw_text(x + ww - 50, y + 28, "Save", rgb(240, 255, 245));
        draw_text(x + 210, y + 27, g_ed_status, C_MUTED);
        draw_rect(x + 6, y + 44, ww - 12, hh - 50, rgb(34, 48, 82));
        int cx = x + 12, cy = y + 50;
        for (int i = 0; i < g_ed_len; i++) {
            char c = g_ed_buf[i];
            if (c == '\n') { cx = x + 12; cy += 11; continue; }
            if (cx + 6 >= x + ww - 12) { cx = x + 12; cy += 11; }
            if (cy + 8 >= y + hh - 6) break;
            draw_char(cx, cy, c, C_TEXT);
            cx += 6;
        }
        if (foc && cy + 8 < y + hh - 6) fill_rect(cx, cy, 5, 8, rgb(56, 225, 255));
    }
}

static void draw_icon(int x, int y, const char *glyph, const char *label, int accent) {
    fill_rect(x, y, 40, 30, rgb(20, 32, 56));
    draw_rect(x, y, 40, 30, accent ? C_BORFOC : rgb(45, 62, 100));
    draw_text(x + 9, y + 11, glyph, accent ? rgb(56, 225, 255) : C_TEXT);
    draw_text(x + 2, y + 36, label, C_TEXT);
}

static void render_desktop(void) {
    long now = now_ms();
    g_fps_frames++;
    if (now - g_fps_last_ms >= 1000) {
        g_fps = (int)g_fps_frames;
        g_fps_frames = 0;
        g_fps_last_ms = now;
    }
    draw_wallpaper();

    /* Desktop icons (focus/open the matching window) */
    draw_icon(8, 40, "T_", "Term", g_focus == 0);
    draw_icon(8, 104, "F_", "Files", g_focus == 1);
    draw_icon(8, 168, "E_", "Edit", g_focus == 2);

    /* Top bar */
    fill_rect(0, 0, W, 28, C_TOPBAR);
    fill_rect(0, 27, W, 1, rgb(56, 225, 255));
    draw_text(10, 10, "RV64GC WebOS", rgb(56, 225, 255));
    const char *btns[3] = {"Term", "Files", "Edit"};
    for (int i = 0; i < 3; i++) {
        int bx = 110 + i * 56;
        fill_rect(bx, 4, 50, 20, g_focus == i ? rgb(34, 88, 130) : rgb(28, 38, 68));
        draw_rect(bx, 4, 50, 20, rgb(70, 120, 180));
        draw_text(bx + 8, 10, btns[i], rgb(232, 238, 252));
    }
    draw_text(W - 230, 10, "Linux 6.12 · RV64GC", C_MUTED);
    draw_text(W - 52, 10, g_light ? "Day" : "Night", C_TEXT);

    /* Windows back -> front */
    for (int oi = 0; oi < 3; oi++) {
        Win *w = &g_wins[g_order[oi]];
        draw_window(w, now);
    }

    /* Start menu (above taskbar, left) */
    if (g_menu_open) {
        int mw = 190, mh = 168, mx = 6, my = H - 26 - mh - 4;
        fill_rect(mx, my, mw, mh, C_TOPBAR);
        draw_rect(mx, my, mw, mh, C_BORFOC);
        const char *items[5] = {"Terminal", "Files", "Editor", g_light ? "Theme: Light" : "Theme: Dark", "About RV64GC WebOS"};
        for (int i = 0; i < 5; i++) {
            int iy = my + 10 + i * 24;
            if (g_mx >= mx && g_mx < mx + mw && g_my >= iy && g_my < iy + 20)
                fill_rect(mx + 4, iy - 3, mw - 8, 20, rgb(28, 52, 84));
            draw_text(mx + 12, iy + 3, items[i], C_TEXT);
        }
    }

    /* Taskbar */
    int ty = H - 26;
    fill_rect(0, ty, W, 26, C_TASKBAR);
    fill_rect(0, ty, W, 1, rgb(56, 225, 255));
    fill_rect(4, ty + 3, 64, 20, rgb(34, 88, 130));
    draw_text(12, ty + 9, "Menu", rgb(240, 248, 255));
    for (int i = 0; i < 3; i++) {
        Win *w = &g_wins[i];
        int bx = 76 + i * 112;
        uint32_t bg = w->minimized ? rgb(22, 30, 52) : (g_focus == i ? rgb(34, 88, 130) : rgb(28, 38, 68));
        fill_rect(bx, ty + 3, 104, 20, bg);
        char lbl[40];
        snprintf(lbl, sizeof(lbl), "%s%s", w->title, w->minimized ? " _" : "");
        if (text_w(lbl) > 96) lbl[16] = '\0';
        draw_text(bx + 6, ty + 9, lbl, C_TEXT);
    }
    {
        struct timespec ts;
        clock_gettime(CLOCK_MONOTONIC, &ts);
        long up = ts.tv_sec;
        char clockbuf[64];
        snprintf(clockbuf, sizeof(clockbuf), "UP %02ld:%02ld - %d FPS", up / 60, up % 60, g_fps);
        draw_text(W - text_w(clockbuf) - 10, ty + 9, clockbuf, C_MUTED);
    }

    /* Mouse cursor */
    for (int dy = 0; dy < 12; dy++) {
        for (int dx = 0; dx <= dy && dx < 8; dx++) {
            int px = g_mx + dx, py = g_my + dy;
            if (px >= 0 && px < W && py >= 0 && py < H)
                g_back[py * W + px] = (dx == 0 || dx == dy || dy == 11) ? rgb(10, 14, 24) : rgb(255, 255, 255);
        }
    }

    for (int y = 0; y < H; y++) memcpy(g_fb + y * g_stride, g_back + y * W, W * 4);
}

static void snap_window(Win *w) {
    if (w->x < 12) w->x = 0;
    else if (w->x + w->w > W - 12) w->x = W - w->w;
    if (w->y < 36) w->y = 28;
    else if (w->y + w->h > H - 26 - 6) w->y = H - 26 - w->h;
}

static void handle_click(int x, int y) {
    long now = now_ms();
    (void)now;
    /* Taskbar */
    if (y >= H - 26) {
        if (x >= 4 && x < 68) { g_menu_open = !g_menu_open; return; }
        for (int i = 0; i < 3; i++) {
            int bx = 76 + i * 112;
            if (x >= bx && x < bx + 104) {
                Win *w = &g_wins[i];
                if (w->minimized || !w->open) { w->minimized = false; bring_front(i); }
                else if (g_focus == i) { w->minimized = true; }
                else bring_front(i);
                return;
            }
        }
        return;
    }
    /* Start menu */
    if (g_menu_open) {
        int mw = 190, mh = 168, mx = 6, my = H - 26 - mh - 4;
        if (x >= mx && x < mx + mw && y >= my && y < my + mh) {
            int idx = (y - (my + 10)) / 24;
            g_menu_open = 0;
            if (idx >= 0 && idx < 3) bring_front(idx);
            else if (idx == 3) { g_light = !g_light; apply_theme(); }
            else if (idx == 4) { load_editor("welcome.txt"); bring_front(2); }
            return;
        }
        g_menu_open = 0;
    }
    /* Top bar: launcher buttons + theme toggle */
    if (y < 28) {
        if (x >= W - 54 && x < W - 6) { g_light = !g_light; apply_theme(); return; }
        for (int i = 0; i < 3; i++) {
            int bx = 110 + i * 56;
            if (x >= bx && x < bx + 50) { bring_front(i); return; }
        }
        return;
    }
    /* Desktop icons */
    if (x >= 8 && x < 48) {
        for (int i = 0; i < 3; i++) {
            int iy = 40 + i * 64;
            if (y >= iy && y < iy + 46) { bring_front(i); return; }
        }
    }
    for (int oi = 2; oi >= 0; oi--) {
        Win *w = &g_wins[g_order[oi]];
        if (!w->open || w->minimized) continue;
        if (x >= w->x && x < w->x + w->w && y >= w->y && y < w->y + w->h) {
            bring_front(w->id);
            /* chrome buttons (right side of title bar) */
            if (y >= w->y + 2 && y < w->y + 18) {
                int bx0 = w->x + w->w - 66;
                if (x >= bx0 && x < bx0 + 18) { w->minimized = true; return; }
                if (x >= bx0 + 22 && x < bx0 + 40) {
                    if (!w->maximized) {
                        w->sx = w->x; w->sy = w->y; w->sw = w->w; w->sh = w->h;
                        w->x = 0; w->y = 28; w->w = W; w->h = H - 28 - 26;
                        w->maximized = true;
                    } else {
                        w->x = w->sx; w->y = w->sy; w->w = w->sw; w->h = w->sh;
                        w->maximized = false;
                    }
                    return;
                }
                if (x >= bx0 + 44 && x < bx0 + 62) {
                    w->open = false;
                    if (g_focus == w->id) {
                        for (int j = 2; j >= 0; j--) {
                            Win *o = &g_wins[g_order[j]];
                            if (o->open && !o->minimized) { g_focus = o->id; break; }
                        }
                    }
                    return;
                }
            }
            if (y < w->y + 20) {
                if (!w->maximized) {
                    g_drag = w->id; g_dx = x - w->x; g_dy = y - w->y;
                }
                return;
            }
            if (w->id == 1) {
                if (y >= w->y + 24 && y < w->y + 42) {
                    if (x >= w->x + 8 && x < w->x + 70) {
                        char name[32]; snprintf(name, sizeof(name), "note-%d.txt", g_nfiles + 1);
                        snprintf(g_ed_path, sizeof(g_ed_path), "/root/%s", name);
                        snprintf(g_ed_buf, sizeof(g_ed_buf), "New RISC-V note\n");
                        g_ed_len = (int)strlen(g_ed_buf);
                        save_editor();
                        bring_front(2);
                    } else if (x >= w->x + 76 && x < w->x + 144) {
                        refresh_files();
                    }
                } else {
                    int idx = (y - (w->y + 48)) / 14;
                    if (idx >= 0 && idx < g_nfiles) {
                        g_sel_file = idx;
                        load_editor(g_files[idx]);
                        bring_front(2);
                    }
                }
            } else if (w->id == 2) {
                if (y >= w->y + 23 && y < w->y + 41 && x >= w->x + w->w - 64 && x < w->x + w->w - 8) {
                    save_editor();
                }
            }
            return;
        }
    }
}

int main(void) {
    apply_theme();
    mkdir("/root", 0755);
    if (access("/root/welcome.txt", F_OK) != 0) {
        int fd = open("/root/welcome.txt", O_WRONLY | O_CREAT | O_TRUNC, 0644);
        if (fd >= 0) {
            const char *msg = "RV64GC WebOS on RISC-V Linux 6.12!\nEdit & click Save.\n";
            write(fd, msg, strlen(msg));
            close(fd);
        }
    }
    refresh_files();
    load_editor("welcome.txt");

    int fbfd = open("/dev/fb0", O_RDWR);
    if (fbfd < 0) { perror("open /dev/fb0"); return 1; }
    struct fb_fix_screeninfo finfo;
    struct fb_var_screeninfo vinfo;
    ioctl(fbfd, FBIOGET_FSCREENINFO, &finfo);
    if (ioctl(fbfd, FBIOGET_VSCREENINFO, &vinfo) == 0 && vinfo.xres > 0 && vinfo.xres <= MAXW &&
        vinfo.yres > 0 && vinfo.yres <= MAXH) {
        W = (int)vinfo.xres;
        H = (int)vinfo.yres;
    }
    g_stride = finfo.line_length / 4;
    g_fb = (uint32_t *)mmap(NULL, finfo.smem_len, PROT_READ | PROT_WRITE, MAP_SHARED, fbfd, 0);
    if (g_fb == MAP_FAILED) return 1;
    layout_windows();

    int evfd = open("/dev/input/event0", O_RDONLY | O_NONBLOCK);

    g_sh_pid = forkpty(&g_pty, NULL, NULL, NULL);
    if (g_sh_pid == 0) {
        setenv("TERM", "dumb", 1);
        execl("/bin/sh", "sh", NULL);
        _exit(127);
    }
    if (g_pty >= 0) fcntl(g_pty, F_SETFL, O_NONBLOCK);

    render_desktop();

    for (;;) {
        bool dirty = false;
        if (g_pty >= 0) {
            char buf[256];
            ssize_t n;
            while ((n = read(g_pty, buf, sizeof(buf))) > 0) {
                for (ssize_t i = 0; i < n; i++) term_putc(buf[i]);
                dirty = true;
            }
        }
        if (evfd >= 0) {
            struct input_event ev;
            while (read(evfd, &ev, sizeof(ev)) == (ssize_t)sizeof(ev)) {
                if (ev.type == EV_ABS) {
                    if (ev.code == ABS_X) { g_mx = ev.value < 0 ? 0 : ev.value >= W ? W - 1 : ev.value; dirty = true; }
                    if (ev.code == ABS_Y) { g_my = ev.value < 0 ? 0 : ev.value >= H ? H - 1 : ev.value; dirty = true; }
                    if (g_drag >= 0) {
                        Win *dw = &g_wins[g_drag];
                        if (!dw->maximized) {
                            dw->x = g_mx - g_dx;
                            dw->y = g_my - g_dy;
                            if (dw->y < 28) dw->y = 28;
                        }
                    }
                } else if (ev.type == EV_KEY) {
                    if (ev.code == BTN_LEFT) {
                        if (ev.value) handle_click(g_mx, g_my);
                        else {
                            if (g_drag >= 0) snap_window(&g_wins[g_drag]);
                            g_drag = -1;
                        }
                        dirty = true;
                    } else if (ev.code == KEY_LEFTSHIFT || ev.code == KEY_RIGHTSHIFT) {
                        g_shift = ev.value;
                    } else if (ev.value) {
                        char ch = key_to_ascii(ev.code, g_shift);
                        if (ch && g_focus == 0 && g_pty >= 0) {
                            write(g_pty, &ch, 1);
                        } else if (ch && g_focus == 2) {
                            if (ch == '\b') { if (g_ed_len > 0) g_ed_buf[--g_ed_len] = '\0'; dirty = true; }
                            else if (ch == '\n') { if (g_ed_len < (int)sizeof(g_ed_buf) - 2) g_ed_buf[g_ed_len++] = ch; g_ed_buf[g_ed_len] = '\0'; dirty = true; }
                            else if (g_ed_len < (int)sizeof(g_ed_buf) - 2) { g_ed_buf[g_ed_len++] = ch; g_ed_buf[g_ed_len] = '\0'; dirty = true; }
                        }
                    }
                }
            }
        }
        /* keep animating windows / clock ticking */
        long now = now_ms();
        for (int i = 0; i < 3; i++) {
            if (g_wins[i].anim_ms && now - g_wins[i].anim_ms >= 160) g_wins[i].anim_ms = 0;
            if (g_wins[i].anim_ms) dirty = true;
        }
        if (dirty) render_desktop();
        usleep(20000);
    }
    return 0;
}
