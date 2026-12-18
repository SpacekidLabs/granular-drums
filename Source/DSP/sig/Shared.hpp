// The small helpers the signature engines share (Rng, Biquad, coef, nextPow2, rem1), taken out of
// PHASER's Phaser.hpp unchanged so the free engines (DELAY, REVERB, CHORUS) keep their sound bit for bit
// without PHASER itself (a paid effect) in this open plug-in. Still in namespace phaser, as before.
#pragma once
#include <cmath>
#include <cstdint>
#include <vector>
#include <algorithm>

namespace phaser {

static const float TAU = 6.28318530717958647692f;
static const float PI = 3.14159265358979323846f;

// ---------------------------------------------------------------- dsp.rs

struct Rng {
	uint32_t s;
	explicit Rng(uint32_t seed = 1) : s(seed < 1 ? 1 : seed) {}
	uint32_t nextU32() {
		uint32_t x = s;
		x ^= x << 13;
		x ^= x >> 17;
		x ^= x << 5;
		s = x;
		return x;
	}
	float uniform() { return (float) (nextU32() >> 8) / (float) (1u << 24); }
	float bipolar() { return uniform() * 2.f - 1.f; }
	float range(float a, float b) { return a + (b - a) * uniform(); }
	bool chance(float p) { return uniform() < p; }
};

enum Kind { LP, HP, BP, PEAK, LOW_SHELF, HIGH_SHELF, AP };

struct Biquad {
	float c[5] = {1.f, 0.f, 0.f, 0.f, 0.f};
	float z1 = 0.f, z2 = 0.f;
	void set(Kind kind, float sr, float f, float q, float db) {
		f = std::min(std::max(f, 10.f), sr * 0.45f);
		float w = TAU * f / sr;
		float s = std::sin(w), co = std::cos(w);
		float alpha = s / (2.f * std::max(q, 0.05f));
		float a = std::pow(10.f, db / 40.f);
		float b0, b1, b2, a0, a1, a2;
		switch (kind) {
			case LP: b0 = (1.f - co) / 2.f; b1 = 1.f - co; b2 = (1.f - co) / 2.f; a0 = 1.f + alpha; a1 = -2.f * co; a2 = 1.f - alpha; break;
			case HP: b0 = (1.f + co) / 2.f; b1 = -(1.f + co); b2 = (1.f + co) / 2.f; a0 = 1.f + alpha; a1 = -2.f * co; a2 = 1.f - alpha; break;
			case BP: b0 = alpha; b1 = 0.f; b2 = -alpha; a0 = 1.f + alpha; a1 = -2.f * co; a2 = 1.f - alpha; break;
			case PEAK: b0 = 1.f + alpha * a; b1 = -2.f * co; b2 = 1.f - alpha * a; a0 = 1.f + alpha / a; a1 = -2.f * co; a2 = 1.f - alpha / a; break;
			case AP: b0 = 1.f - alpha; b1 = -2.f * co; b2 = 1.f + alpha; a0 = 1.f + alpha; a1 = -2.f * co; a2 = 1.f - alpha; break; // prism's dsp.rs
			default: {
				// shelves, slope 1 (the compressor's dsp.rs)
				float s2 = 2.f * std::sqrt(a) * (s / 2.f * 1.41421356237309504880f);
				if (kind == LOW_SHELF) {
					b0 = a * ((a + 1.f) - (a - 1.f) * co + s2); b1 = 2.f * a * ((a - 1.f) - (a + 1.f) * co); b2 = a * ((a + 1.f) - (a - 1.f) * co - s2);
					a0 = (a + 1.f) + (a - 1.f) * co + s2; a1 = -2.f * ((a - 1.f) + (a + 1.f) * co); a2 = (a + 1.f) + (a - 1.f) * co - s2;
				}
				else {
					b0 = a * ((a + 1.f) + (a - 1.f) * co + s2); b1 = -2.f * a * ((a - 1.f) + (a + 1.f) * co); b2 = a * ((a + 1.f) + (a - 1.f) * co - s2);
					a0 = (a + 1.f) - (a - 1.f) * co + s2; a1 = 2.f * ((a - 1.f) - (a + 1.f) * co); a2 = (a + 1.f) - (a - 1.f) * co - s2;
				}
				break;
			}
		}
		c[0] = b0 / a0; c[1] = b1 / a0; c[2] = b2 / a0; c[3] = a1 / a0; c[4] = a2 / a0;
	}
	Biquad() {}
	Biquad(Kind kind, float sr, float f, float q, float db) { set(kind, sr, f, q, db); }
	float run(float x) {
		float y = c[0] * x + z1;
		z1 = c[1] * x - c[3] * y + z2;
		z2 = c[2] * x - c[4] * y;
		if (!std::isfinite(y)) {
			reset();
			return 0.f;
		}
		return y;
	}
	void reset() { z1 = z2 = 0.f; }
};

inline float coef(float sr, float seconds) { return 1.f - std::exp(-1.f / (sr * std::max(seconds, 1e-5f))); }

inline size_t nextPow2(size_t n) {
	size_t p = 1;
	while (p < n) p <<= 1;
	return p;
}

inline double rem1(double p) {
	double r = std::fmod(p, 1.0);
	return r < 0.0 ? r + 1.0 : r;
}

} // namespace phaser
