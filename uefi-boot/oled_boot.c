/*
 * OLED Dual-Boot Animated UEFI Bootloader (oled_boot.c)
 *
 * v2 — Real-time calibrated speed (rdtsc + dirty-rect Blt) + exact minimal UI:
 *   - Top center:    •  GRUB BOOTLOADER
 *   - Center:        Side-by-side vector-crisp Ubuntu (left) & Windows 11 (right)
 *                    + velocity-stretched open horizon beam (no box, no circle)
 *                    + active OS label (Ubuntu / Windows 11)
 *   - Bottom center: [ <- ] PREV    [ -> ] NEXT    [ ENTER ] BOOT
 *                    (flashes cleanly when pressed!)
 *
 * Real-time timing:
 *   Calibrates CPU TSC (rdtsc) once at startup against BS->Stall(50000) so
 *   animations ALWAYS run at exact real-world speed regardless of how fast
 *   or slow a laptop's UEFI GOP framebuffer Blt is.
 */

#include <efi.h>
#include <efilib.h>

/* ---------------- Tiny freestanding math helpers ---------------- */
static double my_fabs(double x) { return x < 0.0 ? -x : x; }

static double my_sqrt(double x) {
    if (x <= 0.0) return 0.0;
    double g = x > 1.0 ? x : 1.0;
    for (int i = 0; i < 16; i++) g = 0.5 * (g + x / g);
    return g;
}

static double my_hypot(double x, double y) { return my_sqrt(x * x + y * y); }

static double my_sin(double x) {
    const double PI = 3.14159265358979323846;
    const double TWO_PI = 6.28318530717958647692;
    while (x > PI) x -= TWO_PI;
    while (x < -PI) x += TWO_PI;
    double x2 = x * x;
    return x * (1.0 - x2 / 6.0 * (1.0 - x2 / 20.0 * (1.0 - x2 / 42.0 * (1.0 - x2 / 72.0))));
}

static double my_cos(double x) { return my_sin(x + 1.57079632679489661923); }

static double my_atan2(double y, double x) {
    const double PI = 3.14159265358979323846;
    double ax = my_fabs(x), ay = my_fabs(y);
    double a = (ax > ay) ? (ay / (ax + 1e-12)) : (ax / (ay + 1e-12));
    double s = a * a;
    double r = ((-0.0464964749 * s + 0.15931422) * s - 0.327622764) * s * a + a;
    if (ay > ax) r = 1.57079632679489661923 - r;
    if (x < 0.0) r = PI - r;
    if (y < 0.0) r = -r;
    return r;
}

static double my_exp(double x) {
    if (x < -20.0) return 0.0;
    if (x > 20.0) return 485165195.0;
    double y = x / 16.0;
    double t = 1.0 + y * (1.0 + y * 0.5 * (1.0 + y / 3.0 * (1.0 + y / 4.0 * (1.0 + y / 5.0))));
    t *= t; t *= t; t *= t; t *= t;
    return t;
}

static double clamp01(double v) { return v < 0.0 ? 0.0 : (v > 1.0 ? 1.0 : v); }
static double dmax(double a, double b) { return a > b ? a : b; }
static double dmin(double a, double b) { return a < b ? a : b; }

static double smoothstep(double e0, double e1, double x) {
    double t = clamp01((x - e0) / (e1 - e0));
    return t * t * (3.0 - 2.0 * t);
}

static double ease_out_expo(double t) {
    if (t >= 1.0) return 1.0;
    if (t <= 0.0) return 0.0;
    return 1.0 - my_exp(-7.5 * t);
}

static double ease_in_out_cubic(double t) {
    t = clamp01(t);
    return t < 0.5 ? 4.0 * t * t * t : 1.0 - (1.0 - t) * (1.0 - t) * (1.0 - t) * 4.0;
}

static double norm_deg(double a) {
    while (a < 0.0) a += 360.0;
    while (a >= 360.0) a -= 360.0;
    return a;
}

static double sdf_box(double x, double y, double cx, double cy, double hx, double hy, double r) {
    double qx = my_fabs(x - cx) - hx + r;
    double qy = my_fabs(y - cy) - hy + r;
    double ox = qx > 0.0 ? qx : 0.0;
    double oy = qy > 0.0 ? qy : 0.0;
    double ins = dmax(qx, qy);
    return my_hypot(ox, oy) + (ins < 0.0 ? ins : 0.0) - r;
}

/* ---------------- Real-time x86_64 TSC clock ---------------- */
static UINT64 read_tsc(void) {
    UINT32 lo, hi;
    __asm__ __volatile__("rdtsc" : "=a"(lo), "=d"(hi));
    return ((UINT64)hi << 32) | (UINT64)lo;
}

static double g_tsc_per_sec = 2500000000.0;

static void calibrate_tsc(void) {
    UINT64 t0 = read_tsc();
    uefi_call_wrapper(BS->Stall, 1, 50000); /* 50 ms exact firmware stall */
    UINT64 t1 = read_tsc();
    if (t1 > t0) {
        g_tsc_per_sec = (double)(t1 - t0) * 20.0; /* 50ms * 20 = 1s */
    }
}

/* ---------------- Precomputed crisp SDF segment sprites ---------------- */
typedef struct {
    INT32 size;
    UINT8 *alpha;
    UINT8 *glow;
} SegLayer;

static SegLayer g_ubuntu[3];
static SegLayer g_ubuntu_full;
static SegLayer g_windows[4];
static SegLayer g_windows_full;

static void alloc_layer(SegLayer *L, INT32 size) {
    L->size = size;
    UINTN n = (UINTN)(size * size);
    L->alpha = (UINT8 *)AllocateZeroPool(n);
    L->glow  = (UINT8 *)AllocateZeroPool(n);
}

