/* Where the parts of a program go in its address space. See USER_START in
   memory.h. Each part gets its own pages, so they can have different rights. */

ENTRY(start)

PHDRS
{
	text   PT_LOAD FLAGS(5); /* read + execute */
	rodata PT_LOAD FLAGS(4); /* read */
	data   PT_LOAD FLAGS(6); /* read + write */
}

SECTIONS
{
	. = 0x8000000000;
	.text : { *(.text .text.*) } :text

	. = ALIGN(4K);
	.rodata : { *(.rodata .rodata.*) } :rodata

	. = ALIGN(4K);
	.data : { *(.data .data.*) *(.got .got.*) } :data
	.bss : { *(.bss .bss.*) *(COMMON) } :data

	/DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) }
}
