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


// The _edit module: the part of the text editor, examples/edit.py, that has to be quick.
//
// The text is in SDRAM with a gap at the cursor, so that typing doesn't move the rest.  The
// part of the SDRAM for it is twice the size of the biggest text, so the gap is never smaller
// than what moves across it, and the source and destination of a copy never overlap.

#include <string.h>

#include <misterocket/sdk.h>

#include "py/mphal.h"
#include "py/runtime.h"
#include "py/stream.h"

#define TEXT_MAX (0x40000)
#define TEXT_AREA (MISTEROCKET_EDITOR_START)
#define TEXT_AREA_SIZE (2 * TEXT_MAX)
#define CUT_AREA (TEXT_AREA + TEXT_AREA_SIZE)

#define TAB_WIDTH (8)
#define INDENT (4)
#define MAX_COLS (80)
#define CTRL(c) ((c) & 0x1f)

// The rows of the screen: the title, the text, a line for messages and two for help.
#define TEXT_TOP (1)
#define TEXT_HEIGHT (misterocket_term_rows - 4)
#define MESSAGE_ROW (misterocket_term_rows - 3)

#define CELL_WHITE (0xf000)

/******************************************************************************/
// The text

static uint32_t gap_start; // also the position of the cursor
static uint32_t gap_end;
static uint32_t cut_len;
static uint32_t line; // the cursor's, from 0
static bool modified;

// Part of the text, which starts at a multiple of the cache's size.
static uint32_t cache_start;
static uint8_t cache_len;
static uint8_t cache[128];

static uint32_t text_size(void) {
    return gap_start + (TEXT_AREA_SIZE - gap_end);
}

static void move_sdram(uint32_t dest, uint32_t src, uint32_t len) {
    while (len) {
        uint16_t n = len > 0x4000 ? 0x4000 : len;
        phys_copy(dest >> 13, (uint16_t)dest & 0x1fff, src >> 13, (uint16_t)src & 0x1fff, n);
        dma_wait();
        dest += n;
        src += n;
        len -= n;
    }
}

static void copy_mem(uint32_t addr, void *mem, uint16_t len, bool to_mem) {
    if (len) {
        misterocket_copy(mem, addr >> 13, (uint16_t)addr & 0x1fff, len, to_mem);
    }
}

// Read text, which must all be there.
static void read_text(uint32_t pos, uint8_t *buf, uint16_t len) {
    uint16_t before = 0;
    if (pos < gap_start) {
        before = gap_start - pos < len ? gap_start - pos : len;
        copy_mem(TEXT_AREA + pos, buf, before, true);
    }
    copy_mem(TEXT_AREA + pos + before + (gap_end - gap_start), buf + before, len - before, true);
}

// The text from a position on: returns where it is in the cache, and how much there is, which
// is 0 only at the end.  The functions below go through it like this because 32-bit
// arithmetic for each character is slow.
static const uint8_t *text_block(uint32_t pos, uint8_t *len) {
    if (pos < cache_start || pos - cache_start >= cache_len) {
        uint32_t size = text_size();
        if (pos >= size) {
            *len = 0;
            return cache;
        }
        cache_start = pos & ~(uint32_t)(sizeof(cache) - 1);
        uint32_t left = size - cache_start;
        cache_len = left < sizeof(cache) ? left : sizeof(cache);
        read_text(cache_start, cache, cache_len);
    }
    uint8_t i = (uint8_t)pos & (sizeof(cache) - 1);
    *len = cache_len - i;
    return cache + i;
}

// The character at a position, or -1 at the end.
static int16_t char_at(uint32_t pos) {
    uint8_t len;
    const uint8_t *p = text_block(pos, &len);
    return len ? *p : -1;
}

static void text_changed(void) {
    cache_len = 0;
    modified = true;
}

