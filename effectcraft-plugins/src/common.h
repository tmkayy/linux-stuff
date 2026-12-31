/*
 * Shared by the plugins. Each plugin file defines MANIFEST, P_COUNT and render(), then ends with
 * PLUGIN(name). The same source builds two ways:
 *   - WebAssembly (build.sh): one sandboxed .wasm per plugin, run by EffectCraft's interpreter;
 *   - native (build-native.sh): all plugins in one multi-threaded helper program (helper.c).
 *
 * The interpreter's cost is the number of instructions executed, so the pixel loops keep
 * per-row and per-column values in tables and skip pixels that cannot change.
 */
#ifndef COMMON_H
#define COMMON_H

typedef unsigned int u32;
typedef __SIZE_TYPE__ usize;

static inline u32 align16(u32 x) { return (x + 15u) & ~15u; }

#ifdef __wasm__

#define EXPORT(n) __attribute__((export_name(#n)))
#define BANDS 1

extern unsigned char __heap_base;
static u32 io_cap = 0; /* bytes reserved for the host's params + pixels buffer */
static u32 sp = 0;     /* scratch bump pointer */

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

static inline void scratch_reset(void) { sp = align16(heap_start() + io_cap); }

static inline void *scratch(usize bytes) {
	if (bytes > 0x40000000u) return 0;
	u32 p = sp, end = p + align16((u32)bytes);
	if (end < p || end > 0x40000000u || !ensure_mem(end)) return 0;
	sp = end;
	return (void *)(usize)p;
}

#define PLUGIN(name) \
	EXPORT(ec_api_version) int ec_api_version(void) { return 1; } \
	EXPORT(ec_manifest_ptr) int ec_manifest_ptr(void) { return (int)(usize)MANIFEST; } \
	EXPORT(ec_manifest_len) int ec_manifest_len(void) { return (int)(sizeof(MANIFEST) - 1); } \
	EXPORT(ec_render) int ec_render(int pixels, int w, int h, int params, int np, double time, double scale) { \
		if (np < P_COUNT) return 1; \
		if (w <= 0 || h <= 0) return 0; \
		return render((float *)(usize)pixels, w, h, (const double *)(usize)params, time, scale); \
	}

#else /* native */

/* Rows are split into BANDS pieces that run on all cores. */
#define BANDS 64

typedef struct {
	const char *manifest;
	int nparams;
	int (*render)(float *px, int w, int h, const double *p, double time, double scale);
} Plugin;

/* scratch memory, one renderer at a time (helper.c) */
void scratch_reset(void);
void *scratch(usize bytes);

#define PLUGIN(name) const Plugin plugin_##name = {MANIFEST, P_COUNT, render};

#endif
#endif
