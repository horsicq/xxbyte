/* Copyright (c) 2026 hors<horsicq@gmail.com>
 * SPDX-License-Identifier: MIT */

#include "xxbyte_python_tables.h"
#include "xxbyte_python_marshal.h"
#include <xxfclib/memory/xx_memory.h>

#if XXBYTE_USE_PYTHON

#define PY(minor) XXBYTE_PYTHON_MODE(3, minor)
#define FIELD(name) XXBYTE_PYTHON_CODE_##name
#define FAIL(reason, field, offset, message) return pyv_diag(diagnostic, XXBYTE_PYTHON_##reason, FIELD(field), offset, message)

static xxbyte_python_validation_status pyv_diag(xxbyte_python_validation_diagnostic *d, xxbyte_python_validation_status status,
                                               xxbyte_python_code_field field, uint32_t offset, const char *message)
{
    if (d != NULL) {
        d->status = status;
        d->field = field;
        d->offset = offset;
        d->message = message;
    }
    return status;
}

/* Big-endian 6-bit groups; marker bit is present only on the first byte of
 * the first field of an entry. Bound both the value and bytes consumed. */
static int pyv_varint(const uint8_t *data, size_t size, size_t *pos, uint32_t *value, int first)
{
    uint64_t v = 0;
    unsigned groups = 0;
    uint32_t b;
    do {
        if (*pos == size) {
            return 0;
        }
        b = data[(*pos)++];
        if (((b & 128u) != 0) != (first && groups == 0) || ++groups > 6u) {
            return -1;
        }
        v = (v << 6) | (b & 63u);
        if (v > UINT32_MAX) {
            return -1;
        }
    } while ((b & 64u) != 0);
    *value = (uint32_t)v;
    return 1;
}

static xxbyte_python_validation_status pyv_exceptions(const xxbyte_python_code_view *v, const uint8_t *boundaries,
                                                      xxbyte_python_validation_diagnostic *diagnostic)
{
    size_t pos = 0;
    while (pos < v->exception_table_size) {
        uint32_t fields[4];
        uint64_t start, end, target;
        size_t at = pos;
        unsigned i;
        for (i = 0; i < 4u; ++i) {
            int status = pyv_varint(v->exception_table, v->exception_table_size, &pos, &fields[i], i == 0);
            if (status == 0) {
                FAIL(TRUNCATED_EXCEPTION, EXCEPTION_TABLE, (uint32_t)at, "incomplete exception-table entry");
            }
            if (status < 0) {
                FAIL(INVALID_EXCEPTION_ENCODING, EXCEPTION_TABLE, (uint32_t)at, "invalid exception-table varint or entry marker");
            }
        }
        start = (uint64_t)fields[0] * 2u;
        end = start + (uint64_t)fields[1] * 2u;
        target = (uint64_t)fields[2] * 2u;
        if (start >= end || end > v->metadata.code_size || target >= v->metadata.code_size) {
            FAIL(INVALID_EXCEPTION_RANGE, EXCEPTION_TABLE, (uint32_t)at, "exception range or handler outside code");
        }
        if (boundaries[start / 2u] == 0 || boundaries[end / 2u] == 0 || boundaries[target / 2u] == 0) {
            FAIL(INVALID_EXCEPTION_BOUNDARY, EXCEPTION_TABLE, (uint32_t)at, "exception boundary inside an instruction or cache");
        }
        if ((fields[3] >> 1) + 1u + (fields[3] & 1u) > (uint32_t)v->metadata.stacksize) {
            FAIL(INVALID_EXCEPTION_DEPTH, EXCEPTION_TABLE, (uint32_t)at, "handler depth exceeds declared stack size");
        }
    }
    return XXBYTE_PYTHON_VALID;
}

