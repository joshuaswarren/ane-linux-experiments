#!/usr/bin/env bash
# Diagnostic knobs for run.sh, sourced by run.sh and test_params.sh.
# setp <name> <value>: 0 written, 1 write failed, 2 n/a (this kernel's ane_h16_program has no such parameter).
# Builds differ: 3in1r2 and a3m-daily2-ane2740 declare only execute_depth, and a write to a missing sysfs parameter
# fails only as "Permission denied", so run.sh needs n/a to skip the rung instead of running it under a wrong label.
setp() {
	if [ -z "${PARAMS:-}" ] || [ ! -e "$PARAMS/$1" ]; then
		echo "n/a: parameter $1 absent on this kernel"
		return 2
	fi
	echo "$2" | sudo -n tee "$PARAMS/$1" >/dev/null
}
