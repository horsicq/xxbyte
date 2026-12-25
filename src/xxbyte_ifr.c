/* Copyright (c) 2026 hors<horsicq@gmail.com> */

/*
 * UEFI HII Internal Forms Representation: the opcodes of a forms package.
 * Written from the UEFI Specification 2.10, section 33.3.8 (opcode values
 * and structures); nothing was checked against another tool. The opcode
 * values and structure layouts agree with the EDK II header
 * UefiInternalFormRepresentation.h, which was read for facts only. The five
 * tiano_* forms are the EDK II extension of EFI_IFR_GUID_OP
 * (EFI_IFR_TIANO_GUID), which is not part of the UEFI specification.
 */

#include "xxbyte_ifr_internal.h"

#if XXBYTE_USE_IFR

/* EFI_IFR_QUESTION_HEADER (with its EFI_IFR_STATEMENT_HEADER). */
#define QH "s:prompt s:help q:question v:varstore 2:varinfo 1:qflags"

/* EFI_IFR_TIANO_GUID 0F0B1735-87A0-4193-B266-538C38AF48CE + ExtendOpCode */
#define TIANO 0x35, 0x17, 0x0B, 0x0F, 0xA0, 0x87, 0x93, 0x41, 0xB2, 0x66, 0x53, 0x8C, 0x38, 0xAF, 0x48, 0xCE
static const uint8_t tiano_label[17] = {TIANO, 0x00};
static const uint8_t tiano_banner[17] = {TIANO, 0x01};
static const uint8_t tiano_timeout[17] = {TIANO, 0x02};
static const uint8_t tiano_class[17] = {TIANO, 0x03};
static const uint8_t tiano_subclass[17] = {TIANO, 0x04};

#define IFR_SPEC_OPS 100u
#define IFR_OP_COUNT 105u

/* ifr_ops[opcode - 1] for the opcodes of the specification, then the
 * prefixed forms. */
