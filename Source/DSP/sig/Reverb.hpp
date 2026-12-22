// REVERB's engine, ported from the plugin (~/Documents/reverb, bec1fc0): src/reverb.rs (the seven
// modes), src/engine.rs (pre-delay, mode crossfade, polish EQ, Duck, Mix), src/wet.rs (Drive: ODD
// DIODE on the tail) and src/comp.rs (the tail compressor). Matches the plugin bit for bit at the
// same settings (tests/reverb-ref, tests/reverb_match.cpp).
//
// The plugin always runs Rich::SIGNATURE, Polish {soft early, no smooth, eq, Duck switch} and
// SpringFix::ALL (lib.rs `controls`), so those are fixed here and the unused branches (Polish
// smooth, the plainer 0.0.1 sound) are left out.
#pragma once
#include <cmath>
#include <cstdint>
#include <vector>
#include "Shared.hpp"
#include "OddDiode.hpp"

namespace reverb {

using phaser::Biquad;
using phaser::Rng;
using phaser::TAU;

static const float REF_SR = 48000.f;
static const int MAX_LINES = 16;
// Rich::SIGNATURE
static const bool DENSE = true;
static const float LUSH = 3.f;
static const float WARM = 2.f;
static const bool FRONT = true;

// ---------------------------------------------------------------- building blocks

struct Delay {
	phaser::Zeroed buf;
	size_t mask = 0, w = 0;
	Delay() {}
	explicit Delay(size_t max) { init(max); }
	void init(size_t max) {
		size_t n = phaser::nextPow2(max + 4);
		buf.init(n);
		mask = n - 1;
		w = 0;
	}
	void reset() { buf.clear(w); }
	size_t maxTap() const { return mask - 2; }
	void push(float x) {
		buf.write(w, x);
		w = (w + 1) & mask;
	}
	float tap(size_t d) const { return buf[(w - d) & mask]; }
	float frac(float d) const {
		d = std::min(std::max(d, 1.f), (float) (mask - 2));
		size_t i = (size_t) d;
		float f = d - (float) i;
		float a = tap(i);
		return a + (tap(i + 1) - a) * f;
	}
	// The same, `ahead` pushes from now; d must reach further back than that
	float tapAhead(size_t d, size_t ahead) const { return buf[(w + ahead - d) & mask]; }
	float fracAhead(float d, size_t ahead) const {
		d = std::min(std::max(d, 1.f), (float) (mask - 2));
		size_t i = (size_t) d;
		float f = d - (float) i;
		float a = tapAhead(i, ahead);
		return a + (tapAhead(i + 1, ahead) - a) * f;
	}
};

struct Allpass {
	Delay d;
	size_t len = 1;
	float g = 0.f;
	Allpass() {}
	Allpass(size_t max, size_t l, float gg) { init(max, l, gg); }
	void init(size_t max, size_t l, float gg) {
		d.init(max);
		len = std::min(std::max(l, (size_t) 1), d.maxTap());
		g = gg;
	}
	void set(size_t l, float gg) {
		len = std::min(std::max(l, (size_t) 1), d.maxTap());
		g = gg;
	}
	void reset() { d.reset(); }
	float run(float x) {
		float v = d.tap(len);
		float w = x + g * v;
		d.push(w);
		return v - g * w;
	}
};

struct Osc {
	float c = 1.f, s = 0.f, dc = 1.f, ds = 0.f;
	Osc() {}
	explicit Osc(float phase) : c(std::cos(phase)), s(std::sin(phase)) {}
	void setRate(float hz, float sr) {
		float w = TAU * hz / sr;
		dc = std::cos(w);
		ds = std::sin(w);
	}
	float next() {
		float out = s;
		float c2 = c * dc - s * ds, s2 = s * dc + c * ds;
		c = c2;
		s = s2;
		return out;
	}
	void renorm() {
		float m = std::max(std::sqrt(c * c + s * s), 1e-9f);
		c /= m;
		s /= m;
	}
};

inline std::vector<float> primesBetween(float lo, float hi, int n) {
	std::vector<uint32_t> ps;
	for (uint32_t p = (uint32_t) lo; p < (uint32_t) hi; p++) {
		bool prime = p > 1;
		for (uint32_t k = 2; prime && k * k <= p; k++)
			if (p % k == 0) prime = false;
		if (prime) ps.push_back(p);
	}
	std::vector<float> out;
	for (int i = 0; i < n; i++) {
		float g = n > 1 ? std::pow((float) ps.size(), (float) i / (float) (n - 1)) : 1.f;
		size_t idx = std::min(std::max((size_t) std::round(g), (size_t) 1), ps.size()) - 1;
		out.push_back((float) ps[idx]);
	}
	return out;
}

// Householder FDN, per-line damping, chorus, breathing walls (always Rich::SIGNATURE here).
struct Fdn {
	int n;
	std::vector<Delay> lines;
	float base[MAX_LINES] = {}, lp[MAX_LINES] = {}, gain[MAX_LINES] = {}, v[MAX_LINES] = {};
	Osc osc[MAX_LINES], osc2[MAX_LINES];
	std::vector<Allpass> inner;
	float lo[MAX_LINES] = {}, gainLo[MAX_LINES] = {};
	float loC, dampA = 0.f;
	float modDepth = 0.f, size = 1.f, breath = 0.f;
	Osc breathOsc{0.f};
	float sr;

