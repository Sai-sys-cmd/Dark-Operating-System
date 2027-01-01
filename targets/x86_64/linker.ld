ENTRY(start)

PHDRS
{
	text   PT_LOAD FLAGS(5); /* read + execute */
	rodata PT_LOAD FLAGS(4); /* read */
	data   PT_LOAD FLAGS(6); /* read + write */
}

SECTIONS
{
	. = 1M;

	/* GRUB only searches the first 32 KiB of the file, so this goes first. */
	.boot :
	{
		KEEP(*(.multiboot_header))
	} :text

	.text :
	{
		*(.text .text.*)
	} :text

	. = ALIGN(4K);
	.rodata :
	{
		*(.rodata .rodata.*)
	} :rodata

	. = ALIGN(4K);
	.data :
	{
		*(.data .data.*)
	} :data

	.bss :
	{
		*(.bss .bss.*)
		*(COMMON)
	} :data

	. = ALIGN(4K);
	kernel_end = .;

	/DISCARD/ :
	{
		*(.comment)
		*(.note*)
		*(.eh_frame*)
	}
}
