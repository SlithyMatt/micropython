#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "py/mpconfig.h"

void mp_hal_set_interrupt_char(int c);

void misterocket_term_init(void);
void misterocket_poll(void);

// Copy between memory and an offset in a physical page, continuing in the next pages.  This
// is DMA, which uses physical addresses, so unlike most of the SDK it can be given memory
// in slot 6.
void misterocket_copy(void *mem, uint16_t page, uint16_t offset, size_t len, bool to_mem);

// Returns whether there is a filesystem.
bool misterocket_disk_mount(void);
