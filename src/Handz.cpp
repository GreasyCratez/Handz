// GreasyCratez Handz: hand percussion, four seats at one table, worked out as vibrating skins, wood, clay and metal.
// SPDX-License-Identifier: MIT. Copyright (c) 2026 GreasyCratez
//
// Signal flow (instruments src/hz_table.h, the sounding bodies src/hz_drums.h, the hands src/hz_player.h and the grooves
// src/hz_patterns.h, the effects src/hz_fx.h):
//   pads / keys / a finger on the four drums of PLAY / the circle's groove
//   -> player (which hand, flam, roll, pressure) -> strokes
//   -> surfaces: each stroke damps what rings, sets how long it rings on and pushes sixteen vibrations (plus beads or jingles
//      and a burst of skin noise); the drums shake each other a little, and each stroke knocks on the wooden table
//   -> close mic (with its bass) and room mics -> drive -> bass / treble -> squeeze -> echo -> tape -> room -> width -> volume
//
// Parameters (the list, order and ids live in tools/panel.py, which writes src/hz_params.h; never reorder them):
//   0 Volume (the MPC nudges parameter 0 on every load, so it is the harmless one), then the pages in order:
//     PLAY    the instrument at each of the four seats; then Skin, Ring, Press Depth and Room for all of them
//     SEATS   tune, ring, level and place of each seat
//     SKIN    each seat's skin (soft or hard), where the hand lands, a damping cloth and how much body it has
//     PRESS   pressing and the mod wheel; roll and flam; the hands; which seat the keys play in tune
//     CIRCLE  the groove: pattern, start, tempo; density, swing, feel, fills; players; mutes
//     TABLE   sympathy, the table's thump and tone, width; close and room microphones
//     COLOUR  drive, tone, squeeze; tape
//     SPACE   room, echo, output
//   After the sound: Finger X / Y (where the screen is touched) and one ripple lamp a seat.
//   Last, the PADS page: Learn (which sound waits for a pad) and a read-out a sound. The pad map (gc_padmap.h) translates
//   incoming MIDI notes only; it is saved in the project and in pads.dat beside the plugin.
//
// Realtime: no allocation, locks, files or logging in process(). Everything is built in the constructor and prepare().
#include "hz_drums.h"
#include "hz_player.h"
#include "hz_fx.h"
#include "hz_params.h"
#include "hz_bank.h"
#include "gc_preset_report.h"
#include "gc_padmap.h"
#include "mpc_resources.h"

#include <atomic>
#include <memory>

using namespace hz;

static_assert(kInstruments == NINST, "panel.py and hz_table.h disagree");

class Handz : public mpc::Plugin {
    std::unique_ptr<Drums> drums;
    std::unique_ptr<Player> player;
    std::unique_ptr<Fx> fx;
    FxSet set_;
    std::atomic<bool> clear{true};
    float sr = 44100.0f, bend = 0;
    // the finger
    float fx0 = 0, fy0 = 0; int fingerWait = 0, fingerQuiet = 1 << 28, fingerZone = -1;
    // the ripples
    unsigned seenStruck[NSEAT] = {};
    float age[NSEAT] = {};
    int shown[NSEAT] = {}, liveClock = 0, liveQuiet = 0;
    // the microphones
    static constexpr int MIC = 8192;
    float micBuf[MIC] = {}, lowL = 0, lowR = 0, closeG = 0, roomG = 0, micAge[4] = {};
    int micW = 0;
    // the PADS page
    static constexpr int SOUNDS = 16;
    gc::PadMap pads;
    int learnLeft = 0, learnFor = 0;

    static mpc::PluginInfo infoForHost() {
        mpc::PluginInfo i;
        i.name = "Handz";
        i.vendor = "GreasyCratez";
        i.isInstrument = true;
        i.uniqueId = MPC_FOURCC('H', 'n', 'd', 'z');     // == "uid" in plugin.json
        i.version = 2000;                               // 0.2.0 = X*10000 + Y*1000 + Z*10
        i.numInputs = 0;
        i.numOutputs = 2;
        i.tailSamples = 441000;
        return i;
    }
    static int pick(float x, int n) { return std::min(n - 1, std::max(0, int(x + 0.5f))); }
    static int whole(float x) { return int(std::floor(x + 0.5f)); }