static void build_ubuntu_layers(INT32 size) {
    const double DEG = 3.14159265358979323846 / 180.0;
    const double ring_mid = 54.0, ring_half = 11.75;
    const double head_orbit = 74.0, head_r = 17.5, cut_r = 26.0, gap_half = 5.4;
    const double scale = 256.0 / (double)size;

    const double head_ang[3]  = {180.0, 300.0, 60.0};
    const double sec_start[3] = {120.0, 240.0, 0.0};
    const double sec_end[3]   = {240.0, 360.0, 120.0};
    const double gap_ang[3]   = {0.0, 120.0, 240.0};

    for (int i = 0; i < 3; i++) alloc_layer(&g_ubuntu[i], size);
    alloc_layer(&g_ubuntu_full, size);

    for (INT32 py = 0; py < size; py++) {
        double y = (py + 0.5) * scale - 128.0;
        for (INT32 px = 0; px < size; px++) {
            double x = (px + 0.5) * scale - 128.0;
            UINTN idx = (UINTN)(py * size + px);

            double min_cut = 1e9;
            for (int k = 0; k < 3; k++) {
                double hx = head_orbit * my_cos(head_ang[k] * DEG);
                double hy = head_orbit * my_sin(head_ang[k] * DEG);
                min_cut = dmin(min_cut, my_hypot(x - hx, y - hy) - cut_r);
            }
            double cut_mask = smoothstep(-0.9, 0.9, min_cut);

            double min_gap = 1e9;
            for (int k = 0; k < 3; k++) {
                double c = my_cos(gap_ang[k] * DEG), s = my_sin(gap_ang[k] * DEG);
                if (x * c + y * s > 0.0) {
                    min_gap = dmin(min_gap, my_fabs(-x * s + y * c) - gap_half);
                }
            }
            double gap_mask = smoothstep(-0.85, 0.85, min_gap);

            double ang = norm_deg(my_atan2(y, x) / DEG);
            double d_ring = my_fabs(my_hypot(x, y) - ring_mid) - ring_half;
            double full_a = 0.0;

            for (int i = 0; i < 3; i++) {
                int in_sec = (ang >= sec_start[i] && ang < sec_end[i]);
                double arc_a = in_sec ? smoothstep(0.95, -0.95, d_ring) * gap_mask * cut_mask : 0.0;
                double hx = head_orbit * my_cos(head_ang[i] * DEG);
                double hy = head_orbit * my_sin(head_ang[i] * DEG);
                double d_head = my_hypot(x - hx, y - hy) - head_r;
                double head_a = smoothstep(0.95, -0.95, d_head);
                double a = dmax(arc_a, head_a);

                double d_arc_g = in_sec ? dmax(0.0, d_ring) : 100.0;
                double d_head_g = dmax(0.0, d_head);
                double gd = dmin(d_arc_g, d_head_g);
                double g = 0.0;
                if (gd < 34.0) {
                    g = my_exp(-(gd * gd) / 90.0) * 0.36 + my_exp(-gd / 6.0) * 0.24;
                }

                g_ubuntu[i].alpha[idx] = (UINT8)(clamp01(a) * 255.0);
                g_ubuntu[i].glow[idx]  = (UINT8)(clamp01(g) * 255.0);
                full_a = dmax(full_a, a);
            }
            g_ubuntu_full.alpha[idx] = (UINT8)(clamp01(full_a) * 255.0);
        }
    }
}

static void build_windows_layers(INT32 size) {
    const double pane = 66.0, half_gap = 5.0, half = pane / 2.0;
    const double cx_p[4] = {-half_gap - half, half_gap + half, half_gap + half, -half_gap - half};
    const double cy_p[4] = {-half_gap - half, -half_gap - half, half_gap + half, half_gap + half};
    const double scale = 256.0 / (double)size;

    for (int i = 0; i < 4; i++) alloc_layer(&g_windows[i], size);
    alloc_layer(&g_windows_full, size);

    for (INT32 py = 0; py < size; py++) {
        double y = (py + 0.5) * scale - 128.0;
        for (INT32 px = 0; px < size; px++) {
            double x = (px + 0.5) * scale - 128.0;
            UINTN idx = (UINTN)(py * size + px);
            double full_a = 0.0;

            for (int i = 0; i < 4; i++) {
                double d = sdf_box(x, y, cx_p[i], cy_p[i], half, half, 0.8);
                double a = smoothstep(0.95, -0.95, d);
                double g = 0.0;
                double gd = dmax(0.0, d);
                if (gd < 34.0) {
                    g = my_exp(-(gd * gd) / 92.0) * 0.36 + my_exp(-gd / 6.0) * 0.24;
                }
                g_windows[i].alpha[idx] = (UINT8)(clamp01(a) * 255.0);
                g_windows[i].glow[idx]  = (UINT8)(clamp01(g) * 255.0);
                full_a = dmax(full_a, a);
            }
            g_windows_full.alpha[idx] = (UINT8)(clamp01(full_a) * 255.0);
        }
    }
}

/* ---------------- Framebuffer & fast dirty-rect blitting ---------------- */
static EFI_GRAPHICS_OUTPUT_PROTOCOL *g_gop = NULL;
static EFI_GRAPHICS_OUTPUT_BLT_PIXEL *g_fb = NULL;
static INT32 g_w = 0, g_h = 0;

static void clear_rect(INT32 x0, INT32 y0, INT32 x1, INT32 y1) {
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > g_w) x1 = g_w;
    if (y1 > g_h) y1 = g_h;
    if (x1 <= x0 || y1 <= y0) return;
    UINTN row_bytes = (UINTN)(x1 - x0) * sizeof(EFI_GRAPHICS_OUTPUT_BLT_PIXEL);
    for (INT32 y = y0; y < y1; y++) {
        ZeroMem(&g_fb[y * g_w + x0], row_bytes);
    }
}

static void blit_rect(INT32 x0, INT32 y0, INT32 x1, INT32 y1) {
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > g_w) x1 = g_w;
    if (y1 > g_h) y1 = g_h;
    if (x1 <= x0 || y1 <= y0) return;
    uefi_call_wrapper(g_gop->Blt, 10, g_gop, g_fb, EfiBltBufferToVideo,
                      (UINTN)x0, (UINTN)y0, (UINTN)x0, (UINTN)y0,
                      (UINTN)(x1 - x0), (UINTN)(y1 - y0),
                      (UINTN)g_w * sizeof(EFI_GRAPHICS_OUTPUT_BLT_PIXEL));
}