static int pyv_runtime_id(uint32_t id)
{
    /* Named runtime-only families, plus reserved/executor opcodes. Other
     * specialised forms are refused by the base-effect whitelist. */
    const char *name = id < XXBYTE_PYTHON_ID_COUNT ? xxbyte_python_mnemonics[id].name : "";
    return strncmp(name, "INSTRUMENTED_", 13) == 0 || id == XXBYTE_PYTHON_ID_ENTER_EXECUTOR ||
           id == XXBYTE_PYTHON_ID_INTERPRETER_EXIT || id == XXBYTE_PYTHON_ID_RESERVED;
}

static int pyv_operand(const python_version *version, const xxbyte_instruction *insn)
{
    uint64_t arg = insn->operand_count != 0 ? insn->operands[0].extra : 0;
    uint32_t id = insn->id;
    const python_op *op = &version->ops[insn->opcode & 255u];
    uint64_t compare = version->mode >= PY(13) ? arg >> 5 : version->mode == PY(12) ? arg >> 4 : arg;
    if (arg > INT32_MAX && id != XXBYTE_PYTHON_ID_LOAD_SMALL_INT) {
        return 0;
    }
    if (op->kind == PY_COMPARE && compare >= version->cmp_op.count) {
        return 0;
    }
    if ((op->kind == PY_BINARY && arg >= version->nb_ops.count) ||
        (op->kind == PY_INTRINSIC1 && (arg == 0 || arg >= version->intrinsic1.count)) ||
        (op->kind == PY_INTRINSIC2 && (arg == 0 || arg >= version->intrinsic2.count)) ||
        (op->kind == PY_SPECIAL && arg >= version->special.count) ||
        (op->kind == PY_COMMON && arg >= version->common.count)) {
        return 0;
    }
    if ((id == XXBYTE_PYTHON_ID_RAISE_VARARGS && arg > (version->mode == XXBYTE_PYTHON_MODE(2, 7) ? 3u : 2u)) ||
        (id == XXBYTE_PYTHON_ID_BUILD_SLICE && arg != 2u && arg != 3u) ||
        (id == XXBYTE_PYTHON_ID_MAKE_FUNCTION && version->mode >= PY(6) && version->mode < PY(13) && (arg & ~15ull) != 0) ||
        (id == XXBYTE_PYTHON_ID_SET_FUNCTION_ATTRIBUTE && arg != 1u && arg != 2u && arg != 4u && arg != 8u &&
         !(version->mode == PY(14) && arg == 16u)) ||
        (id == XXBYTE_PYTHON_ID_CALL_FUNCTION_EX && version->mode < PY(14) && arg > 1u) ||
        (id == XXBYTE_PYTHON_ID_FORMAT_VALUE && arg > 7u) ||
        (id == XXBYTE_PYTHON_ID_CONVERT_VALUE && (arg == 0 || arg > 3u)) ||
        (id == XXBYTE_PYTHON_ID_UNPACK_EX && arg > 65535u) ||
        ((id == XXBYTE_PYTHON_ID_IS_OP || id == XXBYTE_PYTHON_ID_CONTAINS_OP) && arg > 1u) ||
        ((id == XXBYTE_PYTHON_ID_LIST_APPEND || id == XXBYTE_PYTHON_ID_SET_ADD || id == XXBYTE_PYTHON_ID_MAP_ADD ||
          id == XXBYTE_PYTHON_ID_LIST_EXTEND || id == XXBYTE_PYTHON_ID_SET_UPDATE || id == XXBYTE_PYTHON_ID_DICT_UPDATE ||
          id == XXBYTE_PYTHON_ID_DICT_MERGE) && arg == 0)) {
        return 0;
    }
    return 1;
}

