# bm-ane-rung0: bare-metal ANE rung-0 payload for T8152 (BMN-PAY-1).
# Two builds from the same sources:
#   payload.bin  freestanding aarch64 flat image, entry at +0x800 (chainload
#                convention, x0 = prepared FDT), for the Aura stage-2 path.
#   test_host    x86 unit test: runs the exact FDT walker + rung-0 dump
#                against a captured M6 prepared tree (graft-v6.dtb).

CROSS ?= aarch64-linux-gnu-
CC := $(CROSS)gcc
CFLAGS := -ffreestanding -nostdlib -Os -fno-stack-protector -fno-pic -fno-pie \
          -mgeneral-regs-only -Wall -Wextra

HOSTCC ?= gcc
HOSTCFLAGS := -O2 -Wall -Wextra

PAYLOAD_OBJS := entry.o main.o fdt.o dump.o psd.o eng.o dart.o dartmap.o po.o rtkit.o hs.o chan.o iocmd.o prog.o

# Rung-10 pack: stage w82-q0.anep (or another q0-style pack) as
# pack_q0.anep in this directory and pack_q0.S's strong symbols override
# main.c's weak no-pack defaults. Untracked on purpose — the blob is a
# lane-built probe artifact, not source.
ifneq ($(wildcard pack_q0.anep),)
PAYLOAD_OBJS += pack_q0.o
endif

# Build stamp embedded in the alive banner so a capture receipt proves which
# payload ran: HEAD + tracked diff + untracked files in this dir + pack blob.
BUILD_ID := $(shell { \
	git rev-parse --short=10 HEAD 2>/dev/null; \
	git status --porcelain . 2>/dev/null; \
	git diff HEAD -- . 2>/dev/null | sha256sum | cut -c1-12; \
	[ -f pack_q0.anep ] && sha256sum pack_q0.anep | cut -c1-12; \
	} | sha256sum | cut -c1-12)

all: payload.bin

# A source edit that leaves main.c untouched still changes BUILD_ID; without
# this stamp main.o keeps the old -DBMN_BUILD_ID while payload.buildid is
# rewritten, and the capture pin fails on every build. Depend on the stamp so
# main.o restamps exactly when the id changes.
FORCE:
.buildid: FORCE
	@tmp=$@.tmp; printf '%s\n' '$(BUILD_ID)' > $$tmp; \
	  { cmp -s $$tmp $@ && rm -f $$tmp; } || mv $$tmp $@

payload.bin: payload.elf
	$(CROSS)objcopy -O binary $< $@
	cp .buildid payload.buildid
	# Sidecar the feed preflight reads for the MachO vmsize field —
	# m1n1 zero-fills [filesize, vmsize), so the field must equal
	# __bss_end__ of THIS build, not a frozen constant.
	nm payload.elf | awk '$$3 == "__bss_end__" {print $$1}' > payload.vmsize

payload.elf: $(PAYLOAD_OBJS)
	$(CC) $(CFLAGS) -static -Wl,-Ttext=0,--build-id=none -o $@ $(PAYLOAD_OBJS)

%.o: %.c
	$(CC) $(CFLAGS) -MMD -MP -c -o $@ $<
main.o: main.c .buildid
	$(CC) $(CFLAGS) -DBMN_BUILD_ID='"$(BUILD_ID)"' -MMD -MP -c -o $@ $<
entry.o: entry.S
	$(CC) $(CFLAGS) -c -o $@ $<
pack_q0.o: pack_q0.S pack_q0.anep
	$(CC) $(CFLAGS) -c -o $@ $<

# Host-side test: same fdt.c + dump.c compiled for the build host.
test_host: test_host.o host_fdt.o host_dump.o
	$(HOSTCC) $(HOSTCFLAGS) -o $@ $^

test_host.o: test_host.c
	$(HOSTCC) $(HOSTCFLAGS) -c -o $@ $<
host_fdt.o: fdt.c
	$(HOSTCC) $(HOSTCFLAGS) -c -o $@ $<
host_dump.o: dump.c
	$(HOSTCC) $(HOSTCFLAGS) -c -o $@ $<

# Rung-1 PSD sequence test: scripted slot model, no FDT needed.
test_psd: test_psd.o host_psd.o
	$(HOSTCC) $(HOSTCFLAGS) -o $@ $^

test_psd.o: test_psd.c
	$(HOSTCC) $(HOSTCFLAGS) -c -o $@ $<
host_psd.o: psd.c
	$(HOSTCC) $(HOSTCFLAGS) -c -o $@ $<

# Rung-2 engine read-set test: capturing bus, order+offset + no-writes.
test_eng: test_eng.o host_eng.o host_dump.o host_fdt.o
	$(HOSTCC) $(HOSTCFLAGS) -o $@ $^

test_eng.o: test_eng.c
	$(HOSTCC) $(HOSTCFLAGS) -c -o $@ $<
host_eng.o: eng.c
	$(HOSTCC) $(HOSTCFLAGS) -c -o $@ $<

# Rung-3 DART diagnostic test: capturing bus, ERROR-first + read-only.
test_dart: test_dart.o host_dart.o host_dump.o host_fdt.o
	$(HOSTCC) $(HOSTCFLAGS) -o $@ $^

