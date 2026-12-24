// GreasyCratez Handz: the twenty-five instruments. SPDX-License-Identifier: MIT. Copyright (c) 2026 GreasyCratez
//
// Every instrument is a list of vibrations (modes) and four strokes. A stroke says how the hand meets it: where (r), how long
// it stays (contact time), how much of each family of modes it wakes, how long they then ring, what it does to what was still
// ringing, and the noise of skin, nails or wires. Shaken and scraped things also have a bag of beads (hz_drums.h).
// Numbers: published acoustics where there are any (tabla, udu, membrane modes, shaker constants from the idea of
// collision statistics), otherwise our own estimates. docs/DESIGN.md says which is which.
#pragma once
#include "hz_dsp.h"

namespace hz {

constexpr int NMODE = 16, NCRACK = 8, NINST = 25, NGROUP = 7;
enum Stroke4 { LOW = 0, OPEN, SLAP, GHOST };
enum InstId { iQuinto, iConga, iTumba, iBongoHi, iBongoLo, iDjembe, iDunun, iTablaHi, iTablaLo, iCajon, iUdu, iFrame, iPandeiro,
              iDarbuka, iTalking, iShaker, iMaracas, iCabasa, iTambourine, iSleigh, iClaves, iCowbell, iGuiro, iTriangle, iHands };
// mode families: 0 the lowest head mode, 1..4 higher head modes (on a tabla: harmonics 1..5 are families 0..4), 5 the air, 6 shell or clay
enum Family { F0 = 0, F1, F2, F3, F4, AIR, SHELL };

struct Mode {
    float ratio = 1, amp = 0, t60 = 0.3f;
    int8_t shape = -1;                            // row of the Bessel table, -1 = not a membrane mode
    int8_t family = F0;
    bool follow = false;                          // does pressing bend it?
};
struct Stroke {
    float r = 0.8f;                               // where on the head (0 middle .. 1 rim)
    float tc = 4;                                 // contact time, ms
    float ring = 1;                               // how long it rings, of the instrument's own decay
    float damp = 0.9f;                            // what the hand leaves of what was ringing
    float g[NGROUP] = {1, 1, 1, 1, 1, 1, 0};
    float k0 = 1;                                 // the lowest family dies this much faster (na on the tabla)
    float noise = 0.1f, nHz = 1500, nQ = 1, nMs = 8;
    float level = 1;
    float semi = 0, glide = 0;                    // pitch offset; extra semitones the hand slides up to over 120 ms
    float tension = 12;                           // cents of pitch dip after a hard blow
    float bags = 0;                               // beads / jingles: how much
    float rise = 8;                               // ms for the shake to arrive
    float bagRing = 1;                            // how long the beads keep on
    float bagPitch = 1;                           // back strokes sit darker
    float sustain = 0;                            // seconds of continuing excitation (thumb roll, long scrape)
    float teeth = 0;                              // guiro: teeth a second
    int claps = 0;                                // hands: how many people
    float spread = 0;                             // ms over which they arrive
    float crack = 0;                              // how hard the upper register is hit (see Crack)
    bool tuned = false;                           // open tone: the head modes sound at the levels of openLevel, the drum's tuning
};
// the upper register of a struck skin: eight short, fast-dying resonances from about 1 to 5 kHz, woken by the stroke itself and
// by a few milliseconds of hand noise (which therefore has the same resonances)
struct Crack { float hz = 0, amp = 0, t60 = 0.05f; };
struct Res { float hz = 0, r = 0, g = 0; };
struct Bag { int n = 0; float sys = 0.998f, snd = 0.95f, gain = 1, jitter = 0; Res res[5]; bool scrape = false; };

struct Instrument {
    const char* name;
    float f0 = 200;
    float press = 2;                              // semitones at full pressure
    float pressRing = 0.6f;                       // ring left at full pressure
    int nMode = 0;
    Mode m[NMODE];
    Stroke s[4];
    Bag bag;
    bool membrane = false;
    float body = 1;                               // how much the Body knob moves the air and shell
    int nCrack = 0;
    Crack crack[NCRACK];
    bool stands = false;                          // it stands on the table, so the table hears it
};

// ---- Bessel shapes: |J_m(z r)| along the head, normalised to each mode's own maximum ---------------------------------
constexpr int NSHAPE = 10, NR = 33;
struct Shapes {
    float v[NSHAPE][NR];
    int order[NSHAPE];
    Shapes() {
        static const int m[NSHAPE] = {0, 1, 2, 0, 3, 1, 4, 2, 0, 5};
        static const double z[NSHAPE] = {2.4048, 3.8317, 5.1356, 5.5201, 6.3802, 7.0156, 7.5883, 8.4172, 8.6537, 8.7715};
        for (int k = 0; k < NSHAPE; k++) {
            order[k] = m[k];
            double top = 1e-9, raw[NR];
            for (int i = 0; i < NR; i++) {
                const double x = z[k] * i / (NR - 1.0);
                double term = 1, sum = 0;
                for (int j = 1; j <= m[k]; j++) term *= 0.5 * x / j;
                for (int q = 0; q < 30; q++) { sum += term; term *= -(0.25 * x * x) / ((q + 1.0) * (q + 1.0 + m[k])); }
                raw[i] = sum;
                top = std::max(top, std::fabs(sum));
            }
            for (int i = 0; i < NR; i++) v[k][i] = float(raw[i] / top);
        }
    }
    float at(int k, float r) const {
        const float f = clampf(r, 0.0f, 1.0f) * (NR - 1);
        const int i = std::min(NR - 2, int(f));
        return lerp(v[k][i], v[k][i + 1], f - float(i));
    }
};

// ---- building the instruments ---------------------------------------------------------------------------------------
inline void addMode(Instrument& in, float ratio, float amp, float t60, int family, bool follow, int shape = -1) {
    if (in.nMode < NMODE) in.m[in.nMode++] = {ratio, amp, t60, int8_t(shape), int8_t(family), follow};
}
// ten head modes with air-loaded ratios of this drum, plus its air
inline void head(Instrument& in, const float (&ratio)[10], float T, float airHz, float airT, float airAmp) {
    static const float amp[10] = {1, .9f, .7f, .55f, .5f, .45f, .32f, .3f, .25f, .22f};
    static const float ring[10] = {1, .85f, .66f, .45f, .55f, .40f, .38f, .30f, .26f, .28f};
    static const int fam[10] = {F0, F1, F2, F2, F3, F3, F4, F4, F4, F4};
    in.membrane = true;
    for (int i = 0; i < 10; i++) addMode(in, ratio[i], amp[i], T * ring[i], fam[i], true, i);
    if (airHz > 0) addMode(in, airHz / in.f0, airAmp, airT, AIR, false);
}
inline Stroke mk(float r, float tc, float ring, float damp, std::initializer_list<float> g, float noise, float nHz, float nMs, float level) {
    Stroke s;
    s.r = r; s.tc = tc; s.ring = ring; s.damp = damp; s.noise = noise; s.nHz = nHz; s.nMs = nMs; s.level = level;
    int i = 0;
    for (float x : g) if (i < NGROUP) s.g[i++] = x;
    while (i < NGROUP) s.g[i++] = 0;
    return s;
}
// the four strokes of a hand on a skin: bass with the flat hand, open tone at the edge, slap, muted heel
inline void skinStrokes(Instrument& in, float bassAir) {
    in.s[LOW]   = mk(0.20f, 3.5f, 0.65f, 0.55f, {1.00f, 0.55f, 0.35f, 0.14f, 0.08f, bassAir, 0.0f}, 0.14f, 600, 9, 1.0f);  in.s[LOW].crack = 0.05f;
    in.s[OPEN]  = mk(0.82f, 1.6f, 1.00f, 0.80f, {1.00f, 1.00f, 1.00f, 1.00f, 1.00f, 0.08f, 0.0f}, 0.05f, 1600, 5, 1.0f);  in.s[OPEN].crack = 0.28f; in.s[OPEN].tuned = true;
    in.s[SLAP]  = mk(0.62f, 1.1f, 0.36f, 0.25f, {0.08f, 0.09f, 0.36f, 0.78f, 1.00f, 0.00f, 0.0f}, 0.12f, 2700, 7, 1.1f);  in.s[SLAP].crack = 1.1f;
    in.s[GHOST] = mk(0.34f, 3.0f, 0.17f, 0.12f, {0.55f, 0.45f, 0.35f, 0.18f, 0.12f, 0.10f, 0.0f}, 0.40f, 900, 24, 0.34f);
}
inline Instrument makeInstrument(int id) {
    static const float conga[10]  = {1, 1.62f, 2.19f, 2.39f, 2.73f, 3.04f, 3.27f, 3.63f, 3.86f, 4.13f};
    static const float bongo[10]  = {1, 1.56f, 2.09f, 2.29f, 2.60f, 2.89f, 3.12f, 3.47f, 3.62f, 3.90f};
    static const float djembe[10] = {1, 1.68f, 2.30f, 2.56f, 2.92f, 3.30f, 3.55f, 3.95f, 4.30f, 4.55f};
    static const float ideal[10]  = {1, 1.593f, 2.136f, 2.295f, 2.653f, 2.917f, 3.156f, 3.500f, 3.598f, 3.648f};
    Instrument in;
    in.name = "";
    switch (id) {
        case iQuinto: case iConga: case iTumba: {
            static const char* n[3] = {"Quinto", "Conga", "Tumba"};
            static const float f[3] = {312, 242, 188}, air[3] = {86, 72, 62}, T[3] = {0.46f, 0.55f, 0.66f};
            const int k = id - iQuinto;
            in.name = n[k]; in.f0 = f[k]; in.press = 3; in.pressRing = 0.6f;
            head(in, conga, T[k], air[k], 0.30f, 1.0f);
            addMode(in, 3.9f, 0.35f, 0.07f, SHELL, false); addMode(in, 6.1f, 0.25f, 0.05f, SHELL, false);
            skinStrokes(in, 0.40f);
            in.s[SLAP].g[SHELL] = 0.25f;
            in.s[SLAP].crack = k == 0 ? 1.05f : k == 1 ? 1.45f : 1.65f;
        } break;
        case iBongoHi: case iBongoLo: {
            in.name = id == iBongoHi ? "Bongo High" : "Bongo Low";
            in.f0 = id == iBongoHi ? 505.0f : 338.0f; in.press = 3;
            head(in, bongo, id == iBongoHi ? 0.26f : 0.34f, 0, 0, 0);
            addMode(in, 3.4f, 0.4f, 0.05f, SHELL, false); addMode(in, 5.2f, 0.3f, 0.04f, SHELL, false);
            skinStrokes(in, 0);
            in.s[LOW] = mk(0.20f, 3.0f, 0.35f, 0.40f, {1.0f, 0.30f, 0.20f, 0.08f, 0.04f, 0, 0}, 0.08f, 900, 6, 1.0f);      // heel of the palm, staying: muted, the drum's own note
            in.s[OPEN].tc = 1.0f; in.s[OPEN].crack = 0.20f;
            in.s[LOW].noise = 0.90f; in.s[SLAP].crack = 0.72f; in.s[SLAP].g[F1] = 0.34f;
            if (id == iBongoLo) { in.s[SLAP].g[F0] = 0.01f; in.s[SLAP].g[F1] = 0.10f; in.s[SLAP].crack = 0.85f; }
            in.s[LOW].ring = 0.55f; in.s[GHOST].ring = 0.28f; in.s[GHOST].nMs = 50;
            in.s[SLAP].tc = 0.9f; in.s[SLAP].ring = 0.30f; in.s[SLAP].g[SHELL] = 0.6f; in.s[SLAP].nHz = 3400;
            in.s[GHOST].tc = 2.5f; in.s[GHOST].nHz = 1500;
        } break;
        case iDjembe: {
            in.name = "Djembe"; in.f0 = 236; in.press = 3;
            head(in, djembe, 0.46f, 72, 0.44f, 1.2f);
            addMode(in, 3.8f, 0.4f, 0.10f, F4, true); addMode(in, 4.95f, 0.3f, 0.09f, F4, true);
            skinStrokes(in, 0.65f);
            in.s[OPEN] = mk(0.86f, 1.6f, 0.85f, 0.75f, {0.22f, 1.20f, 1.10f, 0.80f, 0.40f, 0.05f, 0}, 0.08f, 1500, 5, 1.0f);    in.s[OPEN].crack = 0.10f;
            in.s[SLAP] = mk(0.72f, 1.0f, 0.38f, 0.22f, {0.02f, 0.08f, 0.30f, 0.85f, 1.20f, 0, 0}, 0.14f, 2400, 8, 1.15f);  in.s[SLAP].crack = 1.45f;
            in.s[LOW].noise = 1.10f; in.s[LOW].nHz = 800; in.s[GHOST].noise = 1.10f; in.s[GHOST].nMs = 34;
            in.s[LOW].g[F1] = 0.9f; in.s[LOW].g[F2] = 0.6f;
        } break;
        case iDunun: {
            in.name = "Dunun"; in.f0 = 82; in.press = 4;
            head(in, ideal, 0.95f, 52, 0.55f, 0.8f);
            addMode(in, 8.6f, 0.5f, 0.08f, SHELL, false); addMode(in, 15.8f, 0.4f, 0.05f, SHELL, false);
            in.s[LOW]   = mk(0.20f, 7.0f, 1.00f, 0.55f, {1.00f, 0.60f, 0.45f, 0.25f, 0.15f, 0.80f, 0.15f}, 0.55f, 900, 9, 1.0f);
            in.s[OPEN]  = mk(0.60f, 3.5f, 0.75f, 0.70f, {0.55f, 1.00f, 0.90f, 0.70f, 0.45f, 0.15f, 0.25f}, 0.55f, 1100, 9, 0.95f);
            in.s[SLAP]  = mk(0.99f, 0.7f, 0.18f, 0.55f, {0.08f, 0.15f, 0.25f, 0.30f, 0.30f, 0.00f, 1.6f}, 0.35f, 2400, 5, 0.9f);
            in.s[GHOST] = mk(0.25f, 6.0f, 0.10f, 0.10f, {0.80f, 0.35f, 0.25f, 0.12f, 0.05f, 0.20f, 0}, 0.80f, 900, 12, 0.45f);
        } break;
        case iTablaHi: {
            in.name = "Tabla High"; in.f0 = 291; in.press = 2; in.pressRing = 0.7f;
            static const float r[10] = {1.000f, 2.000f, 2.0036f, 3.000f, 3.0034f, 4.000f, 4.0040f, 5.000f, 5.0044f, 5.030f};
            static const int fam[10] = {F0, F1, F1, F2, F2, F3, F3, F4, F4, F4};
            static const float a[10] = {1, .6f, .5f, .6f, .5f, .6f, .5f, .45f, .4f, .3f};
            static const float t[10] = {1.6f, 1.45f, 1.35f, 1.25f, 1.15f, 1.0f, .9f, .75f, .7f, .55f};
            for (int i = 0; i < 10; i++) addMode(in, r[i], a[i], t[i], fam[i], true);
            addMode(in, 7.1f, 0.3f, 0.05f, SHELL, false); addMode(in, 9.7f, 0.25f, 0.04f, SHELL, false);
            // tun: the first finger lets go at once and only the radial mode sings on
            in.s[LOW]   = mk(0.45f, 1.8f, 1.00f, 0.60f, {1.00f, 0.30f, 0.20f, 0.13f, 0.08f, 0, 0.10f}, 0.06f, 2200, 4, 1.0f);
            // na: on the rim, the ring finger takes the fundamental away
            in.s[OPEN]  = mk(0.92f, 0.9f, 0.40f, 0.35f, {0.16f, 0.70f, 1.00f, 0.42f, 0.34f, 0, 0.35f}, 0.16f, 3400, 4, 1.0f);
            in.s[OPEN].k0 = 0.22f;
            in.s[SLAP]  = mk(0.75f, 1.3f, 0.55f, 0.45f, {0.50f, 1.00f, 0.40f, 0.20f, 0.13f, 0, 0.12f}, 0.08f, 2600, 4, 0.9f);        // tin
            in.s[GHOST] = mk(0.05f, 2.6f, 0.035f, 0.06f, {0.90f, 0.05f, 0.60f, 0.05f, 0.20f, 0, 0.10f}, 3.60f, 1800, 45, 0.55f);     // te
            for (Stroke& s : in.s) s.tension = 4;
        } break;
        case iTablaLo: {
            in.name = "Tabla Low"; in.f0 = 82; in.press = 7; in.pressRing = 0.7f;
            static const float r[10] = {1, 1.76f, 1.85f, 2.81f, 2.85f, 3.24f, 3.81f, 3.89f, 4.30f, 4.37f};
            static const int fam[10] = {F0, F1, F1, F2, F2, F3, F3, F3, F4, F4};
            static const float a[10] = {1, .8f, .7f, .55f, .5f, .4f, .35f, .3f, .25f, .22f};
            static const float t[10] = {1.45f, 1.15f, 1.05f, .85f, .75f, .60f, .48f, .42f, .34f, .30f};
            for (int i = 0; i < 10; i++) addMode(in, r[i], a[i], t[i], fam[i], true);
            addMode(in, 9.5f, 0.3f, 0.05f, SHELL, false);
            in.s[LOW]   = mk(0.55f, 3.0f, 1.00f, 0.55f, {1.00f, 0.55f, 0.30f, 0.20f, 0.12f, 0, 0}, 0.08f, 900, 7, 1.0f);     // ge, open
            in.s[OPEN]  = mk(0.55f, 2.6f, 0.80f, 0.55f, {0.80f, 0.80f, 0.55f, 0.35f, 0.20f, 0, 0}, 0.09f, 1100, 7, 1.0f);    // ge, pressed: rises
            in.s[OPEN].semi = 2.0f; in.s[OPEN].glide = 3.0f;
            in.s[SLAP]  = mk(0.60f, 1.6f, 0.055f, 0.05f, {0.35f, 0.40f, 0.45f, 0.40f, 0.35f, 0, 0.5f}, 1.10f, 620, 42, 0.8f);   // ka
            in.s[GHOST] = mk(0.20f, 11.0f, 0.22f, 0.25f, {1.00f, 0.20f, 0.06f, 0, 0, 0, 0}, 0.25f, 300, 14, 0.45f);          // heel
            in.s[GHOST].semi = 3.5f;
        } break;
        case iCajon: {
            in.name = "Cajon"; in.f0 = 88; in.press = 2; in.pressRing = 0.6f;
            addMode(in, 1.0f, 1.0f, 0.30f, AIR, false);
            static const float r[12] = {1.49f, 2.24f, 2.97f, 3.89f, 5.2f, 6.7f, 8.4f, 11.2f, 14.9f, 21.0f, 27.5f, 35.0f};
            static const int fam[12] = {F0, F1, F1, F2, F2, F3, F3, F3, F4, F4, F4, F4};
            for (int i = 0; i < 12; i++) addMode(in, r[i], 0.9f / (1 + 0.12f * i), 0.22f / (1 + 0.22f * i), fam[i], true);
            in.s[LOW]   = mk(0.2f, 8.0f, 1.0f, 0.5f, {1.00f, 0.25f, 0.12f, 0.06f, 0.02f, 1.6f, 0}, 0.10f, 600, 8, 1.0f);
            in.s[OPEN]  = mk(0.8f, 2.4f, 1.0f, 0.6f, {0.35f, 1.10f, 1.00f, 0.55f, 0.20f, 0.15f, 0}, 0.14f, 1800, 8, 0.95f);
            in.s[SLAP]  = mk(0.9f, 0.8f, 0.6f, 0.3f, {0.25f, 0.40f, 0.70f, 1.20f, 1.30f, 0.0f, 0}, 0.90f, 4600, 55, 1.1f);      // the wires rattle
            in.s[GHOST] = mk(0.6f, 2.2f, 0.25f, 0.2f, {0.20f, 0.30f, 0.70f, 0.80f, 0.40f, 0.05f, 0}, 0.30f, 3200, 22, 0.35f);
        } break;
        case iUdu: {
            in.name = "Udu"; in.f0 = 73; in.press = 10.9f; in.pressRing = 0.85f;
            addMode(in, 1.0f, 1.0f, 0.55f, F0, true);                      // the hole under the palm: it slides
            addMode(in, 113.0f / 73, 0.9f, 0.42f, F1, false);
            addMode(in, 137.0f / 73, 0.6f, 0.36f, F1, false);
            static const float hz[9] = {556, 1108, 1644, 970, 1898, 1378, 1470, 2410, 3150};
            static const float a[9] = {.8f, .45f, .25f, .5f, .2f, .3f, .28f, .16f, .10f};
            static const float t[9] = {.42f, .30f, .22f, .34f, .20f, .25f, .24f, .12f, .09f};
            for (int i = 0; i < 9; i++) addMode(in, hz[i] / 73, a[i], t[i], SHELL, false);
            in.s[LOW]   = mk(0.3f, 9.0f, 1.0f, 0.55f, {1.00f, 0.10f, 0, 0, 0, 0, 0.35f}, 1.80f, 900, 12, 1.0f);
            in.s[OPEN]  = mk(0.5f, 5.0f, 0.9f, 0.60f, {0.15f, 1.00f, 0, 0, 0, 0, 0.45f}, 1.80f, 1000, 12, 1.0f);
            in.s[OPEN].glide = 0.6f;
            in.s[SLAP]  = mk(0.9f, 0.7f, 1.0f, 0.70f, {0.05f, 0.10f, 0, 0, 0, 0, 1.00f}, 0.20f, 3000, 4, 0.95f);
            in.s[GHOST] = mk(0.6f, 2.0f, 0.45f, 0.20f, {0.10f, 0.20f, 0, 0, 0, 0, 0.55f}, 0.50f, 1800, 58, 0.4f);
        } break;
        case iFrame: {
            in.name = "Frame Drum"; in.f0 = 98; in.press = 4;
            head(in, ideal, 0.75f, 0, 0, 0);
            addMode(in, 11.5f, 0.3f, 0.09f, SHELL, false); addMode(in, 19.0f, 0.25f, 0.06f, SHELL, false);
            skinStrokes(in, 0);
            in.s[LOW]   = mk(0.30f, 6.0f, 1.00f, 0.50f, {1.00f, 0.60f, 0.35f, 0.15f, 0.08f, 0, 0}, 0.60f, 900, 10, 1.0f);       // doum
            in.s[OPEN]  = mk(0.93f, 1.4f, 0.35f, 0.55f, {0.12f, 0.70f, 1.00f, 0.90f, 0.55f, 0, 0.5f}, 0.14f, 2600, 5, 0.95f);   in.s[OPEN].crack = 0.45f;   // tak
            in.s[SLAP]  = mk(0.55f, 1.0f, 0.22f, 0.20f, {0.01f, 0.02f, 0.05f, 0.14f, 0.22f, 0, 0.1f}, 0.14f, 2400, 8, 1.1f);  in.s[SLAP].crack = 1.9f;
            in.s[GHOST] = mk(0.86f, 2.0f, 0.12f, 0.35f, {0.10f, 0.40f, 0.60f, 0.50f, 0.30f, 0, 0.2f}, 0.60f, 3000, 24, 0.33f);
        } break;
        case iPandeiro: {
            in.name = "Pandeiro"; in.f0 = 176; in.press = 4;
            head(in, ideal, 0.36f, 0, 0, 0);
            addMode(in, 6.8f, 0.3f, 0.06f, SHELL, false);
            skinStrokes(in, 0);
            in.s[LOW]   = mk(0.25f, 6.0f, 0.55f, 0.40f, {1.00f, 0.20f, 0.10f, 0.04f, 0.02f, 0, 0}, 0.10f, 600, 8, 1.0f);   // thumb, muted
            in.s[OPEN]  = mk(0.78f, 3.0f, 1.00f, 0.80f, {1.00f, 0.90f, 0.55f, 0.30f, 0.15f, 0, 0}, 0.06f, 1200, 5, 1.0f);
            in.s[SLAP]  = mk(0.55f, 0.9f, 0.22f, 0.20f, {0.20f, 0.30f, 0.60f, 1.00f, 1.10f, 0, 0.2f}, 0.20f, 2500, 8, 1.05f);  in.s[SLAP].crack = 0.7f;
            in.s[GHOST] = mk(0.90f, 2.0f, 0.14f, 0.50f, {0.15f, 0.30f, 0.40f, 0.30f, 0.20f, 0, 0.1f}, 0.15f, 2000, 5, 0.45f);
            in.s[LOW].bags = 0.35f; in.s[OPEN].bags = 0.55f; in.s[SLAP].bags = 0.9f; in.s[GHOST].bags = 0.75f;
            for (Stroke& s : in.s) { s.rise = 3; s.bagRing = 0.5f; }
            in.bag.n = 20; in.bag.sys = 0.997f; in.bag.snd = 0.95f; in.bag.gain = 1.0f; in.bag.jitter = 0.05f;
            in.bag.res[0] = {4000, 0.985f, 0.8f}; in.bag.res[1] = {6500, 0.985f, 0.7f}; in.bag.res[2] = {2300, 0.96f, 0.2f};
        } break;
        case iDarbuka: {
            in.name = "Darbuka"; in.f0 = 224; in.press = 5;
            head(in, ideal, 0.42f, 106, 0.40f, 1.1f);
            addMode(in, 5.4f, 0.55f, 0.20f, F4, true); addMode(in, 8.3f, 0.45f, 0.14f, F4, true); addMode(in, 11.9f, 0.3f, 0.10f, SHELL, false);
            in.s[LOW]   = mk(0.28f, 5.5f, 0.85f, 0.45f, {0.55f, 0.90f, 0.65f, 0.35f, 0.15f, 2.0f, 0}, 2.60f, 900, 9, 1.0f);    // doum
            in.s[OPEN]  = mk(0.94f, 0.8f, 0.85f, 0.55f, {0.06f, 0.60f, 1.10f, 1.10f, 1.00f, 0.02f, 0.4f}, 0.12f, 3600, 4, 1.0f);  in.s[OPEN].crack = 0.6f;   // tek
            in.s[SLAP]  = mk(0.60f, 1.0f, 0.20f, 0.18f, {0.005f, 0.01f, 0.08f, 1.30f, 1.25f, 0, 0.2f}, 0.15f, 2600, 8, 1.1f);  in.s[SLAP].crack = 1.95f;    // pa
            in.s[GHOST] = mk(0.96f, 0.8f, 0.14f, 0.45f, {0.04f, 0.30f, 0.60f, 0.80f, 0.80f, 0, 0.3f}, 0.90f, 3200, 62, 0.4f);     // ka
        } break;
        case iTalking: {
            in.name = "Talking Drum"; in.f0 = 134; in.press = 12; in.pressRing = 0.75f;
            head(in, conga, 0.55f, 92, 0.25f, 0.6f);
            skinStrokes(in, 0.8f);
            in.s[OPEN].tc = 1.8f; in.s[OPEN].glide = 0.4f; in.s[OPEN].r = 0.7f;
            in.s[OPEN].nHz = 2000;
            in.s[LOW].tc = 2.5f; in.s[LOW].g[F0] = 1.0f;
            in.s[LOW].noise = 0.55f; in.s[LOW].nHz = 900; in.s[OPEN].noise = 0.45f; in.s[GHOST].noise = 0.8f;
            for (int k = F2; k <= F4; k++) { in.s[LOW].g[k] *= 1.8f; in.s[OPEN].g[k] *= 1.6f; }
            for (Stroke& s : in.s) s.tension = 30;
        } break;
        case iShaker: case iMaracas: case iCabasa: case iSleigh: {
            static const char* n[4] = {"Shaker", "Maracas", "Cabasa", "Sleigh Bells"};
            const int k = id == iShaker ? 0 : id == iMaracas ? 1 : id == iCabasa ? 2 : 3;
            in.name = n[k]; in.f0 = 1000; in.press = 2; in.pressRing = 0.6f;
            if (k == 0) { in.bag = {180, 0.9972f, 0.962f, 1.0f, 0.02f, {{4300, 0.82f, 1.0f}, {7200, 0.78f, 0.8f}, {2400, 0.75f, 0.25f}}, false}; }
            if (k == 1) { in.bag = {25, 0.999f, 0.95f, 1.2f, 0.01f, {{3200, 0.96f, 1.0f}, {6100, 0.93f, 0.25f}}, false}; }
            if (k == 2) { in.bag = {512, 0.997f, 0.96f, 1.0f, 0.0f, {{3000, 0.70f, 1.0f}, {8200, 0.80f, 0.6f}}, false}; }
            if (k == 3) { in.bag = {32, 0.9994f, 0.97f, 1.0f, 0.03f, {{2500, 0.99f, 0.6f}, {5300, 0.99f, 1.0f}, {6500, 0.99f, 0.8f}, {8300, 0.99f, 0.7f}, {9800, 0.99f, 0.5f}}, false}; }
            for (int i = 0; i < 4; i++) { in.s[i] = mk(0, 2, 1, 0.9f, {}, 0, 1000, 1, 1); in.s[i].bags = 1; }
            in.s[LOW].rise = 24; in.s[LOW].bags = 0.65f; in.s[LOW].bagPitch = 0.82f; in.s[LOW].bagRing = 1.25f;      // the pull back
            in.s[OPEN].rise = 16;                                                                                     // the push
            in.s[SLAP].rise = 2; in.s[SLAP].bags = 1.5f; in.s[SLAP].bagPitch = 1.28f; in.s[SLAP].bagRing = 0.55f;      // the accent: thrown against the far wall
            in.s[SLAP].noise = 1.3f; in.s[SLAP].nHz = k == 3 ? 3800.0f : 1500.0f; in.s[SLAP].nMs = 16; in.s[SLAP].nQ = 2.2f;
            in.s[GHOST].rise = 4; in.s[GHOST].bags = 0.5f; in.s[GHOST].bagRing = 0.35f; in.s[GHOST].bagPitch = 1.12f;  // short
        } break;
        case iTambourine: {
            in.name = "Tambourine"; in.f0 = 200; in.press = 2; in.membrane = false;
            static const float r[6] = {1, 1.59f, 2.14f, 2.65f, 3.5f, 6.2f};
            for (int i = 0; i < 6; i++) addMode(in, r[i], 0.9f / (1 + 0.3f * i), 0.22f / (1 + 0.3f * i), i < 4 ? i : F4, true);
            in.bag = {32, 0.9985f, 0.95f, 1.0f, 0.05f, {{2300, 0.96f, 0.15f}, {5600, 0.99f, 0.8f}, {8100, 0.99f, 1.0f}}, false};
            in.s[LOW]   = mk(0.4f, 6, 1.0f, 0.5f, {1.0f, 0.4f, 0.2f, 0.1f, 0.05f, 0, 0}, 0.12f, 500, 9, 1.0f);
            in.s[LOW].bags = 0.25f; in.s[LOW].bagRing = 0.55f; in.s[LOW].rise = 6; in.s[LOW].bagPitch = 0.94f;
            in.s[OPEN]  = mk(0.8f, 3, 1.0f, 0.9f, {0.05f, 0.05f, 0.05f, 0.05f, 0, 0, 0}, 0.0f, 1500, 4, 1.0f);
            in.s[OPEN].bags = 1.0f; in.s[OPEN].rise = 14;                                                             // one shake
            in.s[SLAP]  = mk(0.6f, 1.2f, 0.5f, 0.3f, {0.6f, 0.6f, 0.6f, 0.6f, 0.6f, 0, 0}, 0.6f, 2400, 10, 1.1f);
            in.s[SLAP].bags = 1.4f; in.s[SLAP].rise = 2; in.s[SLAP].bagRing = 0.8f;
            in.s[GHOST] = mk(0.9f, 2, 0.3f, 0.8f, {0.08f, 0.05f, 0, 0, 0, 0, 0}, 0.04f, 3000, 4, 0.55f);
            in.s[GHOST].bags = 0.55f; in.s[GHOST].rise = 20; in.s[GHOST].sustain = 0.34f; in.s[GHOST].bagRing = 0.45f;    // thumb roll
        } break;
        case iClaves: {
            in.name = "Claves"; in.f0 = 2540; in.press = 1; in.pressRing = 0.4f;
            addMode(in, 1.0f, 1.0f, 0.13f, F0, true); addMode(in, 1.006f, 0.35f, 0.10f, F0, true);
            addMode(in, 2.72f, 0.12f, 0.035f, F1, true); addMode(in, 0.43f, 0.10f, 0.03f, F2, true); addMode(in, 3.9f, 0.08f, 0.02f, F3, true);
            in.s[LOW]   = mk(0, 1.1f, 0.85f, 0.4f, {0.9f, 0.05f, 1.2f, 0, 0}, 0.06f, 2600, 6, 0.9f); in.s[LOW].semi = -4;      // over a cupped hand, the lower stick
            in.s[OPEN]  = mk(0, 0.5f, 1.0f, 0.4f, {1.0f, 0.5f, 0.2f, 0.2f, 0}, 0.04f, 5000, 2, 1.0f);
            in.s[SLAP]  = mk(0, 0.15f, 0.5f, 0.3f, {0.35f, 4.0f, 0.2f, 5.0f, 0}, 0.3f, 7000, 5, 1.05f); in.s[SLAP].semi = 3;
            in.s[GHOST] = mk(0, 0.8f, 0.16f, 0.1f, {0.8f, 0.3f, 0.5f, 0, 0}, 0.20f, 2000, 18, 0.4f);  in.s[GHOST].ring = 0.45f;
            for (Stroke& s : in.s) s.tension = 0;
        } break;
        case iCowbell: {
            in.name = "Cowbell"; in.f0 = 587; in.press = 1; in.pressRing = 0.25f;
            static const float r[9] = {1, 1.440f, 1.447f, 2.50f, 3.31f, 4.50f, 4.53f, 5.90f, 7.60f};
            static const float a[9] = {1, .9f, .4f, .4f, .35f, .5f, .3f, .2f, .15f};
            static const float t[9] = {.42f, .38f, .30f, .20f, .16f, .15f, .12f, .08f, .06f};
            static const int fam[9] = {F0, F1, F1, F2, F2, F3, F3, F4, F4};
            for (int i = 0; i < 9; i++) addMode(in, r[i], a[i], t[i], fam[i], true);
            in.s[LOW]   = mk(0, 1.3f, 1.00f, 0.5f, {1.0f, 0.55f, 0.20f, 0.10f, 0.05f}, 0.08f, 1500, 4, 1.0f);       // mouth
            in.s[OPEN]  = mk(0, 0.5f, 0.80f, 0.5f, {0.40f, 1.00f, 0.70f, 0.60f, 0.20f}, 0.10f, 3500, 3, 0.95f);    // body near the neck
            in.s[SLAP]  = mk(0, 0.16f, 0.60f, 0.4f, {0.35f, 0.45f, 1.60f, 2.60f, 2.80f}, 0.55f, 5500, 5, 1.15f);    // the lip, hard
            in.s[GHOST] = mk(0, 0.8f, 0.12f, 0.1f, {0.60f, 0.70f, 0.50f, 0.20f, 0.05f}, 0.20f, 1800, 5, 0.4f);     // held
            for (Stroke& s : in.s) s.tension = 0;
        } break;
        case iGuiro: {
            in.name = "Guiro"; in.f0 = 1000; in.press = 2;
            in.bag = {128, 0.999f, 0.95f, 1.0f, 0.04f, {{2500, 0.97f, 1.0f}, {4000, 0.97f, 0.8f}, {1200, 0.95f, 0.25f}}, true};
            for (int i = 0; i < 4; i++) { in.s[i] = mk(0, 2, 1, 0.7f, {}, 0, 1000, 1, 1); in.s[i].bags = 1; }
            in.s[LOW].teeth = 34;  in.s[LOW].sustain = 0.40f; in.s[LOW].bagPitch = 0.78f;     // long, slow, down
            in.s[OPEN].teeth = 66; in.s[OPEN].sustain = 0.28f;                                 // long push
            in.s[SLAP].teeth = 105; in.s[SLAP].sustain = 0.075f; in.s[SLAP].bagPitch = 1.18f; in.s[SLAP].bags = 1.4f;
            in.s[GHOST].teeth = 40; in.s[GHOST].sustain = 0.02f; in.s[GHOST].bags = 0.6f; in.s[GHOST].bagPitch = 1.05f;   // one tooth
        } break;
        case iTriangle: {
            in.name = "Triangle"; in.f0 = 1388; in.press = 0; in.pressRing = 0.05f;
            static const float r[12] = {1, 1.003f, 1.93f, 2.36f, 2.364f, 3.04f, 3.71f, 4.45f, 5.32f, 6.21f, 7.13f, 8.41f};
            static const float a[12] = {.6f, .45f, .6f, .9f, .7f, .8f, .65f, .55f, .45f, .35f, .28f, .2f};
            static const float t[12] = {5.5f, 5.0f, 5.2f, 6.0f, 5.5f, 4.5f, 3.8f, 3.2f, 2.6f, 2.0f, 1.6f, 1.2f};
            static const int fam[12] = {F0, F0, F1, F1, F1, F2, F2, F3, F3, F4, F4, F4};
            for (int i = 0; i < 12; i++) addMode(in, r[i], a[i], t[i], fam[i], true);
            in.s[LOW]   = mk(0, 0.9f, 0.70f, 0.6f, {2.2f, 1.0f, 0.4f, 0.15f, 0.05f}, 0.02f, 3000, 2, 0.9f);
            in.s[OPEN]  = mk(0, 0.3f, 1.00f, 0.9f, {0.5f, 1.0f, 1.0f, 0.8f, 0.6f}, 0.03f, 7000, 2, 1.0f);
            in.s[SLAP]  = mk(0, 0.13f, 0.55f, 0.6f, {0.2f, 0.5f, 1.0f, 1.6f, 2.0f}, 0.06f, 8500, 2, 1.1f);
            in.s[GHOST] = mk(0, 0.4f, 0.022f, 0.03f, {0.6f, 1.0f, 0.8f, 0.6f, 0.4f}, 0.20f, 2500, 8, 0.45f);         // choked in the fist
            for (Stroke& s : in.s) s.tension = 0;
        } break;
        default: {                                                                     // Hands
            in.name = "Hands"; in.f0 = 2150; in.press = -5; in.pressRing = 0.8f;
            addMode(in, 1.0f, 1.0f, 0.055f, F0, true); addMode(in, 1.82f, 0.7f, 0.040f, F1, true); addMode(in, 0.55f, 0.3f, 0.03f, F2, true);
            in.s[LOW]   = mk(0, 1, 1, 0.9f, {0, 0, 0}, 1.0f, 850, 34, 1.0f);  in.s[LOW].claps = 1;  in.s[LOW].nQ = 3.0f;  in.s[LOW].spread = 3;     // cupped
            in.s[OPEN]  = mk(0, 1, 1, 0.9f, {0, 0, 0}, 1.0f, 2300, 20, 1.0f); in.s[OPEN].claps = 1; in.s[OPEN].nQ = 1.8f; in.s[OPEN].spread = 2;    // flat
            in.s[SLAP]  = mk(0, 1, 1, 0.9f, {0, 0, 0}, 1.0f, 1350, 24, 1.1f); in.s[SLAP].claps = 9; in.s[SLAP].nQ = 1.6f; in.s[SLAP].spread = 34;   // a room of people
            in.s[GHOST] = mk(0, 0.25f, 1, 0.5f, {1.0f, 0.8f, 0.4f}, 0.45f, 4500, 6, 0.55f); in.s[GHOST].nQ = 1.2f;            // finger snap
            for (Stroke& s : in.s) s.tension = 0;
        } break;
    }
    // which of them stand (the rest are held, and send the table nothing)
    in.stands = id == iQuinto || id == iConga || id == iTumba || id == iBongoHi || id == iBongoLo || id == iDjembe || id == iDunun
                || id == iTablaHi || id == iTablaLo || id == iCajon || id == iUdu || id == iFrame || id == iDarbuka;
    bool cracks = false;
    for (const Stroke& s : in.s) cracks = cracks || s.crack > 0;
    if (cracks) {
        static const float hz[NCRACK] = {1130, 1420, 1790, 2230, 2710, 3350, 4150, 5300};
        static const float amp[NCRACK] = {1.0f, 0.95f, 0.90f, 0.85f, 0.78f, 0.68f, 0.52f, 0.38f};
        static const float t60[NCRACK] = {0.085f, 0.080f, 0.070f, 0.062f, 0.052f, 0.044f, 0.034f, 0.028f};
        const float size = clampf(std::pow(in.f0 / 242.0f, 0.3f), 0.82f, 1.25f);     // a small drum cracks higher
        in.nCrack = NCRACK;
        for (int i = 0; i < NCRACK; i++) in.crack[i] = {hz[i] * size * (1 + 0.035f * sinT(0.137f * float(id) + 0.31f * float(i))), amp[i], t60[i]};
    }
    return in;
}

struct Table {
    Instrument inst[NINST];
    Shapes shapes;
    Table() { for (int i = 0; i < NINST; i++) inst[i] = makeInstrument(i); }
};

}  // namespace hz
