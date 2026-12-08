/* pack_q0.S — the q0-style ANEP pack as strong pack symbols.
 *
 * main.c's weak defaults (empty pack) lose to these when this object
 * links. The Makefile adds it to PAYLOAD_OBJS only when pack_q0.anep
 * sits in this directory (untracked; stage it from the bisect tree's
 * w82-q0.anep — the pack that retained and executed cleanly through
 * the real driver on M6). The blob stays out of git: 166 KiB of
 * lane-built probe content, and the payload must carry it inline
 * because there is no filesystem where it runs.
 */
	.section .rodata
	.balign 16
	.global bmn_prog_pack_blob
bmn_prog_pack_blob:
	.incbin "pack_q0.anep"
	.global bmn_prog_pack_blob_end
bmn_prog_pack_blob_end:

	.balign 4
	.global bmn_prog_pack_n
bmn_prog_pack_n:
	.word bmn_prog_pack_blob_end - bmn_prog_pack_blob
