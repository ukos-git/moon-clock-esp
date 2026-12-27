/* live.c -- the Linux/X11 kiosk live app (experimental port).
 *
 * The clock as a native Linux application: the SAME compile set as the
 * snapshot sim (the real device screens.c + styles.c + fonts, the
 * portable moon core, LVGL 9.6's SW renderer) running LIVE in an X11
 * window instead of writing PNGs:
 *
 *   - the wall clock is the SYSTEM clock (localtime in the stored tz —
 *     seeded at startup from the box's own default zone, applied by
 *     clock_tz_apply_stored at the bake), fed through the
 *     device's own path: action_clock_widget_label -> the HH:MM var,
 *     the seconds var, tick_user_widget_clock (the real odometer roll)
 *     and ui_tick (the seconds arc + the loaded screen's tick);
 *   - input: the X core pointer events -- the libinput touchscreen
 *     delivers its taps as ButtonPress/Motion/ButtonRelease -- drive
 *     ONE LVGL pointer indev, read ad hoc on every state change AND on
 *     every loop pass (the sim's --wheel manual lv_indev_read path,
 *     with the real monotonic stamp so a long press ages like the
 *     device's);
 *   - presentation: LVGL's FULL-render front buffer (s_fb, RGB565 --
 *     the device's one-atomic-whole-panel frame) is converted to the
 *     visual's packing (+ bilinearly scaled when the window is larger
 *     than the panel) and XPutImage'd on every flush: one present per
 *     rendered frame, the host shape of the flush invariant.
 *
 * Build:  app/build.sh live [--panel N]  ->  build[-N]/moon-clock-live
 * Run:    moon-clock-live [--fill] [--scale K] [--tz NAME] [--body moon|mars]
 *           --fill    the kiosk posture: a fullscreen window, the panel
 *                     bilinearly scaled to fit (letterboxed on black);
 *           --scale K force the panel->window scale factor (default:
 *                     fit-the-screen under --fill, 1:1 otherwise);
 *           --tz      the stored timezone NAME — the explicit override;
 *                     with no --tz the app follows the box's SYSTEM zone
 *                     ($TZ, then the /etc/localtime symlink);
 *           --body    seed the rendered body before the bake (the sky
 *                     page's BODY roller default);
 *           --sound N play sound N (0..3) once at boot -- the bench/test
 *                     affordance over the settings screen's preview path.
 * Escape or q quits; the window manager's close button quits; SIGTERM
 * and SIGINT exit cleanly (the systemd kiosk unit restarts the session
 * when the app does).
 *
 * The moon bake: stubs.c bakes the current phase ONCE at screen-create
 * (the snapshot determinism pin); live overrides the epoch with the
 * boot time via MOON_CLOCK_EPOCH so the glass shows TODAY's phase, and
 * silences the per-second stub log via MOON_CLOCK_QUIET. The hourly re-bake
 * (the device's TF hour cache) lands in the tick loop: every hour
 * boundary re-bakes at the new epoch.
 */
#include <dirent.h>
#include <limits.h>
#include <math.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include <X11/Xatom.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/keysym.h>

#include "actions.h"
#include "alarm_audio.h"
#include "clock.h"
#include "clock_types.h"
#include "clock_tz.h"
#include "idle_host.h"
#include "lvgl.h"
#include "moon_ui.h"
#include "screens.h"
#include "settings_store.h"
#include "ui.h"
#include "vars.h"

/* ---- the alarm audio path (audio_host.c) -------------------------------
   The device streams its five baked loops through the I2S codec; the host
   mirrors the synthesis into a WAV and spawns a player (aplay on the first
   non-USB card -- the bench's analog out). Live-only: set_live(false)
   leaves the snapshots silent. Declared up here because drain_events
   dismisses a ring on tap, before the wifi seam below. */
extern void sim_audio_set_live(bool on);
extern void sim_audio_preview(int id);
extern void sim_audio_ring_start(void);
extern void sim_audio_ring_start_for(int id, int passes);
extern void sim_audio_ring_stop(void);
extern bool sim_audio_ring_active(void);
extern void sim_audio_poll(void);

/* ---- the panel + the front buffer (the sim's shape) ------------------ */

#ifndef PANEL_SIZE
#define PANEL_SIZE 466
#endif
#define W PANEL_SIZE
#define H PANEL_SIZE

static uint8_t s_fb[W * H * 2]; /* RGB565 full-panel front buffer (LVGL FULL render) */
static uint8_t *s_src;          /* the RGB888 resample source (lazy) */

static volatile sig_atomic_t s_dirty = 1;
static volatile sig_atomic_t s_running = 1;

static uint32_t mono_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint32_t)((uint64_t)ts.tv_sec * 1000u + (uint64_t)ts.tv_nsec / 1000000u);
}

static uint32_t tick_cb(void) { return mono_ms(); }

static void flush_cb(lv_display_t *disp, const lv_area_t *area, uint8_t *px) {
    (void)area;
    (void)px;
    /* FULL render mode: s_fb already holds the finished frame -- the
       present happens in the loop, one whole panel per flush (the
       device's atomic-frame posture, host-shaped). */
    s_dirty = 1;
    lv_display_flush_ready(disp);
}

/* ---- the X11 window --------------------------------------------------- */

static Display *s_dpy;
static Window s_win;
static Atom s_wm_delete;
static int s_screen_w, s_screen_h;
static int s_win_w = W, s_win_h = H;     /* the window (fill: the screen) */
static int s_panel_w = W, s_panel_h = H; /* the panel rect inside it (letterbox) */
static int s_off_x, s_off_y;
static double s_scale = 1.0; /* panel -> window */
static XImage *s_ximg;
static GC s_gc;
static uint32_t *s_pix; /* win_w*win_h, packed per the visual's masks */
static unsigned r_mask, r_shift, g_mask, g_shift, b_mask, b_shift;

static void on_term(int sig) {
    (void)sig;
    s_running = 0;
}

static inline uint32_t pack_rgb(uint8_t r, uint8_t g, uint8_t b) {
    return (((uint32_t)r << r_shift) & r_mask) | (((uint32_t)g << g_shift) & g_mask) |
           (((uint32_t)b << b_shift) & b_mask);
}

