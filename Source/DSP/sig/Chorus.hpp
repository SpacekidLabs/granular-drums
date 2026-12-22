// CHORUS's engine, ported line for line from the plugin (../chorus 6b71d81: src/chorus.rs; its
// src/diode.rs is ODD DIODE's, so the Clipper and Oversampler come from OddDiode.hpp, and its
// src/dsp.rs is the phaser's, so Rng and coef come from Shared.hpp). tests/chorus_match.cpp
// checks it against the Rust, bit for bit.
//
// Two modelled bucket-brigade lines: input filter → compressor → soft saturation → the delay
// (read smoothly) → an output filter that follows the BBD clock → expander. Rounded triangle LFOs
// with drifting rates; GOLDEN blends in golden-ratio rates; WIDTH from BBD to DIMENSION; AGE from
// a new unit to an old one. FEEDBACK through both lines (HOLLOW inverted, or DIFFUSE through
// allpasses), DIODE (ODD DIODE's GE/LED pair) POST, PRE or in the LOOP. Silence in, silence out.
#pragma once
#include "Shared.hpp"
#include "OddDiode.hpp"

namespace chorus {

using phaser::TAU;
using phaser::PI;
using phaser::Rng;
using phaser::coef;

enum DiodePlace { POST, PRE, LOOP };

static const odddiode::Side DIODE_UP = {odddiode::GERMANIUM, 22e-9f};
static const odddiode::Side DIODE_DOWN = {odddiode::LED, 22e-9f};
static const float LOOP_DIODE_PUSH = 0.5f;
static const odddiode::Side LOOP_UP = {odddiode::GERMANIUM, 4.7e-9f};
static const odddiode::Side LOOP_DOWN = {odddiode::LED, 4.7e-9f};

inline float diodeDriveDb(float k) { return 6.f + 16.f * std::min(std::max(k, 0.f), 1.f); }

struct DiodeStage {
	odddiode::Clipper clip;
	odddiode::Oversampler os{odddiode::LOW};
	float dcX = 0.f, dcY = 0.f;
	float hist[odddiode::LATENCY] = {};
	int h = 0;
	float pIn = 0.f, pXo = 0.f, pOut = 0.f;