static const xxbyte_ifr_op ifr_ops[IFR_OP_COUNT] = {
    {0x01, 0, NULL, "form", "f:id s:title"},
    {0x02, 0, NULL, "subtitle", "s:prompt s:help 1:flags"},
    {0x03, 0, NULL, "text", "s:prompt s:help s:text2"},
    {0x04, 0, NULL, "image", "2:id"},
    {0x05, 0, NULL, "one_of", QH " 1:flags ? m:min m:max m:step"},
    {0x06, 0, NULL, "checkbox", QH " 1:flags"},
    {0x07, 0, NULL, "numeric", QH " 1:flags ? m:min m:max m:step"},
    {0x08, 0, NULL, "password", QH " 2:min 2:max"},
    {0x09, 0, NULL, "one_of_option", "s:option 1:flags 1:type ? t:value"},
    {0x0A, 0, NULL, "suppress_if", ""},
    {0x0B, 0, NULL, "locked", ""},
    {0x0C, 0, NULL, "action", QH " ? s:config"},
    {0x0D, 0, NULL, "reset_button", "s:prompt s:help d:default"},
    {0x0E, 0, NULL, "form_set", "g:guid s:title s:help ? 1:flags ? c:classes"},
    {0x0F, 0, NULL, "ref", QH " ? f:form ? q:refquestion ? g:formset ? s:devicepath"},
    {0x10, 0, NULL, "no_submit_if", "s:error"},
    {0x11, 0, NULL, "inconsistent_if", "s:error"},
    {0x12, 0, NULL, "eq_id_val", "q:question 2:value"},
    {0x13, 0, NULL, "eq_id_id", "q:question1 q:question2"},
    {0x14, 0, NULL, "eq_id_val_list", "q:question 2:count ? l:values"},
    {0x15, 0, NULL, "and", ""},
    {0x16, 0, NULL, "or", ""},
    {0x17, 0, NULL, "not", ""},
    {0x18, 0, NULL, "rule", "r:id"},
    {0x19, 0, NULL, "gray_out_if", ""},
    {0x1A, 0, NULL, "date", QH " 1:flags"},
    {0x1B, 0, NULL, "time", QH " 1:flags"},
    {0x1C, 0, NULL, "string", QH " 1:min 1:max 1:flags"},
    {0x1D, 0, NULL, "refresh", "1:interval"},
    {0x1E, 0, NULL, "disable_if", ""},
    {0x1F, 0, NULL, "animation", "2:id"},
    {0x20, 0, NULL, "to_lower", ""},
    {0x21, 0, NULL, "to_upper", ""},
    {0x22, 0, NULL, "map", ""},
    {0x23, 0, NULL, "ordered_list", QH " 1:max 1:flags"},
    {0x24, 0, NULL, "varstore", "g:guid v:id 2:size ? z:name"},
    {0x25, 0, NULL, "varstore_name_value", "v:id g:guid"},
    {0x26, 0, NULL, "varstore_efi", "v:id g:guid 4:attributes ? 2:size ? z:name"},
    {0x27, 0, NULL, "varstore_device", "s:devicepath"},
    {0x28, 0, NULL, "version", ""},
    {0x29, 0, NULL, "end", ""},
    {0x2A, 0, NULL, "match", ""},
    {0x2B, 0, NULL, "get", "v:varstore 2:varinfo 1:type"},
    {0x2C, 0, NULL, "set", "v:varstore 2:varinfo 1:type"},
    {0x2D, 0, NULL, "read", ""},
    {0x2E, 0, NULL, "write", ""},
    {0x2F, 0, NULL, "equal", ""},
    {0x30, 0, NULL, "not_equal", ""},
    {0x31, 0, NULL, "greater_than", ""},
    {0x32, 0, NULL, "greater_equal", ""},
    {0x33, 0, NULL, "less_than", ""},
    {0x34, 0, NULL, "less_equal", ""},
    {0x35, 0, NULL, "bitwise_and", ""},
    {0x36, 0, NULL, "bitwise_or", ""},
    {0x37, 0, NULL, "bitwise_not", ""},
    {0x38, 0, NULL, "shift_left", ""},
    {0x39, 0, NULL, "shift_right", ""},
    {0x3A, 0, NULL, "add", ""},
    {0x3B, 0, NULL, "subtract", ""},
    {0x3C, 0, NULL, "multiply", ""},
    {0x3D, 0, NULL, "divide", ""},
    {0x3E, 0, NULL, "modulo", ""},
    {0x3F, 0, NULL, "rule_ref", "r:id"},
    {0x40, 0, NULL, "question_ref1", "q:question"},
    {0x41, 0, NULL, "question_ref2", ""},
    {0x42, 0, NULL, "uint8", "1:value"},
    {0x43, 0, NULL, "uint16", "2:value"},
    {0x44, 0, NULL, "uint32", "4:value"},
    {0x45, 0, NULL, "uint64", "8:value"},
    {0x46, 0, NULL, "true", ""},
    {0x47, 0, NULL, "false", ""},
    {0x48, 0, NULL, "to_uint", ""},
    {0x49, 0, NULL, "to_string", "1:format"},
    {0x4A, 0, NULL, "to_boolean", ""},
    {0x4B, 0, NULL, "mid", ""},
    {0x4C, 0, NULL, "find", "1:format"},
    {0x4D, 0, NULL, "token", ""},
    {0x4E, 0, NULL, "string_ref1", "s:string"},
    {0x4F, 0, NULL, "string_ref2", ""},
    {0x50, 0, NULL, "conditional", ""},
    {0x51, 0, NULL, "question_ref3", "? s:devicepath ? g:guid"},
    {0x52, 0, NULL, "zero", ""},
    {0x53, 0, NULL, "one", ""},
    {0x54, 0, NULL, "ones", ""},
    {0x55, 0, NULL, "undefined", ""},
    {0x56, 0, NULL, "length", ""},
    {0x57, 0, NULL, "dup", ""},
    {0x58, 0, NULL, "this", ""},
    {0x59, 0, NULL, "span", "1:flags"},
    {0x5A, 0, NULL, "value", ""},
    {0x5B, 0, NULL, "default", "d:id 1:type ? t:value"},
    {0x5C, 0, NULL, "defaultstore", "s:name d:id"},
    {0x5D, 0, NULL, "form_map", "f:id ? M:methods"},
    {0x5E, 0, NULL, "catenate", ""},
    {0x5F, 0, NULL, "guid", "g:guid ? x:data"},
    {0x60, 0, NULL, "security", "g:permissions"},
    {0x61, 0, NULL, "modal_tag", ""},
    {0x62, 0, NULL, "refresh_id", "g:group"},
    {0x63, 0, NULL, "warning_if", "s:warning 1:timeout"},
    {0x64, 0, NULL, "match2", "g:syntax"},
    {0x5F, 17, tiano_label, "tiano_label", "2:number"},
    {0x5F, 17, tiano_banner, "tiano_banner", "s:title 2:line 1:align"},
    {0x5F, 17, tiano_timeout, "tiano_timeout", "2:timeout"},
    {0x5F, 17, tiano_class, "tiano_class", "2:class"},
    {0x5F, 17, tiano_subclass, "tiano_subclass", "2:subclass"},
};

