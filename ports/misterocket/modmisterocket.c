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

// The misterocket module: the console's graphics, sprites, sound and controllers.
// README.md describes the functions.
//
// Every function and name here takes constant data from the main bank, and so from the
// Python heap.  That's why there are few names, and no keyword arguments.

#include <string.h>

#include <misterocket/sdk.h>

#include "py/mphal.h"
#include "py/runtime.h"

#define VRAM_SIZE (0x40000)
// The far address of VRAM: page PAGE_VRAM of 8 KB pages.
#define VRAM_FAR ((uint32_t)PAGE_VRAM << 13)

#define LAYER_REG8(layer, reg) MR_IO8((reg) + LAYER_STRIDE * (layer))

#define SPRITES (3) // the bit in VID_CTRL after the layers

/******************************************************************************/
// Arguments

static MP_NORETURN void raise_range(void) {
    mp_raise_ValueError(MP_ERROR_TEXT("value out of range"));
}

// An optional argument, from 0 to max.
static uint16_t arg_uint(size_t n_args, const mp_obj_t *args, size_t i, uint16_t def, uint16_t max) {
    if (i >= n_args) {
        return def;
    }
    mp_int_t val = mp_obj_get_int(args[i]);
    if (val < 0 || (uint16_t)val > max) {
        raise_range();
    }
    return val;
}

// A multiple of align, from 0 to max, which is also more than 16 bits.
static uint32_t arg_addr(mp_obj_t arg, uint32_t max, uint8_t align) {
    long long val = mp_obj_get_ll(arg);
    if (val < 0 || val > max || ((uint8_t)val & (align - 1))) {
        raise_range();
    }
    return val;
}

// n if an argument is 1 << n times the base, for n from 0 to max.
static uint8_t arg_log2(size_t n_args, const mp_obj_t *args, size_t i, uint8_t def, uint8_t base, uint8_t max) {
    uint16_t val = arg_uint(n_args, args, i, def, 255);
    uint16_t size = base;
    for (uint8_t n = 0; n <= max; ++n) {
        if (val == size) {
            return n;
        }
        size <<= 1;
    }
    raise_range();
}

// Which sides to play a sound on: -1 for the left, 1 for the right and 0 for both.
static int8_t arg_pan(size_t n_args, const mp_obj_t *args, size_t i) {
    return i < n_args ? mp_obj_get_int(args[i]) : 0;
}

/******************************************************************************/
// Screen

// The bitmap to draw on.
static uint32_t bitmap_addr;
static uint8_t bitmap_depth; // 0-3 for 1, 2, 4 and 8 bits per pixel

static void fill_vram(uint32_t addr, uint32_t len, uint8_t value);

static void set_video_bit(uint8_t bit, bool on) {
    if (on) {
        MR_IO8(VID_CTRL) |= bit;
    } else {
        MR_IO8(VID_CTRL) &= ~bit;
    }
}

static void set_layer(uint8_t layer, uint8_t ctrl, uint8_t opt, uint32_t map, uint32_t tiles) {
    uint8_t regs[15] = {
        ctrl, opt, map, map >> 8, map >> 16, tiles, tiles >> 8, tiles >> 16,
    };
    layer_set(layer, regs);
    set_video_bit(1 << layer, true);
}

// Not inlined, because GCC 16.2.1 for the r88 can crash when it passes the same constant in
// several arguments and registers.
static MP_NOINLINE void set_bitmap(uint8_t layer, uint32_t addr, uint8_t depth, uint8_t palette) {
    bitmap_addr = addr;
    bitmap_depth = depth;
    set_layer(layer, LAYER_BITMAP | depth, palette, addr, 0);
}

