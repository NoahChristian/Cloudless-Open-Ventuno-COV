/* SPDX-License-Identifier: MIT
 *
 * A compute digital signal processor (DSP) module with no imports, built
 * with upstream clang for Hexagon and never signed. tools/dspcheck.py loads
 * it through FastRPC to answer the Phase 1 question: does the stock image
 * run unsigned user code on the compute DSP. See docs/notes/bench/dsp.md,
 * "What the check proves".
 *
 * Methods follow the FastRPC module convention: 0 opens (in: name length,
 * name; out: handle), 1 closes, 2 is ours (in: words; out: four words).
 */
#include <stddef.h>
#include <stdint.h>

typedef uint64_t remote_handle64;
typedef struct { void *pv; size_t nLen; } remote_buf;
typedef union {
	remote_buf buf;
	uint32_t h;
	remote_handle64 h64;
	struct { int32_t fd; uint32_t offset; } dma;
} remote_arg;

#define SC_METHOD(sc)  (((sc) >> 24) & 0x1fu)
#define SC_INBUFS(sc)  (((sc) >> 16) & 0xffu)
#define SC_OUTBUFS(sc) (((sc) >> 8) & 0xffu)

#define COV_MAGIC 0x434f5644u
#define COV_EBADPARM 14

/* User-mode cycle counter: a value only the DSP can produce. */
static uint32_t upcycle_lo(void)
{
	uint32_t v;
	__asm__ volatile("%0 = upcyclelo" : "=r"(v));
	return v;
}

__attribute__((visibility("default")))
int covdsp_skel_handle_invoke(remote_handle64 h, uint32_t sc, remote_arg *pra)
{
	switch (SC_METHOD(sc)) {
	case 0:
		if (SC_INBUFS(sc) != 2)
			return COV_EBADPARM;
		pra[2].h64 = COV_MAGIC;
		return 0;
	case 1:
		return 0;
	case 2: {
		if (h != COV_MAGIC || SC_INBUFS(sc) != 1 || SC_OUTBUFS(sc) != 1 ||
		    pra[1].buf.nLen < 16)
			return COV_EBADPARM;
		const uint32_t *x = pra[0].buf.pv;
		size_t n = pra[0].buf.nLen / 4;
		uint32_t *out = pra[1].buf.pv;
		uint32_t t0 = upcycle_lo(), sum = 0, mix = 0;
		for (size_t i = 0; i < n; i++) {
			sum += x[i];
			mix = ((mix << 5) | (mix >> 27)) ^ x[i];
		}
		out[0] = sum;
		out[1] = mix;
		out[2] = COV_MAGIC;
		out[3] = upcycle_lo() - t0;
		return 0;
	}
	default:
		return COV_EBADPARM;
	}
}