	float run(float x, float driveDb, bool levelKept, float sr) {
		float drive = std::pow(10.f, driveDb / 20.f);
		float norm = 1.f / (odddiode::knee(DIODE_UP.kind) + odddiode::knee(DIODE_DOWN.kind));
		const odddiode::Side& up = levelKept ? LOOP_UP : DIODE_UP;
		const odddiode::Side& down = levelKept ? LOOP_DOWN : DIODE_DOWN;
		float dt = 1.f / (sr * 4.f);
		float hi[odddiode::MAX_OS];
		os.up(x, hi);
		float out[odddiode::MAX_OS] = {};
		for (int i = 0; i < 4; i++) out[i] = clip.process(hi[i] * drive * 0.5f, up, down, dt) * norm;
		float y = os.down(out);
		float r = 1.f - TAU * 3.f / sr;
		float o = y - dcX + r * dcY;
		dcX = y;
		dcY = std::fabs(o) < 1e-15f ? 0.f : o;
		if (levelKept) {
			float xd = hist[h];
			hist[h] = x;
			h = (h + 1) % odddiode::LATENCY;
			float a = coef(sr, 0.040f);
			pIn += (1.f - a) * (xd * xd - pIn);
			pXo += (1.f - a) * (xd * o - pXo);
			pOut += (1.f - a) * (o * o - pOut);
			if (pIn < 1e-20f) {
				pIn = pXo = pOut = 0.f;
				return 0.f;
			}
			float ring = std::min(std::max(pIn / std::max(pXo, 1e-12f), 0.25f), 8.f);
			float level = std::min(std::max(std::sqrt(pIn / std::max(pOut, 1e-12f)), 0.25f), 8.f);
			float g = std::sqrt(level * ring);
			return o * g;
		}
		float a = std::max(0.5f * norm * drive, 0.05f);
		return o / a * std::pow(a, 0.35f);
	}
};

static const float PHI = 1.618034f;
static const float STAGES = 256.f;
static const float MAX_MS = 40.f;
static const float DEPTH_MS = 3.f;
static const float MIN_MS = 0.8f;
static const float MAX_FEEDBACK = 0.998f;
static const float X_MAX = 2.7f;
static const float ALLPASS_MS[4] = {3.1f, 4.7f, 6.3f, 8.9f};
static const float BUILD_UP[12][2] = {{0.f, 0.f}, {0.14f, 1.2f}, {0.27f, 3.45f}, {0.54f, 8.95f}, {0.81f, 13.25f}, {1.08f, 16.05f},
	{1.35f, 17.9f}, {1.62f, 19.1f}, {1.89f, 19.95f}, {2.16f, 20.5f}, {2.43f, 20.9f}, {2.7f, 21.15f}};

inline float feedbackMakeup(float g) {
	float x = -std::log10(1.f - std::min(std::max(g, 0.f), 0.9999f));
	float db = BUILD_UP[11][1];
	for (int i = 0; i < 11; i++) {
		if (x <= BUILD_UP[i + 1][0]) {
			db = BUILD_UP[i][1] + (BUILD_UP[i + 1][1] - BUILD_UP[i][1]) * (x - BUILD_UP[i][0]) / (BUILD_UP[i + 1][0] - BUILD_UP[i][0]);
			break;
		}
	}
	return std::pow(10.f, -db / 20.f);
}

inline float feedbackGain(float k) {
	k = std::min(std::max(k, 0.f), 1.f);
	if (k <= 0.f) return 0.f;
	return std::min(1.f - std::pow(10.f, -X_MAX * k), MAX_FEEDBACK);
}

struct Controls {
	float rate = 0.42f;
	float depth = 0.62f;
	float width = 0.45f;
	float golden = 0.7f;
	float age = 0.3f;
	float delay[2] = {6.0f, 6.2f};
	float tone[2] = {9000.f, 9000.f};
	float pan[2] = {-1.f, 1.f};
	float feedback = 0.f;
	bool diffuse = false;
	float diode = 0.f;
	DiodePlace diodePlace = POST;
	bool monoIn = false;
	float mix = 0.5f;
	float output = 0.841f;
};

inline float tri(float p) {
	float f = p - std::floor(p);
	return 2.f * std::fabs(2.f * f - 1.f) - 1.f;
}

struct Lfo {
	float phase = 0.f, round = 0.f;
	float run(float hz, float sr) {
		phase += hz / sr;
		if (phase > 1e4f) phase -= std::floor(phase);
		float a = 1.f - std::exp(-TAU * std::max(hz * 6.f, 0.05f) / sr);
		round += a * (tri(phase) - round);
		return round;
	}
};

struct Line {
	std::vector<float> buf;
	size_t pos = 0;
	float in1 = 0.f, in2 = 0.f, out1 = 0.f, out2 = 0.f;
	float ci[2] = {}, co[2] = {};
	DiodeStage stage;
	float hp = 0.f, send = 0.f;

	// Granular Drums: assign() at the same size reuses the buffer, so reset() makes no allocation
	void init(float sr) { buf.assign(phaser::nextPow2((size_t) (MAX_MS / 1000.f * sr) + 8), 0.f); }

	float run(float x, float delayMs, float sr, float f, float env, float release, float drive, float fb, float hpK, bool loopDiode, float loopDb) {
		in1 += f * (x - in1);
		in2 += f * (in1 - in2);
		float v = in2;
		ci[0] += env * (std::fabs(v) - ci[0]);
		ci[1] += env * (ci[0] - ci[1]);
		float c = v / std::sqrt(ci[1] + 1e-3f) * 0.25f;
		if (loopDiode) c = std::tanh(drive * stage.run((c + fb) * 3.f, loopDb, true, sr) / 3.f) / drive;
		else c = std::tanh(drive * (c + fb)) / drive;
		size_t mask = buf.size() - 1;
		buf[pos] = c;

		float d = std::max(std::min(std::max(delayMs, MIN_MS), MAX_MS - 2.f) / 1000.f * sr, 1.f);
		float read = (float) pos - d;
		float fi = std::floor(read);
		float fr = read - fi;
		ptrdiff_t i = (ptrdiff_t) fi;
		ptrdiff_t n = (ptrdiff_t) mask + 1;
		auto at = [&](ptrdiff_t k) {
			ptrdiff_t j = (i + k) % n;
			if (j < 0) j += n;
			return buf[(size_t) j];
		};
		float a = at(-1), b = at(0), cc = at(1), e = at(2);
		float tap = b + 0.5f * fr * (cc - a + fr * (2.f * a - 5.f * b + 4.f * cc - e + fr * (3.f * (b - cc) + e - a)));
		pos = (pos + 1) & mask;

		float clock = STAGES / (2.f * std::max(delayMs, MIN_MS) / 1000.f);
		float w = TAU * 0.42f * clock / sr;
		float fo = std::min(f, w / (1.f + w));
		out1 += fo * (tap - out1);
		out2 += fo * (out1 - out2);
		float y = out2;
		hp += hpK * (y - hp);
		send = y - hp;
		float k = std::fabs(y) > co[0] ? env : release;
		co[0] += k * (std::fabs(y) - co[0]);
		k = co[0] > co[1] ? env : release;
		co[1] += k * (co[0] - co[1]);
		for (float* p : {&ci[0], &ci[1], &co[0], &co[1]})
			if (*p < 1e-12f) *p = 0.f;
		if (std::fabs(send) < 1e-15f) {
			send = 0.f;
			hp = 0.f;
		}
		return y * co[1] * 15.f;
	}
};

struct Motion {
	float a = 0.f, b = 0.f;
};

struct Allpass {
	std::vector<float> buf;
	size_t pos = 0;
};

struct Engine {
	float sr;
	Line lines[2];
	Lfo lfos[5];
	float drift[2] = {0.f, 0.f};
	Rng rng{0x5eedc40u};
	float f[2] = {0.5f, 0.5f};
	float env, release, drive = 1.4f, hp;
	Motion motion;
	Allpass ap[2][4];
	DiodeStage stages[4];