	Fdn(float sr_, int n_, float loS, float hiS, float maxScale) : n(n_), sr(sr_) {
		std::vector<float> ps = primesBetween(loS * REF_SR, hiS * REF_SR, n);
		for (int i = 0; i < n; i++) base[i] = ps[i] * sr / REF_SR;
		float longest = 0.f;
		for (int i = 0; i < n; i++) longest = std::max(longest, base[i]);
		size_t max = (size_t) (longest * maxScale + 40.f * sr / REF_SR) + 4;
		for (int i = 0; i < MAX_LINES; i++) {
			osc[i] = Osc((float) i * 2.399f);
			osc2[i] = Osc((float) i * 1.13f + 0.5f);
		}
		inner.resize(n);
		for (int i = 0; i < n; i++) {
			size_t len = (size_t) (base[i] * 0.23f);
			inner[i].init(len + 2, len, 0.5f);
		}
		lines.resize(n);
		for (int i = 0; i < n; i++) lines[i].init(max);
		loC = 1.f - std::exp(-TAU * 300.f / sr);
	}
	void reset() {
		for (auto& l : lines) l.reset();
		for (auto& a : inner) a.reset();
		for (int i = 0; i < MAX_LINES; i++) lp[i] = lo[i] = 0.f;
	}
	float prepared[5] = {-1.f, -1.f, -1.f, -1.f, -1.f}; // what the numbers below were worked out for
	void prepare(float rt60, float dampHz, float modHz, float breathHz) {
		const float now[5] = {rt60, dampHz, modHz, breathHz, size};
		if (std::equal(now, now + 5, prepared)) {
			for (int i = 0; i < n; i++) {
				osc[i].renorm();
				osc2[i].renorm();
			}
			breathOsc.renorm();
			return;
		}
		std::copy(now, now + 5, prepared);
		float rt = std::max(rt60, 0.05f) * sr;
		for (int i = 0; i < n; i++) {
			gain[i] = std::pow(10.f, -3.f * base[i] * size / rt);
			gainLo[i] = std::min(std::pow(10.f, -3.f * base[i] * size / (rt * std::max(WARM, 0.2f))), 0.9995f);
			float r = modHz * (0.7f + 0.6f * (float) i / (float) (std::max(n, 2) - 1));
			osc[i].setRate(r, sr);
			osc[i].renorm();
			osc2[i].setRate(r * 0.37f + 0.05f, sr);
			osc2[i].renorm();
		}
		breathOsc.setRate(breathHz, sr);
		breathOsc.renorm();
		dampA = std::exp(-TAU * std::min(dampHz, sr * 0.45f) / sr);
	}
	void run(float x, float o[2]) {
		float sc = size * (1.f + breath * breathOsc.next());
		float a = dampA;
		float m1 = modDepth * LUSH, m2 = modDepth * 0.7f * std::max(LUSH - 1.f, 0.f);
		float s = 0.f;
		for (int i = 0; i < n; i++) {
			float o1 = osc[i].next();
			float o2 = osc2[i].next();
			float d = base[i] * sc + m1 * o1 + m2 * o2;
			float y = lines[i].frac(d);
			lp[i] = (1.f - a) * y + a * lp[i];
			y = DENSE ? inner[i].run(lp[i]) : lp[i];
			lo[i] += loC * (y - lo[i]);
			v[i] = (y - lo[i]) * gain[i] + lo[i] * gainLo[i];
			s += v[i];
		}
		s *= 2.f / (float) n;
		float l = 0.f, r = 0.f;
		for (int i = 0; i < n; i++) {
			float sign = i % 2 == 1 ? -1.f : 1.f;
			lines[i].push(v[i] - s + sign * x * 0.5f);
			float outSign = (i / 2) % 2 == 1 ? -1.f : 1.f;
			if (i % 2 == 0) l += v[i] * outSign;
			else r += v[i] * outSign;
		}
		o[0] = l;
		o[1] = r;
	}
};

// Early reflections: 18 seeded taps (and their echo 0.7 ms later on the other side), soft.
struct Early {
	Delay d;
	float tT[18], tG[18];
	bool tLeft[18];
	size_t atA[18], atB[18];
	float sr;
	bool soft = false;
	float air[2] = {};
	float airA;
	Allpass smear[2][2];

	Early(float sr_, float maxScale) : sr(sr_) {
		Rng rng(0x5eed0001u);
		for (int k = 0; k < 18; k++) {
			float s = rng.range(0.004f, 0.075f);
			float sign = rng.chance(0.5f) ? -1.f : 1.f;
			tT[k] = s;
			tG[k] = 0.8f * (1.f - s / 0.08f) * sign;
			tLeft[k] = k % 2 == 1;
		}
		d.init((size_t) ((0.08f * maxScale + 0.002f) * sr) + 4);
		airA = std::exp(-TAU * 5500.f / sr);
		float ts[2][2] = {{0.0011f, 0.0023f}, {0.0013f, 0.0029f}};
		for (int c = 0; c < 2; c++)
			for (int j = 0; j < 2; j++) smear[c][j].init((size_t) (ts[c][j] * sr) + 2, (size_t) (ts[c][j] * sr), 0.6f);
		setSize(1.f);
	}
	void reset() {
		d.reset();
		air[0] = air[1] = 0.f;
		for (auto& c : smear)
			for (auto& a : c) a.reset();
	}
	float sizeNow = -1.f;
	void setSize(float size) {
		if (size == sizeNow) return;
		sizeNow = size;
		for (int k = 0; k < 18; k++) {
			size_t dd = std::max((size_t) (tT[k] * size * sr), (size_t) 1);
			atA[k] = dd;
			atB[k] = dd + (size_t) (0.0007f * sr);
		}
	}
	void run(float x, float o[2]) {
		d.push(x);
		o[0] = o[1] = 0.f;
		for (int k = 0; k < 18; k++) {
			int main = tLeft[k] ? 0 : 1, other = 1 - main;
			o[main] += tG[k] * d.tap(atA[k]);
			o[other] += 0.5f * tG[k] * d.tap(atB[k]);
		}
		if (soft) {
			for (int c = 0; c < 2; c++) {
				air[c] = (1.f - airA) * o[c] + airA * air[c];
				float y = air[c];
				for (auto& a : smear[c]) y = a.run(y);
				o[c] = y * 1.25f;
			}
		}
	}
};

// One spring: stretched allpass chirps in a loop, high chirps in a shorter, quieter loop.
struct Spring {
	float aLf = -0.6f;
	Biquad lp;
	Delay looped;
	float td, gLf = -0.75f;
	Delay loop2;
	size_t d2;
	float gHf, drift = 0.f, wob;
	Rng rng;
	float sr, fc;
	float hfLp = 0.f, hfA = 0.f, hfMix = 0.12f;
	bool cleanIn = false;