static uint32_t count_lines(uint32_t pos, uint32_t end) {
    uint32_t lines = 0;
    while (pos < end) {
        uint8_t len;
        const uint8_t *p = text_block(pos, &len);
        if (end - pos < len) {
            len = end - pos;
        }
        pos += len;
        uint8_t n = 0;
        do {
            if (*p++ == '\n') {
                ++n;
            }
        } while (--len);
        lines += n;
    }
    return lines;
}

// Move the cursor, and the gap with it.
static void seek(uint32_t pos) {
    if (pos < gap_start) {
        uint32_t n = gap_start - pos;
        line -= count_lines(pos, gap_start);
        move_sdram(TEXT_AREA + gap_end - n, TEXT_AREA + pos, n);
        gap_start -= n;
        gap_end -= n;
    } else if (pos > gap_start) {
        uint32_t n = pos - gap_start;
        line += count_lines(gap_start, pos);
        move_sdram(TEXT_AREA + gap_start, TEXT_AREA + gap_end, n);
        gap_start += n;
        gap_end += n;
    }
}

static bool has_room(uint32_t len) {
    return len <= TEXT_MAX - text_size();
}

// Insert at the cursor, which goes to the end of the new text.
static bool insert(const uint8_t *buf, uint16_t len) {
    if (!has_room(len)) {
        return false;
    }
    copy_mem(TEXT_AREA + gap_start, (void *)buf, len, false);
    gap_start += len;
    for (; len; --len) {
        if (*buf++ == '\n') {
            ++line;
        }
    }
    text_changed();
    return true;
}

// Delete from the cursor to a position after it.
static void delete_to(uint32_t pos) {
    if (pos > gap_start) {
        gap_end += pos - gap_start;
        text_changed();
    }
}

static uint32_t line_start(uint32_t pos) {
    while (pos) {
        uint8_t len;
        const uint8_t *p = text_block(pos - 1, &len);
        uint8_t before = p - cache + 1;
        uint8_t n = 0;
        do {
            if (*p-- == '\n') {
                return pos - n;
            }
        } while (++n != before);
        pos -= n;
    }
    return pos;
}

static uint32_t line_end(uint32_t pos) {
    for (;;) {
        uint8_t len;
        const uint8_t *p = text_block(pos, &len);
        uint8_t n = 0;
        for (; n != len; ++n) {
            if (*p++ == '\n') {
                return pos + n;
            }
        }
        if (len == 0) {
            return pos;
        }
        pos += len;
    }
}

static uint16_t next_col(uint16_t col, uint8_t c) {
    return c == '\t' ? (col / TAB_WIDTH + 1) * TAB_WIDTH : col + 1;
}

// The column on the screen of a position in the line that starts at start.
static uint16_t col_at(uint32_t start, uint32_t pos) {
    uint16_t col = 0;
    while (start < pos) {
        uint8_t len;
        const uint8_t *p = text_block(start, &len);
        if (pos - start < len) {
            len = pos - start;
        }
        start += len;
        do {
            col = next_col(col, *p++);
        } while (--len);
    }
    return col;
}

// The position of a column in the line that starts at pos, or the line's end.
static uint32_t pos_at(uint32_t pos, uint16_t want) {
    uint16_t col = 0;
    for (;;) {
        uint8_t len;
        const uint8_t *p = text_block(pos, &len);
        uint8_t n = 0;
        for (; n != len; ++n) {
            uint8_t c = *p++;
            if (c == '\n' || (col = next_col(col, c)) > want) {
                return pos + n;
            }
        }
        if (len == 0) {
            return pos;
        }
        pos += len;
    }
}

static uint8_t lower(uint8_t c) {
    return 'A' <= c && c <= 'Z' ? c + ('a' - 'A') : c;
}

/******************************************************************************/
// The screen

static uint32_t top_pos; // the start of the line at the top
static uint32_t top_line;
static uint16_t shift; // how far the cursor's line is scrolled to the left
static uint8_t cursor_row;
// The rows to draw, from the first up to but not including the last.
static uint8_t dirty_first;
static uint8_t dirty_last;
// Whether the text is a list, for pick(), with a bar behind the cursor's line.
static bool picking;

