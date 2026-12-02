/**
 * @file knob_ui.c
 * @brief The knob's moon display (K7b static + K7c day tick, task #24):
 *        one physical disk + a caption row.
 *
 * Frame path = the plan's D7: ONE lv_image carrying a PSRAM RGB565
 * square through the EXISTING partial flush. The descriptor declares
 * plain LV_COLOR_FORMAT_RGB565 and the draw unit byte-swaps it into the
 * SWAPPED canvas -- the same route the K4 screens took after the
 * purple-wash fix (the bench acceptance explicitly looks for a purple
 * wash; the F1 single-window direct draw is NOT built unless seam lines
 * show on glass). The bake itself lives in the moon-bake section below
 * (the verbatim ported clock core, folded in from the standalone
 * knob_moon component 2026-12-02); everything else here is glue. No
 * burn-in machinery: the SH8601 is a backlit LCD, not an AMOLED.
 *
 * K7c threading (the clock's moon_ui model, stripped of every AMOLED
 * mechanism): PRODUCER (prio 5, 12 KB -- the classify scan needs it, the
 * clock's "12 KB, not 8" lesson) bakes into the BACK buffer and
 * publishes a counter; SWAP (prio 7, below the LVGL task's 10) takes the
 * main-injected LVGL mutex, swaps the descriptor pointer, runs ONE
 * atomic lv_refr_now and acks. The producer never touches the displayed
 * buffer: it waits for the ack (5 s bail = the clock's cap) before
 * reusing the back buffer, and a stale-unacked back buffer is always
 * safe to overwrite. Every published frame is the crisp full-size bake
 * with the event passed. The cold-boot synodic sweep retired
 * 2026-11-14 (the clocks dropped their own 2026-11-13): cold boots and
 * wakes alike arm the STATIC current phase -- the clock's wake policy
 * is now the knob's whole display policy. Deep sleep loses the PSRAM
 * double buffer, so the wake's "old frame" was gone: KNOB_UI_LAST_FRAME
 * closes that black window by persisting the last published frame to
 * /spiffs/moon_frame.bin (one rewrite per (day, signature) change) and
 * showing a saved frame <= 2 days old as ONE atomic whole-panel flush
 * on the first arm (last_frame_warm) -- the fresh bake then swaps over
 * it as one atomic flush. The boot first frame's ~790 ms compute is the
 * clock's COMPUTE section (user decision 2026-11-24,
 * docs/implementation/compute-progress): the producer's row watermark
 * drives the shared home's seconds arc as a progress bar for EVERY
 * bake; where the panel would otherwise be dark (the first boot with
 * no saved frame) the disk stays hidden under the honest pre-frame
 * caption until the finished bake unhides it (the family's
 * old-frame-then-atomic posture everywhere; the B/W dummy disc that
 * used to fill the window retired 2026-11-28).
 *
 * The companion mirror views (KEYBOARD/STEPPER, K4) were retired
 * 2026-11-08 with the companion approach; the dial stays initialized and
 * idle until K7e (settings/power) gives it a job.
 */
#include "knob_ui.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "clock.h"
#include "clock_tz.h"
#include "esp_attr.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/idf_additions.h"
#include "freertos/task.h"
#include "knob_board.h"
#include "knob_power.h"
#include "lvgl.h"
#include "moon.h"
#include "moon_assets.h"
#include "moon_consts.h"
#include "moon_event.h"
#include "moon_yield.h"
#include "screens.h"
#include "settings_store.h"

static const char *TAG = "knob_ui";

/* The disk: baked inside the full 360 px square (the round window
 * crops the corners itself). The LEGACY own-screen view
 * (KNOB_UI_ENABLE=n) bakes r 150 at
 * cy 168 — the 12 px below centre stay free of lunar limb for its
 * caption row at the bottom edge. The SHARED home (the shipped config)
 * rebakes through knob_ui_set_disk_geom(): r 150 at cy 180 -- centred,
 * the limb 17 px inside the seconds arc ink, the same relationship the
 * clocks keep between MOON_PX/2 and their arc (task #48, 2026-11-14 --
 * the brief full-square r 180 let the limb run past the arc). The
 * battery gauge and the gated progress row simply OVERLAP the black
 * surround (task #35, 2026-11-13 —
 * "the battery indicator should overlap"). Arc ink: get_center's
 * radius (360 - 2*UI_PX(10))/2 = 173 is the theme stroke's OUTER edge
 * -- lv_draw_sw_arc bands INWARD from it -- so the 12 px stroke
 * (DPX-15 at dpi 130) inks 162..173; the clocks' limb-to-ink gaps are
 * 12 px (S3) / 9 px (P4). */
#define MOON_SIZE KNOB_LCD_H_RES
#define MOON_CX (KNOB_LCD_H_RES / 2)
static float s_moon_r = 150.0f; /* legacy default; the shared seam centres it */
static int s_moon_cy = 168;     /* legacy default; the shared seam centres it */

/* P1: the moon image is no longer a single own-screen object — the shared
 * home screen (and every future moon screen) attaches its own lv_image
 * through the SAME descriptor, mirroring the clocks' moon_ui_create_image
 * / s_images[] posture. The legacy knob_ui_create attaches one to the
 * active screen, so the swap task only ever drives the list. */
#define KNOB_MAX_IMGS 8
static lv_obj_t *s_imgs[KNOB_MAX_IMGS];
static int s_n_imgs;
static lv_obj_t *s_caption;  /* legacy own-screen label, or the shared home's
                              * bound progress row (knob_ui_bind_caption) */
static bool s_caption_gated; /* shared home: the row is a progress/honesty
                              * affordance, not chrome (caption_display_wanted) */
static lv_image_dsc_t s_moon_dsc;
static uint16_t *s_buf[2]; /* PSRAM, each MOON_SIZE*MOON_SIZE RGB565 */
static bool s_nomem;       /* the double-buffer PSRAM alloc failed */
static bool s_alloced;     /* buffers + descriptor up (alloc_frames) */
static bool s_started;     /* producer + swap task live */
#if CONFIG_KNOB_DIAG_FRAME_TRACE
void knob_ui_bf_probe(const char *where); /* [BF] probe (defined below) */
#endif

/* Producer/consumer handshake (the clock's shown/published posture).
 * Only the swap task writes s_front/s_applied; only the producer writes
 * s_pub/s_caption_text(+dirty). */
static volatile uint32_t s_pub;
static volatile uint32_t s_applied;
static int s_front;           /* buffer the panel shows */
static volatile bool s_shown; /* first frame landed -> unhide */
static volatile bool s_caption_dirty;
static char s_caption_text[48]; /* producer-written, swap applies */
static int64_t s_last_bake_ms;  /* producer-private */
static SemaphoreHandle_t s_lvgl_mux;

/* Compute progress (user decision 2026-11-24,
 * docs/implementation/compute-progress -- the clock's repurpose on the
 * knob's seam): EVERY bake (the boot first frame, the day-tick re-bake)
 * publishes a rows-completed watermark as it runs (bake_frame's
 * watermark rows, the per-row fence discipline below); the shared
 * home's seconds arc doubles as the progress bar (the seam:
 * knob_ui_compute_active / knob_ui_compute_progress, read by the
 * screens' tick). The retired strip reveal was the watermark's band
 * consumer (one atomic band lv_refr_now per completed row) -- nothing
 * displays the partial rows anymore: the finished buffer is applied as
 * ONE atomic whole-panel flush by the swap task; where the panel would
 * otherwise be dark (the first boot, no saved frame) the disk stays
 * hidden under the honest pre-frame caption until the finished bake
 * unhides it (the B/W dummy disc retired 2026-11-28).
 * Ownership mirrors the handshake: active/pub producer-written (like
 * s_pub), the seam only reads. */
static volatile bool s_compute_active;  /* a bake is in flight */
static volatile uint32_t s_compute_pub; /* rows fully baked+converted in the back buffer */

/* ---- last-gasp black box (field-crash witness, task #27) ---------------
 * The 2026-11-11 TG0WDT panic reset drained the USB-CDC TX FIFO before
 * any backtrace flushed — the crash was physically unwitnessable (three
 * bench sessions, zero reproductions). RTC slow memory survives every
 * reset but power-on, so a 24-byte marker stamped with single atomic
 * word/byte stores on the producer/swap/seam/flush hot paths says WHERE
 * the board was when the last crash hit, reported on the boot after.
 * Hot-path writers: the producer may die mid-bake, the swap mid
 * lv_refr_now (lost GPSPI completion wedges the stock SPI driver on
 * portMAX_DELAY) — so every store is one aligned word/byte, lock-free,
 * never read on the hot path. */
#define KNOB_GASP_MAGIC 0x4B444830u /* 'KDH0' — armed by start_tasks */
typedef struct {
    uint32_t magic;
    uint32_t pub;            /* frames the producer published */
    uint32_t applied;        /* frames the swap applied */
    volatile uint8_t stage;  /* knob_gasp_stage_t */
    volatile uint8_t duty;   /* seam LEDC duty (0..255) */
    volatile uint8_t fading; /* seam: fade-out ran, fade-in pending */
    uint8_t pad[3];
} knob_gasp_t;
RTC_NOINIT_ATTR static knob_gasp_t s_gasp;

void knob_ui_gasp(knob_gasp_stage_t stage) {
    if (s_gasp.magic == KNOB_GASP_MAGIC) {
        s_gasp.stage = (uint8_t)stage;
    }
}

void knob_ui_gasp_frames(uint32_t pub, uint32_t applied) {
    if (s_gasp.magic == KNOB_GASP_MAGIC) {
        s_gasp.pub = pub;
        s_gasp.applied = applied;
    }
}

