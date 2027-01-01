; Going from the kernel to a program and back.

global user_enter
global user_leave
extern gdt_set_kernel_stack

%define USER_DATA (0x18 | 3)
%define USER_CODE (0x20 | 3)
%define FLAGS_INTERRUPTS_ON 0x202

section .text
bits 64

; int user_enter(entry, stack, argc, argv, uint64_t *kernel_stack)
;
; Starts running a program. Returns when user_leave() is called, with the
; status passed to that.
user_enter:
	push rbp
	push rbx
	push r12
	push r13
	push r14
	push r15

	; From here on, interrupting the program continues below this point
	mov [r8], rsp

	mov rbx, rdi
	mov r12, rsi
	mov r13, rdx
	mov r14, rcx
	mov rdi, rsp
	sub rsp, 8
	call gdt_set_kernel_stack

	; Pretend the program was interrupted and return to it. That is the only
	; way to get to a lower privilege level.
	push USER_DATA
	push r12
	push FLAGS_INTERRUPTS_ON
	push USER_CODE
	push rbx

	mov rdi, r13
	mov rsi, r14

	; Don't leave kernel values behind for it to see
	xor eax, eax
	xor ebx, ebx
	xor ecx, ecx
	xor edx, edx
	xor ebp, ebp
	xor r8d, r8d
	xor r9d, r9d
	xor r10d, r10d
	xor r11d, r11d
	xor r12d, r12d
	xor r13d, r13d
	xor r14d, r14d
	xor r15d, r15d
	iretq

; void user_leave(uint64_t kernel_stack, int status)
;
; Drops whatever the kernel was doing for the program, and makes user_enter()
; return.
user_leave:
	mov rsp, rdi
	mov eax, esi
	pop r15
	pop r14
	pop r13
	pop r12
	pop rbx
	pop rbp
	ret
