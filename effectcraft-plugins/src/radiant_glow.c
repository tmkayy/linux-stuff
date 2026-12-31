/*
 * Radiant Glow: a physically-inspired, multi-scale glow effect plug-in for EffectCraft
 * (WebAssembly ABI 1, see EffectCraft's docs/plugins.md).
 *
 * How it works
 *   1. Threshold: keep the pixels whose luminance is above Threshold (soft edge = Smoothness).
 *   2. Pyramid: repeatedly halve the image (2x2 average + [1 2 1] blur), so level k is the
 *      source blurred by roughly 2^k pixels. The number of levels follows Radius.
 *   3. Recombine: add the levels back up from the widest, each weighted by 2^(-k * falloff).
 *      With Falloff at 50 the weights are equal, which sums to an inverse-square-like light
 *      falloff: a hot core with a long, soft tail. Chromatic Aberration gives red a wider and
 *      blue a tighter falloff.
 *   4. Colour the glow (Saturation, Tint) and blend it onto the layer (Add, Screen, Glow Only).
 *
 * No imports, no libc: build with build.sh (WebAssembly) or build-native.sh.
 */

#include "common.h"

static const char MANIFEST[] =
	"{"
	"\"api\":1,"
	"\"id\":\"org.local.radiant-glow\","
	"\"name\":\"Radiant Glow\","
	"\"category\":\"Stylize\","
	"\"version\":\"1.0.0\","
	"\"author\":\"local\","
	"\"description\":\"Multi-scale glow with an inverse-square-like falloff, threshold, chromatic aberration and tint.\","
	"\"params\":["
	"{\"id\":\"radius\",\"name\":\"Radius\",\"type\":\"slider\",\"default\":150,\"min\":0,\"max\":4000,\"sliderMax\":1000,\"decimals\":1},"
	"{\"id\":\"intensity\",\"name\":\"Intensity\",\"type\":\"slider\",\"default\":1,\"min\":0,\"max\":100,\"sliderMax\":5,\"decimals\":2},"
	"{\"id\":\"threshold\",\"name\":\"Threshold\",\"type\":\"slider\",\"default\":0,\"min\":0,\"max\":100,\"decimals\":1},"
	"{\"id\":\"smoothness\",\"name\":\"Threshold Smoothness\",\"type\":\"slider\",\"default\":20,\"min\":0,\"max\":100,\"decimals\":1},"
	"{\"id\":\"falloff\",\"name\":\"Falloff\",\"type\":\"slider\",\"default\":50,\"min\":0,\"max\":100,\"decimals\":1},"
	"{\"id\":\"chroma\",\"name\":\"Chromatic Aberration\",\"type\":\"slider\",\"default\":0,\"min\":0,\"max\":100,\"decimals\":1},"
	"{\"id\":\"saturation\",\"name\":\"Glow Saturation\",\"type\":\"slider\",\"default\":100,\"min\":0,\"max\":300,\"sliderMax\":200,\"decimals\":1},"
	"{\"id\":\"tint_on\",\"name\":\"Tint\",\"type\":\"checkbox\",\"default\":false},"
	"{\"id\":\"tint_color\",\"name\":\"Tint Color\",\"type\":\"color\",\"default\":[1.0,0.45,0.1,1.0]},"
	"{\"id\":\"tint_mix\",\"name\":\"Tint Mix\",\"type\":\"slider\",\"default\":100,\"min\":0,\"max\":100,\"decimals\":1},"
	"{\"id\":\"blend\",\"name\":\"Blend Mode\",\"type\":\"popup\",\"options\":[\"Add\",\"Screen\",\"Glow Only\"],\"default\":0}"
	"]}";

/* Flattened parameter indices (colour takes four slots). */
enum {
	P_RADIUS, P_INTENSITY, P_THRESHOLD, P_SMOOTH, P_FALLOFF, P_CHROMA, P_SAT,
	P_TINT_ON, P_TINT_R, P_TINT_G, P_TINT_B, P_TINT_A, P_TINT_MIX, P_BLEND, P_COUNT
};

