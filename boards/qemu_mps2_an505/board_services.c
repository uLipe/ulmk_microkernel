/* SPDX-License-Identifier: MIT */
/*
 * Board services — boards/qemu_mps2_an505/board_services.c
 *
 * Console IPC server (CMSDK APB UART0, polled TX).  Sleep uses the kernel
 * SysTick timing wheel via board_timer_sleep_us → ulmk_sleep_ms.
 */

#include <stdint.h>
#include <ulmk/microkernel.h>
#include "board_services.h"
#include "board_console.h"
#include "board_timer.h"
#include "board_internal.h"

#define CONSOLE_MSG_PUTC	1u
#define CONSOLE_MSG_WRITE	2u
#define CONSOLE_CHUNK_MAX	((ULMK_MSG_WORDS - 1u) * 4u)

/* CMSDK APB UART register indices (32-bit words). */
#define UART_DATA		0u
#define UART_STATE		1u	/* bit0 = TX buffer full */
#define UART_CTRL		2u	/* bit0 = TX enable      */
#define UART_BAUDDIV		4u	/* pclk / baud; QEMU requires >= 16 */
#define UART_STATE_TXFULL	(1u << 0)
#define UART_CTRL_TXEN		(1u << 0)
/* 25 MHz APB → ~115200 baud (BOARD_CPU_HZ / 115200). */
#define UART_BAUDDIV_115200	217u

static ulmk_ep_t          g_ep __attribute__((section(".user_bss")));
static volatile uint32_t *g_uart __attribute__((section(".user_bss")));

ulmk_ep_t board_service_ep(void)
{
	return g_ep;
}

static void console_putc_hw(char c)
{
	while (g_uart[UART_STATE] & UART_STATE_TXFULL)
		;
	g_uart[UART_DATA] = (uint32_t)(uint8_t)c;
}

static void board_server(void *arg)
{
	ulmk_msg_t msg;
	ulmk_msg_t reply;
	ulmk_tid_t sender;

	(void)arg;

	g_uart = ulmk_mem_map_resource(ULMK_RESOURCE_ID_CONSOLE,
				       ULMK_PERM_READ | ULMK_PERM_WRITE);
	if ((uintptr_t)g_uart != BOARD_CONSOLE_UART_BASE) {
		ulmk_thread_exit();
	}

	g_uart[UART_BAUDDIV] = UART_BAUDDIV_115200;
	g_uart[UART_CTRL] = UART_CTRL_TXEN;

	reply.label    = 0u;
	reply.words[0] = 0u;

	for (;;) {
		ulmk_ep_recv(g_ep, &msg, &sender);
		if (msg.label == CONSOLE_MSG_PUTC) {
			console_putc_hw((char)(uint8_t)msg.words[0]);
		} else if (msg.label == CONSOLE_MSG_WRITE) {
			const char *buf = (const char *)&msg.words[1];
			uint32_t len = msg.words[0];
			uint32_t i;

			if (buf && len > 0u) {
				if (len > CONSOLE_CHUNK_MAX)
					len = CONSOLE_CHUNK_MAX;
				for (i = 0u; i < len; i++)
					console_putc_hw(buf[i]);
			}
		}
		ulmk_ep_reply(sender, &reply);
	}
}

void board_services_init(const ulmk_boot_info_t *info)
{
	ulmk_thread_attr_t attr = {0};
	ulmk_tid_t         tid;

	(void)info;

	g_ep = ulmk_ep_create();
	if (g_ep == ULMK_EP_INVALID) {
		return;
	}

	attr.name       = "bsvc";
	attr.entry      = board_server;
	attr.priority   = 1u;
	attr.stack_size = 4096u;
	attr.privilege  = ULMK_PRIV_DRIVER;
	attr.caps = ULMK_CAP_MAP_PERIPH;
	attr.resource_mask = UINT64_C(1) << ULMK_RESOURCE_ID_CONSOLE;

	tid = ulmk_thread_create(&attr);
	if (tid == ULMK_TID_INVALID) {
		return;
	}

	(void)board_timer_start(info);
}
