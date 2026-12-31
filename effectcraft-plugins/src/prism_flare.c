/*
 * Prism Flare: a multi-element lens flare generator for EffectCraft (WebAssembly ABI 1,
 * see EffectCraft's docs/plugins.md).
 *
 * Elements, all drawn from the light Position:
 *   Glow    a soft bloom and a small hot core
 *   Rays    a starburst of spikes (count, length, thickness, randomness)
 *   Streak  a long thin anamorphic streak along Rotation, with its own colour
 *   Halo    a thin ring with rainbow fringing
 *   Ghosts  aperture-shaped reflections strung along the line from Position through Center,
 *           so they swing across the frame as the light moves
 * Flicker varies the brightness over time. The flare is added to the layer, screened over
 * it, drawn on black, or output on its own (for a separate layer in Add mode).
 *
 * Sizes are percentages of the frame's half-diagonal, so they do not change with preview
 * resolution.
 *
 * No imports, no libc: build with build.sh (WebAssembly) or build-native.sh.
 */

#include "common.h"

#define SL(id, name, grp, def, mn, mx, smx, dec) \
	"{\"id\":\"" id "\",\"name\":\"" name "\",\"group\":\"" grp "\",\"type\":\"slider\",\"default\":" #def \
	",\"min\":" #mn ",\"max\":" #mx ",\"sliderMax\":" #smx ",\"decimals\":" #dec "},"

static const char MANIFEST[] =
	"{\"api\":2,\"id\":\"org.local.prism-flare\",\"name\":\"Prism Flare\","
	"\"category\":\"Generate\",\"version\":\"1.0.0\",\"author\":\"local\","
	"\"description\":\"Multi-element lens flare: glow, rays, streak, halo and ghosts along the lens axis.\","
	"\"params\":["
	"{\"id\":\"position\",\"name\":\"Position\",\"type\":\"point\",\"default\":[0.3,0.3]},"
	"{\"id\":\"center\",\"name\":\"Center\",\"type\":\"point\",\"default\":[0.5,0.5]},"
	"{\"id\":\"brightness\",\"name\":\"Brightness\",\"type\":\"slider\",\"default\":100,\"min\":0,\"max\":1000,\"sliderMax\":300,\"decimals\":1},"
	"{\"id\":\"scale\",\"name\":\"Scale\",\"type\":\"slider\",\"default\":100,\"min\":1,\"max\":1000,\"sliderMax\":300,\"decimals\":1},"
	"{\"id\":\"rotation\",\"name\":\"Rotation\",\"type\":\"angle\",\"default\":0},"
	"{\"id\":\"color\",\"name\":\"Color\",\"type\":\"color\",\"default\":[1.0,0.82,0.62,1.0]},"
	SL("glow_amount", "Glow Amount", "Glow", 60, 0, 1000, 200, 1)
	SL("glow_size", "Glow Size", "Glow", 20, 0, 300, 100, 1)
	SL("core_amount", "Core Amount", "Glow", 100, 0, 1000, 300, 1)
	SL("core_size", "Core Size", "Glow", 2.5, 0, 50, 15, 2)
	SL("ray_amount", "Rays Amount", "Rays", 50, 0, 1000, 200, 1)
	"{\"id\":\"ray_count\",\"name\":\"Ray Count\",\"group\":\"Rays\",\"type\":\"slider\",\"default\":12,\"min\":1,\"max\":96,\"sliderMax\":48,\"decimals\":0},"
	SL("ray_length", "Ray Length", "Rays", 45, 0, 400, 150, 1)
	SL("ray_thickness", "Ray Thickness", "Rays", 20, 0, 100, 100, 1)
	SL("ray_random", "Ray Randomness", "Rays", 50, 0, 100, 100, 1)
	SL("streak_amount", "Streak Amount", "Streak", 40, 0, 1000, 200, 1)
	SL("streak_length", "Streak Length", "Streak", 90, 0, 500, 200, 1)
	SL("streak_thickness", "Streak Thickness", "Streak", 0.6, 0.05, 20, 5, 2)
	"{\"id\":\"streak_color\",\"name\":\"Streak Color\",\"group\":\"Streak\",\"type\":\"color\",\"default\":[0.45,0.65,1.0,1.0]},"
	SL("halo_amount", "Halo Amount", "Halo", 15, 0, 1000, 200, 1)
	SL("halo_radius", "Halo Radius", "Halo", 28, 0, 300, 100, 1)
	SL("halo_width", "Halo Width", "Halo", 4, 0.1, 50, 15, 2)
	SL("halo_chroma", "Halo Rainbow", "Halo", 45, 0, 100, 100, 1)
	SL("ghost_amount", "Ghosts Amount", "Ghosts", 40, 0, 1000, 200, 1)
	"{\"id\":\"ghost_count\",\"name\":\"Ghost Count\",\"group\":\"Ghosts\",\"type\":\"slider\",\"default\":8,\"min\":0,\"max\":24,\"sliderMax\":24,\"decimals\":0},"
	SL("ghost_size", "Ghost Size", "Ghosts", 6, 0.1, 100, 30, 2)
	SL("ghost_spread", "Ghost Spread", "Ghosts", 100, 0, 400, 200, 1)
	"{\"id\":\"ghost_shape\",\"name\":\"Ghost Shape\",\"group\":\"Ghosts\",\"type\":\"popup\",\"options\":[\"Circle\",\"Pentagon\",\"Hexagon\",\"Heptagon\",\"Octagon\"],\"default\":2},"
	SL("ghost_soft", "Ghost Softness", "Ghosts", 35, 0, 100, 100, 1)
	SL("ghost_chroma", "Ghost Fringe", "Ghosts", 30, 0, 100, 100, 1)
	SL("ghost_color_var", "Ghost Color Variety", "Ghosts", 60, 0, 100, 100, 1)
	"{\"id\":\"seed\",\"name\":\"Random Seed\",\"type\":\"slider\",\"default\":0,\"min\":0,\"max\":10000,\"sliderMax\":100,\"decimals\":0},"
	SL("flicker_amount", "Flicker Amount", "Flicker", 0, 0, 100, 100, 1)
	SL("flicker_speed", "Flicker Speed", "Flicker", 8, 0, 60, 30, 1)
	"{\"id\":\"render_mode\",\"name\":\"Render Mode\",\"type\":\"popup\",\"options\":[\"Add to Layer\",\"Screen on Layer\",\"On Black\",\"Flare Only\"],\"default\":0}"
	"]}";

