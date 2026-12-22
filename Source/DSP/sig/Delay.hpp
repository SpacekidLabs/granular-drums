// DELAY's engine, ported line for line from the plugin (../delay f6b99d4: src/engine.rs and its
// cut-down diode, src/diode.rs; its src/dsp.rs is the phaser's, so Rng, Biquad and coef come from
// Shared.hpp). tests/delay_match.cpp checks it against the Rust, bit for bit.
//
// Five modes: Tape (wow, flutter, record pre/de-emphasis around a soft saturation, Age to a worn
// machine with dropouts), BBD (a bucket-brigade chip with compander, Dark takes buckets away),
// Dub (band-passed hot loop with a leveller, Reverse switch), Reverse (chunks backwards,
// ping-pong) and Bounce (gaps falling like a dropped ball). ODD DIODE's diodes in the BBD, Dub
// and Reverse loops. Silence in, silence out.
#pragma once
#include "Shared.hpp"
#include <mutex>

namespace delay {

using phaser::TAU;
using phaser::PI;
using phaser::Rng;
using phaser::coef;
using phaser::Biquad;

inline float fract(float x) { return x - std::trunc(x); }

// ---------------------------------------------------------------- diode.rs

namespace diode {

static const float VT = 0.02585f;
static const float R = 2200.f;
static const float CAP = 4.7e-9f;

enum Kind { SILICON, GERMANIUM, LED };

inline void model(Kind k, float& is, float& n) {
	switch (k) {
		case SILICON: is = 2.52e-9f; n = 1.752f; break;
		case GERMANIUM: is = 2.0e-6f; n = 1.3f; break;
		default: is = 1.0e-18f; n = 1.9f; break;
	}
}
inline float knee(Kind k) {
	float is, n;
	model(k, is, n);
	return n * VT * std::log(1e-3f / is);
}

struct Pair {
	Kind up, down;
	float drive;
};
static const Pair SOFT = {GERMANIUM, GERMANIUM, 1.6f};
static const Pair LOPSIDED = {GERMANIUM, LED, 5.f};

struct Clipper {
	float v = 0.f;
	float process(float vin, const Pair& p, float dt) {
		float isP, nP, isN, nN;
		model(p.up, isP, nP);
		model(p.down, isN, nN);
		float vp = v;
		float rc = R * CAP;
		float x = vp;
		for (int k = 0; k < 8; k++) {
			float ep = std::exp(std::min(x / (nP * VT), 80.f));
			float en = std::exp(std::min(-x / (nN * VT), 80.f));
			float i = isP * (ep - 1.f) - isN * (en - 1.f);
			float di = isP * ep / (nP * VT) + isN * en / (nN * VT);
			float f = (x - vp) - dt * ((vin - x) / rc - i / CAP);
			float df = 1.f + dt * (1.f / rc + di / CAP);
			float step = f / df;
			x -= step;
			if (std::fabs(step) < 1e-7f) break;
		}
		if (!std::isfinite(x) || std::fabs(x) < 1e-20f) x = 0.f;
		v = x;
		return x;
	}
};

// process() for two channels side by side (Granular Drums), each with exactly its own steps.
inline void process2(Clipper& a, Clipper& b, const float vin[2], const Pair& p, float dt, float out[2]) {
	float isP, nP, isN, nN;
	model(p.up, isP, nP);
	model(p.down, isN, nN);
	const float nvP = nP * VT, nvN = nN * VT, rc = R * CAP;
	const float vp[2] = {a.v, b.v};
	float x[2] = {vp[0], vp[1]}, ep[2] = {1.f, 1.f}, en[2] = {1.f, 1.f};
	bool go[2] = {true, true};
	for (int it = 0; it < 8; it++) {
		for (int k = 0; k < 2; k++)
			if (go[k]) {
				ep[k] = std::exp(std::min(x[k] / nvP, 80.f));
				en[k] = std::exp(std::min(-x[k] / nvN, 80.f));
			}
		float step[2];
		for (int k = 0; k < 2; k++) {
			float i = isP * (ep[k] - 1.f) - isN * (en[k] - 1.f);
			float di = isP * ep[k] / nvP + isN * en[k] / nvN;
			float f = (x[k] - vp[k]) - dt * ((vin[k] - x[k]) / rc - i / CAP);
			float df = 1.f + dt * (1.f / rc + di / CAP);
			step[k] = f / df;
		}
		for (int k = 0; k < 2; k++)
			if (go[k]) {
				x[k] -= step[k];
				go[k] = !(std::fabs(step[k]) < 1e-7f);
			}
		if (!go[0] && !go[1]) break;
	}
	for (int k = 0; k < 2; k++)
		if (!std::isfinite(x[k]) || std::fabs(x[k]) < 1e-20f) x[k] = 0.f;
	a.v = out[0] = x[0];
	b.v = out[1] = x[1];
}

static const int OS = 4;
static const int TAPS = 16 * OS + 1;
static const int LATENCY = 16;
static const int HLEN = TAPS / OS + 1;

struct Oversampler {
	float h[TAPS];
	float hist[2 * HLEN] = {};
	int histPos = 0;
	float dn[2 * TAPS] = {};
	int downPos = 0;

