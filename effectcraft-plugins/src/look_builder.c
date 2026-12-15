/*
 * Look Builder: a staged colour-grading effect for EffectCraft (WebAssembly ABI 1, see
 * EffectCraft's docs/plugins.md).
 *
 * The tools are grouped by where they act on the light, and run in this order:
 *   Subject  Exposure, White Balance            (the light on the scene)
 *   Matte    Gradient Filter, Diffusion          (filters in front of the lens)
 *   Lens     Vignette, Lens Aberration           (the glass)
 *   Camera   Film Response                       (how the film/sensor responds)
 *   Post     Color Wheels, Curves, Contrast / Saturation, Film Grain   (the grade)
 * Each tool has an on/off checkbox; Strength blends the whole look with the original.
 *
 * Implementation: pass 1 applies Subject and the gradient filter into a float buffer;
 * Diffusion blurs a quarter-resolution highlight copy of it (three running-sum box blurs);
 * pass 2 reads that back with the lens aberration, then vignette, saturation (so the colour
 * wheels can tint a desaturated image), one per-channel tone look-up table (film response,
 * colour wheels, curves, contrast), grain and the Strength mix.
 *
 * No imports, no libc: build with
 *   clang --target=wasm32 -O2 -nostdlib -Wl,--no-entry -Wl,--export-dynamic \
 *         -o look_builder.wasm look_builder.c
 */

typedef unsigned int u32;
typedef unsigned long usize;

#define EXPORT(n) __attribute__((export_name(#n)))

#define CB(id, name, grp, def) \
	"{\"id\":\"" id "\",\"name\":\"" name "\",\"group\":\"" grp "\",\"type\":\"checkbox\",\"default\":" #def "},"
#define SL(id, name, grp, def, mn, mx, dec) \
	"{\"id\":\"" id "\",\"name\":\"" name "\",\"group\":\"" grp "\",\"type\":\"slider\",\"default\":" #def \
	",\"min\":" #mn ",\"max\":" #mx ",\"decimals\":" #dec "},"
#define COL(id, name, grp, r, g, b) \
	"{\"id\":\"" id "\",\"name\":\"" name "\",\"group\":\"" grp "\",\"type\":\"color\",\"default\":[" #r "," #g "," #b ",1]},"