static void blend_px(INT32 x, INT32 y, UINT8 r, UINT8 g, UINT8 b, double alpha) {
    if (x < 0 || y < 0 || x >= g_w || y >= g_h || alpha <= 0.004) return;
    if (alpha > 1.0) alpha = 1.0;
    EFI_GRAPHICS_OUTPUT_BLT_PIXEL *p = &g_fb[y * g_w + x];
    INT32 nr = p->Red   + (INT32)(r * alpha);
    INT32 ng = p->Green + (INT32)(g * alpha);
    INT32 nb = p->Blue  + (INT32)(b * alpha);
    p->Red   = (UINT8)(nr > 255 ? 255 : nr);
    p->Green = (UINT8)(ng > 255 ? 255 : ng);
    p->Blue  = (UINT8)(nb > 255 ? 255 : nb);
}

/* ---------------- Crisp built-in 5x7 uppercase font (zero external files!) ---------------- */
typedef struct { char ch; UINT8 rows[7]; } Glyph5x7;
static const Glyph5x7 g_font[] = {
    {'A', {0x0E,0x11,0x11,0x1F,0x11,0x11,0x11}},
    {'B', {0x1E,0x11,0x11,0x1E,0x11,0x11,0x1E}},
    {'C', {0x0E,0x11,0x10,0x10,0x10,0x11,0x0E}},
    {'D', {0x1E,0x11,0x11,0x11,0x11,0x11,0x1E}},
    {'E', {0x1F,0x10,0x10,0x1E,0x10,0x10,0x1F}},
    {'F', {0x1F,0x10,0x10,0x1E,0x10,0x10,0x10}},
    {'G', {0x0E,0x11,0x10,0x17,0x11,0x11,0x0E}},
    {'H', {0x11,0x11,0x11,0x1F,0x11,0x11,0x11}},
    {'I', {0x0E,0x04,0x04,0x04,0x04,0x04,0x0E}},
    {'L', {0x10,0x10,0x10,0x10,0x10,0x10,0x1F}},
    {'N', {0x11,0x19,0x15,0x13,0x11,0x11,0x11}},
    {'O', {0x0E,0x11,0x11,0x11,0x11,0x11,0x0E}},
    {'P', {0x1E,0x11,0x11,0x1E,0x10,0x10,0x10}},
    {'R', {0x1E,0x11,0x11,0x1E,0x14,0x12,0x11}},
    {'S', {0x0F,0x10,0x10,0x0E,0x01,0x01,0x1E}},
    {'T', {0x1F,0x04,0x04,0x04,0x04,0x04,0x04}},
    {'U', {0x11,0x11,0x11,0x11,0x11,0x11,0x0E}},
    {'V', {0x11,0x11,0x11,0x11,0x11,0x0A,0x04}},
    {'W', {0x11,0x11,0x11,0x15,0x15,0x1B,0x11}},
    {'X', {0x11,0x11,0x0A,0x04,0x0A,0x11,0x11}},
    {'1', {0x04,0x0C,0x04,0x04,0x04,0x04,0x0E}},
    {' ', {0x00,0x00,0x00,0x00,0x00,0x00,0x00}},
};

static const UINT8 *find_glyph(char c) {
    if (c >= 'a' && c <= 'z') c = (char)(c - 32);
    for (UINTN i = 0; i < sizeof(g_font) / sizeof(g_font[0]); i++) {
        if (g_font[i].ch == c) return g_font[i].rows;
    }
    return NULL;
}

static INT32 text_width(const char *s, INT32 px_scale, INT32 tracking) {
    INT32 len = 0;
    while (s[len]) len++;
    if (len == 0) return 0;
    return len * (5 * px_scale) + (len - 1) * tracking;
}

static void draw_text(const char *s, INT32 x, INT32 y, INT32 px_scale,
                      INT32 tracking, UINT8 r, UINT8 g, UINT8 b, double alpha) {
    if (alpha <= 0.005) return;
    INT32 cx = x;
    for (const char *p = s; *p; p++) {
        const UINT8 *rows = find_glyph(*p);
        if (rows) {
            for (INT32 ry = 0; ry < 7; ry++) {
                UINT8 bits = rows[ry];
                for (INT32 rx = 0; rx < 5; rx++) {
                    if (bits & (1 << (4 - rx))) {
                        for (INT32 dy = 0; dy < px_scale; dy++) {
                            for (INT32 dx = 0; dx < px_scale; dx++) {
                                blend_px(cx + rx * px_scale + dx, y + ry * px_scale + dy, r, g, b, alpha);
                            }
                        }
                    }
                }
            }
        }
        cx += 5 * px_scale + tracking;
    }
}

static void draw_disc(INT32 cx, INT32 cy, INT32 r, UINT8 cr, UINT8 cg, UINT8 cb, double alpha) {
    for (INT32 y = cy - r - 1; y <= cy + r + 1; y++) {
        for (INT32 x = cx - r - 1; x <= cx + r + 1; x++) {
            double d = my_hypot((double)(x - cx), (double)(y - cy)) - (double)r;
            double a = smoothstep(0.9, -0.9, d) * alpha;
            if (a > 0.005) blend_px(x, y, cr, cg, cb, a);
        }
    }
}

static void draw_round_box(INT32 x0, INT32 y0, INT32 w, INT32 h, double rad,
                           double border_alpha, double fill_alpha) {
    double cx = x0 + w * 0.5, cy = y0 + h * 0.5;
    double hx = w * 0.5, hy = h * 0.5;
    for (INT32 y = y0 - 1; y <= y0 + h + 1; y++) {
        for (INT32 x = x0 - 1; x <= x0 + w + 1; x++) {
            double d = sdf_box((double)x, (double)y, cx, cy, hx, hy, rad);
            if (fill_alpha > 0.005 && d <= 0.6) {
                double fa = smoothstep(0.6, -0.6, d) * fill_alpha;
                blend_px(x, y, 255, 255, 255, fa);
            }
            double bd = my_fabs(d) - 0.65;
            if (border_alpha > 0.005 && bd <= 0.9) {
                double ba = smoothstep(0.9, -0.6, bd) * border_alpha;
                blend_px(x, y, 255, 255, 255, ba);
            }
        }
    }
}

