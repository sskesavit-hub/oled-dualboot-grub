/*
 * OLED Dual-Boot Animated UEFI Bootloader (oled_boot.c)
 *
 * Runs directly inside UEFI via Graphics Output Protocol (GOP) at native
 * laptop resolution (1366x768, 1920x1080, 2560x1440, 4K, any aspect ratio).
 *
 * Matches the Remotion OLED Dual-Boot video:
 *   - Pure #000000 OLED background
 *   - Side-by-side vector-crisp Ubuntu (left) & Windows 11 (right)
 *   - Open velocity-stretched horizon beam selector (NO box, NO circle)
 *   - Single silky raised-cosine glow blink after landing on an icon:
 *       Windows 11: 1 -> 2 -> 3 -> 4 clockwise
 *       Ubuntu:     1 -> 2 -> 3 clockwise
 *   - Enter -> slides chosen OS to center -> single smooth blink ->
 *     twin ghost-echo silhouette ripples -> fade to black ->
 *     real UEFI chainload (LoadImage + StartImage)!
 *
 * Controls:
 *   Left / Right (or Up / Down / Tab): switch OS
 *   Enter / Space:                     boot selected OS
 *   M:                                 toggle Mono OLED <-> OS Color accents
 *   G:                                 fallback jump to GRUB immediately
 *   Esc:                               reboot to UEFI/reset
 */

#include <efi.h>
#include <efilib.h>

/* ---------------- Tiny freestanding math helpers (no libm needed!) ---------------- */
static double my_fabs(double x) { return x < 0.0 ? -x : x; }

static double my_sqrt(double x) {
    if (x <= 0.0) return 0.0;
    double g = x > 1.0 ? x : 1.0;
    for (int i = 0; i < 16; i++) g = 0.5 * (g + x / g);
    return g;
}

static double my_hypot(double x, double y) { return my_sqrt(x * x + y * y); }