/* The visual carries the masks but no shifts: the shift is the mask's
   lowest set bit (the 24/32bpp TrueColor default: B 0, G 8, R 16). */
static unsigned mask_shift(unsigned mask) {
    unsigned shift = 0;
    while (mask && !(mask & 1u)) {
        mask >>= 1;
        shift++;
    }
    return shift;
}

/* The panel rect + its offset inside the window (the letterbox bands
   stay black -- they were memset at (re)create and never written). */
static void x_apply_geometry(void) {
    int pw = (int)(W * s_scale + 0.5);
    int ph = (int)(H * s_scale + 0.5);
    s_off_x = (s_win_w - pw) / 2;
    s_off_y = (s_win_h - ph) / 2;
    if (s_off_x < 0)
        s_off_x = 0;
    if (s_off_y < 0)
        s_off_y = 0;
    if (s_off_x + pw > s_win_w)
        pw = s_win_w - s_off_x;
    if (s_off_y + ph > s_win_h)
        ph = s_win_h - s_off_y;
    s_panel_w = pw > 0 ? pw : 0;
    s_panel_h = ph > 0 ? ph : 0;
}

static void x_compute_scale(int fill, double override) {
    if (override > 0) {
        s_scale = override;
    } else if (fill) {
        int fit = s_screen_w < s_screen_h ? s_screen_w : s_screen_h;
        s_scale = (double)fit / (double)W;
    } else {
        s_scale = 1.0;
    }
    if (s_scale < 0.1)
        s_scale = 0.1;
    if (fill) {
        /* never larger than the screen (the letterbox centers it) */
        int fit = s_screen_w < s_screen_h ? s_screen_w : s_screen_h;
        double maxs = (double)fit / (double)W;
        if (s_scale > maxs)
            s_scale = maxs;
    } else if (s_scale > 8.0) {
        s_scale = 8.0;
    }
}

static void x_recreate_image(void) {
    if (s_ximg) {
        XDestroyImage(s_ximg); /* frees the pixel buffer we handed it */
        s_ximg = NULL;
        s_pix = NULL;
    }
    s_pix = malloc((size_t)s_win_w * s_win_h * 4);
    if (!s_pix) {
        fprintf(stderr, "live: out of memory\n");
        exit(1);
    }
    int scr = DefaultScreen(s_dpy);
    s_ximg = XCreateImage(s_dpy, DefaultVisual(s_dpy, scr), DefaultDepth(s_dpy, scr), ZPixmap, 0, (char *)s_pix,
                          s_win_w, s_win_h, 32, s_win_w * 4);
    if (!s_ximg) {
        fprintf(stderr, "live: XCreateImage failed\n");
        exit(1);
    }
    memset(s_pix, 0, (size_t)s_win_w * s_win_h * 4); /* the letterbox starts black */
}

static void x_init(int fill, double scale_override) {
    s_dpy = XOpenDisplay(NULL);
    if (!s_dpy) {
        fprintf(stderr, "live: cannot open the X display (DISPLAY=%s)\n",
                getenv("DISPLAY") ? getenv("DISPLAY") : "(unset)");
        exit(1);
    }
    int scr = DefaultScreen(s_dpy);
    s_screen_w = DisplayWidth(s_dpy, scr);
    s_screen_h = DisplayHeight(s_dpy, scr);
    if (DefaultDepth(s_dpy, scr) != 24 && DefaultDepth(s_dpy, scr) != 32) {
        fprintf(stderr, "live: unsupported screen depth %d (need 24 or 32)\n", DefaultDepth(s_dpy, scr));
        exit(1);
    }
    /* The pixel packing comes from the visual (the Screen struct carries
       no masks): the 24/32bpp TrueColor default is 0x00RRGGBB. */
    XVisualInfo vi_tpl = {.screen = scr, .depth = DefaultDepth(s_dpy, scr)};
    int nvi = 0;
    XVisualInfo *vi = XGetVisualInfo(s_dpy, VisualScreenMask | VisualDepthMask, &vi_tpl, &nvi);
    if (!vi) {
        fprintf(stderr, "live: no visual for depth %d\n", DefaultDepth(s_dpy, scr));
        exit(1);
    }
    r_mask = vi->red_mask;
    r_shift = mask_shift(r_mask);
    g_mask = vi->green_mask;
    g_shift = mask_shift(g_mask);
    b_mask = vi->blue_mask;
    b_shift = mask_shift(b_mask);
    XFree(vi);

    x_compute_scale(fill, scale_override);
    s_win_w = fill ? s_screen_w : (int)(W * s_scale + 0.5);
    s_win_h = fill ? s_screen_h : (int)(H * s_scale + 0.5);
    s_wm_delete = XInternAtom(s_dpy, "WM_DELETE_WINDOW", False);

    s_win = XCreateSimpleWindow(s_dpy, RootWindow(s_dpy, scr), 0, 0, s_win_w, s_win_h, 0, 0, 0);
    s_gc = XCreateGC(s_dpy, s_win, 0, NULL);
    /* The title + class: WM-friendly (openbox honors both) and findable
       for the bench (xwininfo -name "Moon Clock"). */
    XStoreName(s_dpy, s_win, "Moon Clock");
    {
        XClassHint ch;
        ch.res_name = (char *)"moon-clock";
        ch.res_class = (char *)"MoonClock";
        XSetClassHint(s_dpy, s_win, &ch);
    }
    x_apply_geometry();

    /* The blank cursor: a 1x1 all-zero source + mask bitmap draws
       nothing -- the kiosk glass never shows a pointer. */
    {
        XColor black;
        black.pixel = 0;
        black.red = black.green = black.blue = 0;
        black.flags = DoRed | DoGreen | DoBlue;
        Pixmap blank = XCreatePixmap(s_dpy, s_win, 1, 1, 1);
        GC gc = XCreateGC(s_dpy, blank, 0, NULL);
        XSetForeground(s_dpy, gc, 0);
        XFillRectangle(s_dpy, blank, gc, 0, 0, 1, 1);
        Cursor cur = XCreatePixmapCursor(s_dpy, blank, blank, &black, &black, 0, 0);
        XDefineCursor(s_dpy, s_win, cur);
        XFreeCursor(s_dpy, cur);
        XFreeGC(s_dpy, gc);
        XFreePixmap(s_dpy, blank);
    }

    XSelectInput(s_dpy, s_win,
                 ExposureMask | ButtonPressMask | ButtonReleaseMask | PointerMotionMask | KeyPressMask |
                     StructureNotifyMask);
    if (fill) {
        /* openbox honors _NET_WM_STATE_FULLSCREEN: edge-to-edge, no
           decorations, no taskbar -- the kiosk posture. */
        Atom net_wm_state = XInternAtom(s_dpy, "_NET_WM_STATE", False);
        Atom fs = XInternAtom(s_dpy, "_NET_WM_STATE_FULLSCREEN", False);
        XChangeProperty(s_dpy, s_win, net_wm_state, XA_ATOM, 32, PropModeReplace, (unsigned char *)&fs, 1);
    } else {
        XMoveWindow(s_dpy, s_win, (s_screen_w - s_win_w) / 2, (s_screen_h - s_win_h) / 2);
    }
    XSetWMProtocols(s_dpy, s_win, &s_wm_delete, 1);
    XMapWindow(s_dpy, s_win);
    XSync(s_dpy, False);
    x_recreate_image();
}