static void draw_arrow(INT32 cx, INT32 cy, INT32 dir, INT32 len, UINT8 cr, UINT8 cg, UINT8 cb, double alpha) {
    /* dir: -1 left arrow, +1 right arrow */
    for (INT32 dx = -len; dx <= len; dx++) {
        blend_px(cx + dx, cy,     cr, cg, cb, alpha);
        blend_px(cx + dx, cy + 1, cr, cg, cb, alpha * 0.65);
    }
    INT32 tip = cx + dir * len;
    for (INT32 k = 0; k <= len / 2 + 1; k++) {
        blend_px(tip - dir * k, cy - k, cr, cg, cb, alpha);
        blend_px(tip - dir * k, cy + k, cr, cg, cb, alpha);
    }
}

/* ---------------- Draw header ("• GRUB BOOTLOADER") & bottom keycaps ---------------- */
static void draw_header(double alpha, INT32 *out_y1) {
    INT32 s = g_h >= 1200 ? 3 : 2;
    INT32 track = s * 2 + 2;
    const char *title = "GRUB BOOTLOADER";
    INT32 tw = text_width(title, s, track);
    INT32 dot_r = s + 1;
    INT32 gap = s * 5;
    INT32 total_w = dot_r * 2 + gap + tw;
    INT32 sx = (g_w - total_w) / 2;
    INT32 sy = g_h / 18;
    draw_disc(sx + dot_r, sy + (7 * s) / 2, dot_r, 255, 255, 255, 0.44 * alpha);
    draw_text(title, sx + dot_r * 2 + gap, sy, s, track, 255, 255, 255, 0.44 * alpha);
    if (out_y1) *out_y1 = sy + 7 * s + 10;
}

static void draw_key_hints(double alpha, double flash_left, double flash_right, double flash_enter, INT32 *out_y0) {
    INT32 s = g_h >= 1200 ? 3 : 2;
    INT32 track = s + 1;
    INT32 box_h = 7 * s + 14;
    INT32 arrow_w = box_h + 4;
    INT32 enter_w = text_width("ENTER", s, track) + 22;
    INT32 lab_gap = 10;
    INT32 grp_gap = 34;

    INT32 w_prev  = arrow_w + lab_gap + text_width("PREV", s, track);
    INT32 w_next  = arrow_w + lab_gap + text_width("NEXT", s, track);
    INT32 w_boot  = enter_w + lab_gap + text_width("BOOT", s, track);
    INT32 total_w = w_prev + grp_gap + w_next + grp_gap + w_boot;

    INT32 y = g_h - g_h / 16 - box_h / 2;
    INT32 x = (g_w - total_w) / 2;
    if (out_y0) *out_y0 = y - 6;

    /* [ <- ] PREV */
    double aL = alpha * (0.42 + 0.58 * flash_left);
    draw_round_box(x, y, arrow_w, box_h, 6.0, (0.28 + 0.72 * flash_left) * alpha, 0.90 * flash_left * alpha);
    UINT8 icL = flash_left > 0.55 ? 0 : 255;
    draw_arrow(x + arrow_w / 2, y + box_h / 2, -1, 5, icL, icL, icL, flash_left > 0.55 ? 1.0 : aL);
    draw_text("PREV", x + arrow_w + lab_gap, y + 7, s, track, 255, 255, 255, aL);
    x += w_prev + grp_gap;

    /* [ -> ] NEXT */
    double aR = alpha * (0.42 + 0.58 * flash_right);
    draw_round_box(x, y, arrow_w, box_h, 6.0, (0.28 + 0.72 * flash_right) * alpha, 0.90 * flash_right * alpha);
    UINT8 icR = flash_right > 0.55 ? 0 : 255;
    draw_arrow(x + arrow_w / 2, y + box_h / 2, +1, 5, icR, icR, icR, flash_right > 0.55 ? 1.0 : aR);
    draw_text("NEXT", x + arrow_w + lab_gap, y + 7, s, track, 255, 255, 255, aR);
    x += w_next + grp_gap;

    /* [ ENTER ] BOOT */
    double aE = alpha * (0.42 + 0.58 * flash_enter);
    draw_round_box(x, y, enter_w, box_h, 6.0, (0.28 + 0.72 * flash_enter) * alpha, 0.90 * flash_enter * alpha);
    UINT8 icE = flash_enter > 0.55 ? 0 : 255;
    draw_text("ENTER", x + 11, y + 7, s, track, icE, icE, icE, flash_enter > 0.55 ? 1.0 : aE);
    draw_text("BOOT", x + enter_w + lab_gap, y + 7, s, track, 255, 255, 255, aE);
}

/* ---------------- Icon / beam / halo drawing ---------------- */
static void draw_layer(const SegLayer *L, INT32 cx, INT32 cy, double scale,
                       double opacity, double glow_strength,
                       UINT8 cr, UINT8 cg, UINT8 cb,
                       UINT8 gr, UINT8 gg, UINT8 gb) {
    if (opacity <= 0.004 && glow_strength <= 0.004) return;
    INT32 half = (INT32)((L->size * scale) * 0.5);
    if (half < 2) return;
    INT32 x0 = cx - half, x1 = cx + half;
    INT32 y0 = cy - half, y1 = cy + half;
    double inv = 1.0 / scale;

    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > g_w) x1 = g_w;
    if (y1 > g_h) y1 = g_h;

    for (INT32 y = y0; y < y1; y++) {
        INT32 sy = (INT32)((y - (cy - half)) * inv);
        if (sy < 0 || sy >= L->size) continue;
        UINTN row = (UINTN)(sy * L->size);
        for (INT32 x = x0; x < x1; x++) {
            INT32 sx = (INT32)((x - (cx - half)) * inv);
            if (sx < 0 || sx >= L->size) continue;
            UINTN idx = row + (UINTN)sx;

            if (glow_strength > 0.01) {
                UINT8 gv = L->glow[idx];
                if (gv > 2) blend_px(x, y, gr, gg, gb, (gv / 255.0) * glow_strength);
            }
            UINT8 av = L->alpha[idx];
            if (av > 2 && opacity > 0.004) {
                blend_px(x, y, cr, cg, cb, (av / 255.0) * opacity);
            }
        }
    }
}

