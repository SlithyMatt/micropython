// The VM's mp_execute_bytecode is about 18 KB when compiled for the Rocket88, which
// doesn't fit in an 8 KB code bank, and would take half of the main bank.  So py/vm.c
// is compiled three times, by vmpart0.c, vmpart1.c and vmpart2.c, and each part only
// handles the opcodes that are given to it here.  At any other opcode a part saves its
// state, as yield does, and returns to mp_execute_bytecode in vm.c in this directory,
// which calls the part that handles it.
//
// - Part 0 has the most common opcodes, so that most loops don't change parts.
// - Part 1 has the exception handler, the opcodes for exceptions and generators, and
//   some that aren't related, as it has room.
//   Other parts return exceptions to be raised again in this one.  MP_BC_YIELD_FROM
//   must be here, because vm.c doesn't raise an exception that's injected at it.
// - Part 2 has the rest.

#ifndef MICROPY_INCLUDED_MISTEROCKET_VMPART_H
#define MICROPY_INCLUDED_MISTEROCKET_VMPART_H

#include "py/bc.h"
#include "py/bc0.h"

#define VM_PART1_OPCODES(X) \
    X(MP_BC_UNWIND_JUMP) \
    X(MP_BC_SETUP_EXCEPT) \
    X(MP_BC_SETUP_FINALLY) \
    X(MP_BC_POP_EXCEPT_JUMP) \
    X(MP_BC_END_FINALLY) \
    X(MP_BC_RAISE_LAST) \
    X(MP_BC_RAISE_OBJ) \
    X(MP_BC_RAISE_FROM) \
    X(MP_BC_YIELD_VALUE) \
    X(MP_BC_YIELD_FROM) \
    X(MP_BC_LOAD_FAST_N) \
    X(MP_BC_STORE_FAST_N) \
    X(MP_BC_BUILD_TUPLE) \
    X(MP_BC_BUILD_LIST) \
    X(MP_BC_DUP_TOP_TWO) \
    X(MP_BC_ROT_THREE) \

#define VM_PART2_OPCODES(X) \
    X(MP_BC_LOAD_DEREF) \
    X(MP_BC_LOAD_SUPER_METHOD) \
    X(MP_BC_LOAD_BUILD_CLASS) \
    X(MP_BC_STORE_DEREF) \
    X(MP_BC_DELETE_FAST) \
    X(MP_BC_DELETE_DEREF) \
    X(MP_BC_DELETE_NAME) \
    X(MP_BC_DELETE_GLOBAL) \
    X(MP_BC_SETUP_WITH) \
    X(MP_BC_WITH_CLEANUP) \
    X(MP_BC_BUILD_MAP) \
    X(MP_BC_STORE_MAP) \
    X(MP_BC_BUILD_SET) \
    X(MP_BC_BUILD_SLICE) \
    X(MP_BC_STORE_COMP) \
    X(MP_BC_UNPACK_SEQUENCE) \
    X(MP_BC_UNPACK_EX) \
    X(MP_BC_MAKE_FUNCTION) \
    X(MP_BC_MAKE_FUNCTION_DEFARGS) \
    X(MP_BC_MAKE_CLOSURE) \
    X(MP_BC_MAKE_CLOSURE_DEFARGS) \
    X(MP_BC_CALL_FUNCTION_VAR_KW) \
    X(MP_BC_CALL_METHOD_VAR_KW) \
    X(MP_BC_IMPORT_NAME) \
    X(MP_BC_IMPORT_FROM) \
    X(MP_BC_IMPORT_STAR) \

// The part that handles an opcode below MP_BC_LOAD_CONST_SMALL_INT_MULTI, as a constant
// expression if the opcode is one.  Part 0 also has the opcodes from there on.
#define VM_BIT_LOW(op) | ((op) < 64 ? 1ULL << ((op) & 63) : 0)
#define VM_BIT_HIGH(op) | ((op) >= 64 ? 1ULL << ((op) & 63) : 0)
#define VM_IN(OPCODES, op) \
    (((((op) < 64 ? (0 OPCODES(VM_BIT_LOW)) : (0 OPCODES(VM_BIT_HIGH))) >> ((op) & 63)) & 1) != 0)
#define VM_PART_OF(op) (VM_IN(VM_PART1_OPCODES, op) ? 1 : VM_IN(VM_PART2_OPCODES, op) ? 2 : 0)

// What a part returns, as well as the values of mp_vm_return_kind_t.
#define VM_RETURN_CHANGE_PART ((mp_vm_return_kind_t)16)
#define VM_RETURN_RAISE ((mp_vm_return_kind_t)17)

// The exception, for VM_RETURN_RAISE.
extern void *vm_part_exc;

// The part that handles each opcode below MP_BC_LOAD_CONST_SMALL_INT_MULTI.
extern const uint8_t vm_part_table[MP_BC_LOAD_CONST_SMALL_INT_MULTI];

mp_vm_return_kind_t mp_execute_bytecode_part0(mp_code_state_t *code_state, volatile mp_obj_t inject_exc);
mp_vm_return_kind_t mp_execute_bytecode_part1(mp_code_state_t *code_state, volatile mp_obj_t inject_exc);
mp_vm_return_kind_t mp_execute_bytecode_part2(mp_code_state_t *code_state, volatile mp_obj_t inject_exc);

#endif // MICROPY_INCLUDED_MISTEROCKET_VMPART_H
