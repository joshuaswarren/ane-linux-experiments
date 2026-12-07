/* Rung-2 engine read set — reads only, in register-map order. */
#include "eng.h"

static void pr_reg(bmn_puts_fn o, void *c, const char *name, u32 v)
{
	o(c, "    ");
	o(c, name);
	o(c, " = 0x");
	bmn_hex(o, c, v, 8);
	o(c, "\n");
}

void bmn_eng_dump(struct bmn_bus *asc, struct bmn_bus *rvbar,
		  const char *name, bmn_puts_fn out, void *ctx)
{
	out(ctx, "  ");
	out(ctx, name);
	out(ctx, ":\n");
	pr_reg(out, ctx, "CPU_CONTROL", bmn_rd(asc, ENG_CPU_CONTROL));
	pr_reg(out, ctx, "CPU_STATUS ", bmn_rd(asc, ENG_CPU_STATUS));
	pr_reg(out, ctx, "ASC_STATUS ", bmn_rd(asc, ENG_ASC_STATUS));
	for (int i = 0; i < 8; i++) {
		char nm[] = "SCRATCH0  ";

		nm[7] = '0' + i;
		pr_reg(out, ctx, nm, bmn_rd(asc, ENG_SCRATCH(i)));
	}
	pr_reg(out, ctx, "IPI_PEND  ", bmn_rd(asc, ENG_IPI_PENDING));
	if (rvbar)
		pr_reg(out, ctx, "RVBAR     ", bmn_rd(rvbar, ENG_RVBAR));
}
