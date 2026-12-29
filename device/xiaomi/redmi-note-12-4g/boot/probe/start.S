/* SPDX-License-Identifier: GPL-2.0-only */
.section .text.head, "ax"
.global _head
_head:
	b probe_start
	.long 0
	.quad 0
	.quad _image_end
	.quad 10
	.quad 0, 0, 0
	.ascii "ARM\x64"
	.long 0

.section .text, "ax"
probe_start:
	msr daifset, #15
	mov x19, x0
	mrs x1, CurrentEL
	cmp x1, #4
	b.eq 1f
	cmp x1, #8
	b.ne probe_park
	mrs x2, sctlr_el2
	adr x3, probe_vectors
	msr vbar_el2, x3
	b 2f
1:
	mrs x2, sctlr_el1
	adr x3, probe_vectors
	msr vbar_el1, x3
2:
	/* Physical pointers require the MMU and data cache to be disabled. */
	tst x2, #1
	b.ne probe_park
	tst x2, #4
	b.ne probe_park
	msr spsel, #1
	adr x3, _stack_end
	mov sp, x3
	isb
	mov x0, x19
	bl probe_main
probe_park:
	wfe
	b probe_park

.macro probe_vector number
	.balign 128
	mov x3, #\number
	b probe_exception
.endm
.balign 2048
probe_vectors:
	.irp number,0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15
	probe_vector \number
	.endr

probe_exception:
	msr daifset, #15
	msr spsel, #1
	adr x4, _stack_end
	mov sp, x4
	mrs x4, CurrentEL
	cmp x4, #4
	b.ne 3f
	mrs x0, esr_el1
	mrs x1, elr_el1
	mrs x2, far_el1
	b 4f
3:
	mrs x0, esr_el2
	mrs x1, elr_el2
	mrs x2, far_el2
4:
	bl probe_fault
	b probe_park
