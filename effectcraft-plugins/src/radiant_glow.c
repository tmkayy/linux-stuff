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
 * No imports, no libc: build with
 *   clang --target=wasm32 -O2 -nostdlib -Wl,--no-entry -Wl,--export-dynamic -o radiant_glow.wasm radiant_glow.c
 */

typedef unsigned int u32;
typedef unsigned long usize;

#define EXPORT(n) __attribute__((export_name(#n)))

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

/* ---------------------------------------------------------------- memory */

extern unsigned char __heap_base;
static u32 io_cap = 0; /* bytes reserved for the host's params + pixels buffer */
static u32 sp = 0;     /* scratch bump pointer */

static u32 align16(u32 x) { return (x + 15u) & ~15u; }
static u32 heap_start(void) { return align16((u32)(usize)&__heap_base); }

static int ensure_mem(u32 end) {
	u32 have_pages = (u32)__builtin_wasm_memory_size(0);
	u32 need_pages = (end + 65535u) / 65536u;
	if (need_pages <= have_pages) return 1;
	return __builtin_wasm_memory_grow(0, need_pages - have_pages) != (usize)-1;
}

EXPORT(ec_alloc) int ec_alloc(int bytes) {
	u32 base = heap_start();
	u32 b = bytes > 0 ? align16((u32)bytes) : 16u;
	if (b > io_cap) {
		if (!ensure_mem(base + b)) return 0;
		io_cap = b;
	}
	return (int)base;
}

static void scratch_reset(void) { sp = align16(heap_start() + io_cap); }

static void *scratch(u32 bytes) {
	u32 p = sp;
	u32 end = p + align16(bytes);
	if (end < p || end > 0x40000000u || !ensure_mem(end)) return 0;
	sp = end;
	return (void *)(usize)p;
}

EXPORT(ec_api_version) int ec_api_version(void) { return 1; }
EXPORT(ec_manifest_ptr) int ec_manifest_ptr(void) { return (int)(usize)MANIFEST; }
EXPORT(ec_manifest_len) int ec_manifest_len(void) { return (int)(sizeof(MANIFEST) - 1); }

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
	for (int y = 0; y < dh; y++) {
		int ya = 2 * y, yb = 2 * y + 1 < h ? 2 * y + 1 : h - 1;
		float *o = dst->d + (usize)y * dw * 4;
		for (int x = 0; x < dw; x++) {
			int xa = 2 * x, xb = 2 * x + 1 < w ? 2 * x + 1 : w - 1;
			const float *p[4] = {
				src + ((usize)ya * w + xa) * 4, src + ((usize)ya * w + xb) * 4,
				src + ((usize)yb * w + xa) * 4, src + ((usize)yb * w + xb) * 4,
			};
			float acc[4] = {0, 0, 0, 0};
			for (int i = 0; i < 4; i++) {
				float k = 0.25f;
				if (thr_on) {
					float l = 0.2126f * p[i][0] + 0.7152f * p[i][1] + 0.0722f * p[i][2];
					k *= smoothstep(t0, t1, l);
				}
				acc[0] += p[i][0] * k; acc[1] += p[i][1] * k;
				acc[2] += p[i][2] * k; acc[3] += p[i][3] * k;
			}
			o[x * 4 + 0] = acc[0]; o[x * 4 + 1] = acc[1];
			o[x * 4 + 2] = acc[2]; o[x * 4 + 3] = acc[3];
		}
	}
}

/* Separable [1 2 1]/4 blur in place, clamped edges; tmp holds at least w*h*4 floats. */
static void blur121(Level *l, float *tmp) {
	int w = l->w, h = l->h;
	float *d = l->d;
	for (int y = 0; y < h; y++) {
		const float *r = d + (usize)y * w * 4;
		float *o = tmp + (usize)y * w * 4;
		for (int x = 0; x < w; x++) {
			int xl = x > 0 ? x - 1 : 0, xr = x + 1 < w ? x + 1 : w - 1;
			for (int c = 0; c < 4; c++)
				o[x * 4 + c] = 0.25f * r[xl * 4 + c] + 0.5f * r[x * 4 + c] + 0.25f * r[xr * 4 + c];
		}
	}
	for (int y = 0; y < h; y++) {
		int yu = y > 0 ? y - 1 : 0, yd = y + 1 < h ? y + 1 : h - 1;
		const float *a = tmp + (usize)yu * w * 4, *b = tmp + (usize)y * w * 4, *c2 = tmp + (usize)yd * w * 4;
		float *o = d + (usize)y * w * 4;
		for (int i = 0; i < w * 4; i++) o[i] = 0.25f * a[i] + 0.5f * b[i] + 0.25f * c2[i];
	}
}

/* Bilinear lookup tables for sampling a half-resolution level at full-resolution pixel centres. */
typedef struct { int *i0, *i1; float *t; } Axis;

