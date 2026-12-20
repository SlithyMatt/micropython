; setjmp and longjmp that also save and restore the page in the code window
; (slot 5), so that longjmp can return to a function in any code bank.  These
; are the C library's (picolibc's libc/machine/r88/setjmp.S) with that added.
; They must be in the main code bank, because longjmp changes the mapped bank.

MMU_SLOT5 = 0xFE0A

	.section .text.fixed.setjmp,"ax",@progbits
	.globl	setjmp
	.type	setjmp, @function
; int setjmp(jmp_buf env), env in BC
setjmp:
	exd			; DD = env
	lbcs			; BC = SP, at the return address
	lda	c
	sta	(dd)
	inc	dd
	lda	b
	sta	(dd)
	inc	dd
	lda	(bc)		; the return address
	sta	(dd)
	inc	dd
	inc	bc
	lda	(bc)
	sta	(dd)
	inc	dd
	.irp	r, MMU_SLOT5, __r8, __r9, __r10, __r11, __r12, __r13, __r14, __r15
	lda	\r
	sta	(dd)
	inc	dd
	lda	\r+1
	sta	(dd)
	inc	dd
	.endr
	ldb	#0
	ldc	#0
	rts
	.size	setjmp, .-setjmp

	.section .text.fixed.longjmp,"ax",@progbits
	.globl	longjmp
	.type	longjmp, @function
; void longjmp(jmp_buf env, int val), env in BC, val in DD
longjmp:
	exd			; DD = env, BC = val
	exe			; EE = val
	lda	(dd)		; SP as setjmp saw it
	ldc	a
	inc	dd
	lda	(dd)
	ldb	a
	inc	dd
	lds	bc
	lda	(dd)		; put the return address back
	sta	(bc)
	inc	dd
	inc	bc
	lda	(dd)
	sta	(bc)
	inc	dd
	.irp	r, MMU_SLOT5, __r8, __r9, __r10, __r11, __r12, __r13, __r14, __r15
	lda	(dd)
	sta	\r
	inc	dd
	lda	(dd)
	sta	\r+1
	inc	dd
	.endr
	exe			; BC = val, or 1 if it is 0
	lda	c
	ora	b
	jpnz	1f
	ldc	#1
1:
	rts
	.size	longjmp, .-longjmp

	.section .note.GNU-stack,"",@progbits