void knob_ui_gasp_backlight(int duty, bool fade_pending) {
    if (s_gasp.magic == KNOB_GASP_MAGIC) {
        s_gasp.duty = (uint8_t)(duty < 0 ? 0 : (duty > 255 ? 255 : duty));
        s_gasp.fading = fade_pending ? 1 : 0;
    }
}

void knob_ui_gasp_boot_report(void) {
    const esp_reset_reason_t why = esp_reset_reason();
    /* abort() reports as ESP_RST_PANIC here (there is no ESP_RST_ABORT). */
    const bool crash = why == ESP_RST_PANIC || why == ESP_RST_INT_WDT || why == ESP_RST_TASK_WDT ||
                       why == ESP_RST_WDT || why == ESP_RST_BROWNOUT;
    if (!crash || s_gasp.magic != KNOB_GASP_MAGIC) {
        return;
    }
    ESP_LOGE(TAG, "gasp: crash-reboot reason=%d pub=%lu applied=%lu stage=%u duty=%u fading=%u", (int)why,
             (unsigned long)s_gasp.pub, (unsigned long)s_gasp.applied, (unsigned)s_gasp.stage, (unsigned)s_gasp.duty,
             (unsigned)s_gasp.fading);
    s_gasp.magic = 0; /* report once — dial/tap/deep-sleep wakes stay quiet */
}

/* #ifndef-seeded KNOB_TZ (repo invariant): the caption clock's POSIX TZ
 * (knob_time/Kconfig). UTC0 default; the caption then reads like the
 * clocks' home screen (local wall time), which is what makes the bench
 * show one time on three boards. */
#ifndef CONFIG_KNOB_TZ
#define CONFIG_KNOB_TZ "UTC0"
#endif

/* #ifndef-seeded KNOB_UI_LAST_FRAME (same invariant). The persisted
 * last frame: deep sleep loses the PSRAM double buffer, so without a
 * saved copy every wake starts from a black window behind the Wi-Fi +
 * NTP window + the re-bake. The producer persists the last applied
 * frame (see maybe_persist_frame) and show_moon's first arm shows a
 * saved frame <= 2 days old as one atomic whole-panel flush before
 * starting the tasks (last_frame_warm). */
#ifndef CONFIG_KNOB_UI_LAST_FRAME
#define CONFIG_KNOB_UI_LAST_FRAME 0
#endif

/* The observer view (the clocks' UI_MOON_OBSERVER_* section, same
 * #ifndef seeding as moon_ui.c: a Kconfig n/absent leaves the macro
 * UNDEFINED, so the seeds are the safe "no tilt" values). The knob's
 * producer core now carries the same posture: the bake gathers the
 * north-up gray frame at the Moon's parallactic angle for the active
 * timezone's reference city, and a zone change re-gathers without a
 * re-bake (knob_ui_tz_regather). */
#ifndef CONFIG_UI_MOON_OBSERVER_ENABLE
#define CONFIG_UI_MOON_OBSERVER_ENABLE 0
#endif
#ifndef CONFIG_UI_MOON_OBSERVER_SIGN
#define CONFIG_UI_MOON_OBSERVER_SIGN 1
#endif
#ifndef CONFIG_UI_MOON_OBSERVER_DEADBAND_DEG
#define CONFIG_UI_MOON_OBSERVER_DEADBAND_DEG 2
#endif

#if CONFIG_KNOB_UI_LAST_FRAME
/* ---- the persisted last frame (KNOB_UI_LAST_FRAME, 2026-11-20) --------
 * Deep sleep loses the PSRAM double buffer, so every dial/tap/TIMER wake
 * would otherwise start from a black window: show_moon hides the disk,
 * the re-bake waits behind the NVS-restore + Wi-Fi + NTP window, and the
 * first fresh frame lands seconds later. This is the old-frame-then-
 * atomic posture the day tick already keeps (its old frame is the PSRAM
 * front buffer; across a real sleep that buffer is gone) made real
 * across deep sleep by persisting the last applied frame to the 512 K
 * SPIFFS storage partition.
 *
 * One raw RGB565 square + a 24-byte header: magic, baked epoch (the
 * caption's instant), the UTC day key + event signature the frame was
 * baked with, crc32 over payload + day + signature (the crc covers the
 * tail so a torn power-loss write is caught, not shown). WRITES are the
 * wear question: only the producer writes, and only when the (day,
 * signature) pair changed since the last persist -- one ~259 K rewrite
 * per UTC day or sky-event change (an eclipse starts at the hour it
 * happens), NOT one per wake or minute: wakes and the day tick's
 * same-day re-bake skip the write. Reads happen at most once per boot,
 * on the boot core. */
/* Forward references (the helpers section below defines them): the
 * block above the file's helper section needs them. */
static void time_caption(char *dst, size_t dst_sz, int64_t epoch);
static uint32_t day_key(int64_t epoch);
static void lvgl_lock(void);
static void lvgl_unlock(void);
static void caption_apply_locked(void);

/* The minute key of the caption currently on the double buffer
 * (producer-task-owned; the day tick uses it to roll the glass clock
 * WITHOUT a re-bake, and last_frame_warm seeds it from the saved
 * instant) -- declared here: the LAST_FRAME block above the helpers
 * section writes it. */
static int64_t s_caption_min;

#define LAST_FRAME_PATH "/spiffs/moon_frame.bin"
#define LAST_FRAME_MAGIC 0x4D4E4631u         /* 'MNF1' */
#define LAST_FRAME_MAX_AGE_S (2LL * 86400LL) /* older = visibly wrong phase */
typedef struct {
    uint32_t magic;
    int64_t epoch; /* the baked instant (caption source) */
    uint32_t day;  /* day_key(epoch) it was baked for */
    uint8_t sig;   /* event signature it was baked with */
    uint8_t pad[3];
    uint32_t crc;   /* crc32(payload + day + sig) */
} last_frame_hdr_t; /* 24 bytes; payload follows */

static uint32_t crc32_tail(const uint8_t *payload, size_t payload_sz, uint32_t day, uint8_t sig) {
    uint32_t c = 0xFFFFFFFFu;
    const uint8_t *p = payload;
    size_t n = payload_sz;
    while (n--) {
        c ^= *p++;
        for (int k = 0; k < 8; k++) {
            c = (c >> 1) ^ (0xEDB88320u & (0u - (c & 1u)));
        }
    }
    for (int k = 0; k < 4; k++) {
        const uint8_t b = (uint8_t)(day >> (8 * k));
        c ^= b;
        for (int j = 0; j < 8; j++) {
            c = (c >> 1) ^ (0xEDB88320u & (0u - (c & 1u)));
        }
    }
    c ^= sig;
    for (int j = 0; j < 8; j++) {
        c = (c >> 1) ^ (0xEDB88320u & (0u - (c & 1u)));
    }
    return c ^ 0xFFFFFFFFu;
}

/* Producer-task-owned: the last persisted (day, signature) pair. */
static uint32_t s_last_frame_day;
static uint8_t s_last_frame_sig;
static bool s_warm_on_glass; /* last_frame_warm put a saved frame on glass */

/**
 * @brief Persist `buf` (the just-published frame's slot -- stable: the
 *        producer bakes into the OTHER slot and only reuses this one
 *        after the ack) to LAST_FRAME_PATH (producer task). The
 *        SKIP-WRITE is the whole point: a same-day same-signature
 *        re-bake (a late-NTP force-rebake within one day) leaves the
 *        stored frame alone -- flash wear stays at one ~259 K rewrite
 *        per (day, signature) change, never one per wake. The payload
 *        write is CHUNKED with a tick yield between chunks: one
 *        unyielded 259 K SPIFFS stream on the CPU1-pinned producer
 *        would starve IDLE1 (its watchdog check is ON with panic), the
 *        same rule the bake's per-row yields obey.
 */
static void maybe_persist_frame(const uint16_t *buf, int64_t epoch, int sig) {
    const uint32_t frame_day = day_key(epoch);
    const uint8_t frame_sig = (uint8_t)sig;
    if (s_last_frame_day != 0 && frame_day == s_last_frame_day && frame_sig == s_last_frame_sig) {
        return; /* skip-write: the session already stored this pair */
    }
    /* Cross-boot skip: the in-memory pair resets on every wake, but the
     * FILE does not -- a wake whose (day, signature) pair is unchanged
     * (the common case: a night's sleep) must NOT rewrite ~259 K of
     * flash to store the frame it already stores. The header alone
     * answers: same magic + same pair = the stored payload IS this
     * frame's (the day tick's own validity rule: one frame per
     * (day, signature) pair). */
    {
        FILE *h = fopen(LAST_FRAME_PATH, "rb");
        if (h) {
            last_frame_hdr_t stored;
            if (fread(&stored, 1, sizeof(stored), h) == sizeof(stored) && stored.magic == LAST_FRAME_MAGIC &&
                stored.day == frame_day && stored.sig == frame_sig) {
                fclose(h);
                s_last_frame_day = frame_day;
                s_last_frame_sig = frame_sig;
                return; /* already stored -- no rewrite */
            }
            fclose(h);
        }
    }
    const uint8_t *payload = (const uint8_t *)buf;
    const size_t payload_sz = (size_t)MOON_SIZE * MOON_SIZE * sizeof(uint16_t);
    FILE *f = fopen(LAST_FRAME_PATH, "wb");
    if (!f) {
        ESP_LOGW(TAG, "last frame: open for write failed (%s)", LAST_FRAME_PATH);
        return;
    }
    last_frame_hdr_t h = {.magic = LAST_FRAME_MAGIC, .epoch = epoch, .day = frame_day, .sig = frame_sig};
    if (fwrite(&h, 1, sizeof(h), f) != sizeof(h)) {
        ESP_LOGW(TAG, "last frame: header write failed");
        fclose(f);
        return;
    }
    for (size_t off = 0; off < payload_sz; off += 8192) {
        const size_t chunk = (payload_sz - off < 8192) ? payload_sz - off : 8192;
        if (fwrite(payload + off, 1, chunk, f) != chunk) {
            ESP_LOGW(TAG, "last frame: payload write failed at %u B (stored frame stays)", (unsigned)off);
            fclose(f);
            return;
        }
        vTaskDelay(pdMS_TO_TICKS(1)); /* feed core-1's idle between flash ops */
    }
    h.crc = crc32_tail(payload, payload_sz, frame_day, frame_sig);
    if (fseek(f, (long)offsetof(last_frame_hdr_t, crc), SEEK_SET) != 0 ||
        fwrite(&h.crc, 1, sizeof(h.crc), f) != sizeof(h.crc) || fflush(f) != 0 || fclose(f) != 0) {
        /* The payload is complete; only the crc tail is missing -- the
         * stored frame fails its crc on the next boot and is NOT shown
         * (the honest fallback), the session keeps its last good file. */
        ESP_LOGW(TAG, "last frame: crc write failed (stored frame fails the crc next boot)");
        return;
    }
    s_last_frame_day = frame_day;
    s_last_frame_sig = frame_sig;
    ESP_LOGI(TAG, "last frame: persisted %lld (day %lu, sig 0x%02x)", (long long)epoch, (unsigned long)frame_day,
             (unsigned)frame_sig);
}

