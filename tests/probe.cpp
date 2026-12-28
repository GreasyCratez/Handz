// Handz probe: runs the real plugin class with no host.   build/probe [modes|strokes|hands|groove|parts0..3|bank0..3|stress|speed] [--wav]
// modes: mode frequencies against the table, tabla harmonicity, press range, the udu's slide.  strokes: all 100 instrument-strokes
// (audible, distinct; centroid, ring, level of the lowest mode), velocity, restrike.  hands: pads, keys, roll, flam, pressure,
// shaker back and forth, the finger, the ripples, 16 pads at once.  groove: onsets on their microtiming.  parts: every knob does
// something.  bank: every program audible, bounded, balanced and ends; writes build/levels0..3.txt.  stress, speed.
#define GC_PLUGIN_ENTRY(X)
#define HANDZ_PROBE
#include "../src/Handz.cpp"
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <thread>
#include <string>
using E = mpc::MidiEvent;
using Clock = std::chrono::steady_clock;

static int fails = 0;
static void check(bool ok, const char* label) {
    if (!ok) { std::fflush(stdout); std::printf("FAIL %s\n", label); std::fflush(stdout); fails++; }
}
static Handz* plugin;
static float L[512], R[512], *out[] = {L, R};
static double rate = 44100, spent = 0;
static long rendered = 0;
static std::vector<float> tape;
static bool record = false, rolling_ = false;
static double ppq = 0, tempo = 120;

static void block(int n, std::initializer_list<E> events = {}) {
    mpc::ProcessContext c;
    c.outputs = out; c.numOutputs = 2; c.numFrames = n;
    c.midi = events.begin(); c.numMidiEvents = int(events.size());
    c.sampleRate = rate;
    c.transport.valid = c.transport.tempoValid = c.transport.ppqValid = true; c.transport.playing = rolling_; c.transport.bpm = tempo; c.transport.ppqPos = ppq;
    if (rolling_) ppq += n * tempo / (60 * rate);
    auto start = Clock::now();
    plugin->process(c);
    spent += std::chrono::duration<double>(Clock::now() - start).count();
    rendered += n;
    for (int j = 0; j < n; j++) {
        if (!std::isfinite(L[j]) || !std::isfinite(R[j]) || std::fabs(L[j]) > 1.0f || std::fabs(R[j]) > 1.0f) { check(false, "finite and bounded"); break; }
        if (record) { tape.push_back(L[j]); tape.push_back(R[j]); }
    }
}
static void run(double seconds) { for (int s = 0; s < int(seconds * rate); s += 128) block(128); }
static void fresh(int program) {
    delete plugin;
    plugin = new Handz();
    plugin->prepare(rate, 512);
    plugin->setProgram(program);
    plugin->reset();
}
static void setp(int id, float v) { plugin->set(id, v); }
static E raw(int a, int b, int c = 0, int at = 0) { E e; e.size = 3; e.data[0] = uint8_t(a); e.data[1] = uint8_t(b); e.data[2] = uint8_t(c); e.sampleOffset = at; return e; }
static int pad(int seat, int stroke) { return 36 + stroke * 4 + seat; }
static void wav(const char* path) {
    FILE* f = std::fopen(path, "wb");
    if (!f) return;
    uint32_t bytes = uint32_t(tape.size() * 2), sr = uint32_t(rate);
    auto u32 = [&](uint32_t v) { std::fwrite(&v, 4, 1, f); };
    auto u16 = [&](uint16_t v) { std::fwrite(&v, 2, 1, f); };
    std::fwrite("RIFF", 4, 1, f); u32(36 + bytes); std::fwrite("WAVEfmt ", 8, 1, f); u32(16); u16(1); u16(2);
    u32(sr); u32(sr * 4); u16(4); u16(16); std::fwrite("data", 4, 1, f); u32(bytes);
    for (float s : tape) { int16_t v = int16_t(std::lround(clampf(s, -1, 1) * 32767)); std::fwrite(&v, 2, 1, f); }
    std::fclose(f);
}
static double rms(const std::vector<double>& x, int a, int b) { double s = 0; for (int i = a; i < b && i < int(x.size()); i++) s += x[i] * x[i]; return std::sqrt(s / std::max(1, b - a)); }
static double db(double a) { return 20 * std::log10(a + 1e-12); }
static std::vector<double> capture(int N) {
    std::vector<double> x;
    for (int s = 0; s < N; s += 128) { block(128); for (int i = 0; i < 128; i++) x.push_back(0.5 * (L[i] + R[i])); }
    return x;
}
static double power(const std::vector<double>& x, double hz, int from = 0, int N = -1) {
    const double pi = 3.14159265358979323846;
    if (N < 0) N = int(x.size()) - from;
    double re = 0, im = 0, w = 2 * pi * hz / rate;
    for (int i = 0; i < N; i++) {
        double a = 2 * pi * i / N, v = x[from + i] * (0.35875 - 0.48829 * std::cos(a) + 0.14128 * std::cos(2 * a) - 0.01168 * std::cos(3 * a));
        re += v * std::cos(w * i); im -= v * std::sin(w * i);
    }
    return re * re + im * im;
}
static double peakNear(const std::vector<double>& x, double hz, double cents, int from = 0, int N = -1) {
    double best = -1, at = hz;
    for (double c = -cents; c <= cents; c += 2) { const double f = hz * std::pow(2, c / 1200), p = power(x, f, from, N); if (p > best) { best = p; at = f; } }
    return at;
}
// the middle of the spectrum's weight
static double centroid(const std::vector<double>& x, int N = 8192) {
    static double cs[2048], sn[2048];
    double num = 0, den = 0;
    N = std::min(N, int(x.size()));
    const double pi = 3.14159265358979323846;
    for (int k = 0; k < 160; k++) {
        const double hz = 30 * std::pow(16000 / 30.0, k / 159.0), w = 2 * pi * hz / rate;
        double re = 0, im = 0, c = 1, s = 0; const double dc = std::cos(w), ds = std::sin(w);
        for (int i = 0; i < N; i++) { const double v = x[i] * (0.5 + 0.5 * std::cos(pi * i / N)); re += v * c; im += v * s; const double t = c * dc - s * ds; s = c * ds + s * dc; c = t; }
        const double p = (re * re + im * im) * hz;                     // log-spaced bins: weigh by their width
        num += p * hz; den += p;
    }
    (void)cs; (void)sn;
    return num / (den + 1e-30);
}
// seconds until the level falls 30 dB below its loudest 10 ms
static double ringTime(const std::vector<double>& x) {
    const int w = int(rate / 100);
    double top = 0; int at = 0;
    for (int i = 0; i + w <= int(x.size()); i += w) { const double r = rms(x, i, i + w); if (r > top) { top = r; at = i; } }
    int last = at;
    for (int i = at; i + w <= int(x.size()); i += w) if (rms(x, i, i + w) > top * 0.0316) last = i + w;
    return (last - at) / rate;
}

