/* audio_host.c -- the alarm-audio path of the Linux port (experimental).
 *
 * The device streams five baked ~1 s loops (components/ui/alarm_audio.c:
 * I2S + ES8311 codec, mono s16 @22050) from a FreeRTOS player task. The
 * host has no codec and must not link the device's I2S file, so this file
 * MIRRORS the same synthesis (hand-kept in sync with loop_gen_all: the
 * five loops are pure tone maths, no device types) and hands the result
 * to a sound player instead of a codec: synthesize -> WAV in /tmp ->
 * spawn the player (aplay/paplay/pw-play; MOON_CLOCK_SOUND_CMD overrides
 * the whole command, %s is the WAV path). The card is the first NON-USB
 * one in /proc/asound/cards -- the bench box's speakers hang off the
 * onboard analog out, not the USB adapter that claims card 0.
 *
 * Everything soft-fails like the device's audio init: no player, no card,
 * no sound -- the alarm stays display-only and the selection screen still
 * remembers its choice.
 *
 * Live-only: the kiosk app sets sim_audio_set_live(true) at startup; the
 * snapshot binary never does, so snapshots stay silent no matter what is
 * tapped (and the pixel gate never hears anything).
 *
 * Ring shape on the host vs the device: the device loops the selected
 * sound until the touch dismisses (hard cap CONFIG_UI_ALARM_RING_MAX_MIN,
 * 30 min; the hourly church-bell rule names its loop instead --
 * sim_audio_ring_start_for mirrors alarm_audio_ring_start_for); the host
 * writes the loop RING_LOOPS times into one
 * WAV (a 5-minute ring) and kills the player on dismiss -- a tap on the
 * glass is the host's dismiss (the device dismisses on touch too). After
 * the WAV ends the ring is over for that minute; it does not re-fire.
 */
#include <signal.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

#include <math.h>

#include "alarm_audio.h"

/* ---- the four loops (mirror of components/ui/alarm_audio.c) ----------- */

#define AH_SAMPLE_RATE 22050
#define AH_LOOP_SAMPLES (AH_SAMPLE_RATE * 1000 / 1000) /* 1 s, like the device */
#define AH_LOOP_COUNT ALARM_SOUND_COUNT                /* 5 (alarm_audio.h) */
/* The host ring's length in loops (the device rings until dismissed, cap
 * 30 min; a 5-minute WAV is the host's approximation -- see the header). */
#define AH_RING_LOOPS 300

static int16_t s_loops[AH_LOOP_COUNT][AH_LOOP_SAMPLES];
static bool s_live = false;
static pid_t s_ring_pid = -1;
static pid_t s_preview_pid = -1;

static int16_t ah_clip16(double v) {
    if (v > 32767.0)
        return 32767;
    if (v < -32767.0)
        return -32767;
    return (int16_t)v;
}

/* The device's loop_gen_all, sample for sample (the fade/segment/burst
 * maths incl.): two-tone A5/E5, 2 kHz square bursts, the 880 Hz bell with
 * its partials, the C5-E5-G5-C6 arpeggio, the 196 Hz church bell with its
 * inharmonic partial ladder. */
