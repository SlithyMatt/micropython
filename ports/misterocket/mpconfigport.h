#include <stdint.h>

// Constant data, RAM and the bank stubs share the 40 KB main bank, so whatever
// features add to constant data comes out of the Python heap.  Code doesn't, as
// it goes in code banks.
#define MICROPY_CONFIG_ROM_LEVEL            (MICROPY_CONFIG_ROM_LEVEL_CORE_FEATURES)

#define MICROPY_ENABLE_COMPILER             (1)
#define MICROPY_HELPER_REPL                 (1)
#define MICROPY_REPL_AUTO_INDENT            (1)
#define MICROPY_REPL_BLANK_LINE_ENDS_BLOCK  (1)
#define MICROPY_KBD_EXCEPTION               (1)
#define MICROPY_PERSISTENT_CODE_LOAD        (1)
#define MICROPY_ENABLE_SOURCE_LINE          (1)
#define MICROPY_ERROR_REPORTING             (MICROPY_ERROR_REPORTING_NORMAL)
#define MICROPY_LONGINT_IMPL                (MICROPY_LONGINT_IMPL_MPZ)
#define MPZ_DIG_SIZE                        (8)
#define MICROPY_FLOAT_IMPL                  (MICROPY_FLOAT_IMPL_FLOAT)
#define MICROPY_FLOAT_FORMAT_IMPL           (MICROPY_FLOAT_FORMAT_IMPL_APPROX)
#define MICROPY_STACK_CHECK                 (1)
#define MICROPY_READLINE_HISTORY_SIZE       (4)

#define MICROPY_PY_ARRAY_SLICE_ASSIGN       (1)
#define MICROPY_PY_BUILTINS_EXECFILE        (1)
#define MICROPY_PY_BUILTINS_MEMORYVIEW      (1)
#define MICROPY_PY_IO                       (1)
#define MICROPY_PY_IO_IOBASE                (0)
#define MICROPY_PY_IO_BYTESIO               (1)
#define MICROPY_PY_OS                       (1)
#define MICROPY_PY_SYS_STDFILES             (1)
#define MICROPY_PY_TIME                     (1)
#define MICROPY_PY_SYS_MAXSIZE              (1)
#define MICROPY_PY_SYS_PLATFORM             "misterocket"

// The filesystem, on the data disk.  FatFs's one sector buffer is in the heap.
#define MICROPY_VFS                         (1)
#define MICROPY_READER_VFS                  (1)
#define MICROPY_VFS_BLOCKDEV_NATIVE         (1)
#define MICROPY_PY_VFS                      (0)
#define MICROPY_ENABLE_FINALISER            (1)
#define MICROPY_FATFS_ENABLE_LFN            (1)
#define MICROPY_FATFS_MAX_LFN               (64)
#define MICROPY_FATFS_LFN_CODE_PAGE         437
#define MICROPY_FATFS_RPATH                 (2)
#define MICROPY_FATFS_NORTC                 (1)

// Small initial allocations, to suit a small heap.
#define MICROPY_ALLOC_PATH_MAX              (64)
#define MICROPY_ALLOC_PARSE_CHUNK_INIT      (32)
#define MICROPY_ALLOC_QSTR_CHUNK_INIT       (32)
#define MICROPY_ALLOC_GC_STACK_SIZE         (32)

// Memory management.  The heap is in two parts: see main.c.
#define MICROPY_ENABLE_GC                   (1)
#define MICROPY_GC_SPLIT_HEAP               (1)

// Every type has an alignment of 1 on the Rocket88.  Python objects need to be at even
// addresses for MICROPY_OBJ_REPR_B, and so does the state that alloca() gives the VM.
#define MICROPY_OBJ_REPR                    (MICROPY_OBJ_REPR_B)
#define MICROPY_OBJ_BASE_ALIGNMENT          __attribute__((aligned(2)))
#define MICROPY_GC_UNALIGNED_POINTERS       (1)
#include <alloca.h>
#undef alloca
#define alloca(n)                           __builtin_alloca_with_align((n), 16)

#define MICROPY_HW_BOARD_NAME               "MiSTeRocket"
#define MICROPY_HW_MCU_NAME                 "ROCKET88"

typedef long mp_off_t;

// The C library only has this with some feature test macros.
#include <limits.h>
#ifndef SSIZE_MAX
#define SSIZE_MAX INT_MAX
#endif

// Look for Ctrl-C on the keyboard while Python code runs.
#define MICROPY_VM_HOOK_LOOP                extern void misterocket_poll(void); misterocket_poll();

#define MP_STATE_PORT MP_STATE_VM
