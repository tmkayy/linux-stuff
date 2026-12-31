/*
 * effectcraft-helper-looks: the plugins as native code, for EffectCraft's external effect helpers
 * (docs/external-helpers.md in EffectCraft, protocol version 1).
 *
 * EffectCraft starts this program and writes one JSON request per line to stdin; replies go to
 * stdout, prefixed with "@ec-helper ". Pixels travel through a shared file named in `hello`.
 * The program reads and writes nothing else. Build with build-native.sh.
 */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <omp.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

#include "common.h"

extern const Plugin plugin_look_builder, plugin_radiant_glow, plugin_prism_flare, plugin_chromatic_aberration;
static const Plugin *const plugins[] = {
	&plugin_look_builder, &plugin_radiant_glow, &plugin_prism_flare, &plugin_chromatic_aberration,
};
#define NPLUGINS ((int)(sizeof plugins / sizeof *plugins))

#define MAX_PARAMS 256
#define MAX_PIXELS ((uint64_t)1 << 28)

/* ---------------------------------------------------------------- scratch memory */

/* address space only: pages are used when touched, and stay for the next frame */
#define ARENA ((usize)24 << 30)
static char *arena;
static usize arena_used;

void scratch_reset(void) { arena_used = 0; }

void *scratch(usize bytes) {
	if (!arena) {
		void *m = mmap(0, ARENA, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
		if (m == MAP_FAILED) return 0;
		arena = m;
	}
	bytes = (bytes + 63) & ~(usize)63;
	if (bytes > ARENA - arena_used) return 0;
	void *p = arena + arena_used;
	arena_used += bytes;
	return p;
}

#ifndef HELPER_NO_MAIN

/* ---------------------------------------------------------------- JSON: just enough to read requests */

static const char *ws(const char *s) { while (*s == ' ' || *s == '\t' || *s == '\r' || *s == '\n') s++; return s; }

/* past the string that starts at s; 0 when it doesn't end */
static const char *skip_string(const char *s) {
	for (s++; *s && *s != '"'; s++) if (*s == '\\' && !*++s) return 0;
	return *s ? s + 1 : 0;
}

/* past the value that starts at s; 0 when it is broken */
static const char *skip_value(const char *s) {
	s = ws(s);
	if (*s == '"') return skip_string(s);
	if (*s == '{' || *s == '[') {
		int depth = 0;
		do {
			if (*s == '"') { if (!(s = skip_string(s))) return 0; continue; }
			if (*s == '{' || *s == '[') depth++;
			else if (*s == '}' || *s == ']') depth--;
			else if (!*s) return 0;
			s++;
		} while (depth);
		return s;
	}
	const char *b = s;
	while (*s && !strchr(",]} \t\r\n", *s)) s++;
	return s > b ? s : 0;
}

/* the value of `key` in the object at s, 0 when absent */
static const char *get(const char *s, const char *key) {
	usize n = strlen(key);
	if (!s || *(s = ws(s)) != '{') return 0;
	s = ws(s + 1);
	while (*s == '"') {
		const char *k = s + 1;
		if (!(s = skip_string(s))) return 0;
		int hit = (usize)(s - 1 - k) == n && !memcmp(k, key, n);
		s = ws(s);
		if (*s != ':') return 0;
		s = ws(s + 1);
		if (hit) return s;
		if (!(s = skip_value(s))) return 0;
		s = ws(s);
		if (*s == ',') s = ws(s + 1);
	}
	return 0;
}

static int get_num(const char *s, const char *key, double *out) {
	const char *v = get(s, key);
	char *end;
	if (!v) return 0;
	*out = strtod(v, &end);
	return end != v;
}

/* a string without \u escapes (ids, op names and the exchange file's path) */
static int get_str(const char *s, const char *key, char *out, usize cap) {
	const char *v = get(s, key);
	usize n = 0;
	if (!v || *v != '"') return 0;
	for (v++; *v && *v != '"'; v++) {
		if (*v == '\\' && *++v != '"' && *v != '\\' && *v != '/') return 0;
		if (n + 1 >= cap) return 0;
		out[n++] = *v;
	}
	out[n] = 0;
	return *v == '"';
}

/* ---------------------------------------------------------------- requests */

static int frames_fd = -1;
static float *pixels;
static usize pixels_cap;

static void reply(const char *json) { printf("@ec-helper %s\n", json); fflush(stdout); }
static void fail(const char *why) { printf("@ec-helper {\"op\":\"error\",\"message\":\"%s\"}\n", why); fflush(stdout); }

static int is_plugin(const Plugin *p, const char *id) {
	const char *m = strstr(p->manifest, "\"id\":\"") + 6;
	usize n = strlen(id);
	return !strncmp(m, id, n) && m[n] == '"';
}

/* read or write the whole frame, in pieces on all cores */
static int transfer(int writing, char *buf, usize bytes, off_t at) {
	const usize piece = (usize)1 << 20;
	long n = (long)((bytes + piece - 1) / piece);
	int ok = 1;
#pragma omp parallel for schedule(dynamic) reduction(&& : ok)
	for (long i = 0; i < n; i++) {
		usize a = (usize)i * piece, b = a + piece < bytes ? a + piece : bytes;
		while (a < b) {
			ssize_t r = writing ? pwrite(frames_fd, buf + a, b - a, at + (off_t)a) : pread(frames_fd, buf + a, b - a, at + (off_t)a);
			if (r < 0 && errno == EINTR) continue;
			if (r <= 0) { ok = 0; break; }
			a += (usize)r;
		}
	}
	return ok;
}

static void do_render(const char *req) {
	char id[128];
	double time, scale = 1.0, w, h, off, flat[MAX_PARAMS];
	const Plugin *plugin = 0;
	const char *frame = get(req, "frame"), *v = get(req, "flat");
	if (frames_fd < 0) { fail("no frame exchange file"); return; }
	if (!get_str(req, "effect", id, sizeof id)) { fail("no effect id"); return; }
	for (int i = 0; i < NPLUGINS; i++) if (is_plugin(plugins[i], id)) plugin = plugins[i];
	if (!plugin) { fail("unknown effect"); return; }
	if (!get_num(req, "time", &time) || !get_num(frame, "width", &w) || !get_num(frame, "height", &h) ||
	    !get_num(frame, "offset", &off) || !v || *v != '[') { fail("incomplete render request"); return; }
	get_num(frame, "scale", &scale);
	if (!(w >= 0 && h >= 0 && w <= 1 << 28 && h <= 1 << 28 && w * h <= (double)MAX_PIXELS && off >= 0 && off < 1e15)) { fail("bad frame"); return; }

	int n = 0;
	for (v = ws(v + 1); *v && *v != ']' && n < MAX_PARAMS;) {
		char *end;
		flat[n++] = strtod(v, &end);
		if (end == v) { fail("bad parameter value"); return; }
		v = ws(end);
		if (*v == ',') v = ws(v + 1);
	}
	if (n < plugin->nparams) { fail("too few parameters"); return; }
	if (w < 1 || h < 1) { reply("{\"op\":\"done\"}"); return; }

	usize bytes = (usize)w * (usize)h * 16;
	if (bytes > pixels_cap) {
		free(pixels);
		pixels_cap = 0;
		if (!(pixels = aligned_alloc(64, (bytes + 63) & ~(usize)63))) { fail("out of memory"); return; }
		pixels_cap = bytes;
	}
	if (!transfer(0, (char *)pixels, bytes, (off_t)off)) { fail("can't read the frame"); return; }
	if (plugin->render(pixels, (int)w, (int)h, flat, time, scale > 0.0 ? scale : 1.0)) { fail("render failed"); return; }
	if (!transfer(1, (char *)pixels, bytes, (off_t)off)) { fail("can't write the frame"); return; }
	reply("{\"op\":\"done\"}");
}

int main(int argc, char **argv) {
	if (argc < 2 || strcmp(argv[1], "--effectcraft-helper")) {
		fprintf(stderr, "This program is started by EffectCraft (Effect > Scan for Effect Helpers).\n");
		return 2;
	}
	/* idle threads must sleep, not spin: EffectCraft needs the cores between requests */
	if (!getenv("OMP_WAIT_POLICY")) {
		setenv("OMP_WAIT_POLICY", "passive", 1);
		execv("/proc/self/exe", argv);
	}
	/* more threads than this gain nothing, and other frames need cores too */
	if (omp_get_max_threads() > 8) omp_set_num_threads(8);
	char *line = 0, op[32], path[4096];
	size_t cap = 0;
	while (getline(&line, &cap, stdin) > 0) {
		if (!*ws(line)) continue;
		if (!get_str(line, "op", op, sizeof op)) { fail("bad request"); continue; }
		if (!strcmp(op, "render")) do_render(line);
		else if (!strcmp(op, "ping")) reply("{\"op\":\"pong\"}");
		else if (!strcmp(op, "hello")) {
			double version = 0;
			get_num(line, "version", &version);
			if (version != 1) { fail("this helper speaks protocol 1"); continue; }
			if (frames_fd >= 0) close(frames_fd);
			if (!get_str(line, "frames", path, sizeof path) || (frames_fd = open(path, O_RDWR | O_CLOEXEC)) < 0) {
				frames_fd = -1;
				fail("can't open the frame exchange file");
				continue;
			}
			reply("{\"op\":\"hello\",\"version\":1,\"name\":\"Look plugins (native)\",\"helper_version\":\"1.0\",\"loads\":[]}");
		} else if (!strcmp(op, "describe")) {
			printf("@ec-helper {\"op\":\"effects\",\"effects\":[");
			for (int i = 0; i < NPLUGINS; i++) printf("%s{\"manifest\":%s,\"padding\":false}", i ? "," : "", plugins[i]->manifest);
			printf("],\"errors\":[]}\n");
			fflush(stdout);
		} else if (!strcmp(op, "padding")) reply("{\"op\":\"padding\",\"pixels\":0}");
		else if (!strcmp(op, "destroy")) continue; /* nothing is kept per instance; no reply */
		else if (!strcmp(op, "shutdown")) break;
		else fail("unknown request");
	}
	return 0;
}
#endif
