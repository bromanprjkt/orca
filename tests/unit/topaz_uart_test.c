/* SPDX-License-Identifier: GPL-2.0-only */
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

typedef uint32_t u32;
enum geni_se_xfer_mode { GENI_SE_FIFO, GENI_SE_DMA };
struct geni_se { int unused; };
struct qcom_geni_device_data {
	bool console;
	enum geni_se_xfer_mode mode;
	int (*resources_init)(struct geni_se *se);
	int (*set_rate)(struct geni_se *se, unsigned long baud);
	int (*power_on)(struct geni_se *se);
	int (*power_off)(struct geni_se *se);
};
struct uart_ops { bool dma; };
static const struct uart_ops qcom_geni_console_pops = { false };
static const struct uart_ops qcom_geni_uart_pops = { true };
struct tty_port { unsigned int unused; };
struct uart_state { struct tty_port port; };
struct uart_port {
	unsigned char *membase;
	struct uart_state *state;
	const struct uart_ops *ops;
	struct { unsigned int rx; } icount;
};
static bool uart_console(const struct uart_port *port) { (void)port; return false; }
struct qcom_geni_serial_port { struct uart_port uport; bool brk; };
#define to_dev_port(port) ((struct qcom_geni_serial_port *)(port))
#define min_t(type, a, b) ((type)(a) < (type)(b) ? (type)(a) : (type)(b))
#define BYTES_PER_FIFO_WORD 4U
#define SE_GENI_RX_FIFO_STATUS 0
#define SE_GENI_RX_FIFOn 4
#define RX_FIFO_WC_MSK 0xffffU
#define RX_LAST (1U << 31)
#define RX_LAST_BYTE_VALID_SHFT 28
#define RX_LAST_BYTE_VALID_MSK (7U << RX_LAST_BYTE_VALID_SHFT)
#define TTY_NORMAL 0

static unsigned char mmio[8], payload[64], received[64];
static unsigned int consumed, inserted, pushes;
static u32 status;

static int geni_se_resources_init(struct geni_se *se) { (void)se; return 0; }
static int geni_serial_set_rate(struct geni_se *se, unsigned long baud)
{ (void)se; (void)baud; return 0; }
static int geni_se_resources_activate(struct geni_se *se) { (void)se; return 0; }
static int geni_se_resources_deactivate(struct geni_se *se) { (void)se; return 0; }
static int geni_se_domain_attach(struct geni_se *se) { (void)se; return 0; }
static int geni_se_set_perf_level(struct geni_se *se, unsigned long level)
{ (void)se; (void)level; return 0; }

static u32 readl(const unsigned char *address)
{
	assert(address == mmio + SE_GENI_RX_FIFO_STATUS);
	return status;
}

static void ioread32_rep(const unsigned char *address, void *buffer, unsigned int words)
{
	assert(address == mmio + SE_GENI_RX_FIFOn && words == 1);
	assert(consumed + 4 <= sizeof(payload));
	memcpy(buffer, payload + consumed, 4);
	consumed += 4;
}

static int uart_handle_break(struct uart_port *port) { (void)port; return 0; }
static int uart_prepare_sysrq_char(struct uart_port *port, unsigned char byte)
{ (void)port; (void)byte; return 0; }
static void tty_insert_flip_char(struct tty_port *port, unsigned char byte, int flag)
{
	(void)port;
	assert(!flag && inserted < sizeof(received));
	received[inserted++] = byte;
}
static void tty_flip_buffer_push(struct tty_port *port) { (void)port; pushes++; }

/* CONFIG_SERIAL_QCOM_GENI_CONSOLE is deliberately undefined. */
#include "uart-production.h"

int main(void)
{
	struct uart_state state = { 0 };
	struct qcom_geni_serial_port port = { .uport = { .membase = mmio, .state = &state } };
	const struct qcom_geni_device_data *data[] = {
		&qcom_geni_uart_data, &topaz_geni_uart_fifo_data, &sa8255p_qcom_geni_uart_data,
	};
	unsigned int i, bytes, drop;

	for (i = 0; i < sizeof(data) / sizeof(data[0]); i++) {
		assert(!data[i]->console);
		select_mode(&port.uport, data[i]);
		assert(port.uport.ops->dma == (i != 1));
		assert(data[i]->mode == (i == 1 ? GENI_SE_FIFO : GENI_SE_DMA));
	}
	for (i = 0; i < sizeof(payload); i++)
		payload[i] = (unsigned char)(i * 97);
	/* Include binary NUL, 0xff and a complete maximum-sized FIFO. */
	payload[0] = 0;
	payload[1] = 255;
	for (bytes = 0; bytes <= sizeof(payload); bytes++) {
		for (drop = 0; drop < 2; drop++) {
			consumed = inserted = pushes = port.uport.icount.rx = 0;
			status = (bytes + 3) / 4;
			if (bytes % 4)
				status |= RX_LAST | (bytes % 4) << RX_LAST_BYTE_VALID_SHFT;
			qcom_geni_serial_handle_rx_fifo(&port.uport, drop);
			assert(consumed == (bytes + 3) / 4 * 4);
			assert(inserted == (drop ? 0 : bytes));
			assert(port.uport.icount.rx == inserted);
			assert(pushes == (!drop && bytes ? 1U : 0U));
			assert(!memcmp(received, payload, inserted));
		}
	}
	puts("GENI FIFO binary RX, partial words and DMA separation passed");
	return 0;
}