/* ---- the present: s_fb (RGB565) -> s_pix (packed) -> the window ------- */

static void render_src(void) {
    if (!s_src) {
        s_src = malloc((size_t)W * H * 3);
        if (!s_src) {
            fprintf(stderr, "live: out of memory\n");
            exit(1);
        }
    }
    const uint16_t *fb = (const uint16_t *)s_fb;
    for (size_t i = 0; i < (size_t)W * H; i++) {
        uint32_t p = fb[i];
        s_src[i * 3 + 0] = (uint8_t)(((p >> 11) & 0x1Fu) * 255u / 31u);
        s_src[i * 3 + 1] = (uint8_t)(((p >> 5) & 0x3Fu) * 255u / 63u);
        s_src[i * 3 + 2] = (uint8_t)((p & 0x1Fu) * 255u / 31u);
    }
}

static void present(void) {
    if (s_panel_w <= 0 || s_panel_h <= 0)
        return;
    render_src();
    const int pw = s_panel_w, ph = s_panel_h;
    if (fabs(s_scale - 1.0) < 1e-9) {
        /* 1:1: the direct convert-and-copy (no resample). */
        for (int dy = 0; dy < ph; dy++) {
            uint32_t *row = s_pix + (size_t)(s_off_y + dy) * s_win_w + s_off_x;
            const uint8_t *srow = s_src + (size_t)dy * W * 3;
            for (int dx = 0; dx < pw; dx++)
                row[dx] = pack_rgb(srow[dx * 3], srow[dx * 3 + 1], srow[dx * 3 + 2]);
        }
    } else {
        /* bilinear resample of the panel rect (the letterbox bands
           keep their black from the recreate memset). */
        const double inv = 1.0 / s_scale;
        for (int dy = 0; dy < ph; dy++) {
            uint32_t *row = s_pix + (size_t)(s_off_y + dy) * s_win_w + s_off_x;
            double fy = (dy + 0.5) * inv - 0.5;
            int y0 = (int)floor(fy);
            double ay = fy - y0;
            if (y0 < 0) {
                y0 = 0;
                ay = 0.0;
            }
            if (ay > 1.0)
                ay = 1.0;
            int y1 = (y0 + 1 < H) ? y0 + 1 : y0;
            const uint8_t *r0 = s_src + (size_t)y0 * W * 3;
            const uint8_t *r1 = s_src + (size_t)y1 * W * 3;
            for (int dx = 0; dx < pw; dx++) {
                double fx = (dx + 0.5) * inv - 0.5;
                int x0 = (int)floor(fx);
                double ax = fx - x0;
                if (x0 < 0) {
                    x0 = 0;
                    ax = 0.0;
                }
                if (ax > 1.0)
                    ax = 1.0;
                int x1 = (x0 + 1 < W) ? x0 + 1 : x0;
                const uint8_t *p00 = r0 + (size_t)x0 * 3;
                const uint8_t *p01 = r0 + (size_t)x1 * 3;
                const uint8_t *p10 = r1 + (size_t)x0 * 3;
                const uint8_t *p11 = r1 + (size_t)x1 * 3;
                double w00 = (1.0 - ax) * (1.0 - ay), w01 = ax * (1.0 - ay);
                double w10 = (1.0 - ax) * ay, w11 = ax * ay;
                row[dx] = pack_rgb((uint8_t)(p00[0] * w00 + p01[0] * w01 + p10[0] * w10 + p11[0] * w11 + 0.5),
                                   (uint8_t)(p00[1] * w00 + p01[1] * w01 + p10[1] * w10 + p11[1] * w11 + 0.5),
                                   (uint8_t)(p00[2] * w00 + p01[2] * w01 + p10[2] * w10 + p11[2] * w11 + 0.5));
            }
        }
    }
    XPutImage(s_dpy, s_win, s_gc, s_ximg, 0, 0, 0, 0, s_win_w, s_win_h);
    XFlush(s_dpy);
}

/* ---- the pointer indev (the sim's --wheel path, live) ------------------ */

static lv_indev_t *s_indev;
static lv_indev_state_t s_pt_state = LV_INDEV_STATE_RELEASED;
static lv_point_t s_pt = {0, 0};

/* Window pixel -> panel pixel: the panel is drawn scaled + letterboxed
   inside the window (--fill), so a touch point must be inverse-mapped
   before it reaches LVGL's panel space -- feeding raw window coords is
   the bench's "taps land in the wrong place" failure. Clamped to the
   panel (a letterbox-bar tap acts on the panel edge). */
static void panel_from_window(int wx, int wy, lv_point_t *p) {
    double px = ((double)wx - s_off_x) / s_scale;
    double py = ((double)wy - s_off_y) / s_scale;
    if (px < 0)
        px = 0;
    if (py < 0)
        py = 0;
    if (px > W - 1)
        px = W - 1;
    if (py > H - 1)
        py = H - 1;
    p->x = (int32_t)(px + 0.5);
    p->y = (int32_t)(py + 0.5);
}