	Oversampler() {
		double fc = 0.45 / OS;
		double mid = (TAPS - 1) / 2.0;
		double tau = 6.283185307179586476925286766559;
		double pi = 3.14159265358979323846264338327950288;
		double sum = 0.0;
		for (int i = 0; i < TAPS; i++) {
			double t = (double) i - mid;
			double sinc = t == 0.0 ? 2.0 * fc : std::sin(tau * fc * t) / (pi * t);
			double n = (double) (TAPS - 1);
			double w = 0.42 - 0.5 * std::cos(tau * (double) i / n) + 0.08 * std::cos(2.0 * tau * (double) i / n);
			h[i] = (float) (sinc * w);
			sum += sinc * w;
		}
		for (int i = 0; i < TAPS; i++) h[i] = (float) ((double) h[i] / sum);
	}
	void reset() {
		for (float& v : hist) v = 0.f;
		for (float& v : dn) v = 0.f;
	}
	void up(float x, float out[OS]) {
		int len = HLEN;
		histPos = histPos == 0 ? len - 1 : histPos - 1;
		hist[histPos] = x * (float) OS;
		hist[histPos + len] = x * (float) OS;
		const float* xs = hist + histPos;
		// A phase's terms one after the other
		for (int j = 0; j < OS; j++) out[j] = 0.f;
		for (int q = 0; q < HLEN; q++)
			for (int j = 0; j < OS; j++) {
				const int t = q * OS + j - (OS - 1);
				if (t < 0 || t >= TAPS) continue;
				out[j] = phaser::fused(out[j], h[t], xs[q]);
			}
	}
	void pushDown(const float x[OS]) {
		for (int k = 0; k < OS; k++) {
			downPos = downPos == 0 ? TAPS - 1 : downPos - 1;
			dn[downPos] = x[k];
			dn[downPos + TAPS] = x[k];
		}
	}
	static void down2(Oversampler& a, Oversampler& b, const float xa[OS], const float xb[OS], float out[2]) {
		a.pushDown(xa);
		b.pushDown(xb);
		const float* da = a.dn + a.downPos;
		const float* db = b.dn + b.downPos;
		float s[2] = {-0.f, -0.f};
		for (int i = 0; i < TAPS; i++) {
			s[0] = phaser::fused(s[0], a.h[i], da[i]);
			s[1] = phaser::fused(s[1], a.h[i], db[i]);
		}
		out[0] = s[0];
		out[1] = s[1];
	}
	float down(const float x[OS]) {
		pushDown(x);
		const float* d = dn + downPos;
		float s = -0.f; // Rust's f32 sum starts at -0.0
		for (int i = 0; i < TAPS; i++) s = phaser::fused(s, h[i], d[i]);
		return s;
	}
};

static const int STEPS = 8;

inline float driveFor(const Pair& p, float amount) { return std::max(p.drive * 2.f * amount, 0.05f); }

struct Calibration;

struct Stage {
	Oversampler os;
	Clipper clip;
	float dcX = 0.f, dcY = 0.f;
	float late[LATENCY] = {};
	int pos = 0;

