global long_mode_start
extern kernel_main

section .text
bits 64

long_mode_start:
	; load null into all data segment registers
	mov ax, 0
	mov ss, ax
	mov ds, ax
	mov es, ax
	mov fs, ax
	mov gs, ax

	xor ebp, ebp ; marks the end of the stack for backtraces
	mov edi, edi ; first argument: multiboot info (clears the upper half of rdi)
	call kernel_main

.halt:
	cli
	hlt
	jmp .halt