static void indev_read_cb(lv_indev_t *indev, lv_indev_data_t *data) {
    (void)indev;
    data->state = s_pt_state;
    data->point = s_pt;
    /* The real monotonic stamp: LVGL's long-press machine ages a held
       point like on the device (the lv_tick_diff vs pr_timestamp check
       inside the indev read). */
    data->timestamp = mono_ms();
}

/* The last fire's start stamp (0 = none pending): the auto-dismiss
   (the device's ui_tick cap branch, at the user's STORED duration)
   hands the fired alarm screen over to the home screen once the
   duration elapsed, without a press. Unsigned ms, elapsed-compared
   like the scan hold so the wrap is safe. */
static uint32_t s_alarm_fire_ms = 0;
static uint32_t s_alarm_dismiss_ms = 0; /* the fire's dismiss duration: the
                                         * configured seconds, or the strike
                                         * count for a church-bell fire */

/* The church bell's strike count for a fire at hour:minute with the
   bell's period N (minutes): the top of every hour strikes the 12-hour
   clock number (12 at noon and midnight), a sub-hour fire at NN:MM
   strikes MM/N. Mirrored in components/ui/actions.c -- keep in sync. */
static int church_bell_strikes(int hour, int minute, int period_min) {
    if (minute <= 0) {
        int h = hour % 12;
        return h == 0 ? 12 : h;
    }
    int k = minute / (period_min > 0 ? period_min : 60);
    return k < 1 ? 1 : k;
}

static void pump_input(void) { lv_indev_read(s_indev); }

static void drain_events(void) {
    XEvent ev;
    while (XPending(s_dpy)) {
        XNextEvent(s_dpy, &ev);
        switch (ev.type) {
        case ButtonPress:
            if (ev.xbutton.button == Button1) {
                if (sim_audio_ring_active()) {
                    /* The host's dismiss: a tap on the glass stops the ring
                       and returns home (the device dismisses on touch too).
                       The tap does not reach the UI underneath. */
                    sim_audio_ring_stop();
                    s_alarm_fire_ms = 0;
                    s_alarm_dismiss_ms = 0;
                    loadScreen(SCREEN_ID_MODEM_SLEEP);
                    ui_tick();
                    break;
                }
                /* The alarm screen is a one-way door ONLY while a ring is
                   live (above). Once the ring ended on its own (the WAV ran
                   out) -- or never sounded -- a tap must dismiss the fired
                   alarm screen back home like the device's touch-dismiss
                   does; without it the glass stays on the alarm screen
                   forever (the "crashed" glass of 2026-12-25: taps landed
                   on a screen with no handler). */
                if (ui_current_screen() == SCREEN_ID_ALARM) {
                    s_alarm_fire_ms = 0;
                    s_alarm_dismiss_ms = 0;
                    loadScreen(SCREEN_ID_MODEM_SLEEP);
                    ui_tick();
                    break;
                }
                s_pt_state = LV_INDEV_STATE_PRESSED;
                panel_from_window(ev.xbutton.x, ev.xbutton.y, &s_pt);
                pump_input(); /* the press lands between two loop passes */
            }
            break;
        case ButtonRelease:
            if (ev.xbutton.button == Button1) {
                s_pt_state = LV_INDEV_STATE_RELEASED;
                pump_input(); /* ... and so does the release: a fast tap
                                 still reads as press-then-release (the
                                 click), whatever the loop cadence. */
            }
            break;
        case MotionNotify:
            if (s_pt_state == LV_INDEV_STATE_PRESSED) {
                panel_from_window(ev.xmotion.x, ev.xmotion.y, &s_pt);
                pump_input(); /* the roller drag */
            }
            break;
        case KeyPress: {
            KeySym ks = XLookupKeysym(&ev.xkey, 0);
            if (ks == XK_Escape || ks == XK_q)
                s_running = 0;
            break;
        }
        case Expose:
            s_dirty = 1; /* re-present the last frame */
            break;
        case ConfigureNotify:
            if (ev.xconfigure.width != s_win_w || ev.xconfigure.height != s_win_h) {
                s_win_w = ev.xconfigure.width;
                s_win_h = ev.xconfigure.height;
                x_apply_geometry();
                x_recreate_image();
                s_dirty = 1;
            }
            break;
        case ClientMessage:
            if ((Atom)ev.xclient.data.l[0] == s_wm_delete)
                s_running = 0;
            break;
        }
    }
}

/* ---- host wifi tracking -----------------------------------------------
   The live app tracks the box's REAL wifi connection: every 10 s one
   shell command probes it (MOON_CLOCK_WIFI_CMD overrides the probe for
   the bench -- both branches are testable without touching a live wifi
   stack), the result feeds the connection seam (stubs.c: the wifi
   screen's indicator + the real SSID leading the settings list) and every
   transition is logged -- the kiosk log (/tmp/moon-clock-live.log) is the
   tracking feed. Default probe chain (the branches answer in order and
   the parser reads iw-shaped lines): nmcli's AP table (NetworkManager),
   iw's link state, wpa_cli status mapped to the same shapes (networkd +
   wpa_supplicant boxes whose ctrl socket the kiosk user may read), then
   a last-resort sysfs read of each wl* carrier (permission-free state on
   every stack -- no SSID, but the indicator is real). */

extern void sim_wifi_set_state(bool connected, const char *ssid);
extern void sim_wifi_set_live(bool on);
extern void sim_wifi_feed_scan(const char *const *ssids, const int8_t *rssis, int n);
extern void (*sim_wifi_scan_cb)(void);

static uint32_t s_wifi_next_poll_ms;
static int s_wifi_last = -1; /* -1 unknown, 0 disconnected, 1 connected */
static char s_wifi_last_ssid[33];

