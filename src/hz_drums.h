// GreasyCratez Handz: the drums, shakers and hands. SPDX-License-Identifier: MIT. Copyright (c) 2026 GreasyCratez
//
// A SURFACE is one instrument sitting at the table: sixteen vibrations (four vectors of four rotations), a bag of beads or
// jingles, and a burst of skin noise. A STROKE first tells the surface what the hand does to what is still ringing (a slap or a
// mute takes most of it away, an open tone hardly any), sets how long everything now rings, and then pushes: a half sine as
// long as the hand stays on the skin. A short push is bright, a long one dull. The push is added to what still moves, so a
// second stroke on a ringing drum is never the same as the first.
//   where it lands   weighs each head mode by its Bessel shape at that radius (and cos(m angle) for the lopsided ones)
//   pressing         bends the head modes up (not the air), and shortens them
//   beads            rare or dense collisions, each a tiny noise click into a few resonators (the idea of physically
//                    informed stochastic event modelling; the code is our own), constants rescaled by the sample rate
//   scraping         the same resonators, struck by one tooth after another
// Twelve surfaces: the four seats and eight more for the notes that play the Keys Seat in tune.
#pragma once
#include "hz_table.h"
#include "hz_trim.h"

namespace hz {

constexpr int NSEAT = 4, NSURF = 12, NPUSH = 3, NBURST = 12;
constexpr int NHEAD = NMODE / 4, NVEC = (NMODE + NCRACK) / 4;      // vectors of four: the head and body, then the upper register

struct SeatSet {                                  // what the knobs say about one seat
    int inst = iConga;
    float tune = 0, ring = 0, level = 1, pan = 0, tone = 0, spot = 0, damp = 0, body = 1;
};
struct Ctl {
    float sr = 44100.0f;
    SeatSet seat[NSEAT];
    float skin = 0, ring = 0, pdepth = 0.7f, pglide = 0.07f, human = 0.4f, dyn = 0.75f, match = 0.6f, symp = 0.25f, thump = 0.18f, wood = 0.45f, spread = 0.7f, fine = 0;
};
struct Hit {                                      // one stroke, asked for by a pad, a finger, a roll or the groove
    int surf = 0, stroke = OPEN;
    float vel = 0.8f, gain = 1, semi = 0;         // semi: the key's pitch against the seat's own
    int hand = 1;                                 // -1 left, +1 right
};

struct Push { int left = 0; float s0 = 0, s1 = 0, k = 0, amp = 0; v4 g[4] = {}; };

struct Surface {
    bool on = false;
    int seat = 0, inst = -1;
    float key = 0;                                // semitones asked by the key that struck it
    unsigned stamp = 0;
    v4 x[NVEC] = {}, y[NVEC] = {}, cs[NVEC] = {}, sn[NVEC] = {};
    float lnr[NMODE + NCRACK] = {};                        // decay a sample, as a logarithm, before pressing
    Push push[NPUSH];
    // the upper register: one knock and a few milliseconds of hand noise into its own eight resonances
    v4 cg[NVEC - NHEAD] = {};
    float cImp = 0, cEnv = 0, cDec = 0;
    // pressing and pitch
    float press = 0, pressTo = 0, semi = 0, glide = 0, glideTo = 0, bend = 0, lean = 0;
    float seenSemi = 1e9f, seenPress = -1, seenTune = 1e9f;
    bool dirty = true;
    // skin noise
    Biquad nf;
    float nEnv = 0, nDec = 0, nAmp = 0, nHz = 1000, nQ = 1;
    int burst[NBURST] = {}, nBurst = 0, clock = 0;
    float bAmp[NBURST] = {};
    // beads
    float energy = 0, snd = 0, ramp = 0, sysK = 0.999f, sndK = 0.95f, bagGain = 0, bagPitch = 1, tooth = 0, teeth = 0, seenBag = 0;
    int rampLeft = 0, sustain = 0;
    float rollAdd = 0;
    float ra1[5] = {}, ra2[5] = {}, rg[5] = {}, ry1[5] = {}, ry2[5] = {};
    bool bagOn = false;
    float last = 0, env = 0;                      // the sample before, for sympathy; loudness, for the lamps and sleep
    void silence() {
        for (int i = 0; i < NVEC; i++) x[i] = y[i] = splat(0);
        cImp = cEnv = 0;
        for (Push& p : push) p.left = 0;
        nEnv = 0; nBurst = 0; energy = snd = ramp = 0; rampLeft = sustain = 0; bagOn = false; nf.clear();
        for (int i = 0; i < 5; i++) ry1[i] = ry2[i] = 0;
        last = env = 0; on = false;
    }
};

struct Drums {
    static constexpr float THUMP = 0.5f;          // how hard a standing drum knocks the table
    Ctl ctl;
    Table table;
    Rng rng;
    Surface surf[NSURF];
    unsigned seq = 0, struck[NSEAT] = {};         // strokes so far, and per seat (the ripples watch these)
    // the table under them
    float tx[2] = {}, ty[2] = {}, tc[2] = {}, ts[2] = {}, tg = 0;
    int sounding = 0;