uint32_t xxbyte_ifr_op_count(void)
{
    return IFR_OP_COUNT;
}

const xxbyte_ifr_op *xxbyte_ifr_op_by_id(uint32_t id)
{
    return id >= 1 && id <= IFR_OP_COUNT ? &ifr_ops[id - 1] : NULL;
}

const char *xxbyte_ifr_type_layout(uint32_t type)
{
    switch (type) {
        case 0x00: /* EFI_IFR_TYPE_NUM_SIZE_8 */
        case 0x04: /* EFI_IFR_TYPE_BOOLEAN */
            return "1:value";
        case 0x01:
            return "2:value";
        case 0x02:
            return "4:value";
        case 0x03:
            return "8:value";
        case 0x05: /* EFI_HII_TIME */
            return "1:hour 1:minute 1:second";
        case 0x06: /* EFI_HII_DATE */
            return "2:year 1:month 1:day";
        case 0x07: /* EFI_IFR_TYPE_STRING */
            return "s:value";
        case 0x0C: /* EFI_IFR_TYPE_REF: EFI_HII_REF */
            return "q:question f:form g:formset s:devicepath";
        default:
            return NULL;
    }
}

typedef struct ifr_reader {
    const uint8_t *code;
    uint32_t length;
    uint32_t pos;
    uint32_t flags; /* the last fields named "flags", "type" and "count" */
    uint32_t type;
    uint32_t count;
    xxbyte_ifr_parsed *out;
} ifr_reader;

/* The next token of a layout: 0 at the end. *type is '?' for a group
 * mark. */
static int ifr_token(const char **layout, char *type, const char **name, size_t *name_size)
{
    const char *p = *layout;

    while (*p == ' ') {
        ++p;
    }
    if (*p == '\0') {
        return 0;
    }
    *type = *p;
    *name = p;
    *name_size = 0;
    if (*p == '?') {
        ++p;
    } else {
        p += 2; /* "T:" */
        *name = p;
        while (*p != ' ' && *p != '\0') {
            ++p;
        }
        *name_size = (size_t)(p - *name);
    }
    *layout = p;
    return 1;
}

static int ifr_static_size(const char *layout)
{
    char type = 0;
    const char *name = NULL;
    size_t name_size = 0;
    int total = 0;

    while (ifr_token(&layout, &type, &name, &name_size)) {
        total += type == 'g' ? 16 : (type >= '1' && type <= '8') ? type - '0' : type == 'r' ? 1 : 2;
    }
    return total;
}

/* The size of a field of this type at the reader's position, or -1 when
 * it is absent. */
static int ifr_field_size(const ifr_reader *r, char type)
{
    uint32_t remaining = r->length - r->pos;

    switch (type) {
        case '1':
        case '2':
        case '4':
        case '8':
            return type - '0';
        case 's':
        case 'q':
        case 'v':
        case 'f':
        case 'd':
            return 2;
        case 'r':
            return 1;
        case 'g':
            return 16;
        case 'm':
            return 1 << (r->flags & 3u);
        case 't': {
            const char *layout = xxbyte_ifr_type_layout(r->type);
            return layout != NULL ? ifr_static_size(layout) : -1;
        }
        case 'l':
            return r->count != 0 && r->count <= XXBYTE_IFR_MAX_LENGTH / 2u ? (int)(2u * r->count) : -1;
        case 'c':
            return (r->flags & 3u) != 0 ? (int)(16u * (r->flags & 3u)) : -1;
        case 'M':
            return remaining >= 18u ? (int)(remaining / 18u * 18u) : -1;
        case 'z': {
            uint32_t i;
            if (remaining == 0 || r->code[r->length - 1u] != 0) {
                return -1;
            }
            for (i = r->pos; i + 1u < r->length; ++i) {
                if (r->code[i] == 0) {
                    return -1;
                }
            }
            return (int)remaining;
        }
        case 'x':
            return remaining != 0 ? (int)remaining : -1;
        default:
            return -1;
    }
}

