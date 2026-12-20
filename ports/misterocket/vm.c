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

// Runs bytecode with the VM in parts: see vmpart.h.

#include "py/runtime.h"
#include "vmpart.h"

void *vm_part_exc;

#define ROW4(op) VM_PART_OF(op), VM_PART_OF((op) + 1), VM_PART_OF((op) + 2), VM_PART_OF((op) + 3)
#define ROW16(op) ROW4(op), ROW4((op) + 4), ROW4((op) + 8), ROW4((op) + 12)

const uint8_t vm_part_table[MP_BC_LOAD_CONST_SMALL_INT_MULTI] = {
    ROW16(0x00), ROW16(0x10), ROW16(0x20), ROW16(0x30), ROW16(0x40), ROW16(0x50), ROW16(0x60),
};

mp_vm_return_kind_t mp_execute_bytecode(mp_code_state_t *code_state, volatile mp_obj_t inject_exc) {
    mp_obj_t exc = inject_exc;
    for (;;) {
        uint8_t op = *code_state->ip;
        uint8_t part = op < MP_BC_LOAD_CONST_SMALL_INT_MULTI ? vm_part_table[op] : 0;
        mp_vm_return_kind_t ret;
        if (exc != MP_OBJ_NULL || part == 1) {
            // This is the only part that can raise an exception, and it does so before
            // it executes an opcode.
            ret = mp_execute_bytecode_part1(code_state, exc);
        } else if (part == 0) {
            ret = mp_execute_bytecode_part0(code_state, MP_OBJ_NULL);
        } else {
            ret = mp_execute_bytecode_part2(code_state, MP_OBJ_NULL);
        }
        if (ret == VM_RETURN_CHANGE_PART) {
            exc = MP_OBJ_NULL;
        } else if (ret == VM_RETURN_RAISE) {
            exc = MP_OBJ_FROM_PTR(vm_part_exc);
        } else {
            return ret;
        }
    }
}
