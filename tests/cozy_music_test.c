// SPDX-License-Identifier: Apache-2.0
/* Host check: cc -std=c11 -O2 -I components/app_hello/include tests/cozy_music_test.c
   components/app_hello/cozy_music.c -lm -o /tmp/cozy-test && /tmp/cozy-test */
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cozy_music.h"

enum { LOOP_FRAMES = COZY_MUSIC_SAMPLE_RATE * 128U * 30U / 78U };
static const double tau = 6.283185307179586;

static double tone_energy(const int16_t *pcm, unsigned count, double hz)
{
    double a = 0, b = 0, c = 2.0 * cos(tau * hz / COZY_MUSIC_SAMPLE_RATE);
    for (unsigned i = 0; i < count; ++i) {
        double window = 0.5 - 0.5 * cos(tau * i / (count - 1));
        double current = window * pcm[i] + c * a - b;
        b = a;
        a = current;
    }
    return a*a + b*b - c*a*b;
}

static double check_track(cozy_music_mode_t mode)
{
    const size_t frames = 2U * LOOP_FRAMES + 512;
    int16_t *data = malloc(frames * sizeof(*data));
    cozy_music_t *music = cozy_music_create(mode);
    assert(data && music);
    cozy_music_render(music, data, frames);
    cozy_music_destroy(music);

    /* The codec task and the host audio callback supply different chunk sizes. */
    music = cozy_music_create(mode);
    assert(music);
    int16_t block[391];
    for (size_t at = 0; at < frames;) {
        size_t n = 1 + at % 391;
        if (n > frames - at) n = frames - at;
        cozy_music_render(music, block, n);
        assert(!memcmp(block, data + at, n * sizeof(*data)));
        at += n;
    }
    cozy_music_destroy(music);

    double sum_squares = 0;
    int peak = 0;
    for (size_t i = 0; i < frames; ++i) {
        int sample = data[i];
        if (abs(sample) > peak) peak = abs(sample);
        sum_squares += (double)sample * sample;
    }
    double rms = sqrt(sum_squares / frames) / 32768.0;
    assert(peak < 32760 && rms > 0.025 && rms < 0.12);
    assert(abs((int)data[LOOP_FRAMES] - data[LOOP_FRAMES - 1]) < 300);

    /* The first beat returns in phase after bar sixteen while the room and breeze continue. */
    double cross = 0, a = 0, b = 0;
    for (size_t i = 3000; i < 13000; ++i) {
        double x = data[i], y = data[LOOP_FRAMES + i];
        cross += x*y;
        a += x*x;
        b += y*y;
    }
    assert(cross / sqrt(a*b) > 0.95);

    /* Reference pitches from both eight-bar phrases and the final pickup. */
    static const unsigned notes[][2] = {{0,72},{4,79},{18,72},{40,79},{64,77},{82,84},{120,69},{126,72}};
    for (unsigned i = 0; i < sizeof(notes)/sizeof(notes[0]); ++i) {
        unsigned offset = notes[i][0] * COZY_MUSIC_SAMPLE_RATE * 30U / 78U + 720U;
        double hz = 440.0 * exp2(((int)notes[i][1] - 69) / 12.0);
        double expected = tone_energy(data + offset, 1600, hz);
        assert(expected > 16 * tone_energy(data + offset, 1600, hz * exp2(-1.0/12.0)));
        assert(expected > 16 * tone_energy(data + offset, 1600, hz * exp2(1.0/12.0)));
    }

    printf("%s: %.1f dBFS RMS, %.1f dBFS peak; loop seam delta %d PCM units\n",
           mode == COZY_MUSIC_QUIET_VIEW ? "Quiet view" : "Wonderland", 20*log10(rms),
           20*log10(peak/32768.0), abs((int)data[LOOP_FRAMES] - data[LOOP_FRAMES - 1]));
    free(data);
    return rms;
}

int main(void)
{
    assert(cozy_music_create((cozy_music_mode_t)9) == NULL);
    double wonderland = check_track(COZY_MUSIC_WONDERLAND);
    assert(check_track(COZY_MUSIC_QUIET_VIEW) < 0.85 * wonderland);
    puts("Both 16-bar arrangements passed timing, pitch, loudness, seam and chunk-invariance checks.");
    return 0;
}
