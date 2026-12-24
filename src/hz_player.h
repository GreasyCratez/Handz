// GreasyCratez Handz: the player. SPDX-License-Identifier: MIT. Copyright (c) 2026 GreasyCratez
//
// Turns notes, pressure, the finger and the groove into strokes (hz_drums.h).
//   pads     notes 36..51 are the table: column = seat A B C D, rows from the bottom = Low, Open, Slap, Ghost
//   keys     notes from 52 up play the Keys Seat in tune (middle C = the seat as it is tuned)
//   groove   notes 34 and 35 start and stop the circle when Start is on Key
//   hands    every seat remembers which hand came last and uses the other
//   roll     a held pad repeats, 8 to 20 strokes a second, faster the harder you lean; Flam puts a soft stroke just before
//   pressing channel and poly aftertouch and the mod wheel lean on the skins; on Roll = Press they drive the roll instead
//   circle   one of 24 patterns, a string a seat, with its own microtiming, density, fills and swing
#pragma once
#include "hz_drums.h"
#include "hz_patterns.h"

namespace hz {

struct Hands {
    int roll = 0, wheelMode = 0, kseat = 0, kstroke = 0, trans = 0;
    bool atouch = true;
    float rrate = 13, rloose = 0.3f, flam = 0, curve = 0;
    // the circle
    int pattern = 0, start = 0, sync = 0, fill = 2;
    float tempo = 100, density = 0.5f, swing = 0, feel = 0.8f, loose = 0.35f, level = 1, accent = 0.55f, lean = 0.3f;
    bool mute[4] = {};
};
struct Song { double beat = 0, bpm = 120; bool playing = false; };

struct Player {
    Drums& d;
    Hands set;
    Rng rng;
    static constexpr int NQ = 96, NH = 24;
    struct Later { bool on = false; int wait = 0; Hit h; float lean = 0; };
    struct Held { bool on = false, down = false; int note = 0, ch = 0; float poly = 0, clock = 0; Hit h; };
    Later later[NQ];
    Held held[NH];
    int hand[NSURF] = {};
    float chPress[16] = {}, wheel = 0;
    bool pedal = false;
    // the circle
    bool keyRun = false, running = false;
    double pos = 0, expect = -1e9;
    long next = 0;
    float leanT[4] = {};

    explicit Player(Drums& drums) : d(drums) {}

    void reset() {
        for (Later& q : later) q.on = false;
        for (Held& h : held) h.on = false;
        for (int i = 0; i < NSURF; i++) hand[i] = -1;
        for (float& v : chPress) v = 0;
        wheel = 0; pedal = false; keyRun = running = false; pos = 0; expect = -1e9; next = 0;
        for (float& v : leanT) v = 0;
        rng.s = 0x9E3779B9u;
    }

    // ---- one stroke --------------------------------------------------------------------------------------------
    void hitNow(Hit h) {
        hand[h.surf] = -hand[h.surf];
        h.hand = hand[h.surf];
        if (h.hand < 0) h.gain *= 1 - 0.16f * (1 - d.ctl.match);
        d.strike(h);
    }
    void at(int wait, const Hit& h, float lean = 0) {
        if (wait <= 0 && lean <= 0) { hitNow(h); return; }
        for (Later& q : later) if (!q.on) { q.on = true; q.wait = std::max(0, wait); q.h = h; q.lean = lean; return; }
    }
    void strokes(const Hit& h) {                  // with its flam
        if (set.flam < 1) { at(0, h); return; }
        Hit grace = h; grace.gain *= 0.32f; grace.vel *= 0.8f;
        at(0, grace);
        at(int(set.flam * 0.001f * d.ctl.sr), h);
    }
    float curved(float v) const { return clampf(std::pow(clampf(v, 0.0f, 1.0f), std::exp2(set.curve)), 0.02f, 1.0f); }