    // ---- parameters -> settings, once a block ------------------------------------------------------------------
    void derive(const float* p, float bpm) {
        auto pc = [&](int k) { return p[k] * 0.01f; };
        Ctl& c = drums->ctl;
        Hands& h = player->set;
        FxSet& f = set_;
        c.sr = f.sr = sr;
        static const int base[NSEAT][4] = {{ktunea, kringa, klevela, kpana}, {ktuneb, kringb, klevelb, kpanb},
                                           {ktunec, kringc, klevelc, kpanc}, {ktuned, kringd, kleveld, kpand}};
        static const int skin[NSEAT][4] = {{ktonea, kspota, kdampa, kbodya}, {ktoneb, kspotb, kdampb, kbodyb},
                                           {ktonec, kspotc, kdampc, kbodyc}, {ktoned, kspotd, kdampd, kbodyd}};
        for (int s = 0; s < NSEAT; s++) {
            SeatSet& t = c.seat[s];
            t.inst = pick(p[kinsta + s], NINST);
            t.tune = float(whole(p[base[s][0]])); t.ring = pc(base[s][1]); t.level = dB(p[base[s][2]]); t.pan = pc(base[s][3]);
            t.tone = pc(skin[s][0]); t.spot = pc(skin[s][1]); t.damp = pc(skin[s][2]); t.body = 2 * pc(skin[s][3]);
        }
        c.skin = pc(kskin); c.ring = pc(kring); c.pdepth = pc(kpdepth); c.pglide = p[kpglide] * 0.001f;
        c.human = pc(khuman); c.dyn = pc(kdyn); c.match = pc(khmatch);
        c.symp = pc(ksymp); c.thump = pc(kthump); c.wood = pc(kwood); c.spread = pc(kspread);
        c.fine = p[ktune] * 0.01f + 2.0f * bend;

        h.wheelMode = pick(p[kwheel], 3); h.atouch = pick(p[katouch], 2) == 0;
        h.roll = pick(p[kroll], 3); h.rrate = p[krrate]; h.rloose = pc(krloose); h.flam = p[kflam]; h.curve = pc(kcurve);
        h.kseat = pick(p[kkseat], 4); h.kstroke = pick(p[kkstroke], 5); h.trans = whole(p[ktrans]);
        h.pattern = pick(p[kpattern], kPatterns); h.start = pick(p[kstart], 3); h.sync = pick(p[kgsync], 2);
        h.tempo = p[kgtempo]; h.density = pc(kdensity); h.swing = pc(kswing); h.feel = pc(kfeel); h.fill = pick(p[kfill], 4);
        h.loose = pc(kghuman); h.level = dB(p[kglevel]); h.accent = pc(kaccent); h.lean = pc(kgpress);
        for (int s = 0; s < NSEAT; s++) h.mute[s] = p[kmutea + s] > 0.5f;

        f.drive = pc(kdrive); f.bassDb = p[kbass]; f.trebleDb = p[ktreble]; f.squeeze = pc(ksqueeze);
        f.lofi = pc(ktape); f.tape = 0.62f; f.hcut = p[khcut]; f.wow = pc(kwow); f.hiss = pc(khiss);
        f.dust = 0; f.bits = 0; f.rate = 0; f.lcut = 60; f.mono = 0.3f; f.hum = 0; f.alias = 0; f.pump = 0;
        f.flutter = 0.6f * f.wow; f.warp = 0.3f * f.wow; f.drops = 0.3f * f.wow;
        static const float eb[] = {0.25f, 1.0f / 3, 0.5f, 0.75f, 1.0f, 1.5f, 2.0f};
        const int et = pick(p[ketime], 9);
        f.eMix = pc(kemix); f.eTape = et == 8; f.eSamples = (et < 7 ? eb[et] * 60.0f / bpm : et == 7 ? 0.105f : 0.34f) * sr;
        f.eFb = pc(kefb); f.eTone = pc(ketone);
        f.rMix = pc(kroom); f.rSize = pc(krsize); f.rDamp = pc(krdamp); f.air = pc(kair);
        f.width = pc(kwidth); f.volume = dB(p[kvolume]);
    }