static void draw_horizon_beam(double bx, double by, double half_w, double core_hw,
                              double alpha, UINT8 r, UINT8 g, UINT8 b) {
    if (alpha <= 0.005) return;
    INT32 x0 = (INT32)(bx - half_w), x1 = (INT32)(bx + half_w);
    INT32 y0 = (INT32)(by - 12),     y1 = (INT32)(by + 12);
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > g_w) x1 = g_w;
    if (y1 > g_h) y1 = g_h;

    for (INT32 y = y0; y < y1; y++) {
        double dy = my_fabs((double)y - by);
        for (INT32 x = x0; x < x1; x++) {
            double dx = my_fabs((double)x - bx);
            double norm = dx / half_w;
            if (norm >= 1.0) continue;
            double fade = (1.0 - norm) * (1.0 - norm);
            double lum = 0.0;
            if (dy <= 1.0) lum = dmax(lum, 0.55 * fade);
            if (dx <= core_hw && dy <= 1.8) lum = dmax(lum, 0.98);
            double gl = my_exp(-(dy * dy) / 18.0) * my_exp(-(dx * dx) / (core_hw * core_hw * 1.5)) * 0.22;
            lum = dmax(lum, gl);
            if (lum > 0.008) blend_px(x, y, r, g, b, lum * alpha);
        }
    }
}

static void draw_divider(INT32 cx, INT32 cy, INT32 half_h, double alpha) {
    if (alpha <= 0.005) return;
    for (INT32 y = cy - half_h; y <= cy + half_h; y++) {
        double t = my_fabs((double)(y - cy)) / (double)half_h;
        blend_px(cx, y, 255, 255, 255, 0.16 * (1.0 - t) * alpha);
    }
}

static void draw_countdown_bar(INT32 cx, INT32 y, INT32 half_w, double frac, double alpha) {
    if (alpha <= 0.005 || frac <= 0.0) return;
    INT32 fill_x = (cx - half_w) + (INT32)(half_w * 2 * clamp01(frac));
    for (INT32 x = cx - half_w; x <= cx + half_w; x++) {
        UINT8 v = x <= fill_x ? 255 : 42;
        blend_px(x, y,     v, v, v, 0.85 * alpha);
        blend_px(x, y + 1, v, v, v, 0.85 * alpha);
    }
}

static void draw_tight_halo(INT32 cx, INT32 cy, INT32 radius, double alpha,
                            UINT8 r, UINT8 g, UINT8 b) {
    if (alpha <= 0.004) return;
    INT32 x0 = cx - radius, x1 = cx + radius;
    INT32 y0 = cy - radius, y1 = cy + radius;
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > g_w) x1 = g_w;
    if (y1 > g_h) y1 = g_h;
    double inv_r2 = 1.0 / (double)(radius * radius);
    for (INT32 y = y0; y < y1; y++) {
        double dy = (double)(y - cy);
        double dy2 = dy * dy;
        for (INT32 x = x0; x < x1; x++) {
            double dx = (double)(x - cx);
            double d2 = (dx * dx + dy2) * inv_r2;
            if (d2 >= 1.0) continue;
            double fall = (1.0 - d2) * (1.0 - d2) * alpha;
            blend_px(x, y, r, g, b, fall);
        }
    }
}

/* ---------------- Smooth raised-cosine blink wave ---------------- */
typedef struct { double alpha, scale, glow; } BlinkState;

static BlinkState eval_blink(double elapsed, double start, int idx, double step, double dur) {
    BlinkState bs = {1.0, 1.0, 0.0};
    if (start < 0.0) return bs;
    double u = (elapsed - (start + idx * step)) / dur;
    if (u < 0.0 || u > 1.0) return bs;
    int is_dip = (u <= 0.58);
    double dip = 0.5 - 0.5 * my_cos(dmin(1.0, u / 0.58) * 6.28318530717958647692);
    bs.alpha = is_dip ? (1.0 - 0.68 * dip) : 1.0;
    double gw = u >= 0.22 ? my_sin(((u - 0.22) / 0.78) * 3.14159265358979323846) : 0.0;
    double g = gw > 0.0 ? gw * gw * 0.72 : 0.0;
    bs.glow = g;
    bs.scale = 1.0 - 0.035 * (is_dip ? dip : 0.0) + 0.025 * g;
    return bs;
}

/* ---------------- Dynamic UEFI OS discovery & chainloading ---------------- */
static EFI_STATUS chainload_path(EFI_HANDLE image_handle, CHAR16 *loader_path) {
    UINTN count = 0;
    EFI_HANDLE *handles = NULL;
    EFI_STATUS st = uefi_call_wrapper(
        BS->LocateHandleBuffer, 5, ByProtocol, &gEfiSimpleFileSystemProtocolGuid,
        NULL, &count, &handles
    );
    if (EFI_ERROR(st)) return st;

    for (UINTN i = 0; i < count; i++) {
        EFI_SIMPLE_FILE_SYSTEM_PROTOCOL *fs = NULL;
        if (EFI_ERROR(uefi_call_wrapper(BS->HandleProtocol, 3, handles[i],
                &gEfiSimpleFileSystemProtocolGuid, (VOID **)&fs))) continue;

        EFI_FILE_PROTOCOL *root = NULL;
        if (EFI_ERROR(uefi_call_wrapper(fs->OpenVolume, 2, fs, &root))) continue;

        EFI_FILE_PROTOCOL *f = NULL;
        EFI_STATUS open_st = uefi_call_wrapper(root->Open, 5, root, &f,
                loader_path, EFI_FILE_MODE_READ, 0);
        if (!EFI_ERROR(open_st)) {
            uefi_call_wrapper(f->Close, 1, f);
            uefi_call_wrapper(root->Close, 1, root);

            EFI_DEVICE_PATH *dp = FileDevicePath(handles[i], loader_path);
            EFI_HANDLE child = NULL;
            EFI_STATUS load_st = uefi_call_wrapper(BS->LoadImage, 6, FALSE, image_handle, dp, NULL, 0, &child);
            if (!EFI_ERROR(load_st)) {
                FreePool(handles);
                return uefi_call_wrapper(BS->StartImage, 3, child, NULL, NULL);
            }
        } else {
            uefi_call_wrapper(root->Close, 1, root);
        }
    }
    if (handles) FreePool(handles);
    return EFI_NOT_FOUND;
}

