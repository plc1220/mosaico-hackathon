// SPDX-License-Identifier: Apache-2.0
#include "cozy_music.h"

#include <math.h>
#include <stdbool.h>
#include <stdlib.h>

enum { SCORE_STEPS = 128, STEPS_PER_BAR = 8, TEMPO = 78 };
#define RATE ((float)COZY_MUSIC_SAMPLE_RATE)
#define EIGHTH (30.0f / TEMPO)
#define TAU 6.28318530718f

/* Transcribed from Little Explorer Cozy BGM Studio, F major, 16 bars. */
typedef struct { uint8_t root, fifth, notes[4]; } chord_score_t;
static const chord_score_t chords[] = {
    {41, 48, {53, 57, 60, 64}}, /* Fmaj7 */
    {40, 47, {52, 55, 59, 62}}, /* Em7 */
    {38, 45, {50, 53, 57, 60}}, /* Dm7 */
    {36, 43, {48, 52, 55, 57}}, /* C6 */
    {46, 53, {50, 53, 57, 62}}, /* Bbmaj7 */
    {45, 52, {52, 55, 60, 64}}, /* Am7 */
    {43, 50, {50, 53, 58, 62}}, /* Gm7 */
    {36, 43, {50, 53, 58, 62}}, /* C9sus4 */
    {41, 48, {53, 57, 60, 64}}, /* Fmaj7 */
    {45, 52, {52, 57, 62, 67}}, /* A7sus4 */
    {38, 45, {53, 57, 60, 64}}, /* Dm9 */
    {36, 43, {51, 55, 58, 62}}, /* Cm7 */
    {46, 53, {53, 57, 62, 65}}, /* Bbmaj7 */
    {45, 52, {52, 55, 60, 64}}, /* Am7 */
    {43, 50, {53, 57, 58, 62}}, /* Gm9 */
    {41, 48, {55, 57, 60, 64}}, /* Fmaj9 */
};

typedef struct { uint8_t pitch, eighths, velocity; } melody_note_t;
static const melody_note_t melody[SCORE_STEPS] = {
    [0] = {72, 2, 85}, [2] = {76, 2, 75}, [4] = {79, 3, 90}, [7] = {77, 1, 65},
    [8] = {76, 3, 82}, [11] = {74, 1, 68}, [12] = {72, 2, 78}, [14] = {71, 2, 70},
    [16] = {69, 2, 84}, [18] = {72, 2, 74}, [20] = {77, 3, 88}, [23] = {76, 1, 66},
    [24] = {74, 3, 80}, [27] = {72, 1, 65}, [28] = {69, 4, 76},
    [32] = {70, 2, 82}, [34] = {74, 2, 75}, [36] = {77, 2, 85}, [38] = {81, 2, 88},
    [40] = {79, 3, 84}, [43] = {76, 1, 68}, [44] = {72, 4, 76},
    [48] = {74, 2, 80}, [50] = {77, 2, 74}, [52] = {76, 2, 78}, [54] = {74, 2, 72},
    [56] = {72, 4, 82}, [60] = {74, 2, 70}, [62] = {76, 2, 74},
    [64] = {77, 2, 88}, [66] = {79, 2, 80}, [68] = {81, 3, 92}, [71] = {79, 1, 70},
    [72] = {76, 3, 84}, [75] = {74, 1, 68}, [76] = {76, 2, 76}, [78] = {79, 2, 80},
    [80] = {81, 2, 90}, [82] = {84, 2, 86}, [84] = {81, 2, 82}, [86] = {77, 2, 75},
    [88] = {79, 3, 82}, [91] = {77, 1, 66}, [92] = {74, 4, 74},
    [96] = {74, 2, 84}, [98] = {77, 2, 78}, [100] = {81, 3, 88}, [103] = {79, 1, 70},
    [104] = {76, 2, 80}, [106] = {72, 2, 72}, [108] = {74, 2, 76}, [110] = {76, 2, 78},
    [112] = {74, 3, 82}, [115] = {72, 1, 68}, [116] = {69, 2, 74}, [118] = {72, 2, 76},
    [120] = {69, 6, 84}, [126] = {72, 2, 65},
};

/* A quarter sine wave. The phase accumulator selects adjacent samples for
   interpolation; no transcendental function runs at audio sample frequency. */
static const int16_t quarter_sine[65] = {
    0, 804, 1608, 2410, 3212, 4011, 4808, 5602, 6393, 7179, 7962, 8739,
    9512, 10278, 11039, 11793, 12539, 13279, 14010, 14732, 15446, 16151, 16846, 17530,
    18204, 18868, 19519, 20159, 20787, 21403, 22005, 22594, 23170, 23731, 24279, 24811,
    25329, 25832, 26319, 26790, 27245, 27683, 28105, 28510, 28898, 29268, 29621, 29956,
    30273, 30571, 30852, 31113, 31356, 31580, 31785, 31971, 32137, 32285, 32412, 32521,
    32609, 32678, 32728, 32757, 32767,
};