    // The close microphone (nearer: more bass) and a pair out in the room, which hears the table bounce off the walls.
    void mics(const float* p, float* l, float* r, int n) {
        const float close = p[kclose] * 0.01f, room = p[krmic] * 0.01f, dist = p[kmdist] * 0.01f, prox = p[kprox] * 0.01f;
        const float k = onePole(170, sr), g = 1.0f - std::exp(-float(n) / (0.02f * sr));
        const float c0 = closeG, r0 = roomG;
        closeG += (close * 1.18f - closeG) * g; roomG += (room - roomG) * g;
        static const float ms[4] = {8.3f, 13.1f, 19.7f, 29.3f};
        static const float amp[4] = {0.62f, 0.55f, 0.42f, 0.33f};
        int at[4];
        const float stretch = 0.45f + 1.4f * dist;
        for (int j = 0; j < 4; j++) {             // the distance glides
            micAge[j] += (ms[j] * stretch * 0.001f * sr - micAge[j]) * std::min(1.0f, float(n) / (0.2f * sr));
            at[j] = std::min(MIC - 2, std::max(1, int(micAge[j])));
        }
        for (int i = 0; i < n; i++) {
            const float t = float(i + 1) / float(n), cg = c0 + (closeG - c0) * t, rg = r0 + (roomG - r0) * t;
            micBuf[micW] = 0.5f * (l[i] + r[i]);
            const float e0 = micBuf[(micW - at[0]) & (MIC - 1)], e1 = micBuf[(micW - at[1]) & (MIC - 1)];
            const float e2 = micBuf[(micW - at[2]) & (MIC - 1)], e3 = micBuf[(micW - at[3]) & (MIC - 1)];
            micW = (micW + 1) & (MIC - 1);
            lowL += k * (l[i] - lowL); lowR += k * (r[i] - lowR);
            l[i] = cg * (l[i] + 1.4f * prox * lowL) + rg * (amp[0] * e0 + amp[2] * e2 - 0.2f * e3);
            r[i] = cg * (r[i] + 1.4f * prox * lowR) + rg * (amp[1] * e1 + amp[3] * e3 - 0.2f * e2);
        }
    }

    // ---- the PADS page -----------------------------------------------------------------------------------------
    void turn(int j, int value) { if (whole(get(j)) != value) { set(j, float(value)); notifyHostParameterChanged(j); } }
    void stopLearning(float* p) { turn(klearn, 0); p[klearn] = 0; learnFor = 0; }
    void letGo() { for (auto& k : player->held) k.on = false; }          // a held pad's note-off may no longer match
    void waiting(float* p, int frames) {
        const int learn = whole(p[klearn]);
        if (learn > SOUNDS) { pads.reset(); letGo(); stopLearning(p); }                  // Reset All
        else if (learn != learnFor) { learnFor = learn; learnLeft = int(10 * sr); }
        else if (learnFor > 0 && (learnLeft -= frames) <= 0) stopLearning(p);            // forgotten: the next hit is just a hit
    }
    void showPads() { for (int a = 0; a < SOUNDS; a++) turn(kpad0 + a, pads.padOf(a)); }

    // ---- MIDI --------------------------------------------------------------------------------------------------
    void midi(const mpc::MidiEvent& e, float* p) {
        const int ch = e.channel();
        if (e.isNoteOn()) {
            const int raw = e.note() & 127, learn = whole(p[klearn]);
            if (learn >= 1 && learn <= SOUNDS && raw != 34 && raw != 35) {      // 34 and 35 stay the circle's start and stop
                pads.learn(learn - 1, raw); letGo(); stopLearning(p);
            }
            player->noteOn(ch, pads.translate(raw), float(e.velocity()) / 127.0f);
            return;
        }
        if (e.isNoteOff()) { player->release(ch, pads.translate(e.note())); return; }
        if (e.isPitchBend()) { bend = float(e.pitchBend()) / 8192.0f; return; }
        if (e.isAftertouch()) { player->chPress[ch] = float(e.data[1]) / 127.0f; return; }
        if (e.status() == 0xA0) { player->poly(ch, pads.translate(e.data[1]), float(e.data[2]) / 127.0f); return; }
        if (!e.isController()) return;
        const int cc = e.controller(), v = e.controllerValue();
        if (cc == 1) player->wheel = float(v) / 127.0f;
        else if (cc == 64) player->pedalTo(v >= 64);
        else if (cc == 121) { bend = 0; player->controllersHome(); }
        else if (cc == 120 || cc == 123) player->allOff(cc == 120);
    }

