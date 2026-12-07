/* DockChannel UART (apple,dockchannel-uart): console output for the rung-0
 * payload. Register model from drivers/tty/serial/apple_dockchannel.h in the
 * kernel tree: the "data" window carries TX8 at +0x04 and TX_FREE at +0x14.
 *
 * The channel drains only while a debug host reads it (VDM debugusb link).
 * With none, TX_FREE stays 0; like the kernel earlycon, we bound the wait per
 * character and mark no_reader so a long banner cannot wedge the payload.
 */
#ifndef BMN_UART_DC_H
#define BMN_UART_DC_H

#include "types.h"

#define DC_TX8		0x04
#define DC_TX_FREE	0x14
#define DC_TX_RETRIES	10000

struct dc_uart {
	volatile u32 *data;	/* first reg window ("data") */
	bool no_reader;
};

static inline void dc_uart_init(struct dc_uart *u, u64 data_base)
{
	u->data = (volatile u32 *)data_base;
	u->no_reader = false;
}

static inline void dc_putc(struct dc_uart *u, char c)
{
	unsigned int retries = u->no_reader ? 1 : DC_TX_RETRIES;

	while (u->data[DC_TX_FREE / 4] == 0 && --retries)
		__asm__ volatile("yield" ::: "memory");
	u->no_reader = !retries;
	if (!retries)
		return;
	u->data[DC_TX8 / 4] = (u32)(u8)c;
}

static inline void dc_puts(struct dc_uart *u, const char *s)
{
	while (*s)
		dc_putc(u, *s++);
}

static inline void dc_hex(struct dc_uart *u, u64 v, int width)
{
	char buf[17];
	int i = width ? width : 16;
	buf[i] = 0;
	while (i--) {
		unsigned int d = v & 0xf;
		buf[i] = d < 10 ? '0' + d : 'a' + d - 10;
		v >>= 4;
	}
	dc_puts(u, buf);
}

#endif
