CASE_NAME := smp_ipc_mesh
CASE_SRCS := root_thread.c
SENTINELS := "smp_ipc_mesh: PASS"
QEMU_TIMEOUT := 60
SMP := 1
EXTRA_CFLAGS = -DEXPECT_CPUS=$(SMP_N)

include ../sdk_case.mk