	void reset() {
		os.reset();
		clip = Clipper();
		dcX = dcY = 0.f;
		for (float& v : late) v = 0.f;
	}
	static float normOf(const Pair& p) { return 1.f / (knee(p.up) + knee(p.down)); }
	float raw(float x, const Pair& p, float norm, float drive, float dt) {
		float hi[OS];
		os.up(x, hi);
		float out[OS];
		for (int k = 0; k < OS; k++) out[k] = clip.process(hi[k] * drive * 0.5f, p, dt) * norm;
		return os.down(out);
	}
	inline float run(float x, const Calibration& cal, float amount, float sr, float dcR);
	static inline void run2(Stage& a, Stage& b, float y[2], const Calibration& cal, float amount, float sr, float dcR);
};

struct Calibration {
	Pair pair;
	float norm;
	float gain[STEPS + 1];
	Calibration() : pair(SOFT), norm(Stage::normOf(SOFT)) {
		for (float& g : gain) g = 1.f;
	}
	Calibration(const Pair& p, float sr) : pair(p), norm(Stage::normOf(p)) {
		for (float& g : gain) g = 1.f;
		for (int k = 1; k <= STEPS; k++) {
			float drive = driveFor(pair, (float) k / (float) STEPS);
			Stage* s = new Stage();
			size_t n = (size_t) (sr * 0.08f);
			float a = 0.f, b = 0.f;
			for (size_t t = 0; t < n + LATENCY; t++) {
				float x = 0.0316f * std::sin(TAU * 1000.f * (float) t / sr);
				float y = s->raw(x, pair, norm, drive, 1.f / (sr * (float) OS));
				if (t >= n / 2 + LATENCY) {
					float xi = 0.0316f * std::sin(TAU * 1000.f * (float) (t - LATENCY) / sr);
					a += xi * xi;
					b += y * y;
				}
			}
			delete s;
			gain[k] = std::sqrt(a / std::max(b, 1e-20f));
		}
		gain[0] = gain[1];
	}
	float makeUp(float amount) const {
		float p = std::min(std::max(amount, 0.f), 1.f) * (float) STEPS;
		int i = std::min((int) p, STEPS - 1);
		float f = p - (float) i;
		return gain[i] + (gain[i + 1] - gain[i]) * f;
	}
};

inline float Stage::run(float x, const Calibration& cal, float amount, float sr, float dcR) {
	float clean = late[pos];
	late[pos] = x;
	pos = (pos + 1) % LATENCY;
	if (amount <= 0.f) {
		if (clip.v != 0.f || dcY != 0.f) {
			os.reset();
			clip = Clipper();
			dcX = dcY = 0.f;
		}
		return clean;
	}
	float w = raw(x, cal.pair, cal.norm, driveFor(cal.pair, amount), 1.f / (sr * (float) OS)) * cal.makeUp(amount);
	float b = w - dcX + dcR * dcY;
	dcX = w;
	dcY = std::fabs(b) < 1e-20f ? 0.f : b;
	float m = std::min(std::max(amount * 10.f, 0.f), 1.f);
	return clean + (b - clean) * m;
}

// run() for two channels side by side: the same samples.
inline void Stage::run2(Stage& a, Stage& b, float y[2], const Calibration& cal, float amount, float sr, float dcR) {
	if (amount <= 0.f) {
		y[0] = a.run(y[0], cal, amount, sr, dcR);
		y[1] = b.run(y[1], cal, amount, sr, dcR);
		return;
	}
	const float drive = driveFor(cal.pair, amount), dt = 1.f / (sr * (float) OS), up = cal.makeUp(amount), m = std::min(std::max(amount * 10.f, 0.f), 1.f);
	Stage* st[2] = {&a, &b};
	float hi[2][OS], out[2][OS], w[2];
	a.os.up(y[0], hi[0]);
	b.os.up(y[1], hi[1]);
	for (int k = 0; k < OS; k++) {
		const float vin[2] = {hi[0][k] * drive * 0.5f, hi[1][k] * drive * 0.5f};
		float v[2];
		process2(a.clip, b.clip, vin, cal.pair, dt, v);
		out[0][k] = v[0] * cal.norm;
		out[1][k] = v[1] * cal.norm;
	}
	Oversampler::down2(a.os, b.os, out[0], out[1], w);
	for (int k = 0; k < 2; k++) {
		Stage& s = *st[k];
		float clean = s.late[s.pos];
		s.late[s.pos] = y[k];
		s.pos = (s.pos + 1) % LATENCY;
		float wet = w[k] * up;
		float bb = wet - s.dcX + dcR * s.dcY;
		s.dcX = wet;
		s.dcY = std::fabs(bb) < 1e-20f ? 0.f : bb;
		y[k] = clean + (bb - clean) * m;
	}
}

// Worked out once per sample rate (as the plugin's cache).
inline void calibrations(float sr, Calibration& soft, Calibration& lopsided) {
	static std::mutex lock;
	static std::vector<std::pair<float, std::pair<Calibration, Calibration>>> cache;
	std::lock_guard<std::mutex> g(lock);
	for (auto& e : cache)
		if (e.first == sr) {
			soft = e.second.first;
			lopsided = e.second.second;
			return;
		}
	soft = Calibration(SOFT, sr);
	lopsided = Calibration(LOPSIDED, sr);
	cache.push_back({sr, {soft, lopsided}});
}

} // namespace diode

// ---------------------------------------------------------------- engine.rs

static const float MAX_SECONDS = 6.f;
static const float MAX_TIME = 2.f;
static const float MAX_CHUNK = 1.f;
static const int MAX_BOUNCES = 24;
static const float BRIGHT_STAGES = 16384.f;
static const float DARK_STAGES = 4096.f;
static const int MAX_BUCKETS = 8192;

enum Mode { TAPE, BBD, DUB, REVERSE, BOUNCE };

struct Controls {
	Mode mode = TAPE;
	float time = 0.281f;
	float feedback = 0.6f;
	float tone = 16000.f;
	float width = 0.5f;
	float mix = 0.35f;
	float age = 0.f;
	float wow = 0.3f;
	float dark = 0.f;
	float drive = 0.35f;
	float heat = 0.8f;
	float band = 1200.f;
	bool dubReverse = false;
	float chunk = 0.375f;
	float fall = 0.78f;
	int bounces = 14;
	float diode = 0.5f;
};

inline float stagesFor(float dark) { return BRIGHT_STAGES * std::pow(2.f, -2.f * std::min(std::max(dark, 0.f), 1.f)); }
inline float lerp(float a, float b, float t) { return a + (b - a) * std::min(std::max(t, 0.f), 1.f); }

struct Line {
	phaser::Zeroed buf;
	size_t mask = 0, w = 0;
	void init(size_t len) {
		size_t n = phaser::nextPow2(len);
		buf.init(n);
		mask = n - 1;
		w = 0;
	}
	void push(float v) {
		if (std::fabs(v) < 1e-20f || !std::isfinite(v)) v = 0.f;
		buf.write(w, v);
		w = (w + 1) & mask;
	}
	float read(float d) const {
		d = std::min(std::max(d, 1.f), (float) (mask - 3));
		float pos = (float) w - d;
		float fi = std::floor(pos);
		float f = pos - fi;
		ptrdiff_t i = (ptrdiff_t) fi;
		auto at = [&](ptrdiff_t k) { return buf[((size_t) (i + k)) & mask]; };
		float xm = at(-1), x0 = at(0), x1 = at(1), x2 = at(2);
		float c1 = 0.5f * (x1 - xm);
		float c2 = xm - 2.5f * x0 + 2.f * x1 - 0.5f * x2;
		float c3 = 0.5f * (x2 - xm) + 1.5f * (x0 - x1);
		return ((c3 * f + c2) * f + c1) * f + x0;
	}
	void clear() { buf.clear(w); }
};

inline float lncosh(float x) {
	float a = std::fabs(x);
	return a + std::log1p(std::exp(-2.f * a)) - 0.693147180559945309417f;
}

struct Sat {
	float u1 = 0.f;
	float run(float x, float drive) {
		float u = x * drive;
		float d = u - u1;
		float y = std::fabs(d) < 1e-3f ? std::tanh(0.5f * (u + u1)) : (lncosh(u) - lncosh(u1)) / d;
		u1 = u;
		return y / drive;
	}
};

struct Wobble {
	float ph[3], rate[3];
	float n = 0.f, n2 = 0.f;
	Rng rng;
	Wobble() {}
	Wobble(float base, uint32_t seed) : rng(seed) {
		ph[0] = std::fmod(0.1f * (float) seed, 1.f);
		ph[1] = 0.37f;
		ph[2] = 0.71f;
		setRate(base);
	}
	void setRate(float base) {
		rate[0] = base;
		rate[1] = base * 1.618f;
		rate[2] = base * 0.47f;
	}
	float next(float sr) {
		const float wts[3] = {0.5f, 0.25f, 0.25f};
		float s = 0.f;
		for (int k = 0; k < 3; k++) {
			ph[k] = fract(ph[k] + rate[k] / sr);
			s += wts[k] * std::sin(TAU * ph[k]);
		}
		float a = TAU * rate[0] * 2.f / sr;
		n += (rng.bipolar() - n) * a;
		n2 += (n - n2) * a;
		return s * 0.75f + n2 * 6.f;
	}
};

struct OnePole {
	float a = 0.f, y = 0.f;
	void set(float sr, float f) { a = 1.f - std::exp(-TAU * std::min(f, sr * 0.49f) / sr); }
	float run(float x) {
		y += (x - y) * a;
		return y;
	}
};

struct Lp4 {
	Biquad b[2];
	void set(float sr, float f) {
		b[0].set(phaser::LP, sr, f, 0.541f, 0.f);
		b[1].set(phaser::LP, sr, f, 1.307f, 0.f);
	}
	float run(float x) { return b[1].run(b[0].run(x)); }
	void reset() {
		b[0].reset();
		b[1].reset();
	}
};

struct Bbd {
	std::vector<float> buckets;
	int n = MAX_BUCKETS, p = 0;
	float phase = 0.f, prev = 0.f, held = 0.f;
	Lp4 inp, out;
	float ein = 0.f, eout = 0.f, envA = 0.f;
	Sat sat;
	void init(float sr) {
		buckets.assign(MAX_BUCKETS, 0.f);
		envA = coef(sr, 0.012f);
	}
	void set(float sr, float stages, float cutoff) {
		n = std::min(std::max((int) (size_t) (stages / 2.f), 32), MAX_BUCKETS);
		if (p >= n) p = 0;
		inp.set(sr, cutoff);
		out.set(sr, cutoff);
	}
	float run(float x, float step, float drive) {
		float v = inp.run(x);
		ein += (v * v - ein) * envA;
		float squash = std::sqrt(std::sqrt(ein) + 1e-3f);
		float comp = v / squash;
		phase += step;
		int ticks = 0;
		while (phase >= 1.f) {
			phase -= 1.f;
			ticks++;
			if (ticks <= 64) {
				prev = held;
				held = buckets[p];
				buckets[p] = sat.run(comp, drive);
				p++;
				if (p >= n) p = 0;
			}
		}
		float b = prev + (held - prev) * std::min(phase, 1.f);
		eout += (b * b - eout) * envA;
		return out.run(b * std::sqrt(eout));
	}
	void clear() {
		std::fill(buckets.begin(), buckets.end(), 0.f);
		prev = held = phase = ein = eout = 0.f;
		sat = Sat();
		inp.reset();
		out.reset();
	}
};

struct Chan {
	Line line;
	float d = 0.f, rev = 0.f, fb = 0.f;
	Biquad play, hp, bump, pre, de;
	Sat sat, sat2;
	Wobble wow, flutter;
	float drop = 1.f, dropTo = 1.f;
	uint32_t dropLeft = 0;
	Bbd bbd;
	Biquad bandHp, bandLp;
	float level = 0.f;
	OnePole lp1, hp1;
	diode::Stage dio;