static int make_axis(Axis *a, int n_full, int n_half) {
	a->i0 = (int *)scratch((u32)n_full * 4u);
	a->i1 = (int *)scratch((u32)n_full * 4u);
	a->t = (float *)scratch((u32)n_full * 4u);
	if (!a->i0 || !a->i1 || !a->t) return 0;
	for (int x = 0; x < n_full; x++) {
		float f = 0.5f * (float)x - 0.25f; /* (x + 0.5) / 2 - 0.5 */
		int i = floori(f);
		float t = f - (float)i;
		int i0 = i < 0 ? 0 : (i >= n_half ? n_half - 1 : i);
		int i1 = i + 1 < 0 ? 0 : (i + 1 >= n_half ? n_half - 1 : i + 1);
		a->i0[x] = i0; a->i1[x] = i1; a->t[x] = t;
	}
	return 1;
}

static inline void sample(const Level *src, const Axis *ax, const Axis *ay, int x, int y, float out[4]) {
	const float *r0 = src->d + (usize)ay->i0[y] * src->w * 4;
	const float *r1 = src->d + (usize)ay->i1[y] * src->w * 4;
	int a = ax->i0[x] * 4, b = ax->i1[x] * 4;
	float tx = ax->t[x], ty = ay->t[y];
	for (int c = 0; c < 4; c++) {
		float top = r0[a + c] + (r0[b + c] - r0[a + c]) * tx;
		float bot = r1[a + c] + (r1[b + c] - r1[a + c]) * tx;
		out[c] = top + (bot - top) * ty;
	}
}

/* ---------------------------------------------------------------- render */

EXPORT(ec_render)
int ec_render(int pixels, int width, int height, int params, int nparams, double time, double scale) {
	(void)time;
	if (nparams < P_COUNT) return 1;
	if (width <= 0 || height <= 0) return 0;
	const double *p = (const double *)(usize)params;
	float *px = (float *)(usize)pixels;
	int w = width, h = height;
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
		lev[k].d = (float *)scratch((u32)lw * (u32)lh * 16u);
		if (!lev[k].d) return 2;
	}
	float *tmp = (float *)scratch((u32)lev[1].w * (u32)lev[1].h * 16u);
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
	for (int k = L - 1; k >= 1; k--) {
		u32 mark = sp;
		Axis ax, ay;
		if (!make_axis(&ax, lev[k].w, lev[k + 1].w) || !make_axis(&ay, lev[k].h, lev[k + 1].h)) return 2;
		float wr = wts[k][0], wg = wts[k][1], wb = wts[k][2];
		for (int y = 0; y < lev[k].h; y++) {
			float *row = lev[k].d + (usize)y * lev[k].w * 4;
			for (int x = 0; x < lev[k].w; x++) {
				float s[4];
				sample(&lev[k + 1], &ax, &ay, x, y, s);
				float *q = row + x * 4;
				q[0] = q[0] * wr + s[0]; q[1] = q[1] * wg + s[1];
				q[2] = q[2] * wb + s[2]; q[3] = q[3] * wg + s[3];
			}
		}
		sp = mark;
	}

	/* Upsample the combined glow to full resolution, colour it and blend it onto the layer. */
	Axis ax, ay;
	if (!make_axis(&ax, w, lev[1].w) || !make_axis(&ay, h, lev[1].h)) return 2;
	for (int y = 0; y < h; y++) {
		float *row = px + (usize)y * w * 4;
		for (int x = 0; x < w; x++) {
			float gl[4];
			sample(&lev[1], &ax, &ay, x, y, gl);
			float r = maxf(gl[0], 0.0f) * intensity, gg = maxf(gl[1], 0.0f) * intensity, b = maxf(gl[2], 0.0f) * intensity;
			float lum = 0.2126f * r + 0.7152f * gg + 0.0722f * b;
			if (sat != 1.0f) {
				r = maxf(lum + (r - lum) * sat, 0.0f);
				gg = maxf(lum + (gg - lum) * sat, 0.0f);
				b = maxf(lum + (b - lum) * sat, 0.0f);
			}
			if (tint_on && tint_mix > 0.0f) {
				r += (lum * tint[0] - r) * tint_mix;
				gg += (lum * tint[1] - gg) * tint_mix;
				b += (lum * tint[2] - b) * tint_mix;
			}
			float gmax = minf(maxf(r, maxf(gg, b)), 1.0f);
			float *q = row + x * 4;
			float a = q[3];
			if (blend == 0) { /* Add */
				q[0] += r; q[1] += gg; q[2] += b;
				q[3] = a + (1.0f - a) * gmax;
			} else if (blend == 1) { /* Screen (on 0-1 glow values) */
				float sr = minf(r, 1.0f), sg = minf(gg, 1.0f), sb = minf(b, 1.0f);
				q[0] = q[0] + sr - q[0] * sr;
				q[1] = q[1] + sg - q[1] * sg;
				q[2] = q[2] + sb - q[2] * sb;
				q[3] = a + (1.0f - a) * gmax;
			} else { /* Glow Only */
				q[0] = r; q[1] = gg; q[2] = b;
				q[3] = gmax;
			}
		}
	}
	return 0;
}