    // ---- keys --------------------------------------------------------------------------------------------------
    void noteOn(int ch, int note, float velocity) {
        if (note == 34 || note == 35) { if (set.start == 1) { keyRun = !keyRun; if (keyRun) { pos = 0; next = 0; expect = 0; } } return; }
        if (note < 36) return;
        Hit h;
        h.vel = curved(velocity);
        if (note <= 51) {
            h.surf = (note - 36) % 4;
            h.stroke = (note - 36) / 4;
        } else {
            const float semi = float(note - 60 + set.trans);
            h.surf = d.keySurface(set.kseat, semi);
            h.semi = semi;
            static const int pick[4] = {OPEN, LOW, SLAP, GHOST};
            h.stroke = set.kstroke < 4 ? pick[set.kstroke] : h.vel < 0.36f ? GHOST : h.vel > 0.9f ? SLAP : OPEN;
        }
        release(ch, note, true);
        strokes(h);
        for (Held& k : held) if (!k.on) {
            k = Held();
            k.on = k.down = true; k.note = note; k.ch = ch; k.h = h;
            k.clock = d.ctl.sr / set.rrate;
            break;
        }
    }
    void release(int ch, int note, bool hard = false) {
        for (Held& k : held) if (k.on && k.note == note && k.ch == ch) { k.down = false; if (hard || !pedal) k.on = false; }
    }
    void pedalTo(bool down) {
        pedal = down;
        if (!down) for (Held& k : held) if (!k.down) k.on = false;
    }
    void poly(int ch, int note, float v) { for (Held& k : held) if (k.on && k.note == note && k.ch == ch) k.poly = v; }
    void controllersHome() { for (float& v : chPress) v = 0; wheel = 0; pedalTo(false); for (Held& k : held) k.poly = 0; }
    void allOff(bool sound) {
        for (Later& q : later) q.on = false;
        for (Held& k : held) k.on = false;
        keyRun = false;
        for (float& v : chPress) v = 0;
        pedal = false;
        if (sound) for (Surface& s : d.surf) { s.silence(); s.press = s.pressTo = s.lean = 0; }
    }

    // ---- time --------------------------------------------------------------------------------------------------
    void tick(int n, const Song& song) {
        const float sr = d.ctl.sr;
        float cp = 0;
        for (float v : chPress) cp = std::max(cp, v);
        const bool rollPress = set.roll == 1;
        float common = 0;
        if (set.wheelMode == 0) common = wheel;
        if (set.atouch && !rollPress) common = std::max(common, cp);
        float press[NSEAT] = {common, common, common, common};
        for (Held& k : held) if (k.on && set.atouch && !rollPress && k.h.surf < NSEAT) press[k.h.surf] = std::max(press[k.h.surf], k.poly);
        for (int i = 0; i < NSEAT; i++) {
            leanT[i] -= float(n) / sr;
            if (leanT[i] <= 0) d.surf[i].lean = 0;
            d.surf[i].pressTo = press[i];
        }
        for (int i = NSEAT; i < NSURF; i++) d.surf[i].pressTo = common;
        // rolls
        for (Held& k : held) {
            if (!k.on) continue;
            float lean = set.atouch ? std::max(cp, k.poly) : 0.0f;
            if (set.wheelMode == 1) lean = std::max(lean, wheel);
            const bool rolling = set.roll == 2 || (set.roll == 1 && lean > 0.08f) || (set.wheelMode == 1 && wheel > 0.08f);
            if (!rolling) { k.clock = sr / set.rrate; continue; }
            if ((k.clock -= float(n)) > 0) continue;
            const float rate = clampf(set.rrate * (1 + 0.55f * lean), 8.0f, 20.0f);
            k.clock += sr / rate * (1 + set.rloose * 0.22f * rng.bi());
            Hit h = k.h;
            const int inst = d.ctl.seat[d.surf[h.surf].seat].inst;
            h.vel = clampf(h.vel * (0.72f + 0.35f * lean) * (1 + set.rloose * 0.18f * rng.bi()), 0.03f, 1.0f);
            h.gain *= 0.85f;
            if ((inst == iShaker || inst == iMaracas || inst == iCabasa || inst == iSleigh || inst == iTambourine) && (h.stroke == LOW || h.stroke == OPEN))
                h.stroke = hand[h.surf] > 0 ? LOW : OPEN;       // back and forth
            at(0, h);
        }
        circle(n, song);
        for (Later& q : later) {
            if (!q.on) continue;
            if (q.wait < n) {
                q.on = false;
                if (q.lean > 0 && q.h.surf < NSEAT) { d.surf[q.h.surf].lean = q.lean; leanT[q.h.surf] = 0.22f; }
                hitNow(q.h);
            } else q.wait -= n;
        }
    }

    // where step i of a cycle falls, in quarters
    double when(const Pattern& p, int i) const {
        const double straight = double(i) * p.beats / p.steps;
        const int per = p.steps / p.beats > 0 ? p.steps / p.beats : 1;          // steps to a beat (1 when a step is a beat or longer)
        const double beat = std::floor(straight + 1e-9), inBeat = straight - beat;
        const int sub = int(inBeat * per + 0.5);
        double micro = inBeat;
        static const double samba[4] = {0, 0.25, 0.45, 0.70}, mali[3] = {0, 0.41, 0.72}, cuba[4] = {0, 0.27, 0.50, 0.77};
        const bool halves = per == 2;
        switch (p.timing) {
            case 1: if (per == 4) micro = samba[sub & 3]; break;
            case 2: if (per == 3) micro = mali[sub % 3]; else if (halves) micro = sub ? 0.59 : 0.0; break;
            case 3: if (halves && sub) micro = 0.59; else if (per == 4 && (sub & 1)) micro = inBeat + 0.022; break;
            case 4: if (halves && sub) micro = 0.52; else if (per == 1 && (i & 1)) micro = inBeat + 0.02; break;
            case 5: if (per == 4) micro = cuba[sub & 3]; else if (halves && sub) micro = 0.53; break;
            default: break;
        }
        double t = beat + inBeat + (micro - inBeat) * set.feel;
        // swing: every second step comes late, up to a triplet feel
        const bool off = per == 3 ? sub == 2 : (i & 1) != 0;
        if (off) t += set.swing * (double(p.beats) / p.steps) / 3.0;
        return t;
    }

