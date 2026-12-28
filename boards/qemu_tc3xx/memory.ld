/* boards/qemu_tc3xx/memory.ld
 * Layer 3 — chip-specific input for QEMU KIT_AURIX_TC397B_TRB.
 * See docs/linker_spec.md §9 for the full contract.
 */
/* MEMORY is generated from dts/board.dts. */

ULMK_CSA_POOL_SIZE     = 0x4000;
ULMK_KERNEL_STACK_SIZE = 0x1000;
ULMK_ISR_STACK_SIZE    = 0x0800;
ULMK_MPU_ALIGN         = 64;

HAVE_CSA        = 1;
HAVE_SMALL_DATA = 1;
HAVE_BMHD       = 0;