// The bar is on the bitmap, where a row of characters is 8 lines of 320 pixels with 8 bits, or
// 640 with 2 bits.
static void draw_bar(bool on) {
    bool hires = misterocket_term_cols == MAX_COLS;
    uint16_t size = hires ? 640 / 4 * 8 : 320 * 8;
    vram_fill_at((uint32_t)size * (TEXT_TOP + cursor_row), size, !on ? 0 : hires ? 0xaa : 2);
    dma_wait();
}

static void draw_message(const char *str, size_t len) {
    uint16_t cells[MAX_COLS];
    memset(cells, 0, sizeof(cells));
    misterocket_term_row(MESSAGE_ROW, cells);
    if (len) {
        uint8_t cols = misterocket_term_cols;
        uint8_t col = len + 4 < cols ? (cols - 4 - (uint8_t)len) / 2 : 0;
        misterocket_term_text(col, MESSAGE_ROW, "[ ", 2, 15);
        misterocket_term_text(col + 2, MESSAGE_ROW, str, len, 15);
        misterocket_term_text(col + 2 + (len < cols ? len : cols), MESSAGE_ROW, " ]", 2, 15);
    }
}

// Draw the line that starts at pos, and return the start of the next one.
static uint32_t draw_line(uint8_t row, uint32_t pos, uint16_t left) {
    uint16_t cells[MAX_COLS];
    memset(cells, 0, sizeof(cells));
    uint8_t cols = misterocket_term_cols;
    uint16_t col = 0;
    for (;;) {
        uint8_t len;
        const uint8_t *p = text_block(pos, &len);
        uint8_t n = 0;
        for (; n != len; ++n) {
            uint8_t c = *p++;
            if (c == '\n') {
                break;
            }
            if (col >= left) {
                uint16_t x = col - left;
                if (x >= cols) {
                    cells[cols - 1] = CELL_WHITE | ('$' - ' ');
                    break;
                }
                if (c != ' ' && c != '\t') {
                    cells[(uint8_t)x] = CELL_WHITE | (uint8_t)((' ' < c && c < 0x7f ? c : '?') - ' ');
                }
            }
            col = next_col(col, c);
        }
        pos += n;
        if (n != len || len == 0) {
            break;
        }
    }
    pos = line_end(pos);
    if (left) {
        cells[0] = CELL_WHITE | ('$' - ' ');
    }
    misterocket_term_row(TEXT_TOP + row, cells);
    return pos + 1;
}

static void draw_rows_from(uint8_t row) {
    if (row < dirty_first) {
        dirty_first = row;
    }
    dirty_last = TEXT_HEIGHT;
}

static void draw_cursor_row(void) {
    if (cursor_row < dirty_first) {
        dirty_first = cursor_row;
    }
    if (cursor_row >= dirty_last) {
        dirty_last = cursor_row + 1;
    }
}

static void draw(void) {
    uint8_t height = TEXT_HEIGHT;
    uint8_t cols = misterocket_term_cols;
    uint32_t start = line_start(gap_start);
    if (line < top_line || line - top_line >= height) {
        // Put the cursor in the middle.
        top_pos = start;
        top_line = line;
        for (uint8_t i = height / 2; i && top_pos; --i) {
            top_pos = line_start(top_pos - 1);
            --top_line;
        }
        draw_rows_from(0);
    }
    uint8_t row = line - top_line;

    uint16_t col = col_at(start, gap_start);
    uint16_t new_shift = 0;
    if (col >= cols - 1) {
        new_shift = col - (col - 6) % (cols - 8) - 6;
    }
    if (new_shift != shift || (shift && row != cursor_row)) {
        // The line that the cursor was on isn't scrolled any more.
        draw_cursor_row();
        cursor_row = row;
        draw_cursor_row();
    }
    shift = new_shift;
    if (picking) {
        draw_bar(false);
    }
    cursor_row = row;
    if (picking) {
        draw_bar(true);
    }

    if (dirty_first < dirty_last) {
        // Start from the cursor's line if it can, which saves finding the others.
        uint8_t i = 0;
        uint32_t pos = top_pos;
        if (dirty_first >= row) {
            i = row;
            pos = start;
        }
        for (; i < dirty_last; ++i) {
            if (i < dirty_first) {
                pos = line_end(pos) + 1;
            } else {
                pos = draw_line(i, pos, i == row ? shift : 0);
            }
        }
    }
    dirty_first = 255;
    dirty_last = 0;
    if (modified) {
        misterocket_term_text(cols - 9, 0, "Modified", 8, 15);
    }
    misterocket_term_at(col - shift, TEXT_TOP + row);
}

