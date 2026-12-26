/* audio_host.c -- the alarm-audio path of the Linux port (experimental).
 *
 * The device streams five baked ~1 s loops (components/ui/alarm_audio.c:
 * I2S + ES8311 codec, mono s16 @22050) from a FreeRTOS player task. The
 * synthesis itself is SHARED source (components/ui/alarm_audio_loops.c:
 * pure tone maths, no device types) -- both this file and the device's
 * codec path compile it, so a loop edit lands on both sides or neither
 * (the hand-kept mirror it replaces drifted once already: the app silently
 * played silence for a loop the device had gained). This file hands the
 * filled loops to a sound player instead of a codec: WAV in /tmp ->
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
 * 30 min; the church bell names its loop AND its strike count --
 * sim_audio_ring_start_for mirrors alarm_audio_ring_strikes); the host
 * writes the loop RING_LOOPS times (or the strike count) into one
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
#include "alarm_audio_loops.h"

/* The host ring's length in loops (the device rings until dismissed, cap
 * 30 min; a 5-minute WAV is the host's approximation -- see the header). */
#define AH_RING_LOOPS 300

static int16_t s_loops[ALARM_SOUND_COUNT * ALARM_LOOP_SAMPLES];
static bool s_live = false;
static pid_t s_ring_pid = -1;
static pid_t s_preview_pid = -1;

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
static int16_t ah_clip16(double v) {
    if (v > 32767.0)
        return 32767;
    if (v < -32767.0)
        return -32767;
    return (int16_t)v;
}

static void ah_write_wav(const char *path, int id, int loops, int ramp_ms, int vol_full) {
    FILE *f = fopen(path, "wb");
    if (!f)
        return;
    const size_t samples = (size_t)loops * ALARM_LOOP_SAMPLES;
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
    ah_put_u32(h + 24, ALARM_LOOP_SAMPLE_RATE);
    ah_put_u32(h + 28, ALARM_LOOP_SAMPLE_RATE * 2);
    ah_put_u16(h + 32, 2);
    ah_put_u16(h + 34, 16);
    memcpy(h + 36, "data", 4);
    ah_put_u32(h + 40, (uint32_t)data);
    fwrite(h, 1, sizeof h, f);

    const int ramp = ramp_ms * ALARM_LOOP_SAMPLE_RATE / 1000;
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
            double v = s_loops[id * ALARM_LOOP_SAMPLES + (g % ALARM_LOOP_SAMPLES)] * env;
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
        alarm_audio_loops_fill(s_loops);
}

void sim_audio_preview(int id) {
    if (!s_live || id < 0 || id >= ALARM_SOUND_COUNT)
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

void sim_audio_ring_start(void) { sim_audio_ring_start_for(alarm_audio_selected(), 0); }

/* Ring a NAMED loop with a STRIKE COUNT (the device's
 * alarm_audio_ring_strikes): the WAV carries exactly `passes` loop
 * passes -- the church bell's fire passes its strike count, so the ring
 * ends by itself when the sound does; passes <= 0 writes the host's
 * AH_RING_LOOPS approximation of the device's ring-until-dismissed.
 * Out-of-range ids fall back to the selection, like the device. */
void sim_audio_ring_start_for(int id, int passes) {
    if (!s_live || s_ring_pid > 0)
        return;
    if (s_preview_pid > 0)
        return;
    if (id < 0 || id >= ALARM_SOUND_COUNT)
        id = alarm_audio_selected();
    const int loops = passes > 0 ? passes : AH_RING_LOOPS;
    const char *wav = "/tmp/moon-clock-sound-ring.wav";
    /* A strike-count ring skips the ramp (the mirror of the device's
       play_task: the bell's own attack is the envelope; a 2-strike ring
       inside the 2.5 s ramp made the first strikes inaudible). */
    ah_write_wav(wav, id, loops, passes > 0 ? 0 : 2500, 75);
    s_ring_pid = ah_spawn(wav);
    if (s_ring_pid > 0)
        printf("[audio] ring started (sound %d: %s, %d s%s)\n", id, alarm_audio_name(id), loops,
               passes > 0 ? " = strike count" : "");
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