static EFI_STATUS boot_ubuntu(EFI_HANDLE ih) {
    CHAR16 *candidates[] = {
        L"\\EFI\\ubuntu\\grubx64.efi",
        L"\\EFI\\ubuntu\\shimx64.efi",
        L"\\EFI\\debian\\grubx64.efi",
        L"\\EFI\\fedora\\grubx64.efi",
        L"\\EFI\\arch\\grubx64.efi",
        L"\\EFI\\pop\\grubx64.efi",
        NULL
    };
    for (int i = 0; candidates[i]; i++) {
        EFI_STATUS st = chainload_path(ih, candidates[i]);
        if (!EFI_ERROR(st)) return st;
    }
    return EFI_NOT_FOUND;
}

static EFI_STATUS boot_windows(EFI_HANDLE ih) {
    return chainload_path(ih, L"\\EFI\\Microsoft\\Boot\\bootmgfw.efi");
}

/* ---------------- Optional oled-boot.cfg reader ---------------- */
static double g_timeout_sec = 0.0;
static int g_color_mode = 0;
static int g_default_os = 0;

static void read_config(EFI_HANDLE ih) {
    EFI_LOADED_IMAGE *li = NULL;
    if (EFI_ERROR(uefi_call_wrapper(BS->HandleProtocol, 3, ih, &gEfiLoadedImageProtocolGuid, (VOID **)&li)))
        return;
    EFI_SIMPLE_FILE_SYSTEM_PROTOCOL *fs = NULL;
    if (EFI_ERROR(uefi_call_wrapper(BS->HandleProtocol, 3, li->DeviceHandle, &gEfiSimpleFileSystemProtocolGuid, (VOID **)&fs)))
        return;
    EFI_FILE_PROTOCOL *root = NULL;
    if (EFI_ERROR(uefi_call_wrapper(fs->OpenVolume, 2, fs, &root)))
        return;
    EFI_FILE_PROTOCOL *cfg = NULL;
    if (EFI_ERROR(uefi_call_wrapper(root->Open, 5, root, &cfg, L"\\EFI\\oled-boot\\oled-boot.cfg", EFI_FILE_MODE_READ, 0))) {
        uefi_call_wrapper(root->Close, 1, root);
        return;
    }
    CHAR8 buf[512];
    UINTN sz = sizeof(buf) - 1;
    ZeroMem(buf, sizeof(buf));
    if (!EFI_ERROR(uefi_call_wrapper(cfg->Read, 3, cfg, &sz, buf))) {
        for (UINTN i = 0; i < sz; i++) {
            if (i + 12 <= sz && CompareMem(&buf[i], "accent=color", 12) == 0) g_color_mode = 1;
            if (i + 15 <= sz && CompareMem(&buf[i], "default=windows", 15) == 0) g_default_os = 1;
            if (i + 8 <= sz && CompareMem(&buf[i], "timeout=", 8) == 0) {
                int v = 0;
                UINTN j = i + 8;
                while (j < sz && buf[j] >= '0' && buf[j] <= '9') {
                    v = v * 10 + (buf[j] - '0');
                    j++;
                }
                g_timeout_sec = (double)v;
            }
        }
    }
    uefi_call_wrapper(cfg->Close, 1, cfg);
    uefi_call_wrapper(root->Close, 1, root);
}