    // ---- the screen --------------------------------------------------------------------------------------------
    // The pad sends X, then Y, sometimes a block apart, and nothing when the finger lifts. So: wait a few milliseconds for both.
    // Entering a new zone is a stroke (flicking from the middle to the rim slaps); the same zone after a rest is a new tap.
    void finger(const float* p, int frames) {
        fingerQuiet = std::min(1 << 28, fingerQuiet + frames);
        const float x = p[kpadx], y = p[kpady];
        if (liveQuiet > 0 && std::fabs(x - fx0) + std::fabs(y - fy0) < 0.002f) { fx0 = x; fy0 = y; }     // after a load the MPC writes our own values back, rounded
        if (x != fx0 || y != fy0) {
            fx0 = x; fy0 = y;
            if (fingerQuiet > int(0.13f * sr)) fingerZone = -1;
            fingerQuiet = 0;
            if (fingerWait <= 0) fingerWait = int(0.006f * sr);
        }
        if (fingerWait <= 0) return;
        if ((fingerWait -= frames) > 0) return;
        int seat = -1, stroke = OPEN;
        zone(x * kPadW, (1 - y) * kPadH, seat, stroke);
        if (seat < 0) return;
        const int z = seat * 4 + stroke;
        if (z == fingerZone) return;
        fingerZone = z;
        Hit h;
        h.surf = seat; h.stroke = stroke; h.vel = player->curved(stroke == GHOST ? 0.6f : 0.8f);
        player->strokes(h);
    }
  public:
    // where on the screen is which stroke of which seat (pixels of the touch pad)
    static void zone(float px, float py, int& seat, int& stroke) {
        seat = -1;
        for (int i = 0; i < NSEAT; i++) {
            const ScreenSeat& s = screenSeat[i];
            const float gx = px - s.gx, gy = py - s.gy;
            if (gx * gx + gy * gy <= s.gr * s.gr) { seat = i; stroke = GHOST; return; }
        }
        for (int i = 0; i < NSEAT; i++) {
            const ScreenSeat& s = screenSeat[i];
            const float dx = px - s.x, dy = py - s.y, d = std::sqrt(dx * dx + dy * dy) / s.r;
            if (d > 1.12f) continue;
            seat = i; stroke = d < 0.40f ? LOW : d < 0.77f ? OPEN : SLAP;
            return;
        }
    }
  private:
    void show(int frames) {
        for (int i = 0; i < NSEAT; i++) {
            if (drums->struck[i] != seenStruck[i]) { seenStruck[i] = drums->struck[i]; age[i] = 0; }
            else age[i] = std::min(10.0f, age[i] + float(frames) / sr);
        }
        if (liveQuiet > 0) { liveQuiet -= frames; return; }
        if ((liveClock -= frames) > 0) return;
        liveClock = int(sr / 16);
        for (int i = 0; i < NSEAT; i++) {
            const int lv = age[i] < 0.09f ? 1 : age[i] < 0.18f ? 2 : age[i] < 0.30f ? 3 : 0;
            const float value = float(lv) / float(kLevels - 1);
            if (lv == shown[i] && std::fabs(get(kripa + i) - value) < 1e-4f) continue;
            shown[i] = lv;
            set(kripa + i, value);
            notifyHostParameterChanged(kripa + i);
        }
    }

