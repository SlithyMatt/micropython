#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "py/mpconfig.h"
#include "py/obj.h"

void mp_hal_set_interrupt_char(int c);

void misterocket_poll(void);
// Make stdin read some text, as if it had been typed.
void misterocket_type(const char *str, size_t len);

// Copy between memory and an offset in a physical page, continuing in the next pages.  This
// is DMA, which uses physical addresses, so unlike most of the SDK it can be given memory
// in slot 6.
void misterocket_copy(void *mem, uint16_t page, uint16_t offset, size_t len, bool to_mem);

// Returns whether there is a filesystem.
bool misterocket_disk_mount(void);

// The end of the SDRAM is for the text in editor.c, and the sdram module has what's before it.
#define MISTEROCKET_EDITOR_SIZE (0x100000)
#define MISTEROCKET_EDITOR_START (0x2000000 - MISTEROCKET_EDITOR_SIZE)

// The physical address of len bytes at an address of the sdram module.
uint32_t misterocket_sdram_addr(mp_obj_t addr, uint32_t len);

MP_DECLARE_CONST_FUN_OBJ_0(misterocket_format_disk_obj);

// Write text without moving the cursor or going past the end of the row.
void misterocket_term_text(uint8_t col, uint8_t row, const char *str, size_t len, uint8_t color);
// Draw a whole row: the cells have a character - ' ' in the low byte, and a color * 16 in the high byte.
void misterocket_term_row(uint8_t row, const uint16_t *cells);
// Move the cursor.
void misterocket_term_at(uint8_t col, uint8_t row);
void misterocket_term_clear(void);
// Show the text layer again, if a program used it or its colors for something else.  Changing
// between 320x240 and 640x480 also clears it.
void misterocket_term_restore(bool hires);
extern uint8_t misterocket_term_cols;
extern uint8_t misterocket_term_rows;

// The buttons pressed since they were last read, with the same bytes as the SDK's joy_pressed.
extern uint8_t misterocket_joy_pressed[12];

void misterocket_reset(void);