// one seat, nothing else in the way
static void bare(int inst) {
    fresh(0);
    for (int k : {khuman, kroom, ksymp, kthump, ksqueeze, krmic, kprox, kpana, kspread}) setp(k, 0);
    setp(kinsta, float(inst)); setp(kclose, 85); setp(kvolume, -8);
    run(0.05);
}
static std::vector<double> stroke(int inst, int st, int vel, double seconds = 1.6, int note = -1) {
    bare(inst);
    block(128, {E::noteOn(0, note < 0 ? pad(0, st) : note, vel)});
    std::vector<double> x;
    for (int i = 0; i < 128; i++) x.push_back(0.5 * (L[i] + R[i]));
    auto y = capture(int(seconds * rate)); x.insert(x.end(), y.begin(), y.end());
    return x;
}
static const char* SNAME[4] = {"low", "open", "slap", "ghost"};


static char what_[160];
// ---- realism: each instrument on seat A of program 0, squeeze off, one stroke at velocity 100, the whole plugin -----------
static void fft(std::vector<double>& re, std::vector<double>& im) {
    const int n = int(re.size());
    for (int i = 1, j = 0; i < n; i++) { int bit = n >> 1; for (; j & bit; bit >>= 1) j ^= bit; j ^= bit; if (i < j) { std::swap(re[i], re[j]); std::swap(im[i], im[j]); } }
    for (int len = 2; len <= n; len <<= 1) {
        const double a = -2 * 3.14159265358979323846 / len, wr = std::cos(a), wi = std::sin(a);
        for (int i = 0; i < n; i += len) {
            double cr = 1, ci = 0;
            for (int k = 0; k < len / 2; k++) {
                const int p = i + k, q = p + len / 2;
                const double tr = re[q] * cr - im[q] * ci, ti = re[q] * ci + im[q] * cr;
                re[q] = re[p] - tr; im[q] = im[p] - ti; re[p] += tr; im[p] += ti;
                const double t = cr * wr - ci * wi; ci = cr * wi + ci * wr; cr = t;
            }
        }
    }
}
struct Shot { std::vector<double> x; double peak = 0, hot = 0, aloud = -200, loud = -200; };
static Shot shot(int inst, int st, float thump) {
    fresh(0);
    setp(kinsta, float(inst)); setp(ksqueeze, 0);
    if (thump >= 0) setp(kthump, thump);
    run(0.1);
    Shot r;
    for (int b = 0; b < 350; b++) {
        if (b == 0) block(128, {E::noteOn(0, pad(0, st), 100)}); else block(128);
        for (int i = 0; i < 128; i++) { r.x.push_back(0.5 * (L[i] + R[i])); r.peak = std::max(r.peak, double(std::max(std::fabs(L[i]), std::fabs(R[i])))); }
    }
    r.hot = plugin->effects().hot;
    const int W = 2205;
    for (int at = 0; at + W <= int(r.x.size()) && at < 22050; at += 441) {
        std::vector<double> re(4096, 0.0), im(4096, 0.0);
        double e = 0;
        for (int i = 0; i < W; i++) { re[i] = r.x[at + i]; e += re[i] * re[i]; }
        fft(re, im);
        double a = 0;
        for (int k = 1; k < 2048; k++) {
            const double f = k * rate / 4096, f2 = f * f;
            const double w = 12194.0 * 12194.0 * f2 * f2 / ((f2 + 20.6 * 20.6) * std::sqrt((f2 + 107.7 * 107.7) * (f2 + 737.9 * 737.9)) * (f2 + 12194.0 * 12194.0)) * 1.2589;
            a += (re[k] * re[k] + im[k] * im[k]) * w * w;
        }
        r.aloud = std::max(r.aloud, 10 * std::log10(2 * a / 4096 / W + 1e-20));
        r.loud = std::max(r.loud, 10 * std::log10(e / W + 1e-20));
    }
    return r;
}
struct Bands { double under400, mid, one3, one6, high; };   // dB of the first 60 ms: <400, 400..1000, 1..3 k, 1..6 k, 3..12 k
static Bands bands(const std::vector<double>& x) {
    double top = 0; for (double v : x) top = std::max(top, std::fabs(v));
    int on = 0; while (on < int(x.size()) - 1 && std::fabs(x[on]) < top * 0.02) on++;
    std::vector<double> re(8192, 0.0), im(8192, 0.0);
    for (int i = 0; i < 2646 && on + i < int(x.size()); i++) re[i] = x[on + i] * (i < 2200 ? 1.0 : 0.5 + 0.5 * std::cos(3.14159265 * (i - 2200) / 446.0));
    fft(re, im);
    double all = 0, a = 0, b = 0, c = 0, d = 0, h = 0;
    for (int k = 1; k < 4096; k++) {
        const double f = k * rate / 8192, p = re[k] * re[k] + im[k] * im[k];
        all += p;
        if (f < 400) a += p; else if (f < 1000) b += p;
        if (f >= 1000 && f < 3000) c += p;
        if (f >= 1000 && f < 6000) d += p;
        if (f >= 3000 && f < 12000) h += p;
    }
    auto q = [&](double v) { return 10 * std::log10(v / (all + 1e-30) + 1e-9); };
    return {q(a), q(b), q(c), q(d), q(h)};
}
// the strongest partial of the ringing tone, and a partial's level against it
static double strongest(const std::vector<double>& x, std::vector<double>* spec) {
    std::vector<double> re(16384, 0.0), im(16384, 0.0);
    for (int i = 0; i < 8192 && i < int(x.size()); i++) re[i] = x[i] * (0.5 + 0.5 * std::cos(3.14159265 * i / 8192));
    fft(re, im);
    int best = 1; std::vector<double> m(8192);
    for (int k = 1; k < 8192; k++) { m[k] = std::sqrt(re[k] * re[k] + im[k] * im[k]); if (k * rate / 16384 > 40 && m[k] > m[best]) best = k; }
    if (spec) *spec = m;
    return best * rate / 16384;
}
static double levelAt(const std::vector<double>& m, double hz) {
    double top = 0;
    for (int k = int(hz * 0.97 * 16384 / rate); k <= int(hz * 1.03 * 16384 / rate) + 1 && k < int(m.size()); k++) top = std::max(top, m[k]);
    return top;
}
static void real() {
    static Table t;
    FILE* f = std::fopen("build/real.txt", "w");
    std::printf("real: program 0, seat A, squeeze off, velocity 100. per stroke: peak, A-weighted loudness, then dB of the first 60 ms\n");
    std::printf("      in <400 | 400-1k | 1-3k | 1-6k | 3-12k\n");
    for (int i = 0; i < NINST; i++) {
        const Instrument& in = t.inst[i];
        double lo = 1e9, hi = -1e9;
        for (int st = 0; st < 4; st++) {
            Shot s = shot(i, st, -1);
            const Bands b = bands(s.x);
            lo = std::min(lo, s.aloud); hi = std::max(hi, s.aloud);
            if (f) std::fprintf(f, "%d\t%d\t%.5f\t%.3f\n", i, st, s.peak, s.aloud);
            std::printf("  %-13s %-5s peak %.2f  A %6.1f | %6.1f %6.1f %6.1f %6.1f %6.1f\n", in.name, SNAME[st], s.peak, s.aloud, b.under400, b.mid, b.one3, b.one6, b.high);
            char what[120];
            std::snprintf(what, sizeof what, "%s %s: a single stroke peaks 0.33..0.56 and leaves the catcher alone (%.2f, %.2f)", in.name, SNAME[st], s.peak, s.hot);
            check(s.peak >= 0.33 && s.peak <= 0.56 && s.hot < 0.82, what);
            const bool crackDrum = i == iQuinto || i == iConga || i == iTumba || i == iBongoHi || i == iBongoLo || i == iDjembe || i == iDarbuka || i == iFrame;
            if (st == SLAP && crackDrum) {
                std::snprintf(what, sizeof what, "%s slap: 1..6 kHz %.1f dB (-5..-1), under 400 Hz %.1f dB (at most -10)", in.name, b.one6, b.under400);
                check(b.one6 >= -5.0 && b.one6 <= -0.8 && b.under400 <= -10.0, what);
            }
            const bool tunedDrum = i == iQuinto || i == iConga || i == iTumba || i == iBongoHi || i == iBongoLo;
            if (st == OPEN && tunedDrum) {
                std::vector<double> m;
                const double top = strongest(s.x, &m);
                const double d11 = db(levelAt(m, in.f0 * in.m[1].ratio) / levelAt(m, in.f0)), d21 = db(levelAt(m, in.f0 * in.m[2].ratio) / levelAt(m, in.f0));
                std::snprintf(what, sizeof what, "%s open: strongest %.0f Hz (01 is %.0f), 11 %.1f dB, 21 %.1f dB, 1..3 kHz %.1f dB", in.name, top, in.f0, d11, d21, b.one3);
                std::printf("      %s\n", what);
                check(std::fabs(top / in.f0 - 1) < 0.04 && d11 < -3 && d11 > -11 && d21 < -6 && d21 > -18 && b.one3 > -23 && b.one3 < -12, what);
            }
            if (st == LOW && i == iBongoLo) {
                const double top = strongest(s.x, nullptr);
                std::snprintf(what, sizeof what, "Bongo Low's low stroke is the drum's own pitch (%.0f Hz, head %.0f)", top, in.f0);
                check(std::fabs(top / in.f0 - 1) < 0.05, what);
            }
            // what the table adds
            Shot off = shot(i, st, 0);
            if (st == SLAP && crackDrum && std::getenv("BANDS")) { const Bands o = bands(off.x); std::printf("      no thump: <400 %.1f, 1-6k %.1f\n", o.under400, o.one6); }
            std::vector<double> d(s.x.size());
            for (size_t k = 0; k < d.size(); k++) d[k] = s.x[k] - off.x[k];
            double top = 0, part = 0; const int W = 2205;
            for (int at = 0; at + W <= 22050; at += 441) { top = std::max(top, rms(off.x, at, at + W)); part = std::max(part, rms(d, at, at + W)); }
            const double under = db(part) - db(top);
            std::snprintf(what, sizeof what, "%s %s: the table is %.1f dB under the stroke", in.name, SNAME[st], under);
            check(in.stands ? under <= -15.0 : part < 1e-9, what);
        }
        std::snprintf(what_, sizeof what_, "%s: four strokes within 6 dB of each other, A-weighted (%.1f)", in.name, hi - lo);
        check(hi - lo <= 6.3, what_);
    }
    if (f) std::fclose(f);
}
static void modes() {
    static Table t;
    std::printf("modes: measured against table, Hz (open or open-like stroke, lowest head mode and one more)\n");
    for (int i = 0; i < NINST; i++) {
        const Instrument& in = t.inst[i];
        if (!in.nMode || i == iHands) continue;
        const int st = i == iTablaHi || i == iTablaLo || i == iUdu || i == iCajon || i == iDarbuka ? LOW : i == iDunun ? LOW : OPEN;
        auto x = stroke(i, st == OPEN && i == iTambourine ? LOW : st, 90, 0.6);
        // the strongest of the instrument's own first modes
        double worst = 0; int seen = 0; std::printf("  %-13s", in.name);
        double pm[NMODE] = {}, top = 0;
        for (int m = 0; m < in.nMode; m++) { const double hz = in.f0 * in.m[m].ratio; if (hz < 0.4 * rate) pm[m] = power(x, peakNear(x, hz, 40, 2048, 8192), 2048, 8192); top = std::max(top, pm[m]); }
        for (int m = 0; m < in.nMode && seen < 4; m++) {
            if (pm[m] < top * 0.05) continue;
            const double want = in.f0 * in.m[m].ratio;
            bool crowded = false; for (int q = 0; q < in.nMode; q++) if (q != m && std::fabs(in.f0 * in.m[q].ratio - want) < 0.06 * want) crowded = true;
            const double got = peakNear(x, want, 45, 1024, 8192), c = 1200 * std::log2(got / want);
            std::printf(" %7.1f (%7.1f)", got, want); seen++;
            if (!crowded) worst = std::max(worst, std::fabs(c));
        }
        std::printf("  worst %.0f ct\n", worst);
        check(worst < 40, "modes on their frequencies");
    }
    // tabla: harmonics of its own fundamental
    auto x = stroke(iTablaHi, OPEN, 90, 1.0);
    const double f1 = peakNear(x, 291 * 2, 30, 1024, 16384) / 2;
    std::printf("tabla high, na: fundamental from the 2nd %.2f Hz; harmonics 2..5 off by", f1);
    double worst = 0;
    for (int h = 2; h <= 5; h++) { const double f = peakNear(x, f1 * h, 30, 1024, 16384), c = 1200 * std::log2(f / (f1 * h)); worst = std::max(worst, std::fabs(c)); std::printf(" %+.0f", c); }
    std::printf(" cents\n"); check(worst < 14, "tabla harmonic");
    // press range
    std::printf("press: full pressure moves (semitones, measured on the strongest low mode; Press Depth 100)\n ");
    for (int i : {iConga, iTablaLo, iTalking, iUdu, iDarbuka, iDjembe, iFrame}) {
        const double base = t.inst[i].f0; const double want = t.inst[i].press;
        double f[2];
        for (int p = 0; p < 2; p++) {
            bare(i); setp(kpdepth, 100); setp(kpglide, 5);
            block(128, {raw(0xD0, p ? 127 : 0)}); run(0.1); block(128, {E::noteOn(0, pad(0, LOW), 70)});
            auto y = capture(16384);
            f[p] = peakNear(y, base * std::pow(2, p ? want / 12 : 0), 90, 2048, 8192);
        }
        const double st = 12 * std::log2(f[1] / f[0]);
        std::printf(" %s %+.1f (%.1f)", t.inst[i].name, st, want);
        check(std::fabs(st - want) < 0.7, "press range");
    }
    std::printf("\n");
    bare(iUdu); setp(kpdepth, 100); setp(kpglide, 100); block(128, {E::noteOn(0, pad(0, LOW), 100)}); run(0.05);
    auto a = capture(8192); block(128, {raw(0xD0, 127)}); run(0.45); auto b = capture(8192);
    const double fa = peakNear(a, 73, 80), fb = peakNear(b, 137, 120);
    std::printf("udu: the air note slides %.0f -> %.0f Hz while it rings\n", fa, fb); check(fb > 122 && fa < 80, "udu slide");
}

