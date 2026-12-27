/* SPDX-License-Identifier: MIT */
/*
 * Copyright (c) 2024-2026 Felipe Neves
 *
 * Userspace console API — boards/qemu_tc3xx/console.h
 *
 * Provides character output for userspace threads running on the QEMU
 * TC3xx target through the board console IPC server.
 *
 * Usage:
 *   console_init();          -- call once from the root thread
 *   console_puts("hello\n");
 *   console_printf("tick #%u\n", n);
 */

#ifndef QEMU_CONSOLE_H
#define QEMU_CONSOLE_H

#include <stdarg.h>

/*
 * Start the console server from the root thread if not already running.
 */
void console_init(void);

/* Write a NUL-terminated string to the console. */
void console_puts(const char *s);

/* printf-like output; uses a fixed 256-byte stack buffer. */
__attribute__((format(printf, 1, 2)))
void console_printf(const char *fmt, ...);

#endif /* QEMU_CONSOLE_H */