  public:
    Handz() : mpc::Plugin(infoForHost()), drums(std::make_unique<Drums>()), player(std::make_unique<Player>(*drums)), fx(std::make_unique<Fx>()) {
        std::vector<float> seed(Count);
        for (int j = 0; j < Count; j++) {
            auto d = descriptor(j);
            if (j >= kSound) d.automatable = false;
            addParam(d);
            seed[j] = d.def;
        }
        for (const auto& program : factoryBank) {
            std::vector<float> v = seed;
            for (int j = 0; j < program.count; j++) v[program.values[j].id] = program.values[j].value;
            addProgram(program.name, v);
        }
        std::fill(shown, shown + NSEAT, -1);
        drums->reset(sr); player->reset(); fx->reset(sr);
        int first[SOUNDS];
        for (int a = 0; a < SOUNDS; a++) first[a] = 36 + a;
        pads.start(mpc::detail::computePluginFolder(), first, SOUNDS);
    }

    // The project: this plugin has no extra state of its own, so it is the pad map alone.
    void saveExtraState(std::vector<uint8_t>& out) override { pads.save(out); }
    void loadExtraState(const uint8_t* data, size_t size) override { pads.load(data, size); }
    // Host's thread, before the SDK handles effSetChunk: a project without a pad map means "as built".
    void beforeChunk(const void* ptr, VstIntPtr size) {
        if (!ptr || size < 12 || std::memcmp(ptr, "MPCP", 4) != 0) return;
        pads.clear();
        const uint8_t* b = static_cast<const uint8_t*>(ptr) + 8;          // how many parameters it holds: 0.1.0 had no Learn
        if ((b[0] | b[1] << 8 | b[2] << 16 | uint32_t(b[3]) << 24) <= uint32_t(klearn)) set(klearn, 0);
    }

    bool formatValue(int index, float value, std::string& out) override {
        if (index >= Count) return false;
        if (index == klearn) return false;                               // its choice's own name
        if (index >= kpad0 && index < kpad0 + SOUNDS) {
            const int n = whole(value);
            char t[16];
            if (n >= 128) out = "None";
            else {
                if (n >= 36 && n < 100) std::snprintf(t, sizeof t, "%c%02d", 'A' + (n - 36) / 16, 1 + (n - 36) % 16);
                else std::snprintf(t, sizeof t, "Note %d", n);
                out = t;
            }
            return true;
        }
        if (index >= kSound) { out.clear(); return true; }               // the finger and the ripples: no text
        char b[32];
        const int n = whole(value);
        auto say = [&](const char* s) { out = s; return true; };
        auto two = [&](const char* lo, const char* hi, const char* mid) {
            if (n == 0) return say(mid);
            std::snprintf(b, sizeof b, "%s %d", n < 0 ? lo : hi, std::abs(n)); return say(b);
        };
        if (index == kskin || index == ktonea || index == ktoneb || index == ktonec || index == ktoned) return two("Soft", "Hard", "Stock");
        if (index == kring || index == kringa || index == kringb || index == kringc || index == kringd) return two("Short", "Long", "Stock");
        if (index == kspota || index == kspotb || index == kspotc || index == kspotd) return two("Middle", "Edge", "Stock");
        if (index == kpana || index == kpanb || index == kpanc || index == kpand) return two("L", "R", "Centre");
        if (index == kcurve) return two("Light", "Heavy", "Even");
        if (index == ktunea || index == ktuneb || index == ktunec || index == ktuned || index == ktrans) { std::snprintf(b, sizeof b, "%+d st", n); return say(n ? b : "0 st"); }
        if (index == kflam && n <= 0) return say("Off");
        if (index == khcut) { if (value >= 1000) std::snprintf(b, sizeof b, "%.1f kHz", value * 0.001f); else std::snprintf(b, sizeof b, "%d Hz", n); return say(b); }
        const char* u = unitOf[index];
        if (!*u) return false;
        out = param(index).display(value) + " " + u;                     // the MPC shows only this text, so the unit goes in it
        return true;
    }
    void prepare(double, int) override { reset(); }
    void reset() override { clear.store(true, std::memory_order_release); }