static const char MANIFEST[] =
	"{\"api\":2,\"id\":\"org.local.look-builder\",\"name\":\"Look Builder\","
	"\"category\":\"Color Correction\",\"version\":\"1.0.0\",\"author\":\"local\","
	"\"description\":\"Staged colour grade: Subject, Matte, Lens, Camera and Post tools with a Strength mix.\","
	"\"params\":["
	"{\"id\":\"strength\",\"name\":\"Strength\",\"type\":\"slider\",\"default\":100,\"min\":0,\"max\":100,\"decimals\":1},"
	/* Subject */
	CB("exp_on", "Subject: Exposure", "Subject", true)
	SL("exp_stops", "Exposure (stops)", "Subject", 0, -5, 5, 2)
	CB("wb_on", "Subject: White Balance", "Subject", true)
	SL("wb_temp", "Temperature", "Subject", 0, -100, 100, 1)
	SL("wb_tint", "Tint", "Subject", 0, -100, 100, 1)
	/* Matte */
	CB("grad_on", "Matte: Gradient Filter", "Matte", true)
	COL("grad_color", "Gradient Color", "Matte", 1, 1, 1)
	SL("grad_exp", "Gradient Exposure", "Matte", 0, -4, 4, 2)
	"{\"id\":\"grad_angle\",\"name\":\"Gradient Angle\",\"group\":\"Matte\",\"type\":\"angle\",\"default\":0},"
	SL("grad_pos", "Gradient Position", "Matte", 0, -100, 100, 1)
	SL("grad_soft", "Gradient Softness", "Matte", 50, 1, 100, 1)
	CB("diff_on", "Matte: Diffusion", "Matte", true)
	SL("diff_amount", "Diffusion Amount", "Matte", 0, 0, 100, 1)
	SL("diff_size", "Diffusion Size", "Matte", 5, 0.2, 40, 2)
	SL("diff_hl", "Diffusion Highlight Bias", "Matte", 50, 0, 100, 1)
	/* Lens */
	CB("vig_on", "Lens: Vignette", "Lens", true)
	SL("vig_amount", "Vignette Amount", "Lens", 0, 0, 100, 1)
	SL("vig_size", "Vignette Size", "Lens", 100, 10, 300, 1)
	SL("vig_soft", "Vignette Softness", "Lens", 60, 0, 100, 1)
	SL("vig_round", "Vignette Roundness", "Lens", 50, 0, 100, 1)
	CB("ca_on", "Lens: Aberration", "Lens", true)
	SL("ca_amount", "Aberration Amount", "Lens", 0, 0, 10, 2)
	/* Camera */
	CB("film_on", "Camera: Film Response", "Camera", true)
	SL("film_shoulder", "Highlight Rolloff", "Camera", 0, 0, 100, 1)
	SL("film_toe", "Shadow Toe", "Camera", 0, 0, 100, 1)
	SL("film_sat", "Film Saturation", "Camera", 100, 0, 200, 1)
	/* Post: colour wheels */
	CB("wheels_on", "Post: Color Wheels", "Post", true)
	COL("sh_color", "Shadows Color", "Post", 0.35, 0.6, 0.75)
	SL("sh_amount", "Shadows Color Amount", "Post", 0, 0, 100, 1)
	SL("sh_lift", "Shadows Lift", "Post", 0, -100, 100, 1)
	COL("mid_color", "Midtones Color", "Post", 1, 1, 1)
	SL("mid_amount", "Midtones Color Amount", "Post", 0, 0, 100, 1)
	SL("mid_gamma", "Midtones Gamma", "Post", 0, -100, 100, 1)
	COL("hl_color", "Highlights Color", "Post", 1, 0.72, 0.45)
	SL("hl_amount", "Highlights Color Amount", "Post", 0, 0, 100, 1)
	SL("hl_gain", "Highlights Gain", "Post", 0, -100, 100, 1)
	/* Post: curves */
	CB("curves_on", "Post: Curves", "Post", true)
	SL("cv_black", "Curve Blacks", "Post", 0, -100, 100, 1)
	SL("cv_shadow", "Curve Shadows", "Post", 0, -100, 100, 1)
	SL("cv_mid", "Curve Midtones", "Post", 0, -100, 100, 1)
	SL("cv_hl", "Curve Highlights", "Post", 0, -100, 100, 1)
	SL("cv_white", "Curve Whites", "Post", 0, -100, 100, 1)
	/* Post: contrast / saturation */
	CB("cs_on", "Post: Contrast / Saturation", "Post", true)
	SL("contrast", "Contrast", "Post", 0, -100, 100, 1)
	SL("pivot", "Contrast Pivot", "Post", 45, 5, 95, 1)
	SL("saturation", "Saturation", "Post", 100, 0, 300, 1)
	SL("vibrance", "Vibrance", "Post", 0, -100, 100, 1)
	/* Post: grain */
	CB("grain_on", "Post: Film Grain", "Post", true)
	SL("grain_amount", "Grain Amount", "Post", 0, 0, 100, 1)
	"{\"id\":\"grain_size\",\"name\":\"Grain Size\",\"group\":\"Post\",\"type\":\"slider\",\"default\":1.5,\"min\":0.5,\"max\":10,\"decimals\":2}"
	"]}";