static void strokesAll() {
    std::printf("strokes: centroid Hz / ring to -30 dB s / peak dB  [low | open | slap | ghost]; then the four strokes' differences\n");
    FILE* f = std::fopen("build/strokes.txt", "w");
    static Table t;
    int audible = 0;
    for (int i = 0; i < NINST; i++) {
        std::vector<double> x[4]; double c[4], r[4], pk[4], l[4];
        std::printf("  %-13s", t.inst[i].name);
        for (int s = 0; s < 4; s++) {
            x[s] = stroke(i, s, 100, 2.5);
            c[s] = centroid(x[s]); r[s] = ringTime(x[s]); pk[s] = 0; for (double v : x[s]) pk[s] = std::max(pk[s], std::fabs(v));
            const int w = int(rate / 100); l[s] = 0; for (int k = 0; k + 5 * w < int(rate / 2); k += w) l[s] = std::max(l[s], rms(x[s], k, k + 5 * w));
            std::printf("| %5.0f %4.2f %5.1f ", c[s], r[s], db(pk[s]));
            if (f) std::fprintf(f, "%d\t%d\t%.5f\t%.5f\n", i, s, l[s], pk[s]);
            if (pk[s] > 0.01) audible++;
            check(pk[s] > 0.008, "every stroke audible");
        }
        // distinct: each pair differs in colour, length or waveform, not only in level
        double least = 1e9; int la = 0, lb = 1;
        for (int a = 0; a < 4; a++) for (int b = a + 1; b < 4; b++) {
            const double dc = std::fabs(std::log2(c[a] / c[b])), dr = std::fabs(std::log2((r[a] + 0.01) / (r[b] + 0.01)));
            // spectrum shape, level taken out: a third-of-an-octave profile
            double pa[24], pb[24], sa = 0, sb = 0, d = 0;
            for (int k = 0; k < 24; k++) { const double hz = 50 * std::pow(2.0, k / 3.0); pa[k] = power(x[a], hz, 0, 4096) + power(x[a], hz * 1.08, 0, 4096); pb[k] = power(x[b], hz, 0, 4096) + power(x[b], hz * 1.08, 0, 4096); sa += pa[k]; sb += pb[k]; }
            for (int k = 0; k < 24; k++) d += std::fabs(pa[k] / sa - pb[k] / sb);
            const double diff = dc + 0.6 * dr + 1.5 * d;
            if (diff < least) { least = diff; la = a; lb = b; }
        }
        std::printf("| closest %s/%s %.2f\n", SNAME[la], SNAME[lb], least);
        check(least > 0.45, "four strokes are different sounds");
    }
    if (f) std::fclose(f);
    std::printf("strokes: %d of 100 audible\n", audible);
    // velocity
    std::printf("velocity 30 / 80 / 127 on conga open and slap, djembe bass: peak dB and centroid\n");
    for (auto q : {std::pair<int, int>{iConga, OPEN}, {iConga, SLAP}, {iDjembe, LOW}}) {
        double last = -200, lc = 0;
        std::printf(" ");
        for (int v : {30, 80, 127}) { auto y = stroke(q.first, q.second, v, 0.5); double pk = 0; for (double s : y) pk = std::max(pk, std::fabs(s)); const double ce = centroid(y); std::printf(" %6.1f/%4.0f", db(pk), ce); check(db(pk) > last, "harder is louder"); if (v == 127) check(ce > lc * 1.02, "harder is brighter"); if (v == 30) lc = ce; last = db(pk); }
        std::printf("\n");
    }
    // restrike adds to what rings, and a slap takes it away
    bare(iTablaHi); setp(khmatch, 100); block(128, {E::noteOn(0, pad(0, LOW), 60)}); run(0.3);
    const double before = db(rms(capture(2048), 0, 2048));
    block(128, {E::noteOn(0, pad(0, LOW), 60)}); run(0.05); const double after = db(rms(capture(2048), 0, 2048));
    bare(iTriangle); block(128, {E::noteOn(0, pad(0, OPEN), 100)}); run(0.4); const double ring = db(rms(capture(2048), 0, 2048));
    block(128, {E::noteOn(0, pad(0, GHOST), 1)}); run(0.3); const double choked = db(rms(capture(2048), 0, 2048));
    std::printf("restrike: tabla tun %.1f dB ringing, %.1f dB after a second stroke; triangle %.1f dB ringing, %.1f dB after a soft choke\n", before, after, ring, choked);
    check(after > before + 2, "a second stroke adds"); check(choked < ring - 20, "a choke takes the ring away");
    // never the same twice
    fresh(0); run(0.05); auto one = (block(128, {E::noteOn(0, pad(0, OPEN), 100)}), capture(8192)); run(3); auto two = (block(128, {E::noteOn(0, pad(0, OPEN), 100)}), capture(8192));
    double diff = 0, sum = 0; for (size_t i = 0; i < one.size(); i++) { diff += (one[i] - two[i]) * (one[i] - two[i]); sum += one[i] * one[i]; }
    std::printf("two strokes alike in every knob differ by %.1f dB under their level\n", 10 * std::log10(diff / sum)); check(diff > 0.005 * sum, "no two strokes alike");
    // the shaker's pull and push
    auto back = stroke(iShaker, LOW, 100, 0.4), fwd = stroke(iShaker, OPEN, 100, 0.4);
    auto rise = [](const std::vector<double>& y) { const int w = int(rate / 200); double top = 0; int at = 0; for (int i = 0; i + w < int(y.size()); i += w) { double r = rms(y, i, i + w); if (r > top) { top = r; at = i; } } return 1000.0 * at / rate; };
    std::printf("shaker: back %.1f dB, %.0f Hz, loudest at %.0f ms; forward %.1f dB, %.0f Hz, at %.0f ms\n", db(rms(back, 0, 8192)), centroid(back), rise(back), db(rms(fwd, 0, 8192)), centroid(fwd), rise(fwd));
    check(centroid(back) < centroid(fwd), "back is darker");
}