    void reset(float sr) {
        ctl.sr = sr;
        for (Surface& s : surf) { s.silence(); s.inst = -1; s.press = s.pressTo = s.lean = 0; s.stamp = 0; s.dirty = true; }
        for (int i = 0; i < NSEAT; i++) { surf[i].seat = i; struck[i] = 0; }
        for (int i = 0; i < 2; i++) tx[i] = ty[i] = 0;
        seq = 0; sounding = 0; rng.s = 0x2545F491u;
    }

    // the surface a key plays: the same pitch again, else a free one, else the one struck longest ago
    int keySurface(int seat, float semi) {
        int best = NSEAT; unsigned old = ~0u;
        for (int i = NSEAT; i < NSURF; i++) {
            const Surface& s = surf[i];
            if (s.on && s.seat == seat && std::fabs(s.key - semi) < 0.01f) return i;
            const unsigned age = s.on ? s.stamp : 0;
            if (age < old) { old = age; best = i; }
        }
        surf[best].silence(); surf[best].seat = seat; surf[best].inst = -1;
        return best;
    }

    void strike(const Hit& h) {
        if (h.surf < 0 || h.surf >= NSURF) return;
        Surface& u = surf[h.surf];
        const SeatSet& st = ctl.seat[u.seat];
        if (u.inst != st.inst) { u.silence(); u.inst = st.inst; }
        const Instrument& in = table.inst[u.inst];
        const Stroke& s = in.s[h.stroke & 3];
        const float sr = ctl.sr, hu = ctl.human;
        u.on = true; u.stamp = ++seq; u.key = h.semi; u.dirty = true;
        if (h.surf < NSEAT) struck[h.surf]++;
        const float vel = clampf(h.vel * (1 + hu * 0.14f * rng.bi()), 0.02f, 1.0f);
        const float soft = 1 - ctl.dyn * (1 - vel * std::sqrt(vel));
        const float tone = clampf(st.tone + ctl.skin, -1.5f, 1.5f);
        const float ringMul = std::exp2(1.4f * clampf(st.ring + ctl.ring, -1.5f, 1.5f)) * (1 - 0.93f * st.damp);
        const float amp = soft * h.gain * trimOf[u.inst][h.stroke & 3];
        // what the hand does to what still rings, and how long it rings from now on
        const float left = s.damp * (1 - 0.5f * st.damp);
        float dk[NVEC][4], g[NHEAD][4] = {};
        for (int i = 0; i < NMODE; i++) {
            const Mode& m = in.m[i];
            const bool stiff = m.family == AIR || m.family == SHELL;
            dk[i >> 2][i & 3] = i < in.nMode ? (stiff ? std::sqrt(left) : left) : 0.0f;
            const float t = std::max(0.004f, m.t60 * (stiff ? std::sqrt(s.ring) : s.ring) * (m.family == F0 ? s.k0 : 1.0f) * ringMul * (1 + hu * 0.05f * rng.bi()));
            u.lnr[i] = -6.9078f / (t * sr);
        }
        for (int i = 0; i < NCRACK; i++) {
            dk[NHEAD + i / 4][i & 3] = left;
            u.lnr[NMODE + i] = -6.9078f / (std::max(0.004f, in.crack[i].t60 * std::max(0.25f, std::sqrt(s.ring / 0.36f)) * std::sqrt(ringMul)) * sr);
        }
        for (int v = 0; v < NVEC; v++) { const v4 k = { dk[v][0], dk[v][1], dk[v][2], dk[v][3] }; u.x[v] *= k; u.y[v] *= k; }
        // where the hand lands
        const float r = clampf(s.r + 0.30f * st.spot + hu * 0.11f * rng.bi() + 0.045f * (1.05f - ctl.match) * float(h.hand), 0.0f, 0.98f);
        const float th = hu * 0.9f * rng.bi() + 0.22f * float(h.hand);
        const float bright = 0.40f + 0.85f * vel;
        for (int i = 0; i < in.nMode; i++) {
            const Mode& m = in.m[i];
            float w = m.amp * s.g[m.family];
            const bool tuned = s.tuned && m.shape >= 0;
            if (tuned) {   // the open tone: 01 strongest, 11 about 6 dB under it, 21 about 10; the hand's place moves them a little
                static const float level[10] = {1.0f, 0.70f, 0.50f, 0.15f, 0.16f, 0.09f, 0.07f, 0.05f, 0.035f, 0.03f};
                w = level[m.shape] * s.g[m.family] * clampf((table.shapes.at(m.shape, r) + 0.05f) / (table.shapes.at(m.shape, s.r) + 0.05f), 0.4f, 1.8f);
                if (table.shapes.order[m.shape] > 0) w *= 0.88f + 0.12f * std::cos(float(table.shapes.order[m.shape]) * th);
            } else if (m.shape >= 0) { w *= table.shapes.at(m.shape, r); if (table.shapes.order[m.shape] > 0) w *= std::cos(float(table.shapes.order[m.shape]) * th); }
            const int high = m.family == SHELL ? 3 : m.family == AIR ? 0 : m.family;
            w *= std::pow(bright * std::exp2(0.55f * tone), 0.5f * float(high));
            if (m.family == AIR || m.family == SHELL) w *= st.body;
            else {
                if (m.shape >= 0) { if (!tuned) w *= std::sqrt(m.ratio); }      // a head radiates its higher modes better than its first
                else w *= std::exp(0.9f * st.spot * (float(high) - 1.0f));      // off a head, the spot tilts the partials
                if (m.family == F0) w *= 0.55f + 0.45f * st.body;
            }
            g[i >> 2][i & 3] = w;
        }
        // the push
        Push* p = &u.push[0];
        for (Push& q : u.push) if (q.left < p->left) p = &q;
        const float tc = s.tc * (1.6f - 0.95f * vel) * std::exp2(-0.8f * tone) * (1 + hu * 0.18f * rng.bi()) * (h.hand < 0 ? 1.0f + 0.22f * (1.0f - ctl.match) : 1.0f);
        const int len = std::max(3, int(tc * 0.001f * sr));
        p->left = len; p->k = 2 * std::cos(kPi / float(len)); p->s0 = 0; p->s1 = std::sin(kPi / float(len));
        p->amp = amp * kPi / (2.0f * float(len));                      // the half sine's area is the stroke's strength
        for (int v = 0; v < 4; v++) p->g[v] = (v4){ g[v][0], g[v][1], g[v][2], g[v][3] };
        // the upper register: harder is brighter and more of it
        u.cImp = u.cEnv = 0;
        if (s.crack > 0 && in.nCrack > 0) {
            float cg[NCRACK];
            const float lift = clampf(bright * std::exp2(0.55f * tone), 0.2f, 2.5f);
            for (int i = 0; i < NCRACK; i++) cg[i] = (i & 1 ? -1.0f : 1.0f) * in.crack[i].amp * std::pow(lift, 0.3f * float(i) - 0.4f) * std::exp(0.6f * st.spot * (float(i) - 3.5f) / 3.5f) * (1 + hu * 0.25f * rng.bi());
            for (int v = 0; v < NVEC - NHEAD; v++) u.cg[v] = (v4){ cg[4 * v], cg[4 * v + 1], cg[4 * v + 2], cg[4 * v + 3] };
            const float hit = amp * s.crack * (0.35f + 0.82f * vel);
            u.cImp = hit * 0.55f;
            u.cEnv = hit * 0.17f;
            u.cDec = std::exp(-6.9078f / (0.006f * (1.4f - 0.5f * vel) * sr));
        }
        // skin noise, snare wires, claps
        const float semiT = st.tune + ctl.fine + h.semi;
        u.nBurst = 0; u.clock = 0;
        if (s.noise > 0) {
            u.nHz = s.nHz * std::exp2(0.45f * tone + (vel - 0.6f) * 0.5f + hu * 0.12f * rng.bi() + (s.claps ? (semiT + u.press * in.press) / 12.0f : semiT / 36.0f));
            if (s.claps) u.nHz *= std::exp2(0.6f * st.spot);
            u.nQ = s.nQ * (s.claps ? 1.5f - 0.5f * st.body : 1.0f);
            u.nDec = std::exp(-6.9078f / (std::max(1.0f, s.nMs * (s.claps ? ringMul : 1.0f)) * 0.001f * sr));
            u.nf.lowpass(u.nHz, 0.7f, sr);        // shape of a band-pass with peak gain 1
            { const float w = 2 * kPi * clampf(u.nHz, 40.0f, 0.44f * sr) / sr, al = std::sin(w) / (2 * u.nQ), n = 1 / (1 + al);
              u.nf.b0 = al * n; u.nf.b1 = 0; u.nf.b2 = -al * n; u.nf.a1 = -2 * std::cos(w) * n; u.nf.a2 = (1 - al) * n; }
            const float level = amp * s.noise * (0.35f + 0.8f * vel) * 0.9f * (s.claps ? 2.0f : 1.0f);
            const int people = std::max(1, s.claps);
            for (int i = 0; i < NBURST && i < (s.claps > 1 ? people : s.claps == 1 ? 2 : 1); i++) {
                const float at = i == 0 ? 0.0f : s.claps > 1 ? rng.uni() * s.spread : s.spread * (0.6f + 0.8f * rng.uni());
                u.burst[i] = int(at * 0.001f * sr);
                u.bAmp[i] = level * (s.claps > 1 ? (0.35f + 0.5f * rng.uni()) : i == 0 ? 1.0f : 0.55f);
                u.nBurst = i + 1;
            }
        }
        // beads, jingles, teeth
        if (s.bags > 0 && in.bag.n > 0) {
            const Bag& b = in.bag;
            const float rs = 44100.0f / sr;
            u.bagOn = true; u.bagPitch = s.bagPitch * (1 + 0.16f * st.spot) * (1 + hu * 0.03f * rng.bi()) * (h.hand < 0 ? 0.985f : 1.0f);
            const float ring = std::max(0.05f, s.bagRing * std::sqrt(ringMul));
            u.sysK = std::pow(b.sys, rs / ring); u.sndK = std::pow(b.snd, rs);
            const float prob = std::min(1.0f, float(b.n) / 1024.0f * rs), mean = prob / (1 - u.sndK);
            u.bagGain = b.gain / std::sqrt(mean * mean + prob / (1 - u.sndK * u.sndK));
            u.seenBag = -1;
            const float add = s.bags * amp;
            if (b.scrape) {
                u.teeth = s.teeth * (0.6f + 0.7f * vel); u.sustain = std::max(1, int(s.sustain * (1.25f - 0.4f * vel) * sr * std::min(2.0f, ringMul)));
                u.energy = add; u.tooth = 1; u.rampLeft = 0;
                u.sysK = std::pow(0.9996f, rs);
            } else {
                u.rampLeft = std::max(1, int(s.rise * (1.5f - vel) * 0.001f * sr));
                u.ramp = std::max(0.0f, add - 0.5f * u.energy) / float(u.rampLeft);
                u.sustain = int(s.sustain * sr); u.teeth = 42; u.tooth = 0; u.rollAdd = 0.30f * add;
            }
        }
        // pitch: the stroke's own place, a slide up, and the dip of a tightened skin after a hard blow
        u.semi = s.semi; u.glide = 0; u.glideTo = s.glide * (0.6f + 0.5f * vel);
        u.bend = s.tension * vel * vel * 0.01f;
        // the table hears every stroke
        // (the stroke's strength, not its trim: every stroke is levelled to about the same loudness)
        const float knock = in.stands ? soft * h.gain * ctl.thump * THUMP * (h.stroke == LOW ? 1.0f : h.stroke == SLAP ? 0.35f : h.stroke == OPEN ? 0.5f : 0.2f) : 0.0f;
        tg += knock;
        tune(u);
    }