typedef struct {
    uint32_t phase, increment;
} oscillator_t;

typedef struct {
    uint32_t left, attack_left;
    float level, rise, decay;
} envelope_t;

typedef struct {
    oscillator_t fundamental, octave, tine;
    envelope_t main_env, octave_env, tine_env;
} bell_t;

typedef struct {
    float low, band, coefficient, ratio, final_coefficient;
} filter_t;

typedef struct {
    oscillator_t sine, triangle;
    uint16_t delay;
} string_t;

typedef struct {
    envelope_t env;
    filter_t filter;
    string_t strings[4];
} felt_t;

typedef struct {
    oscillator_t note;
    envelope_t env;
    filter_t filter;
} bass_t;

typedef struct {
    oscillator_t vibrato;
    uint32_t phase, age, wait, calls_left;
    float start, increment, rising_ratio, falling_ratio;
    envelope_t env;
} bird_t;

enum { ROOM_A = 1091, ROOM_B = 1487 };
struct cozy_music {
    cozy_music_mode_t mode;
    uint32_t score_step, beat_remainder, step_left;
    unsigned next_bell, next_chord;
    bell_t bells[4];
    felt_t felt[2];
    bass_t bass;
    bird_t bird;
    uint32_t random;
    float pink[7];
    oscillator_t breeze_lfo;
    float breeze_low, breeze_band, breeze_f;
    uint8_t breeze_clock;
    /* A small damped room preserves the long tail without a stereo impulse
       buffer or convolution. The lines continue ringing across the score wrap. */
    float room_a[ROOM_A], room_b[ROOM_B], damp_a, damp_b;
    unsigned room_pos_a, room_pos_b;
};

static bool valid_mode(cozy_music_mode_t mode)
{
    return mode == COZY_MUSIC_WONDERLAND || mode == COZY_MUSIC_QUIET_VIEW;
}

static float sine(uint32_t phase)
{
    uint32_t folded = ((phase & 0x40000000U) ? ~phase : phase) & 0x3fffffffU;
    unsigned index = folded >> 24;
    float fraction = (float)((folded >> 12) & 4095U) / 4096.0f;
    float sample = quarter_sine[index] + (quarter_sine[index + 1] - quarter_sine[index]) * fraction;
    return (phase & 0x80000000U) ? sample * (-1.0f / 32767.0f) : sample * (1.0f / 32767.0f);
}

static float triangle(uint32_t phase)
{
    int32_t p = (int32_t)(phase >> 16);
    if (p < 16384) return p * (1.0f / 16384.0f);
    if (p < 49152) return (32768 - p) * (1.0f / 16384.0f);
    return (p - 65536) * (1.0f / 16384.0f);
}

static uint32_t advance(oscillator_t *osc)
{
    uint32_t current = osc->phase;
    osc->phase += osc->increment;
    return current;
}

static uint32_t phase_increment(float frequency)
{
    return (uint32_t)(frequency * (4294967296.0f / RATE));
}

static float frequency(uint8_t midi)
{
    return 440.0f * exp2f(((int)midi - 69) / 12.0f);
}

static envelope_t envelope(float peak, float attack, float end)
{
    uint32_t count = (uint32_t)(end * RATE);
    uint32_t rise = (uint32_t)(attack * RATE);
    return (envelope_t){.left = count, .attack_left = rise, .rise = peak / rise,
        .decay = powf(0.0001f / peak, 1.0f / (count - rise))};
}

static float amplitude(envelope_t *env)
{
    if (!env->left) return 0.0f;
    --env->left;
    if (env->attack_left) {
        --env->attack_left;
        env->level += env->rise;
    } else {
        env->level *= env->decay;
    }
    return env->level;
}

/* A two-pole state-variable lowpass with an exponential cutoff sweep. */
static filter_t lowpass(float initial, float final, float seconds)
{
    float start = 2.0f * sinf(TAU * initial / (2.0f * RATE));
    float stop = 2.0f * sinf(TAU * final / (2.0f * RATE));
    return (filter_t){.coefficient = start, .final_coefficient = stop,
        .ratio = powf(stop / start, 1.0f / (seconds * RATE))};
}

static float filter_sample(filter_t *f, float input)
{
    f->low += f->coefficient * f->band;
    f->band += f->coefficient * (input - f->low - f->band);
    if (f->coefficient > f->final_coefficient) f->coefficient *= f->ratio;
    return f->low;
}