/* The size of the group that starts at layout (up to the next '?'), or -1
 * when one of its fields is absent. */
static int ifr_group_size(const ifr_reader *r, const char *layout)
{
    char type = 0;
    const char *name = NULL;
    size_t name_size = 0;
    int total = 0;

    while (ifr_token(&layout, &type, &name, &name_size) && type != '?') {
        int size = ifr_field_size(r, type);
        if (size < 0) {
            return -1;
        }
        total += size;
    }
    return total;
}

static int ifr_name_is(const char *name, size_t name_size, const char *want)
{
    return strlen(want) == name_size && memcmp(name, want, name_size) == 0;
}

/* Reads the fields of layout. Returns 1, 0 when an optional group is
 * absent (reading stops), -1 when a required field does not fit. */
static int ifr_read(ifr_reader *r, const char *layout, int optional)
{
    char type = 0;
    const char *name = NULL;
    size_t name_size = 0;

    while (ifr_token(&layout, &type, &name, &name_size)) {
        int size;
        xxbyte_ifr_field *f;

        if (type == '?') {
            int group = ifr_group_size(r, layout);
            if (group < 0 || (uint32_t)group > r->length - r->pos) {
                return 0;
            }
            optional = 1;
            continue;
        }
        size = ifr_field_size(r, type);
        if (size < 0 || (uint32_t)size > r->length - r->pos) {
            return optional ? 0 : -1;
        }
        if (type == 't') {
            if (ifr_read(r, xxbyte_ifr_type_layout(r->type), 1) != 1) {
                return 0;
            }
            continue;
        }
        if (r->out->field_count >= XXBYTE_IFR_MAX_FIELDS) {
            return -1;
        }
        f = &r->out->fields[r->out->field_count++];
        f->name = name;
        f->name_size = (uint8_t)name_size;
        f->type = type == 'm' ? (char)('0' + size) : type;
        f->offset = (uint8_t)r->pos;
        f->size = (uint8_t)size;
        f->value = 0;
        if (strchr("1248sqvfdr", f->type) != NULL) {
            int i;
            for (i = size - 1; i >= 0; --i) {
                f->value = (f->value << 8) | r->code[r->pos + (uint32_t)i];
            }
            if (ifr_name_is(name, name_size, "flags")) {
                r->flags = (uint32_t)f->value;
            } else if (ifr_name_is(name, name_size, "type")) {
                r->type = (uint32_t)f->value;
            } else if (ifr_name_is(name, name_size, "count")) {
                r->count = (uint32_t)f->value;
            }
        }
        r->pos += (uint32_t)size;
    }
    return 1;
}

xxbyte_status xxbyte_ifr_parse(const uint8_t *code, size_t code_size, xxbyte_ifr_parsed *parsed)
{
    ifr_reader r;
    uint32_t length;
    uint32_t id;

    memset(parsed, 0, sizeof(*parsed));
    if (code_size < 2) {
        return XXBYTE_STATUS_TRUNCATED;
    }
    length = code[1] & 0x7Fu;
    if (code[0] < XXBYTE_IFR_OPCODE_FIRST || code[0] > XXBYTE_IFR_OPCODE_LAST || length < 2) {
        return XXBYTE_STATUS_INVALID_INSTRUCTION;
    }
    if (length > code_size) {
        return XXBYTE_STATUS_TRUNCATED;
    }
    id = code[0];
    if (code[0] == XXBYTE_IFR_OPCODE_GUID) {
        uint32_t i;
        for (i = IFR_SPEC_OPS; i < IFR_OP_COUNT; ++i) {
            const xxbyte_ifr_op *op = &ifr_ops[i];
            if (length == 2u + op->prefix_size + (uint32_t)ifr_static_size(op->layout) && memcmp(code + 2, op->prefix, op->prefix_size) == 0) {
                id = i + 1u;
                break;
            }
        }
    }
    parsed->op = &ifr_ops[id - 1u];
    parsed->id = id;
    parsed->length = (uint8_t)length;
    parsed->scope = (uint8_t)(code[1] >> 7);
    memset(&r, 0, sizeof(r));
    r.code = code;
    r.length = length;
    r.pos = 2u + parsed->op->prefix_size;
    r.out = parsed;
    if (ifr_read(&r, parsed->op->layout, 0) < 0) {
        return XXBYTE_STATUS_INVALID_INSTRUCTION;
    }
    parsed->extra_offset = (uint8_t)r.pos;
    return XXBYTE_STATUS_OK;
}