    // the rotations of a surface, from where its pitch and pressure are now
    void tune(Surface& u) {
        if (u.inst < 0) return;
        const Instrument& in = table.inst[u.inst];
        const float sr = ctl.sr;
        const float whole = ctl.seat[u.seat].tune + ctl.fine + u.key;
        const float bent = whole + u.semi + u.glide + u.bend + u.press * in.press;
        if (!u.dirty && std::fabs(bent - u.seenSemi) < 0.012f && std::fabs(u.press - u.seenPress) < 0.01f && std::fabs(whole - u.seenTune) < 0.012f) return;
        u.seenSemi = bent; u.seenPress = u.press; u.seenTune = whole; u.dirty = false;
        const float a = std::exp2(bent / 12.0f), b = std::exp2(whole / 12.0f);
        const float inv = 1.0f / lerp(1.0f, std::max(0.03f, in.pressRing), u.press);
        for (int v = 0; v < NVEC; v++) {
            float c[4], s[4];
            for (int j = 0; j < 4; j++) {
                const int i = 4 * v + j;
                c[j] = s[j] = 0;
                if (i < NMODE ? i >= in.nMode : i - NMODE >= in.nCrack) continue;
                const float hz = i < NMODE ? in.f0 * in.m[i].ratio * (in.m[i].follow ? a : b) : in.crack[i - NMODE].hz * std::sqrt(a);
                if (hz >= 0.45f * sr) continue;
                const float w = 2 * kPi * std::max(hz, 8.0f) / sr, k = std::exp(u.lnr[i] * inv);
                c[j] = k * std::cos(w); s[j] = k * std::sin(w);
            }
            u.cs[v] = (v4){ c[0], c[1], c[2], c[3] }; u.sn[v] = (v4){ s[0], s[1], s[2], s[3] };
        }
    }