static double my_sin(double x) {
    /* Wrap to [-pi, pi] */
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
    /* Range reduce via exp(x) = (exp(x/16))^16 */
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

/* ---------------- Precomputed crisp SDF segment sprites ---------------- */
/*
 * Each segment (3 for Ubuntu, 4 for Windows) stores 2 compact bytes per pixel:
 *   alpha (0..255) = crisp antialiased vector edge
 *   glow  (0..255) = smooth outer Gaussian halo falloff
 * Every 60fps frame only performs fast integer blends — zero trig per pixel!
 */
typedef struct {
    INT32 size;
    UINT8 *alpha; /* size * size */
    UINT8 *glow;  /* size * size */
} SegLayer;

static SegLayer g_ubuntu[3];
static SegLayer g_ubuntu_full; /* merged silhouette for ghost-echo ripples */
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
    const double scale = 256.0 / (double)size; /* generous padding for soft glow */

    const double head_ang[3] = {180.0, 300.0, 60.0};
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

                /* Soft outer glow halo around this segment's head & arc */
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

/* ---------------- Framebuffer & blending helpers ---------------- */
static EFI_GRAPHICS_OUTPUT_PROTOCOL *g_gop = NULL;
static EFI_GRAPHICS_OUTPUT_BLT_PIXEL *g_fb = NULL;
static INT32 g_w = 0, g_h = 0;

static void clear_fb(void) {
    ZeroMem(g_fb, (UINTN)(g_w * g_h) * sizeof(EFI_GRAPHICS_OUTPUT_BLT_PIXEL));
}

/* Screen/additive blend for pure OLED black (crisp, zero fog) */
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
    INT32 y0 = (INT32)(by - 14),     y1 = (INT32)(by + 14);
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
            double gl = my_exp(-(dy * dy) / 20.0) * my_exp(-(dx * dx) / (core_hw * core_hw * 1.5)) * 0.22;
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

static void present(void) {
    uefi_call_wrapper(g_gop->Blt, 10, g_gop, g_fb, EfiBltBufferToVideo,
                      0, 0, 0, 0, (UINTN)g_w, (UINTN)g_h, 0);
}

/* ---------------- Raised-cosine smooth blink wave (matches Remotion 1:1) ---------------- */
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
    double g = gw > 0.0 ? gw * gw * 0.78 : 0.0;
    bs.glow = g;
    bs.scale = 1.0 - 0.04 * (is_dip ? dip : 0.0) + 0.03 * g;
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
static double g_timeout_sec = 0.0; /* 0 = wait indefinitely for Enter */
static int g_color_mode = 0;       /* 0 = Mono OLED, 1 = OS Color accents */
static int g_default_os = 0;       /* 0 = Ubuntu, 1 = Windows */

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
        Print(L"GOP graphics unavailable — falling back to Ubuntu/Windows.\n");
        boot_ubuntu(ImageHandle);
        return boot_windows(ImageHandle);
    }

    g_w = (INT32)g_gop->Mode->Info->HorizontalResolution;
    g_h = (INT32)g_gop->Mode->Info->VerticalResolution;
    g_fb = (EFI_GRAPHICS_OUTPUT_BLT_PIXEL *)AllocateZeroPool(
        (UINTN)(g_w * g_h) * sizeof(EFI_GRAPHICS_OUTPUT_BLT_PIXEL));
    if (!g_fb) return EFI_OUT_OF_RESOURCES;

    read_config(ImageHandle);

    /* Scale logo size dynamically to ANY laptop screen resolution */
    INT32 base_size = g_h / 4; /* ~270px buffer @ 1080p (~200px visible mark) */
    if (base_size < 140) base_size = 140;
    if (base_size > 420) base_size = 420;
    build_ubuntu_layers(base_size);
    build_windows_layers(base_size);

    INT32 cx = g_w / 2;
    INT32 cy = g_h / 2 - (g_h / 48);
    double icon_offset = (double)g_w * 0.115; /* crisp balanced separation on any width */

    int selected = g_default_os;      /* 0 = Ubuntu, 1 = Windows */
    double sel_pos = (double)selected;
    double sel_start_pos = sel_pos;
    double sel_move_t = 1.0;

    double t = 0.0;
    const double dt = 1.0 / 60.0;     /* smooth 60fps pacing */
    double cd_remaining = g_timeout_sec;

    double ubu_blink_start = -1.0;
    double win_blink_start = -1.0;
    int blink_armed = 0;

    int booting = 0;
    double boot_t = 0.0;
    int boot_blink_fired = 0;

    /* Drain stray keypresses from firmware boot */
    EFI_INPUT_KEY key;
    while (!EFI_ERROR(uefi_call_wrapper(ST->ConIn->ReadKeyStroke, 2, ST->ConIn, &key))) {}

    for (;;) {
        /* 1. Poll keyboard non-blockingly every frame */
        while (!EFI_ERROR(uefi_call_wrapper(ST->ConIn->ReadKeyStroke, 2, ST->ConIn, &key))) {
            if (booting) continue;
            if (key.ScanCode == SCAN_RIGHT || key.ScanCode == SCAN_DOWN) {
                if (selected != 1) {
                    sel_start_pos = sel_pos; sel_move_t = 0.0;
                    selected = 1; blink_armed = 1;
                    cd_remaining = g_timeout_sec;
                }
            } else if (key.ScanCode == SCAN_LEFT || key.ScanCode == SCAN_UP) {
                if (selected != 0) {
                    sel_start_pos = sel_pos; sel_move_t = 0.0;
                    selected = 0; blink_armed = 1;
                    cd_remaining = g_timeout_sec;
                }
            } else if (key.UnicodeChar == L'\t') {
                sel_start_pos = sel_pos; sel_move_t = 0.0;
                selected = 1 - selected; blink_armed = 1;
                cd_remaining = g_timeout_sec;
            } else if (key.UnicodeChar == L'\r' || key.UnicodeChar == L'\n' || key.UnicodeChar == L' ') {
                booting = 1; boot_t = 0.0; boot_blink_fired = 0;
            } else if (key.UnicodeChar == L'm' || key.UnicodeChar == L'M') {
                g_color_mode = !g_color_mode;
            } else if (key.UnicodeChar == L'g' || key.UnicodeChar == L'G') {
                boot_ubuntu(ImageHandle);
            } else if (key.ScanCode == SCAN_ESC) {
                uefi_call_wrapper(RT->ResetSystem, 4, EfiResetCold, EFI_SUCCESS, 0, NULL);
            }
        }

        /* 2. Advance animation clocks */
        t += dt;
        if (!booting && sel_move_t < 1.0) {
            sel_move_t = dmin(1.0, sel_move_t + dt / 0.36);
            double e = ease_in_out_cubic(sel_move_t);
            sel_pos = sel_start_pos + ((double)selected - sel_start_pos) * e;
            /* Fire ONE silky blink strictly after the beam lands on the icon */
            if (sel_move_t >= 1.0 && blink_armed) {
                blink_armed = 0;
                if (selected == 0) ubu_blink_start = t;
                else               win_blink_start = t;
            }
        }

        /* Optional auto-boot countdown */
        if (!booting && g_timeout_sec > 0.0) {
            cd_remaining -= dt;
            if (cd_remaining <= 0.0) {
                booting = 1; boot_t = 0.0; boot_blink_fired = 0;
            }
        }

        double center_glide = 0.0;
        double fade_out = 1.0;
        if (booting) {
            boot_t += dt;
            center_glide = ease_out_expo(clamp01(boot_t / 0.56));
            if (boot_t >= 0.56 && !boot_blink_fired) {
                boot_blink_fired = 1;
                if (selected == 0) ubu_blink_start = t;
                else               win_blink_start = t;
            }
            if (boot_t > 1.75) {
                fade_out = 1.0 - smoothstep(1.75, 2.25, boot_t);
            }
            if (boot_t >= 2.30) {
                clear_fb(); present();
                if (selected == 0) boot_ubuntu(ImageHandle);
                else               boot_windows(ImageHandle);
                /* If chainload fails, fall back cleanly to the other loader */
                if (selected == 0) boot_windows(ImageHandle);
                else               boot_ubuntu(ImageHandle);
                return EFI_NOT_FOUND;
            }
        }

        double master = smoothstep(0.0, 0.35, t) * fade_out;
        double chrome = smoothstep(0.18, 0.55, t) * (1.0 - smoothstep(0.0, 0.32, boot_t));
        double mid_flight = 1.0 - my_fabs(sel_pos - 0.5) * 2.0;

        /* Accent RGB values */
        UINT8 u_r = 255, u_g = 255, u_b = 255;
        UINT8 w_r = 255, w_g = 255, w_b = 255;
        if (g_color_mode) {
            u_r = 233; u_g = 84;  u_b = 32;  /* Ubuntu orange */
            w_r = 0;   w_g = 164; w_b = 239; /* Windows cyan */
        }

        UINT8 ar = sel_pos < 0.5 ? u_r : w_r;
        UINT8 ag = sel_pos < 0.5 ? u_g : w_g;
        UINT8 ab = sel_pos < 0.5 ? u_b : w_b;

        /* 3. Compose pure #000000 OLED frame */
        clear_fb();

        double beam_x = (double)cx + (sel_pos * 2.0 - 1.0) * icon_offset;
        double halo_x = beam_x * (1.0 - center_glide) + (double)cx * center_glide;
        draw_tight_halo((INT32)halo_x, cy, (INT32)(base_size * 0.85),
                        (g_color_mode ? 0.11 : 0.05) * master, ar, ag, ab);

        draw_divider(cx, cy, g_h / 22, chrome * master);

        /* Open horizon beam with velocity stretch during glide */
        double beam_hw = (double)base_size * 0.32 * (1.0 + mid_flight * 0.85);
        double core_hw = (double)base_size * 0.105 * (1.0 + mid_flight * 0.85);
        draw_horizon_beam(beam_x, (double)cy + base_size * 0.56, beam_hw, core_hw,
                          chrome * master, ar, ag, ab);

        /* Ghost-echo silhouette ripples radiating from centered chosen OS */
        if (booting && boot_t >= 0.82) {
            const double e_start[2] = {0.82, 1.04};
            const double e_dur[2]   = {0.85, 0.90};
            const double e_max[2]   = {1.56, 1.88};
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

        /* Positions, scales, opacities */
        double ubu_x = (double)cx - icon_offset;
        double win_x = (double)cx + icon_offset;
        double ubu_op = (0.30 + 0.70 * (1.0 - sel_pos)) * master;
        double win_op = (0.30 + 0.70 * sel_pos) * master;
        double ubu_sc = 0.92 + 0.14 * (1.0 - sel_pos);
        double win_sc = 0.92 + 0.14 * sel_pos;
        double ubu_y = (double)cy + (3.0 - 6.0 * (1.0 - sel_pos));
        double win_y = (double)cy + (3.0 - 6.0 * sel_pos);

        if (booting) {
            double exit_fade = 1.0 - smoothstep(0.05, 0.42, boot_t);
            double exit_shift = smoothstep(0.05, 0.46, boot_t) * (base_size * 0.22);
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

        /* Draw Ubuntu (3 segments clockwise with smooth glow blink) */
        for (int i = 0; i < 3; i++) {
            BlinkState bs = eval_blink(t, ubu_blink_start, i, 0.16, 0.44);
            draw_layer(&g_ubuntu[i], (INT32)ubu_x, (INT32)ubu_y, ubu_sc * bs.scale,
                       ubu_op * bs.alpha, bs.glow * ubu_op,
                       255, 255, 255, u_r, u_g, u_b);
        }

        /* Draw Windows 11 (4 panes clockwise with smooth glow blink) */
        for (int i = 0; i < 4; i++) {
            BlinkState bs = eval_blink(t, win_blink_start, i, 0.14, 0.40);
            draw_layer(&g_windows[i], (INT32)win_x, (INT32)win_y, win_sc * bs.scale,
                       win_op * bs.alpha, bs.glow * win_op,
                       255, 255, 255, w_r, w_g, w_b);
        }

        /* Optional hairline countdown bar (only when timeout > 0) */
        if (!booting && g_timeout_sec > 0.0) {
            draw_countdown_bar(cx, g_h - g_h / 12, g_w / 14, cd_remaining / g_timeout_sec, chrome * master);
        }

        present();
        uefi_call_wrapper(BS->Stall, 1, 16000); /* ~60fps pacing */
    }
}
