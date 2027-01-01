; Entry points for every interrupt. Each one saves all registers, calls
; interrupt_dispatch(registers) in C, and restores registers from whatever
; stack pointer that returns. Returning a different task's saved registers is
; all it takes to switch tasks.

global interrupt_stubs
extern interrupt_dispatch

section .text
bits 64

; The CPU pushes an error code for some exceptions. Push a 0 for the others so
; the stack always has the same layout.
%define HAS_ERROR_CODE(n) (n == 8 || (n >= 10 && n <= 14) || n == 17 || n == 21 || n == 29 || n == 30)

%assign i 0
%rep 50
stub_%+i:
%if !HAS_ERROR_CODE(i)
	push 0
%endif
	push i
	jmp save_and_dispatch
%assign i i + 1
%endrep

save_and_dispatch:
	push rax
	push rbx
	push rcx
	push rdx
	push rsi
	push rdi
	push rbp
	push r8
	push r9
	push r10
	push r11
	push r12
	push r13
	push r14
	push r15

	cld
	mov rdi, rsp
	call interrupt_dispatch
	mov rsp, rax

	pop r15
	pop r14
	pop r13
	pop r12
	pop r11
	pop r10
	pop r9
	pop r8
	pop rbp
	pop rdi
	pop rsi
	pop rdx
	pop rcx
	pop rbx
	pop rax
	add rsp, 16 ; vector and error code
	iretq

section .rodata

interrupt_stubs:
%assign i 0
%rep 50
	dq stub_%+i
%assign i i + 1
%endrep
