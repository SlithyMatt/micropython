// This is found before the C library's <setjmp.h>.  The C library's longjmp doesn't
// restore the code bank that was mapped when setjmp was called, so it can't return
// to a function in a different code bank.  The versions in setjmp.s can.

#ifndef MICROPY_INCLUDED_MISTEROCKET_SETJMP_H
#define MICROPY_INCLUDED_MISTEROCKET_SETJMP_H

// SP, the return address, the code window's page and __r8-__r15.
typedef unsigned short jmp_buf[11];

int setjmp(jmp_buf env) __attribute__((returns_twice));
void longjmp(jmp_buf env, int val) __attribute__((noreturn));

#endif // MICROPY_INCLUDED_MISTEROCKET_SETJMP_H
