/* Copyright (c) 2026 hors<horsicq@gmail.com>
 * SPDX-License-Identifier: MIT */
#include "xxbyte_python_tables.h"
#if XXBYTE_USE_PYTHON

xxbyte_status xxbyte_python_py27_cleanup_effect(const xxbyte_instruction *ins, xxbyte_python_py27_cleanup_state state,
                                               int suppress, xxbyte_python_stack_info *info)
{
    if (!info) return XXBYTE_STATUS_INVALID_ARGUMENT;
    memset(info, 0, sizeof(*info));
    if (!ins || ins->family != XXBYTE_FAMILY_PYTHON || ins->mode != XXBYTE_PYTHON_MODE(2, 7)
        || state < XXBYTE_PYTHON_PY27_CLEANUP_NONE || state > XXBYTE_PYTHON_PY27_CLEANUP_EXCEPTION
        || (suppress != 0 && suppress != 1) || (suppress && state != XXBYTE_PYTHON_PY27_CLEANUP_EXCEPTION)) return XXBYTE_STATUS_INVALID_ARGUMENT;
    if (ins->id != xxbyte_python_versions[7].ops[ins->opcode & 255u].id || ins->operand_count) return XXBYTE_STATUS_INVALID_INSTRUCTION;
    if (ins->id == XXBYTE_PYTHON_ID_END_FINALLY) {
        if (suppress) return XXBYTE_STATUS_INVALID_ARGUMENT;
        info->minimum_depth = state == XXBYTE_PYTHON_PY27_CLEANUP_EXCEPTION ? 3 : state == XXBYTE_PYTHON_PY27_CLEANUP_WHY_VALUE ? 2 : 1;
        info->net = -(int64_t)info->minimum_depth;
    } else if (ins->id == XXBYTE_PYTHON_ID_WITH_CLEANUP) {
        info->minimum_depth = state == XXBYTE_PYTHON_PY27_CLEANUP_EXCEPTION ? 4 : state == XXBYTE_PYTHON_PY27_CLEANUP_WHY_VALUE ? 3 : 2;
        info->net = suppress ? -3 : -1;
    } else return XXBYTE_STATUS_INVALID_INSTRUCTION;
    return XXBYTE_STATUS_OK;
}

/* Return 1 when handled, 0 to use common base semantics, -1 for a
 * state-dependent cleanup opcode. Such effects must be interpreted with the
 * block-stack state, never as the 3.x six-slot exception protocol. */
int xxbyte_python_py27_effect(const xxbyte_instruction *ins, int jump, xxbyte_python_stack_info *info)
{
    uint64_t arg = ins->operand_count ? ins->operands[0].extra : 0;
    int64_t net = 0; uint64_t minimum = 0;
#define E(n, delta, need) case XXBYTE_PYTHON_ID_##n: net = (delta); minimum = (need); break
    switch (ins->id) {
        E(STOP_CODE, 0, 0);
        E(UNARY_CONVERT, 0, 1);
        E(BINARY_DIVIDE, -1, 2);
        E(INPLACE_DIVIDE, -1, 2);
        E(BUILD_MAP, 1, 0);
        E(STORE_MAP, -2, 3);
        E(SLICE_0, 0, 1); E(SLICE_1, -1, 2); E(SLICE_2, -1, 2); E(SLICE_3, -2, 3);
        E(STORE_SLICE_0, -2, 2); E(STORE_SLICE_1, -3, 3); E(STORE_SLICE_2, -3, 3); E(STORE_SLICE_3, -4, 4);
        E(DELETE_SLICE_0, -1, 1); E(DELETE_SLICE_1, -2, 2); E(DELETE_SLICE_2, -2, 2); E(DELETE_SLICE_3, -3, 3);
        E(PRINT_ITEM, -1, 1); E(PRINT_NEWLINE, 0, 0); E(PRINT_ITEM_TO, -2, 2); E(PRINT_NEWLINE_TO, -1, 1);
        E(EXEC_STMT, -3, 3); E(BUILD_CLASS, -2, 3);
        E(MAKE_FUNCTION, -(int64_t)arg, arg + 1);
        E(MAKE_CLOSURE, -(int64_t)arg - 1, arg + 2);
        E(SETUP_EXCEPT, jump ? 3 : 0, 0);
        E(SETUP_FINALLY, jump ? 3 : 0, 0);
        E(SETUP_WITH, jump ? 3 : 1, 1);
        case XXBYTE_PYTHON_ID_END_FINALLY:
        case XXBYTE_PYTHON_ID_WITH_CLEANUP: return -1;
        case XXBYTE_PYTHON_ID_DUP_TOPX:
            if (arg < 1 || arg > 5) return -2;
            info->net = (int64_t)arg; info->minimum_depth = arg;
            info->width = (uint32_t)arg; info->permutation = XXBYTE_PYTHON_PERM_DUP; return 1;
        case XXBYTE_PYTHON_ID_CALL_FUNCTION:
        case XXBYTE_PYTHON_ID_CALL_FUNCTION_VAR:
        case XXBYTE_PYTHON_ID_CALL_FUNCTION_KW:
        case XXBYTE_PYTHON_ID_CALL_FUNCTION_VAR_KW:
            if (arg > 65535) return -2;
            minimum = 1u + (arg & 255u) + 2u * ((arg >> 8) & 255u)
                + (ins->id == XXBYTE_PYTHON_ID_CALL_FUNCTION_VAR || ins->id == XXBYTE_PYTHON_ID_CALL_FUNCTION_KW ? 1u
                    : ins->id == XXBYTE_PYTHON_ID_CALL_FUNCTION_VAR_KW ? 2u : 0u);
            net = 1 - (int64_t)minimum; break;
        default: return 0;
    }
    info->net = net; info->minimum_depth = minimum; return 1;
#undef E
}
#endif