	void init(float sr, uint32_t side) {
		line.init((size_t) (MAX_SECONDS * sr) + 16);
		wow = Wobble(0.55f, 11 + side);
		flutter = Wobble(6.3f, 23 + side);
		bbd.init(sr);
	}
	void clear() {
		line.clear();
		bbd.clear();
		for (Biquad* f : {&play, &hp, &bump, &pre, &de, &bandHp, &bandLp}) f->reset();
		sat = Sat();
		sat2 = Sat();
		rev = fb = 0.f;
		drop = dropTo = 1.f;
		dropLeft = 0;
		level = 0.f;
		lp1.y = 0.f;
		hp1.y = 0.f;
		dio.reset();
	}
	float reversed(float base, float chunk) {
		float y = 0.f;
		for (int h = 0; h < 2; h++) {
			float ph = fract(rev + 0.5f * (float) h);
			float w = std::sin(PI * ph);
			y += w * w * line.read(base + 2.f * ph * chunk);
		}
		rev = fract(rev + 1.f / std::max(chunk, 16.f));
		return y;
	}
};

struct Engine {
	float sr;
	Chan ch[2];
	Rng rng{0x5EEDu};
	Mode active = TAPE;
	float fade = 1.f, fadeStep, glide, levelA, stages = BRIGHT_STAGES;
	diode::Calibration soft, lopsided;
	float dcR;