#define MAX_LEVELS 16

/* ---------------------------------------------------------------- math */

static float clampf(float x, float lo, float hi) { return x < lo ? lo : (x > hi ? hi : x); }
static float maxf(float a, float b) { return a > b ? a : b; }
static float minf(float a, float b) { return a < b ? a : b; }
static int floori(float x) { int i = (int)x; return (x < (float)i) ? i - 1 : i; }

/* log2 for x > 0 (double precision is plenty; only used once per frame) */
static double log2d(double x) {
	int e = 0;
	while (x >= 2.0) { x *= 0.5; e++; }
	while (x < 1.0) { x *= 2.0; e--; }
	/* ln(x) = 2 atanh((x-1)/(x+1)), x in [1,2) */
	double t = (x - 1.0) / (x + 1.0), t2 = t * t, term = t, s = 0.0;
	for (int n = 1; n < 40; n += 2) { s += term / n; term *= t2; }
	return e + 2.0 * s / 0.69314718055994530942;
}

/* 2^x */
static double exp2d(double x) {
	int i = (int)x;
	if (x < (double)i) i--;
	double f = (x - i) * 0.69314718055994530942, term = 1.0, s = 1.0;
	for (int n = 1; n < 30; n++) { term *= f / n; s += term; }
	while (i > 0) { s *= 2.0; i--; }
	while (i < 0) { s *= 0.5; i++; }
	return s;
}

static float smoothstep(float e0, float e1, float x) {
	if (e1 <= e0) return x >= e1 ? 1.0f : 0.0f;
	float t = clampf((x - e0) / (e1 - e0), 0.0f, 1.0f);
	return t * t * (3.0f - 2.0f * t);
}

/* ---------------------------------------------------------------- pyramid */

typedef struct { int w, h; float *d; } Level;

/* 2x2 average of `src` (w x h) into `dst` (ceil(w/2) x ceil(h/2)), with an optional threshold. */
static void downsample(const float *src, int w, int h, Level *dst, int thr_on, float t0, float t1) {
	int dw = dst->w, dh = dst->h;
	if (!thr_on) {
#pragma omp parallel for schedule(static)
		for (int y = 0; y < dh; y++) {
			const float *ra = src + (usize)(2 * y) * w * 4;
			const float *rb = 2 * y + 1 < h ? ra + (usize)w * 4 : ra;
			float *o = dst->d + (usize)y * dw * 4;
			for (int x = 0; x < dw; x++, o += 4, ra += 8, rb += 8) {
				int n = 2 * x + 1 < w ? 4 : 0;
				o[0] = (ra[0] + ra[n] + rb[0] + rb[n]) * 0.25f;
				o[1] = (ra[1] + ra[n + 1] + rb[1] + rb[n + 1]) * 0.25f;
				o[2] = (ra[2] + ra[n + 2] + rb[2] + rb[n + 2]) * 0.25f;
				o[3] = (ra[3] + ra[n + 3] + rb[3] + rb[n + 3]) * 0.25f;
			}
		}
		return;
	}
#pragma omp parallel for schedule(static)
	for (int y = 0; y < dh; y++) {
		const float *ra = src + (usize)(2 * y) * w * 4;
		const float *rb = 2 * y + 1 < h ? ra + (usize)w * 4 : ra;
		float *o = dst->d + (usize)y * dw * 4;
		for (int x = 0; x < dw; x++, o += 4, ra += 8, rb += 8) {
			int n = 2 * x + 1 < w ? 4 : 0;
			const float *q[4] = {ra, ra + n, rb, rb + n};
			float s0 = 0, s1 = 0, s2 = 0, s3 = 0;
			for (int i = 0; i < 4; i++) {
				const float *c = q[i];
				float l = 0.2126f * c[0] + 0.7152f * c[1] + 0.0722f * c[2];
				if (l < t0) continue; /* below the threshold */
				float k = l >= t1 ? 0.25f : 0.25f * smoothstep(t0, t1, l);
				s0 += c[0] * k; s1 += c[1] * k; s2 += c[2] * k; s3 += c[3] * k;
			}
			o[0] = s0; o[1] = s1; o[2] = s2; o[3] = s3;
		}
	}
}

