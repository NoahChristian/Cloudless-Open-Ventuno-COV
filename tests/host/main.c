/*
 * Run every shared library's selftest on the build machine.
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Noah Christian
 *
 * Built and run by tools/test_shared_c.py with the host C compiler. The same
 * selftest functions will also run on the microcontroller in Phase 3; this
 * build is what lets continuous integration prove the libraries before any
 * firmware exists.
 *
 * THE LAST LINE IS THE CONTRACT: "RESULT pass" or "RESULT fail". A crash or
 * an early exit never prints it, so a harness that requires it cannot mistake
 * a run that stopped for a run that passed. The exit status agrees with it.
 */

#include <stdio.h>
#include <string.h>

#include "acq.h"
#include "acqframe.h"
#include "dspref.h"
#include "linkframe.h"
#include "linkpage.h"
#include "linkstatus.h"
#include "linkstream.h"
#include "linkverb.h"
#include "vectors.h"
#include "whoami_app.h"

static int report(const char *name, int fails, const char *first)
{
	if (fails == 0) {
		printf("pass  %s\n", name);
	} else {
		printf("FAIL  %s: %d case(s), first: %s\n", name, fails,
		       first != NULL ? first : "(not recorded)");
	}
	return fails;
}

int main(int argc, char **argv)
{
	int fails = 0;
	int n;

	/* `vectors` and `blocks` print the reference output and nothing else. */
	if (argc > 1 && strcmp(argv[1], "vectors") == 0) {
		dump_vectors();
		return 0;
	}
	if (argc > 1 && strcmp(argv[1], "blocks") == 0) {
		dump_block_vectors();
		return 0;
	}

	/*
	 * Each selftest runs on its own line, BEFORE its failed-case pointer is
	 * read. Passing both as arguments to one call leaves the order to the
	 * compiler, and gcc read the pointer first: a failing run printed
	 * "(not recorded)" instead of the case that failed.
	 */
	n = linkf_selftest();
	fails += report("linkframe", n, linkf_selftest_failed_case);
	n = linkv_selftest();
	fails += report("linkverb", n, linkv_selftest_failed_case);
	n = linkp_selftest();
	fails += report("linkpage", n, linkp_selftest_failed_case);
	n = linkst_selftest();
	fails += report("linkstream", n, linkst_selftest_failed_case);
	n = links_selftest();
	fails += report("linkstatus", n, links_selftest_failed_case);
	n = acq_selftest();
	fails += report("acq", n, acq_selftest_failed_case);
	n = acqf_selftest();
	fails += report("acqframe", n, acqf_selftest_failed_case);
	n = whoami_app_selftest();
	fails += report("whoami_app", n, whoami_app_selftest_failed_case);
	n = dspref_selftest();
	fails += report("dspref", n, dspref_selftest_failed_case);

	printf("RESULT %s\n", fails == 0 ? "pass" : "fail");
	return fails == 0 ? 0 : 1;
}