/**
 * @brief The first arm (show_moon, before start_tasks): a saved frame at
 *        most LAST_FRAME_MAX_AGE_S old lands in the FRONT buffer as ONE
 *        atomic whole-panel flush -- the same posture a swap apply takes
 *        (descriptor + unhide + lv_refr_now on the LVGL lock), with the
 *        caption naming the SAVED instant so the glass never claims a
 *        newer instant than the pixels it shows. The published/applied
 *        counters are left at zero: the warm frame is a PRESENTATION,
 *        not a publish -- the producer's first publish swaps the fresh
 *        bake over it as one atomic flush (old-frame-then-atomic), and
 *        the caption rewrites to the fresh bake's instant then. A
 *        missing/corrupt/stale file just returns false and the boot
 *        keeps the disk hidden under the honest pre-frame caption
 *        until the fresh bake unhides it (the B/W dummy disc retired
 *        2026-11-28).
 */
static bool last_frame_warm(int64_t now) {
    if (s_nomem) {
        return false;
    }
    FILE *f = fopen(LAST_FRAME_PATH, "rb");
    if (!f) {
        return false; /* no file yet (fresh flash) -- hidden-disk boot */
    }
    last_frame_hdr_t h;
    if (fread(&h, 1, sizeof(h), f) != sizeof(h) || h.magic != LAST_FRAME_MAGIC) {
        fclose(f);
        return false;
    }
    const size_t payload_sz = (size_t)MOON_SIZE * MOON_SIZE * sizeof(uint16_t);
    const int64_t age = now - h.epoch;
    if (h.epoch < 1600000000LL || age < -60 || age > LAST_FRAME_MAX_AGE_S) {
        fclose(f); /* implausible or visibly stale (a 3-day-old waxing
                    * crescent is a different phase) -- hidden-disk boot */
        return false;
    }
    if (fseek(f, (long)sizeof(h), SEEK_SET) != 0 || fread(s_buf[0], 1, payload_sz, f) != payload_sz) {
        fclose(f);
        ESP_LOGW(TAG, "last frame: payload read failed -- stale, not shown");
        return false;
    }
    fclose(f);
    const uint32_t crc = crc32_tail((const uint8_t *)s_buf[0], payload_sz, h.day, h.sig);
    if (crc != h.crc) {
        /* Torn write (power lost mid-rewrite): the payload is garbage --
         * NOT shown (s_shown stays false, the disk stays hidden), the
         * producer bakes into s_buf[1] and the swap overwrites this
         * slot after the ack. */
        ESP_LOGW(TAG, "last frame: crc mismatch (day %lu, sig 0x%02x) -- torn write, not shown", (unsigned long)h.day,
                 (unsigned)h.sig);
        return false;
    }
    /* s_front is 0 by the time this runs (show_moon sets it) and the
     * descriptor already points at s_buf[0] (the producer has not
     * started): the warm frame IS the front buffer -- one atomic
     * whole-panel flush, the swap apply's shape. EXCEPTION (the
     * 2026-11-22 black-flash fix): the app_main arm runs this BEFORE
     * ui_init, when NO moon image is attached yet -- the knob's LCD
     * retains the previous frame in panel RAM, so an extra flush here
     * would just overpaint the retained moon, and the frame to carry
     * is the FIRST screen flush (ui_init's loadScreen), which draws
     * the images born visible (attach honours !s_shown). Stage the
     * descriptor + s_shown and skip the flush in that case; the
     * first flush lands the saved frame on glass with it. */
    const bool flush = (s_n_imgs > 0);
    lvgl_lock();
    s_moon_dsc.data = (const uint8_t *)s_buf[0];
    for (int i = 0; i < s_n_imgs; i++) {
        lv_obj_set_hidden(s_imgs[i], false);
        lv_obj_invalidate(s_imgs[i]);
    }
    char cap[48];
    time_caption(cap, sizeof(cap), h.epoch); /* the SAVED instant */
    strlcpy(s_caption_text, cap, sizeof(s_caption_text));
    s_caption_dirty = true;
    s_caption_min = h.epoch / 60;
    caption_apply_locked();
    if (flush) {
        knob_ui_gasp(KNOB_GASP_SWAP_REFR);
        lv_refr_now(NULL);
    }
    s_shown = true;
    lvgl_unlock();
    ESP_LOGI(TAG, "%s",
             flush ? "last frame shown on glass before the fresh bake"
                   : "last frame staged on the descriptor, no images yet -- "
                     "the first screen flush carries it");
    ESP_LOGI(TAG, "last frame: %lld (%lld s old)", (long long)h.epoch, (long long)age);
#if CONFIG_KNOB_DIAG_FRAME_TRACE
    knob_ui_bf_probe(flush ? "warm flush (saved frame on glass)" : "warm stage (pre-ui_init)");
#endif
    return true;
}
#endif /* CONFIG_KNOB_UI_LAST_FRAME */

/* Time source (family seam, P0): the knob has no RTC, so "now" is the
 * clock component's UTC epoch whenever the wall clock holds one (SNTP or
 * NVS-restored -- clock_get_utc_epoch answers ESP_ERR_INVALID_STATE on an
 * implausible system clock) -- reading the wall clock directly means the
 * hourly POLL re-sync's correction takes effect without re-arming.
 * Without a plausible time ui_now_epoch() falls back to the boot epoch
 * plus uptime: the bench frozen-KNOB_MOON_TEST_EPOCH path (pinned near
 * midnight makes the day tick fire its ONE re-bake, the K7c
 * acceptance), and production never reaches it for a BAKE -- main only
 * arms with a valid instant and the day tick never sees invalid time. */
static int64_t s_now_base_epoch;
static int64_t s_now_base_us;
static uint32_t s_baked_day;         /* UTC day key of the frame on screen */
static int s_baked_sig;              /* event signature it was baked with */
static volatile bool s_force_rebake; /* K7d: show_moon(epoch) after time-sync */

/* The observer-view re-gather (the knob's moon_ui_tz_changed, the
 * settings_tz commit -> knob_ui_tz_regather): the LVGL task arms the
 * flag, the day tick (the producer -- sole owner of the bake gray
 * scratch) re-rotates the resting frame through the ACTIVE zone's
 * angle at the frame's own epoch and publishes it through the normal
 * atomic swap. s_baked_epoch / s_baked_tz are producer-owned: the
 * frame's own instant + the zone index it was gathered with (a
 * re-gather is a no-op when the in-flight bake the commit raced
 * published with the same zone already). */
static volatile bool s_tz_regather;
static int64_t s_baked_epoch;
static int s_baked_tz;

/* ---- small helpers ------------------------------------------------- */

/* One reentrant wrapper for the APP-WIDE mutex. The LVGL task holds it
 * across lv_timer_handler, and LVGL event handlers run inside that
 * context while calling code that locks again — the home tap's
 * loadScreen -> moon_ui_screen_switched -> knob_ui_invalidate_all was
 * the first owner-recursion and froze the device at CLICKED (bench
 * 2026-11-10; a FreeRTOS mutex is NOT recursively takable by its
 * owner). A same-task take is therefore a depth bump; other tasks keep
 * blocking semantics. main.c's local lvgl_lock/unlock pair delegates
 * here — nothing else takes s_lvgl_mux directly. */
static TaskHandle_t s_lvgl_holder;
static int s_lvgl_depth;

static void lvgl_lock(void) {
    if (!s_lvgl_mux) {
        return;
    }
    const TaskHandle_t self = xTaskGetCurrentTaskHandle();
    if (self == s_lvgl_holder && s_lvgl_depth > 0) {
        s_lvgl_depth++;
        return;
    }
    xSemaphoreTake(s_lvgl_mux, portMAX_DELAY);
    s_lvgl_holder = self;
    s_lvgl_depth = 1;
}

static void lvgl_unlock(void) {
    if (!s_lvgl_mux) {
        return;
    }
    if (xTaskGetCurrentTaskHandle() != s_lvgl_holder) {
        /* NULL-guarded: pcTaskGetName can return NULL in a context that
         * lacks a current-TCB (the 2026-11-28 bench probe NULL-crashed the
         * knob's newlib strlen doing exactly this %s). */
        const char *nm = pcTaskGetName(xTaskGetCurrentTaskHandle());
        ESP_LOGE(TAG, "lvgl_unlock from non-owner %s — ignored", nm ? nm : "?");
        return;
    }
    if (--s_lvgl_depth > 0) {
        return;
    }
    s_lvgl_holder = NULL;
    xSemaphoreGive(s_lvgl_mux);
}