	Spring(float sr_, float td_, float gHf_, float tdHf, float fc_, float wob_, uint32_t seed) : gHf(gHf_), wob(wob_), rng(seed), sr(sr_), fc(fc_) {
		lp = Biquad(phaser::LP, sr, fc, 0.8f, 0.f);
		looped.init((size_t) ((td_ * sr) + 60.f));
		td = td_ * sr;
		loop2.init((size_t) (tdHf * sr) + 4);
		d2 = std::max((size_t) (tdHf * sr), (size_t) 1);
	}
	void setHf(float dampHz /* 0 = none */, float mix) {
		hfA = dampHz > 0.f ? std::exp(-TAU * dampHz / sr) : 0.f;
		hfMix = mix;
	}
	void reset() {
		hfLp = 0.f;
		looped.reset();
		loop2.reset();
		lp.reset();
		drift = 0.f;
	}
	void setTone(float tone) { lp.set(phaser::LP, sr, std::min(std::max(fc * tone, 1200.f), 9000.f), 0.8f, 0.f); }
	void setDecay(float rt60) { gLf = -std::min(std::pow(10.f, -3.f * td / (std::max(rt60, 0.05f) * sr)), 0.9f); }
};

// The springs of a tank, alike but for their lengths. Granular Drums: their chains of allpasses, by far
// the longest work here, run side by side, and four frames at a time: a low chain hears itself k frames
// back and the loops are far longer, so those frames don't wait for each other. Each spring's samples
// are the ones it made alone.
struct SpringBank {
	static const int LANES = 4, FRAMES = 4;
	std::vector<Spring> springs;
	size_t k, mLf, mHf, p = 0;
	float aHf;
	std::vector<float> xs, ys, st; // a lane for each spring

	SpringBank(float sr, int k_, int mLf_, float aHf_, int mHf_) : k(std::max((size_t) std::round((float) k_ * sr / REF_SR), (size_t) 1)), mLf((size_t) mLf_), mHf((size_t) mHf_), aHf(aHf_) {
		xs.assign(mLf * k * LANES, 0.f);
		ys.assign(mLf * k * LANES, 0.f);
		st.assign(mHf * LANES, 0.f);
	}
	void reset() {
		for (Spring& s : springs) s.reset();
		std::fill(xs.begin(), xs.end(), 0.f);
		std::fill(ys.begin(), ys.end(), 0.f);
		std::fill(st.begin(), st.end(), 0.f);
	}
	int most() const { return k >= (size_t) FRAMES ? FRAMES : 1; }

