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

// The console: the SDK's text layer as a small VT100 terminal, and the keyboard.
// Under the mremu emulator's --semihost option, output also goes to its standard
// output, and input comes from its standard input until that ends.

#include <string.h>

#include <misterocket/sdk.h>

#include "py/mphal.h"
#include "py/runtime.h"
#include "py/stream.h"
#include "shared/runtime/interrupt_char.h"

#define SEMI_PUTC (*(volatile uint8_t *)0xFEF0)
#define SEMI_GETC (*(volatile uint8_t *)0xFEF1)
#define SEMI_STATUS (*(volatile uint8_t *)0xFEF2)
#define SEMI_CYCLES ((volatile uint8_t *)0xFEF4)

/******************************************************************************/
// Screen

// At 640x480 the screen has 80 columns and 60 rows, with a map of 128x64 tiles that ends
// where the font starts, like the smaller map.
#define HIRES_MAP_W (128)
#define HIRES_MAP_H (64)
#define HIRES_MAP (TEXT_FONT - (uint32_t)HIRES_MAP_W * HIRES_MAP_H * 2)
#define FONT_SIZE ((0x7f - ' ') * 8)
#define CURSOR_TILE ('_' - ' ')
#define CURSOR_ATTR (15 << 4) // white, the color of the text

// The far address of VRAM: page PAGE_VRAM of 8 KB pages.
#define VRAM_FAR ((uint32_t)PAGE_VRAM << 13)

uint8_t misterocket_term_cols = TEXT_COLS;
uint8_t misterocket_term_rows = TEXT_ROWS;
static bool term_hires;
static uint8_t term_col;
static uint8_t term_row;
static uint8_t term_top; // the map row at the top of the screen
static enum { ESC_NONE, ESC_START, ESC_BRACKET } term_esc;
static uint8_t term_esc_arg;

static uint8_t map_row(uint8_t row) {
    return (term_top + row) & ((term_hires ? HIRES_MAP_H : TEXT_MAP_H) - 1);
}

static uint32_t map_addr(uint8_t row, uint8_t col) {
    // Shift by whole bytes, as the CPU shifts by one bit at a time.
    uint16_t offset = (uint16_t)map_row(row) << 8;
    if (term_hires) {
        return HIRES_MAP + (uint16_t)(offset + col * 2);
    }
    return TEXT_MAP + (uint16_t)((offset >> 1) + col * 2);
}

static void term_draw(uint8_t row, uint8_t col, uint8_t c, uint8_t color) {
    uint8_t tile = (' ' <= c && c < 0x7f ? c : '?') - ' ';
    // One write, as each one maps a page.
    *(volatile __far uint16_t *)(VRAM_FAR + map_addr(row, col)) = (uint16_t)(uint8_t)(color << 4) << 8 | tile;
}

static void term_clear(uint8_t row, uint8_t col) {
    vram_fill_at(map_addr(row, col), (misterocket_term_cols - col) * 2, 0);
    dma_wait();
}

static void term_newline(void) {
    if (term_row < misterocket_term_rows - 1) {
        ++term_row;
        return;
    }
    // The map is taller than the screen and wraps, so scroll by moving the layer.
    term_top = map_row(1);
    term_clear(term_row, 0);
    layer_scroll(TEXT_LAYER, 0, term_top * 8);
}

static void term_back(uint8_t n) {
    // Go back over the ends of lines, for lines of input longer than the screen's width.
    while (n--) {
        if (term_col) {
            --term_col;
        } else if (term_row) {
            --term_row;
            term_col = misterocket_term_cols - 1;
        }
    }
}

static void term_putc(uint8_t c) {
    if (term_esc == ESC_START) {
        term_esc = c == '[' ? ESC_BRACKET : ESC_NONE;
        term_esc_arg = 0;
    } else if (term_esc == ESC_BRACKET) {
        if ('0' <= c && c <= '9') {
            term_esc_arg = term_esc_arg * 10 + (c - '0');
            return;
        }
        term_esc = ESC_NONE;
        if (c == 'K') {
            // Erase the rest of the input, which may go on to later lines.
            term_clear(term_row, term_col);
            for (uint8_t row = term_row + 1; row < misterocket_term_rows; ++row) {
                term_clear(row, 0);
            }
        } else if (c == 'D') {
            term_back(term_esc_arg ? term_esc_arg : 1);
        }
    } else if (c == 27) {
        term_esc = ESC_START;
    } else if (c == '\r') {
        term_col = 0;
    } else if (c == '\n') {
        term_newline();
    } else if (c == '\b') {
        term_back(1);
    } else if (c >= ' ') {
        term_draw(term_row, term_col, c, 15);
        if (++term_col == misterocket_term_cols) {
            term_col = 0;
            term_newline();
        }
    }
}

