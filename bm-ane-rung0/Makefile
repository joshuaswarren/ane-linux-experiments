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

PAYLOAD_OBJS := entry.o main.o fdt.o dump.o

all: payload.bin

payload.bin: payload.elf
	$(CROSS)objcopy -O binary $< $@

payload.elf: $(PAYLOAD_OBJS)
	$(CC) $(CFLAGS) -static -Wl,-Ttext=0,--build-id=none -o $@ $(PAYLOAD_OBJS)

%.o: %.c
	$(CC) $(CFLAGS) -c -o $@ $<
entry.o: entry.S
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

check: test_host
	./test_host testdata-t8152-graft.dtb

clean:
	rm -f *.o payload.elf payload.bin test_host
.PHONY: all check clean