	// n is FRAMES (if most() allows it) or 1; out[frame][spring]
	void run(const float* x, int n, float out[][LANES]) {
		if (n == FRAMES) go<FRAMES>(x, out);
		else go<1>(x, out);
	}

private:
	template <int N>
	void go(const float* x, float out[][LANES]) {
		const int lanes = (int) springs.size();
		float fb[N][LANES] = {}, v[N][LANES] = {}, fb2[N][LANES] = {}, u[N][LANES] = {}, a[LANES] = {};
		for (int l = 0; l < lanes; l++) {
			Spring& s = springs[(size_t) l];
			a[l] = s.aLf;
			for (int f = 0; f < N; f++) {
				s.drift = 0.9995f * s.drift + 0.0005f * s.rng.bipolar();
				fb[f][l] = s.looped.fracAhead(s.td + s.wob * s.drift * 40.f * s.sr / REF_SR, (size_t) f);
				v[f][l] = (s.cleanIn ? x[f] : std::tanh(x[f] * 1.2f)) + s.gLf * fb[f][l];
			}
		}

		float* xAt[N];
		float* yAt[N];
		for (int f = 0; f < N; f++) {
			size_t at = (p + (size_t) f) % k * (size_t) LANES;
			xAt[f] = xs.data() + at;
			yAt[f] = ys.data() + at;
		}
		const size_t stride = k * (size_t) LANES;
		for (size_t s = 0; s < mLf; s++)
			for (int f = 0; f < N; f++) {
				float* const xi = xAt[f] + s * stride;
				float* const yi = yAt[f] + s * stride;
				float y[LANES];
				for (int l = 0; l < LANES; l++) y[l] = a[l] * v[f][l] + xi[l] - a[l] * yi[l];
				for (int l = 0; l < LANES; l++) xi[l] = v[f][l];
				for (int l = 0; l < LANES; l++) yi[l] = y[l];
				for (int l = 0; l < LANES; l++) v[f][l] = y[l];
			}
		p = (p + (size_t) N) % k;

		for (int l = 0; l < lanes; l++) {
			Spring& s = springs[(size_t) l];
			for (int f = 0; f < N; f++) {
				s.looped.push(s.lp.run(v[f][l]));
				float echo = s.loop2.tapAhead(s.d2, (size_t) f);
				if (s.hfA > 0.f) {
					s.hfLp = (1.f - s.hfA) * echo + s.hfA * s.hfLp;
					echo = s.hfLp;
				}
				fb2[f][l] = echo;
				u[f][l] = x[f] + s.gHf * echo;
			}
		}

		// The high chain hears itself one frame back: each frame follows one allpass behind the one before
		const float ah = aHf;
		auto allpass = [&](size_t stage, float* in) {
			float* const z = st.data() + stage * (size_t) LANES;
			float yk[LANES];
			for (int l = 0; l < LANES; l++) yk[l] = ah * in[l] + z[l];
			for (int l = 0; l < LANES; l++) z[l] = in[l] - ah * yk[l];
			for (int l = 0; l < LANES; l++) in[l] = yk[l];
		};
		for (size_t step = 0; step < mHf + (size_t) N - 1; step++)
			for (int f = 0; f < N; f++)
				if (step >= (size_t) f && step - (size_t) f < mHf) allpass(step - (size_t) f, u[f]);

		for (int l = 0; l < lanes; l++) {
			Spring& s = springs[(size_t) l];
			for (int f = 0; f < N; f++) {
				s.loop2.push(u[f][l]);
				out[f][l] = fb[f][l] + s.hfMix * fb2[f][l];
			}
		}
	}
};

struct Hp1 {
	float x = 0.f, y = 0.f, c;
	Hp1(float sr, float hz) : c(std::exp(-TAU * hz / sr)) {}
	float run(float in) {
		y = c * (y + in - x);
		x = in;
		return y;
	}
	void reset() { x = y = 0.f; }
};

// ---------------------------------------------------------------- the modes

enum Mode { ROOM, HALL, ROOM_HALL, SPRING_A, SPRING_B, BLOOM, MOVING, MODES };
static const char* const MODE_NAMES[MODES] = {"ROOM", "HALL", "ROOM HALL", "SPRING A", "SPRING B", "BLOOM", "MOVING"};

struct Settings {
	float decay = 0.4f, tone = 6500.f;
	float size = 1.f;    // 0.5..1.5
	float chorus = 0.35f; // 0..1
	float early = 0.795f; // 0..1.5
	float drip = 0.63f, drive = 0.f;
	float swell = 0.9f, breath = 0.12f, rate = 0.17f;
	bool duck = false;
};

static const float WET[7] = {0.338f, 0.225f, 0.25f, 0.362f, 0.39f, 0.246f, 0.23f};
static const float HALL_DIFF[4] = {241.f, 409.f, 683.f, 1031.f};
static const float MORE_DIFF[4] = {1381.f, 1777.f, 2311.f, 2903.f};
static const float SPRING_POST[3] = {113.f, 229.f, 401.f};
static const float BLOOM_DIFF[5] = {3917.f, 6421.f, 9887.f, 14303.f, 19609.f};
static const float MAX_SIZE = 1.5f;
static const float MAX_SWELL = 2.0f;

struct Room {
	Early early;
	Fdn tail;
	Room(float sr) : early(sr, MAX_SIZE), tail(sr, 8, 0.007f, 0.025f, MAX_SIZE) {}
	void prepare(const Settings& s, float sr, float rt60) {
		early.setSize(s.size);
		tail.size = s.size;
		tail.modDepth = 3.f * sr / REF_SR;
		tail.prepare(rt60, s.tone * 0.77f, 0.4f, 0.f);
		early.soft = true;
	}
	void reset() {
		early.reset();
		tail.reset();
	}
	void run(float x, float late, float o[2]) {
		float e[2], t[2];
		early.run(x, e);
		tail.run(late, t);
		o[0] = e[0] + 0.8f * t[0];
		o[1] = e[1] + 0.8f * t[1];
	}
};

struct Hall {
	Allpass diff[4], more[4];
	Fdn tail;
	Hall(float sr, float lo, float hi, float maxScale) : tail(sr, 16, lo, hi, maxScale) {
		float r = sr / REF_SR;
		for (int i = 0; i < 4; i++) {
			diff[i].init((size_t) (HALL_DIFF[i] * r) + 2, (size_t) (HALL_DIFF[i] * r), 0.65f);
			more[i].init((size_t) (MORE_DIFF[i] * r) + 2, (size_t) (MORE_DIFF[i] * r), 0.6f);
		}
	}
	void reset() {
		for (auto& a : diff) a.reset();
		for (auto& a : more) a.reset();
		tail.reset();
	}
	void run(float x, float o[2]) {
		float v = x;
		for (auto& a : diff) v = a.run(v);
		if (DENSE)
			for (auto& a : more) v = a.run(v);
		tail.run(v, o);
	}
};

struct Springs {
	SpringBank bank; // Spring B: only its spread tank, the one it has played since SpringFix
	bool spread = false;
	// SpringFix: ALL for Spring B, none for Spring A.
	bool fNoPost = false, fSoftHf = false, fDark = false, fSpread = false, fCleanIn = false;
	Biquad outHp[2], outLp[2];
	Allpass post[2][3];
	bool dense = false, three;
	float sr;