test_dart.o: test_dart.c
	$(HOSTCC) $(HOSTCFLAGS) -c -o $@ $<
host_dart.o: dart.c
	$(HOSTCC) $(HOSTCFLAGS) -c -o $@ $<

# Rung-6 DART map test: 2-level walk, live-entry refusal, enable sequence.
test_dartmap: test_dartmap.o host_dartmap.o host_dump.o host_fdt.o
	$(HOSTCC) $(HOSTCFLAGS) -o $@ $^

test_dartmap.o: test_dartmap.c
	$(HOSTCC) $(HOSTCFLAGS) -c -o $@ $<
host_dartmap.o: dartmap.c
	$(HOSTCC) $(HOSTCFLAGS) -c -o $@ $<

# Rung-7 handshake test: plan limits, block layout, publish, wait.
test_hs: test_hs.o host_hs.o host_dump.o host_fdt.o
	$(HOSTCC) $(HOSTCFLAGS) -o $@ $^

test_hs.o: test_hs.c
	$(HOSTCC) $(HOSTCFLAGS) -c -o $@ $<
host_hs.o: hs.c
	$(HOSTCC) $(HOSTCFLAGS) -c -o $@ $<

# Rung-8 channel-table test: parse/validate, overlap, ownership, SCRATCH3.
test_chan: test_chan.o host_chan.o host_hs.o host_dump.o host_fdt.o
	$(HOSTCC) $(HOSTCFLAGS) -o $@ $^

test_chan.o: test_chan.c
	$(HOSTCC) $(HOSTCFLAGS) -c -o $@ $<
host_chan.o: chan.c
	$(HOSTCC) $(HOSTCFLAGS) -c -o $@ $<

# Rung-9 IO command test: cmd exchange, ack/timeout, SHAREDMALLOC service.
test_iocmd: test_iocmd.o host_iocmd.o host_chan.o host_hs.o host_dump.o host_fdt.o
	$(HOSTCC) $(HOSTCFLAGS) -o $@ $^

test_iocmd.o: test_iocmd.c
	$(HOSTCC) $(HOSTCFLAGS) -c -o $@ $<
host_iocmd.o: iocmd.c
	$(HOSTCC) $(HOSTCFLAGS) -c -o $@ $<

# Rung-10 program-submit test: the whole wire sequence, scripted firmware
# replies + an IO_T2H finish event; ANEP parse bounds.
test_prog: test_prog.o host_prog.o host_iocmd.o host_chan.o host_hs.o host_dump.o host_fdt.o
	$(HOSTCC) $(HOSTCFLAGS) -o $@ $^

test_prog.o: test_prog.c
	$(HOSTCC) $(HOSTCFLAGS) -c -o $@ $<
host_prog.o: prog.c
	$(HOSTCC) $(HOSTCFLAGS) -c -o $@ $<

# Rung-4 postoffice test: capturing bus, STATUS-only + no-writes + no OUTBOX.
test_po: test_po.o host_po.o host_dump.o host_fdt.o
	$(HOSTCC) $(HOSTCFLAGS) -o $@ $^

test_po.o: test_po.c
	$(HOSTCC) $(HOSTCFLAGS) -c -o $@ $<
host_po.o: po.c
	$(HOSTCC) $(HOSTCFLAGS) -c -o $@ $<

# Rung-5 RTKit test: scripted mailbox (RX pop, TX free slots) + state machine.
test_rtkit: test_rtkit.o host_rtkit.o host_dump.o host_fdt.o
	$(HOSTCC) $(HOSTCFLAGS) -o $@ $^

test_rtkit.o: test_rtkit.c
	$(HOSTCC) $(HOSTCFLAGS) -c -o $@ $<
host_rtkit.o: rtkit.c
	$(HOSTCC) $(HOSTCFLAGS) -c -o $@ $<

# Fixture: the M6 prepared tree is tracked as .dts and compiled on demand.
testdata-t8152-graft.dtb: testdata-t8152-graft.dts
	dtc -q -I dts -O dtb -o $@ $<

check: test_host test_psd test_eng test_dart test_dartmap test_po test_rtkit test_hs test_chan test_iocmd test_prog testdata-t8152-graft.dtb
	./test_host testdata-t8152-graft.dtb
	./test_psd
	./test_eng
	./test_dart
	./test_dartmap
	./test_po
	./test_rtkit
	./test_hs
	./test_chan
	./test_iocmd
	./test_prog

# Feed-chain selftests: no hardware needed. verify_capture runs a
# synthetic capture + mutants; watch_selftest drives a PTY pair.
selftest:
	bash tools/verify_capture_selftest.sh
	python3 tools/watch_selftest.py
	@if [ -f $$HOME/scratch/w82-payload.macho ]; then \
	  bash tools/preflight_selftest.sh; \
	else \
	  echo "preflight selftest skipped (armed trio lives on the feed host)"; \
	fi
	@echo "SELFTEST ALL PASS"

.PHONY: selftest

clean:
	rm -f *.o payload.elf payload.bin test_host test_psd test_eng test_dart test_dartmap test_po test_rtkit test_hs test_chan test_iocmd test_prog
	rm -f testdata-t8152-graft.dtb
.PHONY: all check clean

-include $(PAYLOAD_OBJS:.o=.d)