static void start_bell(cozy_music_t *s, const melody_note_t *note)
{
    bool quiet = s->mode == COZY_MUSIC_QUIET_VIEW;
    float freq = frequency(note->pitch);
    float peak = note->velocity * 0.01f * (quiet ? 0.16f : 0.26f);
    float attack = quiet ? 0.028f : 0.008f;
    float release = fmaxf(note->eighths * EIGHTH * 1.35f, 0.9f);
    bell_t *bell = &s->bells[s->next_bell++ % 4];
    *bell = (bell_t){.fundamental.increment = phase_increment(freq),
        .octave.increment = phase_increment(freq * 2.0f), .tine.increment = phase_increment(freq * 3.01f),
        .main_env = envelope(peak, attack, release),
        .octave_env = envelope(peak * (quiet ? 0.12f : 0.28f), attack, release * 0.55f),
        .tine_env = envelope(peak * (quiet ? 0.02f : 0.12f), 0.003f, 0.09f)};
}

static float bell_sample(bell_t *b)
{
    if (!b->main_env.left) return 0;
    float sample = sine(advance(&b->fundamental)) * amplitude(&b->main_env);
    if (b->octave_env.left) sample += triangle(advance(&b->octave)) * amplitude(&b->octave_env);
    if (b->tine_env.left) sample += sine(advance(&b->tine)) * amplitude(&b->tine_env);
    return sample;
}

static void start_chord(cozy_music_t *s, const chord_score_t *chord, float duration)
{
    bool quiet = s->mode == COZY_MUSIC_QUIET_VIEW;
    felt_t *f = &s->felt[s->next_chord++ % 2];
    f->env = envelope(quiet ? 0.15f : 0.17f, 0.06f, duration + 0.35f);
    f->filter = lowpass(quiet ? 680.0f : 1050.0f, quiet ? 360.0f : 520.0f, duration);
    for (unsigned i = 0; i < 4; ++i) {
        float hz = frequency(chord->notes[i]);
        float detune = exp2f(((float)i - 1.5f) * 3.0f / 1200.0f);
        f->strings[i] = (string_t){.sine.increment = phase_increment(hz),
            .triangle.increment = phase_increment(hz * detune), .delay = (uint16_t)(i * 192)};
    }
}

static float chord_sample(felt_t *f)
{
    if (!f->env.left) return 0;
    float sum = 0;
    for (unsigned i = 0; i < 4; ++i) {
        string_t *string = &f->strings[i];
        if (string->delay) --string->delay;
        else sum += sine(advance(&string->sine)) + triangle(advance(&string->triangle));
    }
    return filter_sample(&f->filter, sum * 0.28f) * amplitude(&f->env);
}

static void start_bass(bass_t *b, uint8_t midi, float duration)
{
    b->note = (oscillator_t){.increment = phase_increment(frequency(midi))};
    b->env = envelope(0.24f, 0.025f, duration);
    b->filter = lowpass(320.0f, 140.0f, duration);
}

static float bass_sample(bass_t *b)
{
    if (!b->env.left) return 0;
    uint32_t phase = advance(&b->note);
    float sample = sine(phase) + 0.25f * triangle(phase);
    return filter_sample(&b->filter, sample) * amplitude(&b->env);
}

static void start_bird(bird_t *bird, unsigned step)
{
    /* Use the Studio's deterministic export seed for a repeatable phrase. */
    unsigned seed = (step * 17) % 100;
    *bird = (bird_t){.wait = (uint32_t)(0.08f * RATE), .calls_left = seed > 65 ? 3U : 2U,
        .start = 2600.0f + 9.0f * seed, .vibrato.increment = phase_increment(42.0f),
        .rising_ratio = powf(1.28f, 1.0f / (0.075f * 0.45f * RATE)),
        .falling_ratio = powf(0.92f / 1.28f, 1.0f / (0.075f * 0.55f * RATE))};
}

static float bird_sample(bird_t *b)
{
    if (b->wait) { --b->wait; return 0; }
    if (!b->env.left) {
        if (!b->calls_left) return 0;
        --b->calls_left;
        b->phase = b->vibrato.phase = b->age = 0;
        b->increment = (float)phase_increment(b->start);
        b->start += 240.0f;
        b->env = envelope(0.045f, 0.012f, 0.075f);
    }
    float value = sine(b->phase) * amplitude(&b->env);
    b->phase += (uint32_t)(b->increment + phase_increment(180.0f) * sine(advance(&b->vibrato)));
    b->increment *= b->age++ < 540 ? b->rising_ratio : b->falling_ratio;
    if (!b->env.left) b->wait = (uint32_t)(0.035f * RATE);
    return value;
}