static void ah_loop_gen_all(void) {
    const int fade = (int)(0.010 * AH_SAMPLE_RATE); // 10 ms attack/release
    const double amp = 0.5 * 32767.0;
    const int seg = AH_LOOP_SAMPLES / 4; // 5512 (250 ms, the 1-sample remainder lands in the last segment)

    /* 0: two-tone A5/E5 -- four 250 ms segments, alternating. */
    {
        const double freqs[2] = {880.0, 659.255};
        int16_t *dst = s_loops[0];
        for (int h = 0; h < 4; h++) {
            const int n = (h == 3) ? AH_LOOP_SAMPLES - 3 * seg : seg;
            double phase = 0.0;
            const double w = 2.0 * M_PI * freqs[h & 1] / (double)AH_SAMPLE_RATE;
            for (int i = 0; i < n; i++) {
                phase += w;
                double env = 1.0;
                if (i < fade) {
                    env = (double)i / (double)fade;
                } else if (i >= n - fade) {
                    env = (double)(n - i) / (double)fade;
                }
                dst[i] = ah_clip16(sin(phase) * amp * env);
            }
            dst += n;
        }
    }

    /* 1: classic digital beep -- 2 kHz square, three 200 ms bursts with
     * 200 ms gaps (the square keeps 10 ms attack/release against clicks). */
    {
        const int burst = AH_SAMPLE_RATE * 2 / 10; // 200 ms
        const double w = 2.0 * M_PI * 2000.0 / (double)AH_SAMPLE_RATE;
        int16_t *dst = s_loops[1];
        for (int i = 0; i < AH_LOOP_SAMPLES; i++) {
            const int t = i % (2 * burst); // 0..burst-1 on, burst..2*burst-1 off
            double s = 0.0;
            if (t < burst) {
                double env = 1.0;
                if (t < fade) {
                    env = (double)t / (double)fade;
                } else if (t >= burst - fade) {
                    env = (double)(burst - t) / (double)fade;
                }
                s = sin(w * (double)t) > 0.0 ? 1.0 : -1.0; // the square
                dst[i] = ah_clip16(s * amp * env);
            } else {
                dst[i] = 0;
            }
        }
    }

    /* 2: soft bell chime -- one strike, the 880 Hz fundamental + partials
     * with an exponential decay (tau 350 ms) over the whole second. */
    {
        const double f[4] = {880.0, 1760.0, 2640.0, 3520.0};
        const double a[4] = {1.0, 0.5, 0.25, 0.12};
        const double tau = 0.35;
        const double bell_amp = 0.30 * 32767.0; // the partials sum > 1; the 0.30 keeps the peak in range
        int16_t *dst = s_loops[2];
        for (int i = 0; i < AH_LOOP_SAMPLES; i++) {
            double t = (double)i / (double)AH_SAMPLE_RATE;
            double env = 1.0;
            if (i < 5) {
                env = (double)i / 5.0; // 5 ms attack (no tick)
            }
            double v = 0.0;
            for (int p = 0; p < 4; p++) {
                v += a[p] * sin(2.0 * M_PI * f[p] * t) * exp(-t / tau);
            }
            dst[i] = ah_clip16(v * bell_amp * env);
        }
    }

    /* 3: melodic arpeggio -- C5-E5-G5-C6, four 250 ms segments. */
    {
        const double freqs[4] = {523.25, 659.255, 783.99, 1046.5};
        int16_t *dst = s_loops[3];
        for (int h = 0; h < 4; h++) {
            const int n = (h == 3) ? AH_LOOP_SAMPLES - 3 * seg : seg;
            double phase = 0.0;
            const double w = 2.0 * M_PI * freqs[h] / (double)AH_SAMPLE_RATE;
            for (int i = 0; i < n; i++) {
                phase += w;
                double env = 1.0;
                if (i < fade) {
                    env = (double)i / (double)fade;
                } else if (i >= n - fade) {
                    env = (double)(n - i) / (double)fade;
                }
                dst[i] = ah_clip16(sin(phase) * amp * env);
            }
            dst += n;
        }
    }

    /* 4: church bell -- one deep inharmonic strike (the device's
     * ALARM_SOUND_CHURCH_BELL, the hourly rule's sound): the hum/strike/
     * tierce/quint/nominal + two upper partials, each with its own decay.
     * 4 ms attack, 25 ms release at the loop end (mirrors the device). */
    {
        const double f0 = 196.0;
        const double ratio[7] = {0.5, 1.0, 1.2, 1.5, 2.0, 2.5, 3.0};
        const double a[7] = {0.70, 1.00, 0.50, 0.35, 0.60, 0.22, 0.15};
        const double tau[7] = {0.60, 0.55, 0.40, 0.35, 0.30, 0.20, 0.15};
        const double church_amp = 0.22 * 32767.0;
        const int atk = (int)(0.004 * AH_SAMPLE_RATE);
        const int rel = (int)(0.025 * AH_SAMPLE_RATE);
        int16_t *dst = s_loops[4];
        for (int i = 0; i < AH_LOOP_SAMPLES; i++) {
            double t = (double)i / (double)AH_SAMPLE_RATE;
            double env = 1.0;
            if (i < atk) {
                env = (double)i / (double)atk;
            } else if (i >= AH_LOOP_SAMPLES - rel) {
                env = (double)(AH_LOOP_SAMPLES - i) / (double)rel;
            }
            double v = 0.0;
            for (int p = 0; p < 7; p++) {
                v += a[p] * sin(2.0 * M_PI * f0 * ratio[p] * t) * exp(-t / tau[p]);
            }
            dst[i] = ah_clip16(v * church_amp * env);
        }
    }
}

/* ---- the WAV writer ---------------------------------------------------- */

static void ah_put_u32(unsigned char *p, uint32_t v) {
    p[0] = v & 0xff;
    p[1] = (v >> 8) & 0xff;
    p[2] = (v >> 16) & 0xff;
    p[3] = (v >> 24) & 0xff;
}

static void ah_put_u16(unsigned char *p, uint16_t v) {
    p[0] = v & 0xff;
    p[1] = (v >> 8) & 0xff;
}