	Springs(float sr_, bool b) : bank(b ? SpringBank(sr_, 5, 90, 0.58f, 120) : SpringBank(sr_, 6, 100, 0.6f, 140)), three(b), sr(sr_) {
		if (!b) {
			bank.springs.push_back(Spring(sr, 0.056f, 0.55f, 0.019f, 4300.f, 1.0f, 1));
			bank.springs.push_back(Spring(sr, 0.061f, 0.55f, 0.021f, 4200.f, 1.0f, 2));
		}
		else {
			const float u[3][3] = {{0.0337f, 3800.f, 0.29f}, {0.0443f, 3500.f, 0.37f}, {0.0529f, 3300.f, 0.31f}};
			for (int k = 0; k < 3; k++) bank.springs.push_back(Spring(sr, u[k][0], 0.4f, u[k][0] * u[k][2], u[k][1], 1.5f, (uint32_t) k + 17));
		}
		for (int c = 0; c < 2; c++) {
			outHp[c] = Biquad(phaser::HP, sr, b ? 120.f : 90.f, 0.707f, 0.f);
			outLp[c] = Biquad(phaser::LP, sr, b ? 4500.f : 5500.f, 0.707f, 0.f);
		}
		float r = sr / REF_SR;
		for (int c = 0; c < 2; c++)
			for (int j = 0; j < 3; j++) {
				size_t len = (size_t) (SPRING_POST[j] * r * (c == 1 ? 1.13f : 1.f));
				post[c][j].init(len + 2, len, 0.55f);
			}
	}
	float prepared[3] = {-1.f, -1.f, -1.f};
	void prepare(const Settings& s) {
		const float now[3] = {s.tone, s.drip, s.decay};
		if (std::equal(now, now + 3, prepared)) return;
		std::copy(now, now + 3, prepared);
		float tone = std::sqrt(s.tone / 6500.f) / std::pow(std::max(WARM, 1.f), 0.3f);
		float drip = 0.45f + 0.27f * s.drip;
		dense = DENSE;
		bool all = three;
		if (all != spread) {
			spread = all;
			bank.reset();
		}
		fNoPost = fSoftHf = fDark = fSpread = fCleanIn = all;
		float lpHz = fDark ? 3400.f : 4500.f, lpQ = fDark ? 0.55f : 0.707f;
		if (three)
			for (auto& b : outLp) b.set(phaser::LP, sr, lpHz, lpQ, 0.f);
		float hp = (three ? 120.f : 90.f) / std::max(WARM, 1.f);
		for (auto& b : outHp) b.set(phaser::HP, sr, hp, 0.707f, 0.f);
		std::vector<Spring>& ts = bank.springs;
		for (size_t k = 0; k < ts.size(); k++) {
			Spring& t = ts[k];
			const float spreadWob[3] = {1.2f, 1.9f, 1.5f};
			float wob = fSpread ? spreadWob[k] : three ? 1.5f : 1.f;
			t.wob = wob * LUSH;
			t.setTone(fDark ? tone * 0.78f : tone);
			t.setHf(fSoftHf ? 2800.f : 0.f, fSoftHf ? 0.06f : 0.12f);
			t.cleanIn = fCleanIn;
			const float dk[3] = {0.546f, 0.798f, 1.f};
			t.setDecay(s.decay * (three ? dk[k] : 1.f));
			const float o3[3] = {-0.02f, 0.01f, -0.01f}, o2[2] = {0.f, -0.02f};
			t.aLf = -(drip + (three ? o3[k] : o2[k]));
		}
	}
	void reset() {
		bank.reset();
		for (int c = 0; c < 2; c++) {
			outHp[c].reset();
			outLp[c].reset();
		}
		for (auto& c : post)
			for (auto& a : c) a.reset();
	}
	void run(const float* x, int n, float o[][2]) {
		float s[SpringBank::FRAMES][SpringBank::LANES];
		bank.run(x, n, s);
		for (int f = 0; f < n; f++) {
			if (three) {
				o[f][0] = s[f][0] + 0.7f * s[f][1] + 0.4f * s[f][2];
				o[f][1] = 0.4f * s[f][0] + 0.7f * s[f][1] + s[f][2];
			}
			else {
				o[f][0] = s[f][0];
				o[f][1] = s[f][1];
			}
			o[f][0] = outLp[0].run(outHp[0].run(o[f][0]));
			o[f][1] = outLp[1].run(outHp[1].run(o[f][1]));
			if (dense && !fNoPost)
				for (int c = 0; c < 2; c++)
					for (auto& a : post[c]) o[f][c] = a.run(o[f][c]);
		}
	}
};

struct Bloom {
	Allpass diff[5];
	Hp1 hp;
	Fdn tail;
	float sr;
	Bloom(float sr_) : hp(sr_, 180.f), tail(sr_, 16, 0.04f, 0.12f, MAX_SIZE), sr(sr_) {
		float r = sr / REF_SR, stretch = MAX_SWELL / 0.9f;
		for (int i = 0; i < 5; i++) diff[i].init((size_t) (BLOOM_DIFF[i] * r * stretch) + 2, (size_t) (BLOOM_DIFF[i] * r), 0.72f);
	}
	void prepare(const Settings& s) {
		float r = sr / REF_SR * (s.swell / 0.9f);
		for (int i = 0; i < 5; i++) diff[i].set((size_t) (BLOOM_DIFF[i] * r), 0.72f);
		tail.size = s.size;
		tail.modDepth = 18.f * sr / REF_SR;
		tail.prepare(s.decay, s.tone * 0.8f, 0.35f, 0.f);
	}
	void reset() {
		for (auto& a : diff) a.reset();
		hp.reset();
		tail.reset();
	}
	void run(float x, float o[2]) {
		float v = x;
		for (auto& a : diff) v = a.run(v);
		tail.run(hp.run(v), o);
	}
};

struct Modes {
	float sr;
	Room room;
	Hall hall;
	Room rhRoom;
	Hall rhHall;
	Delay rhGap;
	size_t rhGapLen;
	Delay roomLate, rhLate;
	size_t roomLateLen;
	Springs springA, springB;
	Bloom bloom;
	Hall moving;
	float early = 0.8f;
	Early front;
	bool frontOn = false;
	float driveNow = 0.f, driveTanh = 1.f;