static xxbyte_python_validation_status pyv_code(const xxbyte_python_file *file, const xxbyte_python_code_view *v,
                                                const xxbyte_python_validation_limits *limits, xxbyte_python_validation_diagnostic *diagnostic)
{
    const xxbyte_python_code_object *m = &v->metadata;
    const int py27 = v->mode == XXBYTE_PYTHON_MODE(2, 7);
    const uint32_t stride = py27 ? 1u : 2u;
    const xxbyte_python_object_kind name_kind = py27 ? XXBYTE_PYTHON_OBJECT_BYTES : XXBYTE_PYTHON_OBJECT_STR;
    const python_version *version;
    xxbyte_python_validation_limits defaults = {16u * 1024u * 1024u, 1024u * 1024u, 1024u * 1024u, 8u * 1024u * 1024u};
    xxbyte_python_object_desc desc[XXBYTE_PYTHON_CODE_FIELD_COUNT];
    xxbyte_python_code_field locals = v->mode >= PY(11) ? FIELD(LOCALSPLUS_NAMES) : FIELD(VARNAMES);
    uint8_t *boundaries;
    uint32_t offset = 0;
    uint32_t instructions = 0;
    unsigned field;
    uint64_t parameter_count;
    size_t position_count;
    xxbyte_python_validation_status result;

    if (v->mode != XXBYTE_PYTHON_MODE(2, 7) && (v->mode < PY(6) || v->mode > PY(14))) {
        FAIL(INVALID_VERSION, BYTES, 0, "strict validation supports CPython 2.7 and 3.6 through 3.14 release layouts");
    }
    version = &xxbyte_python_versions[v->mode == XXBYTE_PYTHON_MODE(2, 7) ? 7u : 8u + XXBYTE_PYTHON_MODE_MINOR(v->mode)];
    if (limits == NULL) {
        limits = &defaults;
    }
    if (limits->max_code_bytes == 0 || limits->max_table_items == 0 || limits->max_stack == 0 || limits->max_instructions == 0) {
        FAIL(INVALID_ARGUMENT, BYTES, 0, "validation limits must be nonzero");
    }
    if (m->code_size > limits->max_code_bytes || m->stacksize > (int64_t)limits->max_stack ||
        v->line_table_size > limits->max_code_bytes || v->exception_table_size > limits->max_code_bytes) {
        FAIL(LIMIT, BYTES, 0, "code, stack or metadata exceeds validation limit");
    }
    memset(desc, 0, sizeof(desc));
    for (field = 0; field < XXBYTE_PYTHON_CODE_FIELD_COUNT; ++field) {
        int absent = (v->mode >= PY(11) && (field == FIELD(VARNAMES) || field == FIELD(FREEVARS) || field == FIELD(CELLVARS))) ||
                     (v->mode < PY(11) && (field == FIELD(LOCALSPLUS_NAMES) || field == FIELD(LOCALSPLUS_KINDS) ||
                                          field == FIELD(QUALNAME) || field == FIELD(EXCEPTION_TABLE)));
        xxbyte_python_object_kind expected;
        if (absent) {
            if (v->members[field] != 0) {
                return pyv_diag(diagnostic, XXBYTE_PYTHON_INVALID_VERSION, (xxbyte_python_code_field)field, 0, "field not in release layout");
            }
            continue;
        }
        expected = field == FIELD(BYTES) || field == FIELD(LINE_TABLE) || field == FIELD(EXCEPTION_TABLE) || field == FIELD(LOCALSPLUS_KINDS) ?
            XXBYTE_PYTHON_OBJECT_BYTES : field == FIELD(FILENAME) || field == FIELD(NAME) || field == FIELD(QUALNAME) ?
            name_kind : XXBYTE_PYTHON_OBJECT_TUPLE;
        if (xxbyte_python_object_info(file, v->members[field], &desc[field]) != XXBYTE_STATUS_OK || desc[field].kind != expected) {
            return pyv_diag(diagnostic, XXBYTE_PYTHON_INVALID_FIELD_TYPE, (xxbyte_python_code_field)field, 0, "code member has wrong marshal type");
        }
        if (expected == XXBYTE_PYTHON_OBJECT_TUPLE) {
            uint32_t i;
            if (desc[field].count > limits->max_table_items) {
                return pyv_diag(diagnostic, XXBYTE_PYTHON_LIMIT, (xxbyte_python_code_field)field, 0, "code table exceeds item limit");
            }
            if (field == FIELD(CONSTS)) {
                continue;
            }
            for (i = 0; i < desc[field].count; ++i) {
                xxbyte_python_object child;
                xxbyte_python_object_desc name;
                if (xxbyte_python_object_child(file, v->members[field], i, &child) != XXBYTE_STATUS_OK ||
                    xxbyte_python_object_info(file, child, &name) != XXBYTE_STATUS_OK || name.kind != name_kind) {
                    return pyv_diag(diagnostic, XXBYTE_PYTHON_INVALID_NAME_TYPE, (xxbyte_python_code_field)field, i, "name table element is not a string");
                }
            }
        }
    }
    if (m->argcount < 0 || m->kwonlyargcount < 0 || m->posonlyargcount < 0 || m->stacksize < 0 || m->nlocals < 0 ||
        m->first_line < 0 || m->posonlyargcount > m->argcount) {
        FAIL(INVALID_COUNTS, VARNAMES, 0, "negative count or positional-only count exceeds arguments");
    }
    parameter_count = (uint64_t)m->argcount + (uint64_t)m->kwonlyargcount + ((m->flags & 4u) != 0) + ((m->flags & 8u) != 0);
    /* All public co_flags bits of these releases, including __future__ flags.
     * Reject mutually exclusive generator/coroutine layouts. */
    if ((m->flags & ~(py27 ? 0x3e07fu : v->mode == PY(14) ? 0xffe0fffu : 0x1fe03ffu)) != 0 ||
        ((m->flags & 0x20u) != 0 && (m->flags & (0x80u | 0x200u)) != 0) ||
        ((m->flags & 0x80u) != 0 && (m->flags & 0x200u) != 0)) {
        FAIL(INVALID_FLAGS, BYTES, 0, "unknown or conflicting code flags");
    }
    if (v->mode >= PY(11)) {
        const uint8_t *kinds;
        uint32_t i;
        int phase = 0;
        if (desc[FIELD(LOCALSPLUS_KINDS)].count != desc[locals].count ||
            xxbyte_python_string_bytes(file, v->members[FIELD(LOCALSPLUS_KINDS)], 0, desc[locals].count, &kinds) != XXBYTE_STATUS_OK) {
            FAIL(INVALID_LOCALSPLUS, LOCALSPLUS_KINDS, 0, "localsplus names and kinds lengths differ");
        }
        for (i = 0; i < desc[locals].count; ++i) {
            uint32_t kind = kinds[i];
            uint32_t scope = kind & 0xe0u;
            if ((kind & ~(v->mode >= PY(14) ? 0xfeu : v->mode >= PY(12) ? 0xf0u : 0xe0u)) != 0 ||
                (scope != 0x20u && scope != 0x40u && scope != 0x60u && scope != 0x80u) ||
                ((kind & 0x10u) != 0 && (kind & 0x20u) == 0) ||
                (phase > 0 && (kind & 0x20u) != 0) || (phase == 2 && scope != 0x80u)) {
                FAIL(INVALID_LOCALSPLUS, LOCALSPLUS_KINDS, i, "invalid localsplus kind bits or slot order");
            }
            if (v->mode >= PY(14)) {
                uint32_t expected = i < (uint32_t)m->posonlyargcount ? 2u :
                    i < (uint32_t)m->argcount ? 6u :
                    i < (uint32_t)m->argcount + (uint32_t)m->kwonlyargcount ? 4u :
                    (m->flags & 4u) && i == (uint32_t)m->argcount + (uint32_t)m->kwonlyargcount ? 10u :
                    (m->flags & 8u) && i == parameter_count - 1u ? 12u : 0u;
                if ((kind & 14u) != expected || (expected && !(kind & 32u))) {
                    FAIL(INVALID_LOCALSPLUS, LOCALSPLUS_KINDS, i, "argument kind bits disagree with parameter layout");
                }
            }
            if (scope == 0x80u) {
                phase = 2;
            } else if ((kind & 0x20u) == 0) {
                phase = 1;
            }
        }
    }
    if (parameter_count > m->local_count || (v->mode < PY(11) && m->nlocals != (int64_t)desc[locals].count)) {
        FAIL(INVALID_COUNTS, VARNAMES, 0, "argument/local counts disagree with variable table");
    }
    if (m->code_size == 0 || (!py27 && (m->code_size & 1u) != 0)) {
        FAIL(INVALID_CODE_SIZE, BYTES, 0, "wordcode must be nonempty and even sized");
    }
    boundaries = (uint8_t *)xx_mem_calloc((size_t)m->code_size / stride + 1u, 1);
    if (boundaries == NULL) {
        FAIL(NO_MEMORY, BYTES, 0, "cannot allocate instruction boundary map");
    }
    result = XXBYTE_PYTHON_VALID;
    while (offset < m->code_size) {
        xxbyte_instruction insn;
        xxbyte_python_stack_info effect;
        uint32_t i;
        if (++instructions > limits->max_instructions) {
            result = pyv_diag(diagnostic, XXBYTE_PYTHON_LIMIT, FIELD(BYTES), offset, "instruction limit exceeded");
            break;
        }
        if (xxbyte_decode(XXBYTE_FAMILY_PYTHON, v->mode, v->code + offset, m->code_size - offset, offset, &insn) != XXBYTE_STATUS_OK) {
            result = pyv_diag(diagnostic, XXBYTE_PYTHON_INVALID_OPCODE, FIELD(BYTES), offset, "undefined opcode, truncated instruction or prefix overflow");
            break;
        }
        int dynamic27 = py27 && (insn.id == XXBYTE_PYTHON_ID_END_FINALLY || insn.id == XXBYTE_PYTHON_ID_WITH_CLEANUP);
        if (pyv_runtime_id(insn.id) || (!dynamic27 && xxbyte_python_stack_effect(v->mode, &insn, 0, &effect) == XXBYTE_STATUS_UNSUPPORTED_FORMAT)) {
            result = pyv_diag(diagnostic, XXBYTE_PYTHON_RUNTIME_OPCODE, FIELD(BYTES), offset, "runtime specialised, instrumented, executor or reserved opcode");
            break;
        }
        if (!pyv_operand(version, &insn) || (!dynamic27 && xxbyte_python_stack_effect(v->mode, &insn, 0, &effect) != XXBYTE_STATUS_OK)) {
            result = pyv_diag(diagnostic, XXBYTE_PYTHON_INVALID_OPERAND, FIELD(BYTES), offset, "invalid opcode operand");
            break;
        }
        if (insn.id == XXBYTE_PYTHON_ID_CACHE) {
            result = pyv_diag(diagnostic, XXBYTE_PYTHON_INVALID_CACHE, FIELD(BYTES), offset, "CACHE outside instruction cache region");
            break;
        }
        if (py27 && insn.size > 1u && !insn.operand_count) {
            result = pyv_diag(diagnostic, XXBYTE_PYTHON_INVALID_OPERAND, FIELD(BYTES), offset, "EXTENDED_ARG before a non-argument opcode");
            break;
        }
        for (i = 0; i + (py27 ? 3u : 2u) < insn.size - insn.table_count * 2u; i += py27 ? 3u : 2u) {
            if (version->ops[insn.code[i]].id != XXBYTE_PYTHON_ID_EXTENDED_ARG) {
                result = pyv_diag(diagnostic, XXBYTE_PYTHON_RUNTIME_OPCODE, FIELD(BYTES), offset + i, "runtime-specialised EXTENDED_ARG prefix");
                break;
            }
            if (i >= (py27 ? 9u : 6u)) {
                result = pyv_diag(diagnostic, XXBYTE_PYTHON_INVALID_OPERAND, FIELD(BYTES), offset + i, "more than three EXTENDED_ARG prefixes");
                break;
            }
        }
        if (result != XXBYTE_PYTHON_VALID) {
            break;
        }
        for (i = insn.table_offset; insn.table_count != 0 && i < insn.size; ++i) {
            if (insn.code[i] != 0) {
                result = pyv_diag(diagnostic, XXBYTE_PYTHON_INVALID_CACHE, FIELD(BYTES), offset + i, "nonzero cache payload in stored bytecode");
                break;
            }
        }
        if (result != XXBYTE_PYTHON_VALID) {
            break;
        }
        for (i = 0; i < insn.operand_count; ++i) {
            const xxbyte_operand *operand = &insn.operands[i];
            uint64_t count = 0;
            xxbyte_python_validation_status failure;
            if (operand->type != XXBYTE_OPERAND_INDEX) {
                continue;
            }
            if (operand->kind == XXBYTE_INDEX_CONSTANT) {
                count = m->const_count;
                failure = XXBYTE_PYTHON_INVALID_CONST_INDEX;
            } else if (operand->kind == XXBYTE_INDEX_NAME) {
                count = m->name_count;
                failure = XXBYTE_PYTHON_INVALID_NAME_INDEX;
            } else if (operand->kind == XXBYTE_INDEX_LOCAL) {
                count = v->mode >= PY(11) ? m->fast_count : m->local_count;
                failure = XXBYTE_PYTHON_INVALID_LOCAL_INDEX;
            } else {
                count = v->mode >= PY(11) ? m->fast_count : (uint64_t)m->cell_count + m->free_count;
                failure = XXBYTE_PYTHON_INVALID_FREE_INDEX;
            }
            if (operand->value < 0 || (uint64_t)operand->value >= count) {
                result = pyv_diag(diagnostic, failure, FIELD(BYTES), offset, "operand index outside its code table");
                break;
            }
            if (v->mode >= PY(11) && (operand->kind == XXBYTE_INDEX_LOCAL || operand->kind == XXBYTE_INDEX_FREE)) {
                const uint8_t *kind;
                int deref = operand->kind == XXBYTE_INDEX_FREE || insn.id == XXBYTE_PYTHON_ID_LOAD_DEREF;
                int cell = insn.id == XXBYTE_PYTHON_ID_MAKE_CELL || insn.id == XXBYTE_PYTHON_ID_LOAD_CLOSURE;
                int shadow_cell = insn.id == XXBYTE_PYTHON_ID_MAKE_CELL && v->mode >= PY(12);
                int closure_load = v->mode >= PY(13) && (insn.id == XXBYTE_PYTHON_ID_LOAD_FAST || insn.id == XXBYTE_PYTHON_ID_LOAD_FAST_BORROW);
                xxbyte_python_string_bytes(file, v->members[FIELD(LOCALSPLUS_KINDS)], (size_t)operand->value, 1, &kind);
                if ((kind[0] & (cell ? 0x40u | (insn.id == XXBYTE_PYTHON_ID_LOAD_CLOSURE || shadow_cell ? 0x80u : 0u) : deref ? 0xc0u : closure_load ? 0xe0u : 0x20u)) == 0) {
                    result = pyv_diag(diagnostic, cell || deref ? XXBYTE_PYTHON_INVALID_FREE_INDEX : XXBYTE_PYTHON_INVALID_LOCAL_INDEX,
                                      FIELD(BYTES), offset, "operand references a slot of the wrong localsplus kind");
                    break;
                }
            }
        }
        if (result != XXBYTE_PYTHON_VALID) {
            break;
        }
        if (insn.id == XXBYTE_PYTHON_ID_COPY_FREE_VARS && insn.operands[0].extra != m->free_count) {
            result = pyv_diag(diagnostic, XXBYTE_PYTHON_INVALID_FREE_INDEX, FIELD(BYTES), offset, "COPY_FREE_VARS count disagrees with free slots");
            break;
        }
        boundaries[offset / stride] = 1;
        offset += insn.size;
    }
    boundaries[m->code_size / stride] = 1;
    /* Second linear pass avoids quadratic boundary searches and validates
     * backward targets, prefix interiors and cache interiors identically. */
    offset = 0;
    while (result == XXBYTE_PYTHON_VALID && offset < m->code_size) {
        xxbyte_instruction insn;
        uint32_t i;
        xxbyte_decode(XXBYTE_FAMILY_PYTHON, v->mode, v->code + offset, m->code_size - offset, offset, &insn);
        for (i = 0; i < insn.operand_count; ++i) {
            if (insn.operands[i].type == XXBYTE_OPERAND_BRANCH) {
                int64_t target = insn.operands[i].value;
                if (target < 0 || (uint64_t)target >= m->code_size || (!py27 && (target & 1) != 0) || boundaries[target / stride] == 0) {
                    result = pyv_diag(diagnostic, XXBYTE_PYTHON_INVALID_JUMP, FIELD(BYTES), offset, "jump target is not an instruction boundary within code");
                    break;
                }
            }
        }
        offset += insn.size;
    }
    if (result == XXBYTE_PYTHON_VALID) {
        result = pyv_exceptions(v, boundaries, diagnostic);
    }
    xx_mem_free(boundaries);
    if (result == XXBYTE_PYTHON_VALID && xxbyte_python_view_positions(v, NULL, 0, &position_count) != XXBYTE_STATUS_OK) {
        FAIL(INVALID_POSITIONS, LINE_TABLE, 0, "invalid or incomplete line/position table");
    }
    return result;
}