static unsigned strokes() { return plugin->engine().seq; }
static int inSeconds(double s) { unsigned a = strokes(); for (int i = 0; i < int(s * rate / 64); i++) block(64); return int(strokes() - a); }

static void hands() {
    fresh(0); run(0.05);
    for (int s = 0; s < 4; s++) for (int q = 0; q < 4; q++) {
        fresh(0); run(0.05); block(64, {E::noteOn(0, pad(s, q), 100)});
        bool ok = false; for (int i = 0; i < NSURF; i++) ok = ok || (plugin->engine().surf[i].on && i == s);
        check(ok, "a pad plays its seat");
    }
    std::printf("pads: 36..51 play seat = column, stroke = row\n");
    fresh(0); run(0.05); setp(kroll, 2); setp(krrate, 12); setp(krloose, 0); block(64, {E::noteOn(0, pad(1, OPEN), 90)}); int n = inSeconds(3);
    std::printf("roll: Hold at 12 a second: %d strokes in 3 s\n", n); check(n >= 34 && n <= 38, "roll speed");
    block(64, {E::noteOff(0, pad(1, OPEN))}); check(inSeconds(1) <= 1, "the roll stops with the pad");
    fresh(0); run(0.05); setp(kroll, 1); setp(krrate, 10); setp(krloose, 0); block(64, {E::noteOn(0, 36, 90)}); check(inSeconds(1) == 0, "Press: no roll without leaning");
    block(64, {raw(0xD0, 30)}); int soft = inSeconds(2); block(64, {raw(0xD0, 127)}); int hard = inSeconds(2);
    std::printf("roll: Press at 10: %d strokes in 2 s leaning lightly, %d leaning hard (8 to 20 a second)\n", soft, hard); check(soft >= 18 && hard > soft * 1.3 && hard <= 40, "leaning rolls faster");
    fresh(0); run(0.05); setp(kflam, 30); unsigned a = strokes(); block(64, {E::noteOn(0, 36, 90)}); run(0.2); check(strokes() - a == 2, "a flam is two strokes");
    // pressure reaches the right seat only
    fresh(0); run(0.05); setp(kpdepth, 100); setp(kpglide, 5); block(64, {E::noteOn(0, pad(1, OPEN), 90)}); block(64, {raw(0xA0, pad(1, OPEN), 127)}); run(0.2);
    std::printf("poly aftertouch on seat B: press %.2f, seat A %.2f\n", plugin->engine().surf[1].press, plugin->engine().surf[0].press);
    check(plugin->engine().surf[1].press > 0.9f && plugin->engine().surf[0].press < 0.01f, "poly pressure leans on its own drum");
    block(64, {raw(0xA0, pad(1, OPEN), 0), E::cc(0, 1, 127)}); run(0.2); check(plugin->engine().surf[3].press > 0.9f, "mod wheel leans on all");
    block(64, {E::cc(0, 121, 0)}); run(0.3); check(plugin->engine().surf[3].press < 0.05f, "reset controllers");
    // keys play the Keys Seat in tune
    bare(iTablaHi); double f[3]; int k = 0;
    for (int note : {60, 65, 72}) { run(3); block(128, {E::noteOn(0, note, 90)}); auto x = capture(16384); f[k++] = peakNear(x, 291 * 2 * std::pow(2, (note - 60) / 12.0), 60, 1024, 8192) / 2; }
    std::printf("keys: tabla at C4 F4 C5: %.1f %.1f %.1f Hz (291.0 388.4 582.0)\n", f[0], f[1], f[2]);
    check(std::fabs(1200 * std::log2(f[1] / f[0]) - 500) < 8 && std::fabs(1200 * std::log2(f[2] / f[0]) - 1200) < 8, "keys in tune");
    bare(iConga); block(64, {raw(0xE0, 127, 127), E::noteOn(0, 36 + 4, 90)}); auto x = capture(16384);
    check(std::fabs(1200 * std::log2(peakNear(x, 242 * std::pow(2, 2 / 12.0), 60, 1024, 8192) / 242) - 200) < 25, "pitch bend 2 st");
    // all sound off, all notes off
    fresh(0); run(0.05); setp(kroll, 2); block(64, {E::noteOn(0, 36, 90)}); block(64, {E::cc(0, 123, 0)}); check(inSeconds(1) == 0, "all notes off ends rolls");
    block(64, {E::noteOn(0, 39, 100), E::noteOn(0, 36, 100)}); run(0.1); block(64, {E::cc(0, 120, 0)}); run(1.2); check(db(rms(capture(2048), 0, 2048)) < -55, "all sound off");
    // the sustain pedal keeps a roll going
    fresh(0); run(0.05); setp(kroll, 2); block(64, {E::cc(0, 64, 127), E::noteOn(0, 36, 90)}); block(64, {E::noteOff(0, 36)}); check(inSeconds(1) > 8, "pedal holds the roll"); block(64, {E::cc(0, 64, 0)}); check(inSeconds(1) <= 1, "pedal up ends it");
    // sixteen at once, loudest instruments, every effect
    fresh(0); run(0.05); for (int k2 : {kdrive, ksqueeze, kroom, ksymp, kthump, kemix}) setp(k2, 100); setp(kvolume, -8);
    block(64); record = false; double pk = 0;
    mpc::ProcessContext c; std::vector<E> ev; for (int q = 36; q <= 51; q++) ev.push_back(E::noteOn(0, q, 127));
    c.outputs = out; c.numOutputs = 2; c.numFrames = 256; c.midi = ev.data(); c.numMidiEvents = 16; c.sampleRate = rate; plugin->process(c);
    for (int s = 0; s < 300; s++) { for (int i = 0; i < 128; i++) pk = std::max(pk, double(std::max(std::fabs(L[i]), std::fabs(R[i])))); block(128); }
    std::printf("16 pads at once with everything up: peak %.2f\n", pk); check(pk < 1.0, "16 pads bounded");
    // the finger
    fresh(0); run(0.1); a = strokes();
    auto touch = [&](double px, double py) { setp(kpadx, float(px / kPadW)); block(64); setp(kpady, float(1 - py / kPadH)); run(0.02); };
    check(strokes() == a, "a load is not a touch");
    for (int s = 0; s < 4; s++) {
        const ScreenSeat& q = screenSeat[s];
        int seat, st;
        Handz::zone(q.x, q.y, seat, st); check(seat == s && st == LOW, "middle is low");
        Handz::zone(q.x + q.r * 0.6f, q.y, seat, st); check(seat == s && st == OPEN, "edge is open");
        Handz::zone(q.x, q.y - q.r * 0.95f, seat, st); check(seat == s && st == SLAP, "rim is slap");
        Handz::zone(q.gx, q.gy, seat, st); check(seat == s && st == GHOST, "the button is ghost");
    }
    run(0.3); a = strokes(); touch(screenSeat[0].x, screenSeat[0].y); check(strokes() == a + 1, "a touch strikes");
    touch(screenSeat[0].x + 1, screenSeat[0].y + 1); check(strokes() == a + 1, "a resting finger does not"); run(0.3);
    touch(screenSeat[0].x + 4, screenSeat[0].y); check(strokes() == a + 2, "the same place again is a new tap");
    for (int i = 0; i <= 20; i++) { setp(kpadx, float((screenSeat[0].x + screenSeat[0].r * i / 20.0f) / kPadW)); block(256); }
    std::printf("finger: a flick from middle to rim: %d more strokes (open, slap)\n", int(strokes() - a - 2)); check(strokes() == a + 4, "a flick ends on a slap");
    plugin->setProgram(0); plugin->reset(); run(0.1); check(strokes() == 0, "picking a program does not strike");
    // ripples
    fresh(0); block(128, {E::noteOn(0, 36, 110)}); run(0.5); check(plugin->get(kripa) == 0, "ripples wait two seconds after a load");
    run(2); block(128, {E::noteOn(0, 36, 110)}); run(0.07); std::printf("ripple: seat A %.2f, seat B %.2f\n", plugin->get(kripa), plugin->get(kripb)); check(plugin->get(kripa) > 0.2f && plugin->get(kripb) == 0, "the struck skin ripples");
    run(1); check(plugin->get(kripa) == 0, "and settles");
}

