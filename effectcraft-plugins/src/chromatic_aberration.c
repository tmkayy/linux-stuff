/*
 * Chromatic Aberration: lens-style colour fringing for EffectCraft (WebAssembly ABI 1,
 * see EffectCraft's docs/plugins.md). Laid out like the After Effects plug-in of the same
 * name: Amount, Power, Center, then Blur / Random / Color / Vignetting groups and Limiter.
 *
 * How it works
 *   Every pixel looks back along the line to Center. Each colour channel is read from a
 *   slightly different point on that line, so the channels drift apart towards the edges.
 *   The drift at distance r is  Amount * 2% * r^Power  of the half-diagonal (r = 1 at the
 *   half-diagonal), so Power 1 is a plain lens scale and higher Power keeps the centre clean
 *   and pushes the fringes to the edges.
 *   Blur smears each channel along the same line (a radial blur), Random jitters the amount
 *   and the centre over time, Color picks which channels split (or a full spectrum), and
 *   Vignetting darkens towards the edges. Limiter keeps the fringes inside the frame (edge
 *   pixels are repeated instead of going transparent) and clamps colours to 0..1.
 *
 * No imports, no libc: build with
 *   clang --target=wasm32 -O2 -nostdlib -Wl,--no-entry -Wl,--export-dynamic \
 *         -o chromatic_aberration.wasm chromatic_aberration.c
 */

typedef unsigned int u32;
typedef unsigned long usize;

#define EXPORT(n) __attribute__((export_name(#n)))

static const char MANIFEST[] =
	"{\"api\":2,\"id\":\"org.local.chromatic-aberration\",\"name\":\"Chromatic Aberration\","
	"\"category\":\"Stylize\",\"version\":\"1.0.0\",\"author\":\"local\","
	"\"description\":\"Lens-style colour fringing that grows towards the edges of the frame.\","
	"\"params\":["
	"{\"id\":\"amount\",\"name\":\"Amount\",\"type\":\"slider\",\"default\":1,\"min\":0,\"max\":100,\"sliderMax\":10,\"decimals\":2},"
	"{\"id\":\"power\",\"name\":\"Power\",\"type\":\"slider\",\"default\":2,\"min\":0.1,\"max\":10,\"sliderMin\":0.5,\"sliderMax\":6,\"decimals\":2},"
	"{\"id\":\"center\",\"name\":\"Center\",\"type\":\"point\",\"default\":[0.5,0.5]},"
	"{\"id\":\"blur\",\"name\":\"Blur Amount\",\"group\":\"Blur\",\"type\":\"slider\",\"default\":0,\"min\":0,\"max\":100,\"decimals\":1},"
	"{\"id\":\"blur_quality\",\"name\":\"Blur Quality\",\"group\":\"Blur\",\"type\":\"slider\",\"default\":8,\"min\":2,\"max\":32,\"decimals\":0},"
	"{\"id\":\"rand_amount\",\"name\":\"Random Amount\",\"group\":\"Random\",\"type\":\"slider\",\"default\":0,\"min\":0,\"max\":100,\"decimals\":1},"
	"{\"id\":\"rand_offset\",\"name\":\"Random Center Offset\",\"group\":\"Random\",\"type\":\"slider\",\"default\":0,\"min\":0,\"max\":2000,\"sliderMax\":200,\"decimals\":1},"
	"{\"id\":\"rand_speed\",\"name\":\"Random Speed\",\"group\":\"Random\",\"type\":\"slider\",\"default\":12,\"min\":0,\"max\":120,\"sliderMax\":60,\"decimals\":1},"
	"{\"id\":\"rand_seed\",\"name\":\"Random Seed\",\"group\":\"Random\",\"type\":\"slider\",\"default\":0,\"min\":0,\"max\":10000,\"sliderMax\":100,\"decimals\":0},"
	"{\"id\":\"color_mode\",\"name\":\"Color Split\",\"group\":\"Color\",\"type\":\"popup\",\"options\":[\"Red / Blue\",\"Red / Cyan\",\"Green / Magenta\",\"Blue / Yellow\",\"Spectrum\"],\"default\":0},"
	"{\"id\":\"reverse\",\"name\":\"Reverse Colors\",\"group\":\"Color\",\"type\":\"checkbox\",\"default\":false},"
	"{\"id\":\"vig_amount\",\"name\":\"Vignette Amount\",\"group\":\"Vignetting\",\"type\":\"slider\",\"default\":0,\"min\":0,\"max\":100,\"decimals\":1},"
	"{\"id\":\"vig_size\",\"name\":\"Vignette Size\",\"group\":\"Vignetting\",\"type\":\"slider\",\"default\":100,\"min\":1,\"max\":300,\"sliderMax\":200,\"decimals\":1},"
	"{\"id\":\"vig_soft\",\"name\":\"Vignette Softness\",\"group\":\"Vignetting\",\"type\":\"slider\",\"default\":50,\"min\":0,\"max\":100,\"decimals\":1},"
	"{\"id\":\"limiter\",\"name\":\"Limiter\",\"type\":\"checkbox\",\"default\":true}"
	"]}";