	Modes(float sr_)
		: sr(sr_), room(sr_), hall(sr_, 0.031f, 0.097f, MAX_SIZE), rhRoom(sr_), rhHall(sr_, 0.031f, 0.097f, MAX_SIZE),
		  springA(sr_, false), springB(sr_, true), bloom(sr_), moving(sr_, 0.035f, 0.1f, 1.35f), front(sr_, 1.f) {
		size_t gap = (size_t) (0.017f * sr), late = (size_t) (0.012f * sr);
		rhGap.init(gap + 2);
		rhGapLen = std::max(gap, (size_t) 1);
		roomLate.init(late + 2);
		rhLate.init(late + 2);
		roomLateLen = std::max(late, (size_t) 1);
	}
	void reset(int m) {
		switch (m) {
			case ROOM: room.reset(); roomLate.reset(); break;
			case HALL: hall.reset(); break;
			case ROOM_HALL: rhRoom.reset(); rhHall.reset(); rhGap.reset(); rhLate.reset(); break;
			case SPRING_A: springA.reset(); break;
			case SPRING_B: springB.reset(); break;
			case BLOOM: bloom.reset(); break;
			default: moving.reset(); break;
		}
	}
	void prepare(int m, const Settings& s) {
		float k = sr / REF_SR;
		frontOn = FRONT;
		front.soft = true;
		switch (m) {
			case ROOM: room.prepare(s, sr, s.decay); break;
			case HALL:
				hall.tail.size = s.size;
				hall.tail.modDepth = 30.f * s.chorus * k;
				hall.tail.prepare(s.decay, s.tone, 0.6f, 0.f);
				break;
			case ROOM_HALL:
				rhRoom.prepare(s, sr, s.decay * 0.215f);
				rhHall.tail.size = s.size;
				rhHall.tail.modDepth = 10.f * k;
				rhHall.tail.prepare(s.decay, s.tone * 0.92f, 0.5f, 0.f);
				early = s.early;
				break;
			case SPRING_A: springA.prepare(s); break;
			case SPRING_B: springB.prepare(s); break;
			case BLOOM: bloom.prepare(s); break;
			default:
				moving.tail.size = 1.f;
				moving.tail.breath = s.breath;
				moving.tail.modDepth = 4.f * k;
				moving.tail.prepare(s.decay, s.tone * 0.92f, 0.3f, s.rate);
				break;
		}
	}
	int most(int m) const { return m == SPRING_A ? springA.bank.most() : m == SPRING_B ? springB.bank.most() : 1; }
	void springs(int m, const float* x, int n, float drive, float o[][2]) {
		float g = 1.f + 9.f * drive * drive;
		if (std::memcmp(&g, &driveNow, sizeof(g)) != 0) {
			driveNow = g;
			driveTanh = std::tanh(g);
		}
		float xd[SpringBank::FRAMES];
		for (int f = 0; f < n; f++) xd[f] = std::tanh(x[f] * g) / driveTanh;
		(m == SPRING_A ? springA : springB).run(xd, n, o);
		for (int f = 0; f < n; f++) {
			o[f][0] *= WET[m];
			o[f][1] *= WET[m];
		}
	}
	// n frames; the springs take most() of them at a time
	void run(int m, const float* x, int n, float drive, float o[][2]) {
		const int step = most(m);
		int f = 0;
		if (step > 1)
			for (; f + step <= n; f += step) springs(m, x + f, step, drive, o + f);
		for (; f < n; f++) run(m, x[f], drive, o[f]);
	}
	void run(int m, float x, float drive, float o[2]) {
		switch (m) {
			case ROOM: {
				float late = roomLate.tap(roomLateLen);
				roomLate.push(x);
				room.run(x, late, o);
				break;
			}
			case HALL: hall.run(x, o); break;
			case ROOM_HALL: {
				float late = rhLate.tap(roomLateLen);
				rhLate.push(x);
				float r[2], h[2];
				rhRoom.run(x, late, r);
				float g = rhGap.tap(rhGapLen);
				rhGap.push(x);
				rhHall.run(g, h);
				o[0] = 0.55f * early * r[0] + h[0];
				o[1] = 0.55f * early * r[1] + h[1];
				break;
			}
			case SPRING_A:
			case SPRING_B: {
				float one[1][2];
				springs(m, &x, 1, drive, one);
				o[0] = one[0][0];
				o[1] = one[0][1];
				return; // with its level
			}
			case BLOOM: bloom.run(x, o); break;
			default: moving.run(x, o); break;
		}
		if (frontOn && (m == HALL || m == BLOOM || m == MOVING)) {
			float e[2];
			front.run(x, e);
			o[0] = o[0] + 0.5f * e[0];
			o[1] = o[1] + 0.5f * e[1];
		}
		float w = WET[m];
		o[0] *= w;
		o[1] *= w;
	}
};

// ---------------------------------------------------------------- the tail compressor (comp.rs)

enum CompStyle { OPTO, NEW_YORK };

struct CompSettings {
	bool on = false;
	float threshold = -30.f, ratio = 2.f, attack = 0.03f, release = 0.3f;
	bool rms = true, opto = false;
	float amount = 1.f, makeup = 0.f;