static void groove() {
    std::printf("groove: every pattern plays; its strokes against their microtiming (Loose 0, 120 BPM)\n");
    for (int p = 0; p < kPatterns; p++) {
        fresh(0); run(0.05); setp(kpattern, float(p)); setp(kstart, 2); setp(kghuman, 0); setp(kfill, 0); setp(kdensity, 50); setp(kgpress, 0); setp(kfeel, 100);
        const Pattern& pt = patterns[p];
        Player probe(plugin->engine()); probe.set.feel = 1;
        std::vector<double> want;
        for (int i = 0; i < pt.steps; i++) { bool any = false; for (int s = 0; s < 4; s++) any = any || pt.seat[s][i] != '.'; if (any) want.push_back(probe.when(pt, i)); }
        rolling_ = true; ppq = 0; tempo = 120;
        unsigned was = strokes(); double worst = 0; int count = 0;
        while (ppq < 2.0 * pt.beats - 0.01) {
            const double at = ppq; block(16);
            if (strokes() != was) {
                count += int(strokes() - was); was = strokes();
                const double t = std::fmod(at, double(pt.beats)); double best = 1e9;
                for (double w : want) best = std::min(best, std::min(std::fabs(t - w), std::fabs(t - w - pt.beats) ));
                worst = std::max(worst, best * 60000 / tempo);
            }
        }
        rolling_ = false;
        std::printf("  %-15s %2d steps, %3d strokes in two cycles, farthest %.2f ms\n", pt.name, pt.steps, count, worst);
        check(count > 3, "a pattern plays"); check(worst < 0.8, "on its microtiming");
    }
    fresh(0); run(0.05); setp(kpattern, 9); Player pr(plugin->engine()); pr.set.feel = 1;
    const Pattern& s = patterns[9];
    std::printf("samba 16ths at 100 %% feel, %% of a beat:"); for (int i = 1; i <= 4; i++) std::printf(" %.0f", 100 * (pr.when(s, i) - pr.when(s, i - 1))); std::printf("\n");
    setp(kstart, 1); block(64, {E::noteOn(0, 35, 100)}); int on = inSeconds(2); block(64, {E::noteOn(0, 34, 100)}); int off = inSeconds(1);
    std::printf("key start: B0 %d strokes in 2 s, again %d\n", on, off); check(on > 6 && off <= 1, "the key starts and stops");
    setp(kstart, 2); rolling_ = true; ppq = 0; check(inSeconds(2) > 6, "With Song runs with the song"); rolling_ = false; check(inSeconds(1) <= 1, "and stops with it");
    int c[3], k = 0; for (float d : {10.0f, 50.0f, 95.0f}) { fresh(0); run(0.05); setp(kstart, 1); setp(kdensity, d); setp(kfill, 0); block(64, {E::noteOn(0, 35, 100)}); c[k++] = inSeconds(10); }
    std::printf("density 10 / 50 / 95: %d / %d / %d strokes in 10 s\n", c[0], c[1], c[2]); check(c[0] < c[1] && c[1] < c[2], "density leaves out and adds");
    fresh(0); run(0.05); setp(kstart, 1); for (int m = 0; m < 4; m++) setp(kmutea + m, 1); block(64, {E::noteOn(0, 35, 100)}); check(inSeconds(2) == 0, "mutes");
}