static xxbyte_status ifr_check_mode(uint32_t mode)
{
    return mode == XXBYTE_IFR_MODE_DEFAULT ? XXBYTE_STATUS_OK : XXBYTE_STATUS_UNSUPPORTED_MODE;
}

static xxbyte_status ifr_decode(uint32_t mode, const void *context, const uint8_t *code, size_t code_size, uint64_t address, xxbyte_instruction *insn)
{
    xxbyte_ifr_parsed p;
    xxbyte_status status;
    uint32_t i;

    (void)mode;
    (void)context;
    (void)address;
    status = xxbyte_ifr_parse(code, code_size, &p);
    if (status != XXBYTE_STATUS_OK) {
        return status;
    }
    insn->size = p.length;
    insn->opcode = p.op->opcode;
    insn->id = p.id;
    insn->mnemonic = p.op->name;
    switch (p.op->opcode) {
        case 0x0F:
            insn->group = XXBYTE_GROUP_JUMP;
            break;
        case 0x0A:
        case 0x19:
        case 0x1E:
            insn->group = XXBYTE_GROUP_CONDITIONAL;
            break;
        default:
            break;
    }
    for (i = 0; i < p.field_count && insn->operand_count < XXBYTE_MAX_OPERANDS; ++i) {
        const xxbyte_ifr_field *f = &p.fields[i];
        switch (f->type) {
            case '1':
            case '2':
            case '4':
            case '8':
                (void)xxbyte_add_operand(insn, XXBYTE_OPERAND_IMMEDIATE, f->size, (int64_t)f->value);
                break;
            case 's':
                (void)xxbyte_add_index(insn, XXBYTE_INDEX_STRING, 2, (int64_t)f->value);
                break;
            case 'q':
                (void)xxbyte_add_index(insn, (xxbyte_index_kind)XXBYTE_IFR_INDEX_QUESTION, 2, (int64_t)f->value);
                break;
            case 'v':
                (void)xxbyte_add_index(insn, (xxbyte_index_kind)XXBYTE_IFR_INDEX_VARSTORE, 2, (int64_t)f->value);
                break;
            case 'f':
                (void)xxbyte_add_index(insn, (xxbyte_index_kind)XXBYTE_IFR_INDEX_FORM, 2, (int64_t)f->value);
                break;
            case 'd':
                (void)xxbyte_add_index(insn, (xxbyte_index_kind)XXBYTE_IFR_INDEX_DEFAULT, 2, (int64_t)f->value);
                break;
            case 'r':
                (void)xxbyte_add_index(insn, (xxbyte_index_kind)XXBYTE_IFR_INDEX_RULE, 1, (int64_t)f->value);
                break;
            default:
                (void)xxbyte_add_operand(insn, XXBYTE_OPERAND_BYTES, f->size, (int64_t)f->offset);
                break;
        }
    }
    return XXBYTE_STATUS_OK;
}

int xxbyte_ifr_put_guid(xx_buf_t *out, const uint8_t *p)
{
    return xx_buf_appendf(out, "%08X-%04X-%04X-%02X%02X-%02X%02X%02X%02X%02X%02X", (unsigned)xxbyte_u32le(p), (unsigned)xxbyte_u16le(p + 4),
                          (unsigned)xxbyte_u16le(p + 6), p[8], p[9], p[10], p[11], p[12], p[13], p[14], p[15])
               ? 1
               : 0;
}

