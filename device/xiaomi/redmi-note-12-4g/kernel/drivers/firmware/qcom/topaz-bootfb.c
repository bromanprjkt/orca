// SPDX-License-Identifier: GPL-2.0-only
/* Adapt the verified ABL splash reservation to earlycon and simpledrm. */
#include <linux/console.h>
#include <linux/font.h>
#include <linux/init.h>
#include <linux/io.h>
#include <linux/kernel.h>
#include <linux/libfdt.h>
#include <linux/memblock.h>
#include <linux/of_fdt.h>
#include <linux/platform_data/simplefb.h>
#include <linux/platform_device.h>
#include <linux/serial_core.h>
#include <linux/string.h>

#include <asm/early_ioremap.h>

#include "topaz-bootfb-fdt.h"

#define SCALE 2U
#define CELL_WIDTH (8U * SCALE)
#define CELL_HEIGHT (16U * SCALE)
#define COLUMNS (TOPAZ_FB_WIDTH / CELL_WIDTH)
#define ROWS (TOPAZ_FB_HEIGHT / CELL_HEIGHT)

static unsigned int column, row;
static bool row_dirty, ready;
static void __iomem *framebuffer;
static struct console *boot_console;

/*
 * tty0 exists before there is a physical console. fbcon becomes the
 * default VT driver on this profile. Never paint over it or the Qt UI.
 */
static bool topaz_vt_ready(void)
{
	const struct consw *driver = READ_ONCE(conswitchp);

	return driver && driver != &dummy_con;
}

static void __ref topaz_bootfb_write(struct console *console, const char *text,
			       unsigned int length)
{
	const unsigned int line_bytes = TOPAZ_FB_STRIDE * CELL_HEIGHT;
	unsigned int count, i, x, y;
	void __iomem *base = READ_ONCE(framebuffer), *line;
	const unsigned char *glyph;
	unsigned char ch;

	if (topaz_vt_ready() || (!base && READ_ONCE(system_state) >= SYSTEM_FREEING_INITMEM))
		return;

	while (length) {
		line = base ? base + row * line_bytes :
			early_memremap_prot(TOPAZ_FB_BASE + row * line_bytes,
				line_bytes, pgprot_val(pgprot_writecombine(PAGE_KERNEL)));
		if (!line)
			return;
		/* Rotate rows without copying the full 10 MiB scanout for each line. */
		if (!row_dirty) {
			memset_io(line, 0, line_bytes);
			row_dirty = true;
		}
		count = min(length, COLUMNS - column);
		for (i = 0; i < count; i++) {
			ch = text[i];
			if (ch == '\n' || ch == '\r')
				break;
			if (ch < 32 || ch > 126)
				ch = '?';
			glyph = font_vga_8x16.data + ch * 16U;
			for (y = 0; y < CELL_HEIGHT; y++)
				for (x = 0; x < CELL_WIDTH; x++)
					writel_relaxed(glyph[y / SCALE] & (0x80U >> (x / SCALE)) ?
						0x00ffffff : 0, line + y * TOPAZ_FB_STRIDE +
						(column * CELL_WIDTH + x) * 4U);
			column++;
		}
		if (!base)
			early_memunmap(line, line_bytes);
		text += i;
		length -= i;
		if (length && (*text == '\n' || *text == '\r')) {
			if (*text == '\n') {
				row = (row + 1) % ROWS;
				row_dirty = false;
			}
			column = 0;
			text++;
			length--;
		} else if (column == COLUMNS) {
			column = 0;
			row = (row + 1) % ROWS;
			row_dirty = false;
		}
	}
}

static int __init topaz_bootfb_setup(struct earlycon_device *device, const char *options)
{
	if ((options && *options) || !topaz_bootfb_fdt(initial_boot_params))
		return -ENODEV;
	/* Protect the scanout before the normal allocator and linear map exist. */
	if (memblock_reserve(TOPAZ_FB_BASE, TOPAZ_FB_RESERVED) ||
	    memblock_mark_nomap(TOPAZ_FB_BASE, TOPAZ_FB_RESERVED))
		return -ENOMEM;
	ready = true;
	boot_console = device->con;
	device->con->write = topaz_bootfb_write;
	return 0;
}
EARLYCON_DECLARE(topazfb, topaz_bootfb_setup);

static int __init topaz_bootfb_remap(void)
{
	if (ready && console_is_registered(boot_console)) {
		void __iomem *base = ioremap_wc(TOPAZ_FB_BASE, TOPAZ_FB_STRIDE * TOPAZ_FB_HEIGHT);

		if (!base) {
			/* The temporary fixmap helpers disappear with init memory. */
			unregister_console(boot_console);
			return -ENOMEM;
		}
		WRITE_ONCE(framebuffer, base);
		pr_notice("ORCA Topaz early console | waiting for fbcon\n");
	}
	return 0;
}
early_initcall(topaz_bootfb_remap);

static int __init topaz_bootfb_register(void)
{
	struct platform_device *device;
	struct simplefb_platform_data data = {
		.width = TOPAZ_FB_WIDTH,
		.height = TOPAZ_FB_HEIGHT,
		.stride = TOPAZ_FB_STRIDE,
		.format = "a8r8g8b8",
	};
	struct resource resource = {
		.start = TOPAZ_FB_BASE,
		.end = TOPAZ_FB_BASE + TOPAZ_FB_RESERVED - 1,
		.flags = IORESOURCE_MEM,
	};

	if (!ready) {
		pr_err("ORCA Topaz framebuffer handoff rejected or earlycon inactive\n");
		return -ENODEV;
	}
	device = platform_device_register_resndata(NULL, "simple-framebuffer",
		PLATFORM_DEVID_AUTO, &resource, 1, &data, sizeof(data));
	if (IS_ERR(device)) {
		pr_err("ORCA Topaz framebuffer registration failed: %pe\n", device);
		return PTR_ERR(device);
	}
	pr_info("ORCA Topaz ABL framebuffer registered, %ux%u\n",
		TOPAZ_FB_WIDTH, TOPAZ_FB_HEIGHT);
	return 0;
}

static int __init topaz_bootfb_handoff(void)
{
	int ret;

	/* Keep the firmware scanout through the first storage probe report. */
	ret = topaz_bootfb_register();
	if (ret)
		return ret;
	if (!framebuffer)
		return 0;
	if (!topaz_vt_ready()) {
		if (console_is_registered(boot_console)) {
			pr_err("ORCA Topaz fbcon unavailable | retaining early console\n");
			return 0;
		}
		pr_err("ORCA Topaz fbcon unavailable | early console inactive\n");
	} else {
		pr_notice("ORCA Topaz console | fbcon active\n");
	}
	if (console_is_registered(boot_console) && unregister_console(boot_console))
		return -EBUSY;
	iounmap(framebuffer);
	framebuffer = NULL;
	return 0;
}
late_initcall_sync(topaz_bootfb_handoff);