	explicit Engine(float sr_) : sr(sr_) {
		diode::calibrations(sr, soft, lopsided);
		ch[0].init(sr, 0);
		ch[1].init(sr, 1);
		fadeStep = 1.f / (0.012f * sr);
		glide = coef(sr, 0.07f);
		levelA = coef(sr, 0.08f);
		dcR = 1.f - TAU * 10.f / sr;
	}

	void setMode(Mode m) {
		active = m;
		fade = 1.f;
	}

	void reset() {
		for (Chan& c : ch) {
			c.clear();
			c.d = 0.f;
		}
	}

	// Granular Drums: every number here comes from these alone, and nothing else changes them
	float prepared[6] = {-1.f, -1.f, -1.f, -1.f, -1.f, -1.f};
	Mode preparedMode = TAPE;
	void prepare(const Controls& c) {
		const float knobs[6] = {c.time, c.tone, c.age, c.dark, c.band, 0.f};
		if (active == preparedMode && std::equal(knobs, knobs + 6, prepared)) return;
		std::copy(knobs, knobs + 6, prepared);
		preparedMode = active;
		float tone = std::min(std::max(c.tone, 200.f), sr * 0.45f);
		float cut = std::min(std::min(lerp(13000.f, 5200.f, c.age), tone), sr * 0.45f);
		stages = stagesFor(c.dark);
		float clock = stages / (2.f * std::max(c.time, 0.01f));
		float bbdCut = std::max(std::min(std::min(lerp(11000.f, 4000.f, c.dark), clock * 0.45f), tone), 200.f);
		float wowRate = lerp(0.55f, 0.42f, c.age);
		for (Chan& h : ch) {
			h.play.set(phaser::LP, sr, cut, 0.5f, 0.f);
			h.hp.set(phaser::HP, sr, 85.f, 0.6f, 0.f);
			h.bump.set(phaser::PEAK, sr, 110.f, 1.f, 1.2f);
			h.pre.set(phaser::PEAK, sr, 4500.f, 0.5f, 6.f);
			h.de.set(phaser::PEAK, sr, 4500.f, 0.5f, -6.f);
			h.wow.setRate(wowRate);
			h.bbd.set(sr, stages, bbdCut);
			h.bandHp.set(phaser::HP, sr, c.band / 1.8f, 0.707f, 0.f);
			h.bandLp.set(phaser::LP, sr, std::min(c.band * 1.8f, tone), 0.707f, 0.f);
			switch (active) {
				case BOUNCE:
					h.lp1.set(sr, tone * 0.56f);
					h.hp1.set(sr, 100.f);
					break;
				case DUB:
					h.lp1.set(sr, std::min(c.band * 2.3f, tone));
					h.hp1.set(sr, c.band / 2.4f);
					break;
				default:
					h.lp1.set(sr, c.tone >= 15900.f ? sr : tone);
					h.hp1.set(sr, 40.f);
					break;
			}
		}
	}