static float breeze_sample(cozy_music_t *s)
{
    uint32_t x = s->random;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    s->random = x;
    float white = (float)(x >> 8) * (2.0f / 16777216.0f) - 1.0f;
    float *p = s->pink;
    p[0] = 0.99886f * p[0] + white * 0.0555179f;
    p[1] = 0.99332f * p[1] + white * 0.0750759f;
    p[2] = 0.96900f * p[2] + white * 0.1538520f;
    p[3] = 0.86650f * p[3] + white * 0.3104856f;
    p[4] = 0.55000f * p[4] + white * 0.5329522f;
    p[5] = -0.76160f * p[5] - white * 0.0168980f;
    float pink = (p[0]+p[1]+p[2]+p[3]+p[4]+p[5]+p[6]+white*0.5362f) * 0.025f;
    p[6] = white * 0.115926f;
    /* At these cutoffs, 2*pi*f/rate closely approximates the SVF coefficient. */
    if (s->breeze_clock++ % 64 == 0) {
        s->breeze_f = (TAU / RATE) * (420.0f + 160.0f * sine(s->breeze_lfo.phase));
    }
    s->breeze_lfo.phase += s->breeze_lfo.increment;
    s->breeze_low += s->breeze_f * s->breeze_band;
    s->breeze_band += s->breeze_f * (pink - s->breeze_low - s->breeze_band * (1.0f / 0.75f));
    return s->breeze_band * 0.22f;
}

static void schedule(cozy_music_t *s)
{
    unsigned step = s->score_step;
    const chord_score_t *chord = &chords[step / STEPS_PER_BAR];
    switch (step % STEPS_PER_BAR) {
    case 0:
        start_chord(s, chord, EIGHTH * 5.2f);
        start_bass(&s->bass, chord->root, EIGHTH * 3.8f);
        break;
    case 4:
        if (s->mode == COZY_MUSIC_WONDERLAND) start_bass(&s->bass, chord->fifth, EIGHTH * 3.5f);
        break;
    case 5:
        if (s->mode == COZY_MUSIC_WONDERLAND) start_chord(s, chord, EIGHTH * 3.0f);
        break;
    }
    if (melody[step].pitch) start_bell(s, &melody[step]);
    if (s->mode == COZY_MUSIC_WONDERLAND && step % 32 == 14) start_bird(&s->bird, step);
    s->score_step = (step + 1) % SCORE_STEPS;
    /* Carry fractional sample time over every step and every complete loop. */
    s->beat_remainder += COZY_MUSIC_SAMPLE_RATE * 30U;
    s->step_left = s->beat_remainder / TEMPO;
    s->beat_remainder %= TEMPO;
}

static float room_sample(cozy_music_t *s, float dry)
{
    float a = s->room_a[s->room_pos_a], b = s->room_b[s->room_pos_b];
    s->damp_a += 0.43f * (a - s->damp_a);
    s->damp_b += 0.37f * (b - s->damp_b);
    s->room_a[s->room_pos_a] = dry + 0.39f * (s->damp_a + s->damp_b);
    s->room_b[s->room_pos_b] = dry + 0.39f * (s->damp_b - s->damp_a);
    if (++s->room_pos_a == ROOM_A) s->room_pos_a = 0;
    if (++s->room_pos_b == ROOM_B) s->room_pos_b = 0;
    return (a + b) * 0.115f;
}

void cozy_music_render(cozy_music_t *s, int16_t *pcm, size_t frames)
{
    if (!s || !pcm) return;
    for (size_t i = 0; i < frames; ++i) {
        if (!s->step_left) schedule(s);
        --s->step_left;
        float lead = 0;
        for (unsigned voice = 0; voice < 4; ++voice) lead += bell_sample(&s->bells[voice]);
        float harmony = bass_sample(&s->bass) + chord_sample(&s->felt[0]) + chord_sample(&s->felt[1]);
        float nature = breeze_sample(s) + bird_sample(&s->bird);
        float dry = 0.80f * lead + 0.75f * harmony + 0.65f * nature;
        float level = 0.90f * (dry + room_sample(s, dry));
        if (level > 1.0f) level = 1.0f;
        if (level < -1.0f) level = -1.0f;
        pcm[i] = (int16_t)(level * 32767.0f);
    }
}

cozy_music_t *cozy_music_create(cozy_music_mode_t mode)
{
    if (!valid_mode(mode)) return NULL;
    cozy_music_t *s = calloc(1, sizeof(*s));
    if (s) {
        s->mode = mode;
        s->random = 0x6c756d6fU;
        s->breeze_lfo.increment = phase_increment(0.14f);
    }
    return s;
}

void cozy_music_destroy(cozy_music_t *s)
{
    free(s);
}

void cozy_music_set_mode(cozy_music_t *s, cozy_music_mode_t mode)
{
    if (s && valid_mode(mode)) s->mode = mode;
}
