// Compiles part VM_PART of the VM: see vmpart.h.

#include "py/mpconfig.h"
#include "vmpart.h"

#define VM_PART_NAME2(name, part) name##_part##part
#define VM_PART_NAME(name, part) VM_PART_NAME2(name, part)

#undef MICROPY_WRAP_MP_EXECUTE_BYTECODE
#define MICROPY_WRAP_MP_EXECUTE_BYTECODE(f) VM_PART_NAME(f, VM_PART_NUM)

#if VM_PART == 0
#define VM_PART_NUM 0
#elif VM_PART == 1
#define VM_PART_NUM 1
#else
#define VM_PART_NUM 2
#endif

// Leave out the opcodes of other parts, by giving them values that a byte can't have.
#undef MICROPY_VM_OPCODE_CASE
#define MICROPY_VM_OPCODE_CASE(op) (VM_PART_OF(op) == VM_PART ? (op) : 0x1000 + (op))
#pragma GCC diagnostic ignored "-Wswitch-outside-range"

#undef MICROPY_VM_HOOK_UNHANDLED_OPCODE
#define MICROPY_VM_HOOK_UNHANDLED_OPCODE \
    if (VM_PART != 0 || (ip[-1] < MP_BC_LOAD_CONST_SMALL_INT_MULTI && vm_part_table[ip[-1]] != 0)) { \
        code_state->ip = ip - 1; \
        code_state->sp = sp; \
        code_state->exc_sp_idx = MP_CODE_STATE_EXC_SP_IDX_FROM_PTR(exc_stack, exc_sp); \
        nlr_pop(); \
        return VM_RETURN_CHANGE_PART; \
    }

#if VM_PART != 1
#undef MICROPY_VM_HOOK_EXCEPTION
#define MICROPY_VM_HOOK_EXCEPTION \
    code_state->exc_sp_idx = MP_CODE_STATE_EXC_SP_IDX_FROM_PTR(exc_stack, exc_sp); \
    vm_part_exc = nlr.ret_val; \
    return VM_RETURN_RAISE;
#endif

#include "py/vm.c"