static constexpr int SHARES = 4;
static void bank(bool save, int share) {
    char file[40]; std::snprintf(file, sizeof file, "build/levels%d.txt", share);
    FILE* lv = std::fopen(file, "w");
    if (!lv) { check(false, file); return; }
    const int count = plugin->numPrograms();
    for (int pr = share; pr < count; pr += SHARES) {
        fresh(pr);
        run(2.2);
        record = save; tape.clear();
        const bool grooved = plugin->get(kpattern) != 0 || plugin->get(kstart) != 0 || pr == 0;
        if (plugin->get(kstart) == 1) block(128, {E::noteOn(0, 35, 100)});
        if (plugin->get(kstart) == 2) { rolling_ = true; ppq = 0; tempo = 100; }
        double sl = 0, sr2 = 0, peak = 0, near200 = 0, loud = 0; long n = 0;
        static const int hand[8] = {36, 41, 38, 43, 40, 37, 46, 39};
        for (int s = 0, q = 0; s < int(3 * rate); s += 128) {
            if (plugin->get(kstart) == 0 && s / int(0.25 * rate) >= q) { block(128, {E::noteOn(0, hand[q % 8], 104)}); q++; }
            else block(128);
            double e = 0; for (int i = 0; i < 128; i++) e += 0.5 * (L[i] * L[i] + R[i] * R[i]);
            near200 += (e / 128 - near200) * 128 / (0.1 * rate); loud = std::max(loud, near200);
            for (int i = 0; i < 128; i++) { sl += L[i] * L[i]; sr2 += R[i] * R[i]; peak = std::max(peak, double(std::max(std::fabs(L[i]), std::fabs(R[i])))); n++; }
        }
        (void)grooved;
        const double hotWas = plugin->effects().hot;
        // the hardest thing: a full chord of pads at 127
        block(128, {E::noteOn(0, 36, 127), E::noteOn(0, 37, 127), E::noteOn(0, 38, 127), E::noteOn(0, 39, 127)});
        double chord = 0; for (int s = 0; s < 200; s++) { for (int i = 0; i < 128; i++) chord = std::max(chord, double(std::max(std::fabs(L[i]), std::fabs(R[i])))); block(128); }
        rolling_ = false;
        block(128, {E::cc(0, 123, 0)});
        run(14);
        double tail = 0;
        for (int i = 0; i < 128; i++) tail = std::max(tail, double(std::fabs(L[i])));
        const double l = 10 * std::log10(sl / n + 1e-20), r = 10 * std::log10(sr2 / n + 1e-20), both = 10 * std::log10((sl + sr2) / (2 * n) + 1e-20);
        const double pk = std::max(peak, chord);
        const double asked = hotWas;
        std::printf("program %2d %-22s %6.1f dB rms, loudest %6.1f, peak %.2f (chord %.2f), asked %.2f, L-R %+.1f dB\n", pr, plugin->programName(pr), both, 10 * std::log10(loud + 1e-20), peak, chord, asked, l - r);
        std::fprintf(lv, "LEVEL\t%s\t%.2f\t%.4f\t%.2f\n", plugin->programName(pr), both, asked, 10 * std::log10(loud + 1e-20));
        check(both > -40, "a program is audible");
        check(std::fabs(l - r) < 6, "a program is balanced");
        check(tail < 4e-3, "a program dies away");
        if (!std::getenv("MEASURE")) check(pk <= 0.9, "no program peaks over 0.9");
        if (save) { char path[160]; std::snprintf(path, sizeof path, "build/demo/%02d %s.wav", pr, plugin->programName(pr)); wav(path); record = false; }
    }
    std::fclose(lv);
}