static void wifi_host_poll(void) {
    const char *cmd = getenv("MOON_CLOCK_WIFI_CMD");
    if (!cmd || !*cmd) {
        cmd = "nmcli -t -f ACTIVE,SSID dev wifi 2>/dev/null | head -3; "
              "iw dev 2>/dev/null | grep -E 'Connected to|Not connected|SSID:' | head -3; "
              "st=$(wpa_cli status 2>/dev/null | sed -n 's/^wpa_state=//p'); "
              "if [ -n \"$st\" ]; then if [ \"$st\" = COMPLETED ]; then echo 'Connected to'; "
              "else echo 'Not connected.'; fi; id=$(wpa_cli status 2>/dev/null | sed -n 's/^ssid=//p'); "
              "[ -n \"$id\" ] && echo \"SSID: $id\"; fi; "
              "for d in /sys/class/net/wl*; do [ -f \"$d/carrier\" ] || continue; "
              "if [ \"$(cat \"$d/carrier\" 2>/dev/null)\" = 1 ]; then echo 'Connected to'; "
              "else echo 'Not connected.'; fi; done";
    }
    char buf[256];
    bool connected = false;
    bool have_conn = false;
    char ssid[33] = "";
    FILE *p = popen(cmd, "r");
    if (!p)
        return;
    size_t got = fread(buf, 1, sizeof buf - 1, p);
    buf[got] = 0;
    pclose(p);
    /* nmcli terse rows: "*:SSID" / "yes:SSID" for the current AP;
       iw link lines: "Connected to ...", "Not connected.", "SSID: name". */
    char *line = buf;
    while (line && *line) {
        char *nl = strchr(line, '\n');
        if (nl)
            *nl = 0;
        if (!strncmp(line, "*:", 2) || !strncmp(line, "yes:", 4)) {
            connected = true;
            have_conn = true;
            snprintf(ssid, sizeof ssid, "%s", line + (line[0] == '*' ? 2 : 4));
        } else if (!strncmp(line, "Connected to", 12)) {
            connected = true;
            have_conn = true;
        } else if (!strncmp(line, "Not connected", 13)) {
            connected = false;
            have_conn = true;
        } else if (!strncmp(line, "SSID:", 5) && !ssid[0]) {
            char *c = line + 5;
            while (*c == ' ' || *c == '\t')
                c++;
            snprintf(ssid, sizeof ssid, "%s", c);
        }
        line = nl ? nl + 1 : NULL;
    }
    if (!have_conn)
        return; /* the probe answered nothing -- keep the last state */
    if (s_wifi_last >= 0 && connected == (s_wifi_last == 1) && strcmp(ssid, s_wifi_last_ssid) == 0)
        return; /* unchanged: no seam write, no log line */
    s_wifi_last = connected ? 1 : 0;
    snprintf(s_wifi_last_ssid, sizeof s_wifi_last_ssid, "%s", ssid);
    sim_wifi_set_state(connected, ssid);
    printf("[wifi] %s%s%s\n", connected ? "connected" : "disconnected", ssid[0] ? ": " : "", ssid);
    ui_tick(); /* recolour the indicator / re-seed the list where up */
}

/* ---- the box's default timezone ----------------------------------------
   The Linux app follows the box's SYSTEM zone: a board carries its own
   curated zone list because it has no OS timezone, but the kiosk glass
   sits on a machine whose default zone IS the locality -- anything else
   (a hardcoded bench city, a stale persisted choice) shows the wrong
   time. Resolution order: $TZ, then the /etc/localtime symlink target
   with its zoneinfo prefix stripped (the resolution glibc itself
   follows). An in-table name goes through the settings store (the table
   supplies the POSIX rule AND the observer city the moon viewport tilts
   with); an out-of-table system zone (Etc/UTC, a raw POSIX string) goes
   through the raw seam (MOON_CLOCK_TZ_RAW): the correct time, but the
   north-up viewport -- no observer city exists for it. Returns a
   malloc'd name, or NULL when nothing answers. */
static char *system_tz_name(void) {
    const char *env = getenv("TZ");
    if (env && env[0])
        return strdup(env);
    char path[PATH_MAX];
    ssize_t n = readlink("/etc/localtime", path, sizeof path - 1);
    if (n <= 0)
        return NULL;
    path[n] = 0;
    static const char *prefixes[] = {"/usr/share/zoneinfo/", "/usr/lib/zoneinfo/", "/usr/share/lib/zoneinfo/"};
    for (size_t i = 0; i < sizeof(prefixes) / sizeof(prefixes[0]); i++) {
        size_t plen = strlen(prefixes[i]);
        if (!strncmp(path, prefixes[i], plen))
            return strdup(path + plen);
    }
    return NULL;
}

/* ---- the real wifi scan (live only) ------------------------------------
   The wifi screen's scan runs through the box's real stack: wpa_cli over
   the ctrl socket, which the kiosk user cannot reach -- so the scan runs
   under sudo -n (passwordless on the bench box) into a temp file and the
   loop feeds the parsed list into the stub seam when the file lands. A
   scan that cannot run (no sudo, no wl interface) feeds an EMPTY list and
   the screen shows its NO APS FOUND placeholder -- never the stub's
   canned five (those stay snapshot state). */
#define SCAN_MAX 8
static bool s_scan_pending = false;
static uint32_t s_scan_start_ms = 0;
static pid_t s_scan_pid = -1;
static int s_scan_seq = 0;                   /* one temp-file pair per scan */
static char s_scan_txt[64], s_scan_done[64]; /* the current scan's files */