void knob_ui_set_lvgl_lock(SemaphoreHandle_t mux) { s_lvgl_mux = mux; }

void knob_ui_set_disk_geom(float r, int cy) {
    s_moon_r = r;
    s_moon_cy = cy;
}

static int64_t ui_now_epoch(void) {
    int64_t wall = 0;
    if (clock_get_utc_epoch(&wall) == ESP_OK && wall != 0) {
        return wall;
    }
    return s_now_base_epoch + (esp_timer_get_time() - s_now_base_us) / 1000000;
}

static uint32_t day_key(int64_t epoch) {
    time_t t = (time_t)epoch;
    struct tm tm_utc;
    gmtime_r(&t, &tm_utc);
    return (uint32_t)(tm_utc.tm_year + 1900) * 512u + (uint32_t)(tm_utc.tm_mon + 1) * 32u + (uint32_t)tm_utc.tm_mday;
}

/**
 * @brief The glass clock: local wall time "Nov 8 17:29" through the
 * KNOB_TZ POSIX zone -- deliberately short. The caption sits 28 px off
 * the bottom of the ROUND 360 panel, where the round window leaves a
 * band only ~205 px wide: the old "2026-11-08 16:27 UTC" (~170 px)
 * clipped BOTH ends on the bench photo, and the clocks' home row is
 * plain local time, so a UTC-only caption made one bench moment show
 * two different times on glass.
 */
static void time_caption(char *dst, size_t dst_sz, int64_t epoch) {
    static bool tz_applied;
    if (!tz_applied) {
        setenv("TZ", CONFIG_KNOB_TZ, 1);
        tzset();
        tz_applied = true;
    }
    static const char *const MON[12] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun",
                                        "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
    time_t t = (time_t)epoch;
    struct tm lt;
    localtime_r(&t, &lt);
    snprintf(dst, dst_sz, "%s %d %02d:%02d", MON[lt.tm_mon], lt.tm_mday, lt.tm_hour, lt.tm_min);
}

/**
 * @brief The previous frame must be on screen before the back buffer is
 *        reused (the clock's shown/published backpressure; the 5 s bail
 *        is its safety cap). The swap task polls at 15 ms and the bake
 *        dominates, so this wait is usually ~0.
 */
static void wait_ack(void) {
    int waited = 0;
    knob_ui_gasp(KNOB_GASP_WAIT_ACK);
    while (s_applied != s_pub && waited < 5000) {
        vTaskDelay(pdMS_TO_TICKS(10));
        waited += 10;
    }
    if (s_applied != s_pub) {
        ESP_LOGW(TAG, "ack timeout (5 s): swap task stalled?");
    }
}

/**
 * @brief Bake the crisp current-phase frame into the back buffer (the
 *        armed event passes), stage the caption, publish. Every bake
 *        carries the compute-progress watermark (user 2026-11-24): the
 *        rows-complete counter advances row by row as the bake runs
 *        (bake_frame's pub_rows watermark), the shared home's seconds
 *        arc reads it as the progress bar, and the finished buffer is
 *        applied by the swap as ONE atomic whole-panel flush -- the
 *        family's old-frame-then-atomic posture everywhere. caption
 *        NULL = caption stays; sig = the event signature the frame was
 *        baked with (KNOB_UI_LAST_FRAME's skip-write pair).
 */
/* The observer tilt for one UTC epoch (the clocks' moon_observer_theta,
 * mirrored over the producer core): false when the feature is off, the
 * epoch is unset (no time yet), the active zone carries no reference
 * city (a custom POSIX zone), or |q| sits inside the dead band -- in
 * every one of those the FIXED NORTH-UP viewport is exact, and the
 * identity angle IS that viewport (the plain LUT pass the gather
 * reduces to). q is deg, sign folded through CONFIG_UI_MOON_OBSERVER_
 * SIGN (the screen-handedness knob), out as the Q15.15 cos/sin the
 * moon_rotate gather takes. */
static bool knob_observer_theta(int64_t epoch, int32_t *cos15, int32_t *sin15) {
    if (!CONFIG_UI_MOON_OBSERVER_ENABLE || epoch <= 0)
        return false;
    float lat, lon;
    if (!clock_tz_observer(&lat, &lon))
        return false;
    const float q = (float)CONFIG_UI_MOON_OBSERVER_SIGN * moon_viewport_rot_deg(epoch, lat, lon);
    const float aq = (q < 0.0f) ? -q : q;
    if (aq <= (float)CONFIG_UI_MOON_OBSERVER_DEADBAND_DEG)
        return false;
    const float rad = q * (float)M_PI / 180.0f;
    *cos15 = (int32_t)lroundf(cosf(rad) * 32768.0f);
    *sin15 = (int32_t)lroundf(sinf(rad) * 32768.0f);
    return true;
}

/* ---- the moon bake core (the former components/knob_moon) -------------
 * The bake call sequence mirrors host_sim/main.c render_one() (the gate's
 * own path) 1:1 -- moon_geometry, then row-by-row moon_bake_rows (the
 * yield variant, same per-pixel math) with the relief gradient cache,
 * then the OBSERVER GATHER: the north-up gray frame is rotated in-plane
 * through moon_rotate_rows at the caller's Q15.15 angle and converted
 * through the armed LUT (the gather consults the EXACT LUT table the
 * plain moon_gray565 pass is; the identity angle, cos(0) = 32768 /
 * sin(0) = 0, gathers exactly (x, y), so the fixed north-up viewport is
 * the identity gather and every frame path is the one rotate path --
 * K7c's acceptance by construction, not hope). The caller owns the
 * angle: knob_observer_theta above computes the Moon's parallactic
 * angle for the active timezone's reference city (the clocks'
 * UI_MOON_OBSERVER_* posture) or passes the identity when the tilt is
 * off or dead-banded. The dark side is the COMPUTED backlit surface
 * (dark_zero = 1, the clock's wake/home posture; dk_sup stays 0.0f --
 * that bound is dusk-only).
 *
 * Event policy (the clock's LUT authority, verbatim -- the sweep-era
 * name): the producer classifies the display instant ONCE via
 * moon_display_begin(), which arms the global 256-entry tint LUT before
 * the first frame; bake_frame() passes the eclipse OCCLUSION on the
 * armed event. (The sweep's past-phase intermediates -- baked without
 * the occlusion so they matched the pre-event bake -- retired with the
 * boot sweep 2026-11-14.)
 *
 * Folded from the standalone knob_moon component 2026-12-02 (the glue
 * lived one file away from its only caller; the producer task is the
 * single owner of all of this state).
 */

/* Bake scratch (the 8-bit gray frame), PSRAM, kept for the LARGEST edge
 * ever asked for (the panel's 360; the realloc only ever happens
 * upward). */
static uint8_t *s_gray;
static int s_gray_size;

/* The armed sky event: display_begin writes it, bake_frame reads it on
 * pass_event. Single-writer discipline: only the boot core before the
 * producer task starts, then only the producer task. */
static moon_event_t s_ev;
static bool s_ev_armed;

/* The LAST bake's geometry: the re-gather (the observer-view
 * zone-change path) re-rotates the gray scratch about the SAME disk
 * center the frame was baked at. Written by bake_frame, read by
 * moon_regather (producer task) -- one int each, no tearing. */
static int s_last_size;
static int s_last_cx;
static int s_last_cy;

/**
 * @brief Eagerly load the moon assets (albedo to PSRAM, relief gradient
 *        cache built from the moon_assets partition) and report
 *        readiness.
 *
 * Call from app_main BEFORE the LVGL task is created (the proven
 * moon_esp_assets.c posture: one eager build on the main task, no
 * concurrent-build race). Idempotent -- the backend caches internally.
 *
 * @return false if the partition is missing/too small or PSRAM failed
 *         (the view then shows its "moon unavailable" caption instead
 *         of a wrong moon).
 */
bool knob_ui_init_moon_assets(void) {
    const uint8_t *alb = moon_albedo();      /* loads + logs (partition -> PSRAM) */
    const moon_grel_t *grel = moon_relief(); /* builds + logs the cache */
    if (!alb || !grel || !grel->pack) {
        ESP_LOGE(TAG, "moon assets unavailable (albedo %s, relief %s) -- moon view will not render",
                 alb ? "ok" : "MISSING", grel && grel->pack ? "ok" : "MISSING");
        return false;
    }
    ESP_LOGI(TAG, "moon assets ready: albedo %dx%d, relief %dx%d, PSRAM free %d KB", MOON_ALB_W, MOON_ALB_H, MOON_DEM_W,
             MOON_DEM_H, (int)(heap_caps_get_free_size(MALLOC_CAP_SPIRAM) / 1024));
    return true;
}

static bool ensure_gray(int edge) {
    if (s_gray && s_gray_size >= edge) {
        return true;
    }
    free(s_gray);
    s_gray = heap_caps_malloc((size_t)edge * edge, MALLOC_CAP_SPIRAM);
    s_gray_size = s_gray ? edge : 0;
    if (!s_gray) {
        ESP_LOGE(TAG, "PSRAM bake scratch (%d KB) failed", (int)((size_t)edge * edge / 1024));
        return false;
    }
    return true;
}

/**
 * @brief Arm the display epoch's sky event (the LUT authority, K7c):
 *        classify the instant, set the gray->RGB565 tint LUT
 *        (moon_gray565_set_event), remember the event so bake_frame
 *        passes the eclipse occlusion on it. @return the event's
 *        5-bit signature (0 = an ordinary instant).
 */
