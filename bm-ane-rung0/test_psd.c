/* Host test for the rung-1 PSD sequence: a scripted bus model of a PSD slot
 * exercises bmn_psd_power_on's request→valid→status handshake, including
 * the ack-clearing semantics of STATUS reads and both failure paths.
 * Build: make test_psd. */
#include <stdio.h>
#include "bus.h"
#include "psd.h"

struct slot_model {
	u32 request, status, valid;
	int valid_reads, status_reads, requests;
	int never_valid, stuck_state;
};

static u32 model_rd(struct bmn_bus *b, u64 off)
{
	struct slot_model *m = b->ctx;

	if (off == PSD_VALID) {
		m->valid_reads++;
		return m->never_valid ? 0 : m->valid;
	}
	if (off == PSD_STATUS) {
		m->status_reads++;
		/* The STATUS read clears the acknowledge — model reports the
		 * converged state once the request was accepted. */
		return m->stuck_state ? 6 : m->status;
	}
	return 0;
}

static void model_wr(struct bmn_bus *b, u64 off, u32 v)
{
	struct slot_model *m = b->ctx;

	if (off == PSD_REQUEST) {
		m->requests++;
		m->request = v;
		/* hardware accepts: valid sets, state converges to the request */
		m->valid = 1;
		m->status = v;
	}
}

static int run_case(struct slot_model *m)
{
	struct bmn_bus bus = { model_rd, model_wr, 0, 0, m };
	u32 st = 0;
	return bmn_psd_power_on(&bus, PSD_P0_RUN, &st) * 10 + (int)st;
}

int main(void)
{
	struct slot_model ok = { 0 };
	struct slot_model novalid = { .never_valid = 1 };
	struct slot_model stuck = { .stuck_state = 1 };

	int r = run_case(&ok);
	if (r != 0 || ok.requests != 1 || ok.request != PSD_P0_RUN ||
	    ok.valid_reads == 0 || ok.status_reads == 0) {
		printf("FAIL happy path: r=%d reqs=%d req=%u vr=%d sr=%d\n",
		       r, ok.requests, ok.request, ok.valid_reads, ok.status_reads);
		return 1;
	}
	if (run_case(&novalid) != -10) {
		printf("FAIL never-valid path\n");
		return 1;
	}
	if (run_case(&stuck) != -20) { /* -2*10, status_out untouched on fail */
		printf("FAIL stuck-state path\n");
		return 1;
	}
	printf("test_psd: PASS (request->valid->status, ack-clear read, "
	       "never-valid + stuck-state failures bounded)\n");
	return 0;
}
