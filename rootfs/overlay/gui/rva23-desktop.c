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
#include <unistd.h>

#define W 640
#define H 480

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

static uint32_t g_back[W * H];
static uint32_t *g_fb = NULL;
static uint32_t g_stride = W;

static void fill_rect(int x, int y, int w, int h, uint32_t col) {
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > W) w = W - x;
    if (y + h > H) h = H - y;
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

/* Linux keycode -> ASCII */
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
} Win;

static Win g_wins[3] = {
    {0, "Terminal (/bin/sh)", 16, 40, 380, 250, true},
    {1, "Files (/root)",      410, 40, 214, 210, true},
    {2, "Editor",             160, 265, 464, 196, true},
};
static int g_order[3] = {1, 2, 0}; /* back -> front */
static int g_focus = 0;
static int g_drag = -1, g_dx = 0, g_dy = 0;
static int g_mx = 320, g_my = 240;
static int g_shift = 0;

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
    g_wins[id].open = true;
}

static void render_desktop(void) {
    /* Wallpaper gradient */
    for (int y = 0; y < H; y++) {
        uint32_t c = rgb(12, (uint8_t)(18 + y / 20), (uint8_t)(38 + y / 14));
        for (int x = 0; x < W; x++) g_back[y * W + x] = c;
    }

    /* Top bar + launcher buttons */
    fill_rect(0, 0, W, 28, rgb(18, 25, 48));
    fill_rect(0, 27, W, 1, rgb(56, 225, 255));
    draw_text(10, 10, "RV64GC WebOS", rgb(56, 225, 255));
    const char *btns[3] = {"Term", "Files", "Edit"};
    for (int i = 0; i < 3; i++) {
        int bx = 110 + i * 56;
        fill_rect(bx, 4, 50, 20, g_focus == i ? rgb(34, 88, 130) : rgb(28, 38, 68));
        draw_rect(bx, 4, 50, 20, rgb(70, 120, 180));
        draw_text(bx + 8, 10, btns[i], rgb(232, 238, 252));
    }
    draw_text(440, 10, "Linux 6.12 · RV64GC", rgb(154, 167, 199));

    /* Windows back -> front */
    for (int oi = 0; oi < 3; oi++) {
        Win *w = &g_wins[g_order[oi]];
        if (!w->open) continue;
        bool foc = (w->id == g_focus);
        fill_rect(w->x, w->y, w->w, w->h, rgb(10, 14, 26));
        fill_rect(w->x, w->y, w->w, 20, foc ? rgb(26, 72, 118) : rgb(22, 30, 52));
        draw_rect(w->x, w->y, w->w, w->h, foc ? rgb(56, 225, 255) : rgb(45, 62, 100));
        draw_text(w->x + 8, w->y + 6, w->title, rgb(235, 242, 255));

        if (w->id == 0) { /* Terminal */
            for (int r = 0; r < TERM_ROWS; r++) {
                int ty = w->y + 26 + r * 11;
                if (ty + 8 >= w->y + w->h) break;
                draw_text(w->x + 8, ty, g_term[r], rgb(167, 243, 184));
            }
        } else if (w->id == 1) { /* Files */
            fill_rect(w->x + 8, w->y + 24, 62, 18, rgb(32, 54, 88));
            draw_text(w->x + 14, w->y + 29, "+ New", rgb(56, 225, 255));
            fill_rect(w->x + 76, w->y + 24, 68, 18, rgb(32, 54, 88));
            draw_text(w->x + 82, w->y + 29, "Refresh", rgb(232, 238, 252));
            for (int i = 0; i < g_nfiles && i < 11; i++) {
                int fy = w->y + 48 + i * 14;
                if (i == g_sel_file) fill_rect(w->x + 6, fy - 2, w->w - 12, 12, rgb(28, 52, 84));
                draw_text(w->x + 10, fy, g_files[i], rgb(225, 234, 250));
            }
        } else if (w->id == 2) { /* Editor */
            draw_text(w->x + 8, w->y + 27, g_ed_path, rgb(245, 180, 30));
            fill_rect(w->x + w->w - 64, w->y + 23, 56, 18, rgb(26, 110, 68));
            draw_text(w->x + w->w - 50, w->y + 28, "Save", rgb(240, 255, 245));
            draw_text(w->x + 210, w->y + 27, g_ed_status, rgb(154, 167, 199));
            draw_rect(w->x + 6, w->y + 44, w->w - 12, w->h - 50, rgb(34, 48, 82));
            int cx = w->x + 12, cy = w->y + 50;
            for (int i = 0; i < g_ed_len; i++) {
                char c = g_ed_buf[i];
                if (c == '\n') { cx = w->x + 12; cy += 11; continue; }
                if (cx + 6 >= w->x + w->w - 12) { cx = w->x + 12; cy += 11; }
                if (cy + 8 >= w->y + w->h - 6) break;
                draw_char(cx, cy, c, rgb(232, 238, 252));
                cx += 6;
            }
            if (foc && cy + 8 < w->y + w->h - 6) fill_rect(cx, cy, 5, 8, rgb(56, 225, 255));
        }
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

static void handle_click(int x, int y) {
    if (y < 28) {
        for (int i = 0; i < 3; i++) {
            int bx = 110 + i * 56;
            if (x >= bx && x < bx + 50) { bring_front(i); return; }
        }
        return;
    }
    for (int oi = 2; oi >= 0; oi--) {
        Win *w = &g_wins[g_order[oi]];
        if (!w->open) continue;
        if (x >= w->x && x < w->x + w->w && y >= w->y && y < w->y + w->h) {
            bring_front(w->id);
            if (y < w->y + 20) {
                g_drag = w->id; g_dx = x - w->x; g_dy = y - w->y;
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
    mkdir("/root", 0755);
    if (access("/root/welcome.txt", F_OK) != 0) {
        int fd = open("/root/welcome.txt", O_WRONLY | O_CREAT, 0644);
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
    ioctl(fbfd, FBIOGET_FSCREENINFO, &finfo);
    g_stride = finfo.line_length / 4;
    g_fb = (uint32_t *)mmap(NULL, finfo.smem_len, PROT_READ | PROT_WRITE, MAP_SHARED, fbfd, 0);
    if (g_fb == MAP_FAILED) return 1;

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
                        g_wins[g_drag].x = g_mx - g_dx;
                        g_wins[g_drag].y = g_my - g_dy;
                        if (g_wins[g_drag].y < 28) g_wins[g_drag].y = 28;
                    }
                } else if (ev.type == EV_KEY) {
                    if (ev.code == BTN_LEFT) {
                        if (ev.value) handle_click(g_mx, g_my);
                        else g_drag = -1;
                        dirty = true;
                    } else if (ev.code == KEY_LEFTSHIFT || ev.code == KEY_RIGHTSHIFT) {
                        g_shift = ev.value;
                    } else if (ev.value) {
                        char ch = key_to_ascii(ev.code, g_shift);
                        if (ch && g_focus == 0 && g_pty >= 0) {
                            write(g_pty, &ch, 1);
                        } else if (ch && g_focus == 2) {
                            if (ch == '\b') { if (g_ed_len > 0) g_ed_buf[--g_ed_len] = '\0'; dirty = true; }
                            else if (g_ed_len < (int)sizeof(g_ed_buf) - 2) { g_ed_buf[g_ed_len++] = ch; g_ed_buf[g_ed_len] = '\0'; dirty = true; }
                        }
                    }
                }
            }
        }
        if (dirty) render_desktop();
        usleep(20000);
    }
    return 0;
}