    void process(mpc::ProcessContext& ctx) override {
        if (ctx.numOutputs < 1) return;
        float p[Count];
        for (int j = 0; j < Count; j++) {
            const float x = get(j);
            p[j] = std::isfinite(x) ? x : param(j).def;
        }
        const float rate = ctx.sampleRate >= 16000 && ctx.sampleRate <= 192000 ? float(ctx.sampleRate) : 44100.0f;
        const auto& t = ctx.transport;
        double bpm = t.bpm;
        if (!t.tempoValid || !(bpm >= 20 && bpm <= 400)) bpm = 120;
        if (clear.exchange(false, std::memory_order_acq_rel) || sr != rate) {
            sr = rate; bend = 0;
            drums->reset(sr); player->reset(); fx->reset(sr);
            derive(p, float(bpm));
            fx0 = p[kpadx]; fy0 = p[kpady]; fingerWait = 0; fingerZone = -1; fingerQuiet = 1 << 28;      // a load is not a touch
            liveQuiet = int(2 * sr); std::fill(shown, shown + NSEAT, -1);
            for (int i = 0; i < NSEAT; i++) { seenStruck[i] = 0; age[i] = 10; }
            std::memset(micBuf, 0, sizeof micBuf); micW = 0; lowL = lowR = 0;
            closeG = p[kclose] * 0.0118f; roomG = p[krmic] * 0.01f;
            for (int j = 0; j < 4; j++) micAge[j] = 400;
        }
        waiting(p, ctx.numFrames);
        Song song;
        song.bpm = bpm; song.playing = t.playing && t.ppqValid && std::isfinite(t.ppqPos) && std::fabs(t.ppqPos) < 1e7;
        const double start = song.playing ? t.ppqPos : 0.0, perSample = bpm / (60.0 * sr);
        derive(p, float(bpm));
        finger(p, ctx.numFrames);
        int event = 0, done = 0;
        while (done < ctx.numFrames) {
            while (event < ctx.numMidiEvents && ctx.midi[event].sampleOffset <= done) midi(ctx.midi[event++], p);
            drums->ctl.fine = p[ktune] * 0.01f + 2.0f * bend;
            int n = std::min(TICK, ctx.numFrames - done);
            if (event < ctx.numMidiEvents) n = std::min(n, std::max(1, ctx.midi[event].sampleOffset - done));
            song.beat = start + done * perSample;
            player->tick(n, song);
            float l[TICK], r[TICK];
            drums->render(l, r, n);
            mics(p, l, r, n);
            fx->process(set_, l, r, n, drums->sounding > 0);
            for (int i = 0; i < n; i++) {
                ctx.outputs[0][done + i] = l[i];
                if (ctx.numOutputs > 1) ctx.outputs[1][done + i] = r[i];
            }
            done += n;
        }
        while (event < ctx.numMidiEvents) midi(ctx.midi[event++], p);
        show(ctx.numFrames);
        showPads();
    }

    // for the probe
    Drums& engine() { return *drums; }
    Player& hands() { return *player; }
    Fx& effects() { return *fx; }
};
#ifndef HANDZ_PROBE
// GC_PLUGIN_ENTRY's, plus a look at effSetChunk before the SDK handles it.
namespace {
VstIntPtr handzDispatcher(AEffect* e, VstInt32 opcode, VstInt32 index, VstIntPtr value, void* ptr, float opt) {
    if (opcode == effSetChunk && e != nullptr && e->object != nullptr) static_cast<Handz*>(static_cast<mpc::Plugin*>(e->object))->beforeChunk(ptr, value);
    return gc::PresetReporting<Handz>::dispatcher(e, opcode, index, value, ptr, opt);
}
}  // namespace
extern "C" MPC_EXPORT AEffect* VSTPluginMain(audioMasterCallback host) {
    AEffect* e = gc::PresetReporting<Handz>::create(host);
    if (e != nullptr) e->dispatcher = &handzDispatcher;
    return e;
}
#if defined(__APPLE__)
extern "C" MPC_EXPORT AEffect* main_macho(audioMasterCallback host) { return VSTPluginMain(host); }
#endif
#endif