	void process(const float* x, int n, const Controls& c, float* out) {
		if (c.mode != active) {
			fade -= fadeStep;
			if (fade <= 0.f) {
				fade = 0.f;
				active = c.mode;
				for (Chan& h : ch) h.clear();
				prepare(c);
			}
		}
		else if (fade < 1.f)
			fade = std::min(fade + fadeStep, 1.f);

		n = std::min(std::max(n, 1), 2);
		float base = std::max(std::min(std::max(c.time, 0.001f), MAX_TIME) * sr, 2.f);
		float target[2] = {base, base * (1.f + 0.025f * c.width)};
		float mid = n == 2 ? 0.5f * (x[0] + x[1]) : x[0];
		float wet[2] = {0.f, 0.f};
		bool pingPong = active == REVERSE || (active == DUB && c.dubReverse);
		const float lat = (float) diode::LATENCY;

		if (active == BOUNCE) {
			Chan& h = ch[0];
			if (h.d < 1.f) h.d = base;
			h.d += (base - h.d) * glide;
			h.line.push(mid);
			float g0 = 0.6f + 0.35f * c.feedback;
			float maxD = (MAX_SECONDS - 0.01f) * sr;
			float off = 0.f, gap = h.d, g = 0.78f;
			int nb = std::min(c.bounces, MAX_BOUNCES);
			for (int k = 0; k < nb; k++) {
				off += gap;
				if (off >= maxD) break;
				gap *= c.fall;
				float v = h.line.read(off) * g;
				g *= g0;
				float pan = std::min(std::max(0.5f + 0.9f * std::min(c.width, 1.f) * std::sin((float) k * 1.3f), 0.05f), 0.95f);
				wet[0] += v * (1.f - pan) * 2.f;
				wet[1] += v * pan * 2.f;
			}
			for (int i = 0; i < 2; i++) {
				Chan& hh = ch[i];
				float l = hh.lp1.run(wet[i]);
				wet[i] = l - hh.hp1.run(l);
			}
			if (n == 1) wet[0] = 0.5f * (wet[0] + wet[1]);
		}
		else if (pingPong) {
			bool dub = active == DUB;
			float fb = dub ? lerp(c.feedback, 0.97f, c.heat * 0.85f) : std::min(c.feedback, 0.95f);
			float y[2] = {0.f, 0.f};
			for (int i = 0; i < 2; i++) {
				Chan& h = ch[i];
				if (h.d < 1.f) h.d = base;
				h.d += (base - h.d) * glide;
				float chunk = dub ? h.d : std::min(std::max(c.chunk, 0.02f), MAX_CHUNK) * sr;
				float raw = h.reversed(std::max(h.d - chunk - lat, 2.f), chunk);
				if (dub) {
					float l = h.lp1.run(raw);
					float b = l - h.hp1.run(l);
					float s = h.sat.run(b, 1.f + 1.5f * c.heat);
					h.level += (s * s - h.level) * levelA;
					float lv = std::sqrt(h.level);
					y[i] = s * (lv > 0.25f ? std::max(0.25f / lv, 0.3f) : 1.f);
				}
				else {
					float l = h.lp1.run(raw);
					y[i] = l - h.hp1.run(l);
				}
			}
			diode::Stage::run2(ch[0].dio, ch[1].dio, y, lopsided, c.diode, sr, dcR);
			ch[0].line.push(mid + fb * y[1]);
			ch[1].line.push(fb * y[0]);
			float gain = dub ? 1.f + 0.6f * c.heat : 1.f;
			float cross = 0.7f * (1.f - std::min(c.width, 1.f));
			wet[0] = (y[0] + cross * y[1]) * gain;
			wet[1] = (y[1] + cross * y[0]) * gain;
			if (n == 1) wet[0] = 0.5f * (wet[0] + wet[1]);
		}
		else {
			for (int i = 0; i < n; i++) {
				Chan& h = ch[i];
				if (h.d < 1.f) h.d = target[i];
				h.d += (target[i] - h.d) * glide;
				float input = x[i];
				float y;
				if (active == TAPE) {
					float m = sr * ((0.00035f + 0.0008f * c.age) * c.wow * 2.f * h.wow.next(sr) + (0.00003f + 0.00009f * c.age) * h.flutter.next(sr));
					y = h.line.read(h.d + m);
					float p = h.play.run(y);
					float hh = h.hp.run(p);
					y = h.bump.run(hh);
					if (h.dropLeft > 0)
						h.dropLeft--;
					else if (h.dropTo < 1.f)
						h.dropTo = 1.f;
					else if (c.age > 0.3f && rng.uniform() < (c.age - 0.3f) * (c.age - 0.3f) * 3.f / sr) {
						h.dropTo = 1.f - 0.7f * rng.uniform();
						h.dropLeft = (uint32_t) (sr * rng.range(0.025f, 0.13f));
					}
					h.drop += (h.dropTo - h.drop) * 0.003f;
					y *= h.drop;
					float drive = lerp(1.1f, 1.3f, c.age) + 2.2f * c.age;
					float pre = h.pre.run(input + std::min(c.feedback, 0.98f) * y);
					float s = h.sat.run(pre, drive);
					h.line.push(h.de.run(s));
				}
				else if (active == BBD) {
					float step = stages / (2.f * std::max(h.d - lat, 1.f));
					float yy = h.bbd.run(input + std::min(c.feedback, 0.98f) * h.fb, step, 0.6f + 1.2f * c.drive);
					float l = h.lp1.run(yy);
					y = l - h.hp1.run(l);
				}
				else { // DUB
					float m = sr * 0.00015f * h.wow.next(sr);
					float raw = h.line.read(std::max(h.d - lat, 2.f) + m);
					float a = h.bandHp.run(raw);
					float b = h.bandLp.run(a);
					y = h.sat.run(b, 1.f + 1.5f * c.heat);
					h.level += (y * y - h.level) * levelA;
					float lv = std::sqrt(h.level);
					if (lv > 0.25f) y *= std::max(0.25f / lv, 0.3f);
				}
				wet[i] = y;
			}
			// The channels don't hear each other, so their diodes can go side by side (Granular Drums)
			if (active == BBD || active == DUB) {
				const diode::Calibration& cal = active == BBD ? soft : lopsided;
				if (n == 2) diode::Stage::run2(ch[0].dio, ch[1].dio, wet, cal, c.diode, sr, dcR);
				else wet[0] = ch[0].dio.run(wet[0], cal, c.diode, sr, dcR);
				for (int i = 0; i < n; i++) {
					Chan& h = ch[i];
					if (active == BBD)
						h.fb = h.sat2.run(wet[i], 1.f + c.drive);
					else {
						float fb = lerp(c.feedback, 0.995f, c.heat * 0.85f);
						h.line.push(x[i] + fb * wet[i]);
						wet[i] = wet[i] * (1.f + 0.6f * c.heat);
					}
				}
			}
			if (n == 2) {
				float m = 0.5f * (wet[0] + wet[1]);
				float s = 0.5f * (wet[0] - wet[1]) * 2.f * c.width;
				wet[0] = m + s;
				wet[1] = m - s;
			}
		}

		float mix = std::min(std::max(c.mix, 0.f), 1.f);
		out[0] = out[1] = 0.f;
		for (int i = 0; i < n; i++) out[i] = x[i] * (1.f - mix) + wet[i] * mix * fade;
	}
};

} // namespace delay