/******************************************************************************/
// Keys

#define SEQ(c) (0x100 + (c))
#define NO_KEY SEQ(0)

// A character, or SEQ() of the last one of an escape sequence.
static uint16_t get_key(void) {
    uint8_t c = mp_hal_stdin_rx_chr();
    if (c != 27) {
        return c;
    }
    if (mp_hal_stdin_rx_chr() != '[') {
        return NO_KEY;
    }
    c = mp_hal_stdin_rx_chr();
    if ('0' <= c && c <= '9') {
        mp_hal_stdin_rx_chr(); // ~
    }
    return SEQ(c);
}

static void new_line(void) {
    // Indent like the line before, and more after a colon.
    uint8_t buf[MAX_COLS];
    uint8_t n = 0;
    buf[n++] = '\n';
    uint32_t pos = line_start(gap_start);
    int16_t c;
    while (pos < gap_start && ((c = char_at(pos)) == ' ' || c == '\t') && n < sizeof(buf) - INDENT) {
        buf[n++] = c;
        ++pos;
    }
    if (gap_start && char_at(gap_start - 1) == ':') {
        memset(buf + n, ' ', INDENT);
        n += INDENT;
    }
    insert(buf, n);
}

static void move_lines(int8_t n, uint16_t col) {
    uint32_t pos = line_start(gap_start);
    for (; n < 0 && pos; ++n) {
        pos = line_start(pos - 1);
    }
    for (; n > 0; --n) {
        uint32_t end = line_end(pos);
        if (char_at(end) < 0) {
            break;
        }
        pos = end + 1;
    }
    seek(pos_at(pos, col));
}

static void cut_line(bool append) {
    uint32_t start = line_start(gap_start);
    uint32_t end = line_end(gap_start);
    if (char_at(end) == '\n') {
        ++end;
    }
    if (!append) {
        cut_len = 0;
    }
    seek(start);
    uint32_t len = end - start;
    if (len > TEXT_MAX - cut_len) {
        return;
    }
    move_sdram(CUT_AREA + cut_len, TEXT_AREA + gap_end, len);
    cut_len += len;
    delete_to(end);
}

static bool paste(void) {
    if (!has_room(cut_len)) {
        return false;
    }
    if (cut_len) {
        move_sdram(TEXT_AREA + gap_start, CUT_AREA, cut_len);
        uint32_t start = gap_start;
        gap_start += cut_len;
        text_changed();
        line += count_lines(start, gap_start);
    }
    return true;
}

// How many lines a key moves up or down, or 0 if it's another key.
static int8_t key_lines(uint16_t key) {
    if (key == SEQ('A') || key == CTRL('P')) {
        return -1;
    } else if (key == SEQ('B') || key == CTRL('N')) {
        return 1;
    } else if (key == SEQ('5') || key == CTRL('Y')) {
        return 2 - TEXT_HEIGHT;
    } else if (key == SEQ('6') || key == CTRL('V')) {
        return TEXT_HEIGHT - 2;
    }
    return 0;
}