enum {
	P_PX, P_PY, P_CX, P_CY, P_BRIGHT, P_SCALE, P_ROT, P_COL_R, P_COL_G, P_COL_B, P_COL_A,
	P_GLOW_AMT, P_GLOW_SIZE, P_CORE_AMT, P_CORE_SIZE,
	P_RAY_AMT, P_RAY_COUNT, P_RAY_LEN, P_RAY_THICK, P_RAY_RAND,
	P_STR_AMT, P_STR_LEN, P_STR_THICK, P_STR_R, P_STR_G, P_STR_B, P_STR_A,
	P_HALO_AMT, P_HALO_RAD, P_HALO_W, P_HALO_CHROMA,
	P_GH_AMT, P_GH_COUNT, P_GH_SIZE, P_GH_SPREAD, P_GH_SHAPE, P_GH_SOFT, P_GH_CHROMA, P_GH_VAR,
	P_SEED, P_FLK_AMT, P_FLK_SPEED, P_MODE,
	P_COUNT
};

/* ---------------------------------------------------------------- math */

#define PI 3.14159265358979f
#define TAU 6.28318530717959f

static float clampf(float x, float lo, float hi) { return x < lo ? lo : (x > hi ? hi : x); }
static float absf(float x) { return x < 0.0f ? -x : x; }
static float maxf(float a, float b) { return a > b ? a : b; }
static float minf(float a, float b) { return a < b ? a : b; }
static float sqrtf_(float x) { return __builtin_sqrtf(x); }
static int floori(float x) { int i = (int)x; return (x < (float)i) ? i - 1 : i; }

