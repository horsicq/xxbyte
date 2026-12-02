/* Copyright (c) 2026 hors<horsicq@gmail.com>
 * SPDX-License-Identifier: MIT */

#include "xxbyte_python_tables.h"

#if XXBYTE_USE_PYTHON

#define PY(minor) XXBYTE_PYTHON_MODE(3, minor)
#define EFFECT(name, change, depth) case XXBYTE_PYTHON_ID_##name: net = (change); minimum = (depth); break

xxbyte_status xxbyte_python_stack_effect(uint32_t mode, const xxbyte_instruction *instruction, int jump, xxbyte_python_stack_info *info)
{
    const python_version *version;
    const python_op *op;
    uint64_t arg = 0;
    uint64_t minimum = 0;
    int64_t net = 0;
    uint32_t width = 0;
    xxbyte_python_permutation permutation = XXBYTE_PYTHON_PERM_NONE;

    if (info == NULL) {
        return XXBYTE_STATUS_INVALID_ARGUMENT;
    }
    memset(info, 0, sizeof(*info));
    if (mode != XXBYTE_PYTHON_MODE(2, 7) && (mode < PY(6) || mode > PY(14))) {
        return XXBYTE_STATUS_UNSUPPORTED_MODE;
    }
    if (instruction == NULL || instruction->family != XXBYTE_FAMILY_PYTHON || instruction->mode != mode || (jump != 0 && jump != 1)) {
        return XXBYTE_STATUS_INVALID_ARGUMENT;
    }
    version = &xxbyte_python_versions[mode == XXBYTE_PYTHON_MODE(2, 7) ? 7u : 8u + XXBYTE_PYTHON_MODE_MINOR(mode)];
    op = &version->ops[instruction->opcode & 255u];
    if (instruction->id == 0 || instruction->id != op->id ||
        instruction->operand_count != (op->kind == PY_NONE ? 0u : op->kind == PY_PAIR ? 2u : 1u)) {
        return XXBYTE_STATUS_INVALID_INSTRUCTION;
    }
    if (instruction->operand_count != 0) {
        arg = instruction->operands[0].extra;
        if (arg > INT32_MAX && instruction->id != XXBYTE_PYTHON_ID_LOAD_SMALL_INT) {
            return XXBYTE_STATUS_INVALID_INSTRUCTION;
        }
    }
    if (mode == XXBYTE_PYTHON_MODE(2, 7)) {
        int handled = xxbyte_python_py27_effect(instruction, jump, info);
        if (handled) return handled > 0 ? XXBYTE_STATUS_OK : handled == -1 ? XXBYTE_STATUS_UNSUPPORTED_FORMAT : XXBYTE_STATUS_INVALID_INSTRUCTION;
    }
    /* The release's opcode table decides availability. These formulas state
     * base-opcode semantics, with version changes explicit. No default net
     * effect and no mapping of runtime specialisations to plausible effects. */
    switch (instruction->id) {
        EFFECT(POP_TOP, -1, 1);
        EFFECT(NOP, 0, 0);
        EFFECT(CACHE, 0, 0);
        EFFECT(EXTENDED_ARG, 0, 0);
        EFFECT(RESUME, 0, 0);
        EFFECT(NOT_TAKEN, 0, 0);
        EFFECT(SETUP_ANNOTATIONS, 0, 0);
        EFFECT(POP_BLOCK, 0, 0);
        EFFECT(SETUP_LOOP, 0, 0);
        EFFECT(BREAK_LOOP, 0, 0);
        EFFECT(CONTINUE_LOOP, 0, 0);
        EFFECT(MAKE_CELL, 0, 0);
        EFFECT(COPY_FREE_VARS, 0, 0);
        EFFECT(KW_NAMES, 0, 0);
        EFFECT(RETURN_CONST, 0, 0);
        EFFECT(DELETE_NAME, 0, 0);
        EFFECT(DELETE_GLOBAL, 0, 0);
        EFFECT(DELETE_FAST, 0, 0);
        EFFECT(DELETE_DEREF, 0, 0);
        EFFECT(JUMP_FORWARD, 0, 0);
        EFFECT(JUMP_ABSOLUTE, 0, 0);
        EFFECT(JUMP_BACKWARD, 0, 0);
        EFFECT(JUMP_BACKWARD_NO_INTERRUPT, 0, 0);
        EFFECT(UNARY_POSITIVE, 0, 1);
        EFFECT(UNARY_NEGATIVE, 0, 1);
        EFFECT(UNARY_NOT, 0, 1);
        EFFECT(UNARY_INVERT, 0, 1);
        EFFECT(TO_BOOL, 0, 1);
        EFFECT(CONVERT_VALUE, 0, 1);
        EFFECT(FORMAT_SIMPLE, 0, 1);
        EFFECT(GET_ITER, 0, 1);
        EFFECT(GET_AITER, 0, 1);
        EFFECT(GET_YIELD_FROM_ITER, 0, 1);
        EFFECT(GET_AWAITABLE, 0, 1);
        EFFECT(LIST_TO_TUPLE, 0, 1);
        EFFECT(ASYNC_GEN_WRAP, 0, 1);
        EFFECT(YIELD_VALUE, 0, 1);
        EFFECT(CALL_INTRINSIC_1, 0, 1);
        EFFECT(CALL_INTRINSIC_2, -1, 2);
        EFFECT(LOAD_FROM_DICT_OR_GLOBALS, 0, 1);
        EFFECT(LOAD_FROM_DICT_OR_DEREF, 0, 1);
        EFFECT(BINARY_POWER, -1, 2);
        EFFECT(BINARY_MULTIPLY, -1, 2);
        EFFECT(BINARY_MATRIX_MULTIPLY, -1, 2);
        EFFECT(BINARY_MODULO, -1, 2);
        EFFECT(BINARY_ADD, -1, 2);
        EFFECT(BINARY_SUBTRACT, -1, 2);
        EFFECT(BINARY_SUBSCR, -1, 2);
        EFFECT(BINARY_FLOOR_DIVIDE, -1, 2);
        EFFECT(BINARY_TRUE_DIVIDE, -1, 2);
        EFFECT(BINARY_LSHIFT, -1, 2);
        EFFECT(BINARY_RSHIFT, -1, 2);
        EFFECT(BINARY_AND, -1, 2);
        EFFECT(BINARY_XOR, -1, 2);
        EFFECT(BINARY_OR, -1, 2);
        EFFECT(INPLACE_POWER, -1, 2);
        EFFECT(INPLACE_MULTIPLY, -1, 2);
        EFFECT(INPLACE_MATRIX_MULTIPLY, -1, 2);
        EFFECT(INPLACE_MODULO, -1, 2);
        EFFECT(INPLACE_ADD, -1, 2);
        EFFECT(INPLACE_SUBTRACT, -1, 2);
        EFFECT(INPLACE_FLOOR_DIVIDE, -1, 2);
        EFFECT(INPLACE_TRUE_DIVIDE, -1, 2);
        EFFECT(INPLACE_LSHIFT, -1, 2);
        EFFECT(INPLACE_RSHIFT, -1, 2);
        EFFECT(INPLACE_AND, -1, 2);
        EFFECT(INPLACE_XOR, -1, 2);
        EFFECT(INPLACE_OR, -1, 2);
        EFFECT(BINARY_OP, -1, 2);
        EFFECT(COMPARE_OP, -1, 2);
        EFFECT(IS_OP, -1, 2);
        EFFECT(CONTAINS_OP, -1, 2);
        EFFECT(IMPORT_NAME, -1, 2);
        EFFECT(YIELD_FROM, -1, 2);
        EFFECT(FORMAT_WITH_SPEC, -1, 2);
        EFFECT(PREP_RERAISE_STAR, -1, 2);
        EFFECT(SET_FUNCTION_ATTRIBUTE, -1, 2);
        EFFECT(STORE_SUBSCR, -3, 3);
        EFFECT(DELETE_SUBSCR, -2, 2);
        EFFECT(STORE_SLICE, -4, 4);
        EFFECT(BINARY_SLICE, -2, 3);
        EFFECT(STORE_ATTR, -2, 2);
        EFFECT(DELETE_ATTR, -1, 1);
        EFFECT(STORE_NAME, -1, 1);
        EFFECT(STORE_GLOBAL, -1, 1);
        EFFECT(STORE_FAST, -1, 1);
        EFFECT(STORE_DEREF, -1, 1);
        EFFECT(STORE_ANNOTATION, -1, 1);
        EFFECT(RETURN_VALUE, mode >= PY(14) ? 0 : -1, 1);
        EFFECT(PRINT_EXPR, -1, 1);
        EFFECT(IMPORT_STAR, -1, 1);
        EFFECT(GEN_START, -1, 1);
        EFFECT(INTERPRETER_EXIT, -1, 1);
        EFFECT(EXIT_INIT_CHECK, -1, 1);
        EFFECT(POP_ITER, -1, 1);
        EFFECT(STORE_FAST_STORE_FAST, -2, 2);
        EFFECT(STORE_FAST_LOAD_FAST, 0, 1);
        EFFECT(LOAD_CONST, 1, 0);
        EFFECT(LOAD_NAME, 1, 0);
        EFFECT(LOAD_FAST, 1, 0);
        EFFECT(LOAD_FAST_CHECK, 1, 0);
        EFFECT(LOAD_FAST_AND_CLEAR, 1, 0);
        EFFECT(LOAD_FAST_BORROW, 1, 0);
        EFFECT(LOAD_SMALL_INT, 1, 0);
        EFFECT(LOAD_COMMON_CONSTANT, 1, 0);
        EFFECT(LOAD_DEREF, 1, 0);
        EFFECT(LOAD_CLOSURE, 1, 0);
        EFFECT(LOAD_CLASSDEREF, 1, 0);
        EFFECT(LOAD_LOCALS, 1, 0);
        EFFECT(LOAD_BUILD_CLASS, 1, 0);
        EFFECT(LOAD_ASSERTION_ERROR, 1, 0);
        EFFECT(PUSH_NULL, 1, 0);
        EFFECT(LOAD_FAST_LOAD_FAST, 2, 0);
        EFFECT(LOAD_FAST_BORROW_LOAD_FAST_BORROW, 2, 0);
        EFFECT(LOAD_METHOD, 1, 1);
        EFFECT(LOAD_SPECIAL, 1, 1);
        EFFECT(IMPORT_FROM, 1, 1);
        EFFECT(GET_LEN, 1, 1);
        EFFECT(MATCH_MAPPING, 1, 1);
        EFFECT(MATCH_SEQUENCE, 1, 1);
        EFFECT(GET_ANEXT, 1, 1);
        EFFECT(BEFORE_ASYNC_WITH, 1, 1);
        EFFECT(BEFORE_WITH, 1, 1);
        EFFECT(PUSH_EXC_INFO, 1, 1);
        EFFECT(CHECK_EXC_MATCH, 0, 2);
        EFFECT(CHECK_EG_MATCH, 0, 2);
        EFFECT(COPY_DICT_WITHOUT_KEYS, 0, 2);
        EFFECT(WITH_EXCEPT_START, 1, mode < PY(11) ? 7 : mode < PY(14) ? 4 : 5);
        EFFECT(POP_EXCEPT, mode < PY(11) ? -3 : -1, mode < PY(11) ? 3 : 1);
        EFFECT(RERAISE, mode < PY(11) ? -3 : -1, mode < PY(11) ? 3 : 1 + (arg != 0 ? arg : 0));
        EFFECT(END_ASYNC_FOR, mode < PY(11) ? -7 : -2, mode < PY(11) ? 7 : 2);
        EFFECT(END_FOR, mode == PY(12) ? -2 : -1, mode == PY(12) ? 2 : 1);
        EFFECT(END_SEND, -1, 2);
        EFFECT(CLEANUP_THROW, -1, 3);
        EFFECT(RETURN_GENERATOR, mode >= PY(13) ? 1 : 0, 0);
        EFFECT(MATCH_KEYS, mode < PY(11) ? 2 : 1, 2);
        EFFECT(MATCH_CLASS, mode < PY(11) ? -1 : -2, 3);
        EFFECT(LOAD_GLOBAL, 1 + (mode >= PY(11) ? (int64_t)(arg & 1u) : 0), 0);
        EFFECT(LOAD_ATTR, mode >= PY(12) ? (int64_t)(arg & 1u) : 0, 1);
        EFFECT(LOAD_SUPER_ATTR, -2 + (int64_t)(arg & 1u), 3);
        EFFECT(FOR_ITER, mode >= PY(12) || !jump ? 1 : -1, 1);
        EFFECT(SEND, mode == PY(11) && jump ? -1 : 0, 2);
        EFFECT(JUMP_IF_FALSE_OR_POP, jump ? 0 : -1, 1);
        EFFECT(JUMP_IF_TRUE_OR_POP, jump ? 0 : -1, 1);
        EFFECT(POP_JUMP_IF_FALSE, -1, 1);
        EFFECT(POP_JUMP_IF_TRUE, -1, 1);
        EFFECT(POP_JUMP_IF_NONE, -1, 1);
        EFFECT(POP_JUMP_IF_NOT_NONE, -1, 1);
        EFFECT(POP_JUMP_FORWARD_IF_FALSE, -1, 1);
        EFFECT(POP_JUMP_FORWARD_IF_TRUE, -1, 1);
        EFFECT(POP_JUMP_FORWARD_IF_NONE, -1, 1);
        EFFECT(POP_JUMP_FORWARD_IF_NOT_NONE, -1, 1);
        EFFECT(POP_JUMP_BACKWARD_IF_FALSE, -1, 1);
        EFFECT(POP_JUMP_BACKWARD_IF_TRUE, -1, 1);
        EFFECT(POP_JUMP_BACKWARD_IF_NONE, -1, 1);
        EFFECT(POP_JUMP_BACKWARD_IF_NOT_NONE, -1, 1);
        EFFECT(JUMP_IF_NOT_EXC_MATCH, -2, 2);
        EFFECT(SETUP_EXCEPT, jump ? 6 : 0, 0);
        EFFECT(SETUP_FINALLY, jump ? 6 : 0, 0);
        EFFECT(SETUP_WITH, jump ? 6 : 1, 1);
        EFFECT(SETUP_ASYNC_WITH, jump ? 5 : 0, 2);
        EFFECT(WITH_CLEANUP_START, 1, 7);
        EFFECT(WITH_CLEANUP_FINISH, -1, 2);
        EFFECT(BEGIN_FINALLY, 6, 0);
        EFFECT(END_FINALLY, -6, 6);
        EFFECT(CALL_FINALLY, jump ? 1 : 0, 0);
        EFFECT(POP_FINALLY, -6, 6 + (arg != 0));
        EFFECT(UNPACK_SEQUENCE, (int64_t)arg - 1, 1);
        EFFECT(UNPACK_EX, (int64_t)(arg & 255u) + (int64_t)(arg >> 8), 1);
        EFFECT(BUILD_TUPLE, 1 - (int64_t)arg, arg);
        EFFECT(BUILD_LIST, 1 - (int64_t)arg, arg);
        EFFECT(BUILD_SET, 1 - (int64_t)arg, arg);
        EFFECT(BUILD_STRING, 1 - (int64_t)arg, arg);
        EFFECT(BUILD_MAP, 1 - (int64_t)arg * 2, arg * 2);
        EFFECT(BUILD_CONST_KEY_MAP, -(int64_t)arg, arg + 1);
        EFFECT(BUILD_LIST_UNPACK, 1 - (int64_t)arg, arg);
        EFFECT(BUILD_TUPLE_UNPACK, 1 - (int64_t)arg, arg);
        EFFECT(BUILD_SET_UNPACK, 1 - (int64_t)arg, arg);
        EFFECT(BUILD_MAP_UNPACK, 1 - (int64_t)arg, arg);
        EFFECT(BUILD_MAP_UNPACK_WITH_CALL, 1 - (int64_t)arg, arg);
        EFFECT(BUILD_TUPLE_UNPACK_WITH_CALL, 1 - (int64_t)arg, arg);
        EFFECT(BUILD_SLICE, mode >= PY(14) ? 1 - (int64_t)arg : arg == 3 ? -2 : -1, mode >= PY(14) ? arg : arg == 3 ? 3 : 2);
        EFFECT(FORMAT_VALUE, (arg & 4u) != 0 ? -1 : 0, (arg & 4u) != 0 ? 2 : 1);
        EFFECT(RAISE_VARARGS, -(int64_t)arg, arg);
        EFFECT(CALL_FUNCTION, -(int64_t)arg, arg + 1);
        EFFECT(CALL_FUNCTION_KW, -(int64_t)arg - 1, arg + 2);
        EFFECT(CALL_METHOD, -(int64_t)arg - 1, arg + 2);
        EFFECT(PRECALL, -(int64_t)arg, arg + 2);
        EFFECT(CALL, mode == PY(11) ? -1 : -(int64_t)arg - 1, mode == PY(11) ? 2 : arg + 2);
        EFFECT(CALL_KW, -(int64_t)arg - 2, arg + 3);
        EFFECT(CALL_FUNCTION_EX, mode < PY(11) ? -1 - (int64_t)(arg & 1u) : mode < PY(14) ? -2 - (int64_t)(arg & 1u) : -3,
               mode < PY(11) ? 2 + (arg & 1u) : mode < PY(14) ? 3 + (arg & 1u) : 4);
        EFFECT(LIST_APPEND, -1, arg + 1);
        EFFECT(SET_ADD, -1, arg + 1);
        EFFECT(MAP_ADD, -2, arg + 2);
        EFFECT(LIST_EXTEND, -1, arg + 1);
        EFFECT(SET_UPDATE, -1, arg + 1);
        EFFECT(DICT_UPDATE, -1, arg + 1);
        EFFECT(DICT_MERGE, -1, arg + 1);
        EFFECT(BUILD_TEMPLATE, -1, 2);
        EFFECT(BUILD_INTERPOLATION, (arg & 1u) != 0 ? -2 : -1, (arg & 1u) != 0 ? 3 : 2);
        case XXBYTE_PYTHON_ID_MAKE_FUNCTION: {
            uint64_t bits = mode >= PY(13) ? 0 : arg & 15u;
            unsigned count = 0;
            while (bits != 0) {
                count += (unsigned)(bits & 1u);
                bits >>= 1;
            }
            net = -(int64_t)count - (mode < PY(11));
            minimum = count + (mode < PY(11) ? 2u : 1u);
            break;
        }
        case XXBYTE_PYTHON_ID_COPY:
        case XXBYTE_PYTHON_ID_SWAP:
            if (arg == 0) {
                return XXBYTE_STATUS_INVALID_INSTRUCTION;
            }
            width = (uint32_t)arg;
            minimum = arg;
            net = instruction->id == XXBYTE_PYTHON_ID_COPY ? 1 : 0;
            permutation = instruction->id == XXBYTE_PYTHON_ID_COPY ? XXBYTE_PYTHON_PERM_COPY : XXBYTE_PYTHON_PERM_SWAP;
            break;
        case XXBYTE_PYTHON_ID_ROT_TWO:
        case XXBYTE_PYTHON_ID_ROT_THREE:
        case XXBYTE_PYTHON_ID_ROT_FOUR:
        case XXBYTE_PYTHON_ID_ROT_N:
            width = instruction->id == XXBYTE_PYTHON_ID_ROT_TWO ? 2u : instruction->id == XXBYTE_PYTHON_ID_ROT_THREE ? 3u :
                    instruction->id == XXBYTE_PYTHON_ID_ROT_FOUR ? 4u : (uint32_t)arg;
            if (width == 0) {
                return XXBYTE_STATUS_INVALID_INSTRUCTION;
            }
            minimum = width;
            permutation = XXBYTE_PYTHON_PERM_ROTATE;
            break;
        case XXBYTE_PYTHON_ID_DUP_TOP:
        case XXBYTE_PYTHON_ID_DUP_TOP_TWO:
            width = instruction->id == XXBYTE_PYTHON_ID_DUP_TOP ? 1u : 2u;
            minimum = width;
            net = width;
            permutation = XXBYTE_PYTHON_PERM_DUP;
            break;
        default: return XXBYTE_STATUS_UNSUPPORTED_FORMAT;
    }
    /* CPython's effect API uses a C int. Some old releases wrap on hostile
     * counts (BUILD_MAP INT_MAX reports +3). Refuse overflow instead. */
    if (net < INT32_MIN || net > INT32_MAX) {
        return XXBYTE_STATUS_INVALID_INSTRUCTION;
    }
    info->net = net;
    info->minimum_depth = minimum;
    info->permutation = permutation;
    info->width = width;
    return XXBYTE_STATUS_OK;
}

xxbyte_status xxbyte_python_stack_source(const xxbyte_python_stack_info *info, uint64_t slot, uint64_t *source)
{
    uint64_t width;
    if (info == NULL || source == NULL || info->width == 0) {
        return XXBYTE_STATUS_INVALID_ARGUMENT;
    }
    width = info->width;
    switch (info->permutation) {
        case XXBYTE_PYTHON_PERM_COPY: *source = slot == 0 ? width - 1 : slot - 1; break;
        case XXBYTE_PYTHON_PERM_SWAP: *source = slot == 0 ? width - 1 : slot == width - 1 ? 0 : slot; break;
        case XXBYTE_PYTHON_PERM_ROTATE: *source = slot >= width ? slot : slot == width - 1 ? 0 : slot + 1; break;
        case XXBYTE_PYTHON_PERM_DUP: *source = slot < width ? slot : slot - width; break;
        default: return XXBYTE_STATUS_INVALID_ARGUMENT;
    }
    return XXBYTE_STATUS_OK;
}

#undef EFFECT
#endif