// Do what a key does, and return whether it was one of the keys for this.
static bool edit_key(uint16_t key) {
    static uint16_t want_col; // for moving up and down past shorter lines
    static uint16_t last_key;
    uint16_t last = last_key;
    last_key = key;

    int8_t move = key_lines(key);
    if (move) {
        if (want_col == UINT16_MAX) {
            want_col = col_at(line_start(gap_start), gap_start);
        }
        move_lines(move, want_col);
        return true;
    }
    want_col = UINT16_MAX;

    if (key == SEQ('C') || key == CTRL('F')) {
        if (char_at(gap_start) >= 0) {
            seek(gap_start + 1);
        }
    } else if (key == SEQ('D') || key == CTRL('B')) {
        if (gap_start) {
            seek(gap_start - 1);
        }
    } else if (key == SEQ('H') || key == CTRL('A')) {
        seek(line_start(gap_start));
    } else if (key == SEQ('F') || key == CTRL('E')) {
        seek(line_end(gap_start));
    } else if (key == 8 || key == 127) {
        if (gap_start) {
            seek(gap_start - 1);
            goto delete;
        }
    } else if (key == SEQ('3') || key == CTRL('D')) {
    delete:;
        int16_t c = char_at(gap_start);
        if (c >= 0) {
            delete_to(gap_start + 1);
            // The row may not be on the screen, but then everything is drawn.
            cursor_row = line - top_line;
            if (c == '\n') {
                draw_rows_from(cursor_row);
            } else {
                draw_cursor_row();
            }
        }
    } else if (key == '\r' || key == '\n') {
        draw_rows_from(cursor_row);
        new_line();
    } else if (key == CTRL('K')) {
        draw_rows_from(cursor_row);
        cut_line(last == key);
    } else if (key == CTRL('U')) {
        draw_rows_from(cursor_row);
        return paste();
    } else if (key == '\t') {
        uint8_t n = INDENT - (uint8_t)col_at(line_start(gap_start), gap_start) % INDENT;
        draw_cursor_row();
        insert((const uint8_t *)"    ", n);
    } else if (key == CTRL('L')) {
        draw_rows_from(0);
    } else if (' ' <= key && key < 0x7f) {
        uint8_t c = key;
        draw_cursor_row();
        insert(&c, 1);
    } else {
        // Keys that do nothing are for this too, but F5 isn't.
        return key >= 0x100 && key != SEQ('R');
    }
    return true;
}

// The same for a list, where the cursor is always at the start of a line.
static bool pick_key(uint16_t key) {
    int8_t move = key_lines(key);
    if (move) {
        move_lines(move, 0);
    } else if (key == SEQ('H')) {
        seek(0);
    } else if (key == SEQ('F')) {
        seek(line_start(text_size()));
    } else {
        return key >= 0x100;
    }
    return true;
}

/******************************************************************************/
// The module