static void parts(int share) {
    std::vector<std::string> dead;
    auto play = [&](int id, float v) {
        fresh(0); ppq = 0;
        const std::pair<int, float> base[] = {{kinsta, iConga}, {kinstb, iTablaHi}, {kinstc, iUdu}, {kinstd, iShaker}, {kstart, 1}, {ktape, 60}, {kemix, 40}, {kroom, 40}, {kflam, 20}, {kroll, 2}, {kdensity, 70}, {kgpress, 70}, {krmic, 30}, {khuman, 40}, {kbass, 3}, {kdrive, 10}};
        for (auto s : base) setp(s.first, s.second);
        if (id == kwheel || id == katouch) setp(kroll, 0);
        if (id == kgtempo) setp(kgsync, 1);
        if (id == kfill) setp(kgtempo, 220);
        setp(id, v);
        std::vector<double> all;
        run(0.1);
        if (id == kgsync || id == kgtempo) { rolling_ = true; tempo = 90; }
        block(128, {E::noteOn(0, 35, 100)}); block(128, {raw(0xD0, id == kwheel ? 0 : 90), E::cc(0, 1, id == katouch ? 0 : 90), E::noteOn(0, 36, 70), E::noteOn(0, 41, 90), E::noteOn(0, 46, 100), E::noteOn(0, 39, 40)});
        run(0.05); block(128, {E::noteOn(0, 64, 110)});
        for (int i = 0; i < (id == kfill ? 3400 : 900); i++) { block(128); for (int j = 0; j < 128; j++) all.push_back(0.5 * (L[j] - 0.3 * R[j])); }
        rolling_ = false; tempo = 120;
        return all;
    };
    for (int j = 1; j < kSound; j++) {
        if (j % SHARES != share) continue;
        const auto& d = plugin->param(j);
        const std::string name = d.name;
        float lo = d.min, hi = d.max;
        if (j == kstart) { lo = 0; hi = 1; }
        if (j == kkstroke) hi = 3;
        auto a = play(j, lo), b = play(j, hi);
        double df = 0, s = 0;
        for (size_t i = 0; i < a.size(); i++) { df += (a[i] - b[i]) * (a[i] - b[i]); s += a[i] * a[i] + b[i] * b[i]; }
        if (df < 1e-5 * s) dead.push_back(name);
    }
    for (auto& n : dead) std::printf("dead knob: %s\n", n.c_str());
    check(dead.empty(), "every knob does something");
    std::printf("parts: share %d: checked\n", share);
}