/* Write `loops` copies of loop `id` as one 16-bit mono PCM WAV, applying
 * the device's play envelope: ramp_ms linear up to vol_full/100 at the
 * head (the preview's 300 ms, the ring's 2.5 s -- no startup click). */
static void ah_write_wav(const char *path, int id, int loops, int ramp_ms, int vol_full) {
    FILE *f = fopen(path, "wb");
    if (!f)
        return;
    const size_t samples = (size_t)loops * AH_LOOP_SAMPLES;
    const size_t data = samples * 2;
    unsigned char h[44];
    memset(h, 0, sizeof h);
    memcpy(h, "RIFF", 4);
    ah_put_u32(h + 4, (uint32_t)(36 + data));
    memcpy(h + 8, "WAVE", 4);
    memcpy(h + 12, "fmt ", 4);
    ah_put_u32(h + 16, 16);
    ah_put_u16(h + 20, 1); /* PCM */
    ah_put_u16(h + 22, 1); /* mono */
    ah_put_u32(h + 24, AH_SAMPLE_RATE);
    ah_put_u32(h + 28, AH_SAMPLE_RATE * 2);
    ah_put_u16(h + 32, 2);
    ah_put_u16(h + 34, 16);
    memcpy(h + 36, "data", 4);
    ah_put_u32(h + 40, (uint32_t)data);
    fwrite(h, 1, sizeof h, f);

    const int ramp = ramp_ms * AH_SAMPLE_RATE / 1000;
    const double full = vol_full / 100.0;
    int16_t buf[4096];
    for (size_t done = 0; done < samples;) {
        size_t n = samples - done;
        if (n > sizeof buf / sizeof buf[0])
            n = sizeof buf / sizeof buf[0];
        for (size_t i = 0; i < n; i++) {
            const size_t g = done + i; // global sample index
            double env = full;
            if ((int)g < ramp)
                env = full * (double)g / (double)ramp;
            double v = s_loops[id][g % AH_LOOP_SAMPLES] * env;
            buf[i] = ah_clip16(v);
        }
        fwrite(buf, 2, n, f);
        done += n;
    }
    fclose(f);
}

/* ---- the player -------------------------------------------------------- */

/* The first NON-USB card in /proc/asound/cards (the bench box's speakers
 * hang off the onboard analog out while a USB adapter claims card 0);
 * NULL when every card is USB or the list is unreadable -> "default". */
static char ah_card_buf[16];
static const char *ah_pick_card(void) {
    FILE *f = fopen("/proc/asound/cards", "r");
    if (!f)
        return NULL;
    char line[256];
    const char *out = NULL;
    while (fgets(line, sizeof line, f)) {
        int id = -1;
        if (sscanf(line, " %d [", &id) != 1)
            continue;
        if (strstr(line, "USB"))
            continue;
        snprintf(ah_card_buf, sizeof ah_card_buf, "%d", id);
        out = ah_card_buf;
        break;
    }
    fclose(f);
    return out;
}

/* Resolve a player to an ABSOLUTE path: access() does not search PATH
 * (execvp does), so a bare name would check the cwd -- the bench's first
 * "no sound player" was exactly that. The absolute path also keeps the
 * spawned shell off the app's PATH. */
static char ah_player_buf[128];
static const char *ah_find_player(const char *name) {
    static const char *dirs[] = {"/usr/bin/", "/bin/", "/usr/local/bin/"};
    for (size_t i = 0; i < sizeof dirs / sizeof dirs[0]; i++) {
        snprintf(ah_player_buf, sizeof ah_player_buf, "%s%s", dirs[i], name);
        if (access(ah_player_buf, X_OK) == 0)
            return ah_player_buf;
    }
    return NULL;
}

/* Spawn the player on `wav`; returns the pid or -1 when no player exists.
 * MOON_CLOCK_SOUND_CMD replaces the whole command (%s = the wav path). */