// clear(): start with no text
static mp_obj_t edit_clear(void) {
    gap_start = 0;
    gap_end = TEXT_AREA_SIZE;
    line = 0;
    top_pos = 0;
    top_line = 0;
    shift = 0;
    cursor_row = 0;
    text_changed();
    modified = false;
    return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_0(edit_clear_obj, edit_clear);

// insert(buf): insert at the cursor, and return whether there was room
static mp_obj_t edit_insert(mp_obj_t buf) {
    mp_buffer_info_t info;
    mp_get_buffer_raise(buf, &info, MP_BUFFER_READ);
    return mp_obj_new_bool(insert(info.buf, info.len));
}
static MP_DEFINE_CONST_FUN_OBJ_1(edit_insert_obj, edit_insert);

// read(pos, n): up to n bytes of the text
static mp_obj_t edit_read(mp_obj_t pos_in, mp_obj_t len_in) {
    uint32_t pos = mp_obj_get_ll(pos_in);
    uint16_t len = mp_obj_get_int(len_in);
    uint32_t size = text_size();
    uint32_t left = pos < size ? size - pos : 0;
    if (len > left) {
        len = left;
    }
    vstr_t vstr;
    vstr_init_len(&vstr, len);
    read_text(pos, (uint8_t *)vstr.buf, len);
    return mp_obj_new_bytes_from_vstr(&vstr);
}
static MP_DEFINE_CONST_FUN_OBJ_2(edit_read_obj, edit_read);

// state([modified]): (modified, line, column, number of lines), with the first line and column 1
static mp_obj_t edit_state(size_t n_args, const mp_obj_t *args) {
    if (n_args) {
        modified = mp_obj_is_true(args[0]);
    }
    mp_obj_t items[4] = {
        mp_obj_new_bool(modified),
        mp_obj_new_int_from_u32(line + 1),
        mp_obj_new_int_from_u32(col_at(line_start(gap_start), gap_start) + 1),
        mp_obj_new_int_from_u32(line + count_lines(gap_start, text_size()) + 1),
    };
    return mp_obj_new_tuple(4, items);
}
static MP_DEFINE_CONST_FUN_OBJ_VAR_BETWEEN(edit_state_obj, 0, 1, edit_state);

// goto(line)
static mp_obj_t edit_goto(mp_obj_t line_in) {
    long long want = mp_obj_get_ll(line_in);
    uint32_t pos = 0;
    while (--want > 0) {
        uint32_t end = line_end(pos);
        if (char_at(end) < 0) {
            break;
        }
        pos = end + 1;
    }
    seek(pos);
    return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_1(edit_goto_obj, edit_goto);

// find(str): go to the next one, or the first one if there are no more, ignoring case.
// Returns whether there is one.
static mp_obj_t edit_find(mp_obj_t str_in) {
    size_t len;
    const char *str = mp_obj_str_get_data(str_in, &len);
    if (len == 0) {
        return mp_const_false;
    }
    uint8_t first = lower(str[0]);
    uint32_t pos = gap_start + 1;
    uint32_t end = UINT32_MAX;
    while (pos < end) {
        uint8_t left;
        const uint8_t *p = text_block(pos, &left);
        if (left == 0) {
            if (end != UINT32_MAX) {
                break;
            }
            // Go on from the start, up to and including the cursor.
            pos = 0;
            end = gap_start + 1;
            continue;
        }
        uint8_t n = 0;
        while (n != left && lower(*p) != first) {
            ++p;
            ++n;
        }
        pos += n;
        if (n == left) {
            continue;
        }
        size_t i = 1;
        while (i < len) {
            int16_t c = char_at(pos + i);
            if (c < 0 || lower(c) != lower(str[i])) {
                break;
            }
            ++i;
        }
        if (i == len && pos < end) {
            seek(pos);
            return mp_const_true;
        }
        ++pos;
    }
    return mp_const_false;
}
static MP_DEFINE_CONST_FUN_OBJ_1(edit_find_obj, edit_find);

static uint16_t run(mp_obj_t message) {
    size_t len;
    const char *str = mp_obj_str_get_data(message, &len);
    draw_message(str, len);
    draw_rows_from(0);
    for (;;) {
        // When the keys come faster than it can draw, catch up with them first.
        if (!mp_hal_stdio_poll(MP_STREAM_POLL_RD)) {
            draw();
        }
        uint16_t key = get_key();
        if (len) {
            len = 0;
            draw_message(NULL, 0);
        }
        if (!(picking ? pick_key(key) : edit_key(key))) {
            return key;
        }
    }
}

// run(message): edit until a key that isn't for editing, and return its number
static mp_obj_t edit_run(mp_obj_t message) {
    return MP_OBJ_NEW_SMALL_INT(run(message));
}
static MP_DEFINE_CONST_FUN_OBJ_1(edit_run_obj, edit_run);

// pick(message): choose a line, until a key that isn't for moving.  Returns its number and the line.
static mp_obj_t edit_pick(mp_obj_t message) {
    modified = false;
    picking = true;
    uint16_t key = run(message);
    picking = false;
    vstr_t vstr;
    vstr_init_len(&vstr, (uint16_t)(line_end(gap_start) - gap_start));
    read_text(gap_start, (uint8_t *)vstr.buf, vstr.len);
    mp_obj_t items[2] = { MP_OBJ_NEW_SMALL_INT(key), mp_obj_new_str_from_vstr(&vstr) };
    return mp_obj_new_tuple(2, items);
}
static MP_DEFINE_CONST_FUN_OBJ_1(edit_pick_obj, edit_pick);

// ask(prompt, answer): let the user change the answer, and return it, or None after Ctrl-C
static mp_obj_t edit_ask(mp_obj_t prompt_in, mp_obj_t answer_in) {
    size_t prompt_len;
    const char *prompt = mp_obj_str_get_data(prompt_in, &prompt_len);
    size_t len;
    const char *answer = mp_obj_str_get_data(answer_in, &len);
    char buf[100];
    if (len > sizeof(buf)) {
        len = sizeof(buf);
    }
    memcpy(buf, answer, len);
    for (;;) {
        draw_message(NULL, 0);
        misterocket_term_text(0, MESSAGE_ROW, prompt, prompt_len, 15);
        // Show the end if it doesn't all fit.
        uint8_t room = misterocket_term_cols - 1 - prompt_len;
        uint8_t skip = len > room ? len - room : 0;
        misterocket_term_text(prompt_len, MESSAGE_ROW, buf + skip, len - skip, 15);
        misterocket_term_at(prompt_len + len - skip, MESSAGE_ROW);
        uint16_t key = get_key();
        if (key == '\r' || key == '\n' || key == CTRL('C')) {
            draw_message(NULL, 0);
            return key == CTRL('C') ? mp_const_none : mp_obj_new_str(buf, len);
        } else if (key == 8 || key == 127) {
            if (len) {
                --len;
            }
        } else if (' ' <= key && key < 0x7f && len < sizeof(buf)) {
            buf[len++] = key;
        }
    }
}
static MP_DEFINE_CONST_FUN_OBJ_2(edit_ask_obj, edit_ask);

// type(str): type at the prompt, after the program ends
static mp_obj_t edit_type(mp_obj_t str_in) {
    size_t len;
    const char *str = mp_obj_str_get_data(str_in, &len);
    misterocket_type(str, len);
    return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_1(edit_type_obj, edit_type);

static const mp_rom_map_elem_t edit_module_globals_table[] = {
    { MP_ROM_QSTR(MP_QSTR___name__), MP_ROM_QSTR(MP_QSTR__edit) },
    { MP_ROM_QSTR(MP_QSTR_clear), MP_ROM_PTR(&edit_clear_obj) },
    { MP_ROM_QSTR(MP_QSTR_insert), MP_ROM_PTR(&edit_insert_obj) },
    { MP_ROM_QSTR(MP_QSTR_read), MP_ROM_PTR(&edit_read_obj) },
    { MP_ROM_QSTR(MP_QSTR_state), MP_ROM_PTR(&edit_state_obj) },
    { MP_ROM_QSTR(MP_QSTR_goto), MP_ROM_PTR(&edit_goto_obj) },
    { MP_ROM_QSTR(MP_QSTR_find), MP_ROM_PTR(&edit_find_obj) },
    { MP_ROM_QSTR(MP_QSTR_run), MP_ROM_PTR(&edit_run_obj) },
    { MP_ROM_QSTR(MP_QSTR_pick), MP_ROM_PTR(&edit_pick_obj) },
    { MP_ROM_QSTR(MP_QSTR_ask), MP_ROM_PTR(&edit_ask_obj) },
    { MP_ROM_QSTR(MP_QSTR_type), MP_ROM_PTR(&edit_type_obj) },
};
static MP_DEFINE_CONST_DICT(edit_module_globals, edit_module_globals_table);

const mp_obj_module_t edit_module = {
    .base = { &mp_type_module },
    .globals = (mp_obj_dict_t *)&edit_module_globals,
};

MP_REGISTER_MODULE(MP_QSTR__edit, edit_module);