    void circle(int n, const Song& song) {
        const bool run = set.start == 1 ? keyRun : set.start == 2 ? song.playing : false;
        if (!run) { if (set.start != 1) keyRun = false; running = false; expect = -1e9; return; }
        const Pattern& p = patterns[std::min(23, std::max(0, set.pattern))];
        const float sr = d.ctl.sr;
        const bool follow = set.sync == 0 && song.playing;
        const double bpm = set.sync == 1 ? double(set.tempo) : song.bpm;
        const double len = n * bpm / (60.0 * sr);
        if (follow) pos = song.beat;
        else if (!running && set.start == 2) pos = 0;
        const bool jumped = !running || std::fabs(pos - expect) > 0.1;
        running = true;
        if (jumped || next < 0) {                 // find the first step from here
            long c = long(std::floor(pos / p.beats));
            next = c * p.steps;
            while (double(next / p.steps) * p.beats + when(p, int(next % p.steps)) < pos - 1e-9 && next % p.steps < p.steps) next++;
            if (next < 0) next = 0;
        }
        for (int guard = 0; guard < 8; guard++) {
            const long cycle = next / p.steps;
            const int i = int(next % p.steps);
            const double t = double(cycle) * p.beats + when(p, i);
            if (t >= pos + len) break;
            step(p, cycle, i, int(std::max(0.0, t - pos) * 60.0 * sr / bpm));
            next++;
        }
        expect = pos + len;
        if (!follow) pos += len;
    }

    void step(const Pattern& p, long cycle, int i, int wait) {
        const float sr = d.ctl.sr;
        static const int every[4] = {0, 8, 4, 2};
        const int bars = std::max(1, p.beats / 4);
        const int e = every[std::min(3, std::max(0, set.fill))];
        const bool filling = e && ((cycle + 1) * bars) % e == 0 && i >= p.steps - std::max(2, p.steps / (p.beats > 4 ? p.beats : 4));
        const float dens = (set.density - 0.5f) * 2;
        for (int s = 0; s < NSEAT; s++) {
            if (set.mute[s]) continue;
            char c = p.seat[s][i];
            bool soft = false, accented = false;
            if (c >= 'a' && c <= 'z') soft = true; else if (c != '.') accented = true;
            int stroke = -1;
            switch (c) { case 'L': case 'l': stroke = LOW; break; case 'O': case 'o': stroke = OPEN; break; case 'S': case 's': stroke = SLAP; break; case 'G': case 'g': stroke = GHOST; break; default: break; }
            const bool part = std::strpbrk(p.seat[s], "LOSGlosg") != nullptr;
            float vel = stroke == GHOST ? (soft ? 0.42f : 0.55f) : soft ? 0.45f : 0.62f;
            const int onBeat = p.steps / p.beats > 0 ? p.steps / p.beats : 1;
            if (accented && (i % onBeat) == 0) vel += 0.28f * set.accent;
            if (stroke == SLAP && accented) vel += 0.10f * set.accent;
            if (stroke >= 0 && dens < 0 && i != 0 && rng.uni() < -dens * (accented ? 0.55f : 1.0f)) stroke = -1;
            if (stroke < 0 && c == '.' && part && dens > 0 && rng.uni() < dens * 0.6f) { stroke = GHOST; vel = 0.38f; }
            if (filling && s < 3 && part && rng.uni() < 0.75f) {
                stroke = rng.uni() < 0.5f ? OPEN : rng.uni() < 0.5f ? SLAP : LOW;
                vel = 0.45f + 0.45f * float(i % std::max(2, p.steps / 4)) / float(std::max(2, p.steps / 4));
            }
            if (stroke < 0) continue;
            Hit h;
            h.surf = s; h.stroke = stroke;
            h.vel = clampf(vel * (1 + set.loose * 0.22f * rng.bi()), 0.05f, 1.0f);
            h.gain = set.level;
            const int late = int(set.loose * 0.011f * sr * rng.uni());
            const float lean = stroke == OPEN && s > 0 && rng.uni() < set.lean * 0.3f ? 0.35f + 0.4f * rng.uni() : 0.0f;
            at(wait + late, h, lean);
        }
    }
};

}  // namespace hz