enum {
	P_AMOUNT, P_POWER, P_CX, P_CY,
	P_BLUR, P_BLUR_Q,
	P_RAND_AMT, P_RAND_OFF, P_RAND_SPEED, P_RAND_SEED,
	P_COLOR, P_REVERSE,
	P_VIG_AMT, P_VIG_SIZE, P_VIG_SOFT,
	P_LIMITER,
	P_COUNT
};

/* ---------------------------------------------------------------- memory */

extern unsigned char __heap_base;
static u32 io_cap = 0;
static u32 sp = 0;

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
static float absf(float x) { return x < 0.0f ? -x : x; }
static float maxf(float a, float b) { return a > b ? a : b; }
static int floori(float x) { int i = (int)x; return (x < (float)i) ? i - 1 : i; }

static double log2d(double x) {
	int e = 0;
	while (x >= 2.0) { x *= 0.5; e++; }
	while (x < 1.0) { x *= 2.0; e--; }
	double t = (x - 1.0) / (x + 1.0), t2 = t * t, term = t, s = 0.0;
	for (int n = 1; n < 40; n += 2) { s += term / n; term *= t2; }
	return e + 2.0 * s / 0.69314718055994530942;
}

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

/* integer hash -> [0, 1) */
static float hash01(u32 x) {
	x ^= x >> 16; x *= 0x7feb352du;
	x ^= x >> 15; x *= 0x846ca68bu;
	x ^= x >> 16;
	return (float)(x >> 8) * (1.0f / 16777216.0f);
}

/* ---------------------------------------------------------------- sampling */

typedef struct { const float *d; int w, h, clamp; } Src;

/* bilinear read of premultiplied RGBA at (x, y), pixel centres at +0.5 */
static void sample(const Src *s, float x, float y, float out[4]) {
	x -= 0.5f; y -= 0.5f;
	int x0 = floori(x), y0 = floori(y);
	float fx = x - (float)x0, fy = y - (float)y0;
	if (x0 >= 0 && y0 >= 0 && x0 + 1 < s->w && y0 + 1 < s->h) {
		const float *p0 = s->d + ((usize)y0 * s->w + x0) * 4;
		const float *p1 = p0 + (usize)s->w * 4;
		for (int c = 0; c < 4; c++) {
			float t0 = p0[c] + (p0[4 + c] - p0[c]) * fx;
			float t1 = p1[c] + (p1[4 + c] - p1[c]) * fx;
			out[c] = t0 + (t1 - t0) * fy;
		}
		return;
	}
	out[0] = out[1] = out[2] = out[3] = 0.0f;
	for (int j = 0; j < 2; j++) {
		int yy = y0 + j;
		float wy = j ? fy : 1.0f - fy;
		if (wy == 0.0f) continue;
		if (yy < 0 || yy >= s->h) {
			if (!s->clamp) continue;
			yy = yy < 0 ? 0 : s->h - 1;
		}
		for (int i = 0; i < 2; i++) {
			int xx = x0 + i;
			float wgt = wy * (i ? fx : 1.0f - fx);
			if (wgt == 0.0f) continue;
			if (xx < 0 || xx >= s->w) {
				if (!s->clamp) continue;
				xx = xx < 0 ? 0 : s->w - 1;
			}
			const float *p = s->d + ((usize)yy * s->w + xx) * 4;
			out[0] += wgt * p[0]; out[1] += wgt * p[1];
			out[2] += wgt * p[2]; out[3] += wgt * p[3];
		}
	}
}

/* bilinear read of one channel and alpha; fast path when all four texels are inside */
static inline void sample2(const Src *s, float x, float y, int c, float *val, float *alpha) {
	x -= 0.5f; y -= 0.5f;
	int x0 = floori(x), y0 = floori(y);
	float fx = x - (float)x0, fy = y - (float)y0;
	if (x0 >= 0 && y0 >= 0 && x0 + 1 < s->w && y0 + 1 < s->h) {
		const float *p0 = s->d + ((usize)y0 * s->w + x0) * 4;
		const float *p1 = p0 + (usize)s->w * 4;
		float t0 = p0[c] + (p0[4 + c] - p0[c]) * fx;
		float t1 = p1[c] + (p1[4 + c] - p1[c]) * fx;
		float a0 = p0[3] + (p0[7] - p0[3]) * fx;
		float a1 = p1[3] + (p1[7] - p1[3]) * fx;
		*val = t0 + (t1 - t0) * fy;
		*alpha = a0 + (a1 - a0) * fy;
		return;
	}
	float o[4];
	sample(s, x + 0.5f, y + 0.5f, o);
	*val = o[c];
	*alpha = o[3];
}

