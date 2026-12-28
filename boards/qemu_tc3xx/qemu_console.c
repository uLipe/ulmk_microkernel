/* SPDX-License-Identifier: MIT */
/*
 * Copyright (c) 2024-2026 Felipe Neves
 *
 * QEMU TC3xx console — boards/qemu_tc3xx/qemu_console.c
 *
 * The legacy API uses the same IPC server as board_console_* so the root
 * thread never needs to map the console or pass its area to children.
 */

#include <stdint.h>
#include <stdarg.h>
#include <ulmk/microkernel.h>
#include "board_console.h"
#include "console.h"

void console_init(void)
{
	if (board_console_start(NULL) == ULMK_TID_INVALID) {
		ulmk_thread_exit();
	}
}

void console_puts(const char *s)
{
	board_console_puts(s ? s : "(null)");
}

/*
 * Self-contained format engine — no <stdio.h>, no heap, no libc I/O.
 * Supports: %c %s %d %i %u %x %X %p %lu %lx %zu %%
 */

static void emit_char(char c)
{
	board_console_putc(c);
}

static void emit_u32_dec(uint32_t v)
{
	char buf[10];
	int i = 0;

	if (v == 0) {
		emit_char('0');
		return;
	}
	while (v) {
		buf[i++] = (char)('0' + (v % 10));
		v /= 10;
	}
	while (i--)
		emit_char(buf[i]);
}

static void emit_i32_dec(int32_t v)
{
	if (v < 0) {
		emit_char('-');
		emit_u32_dec((uint32_t)(-(v + 1)) + 1u);
	} else {
		emit_u32_dec((uint32_t)v);
	}
}

static void emit_ulmk_dec(unsigned long v)
{
	char buf[20];
	int i = 0;

	if (v == 0) {
		emit_char('0');
		return;
	}
	while (v) {
		buf[i++] = (char)('0' + (int)(v % 10));
		v /= 10;
	}
	while (i--)
		emit_char(buf[i]);
}

static void emit_ulmk_hex(unsigned long v, int upper)
{
	static const char lo[] = "0123456789abcdef";
	static const char hi[] = "0123456789ABCDEF";
	const char *digits = upper ? hi : lo;
	char buf[16];
	int i = 0;

	if (v == 0) {
		emit_char('0');
		return;
	}
	while (v) {
		buf[i++] = digits[v & 0xf];
		v >>= 4;
	}
	while (i--)
		emit_char(buf[i]);
}

void console_printf(const char *fmt, ...)
{
	va_list ap;
	int is_long;

	va_start(ap, fmt);

	while (*fmt) {
		if (*fmt != '%') {
			emit_char(*fmt++);
			continue;
		}
		fmt++;

		is_long = 0;
		if (*fmt == 'l') {
			is_long = 1;
			fmt++;
		} else if (*fmt == 'z') {
			is_long = (sizeof(size_t) > sizeof(uint32_t)) ? 1 : 0;
			fmt++;
		}

		switch (*fmt++) {
		case 'c':
			emit_char((char)va_arg(ap, int));
			break;
		case 's':
			console_puts(va_arg(ap, const char *));
			break;
		case 'd':
		case 'i':
			if (is_long)
				emit_i32_dec((int32_t)va_arg(ap, long));
			else
				emit_i32_dec(va_arg(ap, int32_t));
			break;
		case 'u':
			if (is_long)
				emit_ulmk_dec(va_arg(ap, unsigned long));
			else
				emit_u32_dec(va_arg(ap, uint32_t));
			break;
		case 'x':
			if (is_long)
				emit_ulmk_hex(va_arg(ap, unsigned long), 0);
			else
				emit_ulmk_hex((unsigned long)va_arg(ap, uint32_t), 0);
			break;
		case 'X':
			if (is_long)
				emit_ulmk_hex(va_arg(ap, unsigned long), 1);
			else
				emit_ulmk_hex((unsigned long)va_arg(ap, uint32_t), 1);
			break;
		case 'p':
			emit_char('0');
			emit_char('x');
			emit_ulmk_hex((unsigned long)(uintptr_t)va_arg(ap, void *), 0);
			break;
		case '%':
			emit_char('%');
			break;
		default:
			emit_char('?');
			break;
		}
	}

	va_end(ap);
}