/* Separable [1 2 1]/4 blur in place, clamped edges; tmp holds at least w*h*4 floats. */
static void blur121(Level *l, float *tmp) {
	int w = l->w, h = l->h;
	float *d = l->d;
#pragma omp parallel for schedule(static)
	for (int y = 0; y < h; y++) {
		const float *r = d + (usize)y * w * 4;
		float *o = tmp + (usize)y * w * 4;
		int last = (w - 1) * 4;
		for (int c = 0; c < 4; c++) {
			int n = w > 1 ? 4 : 0;
			o[c] = 0.25f * (r[c] + r[n + c]) + 0.5f * r[c];
			o[last + c] = 0.25f * (r[last - n + c] + r[last + c]) + 0.5f * r[last + c];
		}
		for (int i = 4; i < last; i++) o[i] = 0.25f * (r[i - 4] + r[i + 4]) + 0.5f * r[i];
	}
#pragma omp parallel for schedule(static)
	for (int y = 0; y < h; y++) {
		int yu = y > 0 ? y - 1 : 0, yd = y + 1 < h ? y + 1 : h - 1;
		const float *a = tmp + (usize)yu * w * 4, *b = tmp + (usize)y * w * 4, *c = tmp + (usize)yd * w * 4;
		float *o = d + (usize)y * w * 4;
		for (int i = 0; i < w * 4; i++) o[i] = 0.25f * (a[i] + c[i]) + 0.5f * b[i];
	}
}

/* Bilinear lookup tables for sampling a half-resolution level at full-resolution pixel centres. */
typedef struct { int *i0, *i1; float *t; } Axis;

static int alloc_axis(Axis *a, int n) {
	a->i0 = (int *)scratch((usize)n * 4u);
	a->i1 = (int *)scratch((usize)n * 4u);
	a->t = (float *)scratch((usize)n * 4u);
	return a->i0 && a->i1 && a->t;
}

static void fill_axis(Axis *a, int n_full, int n_half) {
	for (int x = 0; x < n_full; x++) {
		float f = 0.5f * (float)x - 0.25f; /* (x + 0.5) / 2 - 0.5 */
		int i = floori(f);
		float t = f - (float)i;
		int i0 = i < 0 ? 0 : (i >= n_half ? n_half - 1 : i);
		int i1 = i + 1 < 0 ? 0 : (i + 1 >= n_half ? n_half - 1 : i + 1);
		a->i0[x] = i0; a->i1[x] = i1; a->t[x] = t;
	}
}

/* one row of `src` at the height of full-resolution row y, still at src's width */
static inline void mix_row(const Level *src, const Axis *ay, int y, float *out) {
	const float *a = src->d + (usize)ay->i0[y] * src->w * 4;
	const float *b = src->d + (usize)ay->i1[y] * src->w * 4;
	float t = ay->t[y];
	for (int i = 0; i < src->w * 4; i++) out[i] = a[i] + (b[i] - a[i]) * t;
}

/* ---------------------------------------------------------------- render */