// show(layer, on=True)
static mp_obj_t misterocket_show(size_t n_args, const mp_obj_t *args) {
    uint8_t layer = arg_uint(n_args, args, 0, 0, SPRITES);
    set_video_bit(1 << layer, n_args < 2 || mp_obj_is_true(args[1]));
    return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_VAR_BETWEEN(misterocket_show_obj, 1, 2, misterocket_show);

static bool is_hires(void) {
    return MR_IO8(VID_CTRL) & VID_HIRES;
}

// hires(on)
static mp_obj_t misterocket_hires(mp_obj_t on_in) {
    bool on = mp_obj_is_true(on_in);
    if (on != is_hires()) {
        // The bitmap has the same size in both modes, with 2 bits per pixel at 640x480.
        fill_vram(0, 320UL * 240, 0);
        // The mode changes at the start of the next frame, so change the layers just before.
        uint8_t frame = *(volatile uint8_t *)&frames;
        while (*(volatile uint8_t *)&frames == frame) {
        }
        uint8_t shown = MR_IO8(VID_CTRL) & ~VID_HIRES;
        set_bitmap(0, 0, on ? 1 : 3, 0);
        misterocket_term_restore(on);
        MR_IO8(VID_CTRL) = shown | (on ? VID_HIRES : 0);
    }
    return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_1(misterocket_hires_obj, misterocket_hires);

// backdrop(color)
static mp_obj_t misterocket_backdrop(mp_obj_t color) {
    MR_IO8(VID_BACKDROP) = arg_uint(1, &color, 0, 0, 255);
    return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_1(misterocket_backdrop_obj, misterocket_backdrop);

// palette(first, colors)
static mp_obj_t misterocket_palette(mp_obj_t first_in, mp_obj_t colors) {
    uint8_t index = arg_uint(1, &first_in, 0, 0, 255);
    mp_buffer_info_t info;
    mp_get_buffer_raise(colors, &info, MP_BUFFER_READ);
    uint16_t n = info.len / 3;
    if (info.len % 3 || n > 256 - index) {
        raise_range();
    }
    for (const uint8_t *p = info.buf; n; --n, p += 3) {
        // The SDK uses slot 6, so it can't be given memory from the heap.
        uint8_t rgb[3] = {p[0], p[1], p[2]};
        pal_set(index++, rgb);
    }
    return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_2(misterocket_palette_obj, misterocket_palette);

// bitmap(layer, addr=0, bpp=8, palette=0)
static mp_obj_t misterocket_bitmap(size_t n_args, const mp_obj_t *args) {
    uint8_t layer = arg_uint(n_args, args, 0, 0, 2);
    uint32_t addr = n_args > 1 ? arg_addr(args[1], VRAM_SIZE - 4, 4) : 0;
    uint8_t depth = arg_log2(n_args, args, 2, 8, 1, 3);
    set_bitmap(layer, addr, depth, arg_uint(n_args, args, 3, 0, 15));
    return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_VAR_BETWEEN(misterocket_bitmap_obj, 1, 4, misterocket_bitmap);

// tilemap(layer, map, tiles, bpp=4, width=64, height=32, size=8)
static mp_obj_t misterocket_tilemap(size_t n_args, const mp_obj_t *args) {
    uint8_t layer = arg_uint(n_args, args, 0, 0, 2);
    uint32_t map = arg_addr(args[1], VRAM_SIZE - 2, 2);
    uint32_t tiles = arg_addr(args[2], VRAM_SIZE - 4, 4);
    uint8_t ctrl = arg_log2(n_args, args, 3, 4, 1, 3);
    ctrl |= arg_log2(n_args, args, 4, 64, 32, 2) << 4;
    ctrl |= arg_log2(n_args, args, 5, 32, 32, 2) << 6;
    ctrl |= arg_log2(n_args, args, 6, 8, 8, 1) << 3;
    set_layer(layer, ctrl, 0, map, tiles);
    return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_VAR_BETWEEN(misterocket_tilemap_obj, 3, 7, misterocket_tilemap);

// scroll(layer, x, y)
static mp_obj_t misterocket_scroll(mp_obj_t layer, mp_obj_t x, mp_obj_t y) {
    layer_scroll(arg_uint(1, &layer, 0, 0, 2), mp_obj_get_int(x) & 0xfff, mp_obj_get_int(y) & 0xfff);
    return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_3(misterocket_scroll_obj, misterocket_scroll);

// text(col, row, str, color=15)
static mp_obj_t misterocket_text(size_t n_args, const mp_obj_t *args) {
    uint8_t col = arg_uint(n_args, args, 0, 0, misterocket_term_cols - 1);
    uint8_t row = arg_uint(n_args, args, 1, 0, misterocket_term_rows - 1);
    size_t len;
    const char *str = mp_obj_str_get_data(args[2], &len);
    misterocket_term_text(col, row, str, len, arg_uint(n_args, args, 3, 15, 15));
    return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_VAR_BETWEEN(misterocket_text_obj, 3, 4, misterocket_text);

// cls()
static mp_obj_t misterocket_cls(void) {
    misterocket_term_clear();
    return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_0(misterocket_cls_obj, misterocket_cls);

// wait_frame(n=1)
static mp_obj_t misterocket_wait_frame(size_t n_args, const mp_obj_t *args) {
    for (uint16_t n = arg_uint(n_args, args, 0, 1, INT16_MAX); n; --n) {
        uint8_t frame = *(volatile uint8_t *)&frames;
        while (*(volatile uint8_t *)&frames == frame) {
            mp_handle_pending(MP_HANDLE_PENDING_CALLBACKS_AND_EXCEPTIONS);
        }
        misterocket_poll();
    }
    return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_VAR_BETWEEN(misterocket_wait_frame_obj, 0, 1, misterocket_wait_frame);

/******************************************************************************/
// Drawing on the bitmap

// Change the bits of mask in a byte of VRAM.
static void change_byte(uint32_t addr, uint8_t mask, uint8_t value) {
    volatile __far uint8_t *p = (volatile __far uint8_t *)(VRAM_FAR + addr);
    *p = (*p & ~mask) | (value & mask);
}

// The address of the byte with a pixel, which must be on the screen.
static uint32_t pixel_addr(uint16_t x, uint16_t y) {
    uint8_t shift = 3 - bitmap_depth;
    uint16_t stride = (is_hires() ? 640 : 320) >> shift;
    // Like the hardware, wrap at the end of VRAM.
    return (bitmap_addr + (uint32_t)y * stride + (x >> shift)) & (VRAM_SIZE - 1);
}

// The mask of a pixel in its byte, for the leftmost pixel.
static uint8_t left_mask(void) {
    return 0xff00 >> (1 << bitmap_depth);
}

// How far right a pixel is in its byte, in bits.
static uint8_t pixel_shift(uint16_t x) {
    return ((uint8_t)x & ((8 >> bitmap_depth) - 1)) << bitmap_depth;
}

// Draw w pixels to the right of x, y, where they are on the screen.
static void draw_span(int16_t x, int16_t y, int16_t w, uint8_t color) {
    int16_t width = is_hires() ? 640 : 320;
    if (x < 0) {
        w += x;
        x = 0;
    }
    if (w > width - x) {
        w = width - x;
    }
    if (w <= 0 || y < 0 || y >= (is_hires() ? 480 : 240)) {
        return;
    }
    // Fill a byte with the color.
    uint8_t value = color;
    for (uint8_t bits = 1 << bitmap_depth; bits < 8; bits <<= 1) {
        value = (value & ((1 << bits) - 1)) | (value << bits);
    }
    uint16_t last = x + w - 1;
    uint32_t addr = pixel_addr(x, y);
    uint16_t len = (last >> (3 - bitmap_depth)) - ((uint16_t)x >> (3 - bitmap_depth));
    uint8_t first_mask = 0xff >> pixel_shift(x);
    uint8_t last_mask = 0xff << (8 - (1 << bitmap_depth) - pixel_shift(last));
    if (len == 0) {
        change_byte(addr, first_mask & last_mask, value);
        return;
    }
    change_byte(addr, first_mask, value);
    if (len > 1) {
        vram_fill_at(addr + 1, len - 1, value);
    }
    change_byte(addr + len, last_mask, value);
}

static void draw_rect(int16_t x, int16_t y, int16_t w, int16_t h, uint8_t color) {
    if (y < 0) {
        h += y;
        y = 0;
    }
    for (; h > 0 && y < 480; --h) {
        draw_span(x, y++, w, color);
    }
}

// pixel(x, y[, color])
static mp_obj_t misterocket_pixel(size_t n_args, const mp_obj_t *args) {
    mp_int_t x = mp_obj_get_int(args[0]);
    mp_int_t y = mp_obj_get_int(args[1]);
    if (n_args > 2) {
        draw_span(x, y, 1, arg_uint(n_args, args, 2, 0, 255));
        return mp_const_none;
    }
    if (x < 0 || y < 0 || x >= (is_hires() ? 640 : 320) || y >= (is_hires() ? 480 : 240)) {
        return mp_const_none;
    }
    uint8_t value = *(volatile __far uint8_t *)(VRAM_FAR + pixel_addr(x, y));
    value = (uint8_t)(value << pixel_shift(x)) & left_mask();
    return MP_OBJ_NEW_SMALL_INT(value >> (8 - (1 << bitmap_depth)));
}
static MP_DEFINE_CONST_FUN_OBJ_VAR_BETWEEN(misterocket_pixel_obj, 2, 3, misterocket_pixel);

// line(x1, y1, x2, y2, color)
static mp_obj_t misterocket_line(size_t n_args, const mp_obj_t *args) {
    int32_t x = mp_obj_get_int(args[0]);
    int32_t y = mp_obj_get_int(args[1]);
    int32_t dx = mp_obj_get_int(args[2]) - x;
    int32_t dy = mp_obj_get_int(args[3]) - y;
    uint8_t color = arg_uint(n_args, args, 4, 0, 255);
    int8_t sx = 1;
    int8_t sy = 1;
    if (dx < 0) {
        dx = -dx;
        sx = -1;
    }
    if (dy < 0) {
        dy = -dy;
        sy = -1;
    }
    int32_t err = dx - dy;
    for (uint16_t n = dx > dy ? dx : dy;; --n) {
        draw_span(x, y, 1, color);
        if (n == 0) {
            break;
        }
        int32_t err2 = 2 * err;
        if (err2 > -dy) {
            err -= dy;
            x += sx;
        }
        if (err2 < dx) {
            err += dx;
            y += sy;
        }
    }
    return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_VAR_BETWEEN(misterocket_line_obj, 5, 5, misterocket_line);

// rect(x, y, w, h, color, fill=False)
static mp_obj_t misterocket_rect(size_t n_args, const mp_obj_t *args) {
    int16_t pos[4];
    for (uint8_t i = 0; i < 4; ++i) {
        pos[i] = mp_obj_get_int(args[i]);
    }
    uint8_t color = arg_uint(n_args, args, 4, 0, 255);
    if (pos[2] <= 0 || pos[3] <= 0) {
        return mp_const_none;
    }
    if (n_args > 5 && mp_obj_is_true(args[5])) {
        draw_rect(pos[0], pos[1], pos[2], pos[3], color);
    } else {
        draw_span(pos[0], pos[1], pos[2], color);
        draw_span(pos[0], pos[1] + pos[3] - 1, pos[2], color);
        draw_rect(pos[0], pos[1], 1, pos[3], color);
        draw_rect(pos[0] + pos[2] - 1, pos[1], 1, pos[3], color);
    }
    return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_VAR_BETWEEN(misterocket_rect_obj, 5, 6, misterocket_rect);

/******************************************************************************/
// VRAM

static uint32_t vram_range(mp_obj_t addr_in, uint32_t len) {
    uint32_t addr = arg_addr(addr_in, VRAM_SIZE, 1);
    if (len > VRAM_SIZE - addr) {
        raise_range();
    }
    return addr;
}

static void vram_buffer(mp_obj_t addr_in, mp_obj_t buf, bool to_mem) {
    mp_buffer_info_t info;
    mp_get_buffer_raise(buf, &info, to_mem ? MP_BUFFER_WRITE : MP_BUFFER_READ);
    uint32_t addr = vram_range(addr_in, info.len);
    misterocket_copy(info.buf, PAGE_VRAM + (uint16_t)(addr >> 13), addr & 0x1fff, info.len, to_mem);
}

// vram_write(addr, buf)
static mp_obj_t misterocket_vram_write(mp_obj_t addr, mp_obj_t buf) {
    vram_buffer(addr, buf, false);
    return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_2(misterocket_vram_write_obj, misterocket_vram_write);

// vram_readinto(addr, buf)
static mp_obj_t misterocket_vram_readinto(mp_obj_t addr, mp_obj_t buf) {
    vram_buffer(addr, buf, true);
    return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_2(misterocket_vram_readinto_obj, misterocket_vram_readinto);

static void fill_vram(uint32_t addr, uint32_t len, uint8_t value) {
    while (len) {
        uint16_t n = len > 0x8000 ? 0x8000 : len;
        vram_fill_at(addr, n, value);
        addr += n;
        len -= n;
    }
}

// vram_fill(addr, len, value)
static mp_obj_t misterocket_vram_fill(mp_obj_t addr, mp_obj_t len_in, mp_obj_t value) {
    uint32_t len = arg_addr(len_in, VRAM_SIZE, 1);
    fill_vram(vram_range(addr, len), len, arg_uint(1, &value, 0, 0, 255));
    return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_3(misterocket_vram_fill_obj, misterocket_vram_fill);

// vram_load(addr, sdram_addr, len)
static mp_obj_t misterocket_vram_load(mp_obj_t addr_in, mp_obj_t sdram_addr, mp_obj_t len_in) {
    uint32_t len = arg_addr(len_in, VRAM_SIZE, 1);
    uint32_t addr = vram_range(addr_in, len);
    uint32_t src = misterocket_sdram_addr(sdram_addr, len);
    while (len) {
        uint16_t n = len > 0x8000 ? 0x8000 : len;
        phys_copy(PAGE_VRAM + (uint16_t)(addr >> 13), addr & 0x1fff, src >> 13, src & 0x1fff, n);
        addr += n;
        src += n;
        len -= n;
    }
    return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_3(misterocket_vram_load_obj, misterocket_vram_load);

/******************************************************************************/
// Sprites

// sprite(n, x, y, addr, width=16, height=16, bpp=4, palette=0, priority=2, flip=0)
static mp_obj_t misterocket_sprite(size_t n_args, const mp_obj_t *args) {
    uint16_t n = arg_uint(n_args, args, 0, 0, 511);
    uint16_t x = mp_obj_get_int(args[1]) & 0x3ff;
    uint16_t y = mp_obj_get_int(args[2]) & 0x3ff;
    uint32_t addr = arg_addr(args[3], VRAM_SIZE - 32, 32);
    uint8_t attr = arg_log2(n_args, args, 4, 16, 8, 3);
    attr |= arg_log2(n_args, args, 5, 16, 8, 3) << 2;
    attr |= arg_log2(n_args, args, 6, 4, 4, 1) << 4;
    attr |= arg_uint(n_args, args, 9, 0, 3) << 5;
    uint8_t pal = SPR_ON | arg_uint(n_args, args, 7, 0, 15);
    pal |= arg_uint(n_args, args, 8, 2, 3) << 4;
    if (n > 127) {
        // By default the hardware only looks at the first 128.
        MR_IO16(SPR_COUNT) = 512;
    }
    spr_set(n, x, y, addr >> 5, attr, pal);
    return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_VAR_BETWEEN(misterocket_sprite_obj, 4, 10, misterocket_sprite);

// sprite_move(n, x, y)
static mp_obj_t misterocket_sprite_move(mp_obj_t n, mp_obj_t x, mp_obj_t y) {
    spr_move(arg_uint(1, &n, 0, 0, 511), mp_obj_get_int(x) & 0x3ff, mp_obj_get_int(y) & 0x3ff);
    return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_3(misterocket_sprite_move_obj, misterocket_sprite_move);

// sprite_hide([n])
static mp_obj_t misterocket_sprite_hide(size_t n_args, const mp_obj_t *args) {
    if (n_args) {
        spr_hide(arg_uint(n_args, args, 0, 0, 511));
    } else {
        spr_hide_all();
    }
    return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_VAR_BETWEEN(misterocket_sprite_hide_obj, 0, 1, misterocket_sprite_hide);

// collision()
static mp_obj_t misterocket_collision(void) {
    return mp_obj_new_bool(MR_IO8(VID_STATUS) & 4);
}
static MP_DEFINE_CONST_FUN_OBJ_0(misterocket_collision_obj, misterocket_collision);

/******************************************************************************/
// Sound

// hz(note)
static mp_obj_t misterocket_hz(mp_obj_t note) {
    return mp_obj_new_float(psg_note(arg_uint(1, &note, 0, 0, 127)) * (48828.0f / 65536.0f));
}
static MP_DEFINE_CONST_FUN_OBJ_1(misterocket_hz_obj, misterocket_hz);

// psg(voice, freq=0, volume=48, wave=PULSE, width=128, pan=0)
static mp_obj_t misterocket_psg(size_t n_args, const mp_obj_t *args) {
    uint8_t voice = arg_uint(n_args, args, 0, 0, 15);
    if (n_args == 1) {
        psg_off(voice);
        return mp_const_none;
    }
    mp_float_t freq = mp_obj_get_float(args[1]) * (65536.0f / 48828.0f) + 0.5f;
    if (!(freq >= 0.0f && freq < 65536.0f)) {
        raise_range();
    }
    uint8_t vol = arg_uint(n_args, args, 2, 48, 63);
    uint8_t wave = arg_uint(n_args, args, 3, WAVE_PULSE, 3);
    uint8_t width = arg_uint(n_args, args, 4, 128, 255);
    int8_t pan = arg_pan(n_args, args, 5);
    if (pan <= 0) {
        vol |= PSG_LEFT;
    }
    if (pan >= 0) {
        vol |= PSG_RIGHT;
    }
    psg_set(voice, (uint16_t)freq, vol, wave, width);
    return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_VAR_BETWEEN(misterocket_psg_obj, 1, 6, misterocket_psg);

// fm(channel[, note])
static mp_obj_t misterocket_fm(size_t n_args, const mp_obj_t *args) {
    uint8_t channel = arg_uint(n_args, args, 0, 0, 7);
    if (n_args == 1) {
        fm_off(channel);
    } else {
        fm_note(channel, fm_kc(arg_uint(n_args, args, 1, 0, 127)));
    }
    return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_VAR_BETWEEN(misterocket_fm_obj, 1, 2, misterocket_fm);

// Write the same register of the four operators of a channel, from the bytes of values,
// the highest first: the modulators M1 and M2, and then the carriers C1 and C2.
static void fm_operators(uint8_t reg, uint32_t values) {
    for (uint8_t i = 0; i < 4; ++i) {
        fm_write(reg, values >> 24);
        values <<= 8;
        reg += 8;
    }
}

// A sound like an electric piano, so that notes can be heard without a patch.
static void fm_default_patch(uint8_t channel) {
    fm_write(0x20 + channel, 0xc0 | 4 << 3 | 4); // both sides, feedback, two pairs
    fm_write(0x30 + channel, 0);                 // no fine tuning
    fm_write(0x38 + channel, 0);                 // no modulation by the LFO
    fm_operators(0x40 + channel, 0x01040101); // detune, multiple
    fm_operators(0x60 + channel, 0x24300a0a); // total level
    fm_operators(0x80 + channel, 0x1f1f1f1f); // attack
    fm_operators(0xa0 + channel, 0x0a0c0808); // first decay
    fm_operators(0xc0 + channel, 0x04040505); // second decay
    fm_operators(0xe0 + channel, 0x27272828); // decay level, release
}

// fm_patch(channel[, patch])
static mp_obj_t misterocket_fm_patch(size_t n_args, const mp_obj_t *args) {
    uint8_t channel = arg_uint(n_args, args, 0, 0, 7);
    if (n_args == 1) {
        fm_default_patch(channel);
        return mp_const_none;
    }
    mp_buffer_info_t info;
    mp_get_buffer_raise(args[1], &info, MP_BUFFER_READ);
    if (info.len & 1) {
        raise_range();
    }
    const uint8_t *p = info.buf;
    for (size_t i = 0; i < info.len && p[i]; i += 2) {
        fm_write(p[i] + channel, p[i + 1]);
    }
    return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_VAR_BETWEEN(misterocket_fm_patch_obj, 1, 2, misterocket_fm_patch);

// fm_write(reg, value)
static mp_obj_t misterocket_fm_write(mp_obj_t reg, mp_obj_t value) {
    fm_write(arg_uint(1, &reg, 0, 0, 255), arg_uint(1, &value, 0, 0, 255));
    return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_2(misterocket_fm_write_obj, misterocket_fm_write);

static void put24(uint8_t *p, uint32_t val) {
    p[0] = val;
    p[1] = val >> 8;
    p[2] = val >> 16;
}

// pcm(channel[, sdram_addr, len, rate=8000, volume=255, loop=None, bits=8, pan=0])
static mp_obj_t misterocket_pcm(size_t n_args, const mp_obj_t *args) {
    uint8_t channel = arg_uint(n_args, args, 0, 0, 7);
    if (n_args == 1) {
        pcm_stop(channel);
        return mp_const_none;
    }
    if (n_args == 2) {
        raise_range();
    }
    bool wide = arg_log2(n_args, args, 6, 8, 8, 1);
    uint32_t len = arg_addr(args[2], 0xffffff, 1);
    uint32_t start = misterocket_sdram_addr(args[1], wide ? len * 2 : len);
    if (len == 0 || (wide && (start & 1))) {
        raise_range();
    }
    uint32_t pitch = 8000;
    if (n_args > 3) {
        pitch = arg_addr(args[3], 781000, 1);
    }
    pitch = (pitch * 4096 + 48828 / 2) / 48828;
    uint8_t volume = arg_uint(n_args, args, 4, 255, 255);
    int8_t pan = arg_pan(n_args, args, 7);

    uint8_t params[14];
    put24(params, start);
    put24(params + 3, len);
    put24(params + 6, 0);
    params[9] = pitch;
    params[10] = pitch >> 8;
    params[11] = pan <= 0 ? volume : 0;
    params[12] = pan >= 0 ? volume : 0;
    params[13] = wide ? PCM_16BIT : 0;
    if (n_args > 5 && args[5] != mp_const_none) {
        put24(params + 6, arg_addr(args[5], len - 1, 1));
        params[13] |= PCM_REPEAT;
    }
    pcm_play(channel, params);
    return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_VAR_BETWEEN(misterocket_pcm_obj, 1, 8, misterocket_pcm);

// playing(channel)
static mp_obj_t misterocket_playing(mp_obj_t channel) {
    MR_IO8(PCM_SEL) = arg_uint(1, &channel, 0, 0, 7);
    return mp_obj_new_bool(MR_IO8(PCM_CTRL) & PCM_PLAY);
}
static MP_DEFINE_CONST_FUN_OBJ_1(misterocket_playing_obj, misterocket_playing);

// mixer(psg, fm, pcm)
static mp_obj_t misterocket_mixer(size_t n_args, const mp_obj_t *args) {
    volatile uint8_t *volumes = (volatile uint8_t *)MIX_PSG;
    for (uint8_t i = 0; i < 3; ++i) {
        volumes[i] = arg_uint(n_args, args, i, 0, 255);
    }
    return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_VAR_BETWEEN(misterocket_mixer_obj, 3, 3, misterocket_mixer);

/******************************************************************************/
// Controllers

// joy(player=0)
static mp_obj_t misterocket_joy(size_t n_args, const mp_obj_t *args) {
    uint8_t i = arg_uint(n_args, args, 0, 0, 5) * 2;
    return MP_OBJ_NEW_SMALL_INT(joy_held[i] | (uint16_t)(joy_held[i + 1] & 0x0f) << 8);
}
static MP_DEFINE_CONST_FUN_OBJ_VAR_BETWEEN(misterocket_joy_obj, 0, 1, misterocket_joy);

// pressed(player=0)
static mp_obj_t misterocket_pressed(size_t n_args, const mp_obj_t *args) {
    uint8_t i = arg_uint(n_args, args, 0, 0, 5) * 2;
    uint16_t buttons = misterocket_joy_pressed[i] | (uint16_t)(misterocket_joy_pressed[i + 1] & 0x0f) << 8;
    misterocket_joy_pressed[i] = 0;
    misterocket_joy_pressed[i + 1] = 0;
    return MP_OBJ_NEW_SMALL_INT(buttons);
}
static MP_DEFINE_CONST_FUN_OBJ_VAR_BETWEEN(misterocket_pressed_obj, 0, 1, misterocket_pressed);

// stick(player=0)
static mp_obj_t misterocket_stick(size_t n_args, const mp_obj_t *args) {
    volatile int8_t *axes = (volatile int8_t *)(JOY0_AX + arg_uint(n_args, args, 0, 0, 5) * 4);
    mp_obj_t items[2] = {MP_OBJ_NEW_SMALL_INT(axes[0]), MP_OBJ_NEW_SMALL_INT(axes[1])};
    return mp_obj_new_tuple(2, items);
}
static MP_DEFINE_CONST_FUN_OBJ_VAR_BETWEEN(misterocket_stick_obj, 0, 1, misterocket_stick);

/******************************************************************************/
// Reset

static void sound_reset(void) {
    for (uint8_t i = 0; i < 16; ++i) {
        psg_off(i);
    }
    for (uint8_t i = 0; i < 8; ++i) {
        pcm_stop(i);
        fm_off(i);
        // Stop the note quickly: release it at the highest rate.
        fm_operators(0xe0 + i, 0x0f0f0f0f);
    }
    MR_IO8(PCM_END) = 0xff;
    MR_IO8(MIX_PSG) = 0xff;
    MR_IO8(MIX_FM) = 0xff;
    MR_IO8(MIX_PCM) = 0xff;
    for (uint8_t i = 0; i < 8; ++i) {
        fm_default_patch(i);
    }
}

// Everything goes back to how it was when MicroPython started, except the text on the
// screen and the VRAM after the bitmap.
void misterocket_reset(void) {
    memset(misterocket_joy_pressed, 0, sizeof(misterocket_joy_pressed));
    sound_reset();
    spr_hide_all();
    MR_IO16(SPR_COUNT) = 128;
    MR_IO8(VID_CTRL) = VID_SPRITES;
    MR_IO8(VID_BACKDROP) = 0;
    fill_vram(0, 320UL * 240, 0);
    uint8_t i = 0;
    do {
        // The hardware's default palette: 3 bits of red, 3 of green and 2 of blue.
        uint8_t r = i >> 5;
        uint8_t g = (i >> 2) & 7;
        uint8_t rgb[3] = {r << 5 | r << 2 | r >> 1, g << 5 | g << 2 | g >> 1, (i & 3) * 0x55};
        pal_set(i, rgb);
    } while (++i);
    set_bitmap(0, 0, 3, 0);
    misterocket_term_restore(false);
}

static mp_obj_t misterocket_reset_fun(void) {
    misterocket_reset();
    return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_0(misterocket_reset_obj, misterocket_reset_fun);

/******************************************************************************/

static const mp_rom_map_elem_t misterocket_module_globals_table[] = {
    { MP_ROM_QSTR(MP_QSTR___name__), MP_ROM_QSTR(MP_QSTR_misterocket) },
    { MP_ROM_QSTR(MP_QSTR_format_disk), MP_ROM_PTR(&misterocket_format_disk_obj) },
    { MP_ROM_QSTR(MP_QSTR_reset), MP_ROM_PTR(&misterocket_reset_obj) },

    { MP_ROM_QSTR(MP_QSTR_show), MP_ROM_PTR(&misterocket_show_obj) },
    { MP_ROM_QSTR(MP_QSTR_hires), MP_ROM_PTR(&misterocket_hires_obj) },
    { MP_ROM_QSTR(MP_QSTR_backdrop), MP_ROM_PTR(&misterocket_backdrop_obj) },
    { MP_ROM_QSTR(MP_QSTR_palette), MP_ROM_PTR(&misterocket_palette_obj) },
    { MP_ROM_QSTR(MP_QSTR_bitmap), MP_ROM_PTR(&misterocket_bitmap_obj) },
    { MP_ROM_QSTR(MP_QSTR_tilemap), MP_ROM_PTR(&misterocket_tilemap_obj) },
    { MP_ROM_QSTR(MP_QSTR_scroll), MP_ROM_PTR(&misterocket_scroll_obj) },
    { MP_ROM_QSTR(MP_QSTR_text), MP_ROM_PTR(&misterocket_text_obj) },
    { MP_ROM_QSTR(MP_QSTR_cls), MP_ROM_PTR(&misterocket_cls_obj) },
    { MP_ROM_QSTR(MP_QSTR_wait_frame), MP_ROM_PTR(&misterocket_wait_frame_obj) },
    { MP_ROM_QSTR(MP_QSTR_pixel), MP_ROM_PTR(&misterocket_pixel_obj) },
    { MP_ROM_QSTR(MP_QSTR_line), MP_ROM_PTR(&misterocket_line_obj) },
    { MP_ROM_QSTR(MP_QSTR_rect), MP_ROM_PTR(&misterocket_rect_obj) },
    { MP_ROM_QSTR(MP_QSTR_vram_write), MP_ROM_PTR(&misterocket_vram_write_obj) },
    { MP_ROM_QSTR(MP_QSTR_vram_readinto), MP_ROM_PTR(&misterocket_vram_readinto_obj) },
    { MP_ROM_QSTR(MP_QSTR_vram_fill), MP_ROM_PTR(&misterocket_vram_fill_obj) },
    { MP_ROM_QSTR(MP_QSTR_vram_load), MP_ROM_PTR(&misterocket_vram_load_obj) },

    { MP_ROM_QSTR(MP_QSTR_sprite), MP_ROM_PTR(&misterocket_sprite_obj) },
    { MP_ROM_QSTR(MP_QSTR_sprite_move), MP_ROM_PTR(&misterocket_sprite_move_obj) },
    { MP_ROM_QSTR(MP_QSTR_sprite_hide), MP_ROM_PTR(&misterocket_sprite_hide_obj) },
    { MP_ROM_QSTR(MP_QSTR_collision), MP_ROM_PTR(&misterocket_collision_obj) },

    { MP_ROM_QSTR(MP_QSTR_hz), MP_ROM_PTR(&misterocket_hz_obj) },
    { MP_ROM_QSTR(MP_QSTR_psg), MP_ROM_PTR(&misterocket_psg_obj) },
    { MP_ROM_QSTR(MP_QSTR_fm), MP_ROM_PTR(&misterocket_fm_obj) },
    { MP_ROM_QSTR(MP_QSTR_fm_patch), MP_ROM_PTR(&misterocket_fm_patch_obj) },
    { MP_ROM_QSTR(MP_QSTR_fm_write), MP_ROM_PTR(&misterocket_fm_write_obj) },
    { MP_ROM_QSTR(MP_QSTR_pcm), MP_ROM_PTR(&misterocket_pcm_obj) },
    { MP_ROM_QSTR(MP_QSTR_playing), MP_ROM_PTR(&misterocket_playing_obj) },
    { MP_ROM_QSTR(MP_QSTR_mixer), MP_ROM_PTR(&misterocket_mixer_obj) },

    { MP_ROM_QSTR(MP_QSTR_joy), MP_ROM_PTR(&misterocket_joy_obj) },
    { MP_ROM_QSTR(MP_QSTR_pressed), MP_ROM_PTR(&misterocket_pressed_obj) },
    { MP_ROM_QSTR(MP_QSTR_stick), MP_ROM_PTR(&misterocket_stick_obj) },

    { MP_ROM_QSTR(MP_QSTR_SPRITES), MP_ROM_INT(SPRITES) },
    { MP_ROM_QSTR(MP_QSTR_PULSE), MP_ROM_INT(0) },
    { MP_ROM_QSTR(MP_QSTR_SAW), MP_ROM_INT(1) },
    { MP_ROM_QSTR(MP_QSTR_TRIANGLE), MP_ROM_INT(2) },
    { MP_ROM_QSTR(MP_QSTR_NOISE), MP_ROM_INT(3) },
    { MP_ROM_QSTR(MP_QSTR_RIGHT), MP_ROM_INT(JOY_RIGHT) },
    { MP_ROM_QSTR(MP_QSTR_LEFT), MP_ROM_INT(JOY_LEFT) },
    { MP_ROM_QSTR(MP_QSTR_DOWN), MP_ROM_INT(JOY_DOWN) },
    { MP_ROM_QSTR(MP_QSTR_UP), MP_ROM_INT(JOY_UP) },
    { MP_ROM_QSTR(MP_QSTR_A), MP_ROM_INT(JOY_A) },
    { MP_ROM_QSTR(MP_QSTR_B), MP_ROM_INT(JOY_B) },
    { MP_ROM_QSTR(MP_QSTR_X), MP_ROM_INT(JOY_X) },
    { MP_ROM_QSTR(MP_QSTR_Y), MP_ROM_INT(JOY_Y) },
    { MP_ROM_QSTR(MP_QSTR_L), MP_ROM_INT(JOY_L << 8) },
    { MP_ROM_QSTR(MP_QSTR_R), MP_ROM_INT(JOY_R << 8) },
    { MP_ROM_QSTR(MP_QSTR_SELECT), MP_ROM_INT(JOY_SELECT << 8) },
    { MP_ROM_QSTR(MP_QSTR_START), MP_ROM_INT(JOY_START << 8) },
};
static MP_DEFINE_CONST_DICT(misterocket_module_globals, misterocket_module_globals_table);

const mp_obj_module_t misterocket_module = {
    .base = { &mp_type_module },
    .globals = (mp_obj_dict_t *)&misterocket_module_globals,
};

MP_REGISTER_MODULE(MP_QSTR_misterocket, misterocket_module);
