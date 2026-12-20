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

// The sdram module: the SDRAM that MicroPython doesn't use, as storage for bytes.

#include <misterocket/sdk.h>

#include "py/mphal.h"
#include "py/runtime.h"

// The program file is loaded at the start of the 32 MB.  This is more than it needs, so
// that its size doesn't change the addresses.  bank.py makes the linker check that.
#define SDRAM_START (0x100000)
#define SDRAM_SIZE (MISTEROCKET_EDITOR_START - SDRAM_START)

#define MMU_PAGE(slot) (((volatile uint16_t *)MMU_SLOT0)[slot])

void misterocket_copy(void *mem, uint16_t page, uint16_t offset, size_t len, bool to_mem) {
    uint16_t mem_page = MMU_PAGE((uintptr_t)mem >> 13);
    uint16_t mem_offset = (uintptr_t)mem & 0x1fff;
    if (to_mem) {
        phys_copy(mem_page, mem_offset, page, offset, len);
    } else {
        phys_copy(page, offset, mem_page, mem_offset, len);
    }
    dma_wait();
}

uint32_t misterocket_sdram_addr(mp_obj_t addr_in, uint32_t len) {
    long long addr = mp_obj_get_ll(addr_in);
    if (addr < 0 || addr > (long long)SDRAM_SIZE - len) {
        mp_raise_ValueError(MP_ERROR_TEXT("address out of range"));
    }
    return SDRAM_START + (uint32_t)addr;
}

static void sdram_copy(mp_obj_t addr_in, void *mem, size_t len, bool to_mem) {
    uint32_t start = misterocket_sdram_addr(addr_in, len);
    misterocket_copy(mem, start >> 13, start & 0x1fff, len, to_mem);
}

static mp_obj_t sdram_size(void) {
    return mp_obj_new_int_from_u32(SDRAM_SIZE);
}
static MP_DEFINE_CONST_FUN_OBJ_0(sdram_size_obj, sdram_size);

static mp_obj_t sdram_read(mp_obj_t addr, mp_obj_t len_in) {
    mp_int_t len = mp_obj_get_int(len_in);
    if (len < 0) {
        mp_raise_ValueError(NULL);
    }
    vstr_t vstr;
    vstr_init_len(&vstr, len);
    sdram_copy(addr, vstr.buf, len, true);
    return mp_obj_new_bytes_from_vstr(&vstr);
}
static MP_DEFINE_CONST_FUN_OBJ_2(sdram_read_obj, sdram_read);

static mp_obj_t sdram_readinto(mp_obj_t addr, mp_obj_t buf) {
    mp_buffer_info_t info;
    mp_get_buffer_raise(buf, &info, MP_BUFFER_WRITE);
    sdram_copy(addr, info.buf, info.len, true);
    return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_2(sdram_readinto_obj, sdram_readinto);

static mp_obj_t sdram_write(mp_obj_t addr, mp_obj_t buf) {
    mp_buffer_info_t info;
    mp_get_buffer_raise(buf, &info, MP_BUFFER_READ);
    sdram_copy(addr, info.buf, info.len, false);
    return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_2(sdram_write_obj, sdram_write);

static const mp_rom_map_elem_t sdram_module_globals_table[] = {
    { MP_ROM_QSTR(MP_QSTR___name__), MP_ROM_QSTR(MP_QSTR_sdram) },
    { MP_ROM_QSTR(MP_QSTR_size), MP_ROM_PTR(&sdram_size_obj) },
    { MP_ROM_QSTR(MP_QSTR_read), MP_ROM_PTR(&sdram_read_obj) },
    { MP_ROM_QSTR(MP_QSTR_readinto), MP_ROM_PTR(&sdram_readinto_obj) },
    { MP_ROM_QSTR(MP_QSTR_write), MP_ROM_PTR(&sdram_write_obj) },
};
static MP_DEFINE_CONST_DICT(sdram_module_globals, sdram_module_globals_table);

const mp_obj_module_t sdram_module = {
    .base = { &mp_type_module },
    .globals = (mp_obj_dict_t *)&sdram_module_globals,
};

MP_REGISTER_MODULE(MP_QSTR_sdram, sdram_module);