static void wifi_scan_request(void) {
    char ifname[32] = "";
    DIR *d = opendir("/sys/class/net");
    struct dirent *de;
    while (d && (de = readdir(d))) {
        if (!strncmp(de->d_name, "wl", 2)) {
            snprintf(ifname, sizeof ifname, "%s", de->d_name);
            break;
        }
    }
    if (d)
        closedir(d);
    if (!ifname[0]) {
        sim_wifi_feed_scan(NULL, NULL, 0);
        return;
    }
    snprintf(s_scan_txt, sizeof s_scan_txt, "/tmp/moon-clock-scan-%d.txt", ++s_scan_seq);
    snprintf(s_scan_done, sizeof s_scan_done, "/tmp/moon-clock-scan-%d.done", s_scan_seq);
    char cmd[320];
    snprintf(cmd, sizeof cmd,
             "sudo -n wpa_cli -i %s scan >/dev/null 2>&1; sleep 4; "
             "sudo -n wpa_cli -i %s scan_results > %s 2>/dev/null; touch %s",
             ifname, ifname, s_scan_txt, s_scan_done);
    pid_t pid = fork();
    if (pid < 0) {
        sim_wifi_feed_scan(NULL, NULL, 0);
        return;
    }
    if (pid == 0) {
        execl("/bin/sh", "sh", "-c", cmd, (char *)NULL);
        _exit(127);
    }
    /* A superseded scan's shell keeps writing to ITS OWN (old) paths and
       is harmless; this request watches only the new pair. */
    s_scan_pid = pid;
    s_scan_pending = true;
    s_scan_start_ms = mono_ms();
    printf("[wifi] scan requested on %s\n", ifname);
}

/* Feed the parsed scan_results (bssid / frequency / signal / flags / ssid)
   into the stub seam; give up after 15 s so the screen never hangs on
   SCANNING. */
static void wifi_scan_poll(void) {
    if (s_scan_pid > 0) {
        int st;
        if (waitpid(s_scan_pid, &st, WNOHANG) == s_scan_pid)
            s_scan_pid = -1;
    }
    if (!s_scan_pending)
        return;
    bool done = access(s_scan_done, F_OK) == 0;
    if (!done && mono_ms() - s_scan_start_ms > 15000)
        done = true;
    if (!done)
        return;
    static char ssid_list[SCAN_MAX][33];
    static int8_t rssi_list[SCAN_MAX];
    const char *ptrs[SCAN_MAX]; /* the feed takes an array of POINTERS --
                                   casting the row array would stride rows
                                   at pointer size (the segfault this fixes) */
    int n = 0;
    FILE *f = fopen(s_scan_txt, "r");
    if (f) {
        char line[256];
        int first = 1;
        while (fgets(line, sizeof line, f) && n < SCAN_MAX) {
            if (first) {
                first = 0;
                continue; /* the header line */
            }
            char *tab = line;
            int8_t r = -50;
            for (int field = 0; field < 2 && tab; field++) {
                char *nx = strchr(tab, '\t');
                if (!nx)
                    break;
                if (field == 1)
                    r = (int8_t)strtol(nx + 1, NULL, 10);
                tab = nx + 1;
            }
            /* ssid = the field after the 4th tab (flags may contain spaces) */
            tab = line;
            for (int field = 0; field < 4 && tab; field++) {
                char *nx = strchr(tab, '\t');
                if (!nx)
                    break;
                tab = nx + 1;
            }
            if (tab) {
                tab[strcspn(tab, "\r\n")] = 0;
                if (tab[0]) {
                    /* One entry per SSID: a dual-band router answers with
                       two rows per network (2.4 + 5 GHz, two BSSIDs) and
                       the list shows NETWORKS, not radios -- the stronger
                       band's signal wins. */
                    int dup = -1;
                    for (int i = 0; i < n; i++)
                        if (strcmp(ssid_list[i], tab) == 0) {
                            dup = i;
                            break;
                        }
                    if (dup >= 0) {
                        if (r > rssi_list[dup])
                            rssi_list[dup] = r;
                    } else {
                        snprintf(ssid_list[n], 33, "%s", tab);
                        ptrs[n] = ssid_list[n];
                        rssi_list[n] = r;
                        n++;
                    }
                }
            }
        }
        fclose(f);
    }
    sim_wifi_feed_scan(ptrs, rssi_list, n);
    s_scan_pending = false;
    unlink(s_scan_txt);
    unlink(s_scan_done);
}

/* ---- the system clock through the device's own tick path -------------- */