/* ---------------- Main UEFI Entry Point ---------------- */
EFI_STATUS EFIAPI efi_main(EFI_HANDLE ImageHandle, EFI_SYSTEM_TABLE *SystemTable) {
    InitializeLib(ImageHandle, SystemTable);

    EFI_STATUS st = uefi_call_wrapper(BS->LocateProtocol, 3,
        &gEfiGraphicsOutputProtocolGuid, NULL, (VOID **)&g_gop);
    if (EFI_ERROR(st) || !g_gop) {
        Print(L"GOP unavailable.\n");
        boot_ubuntu(ImageHandle);
        return boot_windows(ImageHandle);
    }

    g_w = (INT32)g_gop->Mode->Info->HorizontalResolution;
    g_h = (INT32)g_gop->Mode->Info->VerticalResolution;
    g_fb = (EFI_GRAPHICS_OUTPUT_BLT_PIXEL *)AllocateZeroPool(
        (UINTN)(g_w * g_h) * sizeof(EFI_GRAPHICS_OUTPUT_BLT_PIXEL));
    if (!g_fb) return EFI_OUT_OF_RESOURCES;

    /* Initial clear to pure OLED black once */
    blit_rect(0, 0, g_w, g_h);

    calibrate_tsc();
    read_config(ImageHandle);

    /* Scale logo size dynamically to ANY laptop resolution */
    INT32 base_size = g_h / 4;
    if (base_size < 140) base_size = 140;
    if (base_size > 400) base_size = 400;
    build_ubuntu_layers(base_size);
    build_windows_layers(base_size);

    INT32 cx = g_w / 2;
    INT32 cy = g_h / 2 - (g_h / 42);
    double icon_offset = (double)g_w * 0.115;

    /* Tight center dirty band containing logos, ripples, beam, and active OS label */
    INT32 band_x0 = cx - (INT32)(icon_offset + base_size * 0.96);
    INT32 band_x1 = cx + (INT32)(icon_offset + base_size * 0.96);
    INT32 band_y0 = cy - (INT32)(base_size * 0.98);
    INT32 band_y1 = cy + (INT32)(base_size * 0.96);
    if (band_x0 < 0) band_x0 = 0;
    if (band_y0 < 0) band_y0 = 0;
    if (band_x1 > g_w) band_x1 = g_w;
    if (band_y1 > g_h) band_y1 = g_h;

    /* Chrome bands (top header & bottom key hints — redrawn only when alpha/flash changes!) */
    INT32 hdr_y1 = g_h / 10 + 16;
    INT32 ftr_y0 = g_h - g_h / 7;

    int selected = g_default_os;
    double sel_pos = (double)selected;
    double sel_start_pos = sel_pos;
    double sel_move_t = 1.0;

    UINT64 tsc_start = read_tsc();
    double t = 0.0;
    double prev_t = 0.0;
    double cd_remaining = g_timeout_sec;

    double ubu_blink_start = -1.0;
    double win_blink_start = -1.0;
    int blink_armed = 0;

    double flash_left_t = -1.0;
    double flash_right_t = -1.0;
    double flash_enter_t = -1.0;

    int booting = 0;
    double boot_t = 0.0;
    int boot_blink_fired = 0;

    double last_chrome = -1.0;
    double last_fl = -1.0, last_fr = -1.0, last_fe = -1.0;

    /* Drain stray keypresses */
    EFI_INPUT_KEY key;
    while (!EFI_ERROR(uefi_call_wrapper(ST->ConIn->ReadKeyStroke, 2, ST->ConIn, &key))) {}

    for (;;) {
        /* Real wall-clock time via calibrated TSC — NEVER slow-motion on any GOP speed! */
        t = (double)(read_tsc() - tsc_start) / g_tsc_per_sec;
        double dt = t - prev_t;
        if (dt < 0.0) dt = 0.0;
        if (dt > 0.12) dt = 0.12;
        prev_t = t;

        /* 1. Poll keyboard non-blockingly every frame */
        while (!EFI_ERROR(uefi_call_wrapper(ST->ConIn->ReadKeyStroke, 2, ST->ConIn, &key))) {
            if (booting) continue;
            if (key.ScanCode == SCAN_RIGHT || key.ScanCode == SCAN_DOWN) {
                flash_right_t = t;
                if (selected != 1) {
                    sel_start_pos = sel_pos; sel_move_t = 0.0;
                    selected = 1; blink_armed = 1;
                    cd_remaining = g_timeout_sec;
                }
            } else if (key.ScanCode == SCAN_LEFT || key.ScanCode == SCAN_UP) {
                flash_left_t = t;
                if (selected != 0) {
                    sel_start_pos = sel_pos; sel_move_t = 0.0;
                    selected = 0; blink_armed = 1;
                    cd_remaining = g_timeout_sec;
                }
            } else if (key.UnicodeChar == L'\t') {
                sel_start_pos = sel_pos; sel_move_t = 0.0;
                selected = 1 - selected; blink_armed = 1;
                if (selected == 1) flash_right_t = t; else flash_left_t = t;
                cd_remaining = g_timeout_sec;
            } else if (key.UnicodeChar == L'\r' || key.UnicodeChar == L'\n' || key.UnicodeChar == L' ') {
                flash_enter_t = t;
                booting = 1; boot_t = 0.0; boot_blink_fired = 0;
            } else if (key.UnicodeChar == L'm' || key.UnicodeChar == L'M') {
                g_color_mode = !g_color_mode;
            } else if (key.UnicodeChar == L'g' || key.UnicodeChar == L'G') {
                boot_ubuntu(ImageHandle);
            } else if (key.ScanCode == SCAN_ESC) {
                uefi_call_wrapper(RT->ResetSystem, 4, EfiResetCold, EFI_SUCCESS, 0, NULL);
            }
        }

        /* 2. Snappy real-time animation progression */
        if (!booting && sel_move_t < 1.0) {
            sel_move_t = dmin(1.0, sel_move_t + dt / 0.28); /* crisp 280ms glide */
            double e = ease_in_out_cubic(sel_move_t);
            sel_pos = sel_start_pos + ((double)selected - sel_start_pos) * e;
            if (sel_move_t >= 1.0 && blink_armed) {
                blink_armed = 0;
                if (selected == 0) ubu_blink_start = t;
                else               win_blink_start = t;
            }
        }

        if (!booting && g_timeout_sec > 0.0) {
            cd_remaining -= dt;
            if (cd_remaining <= 0.0) {
                flash_enter_t = t;
                booting = 1; boot_t = 0.0; boot_blink_fired = 0;
            }
        }

        double center_glide = 0.0;
        double fade_out = 1.0;
        if (booting) {
            boot_t += dt;
            center_glide = ease_out_expo(clamp01(boot_t / 0.38)); /* snappy 380ms center glide */
            if (boot_t >= 0.38 && !boot_blink_fired) {
                boot_blink_fired = 1;
                if (selected == 0) ubu_blink_start = t;
                else               win_blink_start = t;
            }
            if (boot_t > 1.25) {
                fade_out = 1.0 - smoothstep(1.25, 1.58, boot_t);
            }
            if (boot_t >= 1.62) {
                clear_rect(0, 0, g_w, g_h);
                blit_rect(0, 0, g_w, g_h);
                if (selected == 0) boot_ubuntu(ImageHandle);
                else               boot_windows(ImageHandle);
                if (selected == 0) boot_windows(ImageHandle);
                else               boot_ubuntu(ImageHandle);
                return EFI_NOT_FOUND;
            }
        }

        double master = smoothstep(0.0, 0.25, t) * fade_out;
        double chrome = smoothstep(0.14, 0.42, t) * (1.0 - smoothstep(0.0, 0.24, boot_t));
        double mid_flight = 1.0 - my_fabs(sel_pos - 0.5) * 2.0;

        double fl = (flash_left_t >= 0.0 && (t - flash_left_t) < 0.22) ? (1.0 - (t - flash_left_t) / 0.22) : 0.0;
        double fr = (flash_right_t >= 0.0 && (t - flash_right_t) < 0.22) ? (1.0 - (t - flash_right_t) / 0.22) : 0.0;
        double fe = (flash_enter_t >= 0.0 && (t - flash_enter_t) < 0.26) ? (1.0 - (t - flash_enter_t) / 0.26) : 0.0;

        UINT8 u_r = 255, u_g = 255, u_b = 255;
        UINT8 w_r = 255, w_g = 255, w_b = 255;
        if (g_color_mode) {
            u_r = 233; u_g = 84;  u_b = 32;
            w_r = 0;   w_g = 164; w_b = 239;
        }
        UINT8 ar = sel_pos < 0.5 ? u_r : w_r;
        UINT8 ag = sel_pos < 0.5 ? u_g : w_g;
        UINT8 ab = sel_pos < 0.5 ? u_b : w_b;

        /* 3. Redraw ONLY the tight center dirty band (5x-10x faster!) */
        clear_rect(band_x0, band_y0, band_x1, band_y1);

        double beam_x = (double)cx + (sel_pos * 2.0 - 1.0) * icon_offset;
        double halo_x = beam_x * (1.0 - center_glide) + (double)cx * center_glide;
        draw_tight_halo((INT32)halo_x, cy, (INT32)(base_size * 0.78),
                        (g_color_mode ? 0.11 : 0.048) * master, ar, ag, ab);

        draw_divider(cx, cy, g_h / 22, chrome * master);

        double beam_hw = (double)base_size * 0.32 * (1.0 + mid_flight * 0.85);
        double core_hw = (double)base_size * 0.105 * (1.0 + mid_flight * 0.85);
        draw_horizon_beam(beam_x, (double)cy + base_size * 0.56, beam_hw, core_hw,
                          chrome * master, ar, ag, ab);

        /* Active OS name cleanly underneath beam */
        INT32 ls = g_h >= 1200 ? 3 : 2;
        const char *active_label = sel_pos < 0.5 ? "UBUNTU" : "WINDOWS 11";
        INT32 lw = text_width(active_label, ls, ls + 1);
        draw_text(active_label, (INT32)beam_x - lw / 2, (INT32)(cy + base_size * 0.68),
                  ls, ls + 1, 255, 255, 255, 0.92 * chrome * master);

        /* Ghost-echo silhouette ripples after centered boot blink starts */
        if (booting && boot_t >= 0.58) {
            const double e_start[2] = {0.58, 0.76};
            const double e_dur[2]   = {0.65, 0.72};
            const double e_max[2]   = {1.54, 1.84};
            const double e_peak[2]  = {0.24, 0.13};
            for (int e = 0; e < 2; e++) {
                double p = (boot_t - e_start[e]) / e_dur[e];
                if (p > 0.0 && p < 1.0) {
                    double ep = 1.0 - (1.0 - p) * (1.0 - p) * (1.0 - p);
                    double ea = (p < 0.18 ? (p / 0.18) : (1.0 - (p - 0.18) / 0.82)) * e_peak[e] * master;
                    double esc = 1.08 + ep * (e_max[e] - 1.08);
                    const SegLayer *full = selected == 0 ? &g_ubuntu_full : &g_windows_full;
                    UINT8 er = selected == 0 ? u_r : w_r;
                    UINT8 eg = selected == 0 ? u_g : w_g;
                    UINT8 eb = selected == 0 ? u_b : w_b;
                    draw_layer(full, cx, cy, esc, ea, 0.0, er, eg, eb, er, eg, eb);
                }
            }
        }

        double ubu_x = (double)cx - icon_offset;
        double win_x = (double)cx + icon_offset;
        double ubu_op = (0.30 + 0.70 * (1.0 - sel_pos)) * master;
        double win_op = (0.30 + 0.70 * sel_pos) * master;
        double ubu_sc = 0.92 + 0.14 * (1.0 - sel_pos);
        double win_sc = 0.92 + 0.14 * sel_pos;
        double ubu_y = (double)cy + (3.0 - 6.0 * (1.0 - sel_pos));
        double win_y = (double)cy + (3.0 - 6.0 * sel_pos);

        if (booting) {
            double exit_fade = 1.0 - smoothstep(0.04, 0.30, boot_t);
            double exit_shift = smoothstep(0.04, 0.34, boot_t) * (base_size * 0.22);
            if (selected == 0) {
                ubu_x = ubu_x * (1.0 - center_glide) + (double)cx * center_glide;
                ubu_y = ubu_y * (1.0 - center_glide) + (double)cy * center_glide;
                ubu_sc = ubu_sc * (1.0 - center_glide) + 1.12 * center_glide;
                ubu_op = master;
                win_x += exit_shift;
                win_op *= exit_fade;
            } else {
                win_x = win_x * (1.0 - center_glide) + (double)cx * center_glide;
                win_y = win_y * (1.0 - center_glide) + (double)cy * center_glide;
                win_sc = win_sc * (1.0 - center_glide) + 1.12 * center_glide;
                win_op = master;
                ubu_x -= exit_shift;
                ubu_op *= exit_fade;
            }
        }

        /* Crisp single smooth glow blink (snappier timing: 0.11s step, 0.28s pulse) */
        for (int i = 0; i < 3; i++) {
            BlinkState bs = eval_blink(t, ubu_blink_start, i, 0.11, 0.30);
            draw_layer(&g_ubuntu[i], (INT32)ubu_x, (INT32)ubu_y, ubu_sc * bs.scale,
                       ubu_op * bs.alpha, bs.glow * ubu_op,
                       255, 255, 255, u_r, u_g, u_b);
        }
        for (int i = 0; i < 4; i++) {
            BlinkState bs = eval_blink(t, win_blink_start, i, 0.10, 0.28);
            draw_layer(&g_windows[i], (INT32)win_x, (INT32)win_y, win_sc * bs.scale,
                       win_op * bs.alpha, bs.glow * win_op,
                       255, 255, 255, w_r, w_g, w_b);
        }

        blit_rect(band_x0, band_y0, band_x1, band_y1);

        /* 4. Redraw header & bottom key hints ONLY when they actually changed! */
        double chrome_now = chrome * master;
        if (my_fabs(chrome_now - last_chrome) > 0.008 ||
            my_fabs(fl - last_fl) > 0.02 ||
            my_fabs(fr - last_fr) > 0.02 ||
            my_fabs(fe - last_fe) > 0.02 ||
            (g_timeout_sec > 0.0 && !booting)) {
            clear_rect(0, 0, g_w, hdr_y1);
            draw_header(chrome_now, NULL);
            blit_rect(0, 0, g_w, hdr_y1);

            clear_rect(0, ftr_y0, g_w, g_h);
            if (!booting && g_timeout_sec > 0.0) {
                draw_countdown_bar(cx, ftr_y0 + 10, g_w / 14, cd_remaining / g_timeout_sec, chrome_now);
            }
            draw_key_hints(chrome_now, fl, fr, fe, NULL);
            blit_rect(0, ftr_y0, g_w, g_h);

            last_chrome = chrome_now;
            last_fl = fl; last_fr = fr; last_fe = fe;
        }

        uefi_call_wrapper(BS->Stall, 1, 8000); /* light cap (~120fps max; real speed via rdtsc!) */
    }
}