    void bagTune(Surface& u) {
        const Instrument& in = table.inst[u.inst];
        const float sr = ctl.sr;
        const float k = u.bagPitch * std::exp2((ctl.seat[u.seat].tune + ctl.fine + u.key + u.press * in.press) / 12.0f
                                               + 0.3f * clampf(ctl.seat[u.seat].tone + ctl.skin, -1.0f, 1.0f));
        const float body = ctl.seat[u.seat].body;
        if (std::fabs(k + 0.02f * body - u.seenBag) < 0.004f) return;
        u.seenBag = k + 0.02f * body;
        float lowest = 1e9f;
        for (const Res& r : in.bag.res) if (r.hz > 0) lowest = std::min(lowest, r.hz);
        for (int i = 0; i < 5; i++) {
            const Res& r = in.bag.res[i];
            if (r.hz <= 0) { u.ra1[i] = u.ra2[i] = u.rg[i] = 0; continue; }
            const float hz = clampf(r.hz * k * (1 + in.bag.jitter * rng.bi()), 60.0f, 0.44f * sr), w = 2 * kPi * hz / sr;
            const float rr = std::pow(r.r, 44100.0f / sr);
            u.ra1[i] = -2 * rr * std::cos(w); u.ra2[i] = rr * rr;
            u.rg[i] = r.g * std::sqrt(1 - rr * rr) * std::sin(w) * (r.hz == lowest ? 0.3f + 0.7f * body : 1.0f);    // Body: the hollow of the shell
        }
    }

