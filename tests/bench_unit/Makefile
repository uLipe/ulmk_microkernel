# SPDX-License-Identifier: MIT
.PHONY: all gen_config run clean
all: gen_config
gen_config clean:
	@true

run: all
	PYTHONPATH=../../tools/hil python3 -B test_syscall_bench.py
