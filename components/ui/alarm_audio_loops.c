/**
 * @file alarm_audio_loops.c
 * @brief The baked alarm-loop synthesis + name table (SHARED source).
 *
 * Moved verbatim from components/ui/alarm_audio.c's loop_gen_all when the
 * native Linux app (app/audio_host.c) stopped mirroring the synthesis by
 * hand: the device streams these loops through its I2S codec, the app
 * mirrors them into a WAV for a sound player, and BOTH compile this one
 * file, so a loop edit (the five-loop set incl. the church bell) can never
 * land on one side and drift on the other. The maths is pure tone
 * synthesis -- no device types, no I/O, no state -- which is what makes it
 * shareable across the codec build and the host build.
 *
 * Loops (1 s each, mono s16 @22050): 0 two-tone A5/E5, 1 classic digital
 * beep, 2 soft bell chime, 3 melodic arpeggio, 4 church bell (the hourly
 * church-bell rule's sound).
 */

#include <math.h>

#include "alarm_audio_loops.h"

const char *const alarm_audio_names[ALARM_SOUND_COUNT] = {"Two-Tone", "Beep", "Bell", "Arpeggio", "Church Bell"};

static int16_t clip16(double v) {
    if (v > 32767.0)
        return 32767;
    if (v < -32767.0)
        return -32767;
    return (int16_t)v;
}

// Bake all five loops (once, at init): 1 s each at 22050 mono s16.
void alarm_audio_loops_fill(int16_t *loops) {
    const int fade = (int)(0.010 * ALARM_LOOP_SAMPLE_RATE); // 10 ms attack/release
    const double amp = 0.5 * 32767.0;
    const int seg = ALARM_LOOP_SAMPLES / 4; // 5512 (250 ms, the 1-sample remainder lands in the last segment)

    // 0: two-tone A5/E5 — four 250 ms segments, alternating.
    {
        const double freqs[2] = {880.0, 659.255};
        int16_t *dst = loops; // loop 0
        for (int h = 0; h < 4; h++) {
            const int n = (h == 3) ? ALARM_LOOP_SAMPLES - 3 * seg : seg;
            double phase = 0.0;
            const double w = 2.0 * M_PI * freqs[h & 1] / (double)ALARM_LOOP_SAMPLE_RATE;
            for (int i = 0; i < n; i++) {
                phase += w;
                double env = 1.0;
                if (i < fade) {
                    env = (double)i / (double)fade;
                } else if (i >= n - fade) {
                    env = (double)(n - i) / (double)fade;
                }
                dst[i] = clip16(sin(phase) * amp * env);
            }
            dst += n;
        }
    }

    // 1: classic digital beep — 2 kHz square, three 200 ms bursts with
    // 200 ms gaps (the square keeps 10 ms attack/release against clicks).
    {
        const int burst = ALARM_LOOP_SAMPLE_RATE * 2 / 10; // 200 ms
        const double w = 2.0 * M_PI * 2000.0 / (double)ALARM_LOOP_SAMPLE_RATE;
        int16_t *dst = loops + ALARM_LOOP_SAMPLES; // loop 1
        for (int i = 0; i < ALARM_LOOP_SAMPLES; i++) {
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
                dst[i] = clip16(s * amp * env);
            } else {
                dst[i] = 0;
            }
        }
    }

    // 2: soft bell chime — one strike, the 880 Hz fundamental + partials
    // with an exponential decay (tau 350 ms) over the whole second.
    {
        const double f[4] = {880.0, 1760.0, 2640.0, 3520.0};
        const double a[4] = {1.0, 0.5, 0.25, 0.12};
        const double tau = 0.35;
        const double bell_amp = 0.30 * 32767.0; // the partials sum > 1; the 0.30 keeps the peak in range
        int16_t *dst = loops + 2 * ALARM_LOOP_SAMPLES;
        for (int i = 0; i < ALARM_LOOP_SAMPLES; i++) {
            double t = (double)i / (double)ALARM_LOOP_SAMPLE_RATE;
            double env = 1.0;
            if (i < 5) {
                env = (double)i / 5.0; // 5 ms attack (no tick)
            }
            double v = 0.0;
            for (int p = 0; p < 4; p++) {
                v += a[p] * sin(2.0 * M_PI * f[p] * t) * exp(-t / tau);
            }
            dst[i] = clip16(v * bell_amp * env);
        }
    }

    // 3: melodic arpeggio — C5-E5-G5-C6, four 250 ms segments.
    {
        const double freqs[4] = {523.25, 659.255, 783.99, 1046.5};
        int16_t *dst = loops + 3 * ALARM_LOOP_SAMPLES;
        for (int h = 0; h < 4; h++) {
            const int n = (h == 3) ? ALARM_LOOP_SAMPLES - 3 * seg : seg;
            double phase = 0.0;
            const double w = 2.0 * M_PI * freqs[h] / (double)ALARM_LOOP_SAMPLE_RATE;
            for (int i = 0; i < n; i++) {
                phase += w;
                double env = 1.0;
                if (i < fade) {
                    env = (double)i / (double)fade;
                } else if (i >= n - fade) {
                    env = (double)(n - i) / (double)fade;
                }
                dst[i] = clip16(sin(phase) * amp * env);
            }
            dst += n;
        }
    }

    // 4: church bell — one deep inharmonic strike (the hourly church-bell
    // rule's sound, ALARM_SOUND_CHURCH_BELL): the bell's partial ladder —
    // the hum an octave below the strike tone, the strike tone (G3), the
    // minor tierce, the perfect quint, the nominal and two upper
    // partials — each partial with its own exponential decay (the higher
    // ones die faster, as on a real bell). A 4 ms attack keeps the strike
    // from ticking; the 25 ms release at the loop end damps the seam
    // (the strike is still ~15% up at 1 s — a hard wrap would click).
    {
        const double f0 = 196.0; // the strike tone (G3): deep, yet audible on the small speaker
        const double ratio[7] = {0.5, 1.0, 1.2, 1.5, 2.0, 2.5, 3.0};
        const double a[7] = {0.70, 1.00, 0.50, 0.35, 0.60, 0.22, 0.15};
        const double tau[7] = {0.60, 0.55, 0.40, 0.35, 0.30, 0.20, 0.15};
        const double church_amp = 0.22 * 32767.0; // the partials sum ~3.5; the 0.22 keeps the peak in range
        const int atk = (int)(0.004 * ALARM_LOOP_SAMPLE_RATE); // 4 ms attack
        const int rel = (int)(0.025 * ALARM_LOOP_SAMPLE_RATE); // 25 ms release
        int16_t *dst = loops + 4 * ALARM_LOOP_SAMPLES;
        for (int i = 0; i < ALARM_LOOP_SAMPLES; i++) {
            double t = (double)i / (double)ALARM_LOOP_SAMPLE_RATE;
            double env = 1.0;
            if (i < atk) {
                env = (double)i / (double)atk;
            } else if (i >= ALARM_LOOP_SAMPLES - rel) {
                env = (double)(ALARM_LOOP_SAMPLES - i) / (double)rel;
            }
            double v = 0.0;
            for (int p = 0; p < 7; p++) {
                v += a[p] * sin(2.0 * M_PI * f0 * ratio[p] * t) * exp(-t / tau[p]);
            }
            dst[i] = clip16(v * church_amp * env);
        }
    }
}