enum {
	P_STRENGTH,
	P_EXP_ON, P_EXP,
	P_WB_ON, P_TEMP, P_TINT,
	P_GRAD_ON, P_GRAD_R, P_GRAD_G, P_GRAD_B, P_GRAD_A, P_GRAD_EXP, P_GRAD_ANGLE, P_GRAD_POS, P_GRAD_SOFT,
	P_DIFF_ON, P_DIFF_AMT, P_DIFF_SIZE, P_DIFF_HL,
	P_VIG_ON, P_VIG_AMT, P_VIG_SIZE, P_VIG_SOFT, P_VIG_ROUND,
	P_CA_ON, P_CA_AMT,
	P_FILM_ON, P_FILM_SHOULDER, P_FILM_TOE, P_FILM_SAT,
	P_WHEELS_ON,
	P_SH_R, P_SH_G, P_SH_B, P_SH_A, P_SH_AMT, P_SH_LIFT,
	P_MID_R, P_MID_G, P_MID_B, P_MID_A, P_MID_AMT, P_MID_GAMMA,
	P_HL_R, P_HL_G, P_HL_B, P_HL_A, P_HL_AMT, P_HL_GAIN,
	P_CURVES_ON, P_CV0, P_CV1, P_CV2, P_CV3, P_CV4,
	P_CS_ON, P_CONTRAST, P_PIVOT, P_SAT, P_VIB,
	P_GRAIN_ON, P_GRAIN_AMT, P_GRAIN_SIZE,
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

#define PI 3.14159265358979f
#define TAU 6.28318530717959f

static float clampf(float x, float lo, float hi) { return x < lo ? lo : (x > hi ? hi : x); }
static float maxf(float a, float b) { return a > b ? a : b; }
static float minf(float a, float b) { return a < b ? a : b; }
static int floori(float x) { int i = (int)x; return (x < (float)i) ? i - 1 : i; }

static double log2d(double x) {
	if (x <= 0.0) return -1000.0;
	int e = 0;
	while (x >= 2.0) { x *= 0.5; e++; }
	while (x < 1.0) { x *= 2.0; e--; }
	double t = (x - 1.0) / (x + 1.0), t2 = t * t, term = t, s = 0.0;
	for (int n = 1; n < 30; n += 2) { s += term / n; term *= t2; }
	return e + 2.0 * s / 0.69314718055994530942;
}

static double exp2d(double x) {
	if (x < -200.0) return 0.0;
	int i = (int)x;
	if (x < (double)i) i--;
	double f = (x - i) * 0.69314718055994530942, term = 1.0, s = 1.0;
	for (int n = 1; n < 20; n++) { term *= f / n; s += term; }
	while (i > 0) { s *= 2.0; i--; }
	while (i < 0) { s *= 0.5; i++; }
	return s;
}

static double powd(double x, double y) { return x <= 0.0 ? 0.0 : exp2d(y * log2d(x)); }

static float sinf_(float x) {
	x -= TAU * (float)floori(x / TAU + 0.5f);
	if (x > PI * 0.5f) x = PI - x;
	else if (x < -PI * 0.5f) x = -PI - x;
	float x2 = x * x;
	return x * (1.0f - x2 / 6.0f * (1.0f - x2 / 20.0f * (1.0f - x2 / 42.0f * (1.0f - x2 / 72.0f))));
}
static float cosf_(float x) { return sinf_(x + PI * 0.5f); }

static float smoothstep(float e0, float e1, float x) {
	if (e1 == e0) return x >= e1 ? 1.0f : 0.0f;
	float t = clampf((x - e0) / (e1 - e0), 0.0f, 1.0f);
	return t * t * (3.0f - 2.0f * t);
}

static float luma(float r, float g, float b) { return 0.2126f * r + 0.7152f * g + 0.0722f * b; }

static float hash01(u32 x) {
	x ^= x >> 16; x *= 0x7feb352du;
	x ^= x >> 15; x *= 0x846ca68bu;
	x ^= x >> 16;
	return (float)(x >> 8) * (1.0f / 16777216.0f);
}

/* ---------------------------------------------------------------- box blur */

/* one running-sum box blur of radius r along rows, 3 channels, src -> dst */
static void box_rows(const float *src, float *dst, int w, int h, int r) {
	float inv = 1.0f / (float)(2 * r + 1);
	for (int y = 0; y < h; y++) {
		const float *s = src + (usize)y * w * 3;
		float *d = dst + (usize)y * w * 3;
		float a0 = 0, a1 = 0, a2 = 0;
		for (int i = -r; i <= r; i++) {
			int x = i < 0 ? 0 : (i >= w ? w - 1 : i);
			a0 += s[x * 3]; a1 += s[x * 3 + 1]; a2 += s[x * 3 + 2];
		}
		for (int x = 0; x < w; x++) {
			d[x * 3] = a0 * inv; d[x * 3 + 1] = a1 * inv; d[x * 3 + 2] = a2 * inv;
			int xo = x - r, xi = x + r + 1;
			xo = xo < 0 ? 0 : xo;
			xi = xi >= w ? w - 1 : xi;
			a0 += s[xi * 3] - s[xo * 3];
			a1 += s[xi * 3 + 1] - s[xo * 3 + 1];
			a2 += s[xi * 3 + 2] - s[xo * 3 + 2];
		}
	}
}

static void box_cols(const float *src, float *dst, int w, int h, int r) {
	float inv = 1.0f / (float)(2 * r + 1);
	usize st = (usize)w * 3;
	for (int x = 0; x < w; x++) {
		const float *s = src + x * 3;
		float *d = dst + x * 3;
		float a0 = 0, a1 = 0, a2 = 0;
		for (int i = -r; i <= r; i++) {
			int y = i < 0 ? 0 : (i >= h ? h - 1 : i);
			a0 += s[y * st]; a1 += s[y * st + 1]; a2 += s[y * st + 2];
		}
		for (int y = 0; y < h; y++) {
			d[y * st] = a0 * inv; d[y * st + 1] = a1 * inv; d[y * st + 2] = a2 * inv;
			int yo = y - r, yi = y + r + 1;
			yo = yo < 0 ? 0 : yo;
			yi = yi >= h ? h - 1 : yi;
			a0 += s[yi * st] - s[yo * st];
			a1 += s[yi * st + 1] - s[yo * st + 1];
			a2 += s[yi * st + 2] - s[yo * st + 2];
		}
	}
}

/* bilinear read of a 3-channel buffer at buffer coords (pixel centres at +0.5), clamped */
static float read3(const float *b, int w, int h, float x, float y, int c) {
	x -= 0.5f; y -= 0.5f;
	if (x < 0.0f) x = 0.0f;
	if (y < 0.0f) y = 0.0f;
	if (x > (float)(w - 1)) x = (float)(w - 1);
	if (y > (float)(h - 1)) y = (float)(h - 1);
	int x0 = (int)x, y0 = (int)y;
	int x1 = x0 + 1 < w ? x0 + 1 : x0, y1 = y0 + 1 < h ? y0 + 1 : y0;
	float fx = x - (float)x0, fy = y - (float)y0;
	const float *r0 = b + (usize)y0 * w * 3, *r1 = b + (usize)y1 * w * 3;
	float t0 = r0[x0 * 3 + c] + (r0[x1 * 3 + c] - r0[x0 * 3 + c]) * fx;
	float t1 = r1[x0 * 3 + c] + (r1[x1 * 3 + c] - r1[x0 * 3 + c]) * fx;
	return t0 + (t1 - t0) * fy;
}

/* ---------------------------------------------------------------- tone LUT */

#define LUT_N 2048
#define LUT_MAX 2.0f
static float lut[3][LUT_N + 1];

/* Catmull-Rom through 5 points at x = 0, .25, .5, .75, 1; linear beyond */
static float curve5(const float *yv, float x) {
	if (x <= 0.0f) return yv[0] + (yv[1] - yv[0]) * 4.0f * x;
	if (x >= 1.0f) return yv[4] + (yv[4] - yv[3]) * 4.0f * (x - 1.0f);
	float u = x * 4.0f;
	int i = (int)u;
	if (i > 3) i = 3;
	float t = u - (float)i;
	float p0 = yv[i > 0 ? i - 1 : 0], p1 = yv[i], p2 = yv[i + 1], p3 = yv[i + 2 < 5 ? i + 2 : 4];
	if (i == 0) p0 = 2.0f * p1 - p2;
	if (i == 3) p3 = 2.0f * p2 - p1;
	float t2 = t * t, t3 = t2 * t;
	return 0.5f * ((2.0f * p1) + (-p0 + p2) * t + (2.0f * p0 - 5.0f * p1 + 4.0f * p2 - p3) * t2 +
	               (-p0 + 3.0f * p1 - 3.0f * p2 + p3) * t3);
}

/* ---------------------------------------------------------------- render */

EXPORT(ec_render)
int ec_render(int pixels, int width, int height, int params, int nparams, double time, double scale) {
	if (nparams < P_COUNT) return 1;
	if (width <= 0 || height <= 0) return 0;
	const double *p = (const double *)(usize)params;
	float *px = (float *)(usize)pixels;
	int w = width, h = height;
	usize n = (usize)w * h;
	if (scale <= 0.0) scale = 1.0;

	float strength = clampf((float)(p[P_STRENGTH] / 100.0), 0.0f, 1.0f);
	if (strength <= 0.0f) return 0;

	int exp_on = p[P_EXP_ON] != 0.0 && p[P_EXP] != 0.0;
	int wb_on = p[P_WB_ON] != 0.0 && (p[P_TEMP] != 0.0 || p[P_TINT] != 0.0);
	int grad_on = p[P_GRAD_ON] != 0.0 &&
	              (p[P_GRAD_EXP] != 0.0 || p[P_GRAD_R] != p[P_GRAD_G] || p[P_GRAD_G] != p[P_GRAD_B]);
	int diff_on = p[P_DIFF_ON] != 0.0 && p[P_DIFF_AMT] > 0.0;
	int vig_on = p[P_VIG_ON] != 0.0 && p[P_VIG_AMT] > 0.0;
	int ca_on = p[P_CA_ON] != 0.0 && p[P_CA_AMT] > 0.0;
	int film_on = p[P_FILM_ON] != 0.0 &&
	              (p[P_FILM_SHOULDER] > 0.0 || p[P_FILM_TOE] > 0.0 || p[P_FILM_SAT] != 100.0);
	int wheels_on = p[P_WHEELS_ON] != 0.0 &&
	                (p[P_SH_AMT] > 0.0 || p[P_SH_LIFT] != 0.0 || p[P_MID_AMT] > 0.0 || p[P_MID_GAMMA] != 0.0 ||
	                 p[P_HL_AMT] > 0.0 || p[P_HL_GAIN] != 0.0);
	int curves_on = p[P_CURVES_ON] != 0.0 &&
	                (p[P_CV0] != 0.0 || p[P_CV1] != 0.0 || p[P_CV2] != 0.0 || p[P_CV3] != 0.0 || p[P_CV4] != 0.0);
	int cs_on = p[P_CS_ON] != 0.0 && (p[P_CONTRAST] != 0.0 || p[P_SAT] != 100.0 || p[P_VIB] != 0.0);
	int grain_on = p[P_GRAIN_ON] != 0.0 && p[P_GRAIN_AMT] > 0.0;
	if (!(exp_on || wb_on || grad_on || diff_on || vig_on || ca_on || film_on || wheels_on || curves_on ||
	      cs_on || grain_on))
		return 0;

	float hd = __builtin_sqrtf((float)w * w + (float)h * h) * 0.5f;
	float unit = hd * 0.01f; /* 1% of the half-diagonal */
	float mcx = (float)w * 0.5f, mcy = (float)h * 0.5f;

	/* --- Subject: per-channel multiplier */
	float subj[3] = {1.0f, 1.0f, 1.0f};
	if (exp_on) {
		float m = (float)exp2d(p[P_EXP]);
		subj[0] *= m; subj[1] *= m; subj[2] *= m;
	}
	if (wb_on) {
		float t = (float)(p[P_TEMP] / 100.0), ti = (float)(p[P_TINT] / 100.0);
		subj[0] *= (1.0f + 0.25f * t) * (1.0f + 0.1f * ti);
		subj[2] *= (1.0f - 0.25f * t) * (1.0f + 0.1f * ti);
		subj[1] *= 1.0f - 0.2f * ti;
	}

	/* --- Matte: gradient filter */
	float gmul[3] = {1, 1, 1}, gdx = 0, gdy = -1, gpos = 0, gsoft = 0.5f;
	if (grad_on) {
		float c[3] = {(float)p[P_GRAD_R], (float)p[P_GRAD_G], (float)p[P_GRAD_B]};
		float mx = maxf(c[0], maxf(c[1], c[2]));
		if (mx < 1e-4f) { c[0] = c[1] = c[2] = mx = 1.0f; }
		float e = (float)exp2d(p[P_GRAD_EXP]);
		for (int k = 0; k < 3; k++) gmul[k] = c[k] / mx * e;
		float a = (float)p[P_GRAD_ANGLE] * (PI / 180.0f);
		gdx = sinf_(a); gdy = -cosf_(a); /* 0 deg: the filter covers the top */
		gpos = (float)(p[P_GRAD_POS] / 100.0);
		gsoft = maxf((float)(p[P_GRAD_SOFT] / 100.0), 0.01f);
	}

	/* --- tone LUT: film response, colour wheels, curves, contrast */
	int film_lut = film_on && (p[P_FILM_SHOULDER] > 0.0 || p[P_FILM_TOE] > 0.0);
	int lut_on = film_lut || wheels_on || curves_on || (cs_on && p[P_CONTRAST] != 0.0);
	if (lut_on) {
		float shoulder = clampf((float)(p[P_FILM_SHOULDER] / 100.0), 0.0f, 1.0f);
		float toe = clampf((float)(p[P_FILM_TOE] / 100.0), 0.0f, 1.0f);
		float knee = 1.0f - 0.6f * shoulder;
		float lift[3], gain[3], gam[3];
		{
			float sc[3] = {(float)p[P_SH_R], (float)p[P_SH_G], (float)p[P_SH_B]};
			float mc[3] = {(float)p[P_MID_R], (float)p[P_MID_G], (float)p[P_MID_B]};
			float hc[3] = {(float)p[P_HL_R], (float)p[P_HL_G], (float)p[P_HL_B]};
			float sl = luma(sc[0], sc[1], sc[2]), ml = luma(mc[0], mc[1], mc[2]), hl = luma(hc[0], hc[1], hc[2]);
			float sa = (float)(p[P_SH_AMT] / 100.0), ma = (float)(p[P_MID_AMT] / 100.0), ha = (float)(p[P_HL_AMT] / 100.0);
			for (int c = 0; c < 3; c++) {
				lift[c] = (float)(p[P_SH_LIFT] / 100.0) * 0.25f + sa * (sc[c] - sl) * 0.45f;
				gam[c] = (float)exp2d(-((p[P_MID_GAMMA] / 100.0) + ma * (mc[c] - ml) * 1.0));
				gain[c] = (float)exp2d(p[P_HL_GAIN] / 100.0) * (1.0f + ha * (hc[c] - hl) * 1.1f);
			}
		}
		float cvy[5];
		for (int i = 0; i < 5; i++) cvy[i] = 0.25f * (float)i + (float)(p[P_CV0 + i] / 100.0) * 0.25f;
		float cf = (float)exp2d(p[P_CONTRAST] / 100.0);
		float piv = clampf((float)(p[P_PIVOT] / 100.0), 0.05f, 0.95f);

		for (int c = 0; c < 3; c++) {
			for (int i = 0; i <= LUT_N; i++) {
				float x = (float)i / LUT_N * LUT_MAX;
				if (film_lut) {
					/* toe: gently crush the blacks; shoulder: roll highlights off towards 1 */
					float k = 0.15f * toe;
					if (k > 0.0f) x = x * (x / (x + k)) * (1.0f + k);
					if (x > knee) {
						float t = x - knee, room = 1.0f - knee + 1e-4f;
						x = knee + t / (1.0f + t / room);
					}
				}
				if (wheels_on) {
					x = gain[c] * (x * (1.0f - lift[c]) + lift[c]);
					if (x < 0.0f) x = 0.0f;
					if (gam[c] != 1.0f) x = (float)powd(x, gam[c]);
				}
				if (curves_on) x = curve5(cvy, x);
				if (cs_on && cf != 1.0f) {
					if (x <= 0.0f) x = 0.0f;
					else if (x < piv) x = piv * (float)powd(x / piv, cf);
					else if (x < 1.0f) x = 1.0f - (1.0f - piv) * (float)powd((1.0f - x) / (1.0f - piv), cf);
					else x = 1.0f + (x - 1.0f) * cf; /* keep slope above white */
				}
				lut[c][i] = x;
			}
		}
	}

	float sat = 1.0f, vib = 0.0f;
	if (cs_on) { sat = (float)(p[P_SAT] / 100.0); vib = (float)(p[P_VIB] / 100.0); }
	if (film_on) sat *= (float)(p[P_FILM_SAT] / 100.0);
	int sat_on = sat != 1.0f || vib != 0.0f;

	/* --- pass 1: unpremultiply, Subject, gradient filter -> A (rgb) */
	scratch_reset();
	float *A = (float *)scratch((u32)(n * 3 * sizeof(float)));
	if (!A) return 2;
	for (int y = 0; y < h; y++) {
		for (int x = 0; x < w; x++) {
			usize i = (usize)y * w + x;
			const float *o = px + i * 4;
			float a = o[3];
			float ia = a > 1e-6f ? 1.0f / a : 0.0f;
			float r = o[0] * ia * subj[0], g = o[1] * ia * subj[1], b = o[2] * ia * subj[2];
			if (grad_on) {
				float u = (((float)x + 0.5f - mcx) * gdx + ((float)y + 0.5f - mcy) * gdy) / hd - gpos;
				float m = smoothstep(-gsoft, gsoft, u);
				r *= 1.0f + m * (gmul[0] - 1.0f);
				g *= 1.0f + m * (gmul[1] - 1.0f);
				b *= 1.0f + m * (gmul[2] - 1.0f);
			}
			A[i * 3] = r; A[i * 3 + 1] = g; A[i * 3 + 2] = b;
		}
	}

	/* --- Matte: diffusion at quarter resolution */
	float *D = 0;
	int lw = 0, lh = 0;
	float diff_amt = 0.0f;
	if (diff_on) {
		lw = (w + 3) / 4; lh = (h + 3) / 4;
		float *lo = (float *)scratch((u32)((usize)lw * lh * 3 * sizeof(float)));
		float *tmp = (float *)scratch((u32)((usize)lw * lh * 3 * sizeof(float)));
		if (!lo || !tmp) return 2;
		float hb = clampf((float)(p[P_DIFF_HL] / 100.0), 0.0f, 1.0f);
		for (int ly = 0; ly < lh; ly++) {
			for (int lx = 0; lx < lw; lx++) {
				float s0 = 0, s1 = 0, s2 = 0;
				int cnt = 0;
				for (int j = 0; j < 4; j++) {
					int y = ly * 4 + j;
					if (y >= h) break;
					for (int i = 0; i < 4; i++) {
						int x = lx * 4 + i;
						if (x >= w) break;
						const float *q = A + ((usize)y * w + x) * 3;
						float wgt = 1.0f + hb * (smoothstep(0.35f, 1.0f, luma(q[0], q[1], q[2])) - 1.0f);
						s0 += q[0] * wgt; s1 += q[1] * wgt; s2 += q[2] * wgt;
						cnt++;
					}
				}
				float ic = cnt ? 1.0f / (float)cnt : 0.0f;
				float *d = lo + ((usize)ly * lw + lx) * 3;
				d[0] = s0 * ic; d[1] = s1 * ic; d[2] = s2 * ic;
			}
		}
		int r = (int)((float)p[P_DIFF_SIZE] * unit / 4.0f / 1.7f + 0.5f);
		if (r < 1) r = 1;
		for (int it = 0; it < 3; it++) {
			box_rows(lo, tmp, lw, lh, r);
			box_cols(tmp, lo, lw, lh, r);
		}
		D = lo;
		diff_amt = (float)(p[P_DIFF_AMT] / 100.0);
	}

	/* --- Lens setup */
	float ca_k = ca_on ? (float)p[P_CA_AMT] * 0.0015f : 0.0f;
	float vig_amt = vig_on ? clampf((float)(p[P_VIG_AMT] / 100.0), 0.0f, 1.0f) : 0.0f;
	float vsize = (float)(p[P_VIG_SIZE] / 100.0), vsoft = clampf((float)(p[P_VIG_SOFT] / 100.0), 0.0f, 1.0f);
	float vround = clampf((float)(p[P_VIG_ROUND] / 100.0), 0.0f, 1.0f);
	float vkx = 1.0f / mcx * (1.0f + vround * ((float)w / (float)h - 1.0f)), vky = 1.0f / mcy;
	float v0 = vsize * (1.0f - vsoft), v1 = vsize;

	/* --- grain setup */
	float grain_amt = grain_on ? (float)(p[P_GRAIN_AMT] / 100.0) * 0.18f : 0.0f;
	float gcell = maxf((float)(p[P_GRAIN_SIZE] * scale), 0.35f);
	float igcell = 1.0f / gcell;
	u32 gseed = (u32)(int)(time * 24.0 + 0.5) * 0x9e3779b9u + 0x1234u;

	float lut_scale = (float)LUT_N / LUT_MAX;

	/* --- pass 2 */
	for (int y = 0; y < h; y++) {
		for (int x = 0; x < w; x++) {
			usize i = (usize)y * w + x;
			float *o = px + i * 4;
			float a = o[3];
			float c[3];
			if (ca_on) {
				float fx = (float)x + 0.5f, fy = (float)y + 0.5f;
				float dx = fx - mcx, dy = fy - mcy;
				c[0] = read3(A, w, h, mcx + dx * (1.0f - ca_k), mcy + dy * (1.0f - ca_k), 0);
				c[1] = A[i * 3 + 1];
				c[2] = read3(A, w, h, mcx + dx * (1.0f + ca_k), mcy + dy * (1.0f + ca_k), 2);
			} else {
				c[0] = A[i * 3]; c[1] = A[i * 3 + 1]; c[2] = A[i * 3 + 2];
			}
			if (D) {
				float lx = ((float)x + 0.5f) * 0.25f, ly = ((float)y + 0.5f) * 0.25f;
				for (int k = 0; k < 3; k++) {
					float b = read3(D, lw, lh, lx, ly, k) * diff_amt;
					float base = minf(c[k], 1.0f);
					c[k] += b * (1.0f - (base > 0.0f ? base : 0.0f)); /* screen */
				}
			}
			if (vig_amt > 0.0f) {
				float ux = ((float)x + 0.5f - mcx) * vkx, uy = ((float)y + 0.5f - mcy) * vky;
				float r = __builtin_sqrtf(ux * ux + uy * uy) / (1.0f + vround * 0.0f);
				float v = 1.0f - vig_amt * smoothstep(v0, v1 * 1.4142f, r);
				c[0] *= v; c[1] *= v; c[2] *= v;
			}
			if (sat_on) {
				float L = luma(c[0], c[1], c[2]);
				float s = sat;
				if (vib != 0.0f) {
					float mx = maxf(c[0], maxf(c[1], c[2])), mn = minf(c[0], minf(c[1], c[2]));
					float chroma = clampf(mx - mn, 0.0f, 1.0f);
					s *= 1.0f + vib * (1.0f - chroma);
				}
				for (int k = 0; k < 3; k++) c[k] = L + (c[k] - L) * s;
			}
			if (lut_on) {
				for (int k = 0; k < 3; k++) {
					float v = c[k];
					if (v <= 0.0f) { c[k] = lut[k][0]; continue; }
					float li = v * lut_scale;
					if (li >= (float)LUT_N) {
						float slope = (lut[k][LUT_N] - lut[k][LUT_N - 1]) * lut_scale;
						c[k] = lut[k][LUT_N] + (v - LUT_MAX) * slope;
					} else {
						int i0 = (int)li;
						float f = li - (float)i0;
						c[k] = lut[k][i0] + (lut[k][i0 + 1] - lut[k][i0]) * f;
					}
				}
			}
			if (grain_amt > 0.0f) {
				float gx = (float)x * igcell, gy = (float)y * igcell;
				int ix = floori(gx), iy = floori(gy);
				float fx = gx - (float)ix, fy = gy - (float)iy;
				fx = fx * fx * (3.0f - 2.0f * fx); fy = fy * fy * (3.0f - 2.0f * fy);
				u32 hx = (u32)ix * 0x8da6b343u, hy = (u32)iy * 0xd8163841u;
				float n00 = hash01(gseed ^ (hx + hy)), n10 = hash01(gseed ^ (hx + 0x8da6b343u + hy));
				float n01 = hash01(gseed ^ (hx + hy + 0xd8163841u)), n11 = hash01(gseed ^ (hx + 0x8da6b343u + hy + 0xd8163841u));
				float nz = (n00 + (n10 - n00) * fx) + ((n01 + (n11 - n01) * fx) - (n00 + (n10 - n00) * fx)) * fy;
				float L = clampf(luma(c[0], c[1], c[2]), 0.0f, 1.0f);
				float g = grain_amt * (2.0f * nz - 1.0f) * (0.25f + 3.0f * L * (1.0f - L));
				c[0] += g; c[1] += g; c[2] += g;
			}
			/* Strength: mix with the original (unpremultiplied), then premultiply */
			float ia = a > 1e-6f ? 1.0f / a : 0.0f;
			for (int k = 0; k < 3; k++) {
				float orig = o[k] * ia;
				float v = orig + (c[k] - orig) * strength;
				if (v < 0.0f) v = 0.0f;
				o[k] = v * a;
			}
		}
	}
	return 0;
}