static void clock_update(void) {
    struct timespec ts;
    clock_gettime(CLOCK_REALTIME, &ts);
    struct tm tmv;
    /* The stored zone: clock_tz_apply_stored (at the bake) did the
       setenv+tzset, so localtime_r reads the clock's own timezone. */
    localtime_r(&ts.tv_sec, &tmv);
    clock_time_t t;
    t.year = tmv.tm_year + 1900;
    t.month = tmv.tm_mon + 1;
    t.day = tmv.tm_mday;
    t.hour = tmv.tm_hour;
    t.minute = tmv.tm_min;
    t.second = tmv.tm_sec;
    clock_set_time(&t);                                    /* the stub's store (the time-entry screen's seed) */
    action_clock_widget_label(t.hour, t.minute, t.second); /* -> the HH:MM var */
    set_var_clock_seconds(t.second);                       /* -> the seconds arc */
    tick_user_widget_clock(OBJECTS_CLOCK_WIDGET_SLOT);     /* the real widget tick (the HH:MM roll) */
    ui_tick();                                             /* the real screen tick (the arc + the screen) */
    /* The deep-sleep countdown (the host shape of the device's RTC
       alarm): idle_host.c's deadline, armed at the light-sleep entry;
       its expiry enters deep sleep. Invisible until it fires, as the
       alarm is on the device. */
    live_idle_tick();
    /* The hourly moon re-bake (the host shape of the device's TF hour
       cache): at each hour boundary re-bake the phase at the new epoch
       (stubs.c's sim_bake_moon behind moon_ui_bake_now) -- a 24/7 glass
       otherwise shows the boot-time phase forever. The first call only
       records the hour: create_image already baked at boot. One bake
       costs a few hundred ms on the bench box -- once an hour. */
    static int s_bake_hour = -1;
    if (s_bake_hour < 0) {
        s_bake_hour = tmv.tm_hour;
    } else if (tmv.tm_hour != s_bake_hour) {
        s_bake_hour = tmv.tm_hour;
        moon_ui_bake_now(ts.tv_sec);
    }
    /* The alarm ring (the host shape of the device's alarm machine): the
       stub's stored fixed rule (hour/minute/dow mask) fires here -- on the
       matching minute, once -- the sound loops from the WAV player and a
       tap on the glass dismisses (drain_events). */
    static int s_ring_fired_key = -1;
    int ah = 0, am = 0;
    uint8_t mask = 0;
    if (clock_alarm_get_fixed_rule(&ah, &am, &mask) == ESP_OK) {
        const int key = tmv.tm_hour * 60 + tmv.tm_min;
        if (key != s_ring_fired_key && tmv.tm_hour == ah && tmv.tm_min == am && (mask & (1 << tmv.tm_wday))) {
            s_ring_fired_key = key;
            printf("[audio] alarm fire %02d:%02d\n", ah, am);
            s_alarm_fire_ms = mono_ms(); /* the auto-dismiss clock starts here */
            s_alarm_dismiss_ms = (uint32_t)settings_alarm_auto_dismiss_sec() * 1000u;
            sim_audio_ring_start();
            loadScreen(SCREEN_ID_ALARM);
            ui_tick();
        }
    } else {
        s_ring_fired_key = -1; /* no rule: nothing to fire, re-arm */
    }
    /* The interval rule (the device's every-N-minutes grid): fire on
       every minute that is a multiple of N -- the grid restarts at 00:00,
       so the tick needs no per-arm state and a runtime change of N takes
       effect at the next multiple. While the store's church_bell flag is
       set the same grid IS the church bell: the strike count from the
       fire time rides the ring (K passes of the bell loop) and the
       dismiss too; otherwise it is the pomodoro (the selected sound, the
       configured dismiss). A tap dismisses either; the next multiple
       still fires. */
    int pomo = clock_alarm_get_interval_rule();
    if (pomo > 0 && pomo <= 1440) {
        const int key = tmv.tm_hour * 60 + tmv.tm_min;
        static int s_pomo_last_key = -1;
        if (key != s_pomo_last_key && key % pomo == 0) {
            s_pomo_last_key = key;
            s_alarm_fire_ms = mono_ms(); /* the auto-dismiss clock starts here */
            if (settings_church_bell()) {
                const int strikes = church_bell_strikes(tmv.tm_hour, tmv.tm_min, pomo);
                printf("[audio] church bell fire (%02d:%02d, %d strike%s)\n", tmv.tm_hour, tmv.tm_min, strikes,
                       strikes == 1 ? "" : "s");
                s_alarm_dismiss_ms = (uint32_t)strikes * 1000u;
                sim_audio_ring_start_for(ALARM_SOUND_CHURCH_BELL, strikes);
            } else {
                printf("[audio] pomodoro fire (every %d min)\n", pomo);
                s_alarm_dismiss_ms = (uint32_t)settings_alarm_auto_dismiss_sec() * 1000u;
                sim_audio_ring_start();
            }
            loadScreen(SCREEN_ID_ALARM);
            ui_tick();
        }
    }
    /* The auto-dismiss at the fire's duration (the stored seconds, or the
       strike count for a church-bell fire -- the device's ui_tick reads
       the same per-fire value): once the fired alarm screen has been up
       this long without a press, it hands over to the home screen -- ring
       stop included (idempotent). */
    if (s_alarm_fire_ms != 0 && mono_ms() - s_alarm_fire_ms >= s_alarm_dismiss_ms) {
        const uint32_t dur_s = s_alarm_dismiss_ms / 1000u;
        s_alarm_fire_ms = 0;
        s_alarm_dismiss_ms = 0;
        if (ui_current_screen() == SCREEN_ID_ALARM) {
            printf("[alarm] auto-dismiss after %u s (no press)\n", dur_s);
            sim_audio_ring_stop();
            loadScreen(SCREEN_ID_MODEM_SLEEP);
            ui_tick();
        }
    }
    /* The home's alarm line (prefix + next fire) recomputes when the
       minute turns or a rule changes -- the device's minute-tick path
       (refresh_alarm_display reads the scheduler's next fire, and the
       interval grid's next minute -- pomodoro or church bell -- belongs
       to it). */
    static int s_disp_key = -1, s_disp_pomo = -2, s_disp_fh = -1, s_disp_fm = -1, s_disp_mask = -1, s_disp_bell = -1;
    int fh = 0, fm = 0;
    uint8_t fmask = 0;
    const int has_fixed = (clock_alarm_get_fixed_rule(&fh, &fm, &fmask) == ESP_OK);
    const int bell_on = settings_church_bell() ? 1 : 0;
    const int dkey = tmv.tm_hour * 60 + tmv.tm_min;
    if (dkey != s_disp_key || pomo != s_disp_pomo || bell_on != s_disp_bell || (has_fixed ? fh : -1) != s_disp_fh ||
        (has_fixed ? fm : -1) != s_disp_fm || (has_fixed ? fmask : 0) != s_disp_mask) {
        s_disp_key = dkey;
        s_disp_pomo = pomo;
        s_disp_bell = bell_on;
        s_disp_fh = has_fixed ? fh : -1;
        s_disp_fm = has_fixed ? fm : -1;
        s_disp_mask = has_fixed ? fmask : 0;
        action_update_alarm_display(NULL);
    }
}