static int ifr_put_hex(xxbyte_fmt *fmt, const uint8_t *p, uint32_t size)
{
    uint32_t i;

    for (i = 0; i < size; ++i) {
        if (!xxbyte_fmt_printf(fmt, "%02X", p[i])) {
            return 0;
        }
    }
    return 1;
}

static int ifr_put_field(xxbyte_fmt *fmt, const uint8_t *code, const xxbyte_ifr_field *f)
{
    const uint8_t *p = code + f->offset;
    uint32_t i;

    for (i = 0; i < f->name_size; ++i) {
        if (!xxbyte_fmt_char(fmt, f->name[i])) {
            return 0;
        }
    }
    if (!xxbyte_fmt_char(fmt, '=')) {
        return 0;
    }
    switch (f->type) {
        case 'g':
            return xxbyte_ifr_put_guid(fmt->out, p);
        case 'c':
            for (i = 0; i < f->size; i += 16u) {
                if ((i != 0 && !xxbyte_fmt_char(fmt, ' ')) || !xxbyte_ifr_put_guid(fmt->out, p + i)) {
                    return 0;
                }
            }
            return 1;
        case 'l':
            for (i = 0; i < f->size; i += 2u) {
                if (!xxbyte_fmt_printf(fmt, i != 0 ? " 0x%X" : "0x%X", (unsigned)xxbyte_u16le(p + i))) {
                    return 0;
                }
            }
            return 1;
        case 'M':
            for (i = 0; i < f->size; i += 18u) {
                if (!xxbyte_fmt_printf(fmt, i != 0 ? " 0x%X@" : "0x%X@", (unsigned)xxbyte_u16le(p + i)) || !xxbyte_ifr_put_guid(fmt->out, p + i + 2u)) {
                    return 0;
                }
            }
            return 1;
        case 'z':
            if (!xxbyte_fmt_char(fmt, '"')) {
                return 0;
            }
            for (i = 0; i + 1u < f->size; ++i) {
                int ok;
                if (p[i] == '"' || p[i] == '\\') {
                    ok = xxbyte_fmt_printf(fmt, "\\%c", (int)p[i]);
                } else if (p[i] >= 0x20 && p[i] < 0x7F) {
                    ok = xxbyte_fmt_char(fmt, (char)p[i]);
                } else {
                    ok = xxbyte_fmt_printf(fmt, "\\x%02X", p[i]);
                }
                if (!ok) {
                    return 0;
                }
            }
            return xxbyte_fmt_char(fmt, '"');
        case 'x':
            return ifr_put_hex(fmt, p, f->size);
        default:
            return xxbyte_fmt_printf(fmt, "0x%llX", (unsigned long long)f->value);
    }
}

static int ifr_format_operands(const xxbyte_instruction *insn, xxbyte_fmt *fmt)
{
    xxbyte_ifr_parsed p;
    uint32_t i;
    int first = 1;

    if (insn->code == NULL || xxbyte_ifr_parse(insn->code, insn->size, &p) != XXBYTE_STATUS_OK) {
        return 0;
    }
    for (i = 0; i < p.field_count; ++i) {
        if (!xxbyte_fmt_str(fmt, first ? " " : ", ") || !ifr_put_field(fmt, insn->code, &p.fields[i])) {
            return 0;
        }
        first = 0;
    }
    if (p.extra_offset < p.length) {
        if (!xxbyte_fmt_str(fmt, first ? " extra=" : ", extra=") || !ifr_put_hex(fmt, insn->code + p.extra_offset, (uint32_t)p.length - p.extra_offset)) {
            return 0;
        }
        first = 0;
    }
    if (p.scope && !xxbyte_fmt_str(fmt, first ? " scope" : ", scope")) {
        return 0;
    }
    return 1;
}

const xxbyte_family_ops xxbyte_ifr_ops = {
    XXBYTE_FAMILY_IFR, XXBYTE_IFR_MODE_DEFAULT, ifr_check_mode, ifr_decode, NULL, ifr_format_operands, NULL, xxbyte_ifr_list_file,
};

#endif