    void control(Surface& u, int n) {
        const float sr = ctl.sr, dt = float(n) / sr;
        const float to = clampf(std::max(u.pressTo, u.lean) * ctl.pdepth, 0.0f, 1.0f);
        u.press += (to - u.press) * std::min(1.0f, dt / std::max(0.005f, ctl.pglide));
        if (u.press < 1e-4f && to == 0) u.press = 0;
        u.glide += (u.glideTo - u.glide) * std::min(1.0f, dt / 0.06f);
        u.bend *= std::max(0.0f, 1 - dt / 0.028f);
        if (u.bend < 1e-4f) u.bend = 0;
        if (u.on) { tune(u); if (u.bagOn) bagTune(u); }
    }

    // n <= TICK samples: the four seats' sound, panned, into l and r; and the table's knock
    void render(float* l, float* r, int n) {
        const float sr = ctl.sr;
        float mix[TICK] = {}, prev[TICK] = {};
        for (int i = 0; i < n; i++) l[i] = r[i] = 0;
        for (int k = 0; k < NSURF; k++) if (surf[k].on) for (int i = 0; i < n; i++) prev[i] += surf[k].last;
        sounding = 0;
        for (int k = 0; k < NSURF; k++) {
            Surface& u = surf[k];
            if (k < NSEAT && u.inst >= 0 && u.inst != ctl.seat[k].inst) u.silence(), u.inst = -1;
            control(u, n);
            if (!u.on) continue;
            sounding++;
            float out[TICK], ex[TICK][NPUSH];
            bool pushing = false;
            for (int q = 0; q < NPUSH; q++) {
                Push& p = u.push[q];
                for (int i = 0; i < n; i++) {
                    float v = 0;
                    if (p.left > 0) { v = p.s1 * p.amp; const float nx = p.k * p.s1 - p.s0; p.s0 = p.s1; p.s1 = nx; p.left--; pushing = true; }
                    ex[i][q] = v;
                }
            }
            float cx[TICK];
            bool cracking = u.cImp != 0 || u.cEnv > 1e-6f;
            for (int i = 0; i < n; i++) {
                cx[i] = u.cImp;
                u.cImp = 0;
                if (u.cEnv > 1e-6f) { cx[i] += u.cEnv * rng.bi(); u.cEnv *= u.cDec; } else u.cEnv = 0;
            }
            // sympathy: the others' last sound shakes the head's lower modes, never more than it loses by itself
            const float sym = k < NSEAT ? ctl.symp * 0.12f : 0.0f, others = prev[0] - u.last;
            float sum[TICK] = {};
            for (int v = 0; v < 4; v++) {
                v4 x = u.x[v], y = u.y[v];
                const v4 c = u.cs[v], s = u.sn[v];
                const v4 g0 = u.push[0].g[v], g1 = u.push[1].g[v], g2 = u.push[2].g[v];
                const v4 lose = v == 0 && sym > 0 ? splat(sym * others) * (splat(1.0f) - (c * c + s * s)) : splat(0);
                for (int i = 0; i < n; i++) {
                    const v4 nx = x * c - y * s + g0 * splat(ex[i][0]) + g1 * splat(ex[i][1]) + g2 * splat(ex[i][2]) + lose;
                    y = x * s + y * c;
                    x = nx;
                    sum[i] += y[0] + y[1] + y[2] + y[3];
                }
                u.x[v] = x; u.y[v] = y;
            }
            for (int v = NHEAD; v < NVEC; v++) {
                v4 x = u.x[v], y = u.y[v];
                const v4 c = u.cs[v], s = u.sn[v], g = u.cg[v - NHEAD];
                for (int i = 0; i < n; i++) {
                    const v4 nx = x * c - y * s + g * splat(cx[i]);
                    y = x * s + y * c;
                    x = nx;
                    sum[i] += y[0] + y[1] + y[2] + y[3];
                }
                u.x[v] = x; u.y[v] = y;
            }
            for (int i = 0; i < n; i++) out[i] = sum[i] * 0.30f;
            // skin noise
            bool noisy = false;
            if (u.nBurst > 0 || u.nEnv > 1e-5f) {
                for (int i = 0; i < n; i++, u.clock++) {
                    for (int b = 0; b < u.nBurst; b++) if (u.burst[b] == u.clock) u.nEnv = std::max(u.nEnv * 0.5f, 0.0f) + u.bAmp[b];
                    out[i] += u.nf.run(u.nEnv * rng.bi());
                    u.nEnv *= u.nDec;
                }
                bool more = false;
                for (int b = 0; b < u.nBurst; b++) more = more || u.burst[b] >= u.clock;
                if (!more) u.nBurst = 0;
                noisy = u.nBurst > 0 || u.nEnv > 1e-5f;
            }
            // beads and teeth
            bool shaking = false;
            if (u.bagOn) {
                const Instrument& in = table.inst[u.inst];
                const float prob = float(in.bag.n) / 1024.0f * 44100.0f / sr;
                for (int i = 0; i < n; i++) {
                    if (in.bag.scrape) {
                        if (u.sustain > 0) {
                            u.sustain--;
                            u.tooth += u.teeth / sr;
                            if (u.tooth >= 1) { u.tooth -= 1; u.snd += u.energy * (0.7f + 0.6f * rng.uni()); }
                        }
                    } else {
                        if (u.rampLeft > 0) { u.rampLeft--; u.energy += u.ramp; }
                        if (u.sustain > 0) {                       // a thumb dragged round the rim
                            u.sustain--;
                            u.tooth += u.teeth / sr;
                            if (u.tooth >= 1) { u.tooth -= 1; u.energy += u.rollAdd; }
                        }
                        u.energy *= u.sysK;
                        if (rng.uni() < prob) u.snd += u.energy;
                    }
                    const float e = u.snd * rng.bi();
                    u.snd *= u.sndK;
                    float o = 0;
                    for (int j = 0; j < 5; j++) {
                        const float v = u.rg[j] * e - u.ra1[j] * u.ry1[j] - u.ra2[j] * u.ry2[j];
                        u.ry2[j] = u.ry1[j]; u.ry1[j] = v; o += v;
                    }
                    out[i] += o * u.bagGain * 1.6f;
                }
                float ring = 0;
                for (int j = 0; j < 5; j++) ring += std::fabs(u.ry1[j]) + std::fabs(u.ry2[j]);
                shaking = u.rampLeft > 0 || u.sustain > 0 || (!in.bag.scrape && u.energy > 2e-4f) || u.snd > 1e-4f || ring > 1e-4f;
                if (!shaking) { u.bagOn = false; u.energy = u.snd = 0; for (int j = 0; j < 5; j++) u.ry1[j] = u.ry2[j] = 0; }
            }
            // pan, level, and whether it still moves
            const SeatSet& st = ctl.seat[u.seat];
            const float pan = clampf(st.pan * ctl.spread, -1.0f, 1.0f);
            const float gl = std::sqrt(0.5f * (1 - pan)) * st.level, gr = std::sqrt(0.5f * (1 + pan)) * st.level;
            float peak = 0;
            for (int i = 0; i < n; i++) { l[i] += gl * out[i]; r[i] += gr * out[i]; mix[i] += out[i]; peak = std::max(peak, std::fabs(out[i])); }
            u.last = out[n - 1];
            u.env = peak;
            float state = 0;
            for (int v = 0; v < NVEC; v++) { const v4 e = u.x[v] * u.x[v] + u.y[v] * u.y[v]; state += e[0] + e[1] + e[2] + e[3]; }
            if (!std::isfinite(state) || state > 1e6f) u.silence();
            else if (!pushing && !noisy && !shaking && !cracking && state < 1e-10f) u.silence();
        }
        // the table: two low wooden modes
        for (int m = 0; m < 2; m++) {
            const float hz = (m ? 171.0f : 93.0f) * std::exp2(1.2f * (ctl.wood - 0.5f)), w = 2 * kPi * hz / sr, k = std::exp(-6.9078f / ((m ? 0.09f : 0.16f) * sr));
            tc[m] = k * std::cos(w); ts[m] = k * std::sin(w);
        }
        for (int i = 0; i < n; i++) {
            float o = 0;
            for (int m = 0; m < 2; m++) {
                const float nx = tx[m] * tc[m] - ty[m] * ts[m] + (i == 0 ? tg * 0.16f * (m ? 0.6f : 1.0f) : 0.0f);
                ty[m] = tx[m] * ts[m] + ty[m] * tc[m]; tx[m] = nx; o += ty[m];
            }
            l[i] += o; r[i] += o;
        }
        tg = 0;
        for (int m = 0; m < 2; m++) if (tx[m] * tx[m] + ty[m] * ty[m] < 1e-12f) tx[m] = ty[m] = 0;
    }
};

}  // namespace hz