/* sin for any x (per-frame use only) */
static float sinf_(float x) {
	x -= TAU * (float)floori(x / TAU + 0.5f); /* [-pi, pi] */
	if (x > PI * 0.5f) x = PI - x;
	else if (x < -PI * 0.5f) x = -PI - x;
	float x2 = x * x;
	return x * (1.0f - x2 / 6.0f * (1.0f - x2 / 20.0f * (1.0f - x2 / 42.0f * (1.0f - x2 / 72.0f))));
}
static float cosf_(float x) { return sinf_(x + PI * 0.5f); }

/* atan2 approximation, max error ~0.0015 rad; returns [-pi, pi] */
static float atan2f_(float y, float x) {
	float ax = absf(x), ay = absf(y);
	float mx = maxf(ax, ay), mn = minf(ax, ay);
	if (mx == 0.0f) return 0.0f;
	float a = mn / mx, s = a * a;
	float r = ((-0.0464964749f * s + 0.15931422f) * s - 0.327622764f) * s * a + a;
	if (ay > ax) r = 1.57079637f - r;
	if (x < 0.0f) r = PI - r;
	return y < 0.0f ? -r : r;
}

static float smoothstep(float e0, float e1, float x) {
	if (e1 == e0) return x >= e1 ? 1.0f : 0.0f;
	float t = clampf((x - e0) / (e1 - e0), 0.0f, 1.0f);
	return t * t * (3.0f - 2.0f * t);
}

static float hash01(u32 x) {
	x ^= x >> 16; x *= 0x7feb352du;
	x ^= x >> 15; x *= 0x846ca68bu;
	x ^= x >> 16;
	return (float)(x >> 8) * (1.0f / 16777216.0f);
}

/* ---------------------------------------------------------------- flare setup */

#define RAY_LUT 2048
#define MAX_GHOSTS 24
#define MAX_SIDES 8
#define CUT 2e-5f

typedef struct {
	float x, y;      /* centre */
	float size;      /* circumradius, px */
	float inv_size;
	float bright;
	float col[3];
	float shift;     /* per-channel offset along the axis, px (fringe) */
	float bbox;      /* half extent incl. fringe */
} Ghost;

static float ray_amp[RAY_LUT + 1], ray_len[RAY_LUT + 1];
static Ghost ghosts[MAX_GHOSTS];
static float gnx[MAX_SIDES], gny[MAX_SIDES];

/* smooth 1D value noise in [0, 1] */
static float vnoise(float t, u32 seed) {
	int i = floori(t);
	float f = t - (float)i;
	float a = hash01(seed * 0x9e3779b9u + (u32)i * 0x85ebca6bu);
	float b = hash01(seed * 0x9e3779b9u + (u32)(i + 1) * 0x85ebca6bu);
	f = f * f * (3.0f - 2.0f * f);
	return a + (b - a) * f;
}

/* the pixels of a row whose centres are within sqrt(r2) of cx, on a row dy2 = dy * dy away */
static int row_span(float r2, float dy2, float cx, int w, int *x0, int *x1) {
	if (r2 <= dy2) return 0;
	float half = sqrtf_(r2 - dy2);
	*x0 = (int)clampf(cx - half - 1.0f, 0.0f, (float)w);
	*x1 = (int)clampf(cx + half + 1.0f, 0.0f, (float)w);
	return *x0 < *x1;
}

/* a pleasant hue for ghost colours: cosine palette */
static void palette(float h, float out[3]) {
	out[0] = 0.5f + 0.5f * cosf_(TAU * (h + 0.00f));
	out[1] = 0.5f + 0.5f * cosf_(TAU * (h + 0.33f));
	out[2] = 0.5f + 0.5f * cosf_(TAU * (h + 0.67f));
}