static int render(float *px, int w, int h, const double *p, double time, double scale) {
	(void)time;
	usize n = (usize)w * h;

	double R = p[P_RADIUS] * (scale > 0.0 ? scale : 1.0);
	float intensity = (float)p[P_INTENSITY];
	float thr = (float)(p[P_THRESHOLD] / 100.0);
	float soft = (float)(p[P_SMOOTH] / 100.0) * 0.5f;
	float falloff = (float)(p[P_FALLOFF] / 100.0);
	float chroma = (float)(p[P_CHROMA] / 100.0);
	float sat = (float)(p[P_SAT] / 100.0);
	int tint_on = p[P_TINT_ON] != 0.0;
	float tint[3] = {(float)p[P_TINT_R], (float)p[P_TINT_G], (float)p[P_TINT_B]};
	float tint_mix = (float)(p[P_TINT_MIX] / 100.0);
	int blend = (int)(p[P_BLEND] + 0.5);

	int glow_only = blend == 2;
	if (R < 0.5 || intensity <= 0.0f) {
		if (glow_only) for (usize i = 0; i < n * 4; i++) px[i] = 0.0f;
		return 0;
	}

	/* How many pyramid levels the radius asks for (fractional, so animating Radius is smooth). */
	double lf = log2d(R) - 1.0;
	double fade = 1.0, frac = 1.0;
	int L;
	if (lf < 1.0) { L = 1; fade = R / 4.0; if (fade > 1.0) fade = 1.0; }
	else { L = (int)lf; if ((double)L < lf - 1e-9) L++; frac = lf - (L - 1); }
	/* Never go below 1x1. */
	int maxL = 0;
	for (int lw = w, lh = h; maxL < MAX_LEVELS && (lw > 1 || lh > 1); maxL++) { lw = (lw + 1) / 2; lh = (lh + 1) / 2; }
	if (maxL < 1) maxL = 1;
	if (L > maxL) { L = maxL; frac = 1.0; }

	/* Per-channel level weights: 2^(-k * g), g in [-1, 1]; chroma spreads red wider, blue tighter. */
	float wts[MAX_LEVELS + 1][3];
	double g = (falloff - 0.5) * 2.0;
	double gc[3] = {g - chroma, g, g + chroma};
	for (int c = 0; c < 3; c++) {
		double sum = 0.0, raw[MAX_LEVELS + 1];
		for (int k = 1; k <= L; k++) {
			raw[k] = exp2d(-(double)k * gc[c]);
			if (k == L) raw[k] *= frac;
			sum += raw[k];
		}
		for (int k = 1; k <= L; k++) wts[k][c] = (float)(sum > 0.0 ? raw[k] / sum * fade : 0.0);
	}

	/* Build the pyramid. */
	scratch_reset();
	Level lev[MAX_LEVELS + 1];
	int lw = w, lh = h;
	for (int k = 1; k <= L; k++) {
		lw = (lw + 1) / 2; lh = (lh + 1) / 2;
		lev[k].w = lw; lev[k].h = lh;
		lev[k].d = (float *)scratch((usize)lw * lh * 16u);
		if (!lev[k].d) return 2;
	}
	float *tmp = (float *)scratch((usize)lev[1].w * lev[1].h * 16u);
	if (!tmp) return 2;

	downsample(px, w, h, &lev[1], thr > 0.0f, thr - soft, thr + soft);
	blur121(&lev[1], tmp);
	for (int k = 2; k <= L; k++) {
		downsample(lev[k - 1].d, lev[k - 1].w, lev[k - 1].h, &lev[k], 0, 0, 0);
		blur121(&lev[k], tmp);
	}

	/* Recombine from the widest level down: lev[k] = w_k * lev[k] + upsample(lev[k+1]). */
	{
		Level *t = &lev[L];
		usize m = (usize)t->w * t->h;
		for (usize i = 0; i < m; i++) {
			float *q = t->d + i * 4;
			q[0] *= wts[L][0]; q[1] *= wts[L][1]; q[2] *= wts[L][2]; q[3] *= wts[L][1];
		}
	}
	/* one row buffer per band, wide enough for level 1 */
	usize rn = (usize)lev[1].w * 4 + 16;
	float *rows = (float *)scratch(rn * BANDS * sizeof(float));
	if (!rows) return 2;
	/* the axis tables are largest for the full frame: allocate once, refill per level */
	Axis ax, ay;
	if (!alloc_axis(&ax, w) || !alloc_axis(&ay, h)) return 2;

	for (int k = L - 1; k >= 1; k--) {
		int kw = lev[k].w, kh = lev[k].h;
		fill_axis(&ax, kw, lev[k + 1].w);
		fill_axis(&ay, kh, lev[k + 1].h);
		float wr = wts[k][0], wg = wts[k][1], wb = wts[k][2];
#pragma omp parallel for schedule(static)
		for (int band = 0; band < BANDS; band++) {
			float *m = rows + rn * band;
			int y1 = (int)((long long)kh * (band + 1) / BANDS);
			for (int y = (int)((long long)kh * band / BANDS); y < y1; y++) {
				float *q = lev[k].d + (usize)y * kw * 4;
				mix_row(&lev[k + 1], &ay, y, m);
				for (int x = 0; x < kw; x++, q += 4) {
					const float *a = m + ax.i0[x] * 4, *b = m + ax.i1[x] * 4;
					float t = ax.t[x];
					q[0] = q[0] * wr + a[0] + (b[0] - a[0]) * t;
					q[1] = q[1] * wg + a[1] + (b[1] - a[1]) * t;
					q[2] = q[2] * wb + a[2] + (b[2] - a[2]) * t;
					q[3] = q[3] * wg + a[3] + (b[3] - a[3]) * t;
				}
			}
		}
	}

	/* Upsample the combined glow to full resolution, colour it and blend it onto the layer. */
	fill_axis(&ax, w, lev[1].w);
	fill_axis(&ay, h, lev[1].h);
	int tinted = tint_on && tint_mix > 0.0f;
#pragma omp parallel for schedule(static)
	for (int band = 0; band < BANDS; band++) {
		float *m = rows + rn * band;
		int y1 = (int)((long long)h * (band + 1) / BANDS);
		for (int y = (int)((long long)h * band / BANDS); y < y1; y++) {
			float *q = px + (usize)y * w * 4;
			mix_row(&lev[1], &ay, y, m);
			for (int i = 0; i < lev[1].w * 4; i++) m[i] = m[i] > 0.0f ? m[i] * intensity : 0.0f;
			for (int x = 0; x < w; x++, q += 4) {
				const float *c0 = m + ax.i0[x] * 4, *c1 = m + ax.i1[x] * 4;
				float t = ax.t[x];
				float r = c0[0] + (c1[0] - c0[0]) * t;
				float g = c0[1] + (c1[1] - c0[1]) * t;
				float b = c0[2] + (c1[2] - c0[2]) * t;
				if (sat != 1.0f || tinted) {
					float lum = 0.2126f * r + 0.7152f * g + 0.0722f * b;
					if (sat != 1.0f) {
						r = maxf(lum + (r - lum) * sat, 0.0f);
						g = maxf(lum + (g - lum) * sat, 0.0f);
						b = maxf(lum + (b - lum) * sat, 0.0f);
					}
					if (tinted) {
						r += (lum * tint[0] - r) * tint_mix;
						g += (lum * tint[1] - g) * tint_mix;
						b += (lum * tint[2] - b) * tint_mix;
					}
				}
				float a = q[3];
				if (blend == 0) { /* Add */
					q[0] += r; q[1] += g; q[2] += b;
					if (a != 1.0f) q[3] = a + (1.0f - a) * minf(maxf(r, maxf(g, b)), 1.0f);
				} else if (blend == 1) { /* Screen (on 0-1 glow values) */
					float sr = minf(r, 1.0f), sg = minf(g, 1.0f), sb = minf(b, 1.0f);
					q[0] += sr - q[0] * sr;
					q[1] += sg - q[1] * sg;
					q[2] += sb - q[2] * sb;
					if (a != 1.0f) q[3] = a + (1.0f - a) * maxf(sr, maxf(sg, sb));
				} else { /* Glow Only */
					q[0] = r; q[1] = g; q[2] = b;
					q[3] = minf(maxf(r, maxf(g, b)), 1.0f);
				}
			}
		}
	}
	return 0;
}

PLUGIN(radiant_glow)