static int moon_display_begin(int64_t utc_epoch) {
    moon_event_classify(utc_epoch, &s_ev);
    moon_gray565_set_event(&s_ev);
    s_ev_armed = true;
    const int sig = moon_event_signature(&s_ev);
    ESP_LOGI(TAG, "display epoch %lld armed: sig 0x%02x%s%s%s%s%s", (long long)utc_epoch, sig,
             s_ev.blood ? " blood" : "", s_ev.harvest ? " harvest" : "", s_ev.blue ? " blue" : "",
             s_ev.super_moon ? " super" : "", s_ev.micro_moon ? " micro" : "");
    return sig;
}

/**
 * @brief The instant's event signature WITHOUT touching the LUT
 *        (moon_event_signature of a fresh classification). The day
 *        tick polls this at 1 Hz and re-arms via moon_display_begin on
 *        change (an eclipse starts at the hour it happens, not at UTC
 *        midnight).
 */
static int moon_classify_signature(int64_t utc_epoch) {
    moon_event_t ev;
    moon_event_classify(utc_epoch, &ev);
    return moon_event_signature(&ev);
}

/* The shared bake frame builder: guards, geometry, the armed event,
 * the gray row loop, the observer gather, the bench acceptance log.
 * With pub_rows the rows-completed watermark advances
 * after every gray row (rows fully baked), so the compute-progress seam
 * (the rows watermark above, user 2026-11-24) can read any completed
 * prefix while the bake runs; nothing DISPLAYS the partial prefix (the
 * strip reveal that was its consumer retired 2026-11-24), and `out` is
 * written only by the gather -- so no per-row fence is owed anymore
 * (the s_pub fence in bake_publish orders the finished buffer
 * ahead of the publish counter, as before). Row-by-row bake_rows with a
 * vTaskDelay every 16 rows keeps the idle task + TWDT fed either way. */
static bool bake_frame(uint16_t *out, int size, float radius, int cx, int cy, int64_t utc_epoch,
                       volatile uint32_t *pub_rows, int32_t cos15, int32_t sin15, int64_t *bake_ms_out) {
    const uint8_t *alb = moon_albedo();
    const moon_grel_t *grel = moon_relief();
    if (!out || size <= 0 || !alb || !grel || !grel->pack) {
        return false;
    }
    if (!ensure_gray(size)) {
        return false;
    }

    /* The re-gather's geometry source: record where THIS frame's disk
     * sits (the rotation is about the disk center, never the frame
     * center -- the legacy own-screen view bakes 12 px below centre). */
    s_last_size = size;
    s_last_cx = cx;
    s_last_cy = cy;

    moon_geom_t g;
    moon_geometry(utc_epoch, &g);
    const moon_bake_ev_t *bev = (s_ev_armed && moon_event_any(&s_ev)) ? &s_ev : NULL;
    const int64_t t0 = esp_timer_get_time();
    int64_t last_yield = t0;
    /* Phase 1: the north-up gray bake, row by row. */
    if (pub_rows) {
        *pub_rows = 0;
    }
    for (int y = 0; y < size; y++) {
        moon_bake_rows(&g, alb, grel, s_gray, size, radius, (float)cx, (float)cy, MOON_ALB_W, MOON_ALB_H, y, y + 1,
                       /*dark_zero=*/1, /*dk_sup=*/0.0f, bev);
        if (pub_rows) {
            *pub_rows = (uint32_t)(y + 1);
        }
        moon_yield_budget(&last_yield); /* feed IDLE1 + TWDT on a 200 ms budget
                                         * (moon_yield.h; the clock bake's cadence) */
    }
    /* Phase 2: the observer gather: north-up gray -> RGB565 through the
     * in-plane rotation at the caller's Q15.15 angle (the identity angle
     * IS the fixed north-up viewport -- the plain LUT pass reduced to it)
     * and the armed LUT inside the gather (the event tint rides). 8-row
     * bands; the whole tail is short against the 5 s TWDT window, so a
     * single mid-point yield feeds IDLE1 (a larger panel would not be). */
    for (int y = 0; y < size; y += 8) {
        const int y1 = (y + 8 > size) ? size : y + 8;
        moon_rotate_rows(s_gray, size, out, size, cx, cy, cx, cy, cos15, sin15, y, y1);
        if (y + 8 == size / 2) {
            vTaskDelay(1);
        }
    }
    /* Bench acceptance line (illum must match the day's published
     * phase): every frame -- boot/wake static, day tick, demo phase --
     * logs its bake. */
    ESP_LOGI(TAG, "bake %dx%d r=%.0f in %lld ms (illum %.1f%%, ss=(%.2f,%.2f), dist %.0f km)", size, size, radius,
             (long long)((esp_timer_get_time() - t0) / 1000), g.illum * 100.0, (double)g.subsolar_lon,
             (double)g.subsolar_lat, (double)g.distance_km);
    if (bake_ms_out) {
        *bake_ms_out = (esp_timer_get_time() - t0) / 1000;
    }
    return true;
}

/**
 * @brief Re-gather the LAST baked gray frame through the in-plane
 *        rotation at (cos15, sin15) into `out` -- the observer-view
 *        RE-GATHER on a zone change (knob_ui_tz_regather): the phase did
 *        not move, only the city the frame is shown FROM, so the
 *        north-up gray scratch is re-rotated (and re-converted through
 *        the armed LUT) instead of re-baked. The rotation is about the
 *        last bake's disk center, exactly the bake's own gather leg.
 *        PRODUCER-ONLY (the gray scratch is producer-owned: no mutex,
 *        no fence -- the producer task is the sole caller), so the
 *        re-gather rides the normal publish/swap handshake instead of
 *        an in-place write.
 *
 * @return false if no frame was ever baked or the size mismatches the
 *         last bake (the caller then falls back to a re-bake).
 */
static bool moon_regather(uint16_t *out, int size, int32_t cos15, int32_t sin15) {
    if (!out || size <= 0 || !s_gray || s_last_size != size) {
        return false;
    }
    /* Rotate about the LAST bake's disk center (never the frame center
     * -- the legacy own-screen view bakes 12 px below centre), the same
     * anchor its own gather leg used. */
    moon_rotate(s_gray, s_last_size, out, size, s_last_cx, s_last_cy, s_last_cx, s_last_cy, cos15, sin15);
    return true;
}

/* The last NEW MOON before utc_epoch: the core's bracketed search
 * (moon_new_moon_before, moon_event.c -- the clock's cache floor calls
 * the same function; ~18 ephemeris evaluations, yielding on the knob's
 * 20 ms scan budget). A failed search (never seen) returns one synodic
 * month back; the caller clamps the span. */
static int64_t moon_new_moon_epoch(int64_t utc_epoch) {
    const int64_t nm = moon_new_moon_before(utc_epoch);
    return (nm >= 0) ? nm : utc_epoch - (int64_t)(29.53 * 86400);
}

static bool bake_publish(int64_t epoch, const char *caption, int sig) {
    if (s_nomem) {
        return false;
    }
    const int back = 1 - s_front;
    knob_ui_gasp(KNOB_GASP_BAKE);
    s_compute_pub = 0;
    s_compute_active = true; /* the watermark advances after every gray
                              * row (rows fully baked); the seam reads
                              * ONLY the number (the partial prefix is
                              * never displayed), so no per-row fence
                              * is owed -- the s_pub fence below orders
                              * the FINISHED buffer ahead of the
                              * publish counter, as before */
    /* The observer gather's angle at the frame's own epoch (the ACTIVE
     * zone -- read at publish time, so a zone commit lands with the new
     * city even on this frame); the identity = fixed north-up. */
    int32_t c15 = 32768, s15 = 0;
    knob_observer_theta(epoch, &c15, &s15);
    const bool ok = bake_frame(s_buf[back], MOON_SIZE, s_moon_r, MOON_CX, s_moon_cy, epoch, &s_compute_pub, c15, s15,
                               &s_last_bake_ms);
    /* The owner flag clears AFTER the last watermark read can land (the
     * seam reads active + pub as one pair; a reader sees either
     * (active, rising) or (inactive, ignored) -- never a torn pair). */
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
    s_compute_active = false;
    if (!ok) {
        return false;
    }
    /* The frame's own instant + zone: the tz re-gather's inputs (it
     * re-rotates the resting frame at s_baked_epoch and is a no-op
     * when the zone has not moved since this publish). */
    s_baked_epoch = epoch;
    s_baked_tz = clock_tz_active_index();
    if (caption) {
        snprintf(s_caption_text, sizeof(s_caption_text), "%s", caption);
        s_caption_dirty = true;
    }
    /* Publish/acquire ordering across cores: the buffer/caption writes
     * must be visible before the counter move (Xtensa store buffer; the
     * clock's equivalent rides its buffer mutex, our producer publishes
     * lock-free so it carries the explicit fence). */
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
    s_pub++;
    knob_ui_gasp_frames(s_pub, s_applied);
    knob_ui_gasp(KNOB_GASP_IDLE);
#if CONFIG_KNOB_UI_LAST_FRAME
    /* The just-published frame's slot is stable until the ack (the
     * producer reuses the OTHER slot; the swap only reads it) -- the
     * safe point to persist it. The skip-write inside keeps the flash
     * wear at one rewrite per (day, signature) change. */
    maybe_persist_frame(s_buf[back], epoch, sig);
#endif
    return true;
}

/* The seam the shared screens' tick reads (docs/implementation/
 * compute-progress): active while a bake is in flight, progress 0..100
 * from the rows-completed watermark. Plain flag reads (the watermark
 * only moves up within one bake; the owner clears under the same fence
 * after the last row, so no lock is owed). */
bool knob_ui_compute_active(void) { return s_compute_active; }

int32_t knob_ui_compute_progress(void) {
    if (!s_compute_active) {
        return 0;
    }
    return (int32_t)(((uint64_t)s_compute_pub * 100) / (uint64_t)MOON_SIZE);
}

static void caption_unavailable(void) {
    snprintf(s_caption_text, sizeof(s_caption_text), "moon unavailable");
    s_caption_dirty = true;
}