static pid_t ah_spawn(const char *wav) {
    char cmd[512];
    const char *override = getenv("MOON_CLOCK_SOUND_CMD");
    const char *aplay = override ? NULL : ah_find_player("aplay");
    if (override && *override) {
        snprintf(cmd, sizeof cmd, override, wav);
    } else if (aplay) {
        /* The bench box's speakers hang off the onboard analog out while
         * a USB adapter claims card 0 -- ALSA "default" would follow the
         * USB card and stay silent, so the first NON-USB card wins. */
        const char *card = ah_pick_card();
        if (card)
            snprintf(cmd, sizeof cmd, "%s -q -D plughw:%s,0 %s", aplay, card, wav);
        else
            snprintf(cmd, sizeof cmd, "%s -q %s", aplay, wav);
    } else if ((aplay = ah_find_player("paplay"))) {
        snprintf(cmd, sizeof cmd, "%s %s", aplay, wav);
    } else if ((aplay = ah_find_player("pw-play"))) {
        snprintf(cmd, sizeof cmd, "%s %s", aplay, wav);
    } else {
        return -1;
    }
    pid_t pid = fork();
    if (pid < 0)
        return -1;
    if (pid == 0) {
        /* Own process group: ring_stop kills the GROUP, so the player
           child dies with the shell -- the shell does not exec in place,
           and a kill of the shell alone orphaned the player (the bench's
           "the tone keeps ringing after the tap": the orphan held the
           card, so every later ring failed with EBUSY while the orphan
           played on). */
        setpgid(0, 0);
        execl("/bin/sh", "sh", "-c", cmd, (char *)NULL);
        _exit(127);
    }
    return pid;
}

/* ---- the public seam --------------------------------------------------- */

void sim_audio_set_live(bool on) {
    s_live = on;
    if (on)
        ah_loop_gen_all();
}

void sim_audio_preview(int id) {
    if (!s_live || id < 0 || id >= AH_LOOP_COUNT)
        return;
    /* One stream at a time, like the device's shared codec. */
    if (s_ring_pid > 0 || s_preview_pid > 0)
        return;
    const char *wav = "/tmp/moon-clock-sound-preview.wav";
    ah_write_wav(wav, id, 1, 300, 75);
    s_preview_pid = ah_spawn(wav);
    if (s_preview_pid > 0)
        printf("[audio] preview sound %d (%s)\n", id, alarm_audio_name(id));
    else
        printf("[audio] no sound player (install alsa-utils or set MOON_CLOCK_SOUND_CMD)\n");
}

void sim_audio_ring_start(void) { sim_audio_ring_start_for(alarm_audio_selected()); }

/* Ring a NAMED loop (the device's alarm_audio_ring_start_for): the hourly
 * church-bell fire passes ALARM_SOUND_CHURCH_BELL -- the bell option IS
 * the sound, independent of the picker's standing choice. Out-of-range
 * ids fall back to the selection, like the device. */
void sim_audio_ring_start_for(int id) {
    if (!s_live || s_ring_pid > 0)
        return;
    if (s_preview_pid > 0)
        return;
    if (id < 0 || id >= AH_LOOP_COUNT)
        id = alarm_audio_selected();
    const char *wav = "/tmp/moon-clock-sound-ring.wav";
    ah_write_wav(wav, id, AH_RING_LOOPS, 2500, 75);
    s_ring_pid = ah_spawn(wav);
    if (s_ring_pid > 0)
        printf("[audio] ring started (sound %d: %s, %d s)\n", id, alarm_audio_name(id), AH_RING_LOOPS);
    else
        printf("[audio] no sound player (install alsa-utils or set MOON_CLOCK_SOUND_CMD)\n");
}

/* Reaps the player when it ends on its own (the WAV ran out). */
bool sim_audio_ring_active(void) {
    if (s_ring_pid <= 0)
        return false;
    int st;
    if (waitpid(s_ring_pid, &st, WNOHANG) == s_ring_pid) {
        s_ring_pid = -1;
        printf("[audio] ring ended (sound finished)\n");
        return false;
    }
    return true;
}

void sim_audio_ring_stop(void) {
    if (s_ring_pid <= 0)
        return;
    kill(-s_ring_pid, SIGTERM); /* the group: the shell AND its player */
    waitpid(s_ring_pid, NULL, 0);
    s_ring_pid = -1;
    printf("[audio] ring stopped (dismissed)\n");
}

/* The preview's own player: reaped on the next poll so it never blocks a
 * second preview. The ring's player likewise: a finished WAV (the host's
 * 5-minute approximation of the device's ring-until-dismissed) must clear
 * s_ring_pid on the tick, or every later ring_start_for sees a "live" ring
 * and returns silently -- the night of the silent hourly church-bell
 * fires (2026-12-25: the 18:00 WAV ended, the pid stayed stale until a
 * tap reaped it, and 19:00..10:00 fired without a sound). Called from the
 * live loop's tick. */
void sim_audio_poll(void) {
    if (s_preview_pid > 0) {
        int st;
        if (waitpid(s_preview_pid, &st, WNOHANG) == s_preview_pid)
            s_preview_pid = -1;
    }
    if (s_ring_pid > 0) {
        int st;
        if (waitpid(s_ring_pid, &st, WNOHANG) == s_ring_pid) {
            s_ring_pid = -1;
            printf("[audio] ring ended (sound finished)\n");
        }
    }
}