int main(int argc, char **argv) {
    int fill = 0;
    double scale = 0.0;
    const char *tz = NULL;
    const char *body = NULL;
    int sound = -1;
    int do_scan = 0;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--fill")) {
            fill = 1;
        } else if (!strcmp(argv[i], "--scale") && i + 1 < argc) {
            scale = atof(argv[++i]);
        } else if (!strcmp(argv[i], "--tz") && i + 1 < argc) {
            tz = argv[++i];
        } else if (!strcmp(argv[i], "--body") && i + 1 < argc) {
            body = argv[++i];
        } else if (!strcmp(argv[i], "--sound") && i + 1 < argc) {
            sound = atoi(argv[++i]); /* bench/test: play one sound once at boot */
        } else if (!strcmp(argv[i], "--scan")) {
            do_scan = 1; /* bench/test: run one real wifi scan at boot */
        } else {
            fprintf(
                stderr,
                "usage: moon-clock-live [--fill] [--scale K] [--tz NAME] [--body moon|mars] [--sound N] [--scan]\n");
            return 2;
        }
    }

    signal(SIGTERM, on_term);
    signal(SIGINT, on_term);
    signal(SIGPIPE, SIG_IGN);
    /* stdout is already line-buffered: stubs.c's settings-load
       constructor set it before its first printf (a setvbuf here would
       be ignored -- the stream holds buffered data by now). */

    /* The live posture: the bake epoch is the boot time (the snapshots
       pin the stub's default), the stub's per-second chatter is off. */
    char ep[24];
    snprintf(ep, sizeof ep, "%lld", (long long)time(NULL));
    setenv("MOON_CLOCK_EPOCH", ep, 1);
    setenv("MOON_CLOCK_QUIET", "1", 1);
    /* The timezone, before the bake (the bake leg applies the zone):
       --tz is the explicit override; with no --tz the app follows the
       box's SYSTEM zone (system_tz_name) so the glass shows the
       machine's locality -- overriding any zone an older session
       persisted (the retired first-boot seeding could pin a bench city
       the box is not in). An IN-TABLE zone goes through the store
       (clock_tz_apply_stored at the bake: the curated POSIX rule + the
       observer city); an OUT-OF-TABLE zone (Etc/UTC, a raw POSIX
       string) goes through the raw seam (MOON_CLOCK_TZ_RAW ->
       clock_tz_apply_name's out-of-table path: the correct time, the
       north-up viewport -- no observer city exists for it). */
    if (!tz) {
        char *sys_tz = system_tz_name();
        if (sys_tz) {
            if (clock_tz_index_of(sys_tz) >= 0) {
                printf("[live] timezone: the system zone %s\n", sys_tz);
                settings_set_timezone(sys_tz);
            } else {
                printf("[live] timezone: the system zone %s (not a curated zone; applied raw, north-up)\n", sys_tz);
                setenv("MOON_CLOCK_TZ_RAW", sys_tz, 1);
            }
            free(sys_tz);
        }
    } else if (clock_tz_index_of(tz) >= 0) {
        settings_set_timezone(tz); /* before the bake: clock_tz_apply_stored reads it */
    } else {
        printf("[live] timezone: --tz %s (not a curated zone; applied raw, north-up)\n", tz);
        setenv("MOON_CLOCK_TZ_RAW", tz, 1);
    }
    if (body)
        settings_set_body(body); /* before create_screens bakes */
    /* The audio path is live-only (the snapshots stay silent); --sound
       plays one sound once at boot as the bench/test affordance (the
       settings screen's preview path). */
    sim_audio_set_live(true);
    if (sound >= 0)
        sim_audio_preview(sound);
    /* The wifi port's live gate + scan trigger (the canned five stay
       snapshot state; the glass lists the box's real scan). */
    sim_wifi_set_live(true);
    sim_wifi_scan_cb = wifi_scan_request;
    if (do_scan)
        wifi_scan_request();

    lv_init();
    /* The tick callback comes AFTER lv_init (the sim's rule: lv_init's
       LV_GLOBAL_INIT zeroes the globals). */
    lv_tick_set_cb(tick_cb);
    lv_display_t *disp = lv_display_create(W, H);
    lv_display_set_flush_cb(disp, flush_cb);
    lv_display_set_buffers(disp, s_fb, NULL, sizeof s_fb, LV_DISPLAY_RENDER_MODE_FULL);
    lv_display_set_default(disp);

    s_indev = lv_indev_create();
    lv_indev_set_type(s_indev, LV_INDEV_TYPE_POINTER);
    lv_indev_set_read_cb(s_indev, indev_read_cb);

    /* The idle ladder's boot (idle_host.c): seed the timeout from the
       store, register the indev activity callbacks; live_idle_tick runs
       the countdown check from clock_update. */
    live_idle_boot();

    create_screens(); /* real device code: theme + all 17 screens */
    /* The device's boot loads the home (airplane/modem-sleep) clock screen
       through the loadScreen choke point; create_screens only BUILDS.
       Without the load there is no active screen: LVGL renders nothing,
       s_fb stays zero and the glass is black forever (the bench failure
       this line fixes -- the sim's capture modes each loadScreen
       explicitly for exactly this reason). */
    loadScreen(SCREEN_ID_MODEM_SLEEP);
    ui_tick();      /* seed the screen's widgets from the stubbed state */
    clock_update(); /* the system time lands BEFORE the first frame */

    x_init(fill, scale);

    /* The first frame: one full render -> flush -> present. */
    lv_refr_now(disp);
    if (s_dirty) {
        present();
        s_dirty = 0;
    }

    time_t last_sec = time(NULL);
    uint32_t last_refr_ms = 0;
    while (s_running) {
        drain_events();
        pump_input();     /* keep the indev state machine alive (the long-press aging) */
        sim_audio_poll(); /* reap a finished preview player */
        wifi_scan_poll(); /* feed the wifi screen's scan when it lands */
        time_t now_sec = time(NULL);
        if (now_sec != last_sec) {
            last_sec = now_sec;
            clock_update();
        }
        lv_timer_handler();
        /* The render pump -- the sim's pump() lesson: lv_timer_handler
           runs the timers and the animations, but the display refresh
           is NOT timer-driven in this configuration (the sim always
           ends its pump with an explicit lv_refr_now, and so does the
           live loop): reframe at ~20 Hz. lv_refr_now is a no-op while
           nothing is invalidated; when something is (the arc's slew,
           the HH:MM roll, a screen switch) it renders + flushes and
           the present below pushes the whole panel. The throttle also
           self-heals a first frame the WM dropped (the window not yet
           viewable when it was first put -- the bench's black-glass
           failure). */
        uint32_t now_ms = mono_ms();
        if (now_ms - s_wifi_next_poll_ms >= 10000) {
            s_wifi_next_poll_ms = now_ms;
            wifi_host_poll();
        }
        if (now_ms - last_refr_ms >= 50) {
            last_refr_ms = now_ms;
            lv_refr_now(disp);
        }
        if (s_dirty) {
            present();
            s_dirty = 0;
        }
        usleep(8000); /* ~125 Hz: input-fast, CPU-cheap */
    }

    /* The ring's player is a child: kill its group on the way out, or it
       outlives the app and holds the sound card (the next ring then opens
       with EBUSY while the orphan keeps ringing -- the bench saw exactly
       that after a session restart). */
    sim_audio_ring_stop();
    XCloseDisplay(s_dpy);
    return 0;
}
