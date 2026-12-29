/* SPDX-License-Identifier: GPL-2.0-only */
ENTRY(_head)
SECTIONS
{
	. = 0;
	.text : { KEEP(*(.text.head)) *(.text .text.*) }
	.rodata : { *(.rodata .rodata.*) }
	.data : { *(.data .data.*) }
	. = ALIGN(16);
	.bss (NOLOAD) : {
		*(.bss .bss.* COMMON)
		. = ALIGN(16);
		. += 8192;
		_stack_end = .;
	}
	_image_end = .;
	/DISCARD/ : { *(.comment .note.* .eh_frame*) }
}
