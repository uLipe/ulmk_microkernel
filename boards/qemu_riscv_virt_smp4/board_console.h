/* SPDX-License-Identifier: MIT */
/* boards/qemu_riscv_virt_smp4/board_console.h */

#ifndef BOARD_CONSOLE_H
#define BOARD_CONSOLE_H

#include <ulmk/microkernel.h>
#include <ulmk/resources.h>

#define BOARD_CONSOLE_UART_BASE		ULMK_DT_CONSOLE_BASE
#define BOARD_CONSOLE_UART_MAP_SIZE	ULMK_DT_CONSOLE_SIZE

ulmk_tid_t board_console_start(const ulmk_boot_info_t *info);
void       board_console_putc(char c);
void       board_console_puts(const char *s);
void       board_console_printf(const char *fmt, ...);

#endif /* BOARD_CONSOLE_H */