static int render(float *px, int w, int h, const double *p, double time, double scale) {
	(void)scale;

	float hd = sqrtf_((float)w * w + (float)h * h) * 0.5f;
	float unit = hd * 0.01f * (float)(p[P_SCALE] / 100.0); /* 1% of half-diagonal, scaled */
	float sx = (float)p[P_PX], sy = (float)p[P_PY];
	float cx = (float)p[P_CX], cy = (float)p[P_CY];
	float bright = (float)(p[P_BRIGHT] / 100.0);
	float rot = (float)p[P_ROT] * (PI / 180.0f);
	float tint[3] = {(float)p[P_COL_R], (float)p[P_COL_G], (float)p[P_COL_B]};
	u32 seed = (u32)(int)(p[P_SEED] + 0.5);
	int mode = (int)(p[P_MODE] + 0.5);

	/* flicker */
	float flk = clampf((float)(p[P_FLK_AMT] / 100.0), 0.0f, 1.0f);
	if (flk > 0.0f) {
		float t = (float)(time * p[P_FLK_SPEED]);
		float n = 0.65f * vnoise(t, seed ^ 0xf1u) + 0.35f * vnoise(t * 2.7f, seed ^ 0xf2u);
		bright *= 1.0f - flk * n;
	}

	/* glow */
	float glow_amt = (float)(p[P_GLOW_AMT] / 100.0) * 0.35f * bright;
	float glow_s = maxf((float)p[P_GLOW_SIZE] * unit, 1e-3f);
	float glow_is2 = 1.0f / (glow_s * glow_s);
	float core_amt = (float)(p[P_CORE_AMT] / 100.0) * 1.5f * bright;
	float core_s = maxf((float)p[P_CORE_SIZE] * unit, 1e-3f);
	float core_is2 = 1.0f / (core_s * core_s);

	/* rays: angular look-up tables of brightness and relative length */
	float ray_amt = (float)(p[P_RAY_AMT] / 100.0) * 1.6f * bright;
	int nrays = (int)(p[P_RAY_COUNT] + 0.5);
	float ray_l = maxf((float)p[P_RAY_LEN] * unit, 1e-3f);
	float ray_rand = clampf((float)(p[P_RAY_RAND] / 100.0), 0.0f, 1.0f);
	if (ray_amt > 0.0f && nrays > 0) {
		/* angular half-width of one ray, radians: thin spikes .. wide wedges */
		float thick = clampf((float)(p[P_RAY_THICK] / 100.0), 0.0f, 1.0f);
		float hw = (0.004f + 0.08f * thick * thick) * (12.0f / (float)(nrays < 4 ? 4 : nrays) * 0.5f + 0.5f);
		for (int i = 0; i <= RAY_LUT; i++) { ray_amp[i] = 0.0f; ray_len[i] = 0.0f; }
		for (int k = 0; k < nrays; k++) {
			u32 hk = seed * 0x632be5abu + (u32)k * 0x9e3779b9u;
			float jit = (hash01(hk ^ 0xa1u) - 0.5f) * ray_rand * (TAU / (float)nrays);
			float ang = rot + TAU * (float)k / (float)nrays + jit;
			float amp = 1.0f - ray_rand * 0.8f * hash01(hk ^ 0xa2u);
			float len = 1.0f - ray_rand * 0.75f * hash01(hk ^ 0xa3u);
			float rw = hw * (1.0f - ray_rand * 0.5f * hash01(hk ^ 0xa4u));
			int span = (int)(rw / TAU * RAY_LUT) + 2;
			float a0 = ang / TAU;
			a0 -= (float)floori(a0);
			int ic = (int)(a0 * RAY_LUT);
			for (int d = -span; d <= span; d++) {
				int idx = ((ic + d) % RAY_LUT + RAY_LUT) % RAY_LUT;
				float th = (float)idx / RAY_LUT * TAU;
				float dd = th - a0 * TAU;
				if (dd > PI) dd -= TAU;
				if (dd < -PI) dd += TAU;
				float q = 1.0f - (dd / rw) * (dd / rw);
				if (q <= 0.0f) continue;
				float v = amp * q * q;
				if (v > ray_amp[idx]) { ray_amp[idx] = v; ray_len[idx] = len; }
			}
		}
		ray_amp[RAY_LUT] = ray_amp[0];
		ray_len[RAY_LUT] = ray_len[0];
	}

	/* streak (anamorphic), along rot */
	float str_amt = (float)(p[P_STR_AMT] / 100.0) * 0.9f * bright;
	float str_l = maxf((float)p[P_STR_LEN] * unit, 1e-3f);
	float str_t = maxf((float)p[P_STR_THICK] * unit, 1e-3f);
	float str_il2 = 1.0f / (str_l * str_l), str_it2 = 1.0f / (str_t * str_t);
	float str_col[3] = {(float)p[P_STR_R], (float)p[P_STR_G], (float)p[P_STR_B]};
	float cr = cosf_(rot), sr = sinf_(rot);

	/* halo */
	float halo_amt = (float)(p[P_HALO_AMT] / 100.0) * 0.3f * bright;
	float halo_r = (float)p[P_HALO_RAD] * unit;
	float halo_w = maxf((float)p[P_HALO_W] * unit, 1e-3f);
	float halo_ch = clampf((float)(p[P_HALO_CHROMA] / 100.0), 0.0f, 1.0f);
	float halo_rc[3] = {halo_r * (1.0f + 0.06f * halo_ch), halo_r, halo_r * (1.0f - 0.06f * halo_ch)};
	float halo_iw = 1.0f / halo_w;
	float halo_out = halo_rc[0] + halo_w, halo_in = halo_rc[2] - halo_w;

	/* ghosts along the axis from the light through Center */
	float gh_amt = (float)(p[P_GH_AMT] / 100.0) * 0.9f * bright;
	int ngh = (int)(p[P_GH_COUNT] + 0.5);
	if (ngh > MAX_GHOSTS) ngh = MAX_GHOSTS;
	if (gh_amt <= 0.0f) ngh = 0;
	int shape = (int)(p[P_GH_SHAPE] + 0.5);
	int sides = shape <= 0 ? 0 : shape + 4; /* 5..8 */
	if (sides > MAX_SIDES) sides = MAX_SIDES;
	float gsoft = clampf((float)(p[P_GH_SOFT] / 100.0), 0.0f, 1.0f);
	float gchroma = clampf((float)(p[P_GH_CHROMA] / 100.0), 0.0f, 1.0f);
	float gvar = clampf((float)(p[P_GH_VAR] / 100.0), 0.0f, 1.0f);
	float spread = (float)(p[P_GH_SPREAD] / 100.0);
	float ax = cx - sx, ay = cy - sy;
	float alen = sqrtf_(ax * ax + ay * ay);
	float aux = alen > 1e-3f ? ax / alen : 1.0f, auy = alen > 1e-3f ? ay / alen : 0.0f;
	float apothem_k = sides ? cosf_(PI / (float)sides) : 1.0f;
	for (int s = 0; s < sides; s++) {
		float a = rot + TAU * ((float)s + 0.5f) / (float)sides;
		gnx[s] = cosf_(a) / apothem_k;
		gny[s] = sinf_(a) / apothem_k;
	}
	for (int i = 0; i < ngh; i++) {
		u32 hk = seed * 0x27d4eb2fu + (u32)i * 0x165667b1u + 0x51u;
		float k = 0.15f + 1.95f * hash01(hk ^ 1u);          /* 0 = light, 1 = centre, 2 = mirror */
		Ghost *g = &ghosts[i];
		g->x = cx + ax * (k - 1.0f) * spread;
		g->y = cy + ay * (k - 1.0f) * spread;
		float sz = (float)p[P_GH_SIZE] * unit;
		float r = hash01(hk ^ 2u);
		g->size = maxf(sz * (0.25f + 1.6f * r * r), 0.5f);
		g->inv_size = 1.0f / g->size;
		g->bright = (0.3f + 0.7f * hash01(hk ^ 3u)) * (0.6f + 0.4f * (1.0f - r)); /* small ones a bit brighter */
		float pc[3];
		palette(hash01(hk ^ 4u), pc);
		for (int c = 0; c < 3; c++) g->col[c] = tint[c] * (1.0f - gvar) + pc[c] * gvar;
		g->shift = gchroma * g->size * 0.18f;
		g->bbox = g->size + g->shift + 1.0f;
	}

	int has_rays = ray_amt > 0.0f && nrays > 0;
	int has_glow = glow_amt > 0.0f, has_core = core_amt > 0.0f;
	int has_str = str_amt > 0.0f, has_halo = halo_amt > 0.0f && halo_r > 0.0f;
	float soft_e = 1.0f - gsoft;  /* inner edge of the ghost falloff */

	/* contributions below CUT are far under what an 8-bit image can show: skip them */
	float core_cut = has_core ? sqrtf_(core_amt / CUT) : 0.0f;       /* d2 * core_is2 beyond this */
	float str_cut = has_str ? sqrtf_(str_amt / CUT) : 0.0f;          /* v * v * str_it2 beyond this */
	float core_d2 = core_cut * core_s * core_s;
	float core_col[3], halo_col[3];
	for (int c = 0; c < 3; c++) { core_col[c] = 0.5f + 0.5f * tint[c]; halo_col[c] = halo_amt * (0.6f + 0.4f * tint[c]); }

	usize fn = (usize)w * 3 + 16;
	scratch_reset();
	float *rows = (float *)scratch(fn * BANDS * sizeof(float));
	if (!rows) return 2;

#pragma omp parallel for schedule(dynamic)
	for (int band = 0; band < BANDS; band++) {
		float *f = rows + fn * band; /* the flare's light for one row */
		int yend = (int)((long long)h * (band + 1) / BANDS);
		for (int y = (int)((long long)h * band / BANDS); y < yend; y++) {
			float dy = (float)y + 0.5f - sy, dy2 = dy * dy;
			int x0, x1;

			/* glow */
			if (has_glow) {
				float k = 1.0f + dy2 * glow_is2, dx = 0.5f - sx, *q = f;
				for (int x = 0; x < w; x++, q += 3) {
					float d = dx + (float)x;
					float g = glow_amt / (k + d * d * glow_is2);
					q[0] = g * tint[0]; q[1] = g * tint[1]; q[2] = g * tint[2];
				}
			} else for (int i = 0; i < w * 3; i++) f[i] = 0.0f;

			/* core */
			if (has_core && row_span(core_d2, dy2, sx, w, &x0, &x1))
				for (int x = x0; x < x1; x++) {
					float dx = (float)x + 0.5f - sx;
					float q = 1.0f / (1.0f + (dx * dx + dy2) * core_is2), g = core_amt * q * q;
					f[x * 3] += g * core_col[0]; f[x * 3 + 1] += g * core_col[1]; f[x * 3 + 2] += g * core_col[2];
				}

			/* rays */
			if (has_rays && row_span(ray_l * ray_l, dy2, sx, w, &x0, &x1))
				for (int x = x0; x < x1; x++) {
					float dx = (float)x + 0.5f - sx;
					float th = atan2f_(dy, dx);
					float u = (th < 0.0f ? th + TAU : th) * (RAY_LUT / TAU);
					int i0 = (int)u;
					if (i0 >= RAY_LUT) i0 = RAY_LUT - 1;
					float amp = ray_amp[i0] + (ray_amp[i0 + 1] - ray_amp[i0]) * (u - (float)i0);
					if (amp <= 0.0f) continue;
					float xr = sqrtf_(dx * dx + dy2) / (maxf(ray_len[i0], ray_len[i0 + 1]) * ray_l);
					if (xr >= 1.0f) continue;
					float t = 1.0f - xr;
					float g = ray_amt * amp * t * t / (1.0f + 4.0f * xr);
					f[x * 3] += g * tint[0]; f[x * 3 + 1] += g * tint[1]; f[x * 3 + 2] += g * tint[2];
				}

			/* streak: only near the line v = 0 */
			if (has_str) {
				float vr = sqrtf_(str_cut) * str_t, vy = dy * cr; /* |v| < vr, v = vy - dx * sr */
				x0 = 0; x1 = w;
				if (absf(sr) > 1e-4f) {
					float a = sx - 0.5f + (vy - vr) / sr, b = sx - 0.5f + (vy + vr) / sr;
					x0 = (int)clampf(minf(a, b) - 1.0f, 0.0f, (float)w);
					x1 = (int)clampf(maxf(a, b) + 2.0f, 0.0f, (float)w);
				} else if (absf(vy) > vr + (float)w * 1e-4f) x1 = 0;
				for (int x = x0; x < x1; x++) {
					float dx = (float)x + 0.5f - sx;
					float u = dx * cr + dy * sr, v = -dx * sr + dy * cr;
					float qv = 1.0f / (1.0f + v * v * str_it2);
					float g = str_amt * qv * qv / (1.0f + u * u * str_il2);
					f[x * 3] += g * str_col[0]; f[x * 3 + 1] += g * str_col[1]; f[x * 3 + 2] += g * str_col[2];
				}
			}

			/* halo */
			if (has_halo && row_span(halo_out * halo_out, dy2, sx, w, &x0, &x1)) {
				float in2 = halo_in > 0.0f ? halo_in * halo_in : 0.0f;
				for (int x = x0; x < x1; x++) {
					float dx = (float)x + 0.5f - sx, d2 = dx * dx + dy2;
					if (d2 < in2) continue;
					float d = sqrtf_(d2);
					for (int c = 0; c < 3; c++) {
						float t = (d - halo_rc[c]) * halo_iw;
						float q = 1.0f - t * t;
						if (q > 0.0f) f[x * 3 + c] += q * q * halo_col[c];
					}
				}
			}

			/* ghosts */
			for (int i = 0; i < ngh; i++) {
				const Ghost *g = &ghosts[i];
				float gy = (float)y + 0.5f - g->y;
				if (gy > g->bbox || gy < -g->bbox) continue;
				if (!row_span(g->bbox * g->bbox, 0.0f, g->x, w, &x0, &x1)) continue;
				float k = gh_amt * g->bright;
				for (int c = 0; c < 3; c++) {
					float off = g->shift * (float)(c - 1), kc = k * g->col[c];
					float qy = (gy - auy * off) * g->inv_size, ox = g->x + aux * off;
					float ny[MAX_SIDES];
					for (int s = 0; s < sides; s++) ny[s] = qy * gny[s];
					for (int x = x0; x < x1; x++) {
						float qx = ((float)x + 0.5f - ox) * g->inv_size, r = 0.0f;
						if (sides) {
							for (int s = 0; s < sides; s++) {
								float e = qx * gnx[s] + ny[s];
								if (e > r) { r = e; if (r >= 1.0f) break; }
							}
						} else r = sqrtf_(qx * qx + qy * qy);
						if (r >= 1.0f) continue;
						float e = r > soft_e ? 1.0f - smoothstep(soft_e, 1.0f, r) : 1.0f;
						f[x * 3 + c] += kc * e * (0.55f + 0.45f * r * r); /* brighter at the rim */
					}
				}
			}

			/* onto the layer */
			float *o = px + (usize)y * w * 4;
			const float *q = f;
			for (int x = 0; x < w; x++, o += 4, q += 3) {
				float a = o[3];
				switch (mode) {
				default:
				case 0: /* add */
					o[0] += q[0]; o[1] += q[1]; o[2] += q[2];
					if (a != 1.0f) o[3] = a + (1.0f - a) * minf(maxf(q[0], maxf(q[1], q[2])), 1.0f);
					break;
				case 1: /* screen */
					for (int c = 0; c < 3; c++) {
						float fc = minf(q[c], 1.0f);
						o[c] = o[c] + fc - o[c] * fc;
					}
					if (a != 1.0f) o[3] = a + (1.0f - a) * minf(maxf(q[0], maxf(q[1], q[2])), 1.0f);
					break;
				case 2: /* on black */
					o[0] = q[0]; o[1] = q[1]; o[2] = q[2]; o[3] = 1.0f;
					break;
				case 3: /* flare only */
					o[0] = q[0]; o[1] = q[1]; o[2] = q[2]; o[3] = minf(maxf(q[0], maxf(q[1], q[2])), 1.0f);
					break;
				}
			}
		}
	}
	return 0;
}

PLUGIN(prism_flare)
