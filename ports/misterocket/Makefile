include ../../py/mkenv.mk

# The r88 GCC toolchain, from https://github.com/SlithyMatt/r88-backends: an
# unpacked r88-gcc release, or what its scripts install.
R88_TOOLCHAIN ?= $(abspath $(TOP)/../r88-build/install)
CROSS_COMPILE ?= $(R88_TOOLCHAIN)/bin/r88-elf-

# The emulator, from https://github.com/SlithyMatt/misterocket, for "make run"
# and "make test".
MREMU ?= $(abspath $(TOP)/../misterocket/emu/mremu)

# The static checks are a GCC plugin, which needs GMP's headers for the host.
MICROPY_USE_COMPILER_PLUGIN ?= none

QSTR_DEFS = qstrdefsport.h
MICROPY_ROM_TEXT_COMPRESSION ?= 1
MICROPY_VFS_FAT = 1

include $(TOP)/py/py.mk
include $(TOP)/extmod/extmod.mk

INC += -I.
INC += -I$(TOP)
INC += -I$(BUILD)

CFLAGS += $(INC) -mboard=misterocket -Wall -Werror -std=gnu99
CFLAGS += -fdata-sections -ffunction-sections
CSUPEROPT = -Os

ifeq ($(DEBUG), 1)
CFLAGS += -g -Os
else
CFLAGS += -Os -DNDEBUG
endif
CFLAGS += $(CFLAGS_EXTRA)

# The bank packer doesn't count the padding that aligns jump tables, so code banks
# with them can overflow.
CFLAGS += -fno-jump-tables

# The SDK has routines with the same names as these, which FatFs wants from the port.
$(BUILD)/lib/oofatfs/ff.o $(BUILD)/disk.o: CFLAGS += -Ddisk_read=fatfs_disk_read -Ddisk_write=fatfs_disk_write

# FatFs's f_mkfs is bigger than a code bank.
$(BUILD)/extmod/vfs_fat.o: CFLAGS += -Df_mkfs=misterocket_mkfs

# The part of the main bank to keep for the Python heap, in bytes.  The bank packer
# fills the rest with the most-called functions, so a smaller heap makes the code
# faster.  The heap also has the 8 KB of slot 6.
MAIN_BANK_RESERVE ?= 7700

# The path must be written as the linker prints it, with no double slashes, because the
# bank packer's script refers to the libraries by name.
R88_LIB := $(abspath $(dir $(shell $(CC) -print-file-name=crt0.o)))
R88_BANK ?= $(R88_LIB)/bsp/r88-bank
LIBGCC := $(shell $(CC) $(CFLAGS) -print-libgcc-file-name)
LINK_LIBS = -L$(R88_LIB) --start-group -lmisterocket -lc -lr88rt $(LIBGCC) --end-group
LDFLAGS += --gc-sections -Map=$(BUILD)/firmware.map

SRC_C = \
	disk.c \
	editor.c \
	ffunicode.c \
	main.c \
	mathport.c \
	modmisterocket.c \
	mphalport.c \
	sdram.c \
	vm.c \
	vmpart0.c \
	vmpart1.c \
	vmpart2.c \
	shared/readline/readline.c \
	shared/runtime/interrupt_char.c \
	shared/runtime/pyexec.c \
	shared/runtime/stdout_helpers.c \
	shared/runtime/sys_stdio_mphal.c \
	shared/timeutils/timeutils.c \

SRC_S = setjmp.s

SRC_QSTR += $(SRC_C)

# py/vm.c is compiled by the vmpart*.c files instead: see vmpart.h.
OBJ += $(filter-out $(PY_BUILD)/vm.o,$(PY_CORE_O))
# disk.c has its own version of vfs_fat_diskio.c, and there is a smaller ffunicode.c.
OBJ += $(filter-out %/vfs_fat_diskio.o,$(addprefix $(BUILD)/, $(SRC_EXTMOD_C:.c=.o)))
OBJ += $(filter-out %/ffunicode.o,$(addprefix $(BUILD)/, $(SRC_THIRDPARTY_C:.c=.o)))
OBJ += $(addprefix $(BUILD)/, $(SRC_C:.c=.o))
OBJ += $(addprefix $(BUILD)/, $(SRC_S:.s=.o))
OBJ += $(BUILD)/font.o

all: $(BUILD)/micropython.R88

# The SDK's font, but in far memory, after the code banks.  In the main bank it would take
# 760 bytes from the heap, and it's only copied to VRAM.
$(BUILD)/font.o: $(R88_LIB)/libmisterocket.a | $(BUILD)/
	$(ECHO) "FONT $@"
	$(Q)$(AR) p $< libmisterocket_font8x8.o > $@.tmp
	$(Q)$(OBJCOPY) --redefine-sym font8x8=misterocket_font \
		--rename-section .rodata.font8x8=.far.rodata.font8x8 $@.tmp $@

# The bank packer gets one more object than the linker, with the size of the heap, so
# that it leaves room for it.
$(BUILD)/reserve.o: Makefile
	$(Q)echo '.section .data.reserve,"aw"; .globl __reserve; __reserve: .space $(MAIN_BANK_RESERVE)' | tr ';' '\n' | $(AS) -o $@ -

$(BUILD)/firmware.ld: $(OBJ) $(BUILD)/reserve.o bank.py
	$(ECHO) "BANK $@"
	$(Q)$(PYTHON) bank.py $(R88_BANK) -v --gc-sections -u __reserve --map $(BUILD)/banks.txt -o $@ \
		$(R88_LIB)/crt0.o $(OBJ) $(BUILD)/reserve.o $(LINK_LIBS)

$(BUILD)/firmware.elf: $(BUILD)/firmware.ld $(OBJ)
	$(ECHO) "LINK $@"
	$(Q)$(LD) $(LDFLAGS) -T $< -o $@ $(R88_LIB)/crt0.o $(OBJ) $(LINK_LIBS)
	$(Q)$(SIZE) $@

$(BUILD)/micropython.R88: $(BUILD)/firmware.elf
	$(ECHO) "Create $@"
	$(Q)$(OBJCOPY) -O binary $< $@

# "make run DISK=file" mounts a data disk.
run: $(BUILD)/micropython.R88
	$(MREMU) --keyboard --scale 2 $(if $(DISK),--disk $(DISK)) $<

# Runs one test at a time, and takes about 20 minutes.  The excluded tests need the
# unittest module, which isn't built in.
TEST_DIRS ?= basics float micropython misc
TEST_EXCLUDE = $(shell cd $(TOP)/tests && grep -lE '^ *(import|from) unittest' $(addsuffix /*.py,$(TEST_DIRS)))
# This one allocates 100000 lists, which takes longer than the time limit, and the tests
# after it then fail too.
TEST_EXCLUDE += basics/memoryview_gc.py

test: $(BUILD)/micropython.R88
	$(Q)cd $(TOP)/tests && $(PYTHON) ./run-tests.py $(addprefix -e ,$(TEST_EXCLUDE)) \
		-t "exec:$(MREMU) --headless --no-save --semihost $(abspath $<)" -d $(TEST_DIRS)

.PHONY: run test

include $(TOP)/py/mkrules.mk