#define LUT_N 1024
#define LUT_MAX 3.0f
#define MAX_TAPS 64

EXPORT(ec_render)
int ec_render(int pixels, int width, int height, int params, int nparams, double time, double scale) {
	if (nparams < P_COUNT) return 1;
	if (width <= 0 || height <= 0) return 0;
	const double *p = (const double *)(usize)params;
	float *px = (float *)(usize)pixels;
	int w = width, h = height;
	usize n = (usize)w * h;
	if (scale <= 0.0) scale = 1.0;

	double amount = p[P_AMOUNT];
	double power = p[P_POWER] < 0.01 ? 0.01 : p[P_POWER];
	float cx = (float)p[P_CX], cy = (float)p[P_CY];
	float blur = (float)clampf((float)(p[P_BLUR] / 100.0), 0.0f, 1.0f);
	int blur_q = (int)(p[P_BLUR_Q] + 0.5);
	float rand_amt = (float)(p[P_RAND_AMT] / 100.0);
	float rand_off = (float)(p[P_RAND_OFF] * scale);
	double rand_speed = p[P_RAND_SPEED];
	u32 seed = (u32)(int)(p[P_RAND_SEED] + 0.5);
	int mode = (int)(p[P_COLOR] + 0.5);
	int reverse = p[P_REVERSE] != 0.0;
	float vig_amt = clampf((float)(p[P_VIG_AMT] / 100.0), 0.0f, 1.0f);
	float vig_size = (float)(p[P_VIG_SIZE] / 100.0);
	float vig_soft = clampf((float)(p[P_VIG_SOFT] / 100.0), 0.0f, 1.0f);
	int limiter = p[P_LIMITER] != 0.0;

	/* Random: one new value per 1/speed seconds */
	if (rand_amt > 0.0f || rand_off > 0.0f) {
		int seg = rand_speed > 0.0 ? (int)(time * rand_speed + (time < 0 ? -1.0 : 0.0)) : 0;
		u32 k = seed * 0x9e3779b9u + (u32)seg * 0x85ebca6bu;
		float r1 = hash01(k ^ 0x1u), r2 = hash01(k ^ 0x2u), r3 = hash01(k ^ 0x3u);
		amount *= 1.0 + rand_amt * (2.0f * r1 - 1.0f);
		if (amount < 0.0) amount = 0.0;
		cx += rand_off * (2.0f * r2 - 1.0f);
		cy += rand_off * (2.0f * r3 - 1.0f);
	}

	if (amount <= 0.0 && vig_amt <= 0.0f) return 0;

	scratch_reset();
	float *src = (float *)scratch((u32)(n * 4 * sizeof(float)));
	float *lut = (float *)scratch((LUT_N + 2) * sizeof(float));
	if (!src || !lut) return 2;
	for (usize i = 0; i < n * 4; i++) src[i] = px[i];

	/* half-diagonal of the frame = r of 1 */
	float hd = __builtin_sqrtf((float)w * w + (float)h * h) * 0.5f;
	float inv_hd = 1.0f / hd;

	/* lut[i] = Amount * 2% * r^(Power-1) at r = i / LUT_N * LUT_MAX, so that the sample
	   offset in pixels is (pixel - centre) * lut(r)  (= Amount*2%*r^Power half-diagonals) */
	for (int i = 0; i <= LUT_N + 1; i++) {
		double r = (double)i / LUT_N * LUT_MAX;
		if (r < 0.5 / LUT_N) r = 0.5 / LUT_N;
		lut[i] = (float)(amount * 0.02 * exp2d((power - 1.0) * log2d(r)));
	}

	/* taps: positions t along the line (in units of the full drift) and per-channel weights */
	float tap_t[MAX_TAPS], tap_w[MAX_TAPS][3];
	int tap_c[MAX_TAPS];
	int ntaps = 0;
	float off[3];
	switch (mode) {
	default:
	case 0: off[0] = -1.0f; off[1] = 0.0f;  off[2] = 1.0f;  break; /* Red / Blue      */
	case 1: off[0] = -1.0f; off[1] = 1.0f;  off[2] = 1.0f;  break; /* Red / Cyan      */
	case 2: off[0] = 1.0f;  off[1] = -1.0f; off[2] = 1.0f;  break; /* Green / Magenta */
	case 3: off[0] = 1.0f;  off[1] = 1.0f;  off[2] = -1.0f; break; /* Blue / Yellow   */
	case 4: off[0] = -1.0f; off[1] = 0.0f;  off[2] = 1.0f;  break; /* Spectrum        */
	}
	float sign = reverse ? -1.0f : 1.0f;
	if (blur_q < 2) blur_q = 2;
	if (blur_q > 20) blur_q = 20; /* 3 channels x 20 taps fits MAX_TAPS */

	if (mode == 4) {
		/* a continuous rainbow: taps across [-1-blur, 1+blur], each channel a tent */
		int m = blur_q < 7 ? 7 : blur_q * 2 + 1;
		if (m > MAX_TAPS) m = MAX_TAPS;
		float span = 1.0f + blur;
		float sum[3] = {0, 0, 0};
		for (int i = 0; i < m; i++) {
			float s = -1.0f + 2.0f * (float)i / (float)(m - 1); /* -1..1 */
			tap_t[i] = sign * s * span;
			for (int c = 0; c < 3; c++) {
				tap_w[i][c] = maxf(1.0f - absf(s - off[c]), 0.0f);
				sum[c] += tap_w[i][c];
			}
		}
		for (int i = 0; i < m; i++)
			for (int c = 0; c < 3; c++) tap_w[i][c] /= sum[c];
		ntaps = m;
	} else {
		/* each channel its own taps: one at its offset, or a box of blur_q around it */
		for (int c = 0; c < 3; c++) {
			int m = blur > 0.0f ? blur_q : 1;
			for (int i = 0; i < m; i++) {
				float u = m > 1 ? -1.0f + 2.0f * (float)i / (float)(m - 1) : 0.0f;
				tap_t[ntaps] = sign * (off[c] + blur * u);
				tap_w[ntaps][0] = tap_w[ntaps][1] = tap_w[ntaps][2] = 0.0f;
				tap_w[ntaps][c] = 1.0f / (float)m;
				tap_c[ntaps] = c;
				ntaps++;
			}
		}
	}

	/* vignette edges in r units */
	float v1 = vig_size, v0 = vig_size * (1.0f - vig_soft);

	Src s = { src, w, h, limiter };
	float lut_scale = (float)LUT_N / LUT_MAX;
	int pass_through = amount <= 0.0;

	for (int y = 0; y < h; y++) {
		float dy = (float)y + 0.5f - cy;
		for (int x = 0; x < w; x++) {
			float dx = (float)x + 0.5f - cx;
			float r = __builtin_sqrtf(dx * dx + dy * dy) * inv_hd;
			float *o = px + ((usize)y * w + x) * 4;
			float acc[3] = {0, 0, 0}, acca[3] = {0, 0, 0};

			if (pass_through) {
				acc[0] = o[0]; acc[1] = o[1]; acc[2] = o[2];
				acca[0] = acca[1] = acca[2] = o[3];
			} else {
				float li = r * lut_scale;
				int i0 = (int)li;
				float g;
				if (i0 >= LUT_N) g = lut[LUT_N];
				else { float f = li - (float)i0; g = lut[i0] + (lut[i0 + 1] - lut[i0]) * f; }
				float ox = dx * g, oy = dy * g;
				if (mode == 4) {
					float smp[4];
					for (int t = 0; t < ntaps; t++) {
						float tt = tap_t[t];
						sample(&s, (float)x + 0.5f + ox * tt, (float)y + 0.5f + oy * tt, smp);
						for (int c = 0; c < 3; c++) {
							float wgt = tap_w[t][c];
							acc[c] += wgt * smp[c];
							acca[c] += wgt * smp[3];
						}
					}
				} else {
					const float *here = src + ((usize)y * w + x) * 4;
					for (int t = 0; t < ntaps; t++) {
						int c = tap_c[t];
						float tt = tap_t[t], v, al;
						if (tt == 0.0f) { v = here[c]; al = here[3]; }
						else sample2(&s, (float)x + 0.5f + ox * tt, (float)y + 0.5f + oy * tt, c, &v, &al);
						float wgt = tap_w[t][c];
						acc[c] += wgt * v;
						acca[c] += wgt * al;
					}
				}
			}

			float a = maxf(acca[0], maxf(acca[1], acca[2]));
			if (vig_amt > 0.0f) {
				float v = 1.0f - vig_amt * smoothstep(v0, v1, r);
				acc[0] *= v; acc[1] *= v; acc[2] *= v;
			}
			if (limiter) {
				a = clampf(a, 0.0f, 1.0f);
				acc[0] = clampf(acc[0], 0.0f, a);
				acc[1] = clampf(acc[1], 0.0f, a);
				acc[2] = clampf(acc[2], 0.0f, a);
			}
			o[0] = acc[0]; o[1] = acc[1]; o[2] = acc[2]; o[3] = a;
		}
	}
	return 0;
}