/* Shared-home caption gating (task #28): on that screen the clock row
 * owns the daily text, so the bound row shows ONLY what the shared home
 * has no other place to say -- the two honest failure states. (Task
 * #28's third clause gated the sweep progress; the sweep retired
 * 2026-11-14.) The legacy own-screen view is ungated (there the daily
 * UTC line WAS the time affordance; its label is bound without the
 * flag, by knob_ui_create itself). */
static bool caption_display_wanted(void) {
    return strcmp(s_caption_text, "no time") == 0 || strcmp(s_caption_text, "moon unavailable") == 0;
}

/* Write the staged caption to the bound label (LVGL lock held by the
 * caller); the gated row reveals/hides itself with its text. */
static void caption_apply_locked(void) {
    if (!s_caption) {
        return;
    }
    lv_label_set_text(s_caption, s_caption_text);
    if (s_caption_gated) {
        lv_obj_set_hidden(s_caption, !caption_display_wanted());
    }
}

/* ---- the producer task ---------------------------------------------- */

/* The first frame of every boot and every wake, on the
 * PRODUCER (unregistered, pinned to CPU1): the display_begin classify
 * scan is the long CPU-bound stretch here -- the core yields on a
 * 20 ms wall-clock budget inside its CONFIG_BOARD_KNOB branches
 * (moon_event.c, bench 2026-11-11) so the unregistered task never
 * starves IDLE1 (whose check is ON, with panic, in
 * knob/sdkconfig.defaults). Caption + disk
 * appear when the frame applies; "moon unavailable" stays if it fails. */
static void static_once_body(void) {

    const int64_t now = ui_now_epoch();
    const int ev = moon_display_begin(now); /* the reveal is the
                                             * tinted frame */
    char cap[40];
    time_caption(cap, sizeof(cap), now);
    /* The boot frame's compute window (the knob's ~790 ms black window --
     * no SD socket, every boot computes) is the clock's COMPUTE section
     * (user decision 2026-11-24): the bake's rows watermark drives the
     * shared home's seconds arc as the progress bar for EVERY bake. With
     * a saved frame (KNOB_UI_LAST_FRAME) the SAVED frame stays up the
     * whole bake and the fresh bake swaps over it as ONE atomic flush
     * (old-frame-then-atomic); with none (the very first boot after a
     * fresh flash) the disk stays hidden under the honest pre-frame
     * caption and the fresh bake unhides it (the B/W dummy disc that
     * used to fill the window retired 2026-11-28). */
    if (!bake_publish(now, cap, ev)) {
        ESP_LOGE(TAG, "static bake failed");
        caption_unavailable();
    } else {
        s_caption_min = now / 60;
#if CONFIG_KNOB_DIAG_PANIC_AT_FRAME
        /* Black-box self-test (bench): crash at a known publish count so
         * the gasp marker + flash coredump must show up on the boot
         * after (task #27 — proves the witness chain end to end). The
         * sweep-era hook rode the sweep loop; the boot bake is the
         * producer's only once-per-boot publish, so the first frame
         * reaching the count is the boot frame. */
        if (s_pub >= (uint32_t)CONFIG_KNOB_DIAG_PANIC_AT_FRAME) {
            ESP_LOGE(TAG, "diag: forced panic after %lu published frame(s) (gasp+coredump self-test)",
                     (unsigned long)s_pub);
            abort();
        }
#endif
    }
    s_baked_day = day_key(now);
    s_baked_sig = ev; /* display_begin's classification armed the LUT this
                       * frame was converted through -- its signature is
                       * the frame's, no second classify pass needed */
}

#ifdef CONFIG_KNOB_DEMO_MODE
/**
 * Bench demo tour (KNOB_DEMO_MODE) -- the knob half of the scripted
 * on-device comparison (docs/verification/demo-mode, mirrors the
 * clocks' UI_DEMO_MODE tour). Runs INSTEAD of the day-tick loop after
 * the boot presentation: eight canonical phases of the current synodic
 * month (epochs pinned at k/8 of the month, so the two clocks' and the
 * knob's "same phase" frames are comparable frame for frame), plus a
 * ninth step on the LIVE current phase (re-baked every cycle, events
 * on -- the same now-frame the clocks show at home). The power ladder
 * stays held (the caller never releases it): no 15 s dim, no deep
 * sleep, the recording never goes dark. Each step logs
 * `phase=<name> cycle=<n>` under tag DEMO for the harness.
 */
static void demo_tour(void) {
    static const char *const names[8] = {"new-moon",  "waxing-crescent", "first-quarter", "waxing-gibbous",
                                         "full-moon", "waning-gibbous",  "last-quarter",  "waning-crescent"};
    const int64_t SYNODIC_S = (int64_t)(29.53 * 86400);
    const uint32_t step_ms = (uint32_t)CONFIG_KNOB_DEMO_PHASE_SEC * 1000u;
    unsigned cycle = 0;
    ESP_LOGI("DEMO", "knob tour armed: 8 canonical phases + live now, %d s each", CONFIG_KNOB_DEMO_PHASE_SEC);
    for (;;) {
        const int64_t now = ui_now_epoch();
        const int64_t nm = moon_new_moon_epoch(now);
        for (int k = 0; k < 8; k++) {
            const int64_t epoch = nm + (int64_t)((double)k / 8.0 * (double)SYNODIC_S);
            wait_ack();
            const int ev = moon_display_begin(epoch);
            char cap[48];
            snprintf(cap, sizeof(cap), "demo %d/8 %s", k + 1, names[k]);
            if (!bake_publish(epoch, cap, ev)) {
                ESP_LOGE("DEMO", "phase %s bake failed", names[k]);
                caption_unavailable();
            }
            ESP_LOGI("DEMO", "phase=%s cycle=%u screen=moon epoch=%lld", names[k], cycle, (long long)epoch);
            vTaskDelay(pdMS_TO_TICKS(step_ms));
        }
        /* The live now-frame (events on) -- re-baked every cycle. Read
         * "now" HERE, not at cycle top: the canonical walk already ran
         * 8 * KNOB_DEMO_PHASE_SEC of dwell, so the cycle-top instant
         * was minutes stale -- the step called "live now" must be live. */
        const int64_t live = ui_now_epoch();
        wait_ack();
        const int ev = moon_display_begin(live);
        char cap[48];
        time_caption(cap, sizeof(cap), live);
        if (!bake_publish(live, cap, ev)) {
            ESP_LOGE("DEMO", "now bake failed");
            caption_unavailable();
        }
        s_caption_min = live / 60;
        ESP_LOGI("DEMO", "phase=now cycle=%u screen=moon", cycle);
        vTaskDelay(pdMS_TO_TICKS(step_ms));
        cycle++;
    }
}
#endif /* CONFIG_KNOB_DEMO_MODE */

/** The clock's day tick, minus the IMU/alarm coupling: 1 Hz UTC check;
 *  one re-bake when the UTC day OR the event signature changes (an
 *  eclipse starts at the hour it happens, not at UTC midnight). */