	explicit Engine(float sr_) : sr(sr_) { init(); }

	void init() {
		const float ph[5] = {0.f, 0.f, 0.3f, 0.5f, 0.8f};
		for (int i = 0; i < 5; i++) {
			lfos[i].phase = ph[i];
			lfos[i].round = 0.f;
		}
		for (Line& l : lines) { // Granular Drums: a fresh line, keeping its buffer (no allocation on reset)
			std::vector<float> keep = std::move(l.buf);
			l = Line();
			l.buf = std::move(keep);
		}
		lines[0].init(sr);
		lines[1].init(sr);
		drift[0] = drift[1] = 0.f;
		rng = Rng(0x5eedc40u);
		f[0] = f[1] = 0.5f;
		env = coef(sr, 0.010f);
		release = coef(sr, 0.010f);
		drive = 1.4f;
		hp = 1.f - std::exp(-TAU * 3.f / sr);
		motion = Motion();
		prepared[0] = -1.f; // the numbers above are the knobs' again after the next prepare()
		for (int k = 0; k < 2; k++)
			for (int j = 0; j < 4; j++) {
				ap[k][j].buf.assign((size_t) ((ALLPASS_MS[j] * (k == 1 ? 1.13f : 1.f)) / 1000.f * sr) + 1, 0.f);
				ap[k][j].pos = 0;
			}
		for (DiodeStage& s : stages) s = DiodeStage();
	}

	void reset() { init(); }

	// Granular Drums: worked out when the knobs move, not for every sample
	float prepared[8] = {-1.f, -1.f, -1.f, -1.f, -9.f, -9.f, -1.f, -1.f};
	float feedbackNow = 0.f, makeupNow = 1.f, wander = 0.f, panGain[2][2] = {};
	void prepare(const Controls& c) {
		const float now[8] = {c.age, c.tone[0], c.tone[1], c.feedback, c.pan[0], c.pan[1], c.diode, (float) c.diodePlace};
		if (std::equal(now, now + 8, prepared)) return;
		std::copy(now, now + 8, prepared);
		wander = 1.f - std::exp(-TAU * 0.15f / sr);
		feedbackNow = feedbackGain(c.feedback);
		if (c.diode > 0.f && c.diodePlace == LOOP) feedbackNow = std::min(1.f - (1.f - feedbackNow) * LOOP_DIODE_PUSH, MAX_FEEDBACK);
		makeupNow = feedbackMakeup(feedbackNow);
		for (int k = 0; k < 2; k++) {
			float t = (std::min(std::max(c.pan[k], -1.f), 1.f) + 1.f) * 0.25f * PI;
			panGain[k][0] = std::cos(t);
			panGain[k][1] = std::sin(t);
		}
		float dark = 1.f - 0.28f * c.age;
		for (int k = 0; k < 2; k++) {
			float tol = k == 1 ? 1.f + 0.1f * c.age : 1.f;
			float hz = std::min(std::max(c.tone[k] * dark * tol, 500.f), sr * 0.45f);
			f[k] = 1.f - std::exp(-TAU * hz / sr);
		}
		env = coef(sr, 0.010f);
		float k = std::min(std::max(c.feedback, 0.f), 1.f);
		release = coef(sr, 0.010f + 2.5f * k * k * k);
		drive = 1.4f + 1.0f * c.age;
	}

