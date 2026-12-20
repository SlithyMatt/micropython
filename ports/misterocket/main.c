/*
 * This file is part of the MicroPython project, http://micropython.org/
 *
 * The MIT License (MIT)
 *
 * Copyright (c) 2026 SlithyMatt
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in
 * all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
 * THE SOFTWARE.
 */

#include "py/compile.h"
#include "py/cstack.h"
#include "py/gc.h"
#include "py/mperrno.h"
#include "py/mphal.h"
#include "py/runtime.h"
#include "shared/readline/readline.h"
#include "shared/runtime/pyexec.h"

// From the linker script.
extern char __heap_start[], __heap_end[], __bss_end[], __stack[];

// Slot 6, the second part of the heap.  SDK routines and __far accesses map other
// pages here while they work and then put this one back, so none of them can be given
// a pointer to the Python heap that they would use in that time.
#define SLOT6_START ((char *)0xC000)
#define SLOT6_END ((char *)0xE000)

// What's left on the C stack when Python code gets a RuntimeError for recursion.
#define STACK_MARGIN (1024)

int main(void) {
    misterocket_term_clear();

    for (;;) {
        mp_cstack_init_with_top(__stack, __stack - __bss_end - STACK_MARGIN);
        gc_init(__heap_start, __heap_end);
        gc_add(SLOT6_START, SLOT6_END);
        mp_init();
        readline_init0();
        // After a soft reset, hide the last program's graphics and stop its sounds.
        misterocket_reset();

        bool run = true;
        if (misterocket_disk_mount()) {
            mp_obj_list_append(mp_sys_path, MP_OBJ_NEW_QSTR(MP_QSTR__slash_lib));
            run = !(pyexec_file_if_exists("boot.py") & PYEXEC_FORCED_EXIT);
            if (run && pyexec_mode_kind == PYEXEC_MODE_FRIENDLY_REPL) {
                run = !(pyexec_file_if_exists("main.py") & PYEXEC_FORCED_EXIT);
            }
        }

        while (run) {
            if (pyexec_mode_kind == PYEXEC_MODE_RAW_REPL) {
                if (pyexec_raw_repl() != 0) {
                    break;
                }
            } else {
                if (pyexec_friendly_repl() != 0) {
                    break;
                }
            }
        }

        mp_hal_stdout_tx_str("MPY: soft reboot\r\n");
        mp_deinit();
    }
}

void gc_collect(void) {
    gc_collect_start();
    // The callee-saved registers, which are in memory.
    extern void *__r8[];
    gc_collect_root(__r8, 8);
    // The stack.
    void *top_of_stack;
    gc_collect_root(&top_of_stack, (void **)MP_STATE_THREAD(stack_top) - &top_of_stack);
    gc_collect_end();
}

void nlr_jump_fail(void *val) {
    mp_hal_stdout_tx_str("FATAL: uncaught exception\r\n");
    for (;;) {
    }
}

#ifndef NDEBUG
void __assert_func(const char *file, int line, const char *func, const char *expr) {
    mp_printf(&mp_plat_print, "Assertion '%s' failed, at file %s:%d\n", expr, file, line);
    for (;;) {
    }
}
#endif