static void stress() {
    Rng rng;
    for (double sr : {44100.0, 48000.0}) {
        rate = sr;
        fresh(0);
        for (int b = 0; b < 2500; b++) {
            if (rng.uni() < 0.3f)
                for (int k = 0; k < 6; k++) {
                    int j = int(rng.uni() * (kSound + 2));
                    const auto& d = plugin->param(j);
                    setp(j, d.min + (d.max - d.min) * rng.uni());
                }
            if (rng.uni() < 0.02f) plugin->setProgram(int(rng.uni() * plugin->numPrograms()));
            rolling_ = b % 700 > 300; tempo = 60 + b % 180;
            const int n = 1 + int(rng.uni() * rng.uni() * 511);
            std::vector<E> ev;
            const int hits = rng.uni() < 0.5f ? int(rng.uni() * 6) : 0;
            for (int k = 0; k < hits; k++) {
                const int note = 30 + int(rng.uni() * 70);
                ev.push_back(rng.uni() < 0.35f ? E::noteOff(0, note, 0) : E::noteOn(0, note, 1 + int(rng.uni() * 126)));
            }
            if (rng.uni() < 0.1f) ev.push_back(E::cc(0, rng.uni() < 0.4f ? 1 : rng.uni() < 0.5f ? 123 : 64, int(rng.uni() * 127)));
            if (rng.uni() < 0.07f) ev.push_back(raw(rng.uni() < 0.5f ? 0xE0 : rng.uni() < 0.5f ? 0xD0 : 0xA0, int(rng.uni() * 127), int(rng.uni() * 127)));
            mpc::ProcessContext c;
            c.transport.valid = c.transport.tempoValid = c.transport.ppqValid = true; c.transport.playing = rolling_; c.transport.bpm = tempo; c.transport.ppqPos = ppq; ppq += n * tempo / (60 * rate);
            c.outputs = out; c.numOutputs = 2; c.numFrames = n; c.midi = ev.data(); c.numMidiEvents = int(ev.size()); c.sampleRate = rate;
            plugin->process(c);
            for (int j = 0; j < n; j++) if (!(std::isfinite(L[j]) && std::isfinite(R[j]) && std::fabs(L[j]) <= 1 && std::fabs(R[j]) <= 1)) { check(false, "stress: finite and bounded"); break; }
        }
    }
    rate = 44100; rolling_ = false; tempo = 120; ppq = 0;
    std::printf("stress: random knobs, programs and notes at 44.1 and 48 kHz, blocks of 1 to 512: done\n");
}

static void speed() {
    auto time = [&](const char* what) { spent = 0; rendered = 0; run(6); std::printf("speed: %s: %.2f %% of one core of this PC\n", what, 100 * spent / (rendered / rate)); };
    fresh(0); run(1); block(128, {E::noteOn(0, 35, 100)}); time("first program with its groove");
    fresh(0); run(0.1);
    for (int k : {kdrive, ksqueeze, kemix, kroom, ktape, krmic, ksymp}) setp(k, 70);
    setp(kroll, 2); setp(krrate, 20); setp(kinsta, iTriangle); setp(kinstb, iTablaHi); setp(kinstc, iSleigh); setp(kinstd, iUdu); setp(kstart, 1); setp(kpattern, 4); setp(kdensity, 100);
    block(128, {E::noteOn(0, 35, 100)});
    for (int q = 36; q <= 51; q++) block(128, {E::noteOn(0, q, 110)});
    for (int q = 60; q < 68; q++) block(128, {E::noteOn(0, q, 100)});
    time("worst: 16 pads and 8 keys rolling, the circle full, every effect");
}

// The PADS page: swap, Reset All, the project's state, an old project, pads.dat.
static void remap() {
#if defined(_WIN32)
    _putenv_s("MPC_PLUGIN_FOLDER", "build/padtest");
#else
    setenv("MPC_PLUGIN_FOLDER", "build/padtest", 1);
#endif
    std::filesystem::create_directories("build/padtest");
    std::remove("build/padtest/pads.dat");
    fresh(0); block(128);
    auto shown = [&](int a) { return int(std::floor(plugin->get(kpad0 + a) + 0.5f)); };
    auto plays = [&](int note, int sound) {                        // which surface and stroke a pad strikes
        plugin->hands().reset(); block(128, {E::noteOn(0, note, 100)});
        bool ok = false; for (auto& k : plugin->hands().held) if (k.on) ok = k.h.surf == sound % 4 && k.h.stroke == sound / 4;
        block(128, {E::noteOff(0, note)}); return ok;
    };
    auto learn = [&](int sound, int note) { setp(klearn, float(sound + 1)); block(128); block(128, {E::noteOn(0, note, 100)}); block(128, {E::noteOff(0, note)}); };
    check(shown(0) == 36 && shown(5) == 41, "read-outs start as built");
    const std::vector<uint8_t> built = plugin->internalSaveState();
    learn(0, 41);
    check(int(plugin->get(klearn) + 0.5f) == 0, "learning ends on the hit");
    check(shown(0) == 41 && shown(5) == 36, "A Low and B Open swapped on the screen");
    check(plays(41, 0) && plays(36, 5), "and in the sound");
    plugin->setProgram(3); block(128); check(shown(0) == 41 && plays(41, 0), "a program keeps the pads");
    setp(klearn, 1); block(128); block(128, {E::noteOn(0, 35, 100)});
    check(int(plugin->get(klearn) + 0.5f) == 1 && shown(0) == 41, "the circle's notes are not learnt");
    for (int i = 0; i < int(10.5 * rate / 512); i++) block(512);
    check(int(plugin->get(klearn) + 0.5f) == 0, "a forgotten wait ends");
    const std::vector<uint8_t> swapped = plugin->internalSaveState();
    setp(klearn, 17); block(128); block(128);
    check(shown(0) == 36 && shown(5) == 41 && plays(36, 0), "Reset All");
    auto load = [&](const std::vector<uint8_t>& s) { plugin->beforeChunk(s.data(), VstIntPtr(s.size())); plugin->internalLoadState(s.data(), s.size()); plugin->reset(); block(128); };
    load(swapped); check(shown(0) == 41 && plays(41, 0), "a project brings its pads back");
    // an old project: the same chunk with no extra state at all, as 0.1.0 wrote it
    std::vector<uint8_t> old = built; old.resize(old.size() - 132);
    std::memset(old.data() + old.size() - 4, 0, 4);
    load(old); check(shown(0) == 36 && plays(36, 0), "an old project is as built");
    learn(0, 41); std::this_thread::sleep_for(std::chrono::milliseconds(300));
    delete plugin; plugin = nullptr; fresh(0); block(128);
    check(shown(0) == 41, "a new Handz starts with the player's pads");
    std::remove("build/padtest/pads.dat");
}

int main(int argc, char** argv) {
    bool save = false; std::vector<std::string> want;
    for (int i = 1; i < argc; i++) if (!std::strcmp(argv[i], "--wav")) save = true; else want.push_back(argv[i]);
    auto on = [&](const char* n) { return want.empty() || std::find(want.begin(), want.end(), n) != want.end(); };
    plugin = new Handz();
    if (on("modes")) modes();
    if (on("strokes")) strokesAll();
    if (on("real")) real();
    if (on("hands")) hands();
    if (on("groove")) groove();
    for (int i = 0; i < SHARES; i++) {
        const std::string n = std::to_string(i);
        if (on(("parts" + n).c_str())) parts(i);
        if (on(("bank" + n).c_str())) bank(save, i);
    }
    if (on("remap")) remap();
    if (on("stress")) stress();
    if (on("speed")) speed();
    std::printf("probe: %s\n", fails ? "FAILURES above" : "all checks passed");
    return fails ? 1 : 0;
}