void misterocket_term_text(uint8_t col, uint8_t row, const char *str, size_t len, uint8_t color) {
    for (; len && col < misterocket_term_cols; --len, ++col) {
        term_draw(row, col, *str++, color);
    }
}

void misterocket_term_row(uint8_t row, const uint16_t *cells) {
    uint32_t addr = map_addr(row, 0);
    misterocket_copy((void *)cells, PAGE_VRAM + (uint16_t)(addr >> 13), (uint16_t)addr & 0x1fff, misterocket_term_cols * 2, false);
}

void misterocket_term_at(uint8_t col, uint8_t row) {
    term_col = col;
    term_row = row;
}

void misterocket_term_clear(void) {
    for (uint8_t row = 0; row < misterocket_term_rows; ++row) {
        term_clear(row, 0);
    }
    term_col = 0;
    term_row = 0;
}

void misterocket_term_restore(bool hires) {
    if (hires != term_hires) {
        term_hires = hires;
        misterocket_term_cols = hires ? 80 : TEXT_COLS;
        misterocket_term_rows = hires ? 60 : TEXT_ROWS;
        misterocket_term_clear();
    }
    uint32_t map = hires ? HIRES_MAP : TEXT_MAP;
    // The font is in far memory: see the Makefile.
    extern const __far uint8_t misterocket_font[];
    uint32_t font = (uint32_t)misterocket_font;
    phys_copy(PAGE_VRAM + (TEXT_FONT >> 13), TEXT_FONT & 0x1fff, font >> 13, (uint16_t)font & 0x1fff, FONT_SIZE);
    dma_wait();
    uint8_t regs[15] = {
        LAYER_1BPP | (hires ? LAYER_MAPW128 | LAYER_MAPH64 : LAYER_MAPW64 | LAYER_MAPH32), 0,
        map, map >> 8, map >> 16,
        (uint8_t)TEXT_FONT, (uint8_t)(TEXT_FONT >> 8), (uint8_t)(TEXT_FONT >> 16),
    };
    layer_set(TEXT_LAYER, regs);
    layer_scroll(TEXT_LAYER, 0, term_top * 8);
    pal_set(241, (const uint8_t[]) {255, 255, 255});
    layer_on(TEXT_LAYER);
}

mp_uint_t mp_hal_stdout_tx_strn(const char *str, size_t len) {
    for (size_t i = 0; i < len; ++i) {
        SEMI_PUTC = str[i];
        term_putc(str[i]);
    }
    return len;
}

/******************************************************************************/
// Keyboard

static uint8_t key_buf[32];
static uint8_t key_in;
static uint8_t key_out;
static uint8_t last_frame;

uint8_t misterocket_joy_pressed[12];

static void key_put(uint8_t c) {
    uint8_t next = (key_in + 1) & (sizeof(key_buf) - 1);
    if (next != key_out) {
        key_buf[key_in] = c;
        key_in = next;
    }
}

// Read the keyboard, if this is the first call in this frame.
void misterocket_poll(void) {
    uint8_t frame = *(volatile uint8_t *)&frames;
    if (frame == last_frame) {
        return;
    }
    last_frame = frame;
    input_update();
    for (uint8_t i = 0; i < sizeof(misterocket_joy_pressed); ++i) {
        misterocket_joy_pressed[i] |= joy_pressed[i];
    }
    uint8_t key;
    while ((key = key_get()) != 0) {
        if (key == mp_interrupt_char) {
            mp_sched_keyboard_interrupt();
        } else if (key < 0x80) {
            key_put(key);
        } else if (key <= KEY_PGDN || key == KEY_DELETE) {
            // Arrows, Home, End, Delete, Page Up and Page Down: VT100 sequences.
            key_put(27);
            key_put('[');
            if (key > KEY_END) {
                key_put(key == KEY_DELETE ? '3' : key == KEY_PGUP ? '5' : '6');
                key_put('~');
            } else {
                key_put("ABDCHF"[key - KEY_UP]);
            }
        } else if (key == KEY_F5) {
            // Not a standard sequence, but one that readline ignores.  It's for the editor.
            key_put(27);
            key_put('[');
            key_put('R');
        }
    }
}

