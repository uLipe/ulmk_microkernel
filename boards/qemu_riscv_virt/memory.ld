/* boards/qemu_riscv_virt/memory.ld — Layer 3 chip input for QEMU rv32 virt. */
/* MEMORY is generated from dts/board.dts. */

ULMK_KERNEL_STACK_SIZE = 0x1000;
ULMK_ISR_STACK_SIZE    = 0x0800;
ULMK_MPU_ALIGN         = 64;

HAVE_CSA        = 0;
HAVE_SMALL_DATA = 0;
HAVE_BMHD       = 0;