	static CompSettings knob(float k, int style) {
		k = std::min(std::max(k, 0.f), 1.f);
		CompSettings s;
		s.on = k > 0.f;
		if (style == OPTO) {
			s.rms = true;
			s.opto = true;
			s.ratio = 3.f;
			s.attack = 0.01f;
			s.release = 0.08f;
			s.threshold = -14.f - 30.f * k;
			float over = -21.f - s.threshold;
			s.makeup = over > 0.f ? over * (1.f - 1.f / s.ratio) : 0.f;
		}
		else {
			s.rms = false;
			s.ratio = 6.f;
			s.attack = 0.001f;
			s.release = 0.12f;
			s.amount = k;
			s.threshold = -31.f;
			s.makeup = -20.f * std::log10(1.f - k + k * std::pow(10.f, -13.5f / 20.f));
		}
		return s;
	}
};

struct Comp {
	float sr, rms = 0.f, rmsA, gr = 0.f;
	Comp(float sr_) : sr(sr_), rmsA(1.f - std::exp(-1.f / (0.01f * sr_))) {}
	void reset() { rms = gr = 0.f; }
	float coef(float t) const { return 1.f - std::exp(-1.f / (std::max(t, 1e-4f) * sr)); }
	void process(float x[2], const CompSettings& c) {
		if (!c.on) return;
		float level;
		if (c.rms) {
			float p = 0.5f * (x[0] * x[0] + x[1] * x[1]);
			rms += rmsA * (p - rms);
			level = std::sqrt(std::max(rms, 1e-20f));
		}
		else
			level = std::max(std::fabs(x[0]), std::fabs(x[1]));
		float db = 20.f * std::log10(std::max(level, 1e-9f));
		const float KNEE = 6.f;
		float over = db - c.threshold;
		float slope = 1.f - 1.f / std::max(c.ratio, 1.f);
		float want;
		if (over <= -KNEE / 2.f) want = 0.f;
		else if (over >= KNEE / 2.f) want = over * slope;
		else {
			float q = over + KNEE / 2.f;
			want = slope * (q * q) / (2.f * KNEE);
		}
		float rel = c.opto ? c.release * (1.f + 0.25f * gr) : c.release;
		float a = want > gr ? coef(c.attack) : coef(rel);
		gr += a * (want - gr);
		float g = std::pow(10.f, -gr / 20.f);
		float y[2] = {x[0] * g, x[1] * g};
		if (c.amount < 1.f) {
			float am = c.amount;
			y[0] = x[0] * (1.f - am) + y[0] * am;
			y[1] = x[1] * (1.f - am) + y[1] * am;
		}
		if (c.makeup != 0.f) {
			float m = std::pow(10.f, c.makeup / 20.f);
			y[0] *= m;
			y[1] *= m;
		}
		x[0] = y[0];
		x[1] = y[1];
	}
};

// ---------------------------------------------------------------- Drive: ODD DIODE on the tail (wet.rs)

enum DiodeMode { SI_SI, GE_LED };

struct DiodeSettings {
	bool on = false;
	odddiode::Kind up = odddiode::GERMANIUM, down = odddiode::LED;
	float cap = 22e-9f, drive = 1.f;
	float levels[5] = {0.8f, 0.7f, 0.6f, 0.45f, 0.35f};
	float hDrive = 4.f, blend = 0.f, amount = 1.f;
	bool levelMatch = true, polish = false;

	static DiodeSettings knob(float drive, int mode) {
		drive = std::min(std::max(drive, 0.f), 1.f);
		DiodeSettings s;
		if (mode == SI_SI) {
			s.up = s.down = odddiode::SILICON;
			s.cap = 22e-9f;
		}
		else {
			s.up = odddiode::GERMANIUM;
			s.down = odddiode::LED;
			s.cap = 68e-9f;
		}
		s.on = drive > 0.f;
		s.drive = std::pow(10.f, 50.f * drive / 20.f);
		s.amount = std::min(drive / 0.08f, 1.f);
		s.polish = true;
		return s;
	}
};

struct WetDiode {
	static const int LAT = odddiode::LATENCY;
	struct Chan {
		Biquad split, lows, fizz;
		odddiode::Oversampler os{odddiode::LOW};
		odddiode::Clipper clip;
		float dcX = 0.f, dcY = 0.f;
		float late[LAT] = {};
	};
	float sr;
	Chan ch[2];
	float dcR;
	int pos = 0;
	float envClean = 0.f, envDriven = 0.f, gain = 1.f, envA, gainA;
	bool running = false;

	WetDiode(float sr_) : sr(sr_) {
		for (auto& c : ch) {
			c.split = Biquad(phaser::HP, sr, 150.f, 0.5f, 0.f);
			c.lows = Biquad(phaser::LP, sr, 150.f, 0.5f, 0.f);
			c.fizz = Biquad(phaser::LP, sr, 5000.f, 0.6f, 0.f);
		}
		dcR = 1.f - TAU * 10.f / sr;
		envA = 1.f - std::exp(-1.f / (0.3f * sr));
		gainA = 1.f - std::exp(-1.f / (0.05f * sr));
	}
	void reset() {
		for (auto& c : ch)
			for (float& v : c.late) v = 0.f;
		stop();
	}
	void stop() {
		for (auto& c : ch) {
			c.os.reset();
			c.clip.reset();
			c.split.reset();
			c.lows.reset();
			c.fizz.reset();
			c.dcX = c.dcY = 0.f;
		}
		envClean = envDriven = 0.f;
		gain = 1.f;
		running = false;
	}
	void process(float x[2], const DiodeSettings& d) {
		float clean[2];
		for (int i = 0; i < 2; i++) {
			clean[i] = ch[i].late[pos];
			ch[i].late[pos] = x[i];
		}
		pos = (pos + 1) % LAT;
		if (!d.on) {
			if (running) stop();
			x[0] = clean[0];
			x[1] = clean[1];
			return;
		}
		running = true;
		float y[2];
		drive(x, clean, d, y);
		float g = 1.f;
		if (d.levelMatch) {
			float pc = 0.5f * (clean[0] * clean[0] + clean[1] * clean[1]);
			float pd = 0.5f * (y[0] * y[0] + y[1] * y[1]);
			envClean += envA * (pc - envClean);
			envDriven += envA * (pd - envDriven);
			if (envClean > 1e-10f && envDriven > 1e-12f) {
				float want = std::min(std::max(std::sqrt(envClean / envDriven), 0.125f), 8.f);
				gain += gainA * (want - gain);
			}
			g = gain;
		}
		float a = d.amount;
		x[0] = clean[0] * (1.f - a) + y[0] * g * a;
		x[1] = clean[1] * (1.f - a) + y[1] * g * a;
	}
	void drive(const float x[2], const float clean[2], const DiodeSettings& d, float y[2]) {
		odddiode::Side up{d.up, d.cap}, down{d.down, d.cap};
		int os = ch[0].os.os;
		float dt = 1.f / (sr * (float) os);
		float knee = 0.5f * (odddiode::knee(d.up) + odddiode::knee(d.down));
		float back = 1.f / std::max(std::min(d.drive * 0.5f, knee / 0.1f), 1e-3f);
		float hBack = 1.f / std::sqrt(std::max(d.hDrive, 1e-3f));
		for (int i = 0; i < 2; i++) {
			Chan& c = ch[i];
			float into = d.polish ? c.split.run(x[i]) : x[i];
			float hi[odddiode::MAX_OS], out[odddiode::MAX_OS] = {};
			c.os.up(into, hi);
			for (int o = 0; o < os; o++) {
				float s = hi[o];
				float dd = d.blend < 1.f ? c.clip.process(s * d.drive * 0.5f, up, down, dt) * back : 0.f;
				float h = d.blend > 0.f ? odddiode::harmonics(s * d.hDrive, d.levels) * hBack : 0.f;
				out[o] = dd * (1.f - d.blend) + h * d.blend;
			}
			float w = c.os.down(out);
			float b = w - c.dcX + dcR * c.dcY;
			c.dcX = w;
			c.dcY = std::fabs(b) < 1e-20f ? 0.f : b;
			y[i] = d.polish ? c.lows.run(clean[i]) - c.fizz.run(b) : b;
		}
	}
};

// ---------------------------------------------------------------- the effect (engine.rs)

static const float MAX_PREDELAY = 0.25f;
static const float FADE = 0.04f;

struct Controls {
	int mode = ROOM;
	Settings s;
	float predelay = 0.02f; // seconds
	float mix = 0.3f;
	CompSettings comp;
	DiodeSettings diode;
};

struct Engine {
	float sr;
	Modes modes;
	Delay pre;
	float preLen = 1.f;
	int now = HALL, old = -1;
	float fade = 0.f, fadeStep;
	bool started = false;
	WetDiode diode;
	Comp comp;
	Biquad eq[2][2];
	float duckEnv = 0.f, duckAtt, duckRel;
	float lastWet[2] = {}; // the tail alone, for the module's screen