// Text to read before any keys.
static char typed[160];
static uint8_t typed_pos;

void misterocket_type(const char *str, size_t len) {
    if (len >= sizeof(typed)) {
        len = sizeof(typed) - 1;
    }
    memcpy(typed, str, len);
    typed[len] = 0;
    typed_pos = 0;
}

static bool semihost_getc(uint8_t *c) {
    static enum { UNKNOWN, OPEN, CLOSED } state;
    if (state == UNKNOWN) {
        // Without semihosting its cycle counter reads as 0.
        uint8_t cycles = SEMI_CYCLES[0];
        cycles |= SEMI_CYCLES[1] | SEMI_CYCLES[2] | SEMI_CYCLES[3];
        state = cycles ? OPEN : CLOSED;
    }
    if (state == OPEN) {
        *c = SEMI_GETC;
        if (!(SEMI_STATUS & 1)) {
            return true;
        }
        state = CLOSED;
    }
    return false;
}

uintptr_t mp_hal_stdio_poll(uintptr_t poll_flags) {
    uintptr_t ret = poll_flags & MP_STREAM_POLL_WR;
    misterocket_poll();
    if (key_in != key_out) {
        ret |= poll_flags & MP_STREAM_POLL_RD;
    }
    return ret;
}

int mp_hal_stdin_rx_chr(void) {
    uint8_t c = typed[typed_pos];
    if (c) {
        ++typed_pos;
        return c;
    }
    if (semihost_getc(&c)) {
        return c;
    }

    // Blink the cursor over the character at its position while waiting for a key.
    // An empty cell has color 0, which is nearly black, so set the color too.
    volatile __far uint8_t *cell = (volatile __far uint8_t *)(VRAM_FAR + map_addr(term_row, term_col));
    uint8_t tile = cell[0];
    uint8_t attr = cell[1];
    uint8_t start = frames;
    bool shown = false;
    while (key_in == key_out) {
        bool show = !(((uint8_t)frames - start) & 0x20);
        if (show != shown) {
            cell[0] = show ? CURSOR_TILE : tile;
            cell[1] = show ? CURSOR_ATTR : attr;
            shown = show;
        }
        misterocket_poll();
    }
    if (shown) {
        cell[0] = tile;
        cell[1] = attr;
    }

    c = key_buf[key_out];
    key_out = (key_out + 1) & (sizeof(key_buf) - 1);
    return c;
}

/******************************************************************************/
// Time, counted in frames of 1/60 s

static uint16_t get_frames(void) {
    // The frame interrupt can change the count between reading its two bytes.
    uint16_t n;
    do {
        n = frames;
    } while (n != frames);
    return n;
}

mp_uint_t mp_hal_ticks_ms(void) {
    // Count frames in 32 bits, so that the result wraps at 2**16 ms and not when frames does.
    static uint32_t total;
    total += (uint16_t)(get_frames() - (uint16_t)total);
    return total * 50 / 3;
}

mp_uint_t mp_hal_ticks_us(void) {
    return mp_hal_ticks_ms() * 1000;
}

mp_uint_t mp_hal_ticks_cpu(void) {
    return mp_hal_ticks_ms();
}

void mp_hal_delay_ms(mp_uint_t ms) {
    uint16_t start = get_frames();
    uint16_t n = ((uint32_t)ms * 3 + 49) / 50;
    while ((uint16_t)(get_frames() - start) < n) {
        misterocket_poll();
        mp_handle_pending(MP_HANDLE_PENDING_CALLBACKS_AND_EXCEPTIONS);
    }
}

void mp_hal_delay_us(mp_uint_t us) {
    // Frames are the only clock.
    mp_hal_delay_ms(us / 1000);
}