xxbyte_python_validation_status xxbyte_python_validate_object_code(const xxbyte_python_file *file, xxbyte_python_object object,
    const xxbyte_python_validation_limits *limits, xxbyte_python_validation_diagnostic *diagnostic)
{
    xxbyte_python_code_view view;
    pyv_diag(diagnostic, XXBYTE_PYTHON_VALID, FIELD(BYTES), 0, "valid");
    if (xxbyte_python_object_code_view(file, object, &view) != XXBYTE_STATUS_OK) {
        FAIL(INVALID_ARGUMENT, BYTES, 0, "invalid code object handle");
    }
    return pyv_code(file, &view, limits, diagnostic);
}

xxbyte_python_validation_status xxbyte_python_validate_code(const xxbyte_python_file *file, size_t index,
    const xxbyte_python_validation_limits *limits, xxbyte_python_validation_diagnostic *diagnostic)
{
    xxbyte_python_code_view view;
    pyv_diag(diagnostic, XXBYTE_PYTHON_VALID, FIELD(BYTES), 0, "valid");
    if (xxbyte_python_get_code_view(file, index, &view) != XXBYTE_STATUS_OK) {
        FAIL(INVALID_ARGUMENT, BYTES, 0, "invalid code walk index");
    }
    return pyv_code(file, &view, limits, diagnostic);
}

xxbyte_python_validation_status xxbyte_python_validate_file(const xxbyte_python_file *file, int require_end,
    xxbyte_python_validation_diagnostic *diagnostic)
{
    xxbyte_python_object root;
    xxbyte_python_object_desc desc;
    if (xxbyte_python_root_object(file, &root) != XXBYTE_STATUS_OK || xxbyte_python_object_info(file, root, &desc) != XXBYTE_STATUS_OK) {
        FAIL(INVALID_ARGUMENT, BYTES, 0, "invalid file");
    }
    if (xxbyte_python_walk_truncated(file)) {
        FAIL(TRUNCATED_WALK, CONSTS, 0, "code-object walk reached its resource limit");
    }
    /* Span access stays borrowed; file end vs total input length is checked
     * by the file helper, which can see the input extent. */
    return xxbyte_python_validate_file_extent(file, require_end, diagnostic);
}

#undef FAIL
#undef FIELD
#endif