	Engine(float sr_) : sr(sr_), modes(sr_), pre((size_t) (MAX_PREDELAY * sr_) + 4), fadeStep(1.f / (FADE * sr_)), diode(sr_), comp(sr_) {
		for (int c = 0; c < 2; c++) {
			eq[c][0] = Biquad(phaser::HP, sr, 90.f, 0.6f, 0.f);
			eq[c][1] = Biquad(phaser::PEAK, sr, 350.f, 0.8f, -2.5f);
		}
		duckAtt = phaser::coef(sr, 0.008f);
		duckRel = phaser::coef(sr, 0.35f);
	}
	void reset() {
		for (int m = 0; m < MODES; m++) modes.reset(m);
		pre.reset();
		diode.reset();
		comp.reset();
		for (auto& c : eq)
			for (auto& b : c) b.reset();
		duckEnv = 0.f;
		old = -1;
	}
	// Every 32 samples (it works out gains with pow).
	void prepare(const Controls& c) {
		if (!started || c.mode != now) {
			if (started) {
				old = now;
				fade = 1.f;
			}
			modes.reset(c.mode);
			now = c.mode;
			started = true;
		}
		modes.prepare(now, c.s);
		if (old >= 0) modes.prepare(old, c.s);
		preLen = std::max(std::min(std::max(c.predelay, 0.f), MAX_PREDELAY) * sr, 1.f);
	}
	// Granular Drums: n frames of both channels, 32 at most
	void process(float* const x[2], int n, const Controls& c, float y[2][32]) {
		float d[32], wet[32][2];
		for (int i = 0; i < n; i++) {
			pre.push(0.5f * (x[0][i] + x[1][i]));
			d[i] = pre.frac(preLen);
		}
		modes.run(now, d, n, c.s.drive, wet);
		for (int i = 0; i < n; i++) {
			const float in[2] = {x[0][i], x[1][i]};
			float out[2];
			finish(in, 2, d[i], wet[i], c, out);
			y[0][i] = out[0];
			y[1][i] = out[1];
		}
	}
	// What follows the tail: the mode fading out, the tone, the levels and Mix
	void finish(const float x[2], int channels, float d, float wet[2], const Controls& c, float out[2]) {
		if (old >= 0) {
			float w[2];
			modes.run(old, d, c.s.drive, w);
			float a = fade, b = 1.f - fade;
			wet[0] = w[0] * a + wet[0] * b;
			wet[1] = w[1] * a + wet[1] * b;
			fade -= fadeStep;
			if (fade <= 0.f) old = -1;
		}
		for (int k = 0; k < 2; k++)
			for (auto& b : eq[k]) wet[k] = b.run(wet[k]);
		comp.process(wet, c.comp);
		if (c.s.duck) {
			float lvl = channels > 1 ? 0.5f * (std::fabs(x[0]) + std::fabs(x[1])) : std::fabs(x[0]);
			float a = lvl > duckEnv ? duckAtt : duckRel;
			duckEnv += a * (lvl - duckEnv);
			float g = 1.f / (1.f + 4.f * duckEnv);
			wet[0] *= g;
			wet[1] *= g;
		}
		diode.process(wet, c.diode);
		lastWet[0] = wet[0];
		lastWet[1] = wet[1];
		float dry[2] = {x[0], channels > 1 ? x[1] : x[0]};
		float o0 = dry[0] * (1.f - c.mix) + wet[0] * c.mix, o1 = dry[1] * (1.f - c.mix) + wet[1] * c.mix;
		if (channels > 1) {
			out[0] = o0;
			out[1] = o1;
		}
		else {
			out[0] = 0.5f * (o0 + o1);
			out[1] = 0.f;
		}
	}
};

} // namespace reverb