	static void pan(float v, const float gain[2], float out[2]) {
		out[0] = v * gain[0] * 1.41421356237309504880f;
		out[1] = v * gain[1] * 1.41421356237309504880f;
	}

	void process(const float* x, int channels, const Controls& c, float* y) {
		for (float& d : drift) d += wander * (rng.bipolar() * 3.f - d);
		float dr = 0.01f + 0.07f * c.age;
		float r0 = c.rate * (1.f + dr * std::min(std::max(drift[0], -1.f), 1.f));
		float r1 = c.rate * (1.f + dr * std::min(std::max(drift[1], -1.f), 1.f)) * (1.f + 0.01f + 0.05f * c.age);
		float aPlain = lfos[0].run(r0, sr);
		float bPlain = -lfos[1].run(r1, sr);
		float aPhi = lfos[2].run(r0 * PHI, sr);
		float bPhi2 = lfos[3].run(r1 * PHI * PHI, sr);
		float bInv = lfos[4].run(r1 / PHI, sr);
		float aGold = (0.6f * aPlain + 0.5f * aPhi) / 1.1f;
		float bGold = (0.6f * bPhi2 + 0.5f * bInv) / 1.1f;
		float g = c.golden;
		float ma = (1.f - g) * aPlain + g * aGold;
		float mb = (1.f - g) * bPlain + g * bGold;
		float depth = c.depth * DEPTH_MS;
		float da = c.delay[0] + depth * ma;
		float db = c.delay[1] + depth * mb;
		motion.a = da;
		motion.b = db;

		float ia, ib;
		if (c.monoIn || channels < 2) {
			float m = 0.5f * (x[0] + x[std::min(1, channels - 1)]);
			ia = ib = m;
		}
		else {
			ia = x[0];
			ib = x[1];
		}
		float gg = feedbackNow;
		float s2[2] = {lines[0].send, lines[1].send};
		if (c.diffuse) {
			for (int i = 0; i < 2; i++) {
				float& v = s2[i];
				for (Allpass& a : ap[i]) {
					float d = a.buf[a.pos];
					float w = v + 0.6f * d;
					a.buf[a.pos] = std::fabs(w) < 1e-15f ? 0.f : w;
					a.pos = (a.pos + 1) % a.buf.size();
					v = d - 0.6f * w;
				}
			}
		}
		float r = 0.70710678118654752440f;
		float sign = c.diffuse ? 1.f : -1.f;
		float fa = sign * gg * r * (s2[0] + s2[1]), fb = sign * gg * r * (s2[1] - s2[0]);
		bool on = c.diode > 0.f;
		float ddb = diodeDriveDb(c.diode);
		if (on && c.diodePlace == PRE) {
			float na = stages[2].run(ia, ddb, false, sr);
			float nb = stages[3].run(ib, ddb, false, sr);
			ia = na;
			ib = nb;
		}
		bool inLoop = on && c.diodePlace == LOOP;
		float wa = lines[0].run(ia, da, sr, f[0], env, release, drive, fa, hp, inLoop, ddb);
		float wb = lines[1].run(ib, db, sr, f[1], env, release, drive, fb, hp, inLoop, ddb);
		float k = 0.5f * c.width;
		float la = wa - k * wb, lb = wb - k * wa;
		float pa[2], pb[2];
		pan(la, panGain[0], pa);
		pan(lb, panGain[1], pb);
		float wet[2] = {0.5f * (pa[0] + pb[0]), 0.5f * (pa[1] + pb[1])};
		if (on && c.diodePlace == POST) {
			float w0 = stages[0].run(wet[0], ddb, false, sr);
			float w1 = stages[1].run(wet[1], ddb, false, sr);
			wet[0] = w0;
			wet[1] = w1;
		}
		float dryG = std::min(2.f * (1.f - c.mix), 1.f);
		float wetG = std::min(2.f * c.mix, 1.f) * 1.13f * makeupNow;
		if (channels < 2) {
			float yy = (dryG * x[0] + wetG * 0.5f * (wet[0] + wet[1])) * c.output;
			y[0] = y[1] = yy;
			return;
		}
		y[0] = (dryG * x[0] + wetG * wet[0]) * c.output;
		y[1] = (dryG * x[1] + wetG * wet[1]) * c.output;
	}
};

} // namespace chorus