static void moon_task(void *arg) {
    (void)arg;
    /* K7e: the opening act is a PRESENTATION (the first frame) -- hold
     * the power ladder through it (~20 s classify + bake); afterwards
     * the ladder runs free and the day tick bakes may dim/sleep the
     * idle display. */
    knob_power_set_hold(true);
    static_once_body();
#if CONFIG_KNOB_TEST_CLASSIFY_STRESS > 0
    /* Bench repro for the knob_moon tick-ISR crash (b924abf family):
     * hammer the exact coredumped erfa chain on this core-1 task so the
     * core-0 tick's cross-core critical snoop keeps finding it hot. The
     * classify carries its own 20 ms yield budget (moon_event.c), so
     * IDLE1's watchdog stays fed; power stays held so nothing dims
     * mid-run. Sweeping the epoch varies the day/event signature, hence
     * the erfa recursion depth, for coverage. */
    {
        const int64_t base = ui_now_epoch();
        const int n = CONFIG_KNOB_TEST_CLASSIFY_STRESS;
        ESP_LOGW(TAG, "classify-stress: hammering %d passes (tick-ISR repro)", n);
        for (int k = 0; k < n; k++) {
            const int64_t epoch = base + (int64_t)k * 3600; /* 1 h steps, varied sig */
            /* The adjustment's real catalyst: the RELEASED save is a
             * spiffs flash write that drops the cache — interleave it
             * with the erfa so a PSRAM-backed stack faults in the
             * cache-disable window if that is the trigger. */
            settings_store_save();
            moon_classify_signature(epoch);
            vTaskDelay(1); /* feed core-1 idle (TWDT watches IDLE1); the
                            * classify keeps core 1 hot within each call */
            if ((k % 50) == 49) {
                ESP_LOGW(TAG, "classify-stress: %d/%d", k + 1, n);
            }
        }
        ESP_LOGW(TAG, "classify-stress: PASS %d (no tick-ISR crash)", n);
    }
#endif
#ifdef CONFIG_KNOB_DEMO_MODE
    demo_tour(); /* never returns; the power ladder stays held */
#endif
    knob_power_set_hold(false);
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(1000));
        if (s_nomem) {
            continue;
        }
        const int64_t now = ui_now_epoch();
        const uint32_t day = day_key(now);
        const int sig = moon_classify_signature(now);
        if (s_force_rebake || day != s_baked_day || sig != s_baked_sig) {
            s_force_rebake = false;
            ESP_LOGI(TAG, "day tick: re-bake (day %lu, sig 0x%02x -> 0x%02x)", (unsigned long)day,
                     (unsigned int)s_baked_sig, (unsigned int)sig);
            wait_ack();
            moon_display_begin(now); /* re-arm the tint LUT + occlusion */
            char cap[40];
            time_caption(cap, sizeof(cap), now);
            if (!bake_publish(now, cap, sig)) { /* the old frame stays
                                                 * up during this bake --
                                                 * not a black window; the
                                                 * arc sweeps the progress */
                ESP_LOGE(TAG, "day-tick bake failed");
                caption_unavailable();
                continue;
            }
            s_caption_min = now / 60;
            s_baked_day = day_key(now);
            s_baked_sig = sig;
            s_tz_regather = false; /* the frame was published with the
                                    * ACTIVE zone (bake_publish reads
                                    * it) -- the invariant is restored */
        } else if (s_tz_regather) {
            /* The observer-view re-gather (the settings_tz commit armed
             * the flag; the clock's moon_ui_tz_changed over the producer
             * core): the phase did not move, only the city the frame is
             * shown FROM. The gray scratch is PRODUCER-OWNED (no clock-
             * style in-place re-fill under a frame mutex), so the re-
             * rotation runs HERE and publishes through the normal
             * handshake -- the swap applies it as ONE atomic whole-panel
             * flush, exactly like a re-bake. */
            s_tz_regather = false;
            const int tz_now = clock_tz_active_index();
            if (tz_now == s_baked_tz) {
                /* A bake the commit raced (the day rollover above, the
                 * late-NTP force-rebake) published with the active zone
                 * already -- the frame on screen IS the new city's
                 * viewport, nothing owed. */
            } else {
                wait_ack();
                knob_ui_gasp(KNOB_GASP_REGATHER);
                int32_t c15 = 32768, s15 = 0;
                knob_observer_theta(s_baked_epoch, &c15, &s15);
                /* Re-rotate the RESTING gray frame (s_baked_epoch's)
                 * through the new city's angle at the same disk center
                 * it was baked at, into the back buffer. The identity
                 * angle heals the other direction: a tilted frame falls
                 * back to the fixed north-up viewport when the new
                 * zone's q sits in the dead band (or the zone is a
                 * custom POSIX string with no city). The caption keeps
                 * the frame's own instant -- no re-bake. */
                if (moon_regather(s_buf[1 - s_front], MOON_SIZE, c15, s15)) {
                    __atomic_thread_fence(__ATOMIC_SEQ_CST);
                    s_pub++;
                    knob_ui_gasp_frames(s_pub, s_applied);
                    s_baked_tz = tz_now;
                    ESP_LOGI(TAG, "tz re-gather: observer view re-applied at %lld (pub=%lu)", (long long)s_baked_epoch,
                             (unsigned long)s_pub);
                } else {
                    /* No gray scratch (never baked, or a size change):
                     * the next re-bake owns the tilt. */
                    ESP_LOGW(TAG, "tz re-gather: no frame to re-rotate -- the next re-bake owns it");
                }
            }
        } else if (s_shown && now / 60 != s_caption_min && strcmp(s_caption_text, "moon unavailable") != 0) {
            /* The glass clock rolls with the minute: only the label
             * text moves (no bake, no publish). Without this the
             * caption is frozen at the last bake instant (the bench
             * caught it: the clock read 17:29 local while the caption
             * still spelled the 16:27-UTC bake instant -- a frozen
             * minute compounded by a UTC spelling). The s_shown gate
             * never stamps a clock over "no time"/"moon unavailable". */
            char cap[40];
            time_caption(cap, sizeof(cap), now);
            snprintf(s_caption_text, sizeof(s_caption_text), "%s", cap);
            s_caption_dirty = true;
            s_caption_min = now / 60;
        }
    }
}

/* ---- the swap task --------------------------------------------------- */

static void hide_all_images(void); /* below */

/**
 * Applies published frames inside the LVGL lock: descriptor swap + one
 * atomic lv_refr_now (the clock's whole-panel posture; the producer may
 * only reuse this buffer after the ack), caption, ack. Polling at 15 ms
 * paces nothing (the bake dominates) and keeps the panel owner out of
 * the producer's timing path. The retired strip reveal was this task's
 * second job (one atomic band flush per completed bake row); now the
 * partial rows of an in-flight bake are NEVER displayed -- the finished
 * buffer arrives as the one atomic flush, and the bake's watermark is
 * read by the seconds-arc seam instead (the compute section, user
 * 2026-11-24).
 */
static void swap_task(void *arg) {
    (void)arg;
    for (;;) {
        if (s_applied != s_pub && !s_nomem) {
            /* Pair with the producer's publish fence: read the buffer/
             * caption only after observing the new counter. */
            __atomic_thread_fence(__ATOMIC_SEQ_CST);
#if CONFIG_KNOB_DIAG_FRAME_TRACE
            ESP_LOGI(TAG, "swap: applying pub=%u (taking lock)", (unsigned)s_pub);
#endif
            knob_ui_gasp(KNOB_GASP_SWAP_LOCK);
            lvgl_lock();
            const int back = 1 - s_front;
            s_moon_dsc.data = (const uint8_t *)s_buf[back];
            if (!s_shown) {
                s_shown = true;
            }
            for (int i = 0; i < s_n_imgs; i++) {
                lv_obj_set_hidden(s_imgs[i], false);
                lv_obj_invalidate(s_imgs[i]);
            }
            if (s_caption_dirty) {
                s_caption_dirty = false;
                if (s_caption) {
                    caption_apply_locked();
                    /* #31 probe: caption geometry after relayout, 1 s
                     * throttle (the day tick re-labels each minute). */
                    static char last_cap[48];
                    static int64_t last_cap_us;
                    int64_t cap_us = esp_timer_get_time();
                    if (strcmp(last_cap, s_caption_text) != 0 && cap_us - last_cap_us > 1000000) {
                        last_cap_us = cap_us;
                        strlcpy(last_cap, s_caption_text, sizeof(last_cap));
                        ESP_LOGI(TAG, "caption '%s' x=%d y=%d w=%d h=%d scr=%dx%d", s_caption_text,
                                 lv_obj_get_x(s_caption), lv_obj_get_y(s_caption), (int)lv_obj_get_width(s_caption),
                                 (int)lv_obj_get_height(s_caption), (int)lv_obj_get_width(lv_screen_active()),
                                 (int)lv_obj_get_height(lv_screen_active()));
                    }
                }
            }
            knob_ui_gasp(KNOB_GASP_SWAP_REFR);
            lv_refr_now(NULL);
            s_front = back;
            s_applied = s_pub;
            lvgl_unlock();
            knob_ui_gasp(KNOB_GASP_SWAP_DONE);
            knob_ui_gasp_frames(s_pub, s_applied);
#if CONFIG_KNOB_DIAG_FRAME_TRACE
            ESP_LOGI(TAG, "swap: applied pub=%u (lock released)", (unsigned)s_pub);
            knob_ui_bf_probe("swap apply done (fresh bake on glass)");
#endif
        }
        vTaskDelay(pdMS_TO_TICKS(15));
    }
}

static void start_tasks(void) {
    s_started = true;
    s_gasp.magic = KNOB_GASP_MAGIC; /* arm the black box for this session */
    /* Producer = the clock's bake-producer posture (the re-bake/hourly
     * tasks): xTaskCreatePinnedToCoreWithCaps -- unregistered from TWDT
     * (its work never feeds the watchdog, so a spin of its own is
     * invisible to it), yet everything long-running on it yields: the
     * classify scan on a 20 ms budget (moon_event.c knob branches), the
     * bake by rows -- so sdkconfig.defaults keeps CPU1's
     * idle check ON with panic on expiry (bench 2026-11-11: the silent
     * TG1WDT boots were an unyielding scan with the check off),
     * pinned to CPU1 so the bake never starves the render/Wi-Fi core.
     * STACK IN INTERNAL RAM (was MALLOC_CAP_SPIRAM): the b924abf
     * systimer-tick family came back on the bench as a coredump -- the
     * core-0 tick ISR died jumping to a garbage return inside
     * prvTaskExitCriticalSafeSMPOnly (&xKernelLock) while the bake task
     * sat
     * hot in erfa (eraEpv00) on CPU1, and six other tasks were parked at
     * the identical cross-core critical-exit (vPortClearInterruptMask-
     * FromISR). On the original (non-SMP) FreeRTOS kernel every critical
     * section snoops the OTHER core over IPC, and the knob's moon_task
     * is a RESIDENT task that re-enters the 20 s erfa scan on every day/
     * event tick -- unlike the S3 clock, whose classify runs on a
     * spawn-per-job worker that exits (moon_ui.c:2755), so the S3 rarely
     * leaves a PSRAM stack live under a tick snoop. A PSRAM-backed stack
     * is the unsupported combination there (IDF: ISR/cache caveats) ->
     * internal DRAM, which has ~190 KB free (DIRAM 43 %). 12 KB, not 8:
     * the classify scan + the upcase sm[] overflowed 8 KB on the clock
     * (stack-protection fault, 2026-11-04). The swap task stays a plain
     * registered xTaskCreate (it polls and delays -- a watchdog on it is
     * a feature). */
    xTaskCreatePinnedToCoreWithCaps(moon_task, "knob_bake", 12288, NULL, 5, NULL, 1, MALLOC_CAP_INTERNAL);
    xTaskCreate(swap_task, "knob_swap", 8192, NULL, 7, NULL);
}

/* ---- public API ------------------------------------------------------- */

bool knob_ui_alloc_frames(void) {
    if (s_alloced) {
        return !s_nomem;
    }
    const size_t buf_sz = (size_t)MOON_SIZE * MOON_SIZE * sizeof(uint16_t);
    s_buf[0] = heap_caps_malloc(buf_sz, MALLOC_CAP_SPIRAM);
    s_buf[1] = heap_caps_malloc(buf_sz, MALLOC_CAP_SPIRAM);
    if (!s_buf[0] || !s_buf[1]) {
        free(s_buf[0]);
        free(s_buf[1]);
        s_buf[0] = s_buf[1] = NULL;
        s_nomem = true;
        ESP_LOGE(TAG, "PSRAM double buffer (%d KB x2) failed", (int)(buf_sz / 1024));
        return false;
    }
    s_moon_dsc.header.cf = LV_COLOR_FORMAT_RGB565; /* LVGL swaps into the canvas */
    s_moon_dsc.header.w = MOON_SIZE;
    s_moon_dsc.header.h = MOON_SIZE;
    s_moon_dsc.header.stride = MOON_SIZE * sizeof(uint16_t);
    s_moon_dsc.data = (const uint8_t *)s_buf[0];
    s_moon_dsc.data_size = (uint32_t)buf_sz;
    s_alloced = true;
    return true;
}

lv_obj_t *knob_ui_attach_moon_image(lv_obj_t *parent) {
    if (!s_alloced || s_n_imgs >= KNOB_MAX_IMGS) {
        return NULL;
    }
    lv_obj_t *img = lv_image_create(parent);
    lv_obj_set_pos(img, 0, 0);
    lv_obj_set_clickable(img, false);
    lv_image_set_src(img, &s_moon_dsc);
    /* Hidden until the first frame lands (keeps the "is a frame up?"
     * question answerable from the object tree); an attach AFTER frames
     * are already flowing (a later moon screen) shows it immediately. */
    lv_obj_set_hidden(img, !s_shown);
    s_imgs[s_n_imgs++] = img;
    return img;
}

void knob_ui_invalidate_all(void) {
    lvgl_lock();
    for (int i = 0; i < s_n_imgs; i++) {
        lv_obj_invalidate(s_imgs[i]);
    }
    lvgl_unlock();
}

void knob_ui_bind_caption(lv_obj_t *label) {
    s_caption = label;
    s_caption_gated = (label != NULL);
}

bool knob_ui_shown(void) { return s_shown; }

void knob_ui_lvgl_lock(void) { lvgl_lock(); }

void knob_ui_lvgl_unlock(void) { lvgl_unlock(); }

/* Legacy own-screen view (K7, the KNOB_UI_ENABLE=n fallback): black
 * screen + one attached moon image + the honest caption row. The shared-
 * UI path skips this and attaches through the seams instead. */
void knob_ui_create(void) {
    lv_obj_t *scr = lv_screen_active();
    lv_obj_set_style_bg_color(scr, lv_color_hex(0x000000), 0);
    lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);

    if (!knob_ui_alloc_frames()) {
        return;
    }
    if (!knob_ui_attach_moon_image(scr)) {
        return;
    }

    /* The round window clips hard: at 6 px off the bottom edge only a
     * ~139 px band survives, and the old auto-width label clipped both
     * ends of "2026-11-08 16:27 UTC" (bench photo, 2026-11-08). 28 px
     * up the band is ~205 px; the fixed 240 px box + DOT long mode
     * makes clipping impossible to miss -- it becomes an ellipsis. */
    s_caption = lv_label_create(scr);
    lv_label_set_text(s_caption, "moon unavailable");
    /* 16 px, not the 28 px default: at 28 the phase names ("demo 3/8
     * waxing-gibbous") would dot-truncate inside the 240 px box the
     * round window allows. */
    lv_obj_set_style_text_font(s_caption, &lv_font_montserrat_16, 0);
    lv_obj_set_width(s_caption, 240);
    lv_label_set_long_mode(s_caption, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_align(s_caption, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(s_caption, LV_ALIGN_BOTTOM_MID, 0, -28);
    lv_obj_set_clickable(s_caption, false);

    ESP_LOGI(TAG, "knob UI up (moon view, %d px disk r %.0f, PSRAM free %d KB)", MOON_SIZE, (double)s_moon_r,
             (int)(heap_caps_get_free_size(MALLOC_CAP_SPIRAM) / 1024));
}

/* Arm-path hide (LVGL lock held by the caller): every attached image
 * goes hidden until the next applied frame (the swap task re-shows all). */
static void hide_all_images(void) {
    for (int i = 0; i < s_n_imgs; i++) {
        lv_obj_set_hidden(s_imgs[i], true);
    }
}

#if CONFIG_KNOB_DIAG_FRAME_TRACE
/* [BF] probe (bench-only, the 2026-11-22 black-flash capture): the
 * user's flash is "the moon goes away right before entering the wifi
 * screen" -- home (sleep) screen with moon, a black frame with the
 * clock but no moon, then the wifi screen, then the fresh bake brings
 * the moon back. This dumps, at each boundary the flash crosses, the
 * HIDDEN state of every attached image + the screen each sits on, the
 * active screen, and the frame state (shown/pub/applied, the
 * descriptor's buffer target) -- so the capture names which image, on
 * which screen, is hidden (or pointing where) in the black frame. The
 * lock is taken internally (recursive mux; the caller may already
 * hold it). */
void knob_ui_bf_probe(const char *where) {
    const lv_obj_t *scr = (const lv_obj_t *)lv_screen_active();
    const char *on = (const char *)"?";
    const char *act = "?";
    lvgl_lock();
    if (scr == (const lv_obj_t *)objects.modem_sleep) {
        act = "home";
    } else if (scr == (const lv_obj_t *)objects.wifi) {
        act = "wifi";
    }
    ESP_LOGI(TAG, "BF %s: active=%s shown=%d pub=%u applied=%u dsc=%p buf0=%p buf1=%p homeVisible=%d wifiVisible=%d",
             where, act, (int)s_shown, (unsigned)s_pub, (unsigned)s_applied, (const void *)s_moon_dsc.data,
             (const void *)s_buf[0], (const void *)s_buf[1],
             (int)lv_obj_is_visible((const lv_obj_t *)objects.modem_sleep),
             (int)lv_obj_is_visible((const lv_obj_t *)objects.wifi));
    for (int i = 0; i < s_n_imgs; i++) {
        const lv_obj_t *par = lv_obj_get_parent(s_imgs[i]);
        on = "?";
        if (par == (const lv_obj_t *)objects.modem_sleep) {
            on = "home";
        } else if (par == (const lv_obj_t *)objects.wifi) {
            on = "wifi";
        }
        ESP_LOGI(TAG, "BF   img[%d] on %s hidden=%d visible=%d", i, on, (int)lv_obj_is_hidden(s_imgs[i]),
                 (int)lv_obj_is_visible(s_imgs[i]));
    }
    lvgl_unlock();
}
#endif

void knob_ui_show_no_time(void) {
    if (s_started || s_nomem) {
        return; /* a frame path owns the caption, or it names a real failure */
    }
    lvgl_lock();
    strlcpy(s_caption_text, "no time", sizeof(s_caption_text));
    caption_apply_locked();
    hide_all_images();
    lvgl_unlock();
}

bool knob_ui_show_moon(int64_t utc_epoch) {
    s_now_base_epoch = utc_epoch;
    s_now_base_us = esp_timer_get_time();
    if (!knob_ui_alloc_frames()) {
        return false; /* the double buffer never came up (alloc logged it) */
    }
    if (s_started) {
        /* K7d hook: called again when SNTP lands a real time -- the day
         * tick re-bakes the current phase within a second (since the
         * sweep retired it owns every re-bake). */
        s_force_rebake = true;
        return true;
    }
    /* The boot core only ARMS and starts: the ~20 s classify + the crisp
     * bake run on the producer (CPU1-pinned, TWDT-unregistered) so
     * app_main returns at once -- never-black is the caption's job, and
     * it names the instant being baked while the disk is still hidden
     * (it flips to "moon unavailable" if the bake fails). */
    time_caption(s_caption_text, sizeof(s_caption_text), utc_epoch);
    s_caption_min = utc_epoch / 60;
    s_front = 0;
    s_pub = 0;
    s_applied = 0;
    s_shown = false;

#if CONFIG_KNOB_UI_LAST_FRAME
    /* The persisted last frame (KNOB_UI_LAST_FRAME): a saved frame at
     * most LAST_FRAME_MAX_AGE_S old lands on the glass NOW -- one
     * atomic whole-panel flush (last_frame_warm takes the lock itself),
     * the caption naming the SAVED instant -- so a dial/tap/TIMER wake
     * (PSRAM lost in deep sleep) does not start from a black window
     * behind the Wi-Fi + NTP + bake window. The fresh bake then swaps
     * over it as one atomic flush (old-frame-then-atomic). No usable
     * frame = the honest pre-frame caption, the disk stays hidden
     * until the fresh bake unhides it (the very first boot after a
     * fresh flash; the B/W dummy disc retired 2026-11-28). */
    s_warm_on_glass = last_frame_warm(utc_epoch);
    if (!s_warm_on_glass) {
        lvgl_lock();
        caption_apply_locked();
        hide_all_images();
        lvgl_unlock();
    }
#else
    lvgl_lock();
    caption_apply_locked();
    hide_all_images();
    lvgl_unlock();
#endif
    /* The boot core mutating LVGL while lvgl_task renders is the bug
     * #31's photo caught (caption clipped/shifted): every object touch
     * here rides the lock, like the swap task and show_no_time do. */
    start_tasks();
    return true;
}

void knob_ui_tz_regather(void) {
    /* The settings_tz commit (LVGL task): arm the re-gather; the day
     * tick (the producer -- sole owner of the bake gray scratch)
     * re-rotates the resting frame through the ACTIVE zone at the
     * frame's own epoch and publishes it through the normal atomic
     * swap (moon_regather + the day-tick branch above). One
     * volatile flag store only -- the producer decides everything, so
     * no frame buffer is touched here, and a commit racing an
     * in-flight bake lands with the new city either way (that bake
     * reads the active zone at publish time). The 1 Hz cadence caps
     * the commit-to-glass latency at ~1 s. No-op until the day tick
     * is running (the boot bake's own publish restores the
     * invariant). */
    if (!s_started || s_nomem) {
        return;
    }
    s_tz_regather = true;
}
