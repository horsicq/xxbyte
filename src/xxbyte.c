/* Copyright (c) 2026 hors<horsicq@gmail.com> */

#include "xxbyte_internal.h"

#include <xxfclib/memory/xx_memory.h>

static const char *const status_names[] = {
    "ok",        "invalid argument",   "end of input", "truncated input", "invalid instruction", "unsupported family", "unsupported mode", "out of memory",
    "I/O error", "unsupported format", "resource limit reached",
};

static const char *const family_names[XXBYTE_FAMILY_COUNT] = {
    "unknown", "dotnet", "dex",  "java",   "python",        "vb",     "wasm", "ebpf",  "lua",      "luajit",   "nsis", "ifps",    "evm", "ebc",
    "yarv",    "avm2",   "avm1", "autoit", "installshield", "hermes", "beam", "ocaml", "gdscript", "squirrel", "php",  "quickjs", "v8", "vba", "xlm", [XXBYTE_FAMILY_IFR] = "ifr", [XXBYTE_FAMILY_FCODE] = "fcode", [XXBYTE_FAMILY_AML] = "aml", [XXBYTE_FAMILY_ZMACHINE] = "zmachine", [XXBYTE_FAMILY_TRUETYPE] = "truetype", [XXBYTE_FAMILY_TCL] = "tcl", [XXBYTE_FAMILY_SPIRV] = "spirv", [XXBYTE_FAMILY_SPIDERMONKEY] = "spidermonkey", [XXBYTE_FAMILY_SBPF] = "sbpf", [XXBYTE_FAMILY_PICKLE] = "pickle", [XXBYTE_FAMILY_NEKO] = "neko", [XXBYTE_FAMILY_MOVE] = "move", [XXBYTE_FAMILY_LUAU] = "luau", [XXBYTE_FAMILY_LLVMBC] = "llvmbc", [XXBYTE_FAMILY_LINGO] = "lingo", [XXBYTE_FAMILY_JSC] = "jsc", [XXBYTE_FAMILY_JAVACARD] = "javacard", [XXBYTE_FAMILY_HASHLINK] = "hashlink", [XXBYTE_FAMILY_HARBOUR] = "harbour", [XXBYTE_FAMILY_GLULX] = "glulx", [XXBYTE_FAMILY_GAMEMAKER] = "gamemaker", [XXBYTE_FAMILY_FAS] = "fas", [XXBYTE_FAMILY_ELC] = "elc", [XXBYTE_FAMILY_DART] = "dart", [XXBYTE_FAMILY_CFF] = "cff", [XXBYTE_FAMILY_CBPF] = "cbpf", [XXBYTE_FAMILY_BTCSCRIPT] = "btcscript", [XXBYTE_FAMILY_ANGELSCRIPT] = "angelscript", [XXBYTE_FAMILY_AMX] = "amx",
};

static const struct {
    const char *name;
    xxbyte_family family;
} family_aliases[] = {
    {"dotnet", XXBYTE_FAMILY_DOTNET},
    {"net", XXBYTE_FAMILY_DOTNET},
    {"cil", XXBYTE_FAMILY_DOTNET},
    {"msil", XXBYTE_FAMILY_DOTNET},
    {"dex", XXBYTE_FAMILY_DEX},
    {"dalvik", XXBYTE_FAMILY_DEX},
    {"java", XXBYTE_FAMILY_JAVA},
    {"jvm", XXBYTE_FAMILY_JAVA},
    {"python", XXBYTE_FAMILY_PYTHON},
    {"pyc", XXBYTE_FAMILY_PYTHON},
    {"vb", XXBYTE_FAMILY_VB},
    {"pcode", XXBYTE_FAMILY_VB},
    {"p-code", XXBYTE_FAMILY_VB},
    {"wasm", XXBYTE_FAMILY_WASM},
    {"webassembly", XXBYTE_FAMILY_WASM},
    {"ebpf", XXBYTE_FAMILY_EBPF},
    {"bpf", XXBYTE_FAMILY_EBPF},
    {"lua", XXBYTE_FAMILY_LUA},
    {"luajit", XXBYTE_FAMILY_LUAJIT},
    {"nsis", XXBYTE_FAMILY_NSIS},
    {"ifps", XXBYTE_FAMILY_IFPS},
    {"innosetup", XXBYTE_FAMILY_IFPS},
    {"pascalscript", XXBYTE_FAMILY_IFPS},
    {"evm", XXBYTE_FAMILY_EVM},
    {"ethereum", XXBYTE_FAMILY_EVM},
    {"ebc", XXBYTE_FAMILY_EBC},
    {"efi", XXBYTE_FAMILY_EBC},
    {"yarv", XXBYTE_FAMILY_YARV},
    {"ruby", XXBYTE_FAMILY_YARV},
    {"avm2", XXBYTE_FAMILY_AVM2},
    {"abc", XXBYTE_FAMILY_AVM2},
    {"actionscript", XXBYTE_FAMILY_AVM2},
    {"avm1", XXBYTE_FAMILY_AVM1},
    {"swf", XXBYTE_FAMILY_AVM1},
    {"as2", XXBYTE_FAMILY_AVM1},
    {"autoit", XXBYTE_FAMILY_AUTOIT},
    {"a3x", XXBYTE_FAMILY_AUTOIT},
    {"au3", XXBYTE_FAMILY_AUTOIT},
    {"installshield", XXBYTE_FAMILY_INSTALLSHIELD},
    {"inx", XXBYTE_FAMILY_INSTALLSHIELD},
    {"isscript", XXBYTE_FAMILY_INSTALLSHIELD},
    {"hermes", XXBYTE_FAMILY_HERMES},
    {"hbc", XXBYTE_FAMILY_HERMES},
    {"beam", XXBYTE_FAMILY_BEAM},
    {"erlang", XXBYTE_FAMILY_BEAM},
    {"ocaml", XXBYTE_FAMILY_OCAML},
    {"ocamlrun", XXBYTE_FAMILY_OCAML},
    {"gdscript", XXBYTE_FAMILY_GDSCRIPT},
    {"godot", XXBYTE_FAMILY_GDSCRIPT},
    {"squirrel", XXBYTE_FAMILY_SQUIRREL},
    {"cnut", XXBYTE_FAMILY_SQUIRREL},
    {"php", XXBYTE_FAMILY_PHP},
    {"opcache", XXBYTE_FAMILY_PHP},
    {"zend", XXBYTE_FAMILY_PHP},
    {"quickjs", XXBYTE_FAMILY_QUICKJS},
    {"qjs", XXBYTE_FAMILY_QUICKJS},
    {"v8", XXBYTE_FAMILY_V8},
    {"ignition", XXBYTE_FAMILY_V8},
    {"vba", XXBYTE_FAMILY_VBA},
    {"vbaproject", XXBYTE_FAMILY_VBA},
    {"xlm", XXBYTE_FAMILY_XLM},
    {"excel4", XXBYTE_FAMILY_XLM},
    {"ifr", XXBYTE_FAMILY_IFR},
    {"hii", XXBYTE_FAMILY_IFR},
    {"uefi-ifr", XXBYTE_FAMILY_IFR},
    {"fcode", XXBYTE_FAMILY_FCODE},
    {"openfirmware", XXBYTE_FAMILY_FCODE},
    {"ieee1275", XXBYTE_FAMILY_FCODE},
    {"forth-fcode", XXBYTE_FAMILY_FCODE},
    {"aml", XXBYTE_FAMILY_AML},
    {"acpi", XXBYTE_FAMILY_AML},
    {"dsdt", XXBYTE_FAMILY_AML},
    {"ssdt", XXBYTE_FAMILY_AML},
    {"zmachine", XXBYTE_FAMILY_ZMACHINE},
    {"zcode", XXBYTE_FAMILY_ZMACHINE},
    {"z-machine", XXBYTE_FAMILY_ZMACHINE},
    {"infocom", XXBYTE_FAMILY_ZMACHINE},
    {"truetype", XXBYTE_FAMILY_TRUETYPE},
    {"ttf", XXBYTE_FAMILY_TRUETYPE},
    {"ttinstr", XXBYTE_FAMILY_TRUETYPE},
    {"tcl", XXBYTE_FAMILY_TCL},
    {"tclbc", XXBYTE_FAMILY_TCL},
    {"spirv", XXBYTE_FAMILY_SPIRV},
    {"spir-v", XXBYTE_FAMILY_SPIRV},
    {"spv", XXBYTE_FAMILY_SPIRV},
    {"spidermonkey", XXBYTE_FAMILY_SPIDERMONKEY},
    {"mozjs", XXBYTE_FAMILY_SPIDERMONKEY},
    {"jsop", XXBYTE_FAMILY_SPIDERMONKEY},
    {"jsbytecode", XXBYTE_FAMILY_SPIDERMONKEY},
    {"sbpf", XXBYTE_FAMILY_SBPF},
    {"solana", XXBYTE_FAMILY_SBPF},
    {"solana-sbpf", XXBYTE_FAMILY_SBPF},
    {"pickle", XXBYTE_FAMILY_PICKLE},
    {"pkl", XXBYTE_FAMILY_PICKLE},
    {"pickletools", XXBYTE_FAMILY_PICKLE},
    {"neko", XXBYTE_FAMILY_NEKO},
    {"nekovm", XXBYTE_FAMILY_NEKO},
    {"move", XXBYTE_FAMILY_MOVE},
    {"mv", XXBYTE_FAMILY_MOVE},
    {"movebc", XXBYTE_FAMILY_MOVE},
    {"luau", XXBYTE_FAMILY_LUAU},
    {"roblox", XXBYTE_FAMILY_LUAU},
    {"llvmbc", XXBYTE_FAMILY_LLVMBC},
    {"llvm", XXBYTE_FAMILY_LLVMBC},
    {"bitcode", XXBYTE_FAMILY_LLVMBC},
    {"llvm-bc", XXBYTE_FAMILY_LLVMBC},
    {"bitstream", XXBYTE_FAMILY_LLVMBC},
    {"lingo", XXBYTE_FAMILY_LINGO},
    {"director", XXBYTE_FAMILY_LINGO},
    {"lscr", XXBYTE_FAMILY_LINGO},
    {"jsc", XXBYTE_FAMILY_JSC},
    {"javascriptcore", XXBYTE_FAMILY_JSC},
    {"webkit", XXBYTE_FAMILY_JSC},
    {"javacard", XXBYTE_FAMILY_JAVACARD},
    {"jcvm", XXBYTE_FAMILY_JAVACARD},
    {"cap", XXBYTE_FAMILY_JAVACARD},
    {"hashlink", XXBYTE_FAMILY_HASHLINK},
    {"hl", XXBYTE_FAMILY_HASHLINK},
    {"harbour", XXBYTE_FAMILY_HARBOUR},
    {"hrb", XXBYTE_FAMILY_HARBOUR},
    {"hbpcode", XXBYTE_FAMILY_HARBOUR},
    {"glulx", XXBYTE_FAMILY_GLULX},
    {"ulx", XXBYTE_FAMILY_GLULX},
    {"gamemaker", XXBYTE_FAMILY_GAMEMAKER},
    {"gml", XXBYTE_FAMILY_GAMEMAKER},
    {"gmbc", XXBYTE_FAMILY_GAMEMAKER},
    {"datawin", XXBYTE_FAMILY_GAMEMAKER},
    {"undertale", XXBYTE_FAMILY_GAMEMAKER},
    {"fas", XXBYTE_FAMILY_FAS},
    {"autolisp", XXBYTE_FAMILY_FAS},
    {"vlx", XXBYTE_FAMILY_FAS},
    {"elc", XXBYTE_FAMILY_ELC},
    {"emacs", XXBYTE_FAMILY_ELC},
    {"elisp", XXBYTE_FAMILY_ELC},
    {"emacs-lisp", XXBYTE_FAMILY_ELC},
    {"dart", XXBYTE_FAMILY_DART},
    {"dbc", XXBYTE_FAMILY_DART},
    {"dart2bytecode", XXBYTE_FAMILY_DART},
    {"dartbytecode", XXBYTE_FAMILY_DART},
    {"cff", XXBYTE_FAMILY_CFF},
    {"cff2", XXBYTE_FAMILY_CFF},
    {"type2", XXBYTE_FAMILY_CFF},
    {"charstring", XXBYTE_FAMILY_CFF},
    {"cbpf", XXBYTE_FAMILY_CBPF},
    {"classicbpf", XXBYTE_FAMILY_CBPF},
    {"sock_filter", XXBYTE_FAMILY_CBPF},
    {"seccomp", XXBYTE_FAMILY_CBPF},
    {"btcscript", XXBYTE_FAMILY_BTCSCRIPT},
    {"bitcoin", XXBYTE_FAMILY_BTCSCRIPT},
    {"btc", XXBYTE_FAMILY_BTCSCRIPT},
    {"tapscript", XXBYTE_FAMILY_BTCSCRIPT},
    {"angelscript", XXBYTE_FAMILY_ANGELSCRIPT},
    {"angelcode", XXBYTE_FAMILY_ANGELSCRIPT},
    {"asbc", XXBYTE_FAMILY_ANGELSCRIPT},
    {"amx", XXBYTE_FAMILY_AMX},
    {"pawn", XXBYTE_FAMILY_AMX},
};

const char *xxbyte_version(void)
{
    return XXBYTE_VERSION_STRING;
}

const char *xxbyte_status_string(xxbyte_status status)
{
    if ((unsigned)status < sizeof(status_names) / sizeof(status_names[0])) {
        return status_names[status];
    }
    return "unknown status";
}

const char *xxbyte_family_name(xxbyte_family family)
{
    if ((unsigned)family < XXBYTE_FAMILY_COUNT) {
        return family_names[family] ? family_names[family] : family_names[0];
    }
    return family_names[0];
}

const xxbyte_family_ops *xxbyte_get_ops(xxbyte_family family)
{
    switch (family) {
#if XXBYTE_USE_DOTNET
        case XXBYTE_FAMILY_DOTNET: return &xxbyte_dotnet_ops;
#endif
#if XXBYTE_USE_DEX
        case XXBYTE_FAMILY_DEX: return &xxbyte_dex_ops;
#endif
#if XXBYTE_USE_JAVA
        case XXBYTE_FAMILY_JAVA: return &xxbyte_java_ops;
#endif
#if XXBYTE_USE_PYTHON
        case XXBYTE_FAMILY_PYTHON: return &xxbyte_python_ops;
#endif
#if XXBYTE_USE_VB
        case XXBYTE_FAMILY_VB: return &xxbyte_vb_ops;
#endif
#if XXBYTE_USE_WASM
        case XXBYTE_FAMILY_WASM: return &xxbyte_wasm_ops;
#endif
#if XXBYTE_USE_EBPF
        case XXBYTE_FAMILY_EBPF: return &xxbyte_ebpf_ops;
#endif
#if XXBYTE_USE_LUA
        case XXBYTE_FAMILY_LUA: return &xxbyte_lua_ops;
#endif
#if XXBYTE_USE_LUAJIT
        case XXBYTE_FAMILY_LUAJIT: return &xxbyte_luajit_ops;
#endif
#if XXBYTE_USE_NSIS
        case XXBYTE_FAMILY_NSIS: return &xxbyte_nsis_ops;
#endif
#if XXBYTE_USE_IFPS
        case XXBYTE_FAMILY_IFPS: return &xxbyte_ifps_ops;
#endif
#if XXBYTE_USE_EVM
        case XXBYTE_FAMILY_EVM: return &xxbyte_evm_ops;
#endif
#if XXBYTE_USE_EBC
        case XXBYTE_FAMILY_EBC: return &xxbyte_ebc_ops;
#endif
#if XXBYTE_USE_YARV
        case XXBYTE_FAMILY_YARV: return &xxbyte_yarv_ops;
#endif
#if XXBYTE_USE_AVM2
        case XXBYTE_FAMILY_AVM2: return &xxbyte_avm2_ops;
#endif
#if XXBYTE_USE_AVM1
        case XXBYTE_FAMILY_AVM1: return &xxbyte_avm1_ops;
#endif
#if XXBYTE_USE_AUTOIT
        case XXBYTE_FAMILY_AUTOIT: return &xxbyte_autoit_ops;
#endif
#if XXBYTE_USE_INSTALLSHIELD
        case XXBYTE_FAMILY_INSTALLSHIELD: return &xxbyte_installshield_ops;
#endif
#if XXBYTE_USE_HERMES
        case XXBYTE_FAMILY_HERMES: return &xxbyte_hermes_ops;
#endif
#if XXBYTE_USE_BEAM
        case XXBYTE_FAMILY_BEAM: return &xxbyte_beam_ops;
#endif
#if XXBYTE_USE_OCAML
        case XXBYTE_FAMILY_OCAML: return &xxbyte_ocaml_ops;
#endif
#if XXBYTE_USE_GDSCRIPT
        case XXBYTE_FAMILY_GDSCRIPT: return &xxbyte_gdscript_ops;
#endif
#if XXBYTE_USE_SQUIRREL
        case XXBYTE_FAMILY_SQUIRREL: return &xxbyte_squirrel_ops;
#endif
#if XXBYTE_USE_PHP
        case XXBYTE_FAMILY_PHP: return &xxbyte_php_ops;
#endif
#if XXBYTE_USE_QUICKJS
        case XXBYTE_FAMILY_QUICKJS: return &xxbyte_quickjs_ops;
#endif
#if XXBYTE_USE_V8
        case XXBYTE_FAMILY_V8: return &xxbyte_v8_ops;
#endif
#if XXBYTE_USE_VBA
        case XXBYTE_FAMILY_VBA: return &xxbyte_vba_ops;
#endif
#if XXBYTE_USE_XLM
        case XXBYTE_FAMILY_XLM: return &xxbyte_xlm_ops;
#endif
#if XXBYTE_USE_IFR
        case XXBYTE_FAMILY_IFR: return &xxbyte_ifr_ops;
#endif
#if XXBYTE_USE_FCODE
        case XXBYTE_FAMILY_FCODE: return &xxbyte_fcode_ops;
#endif
#if XXBYTE_USE_AML
        case XXBYTE_FAMILY_AML: return &xxbyte_aml_ops;
#endif
#if XXBYTE_USE_ZMACHINE
        case XXBYTE_FAMILY_ZMACHINE: return &xxbyte_zmachine_ops;
#endif
#if XXBYTE_USE_TRUETYPE
        case XXBYTE_FAMILY_TRUETYPE: return &xxbyte_truetype_ops;
#endif
#if XXBYTE_USE_TCL
        case XXBYTE_FAMILY_TCL: return &xxbyte_tcl_ops;
#endif
#if XXBYTE_USE_SPIRV
        case XXBYTE_FAMILY_SPIRV: return &xxbyte_spirv_ops;
#endif
#if XXBYTE_USE_SPIDERMONKEY
        case XXBYTE_FAMILY_SPIDERMONKEY: return &xxbyte_spidermonkey_ops;
#endif
#if XXBYTE_USE_SBPF
        case XXBYTE_FAMILY_SBPF: return &xxbyte_sbpf_ops;
#endif
#if XXBYTE_USE_PICKLE
        case XXBYTE_FAMILY_PICKLE: return &xxbyte_pickle_ops;
#endif
#if XXBYTE_USE_NEKO
        case XXBYTE_FAMILY_NEKO: return &xxbyte_neko_ops;
#endif
#if XXBYTE_USE_MOVE
        case XXBYTE_FAMILY_MOVE: return &xxbyte_move_ops;
#endif
#if XXBYTE_USE_LUAU
        case XXBYTE_FAMILY_LUAU: return &xxbyte_luau_ops;
#endif
#if XXBYTE_USE_LLVMBC
        case XXBYTE_FAMILY_LLVMBC: return &xxbyte_llvmbc_ops;
#endif
#if XXBYTE_USE_LINGO
        case XXBYTE_FAMILY_LINGO: return &xxbyte_lingo_ops;
#endif
#if XXBYTE_USE_JSC
        case XXBYTE_FAMILY_JSC: return &xxbyte_jsc_ops;
#endif
#if XXBYTE_USE_JAVACARD
        case XXBYTE_FAMILY_JAVACARD: return &xxbyte_javacard_ops;
#endif
#if XXBYTE_USE_HASHLINK
        case XXBYTE_FAMILY_HASHLINK: return &xxbyte_hashlink_ops;
#endif
#if XXBYTE_USE_HARBOUR
        case XXBYTE_FAMILY_HARBOUR: return &xxbyte_harbour_ops;
#endif
#if XXBYTE_USE_GLULX
        case XXBYTE_FAMILY_GLULX: return &xxbyte_glulx_ops;
#endif
#if XXBYTE_USE_GAMEMAKER
        case XXBYTE_FAMILY_GAMEMAKER: return &xxbyte_gamemaker_ops;
#endif
#if XXBYTE_USE_FAS
        case XXBYTE_FAMILY_FAS: return &xxbyte_fas_ops;
#endif
#if XXBYTE_USE_ELC
        case XXBYTE_FAMILY_ELC: return &xxbyte_elc_ops;
#endif
#if XXBYTE_USE_DART
        case XXBYTE_FAMILY_DART: return &xxbyte_dart_ops;
#endif
#if XXBYTE_USE_CFF
        case XXBYTE_FAMILY_CFF: return &xxbyte_cff_ops;
#endif
#if XXBYTE_USE_CBPF
        case XXBYTE_FAMILY_CBPF: return &xxbyte_cbpf_ops;
#endif
#if XXBYTE_USE_BTCSCRIPT
        case XXBYTE_FAMILY_BTCSCRIPT: return &xxbyte_btcscript_ops;
#endif
#if XXBYTE_USE_ANGELSCRIPT
        case XXBYTE_FAMILY_ANGELSCRIPT: return &xxbyte_angelscript_ops;
#endif
#if XXBYTE_USE_AMX
        case XXBYTE_FAMILY_AMX: return &xxbyte_amx_ops;
#endif
        default: return NULL;
    }
}

int xxbyte_family_enabled(xxbyte_family family)
{
    return xxbyte_get_ops(family) != NULL;
}

static int ascii_lower(int c)
{
    return (c >= 'A' && c <= 'Z') ? c - 'A' + 'a' : c;
}

xxbyte_family xxbyte_family_from_name(const char *name)
{
    size_t i;

    if (name == NULL) {
        return XXBYTE_FAMILY_UNKNOWN;
    }
    for (i = 0; i < sizeof(family_aliases) / sizeof(family_aliases[0]); ++i) {
        const char *a = family_aliases[i].name;
        const char *b = name;
        while (*a != '\0' && ascii_lower((unsigned char)*b) == *a) {
            ++a;
            ++b;
        }
        if (*a == '\0' && *b == '\0') {
            return family_aliases[i].family;
        }
    }
    return XXBYTE_FAMILY_UNKNOWN;
}

uint32_t xxbyte_default_mode(xxbyte_family family)
{
    const xxbyte_family_ops *ops = xxbyte_get_ops(family);
    return ops != NULL ? ops->default_mode : 0;
}

xxbyte_status xxbyte_check_mode(xxbyte_family family, uint32_t mode)
{
    const xxbyte_family_ops *ops = xxbyte_get_ops(family);

    if (ops == NULL) {
        return XXBYTE_STATUS_UNSUPPORTED_FAMILY;
    }
    return ops->check_mode(mode);
}

size_t xxbyte_unit_size(xxbyte_family family, uint32_t mode)
{
    const xxbyte_family_ops *ops = xxbyte_get_ops(family);

    if (ops == NULL || ops->check_mode(mode) != XXBYTE_STATUS_OK) {
        return 0;
    }
    return ops->unit_size != NULL ? ops->unit_size(mode) : 1u;
}

static void reset_instruction(xxbyte_instruction *instruction, xxbyte_family family, uint32_t mode, uint64_t address)
{
    memset(instruction, 0, sizeof(*instruction));
    instruction->family = (uint32_t)family;
    instruction->mode = mode;
    instruction->address = address;
}

xxbyte_status xxbyte_decode(xxbyte_family family, uint32_t mode, const uint8_t *code, size_t code_size, uint64_t address, xxbyte_instruction *instruction)
{
    return xxbyte_decode_ex(family, mode, NULL, code, code_size, address, instruction);
}

xxbyte_status xxbyte_decode_ex(xxbyte_family family, uint32_t mode, const void *context, const uint8_t *code, size_t code_size, uint64_t address,
                               xxbyte_instruction *instruction)
{
    const xxbyte_family_ops *ops;
    xxbyte_status status;

    if (instruction == NULL) {
        return XXBYTE_STATUS_INVALID_ARGUMENT;
    }
    reset_instruction(instruction, family, mode, address);
    if (code == NULL && code_size != 0) {
        return XXBYTE_STATUS_INVALID_ARGUMENT;
    }
    ops = xxbyte_get_ops(family);
    if (ops == NULL) {
        return XXBYTE_STATUS_UNSUPPORTED_FAMILY;
    }
    status = ops->check_mode(mode);
    if (status != XXBYTE_STATUS_OK) {
        return status;
    }
    if (code_size == 0) {
        return XXBYTE_STATUS_END_OF_INPUT;
    }
    instruction->code = code;
    status = ops->decode(mode, context, code, code_size, address, instruction);
    if (status != XXBYTE_STATUS_OK) {
        reset_instruction(instruction, family, mode, address);
        return status;
    }
    if (instruction->size == 0 || instruction->size > code_size || instruction->mnemonic == NULL) {
        reset_instruction(instruction, family, mode, address);
        return XXBYTE_STATUS_INVALID_INSTRUCTION;
    }
    return XXBYTE_STATUS_OK;
}

xxbyte_status xxbyte_switch_entry(const xxbyte_instruction *instruction, uint32_t index, int64_t *key, int64_t *target)
{
    const xxbyte_family_ops *ops;

    if (instruction == NULL || key == NULL || target == NULL || instruction->code == NULL || index >= instruction->table_count ||
        (instruction->group & XXBYTE_GROUP_SWITCH) == 0) {
        return XXBYTE_STATUS_INVALID_ARGUMENT;
    }
    ops = xxbyte_get_ops((xxbyte_family)instruction->family);
    if (ops == NULL) {
        return XXBYTE_STATUS_UNSUPPORTED_FAMILY;
    }
    if (ops->switch_entry == NULL) {
        return XXBYTE_STATUS_INVALID_ARGUMENT;
    }
    return ops->switch_entry(instruction, index, key, target);
}

int xxbyte_fmt_str(xxbyte_fmt *fmt, const char *text)
{
    return xx_buf_append_str(fmt->out, text) ? 1 : 0;
}

int xxbyte_fmt_char(xxbyte_fmt *fmt, char c)
{
    return xx_buf_append_char(fmt->out, c) ? 1 : 0;
}

size_t xxbyte_fmt_mark(const xxbyte_fmt *fmt)
{
    return fmt->out->size;
}

void xxbyte_fmt_rewind(xxbyte_fmt *fmt, size_t mark)
{
    if (mark < fmt->out->size && fmt->out->data != NULL) {
        fmt->out->size = mark;
        fmt->out->data[mark] = '\0';
    }
}

int xxbyte_fmt_resolve_entry(xxbyte_fmt *fmt, const xxbyte_instruction *instruction, const xxbyte_operand *entry)
{
    xxbyte_instruction copy;

    if (fmt->resolver == NULL) {
        return 0;
    }
    copy = *instruction;
    memset(copy.operands, 0, sizeof(copy.operands));
    copy.operands[0] = *entry;
    copy.operand_count = 1;
    return xxbyte_fmt_resolve(fmt, &copy, 0);
}

int xxbyte_fmt_resolve(xxbyte_fmt *fmt, const xxbyte_instruction *instruction, uint32_t operand_index)
{
    char name[512];
    size_t length;

    if (fmt->resolver == NULL || operand_index >= instruction->operand_count) {
        return 0;
    }
    name[0] = '\0';
    length = fmt->resolver(fmt->context, instruction, operand_index, name, sizeof(name));
    if (length == 0 || name[0] == '\0') {
        return 0;
    }
    if (length >= sizeof(name) && length < XXBYTE_RESOLVER_NAME_LIMIT) {
        /* The resolver reported the full length of a longer name: ask
         * again with room for all of it. */
        char *big = (char *)xx_mem_alloc(length + 1);
        if (big != NULL) {
            size_t again;
            int ok;
            big[0] = '\0';
            again = fmt->resolver(fmt->context, instruction, operand_index, big, length + 1);
            if (again > length) {
                again = length;
            }
            big[again] = '\0';
            ok = xx_buf_append_str(fmt->out, big);
            xx_mem_free(big);
            return ok ? 1 : -1;
        }
    }
    if (length >= sizeof(name)) {
        length = sizeof(name) - 1;
    }
    name[length] = '\0';
    return xx_buf_append_str(fmt->out, name) ? 1 : -1;
}

int xxbyte_format_to_buf(const xxbyte_instruction *instruction, uint32_t flags, xxbyte_resolver resolver, void *context, xx_buf_t *out)
{
    const xxbyte_family_ops *ops;
    xxbyte_fmt fmt;
    const char *m;

    if (instruction == NULL || out == NULL || instruction->mnemonic == NULL || instruction->size == 0 || (flags & ~(uint32_t)XXBYTE_FORMAT_KNOWN_FLAGS) != 0) {
        return 0;
    }
    ops = xxbyte_get_ops((xxbyte_family)instruction->family);
    if (ops == NULL) {
        return 0;
    }
    fmt.out = out;
    fmt.flags = flags;
    fmt.resolver = instruction->family == XXBYTE_FAMILY_VB && (flags & XXBYTE_FORMAT_EXACT) ? NULL : resolver;
    fmt.context = context;
    for (m = instruction->mnemonic; *m != '\0'; ++m) {
        char c = *m;
        if ((flags & XXBYTE_FORMAT_UPPERCASE) != 0 && c >= 'a' && c <= 'z') {
            c = (char)(c - 'a' + 'A');
        }
        if (!xx_buf_append_char(out, c)) {
            return 0;
        }
    }
    return ops->format_operands(instruction, &fmt) && xx_buf_ok(out);
}

size_t xxbyte_format_ex(const xxbyte_instruction *instruction, uint32_t flags, xxbyte_resolver resolver, void *context, char *buffer, size_t buffer_size)
{
    xx_buf_t text;
    size_t length = 0;

    if (buffer != NULL && buffer_size != 0) {
        buffer[0] = '\0';
    }
    if (buffer == NULL && buffer_size != 0) {
        return 0;
    }
    xx_buf_init(&text);
    if (xxbyte_format_to_buf(instruction, flags, resolver, context, &text) && text.size != 0) {
        length = text.size;
        if (buffer_size != 0) {
            size_t copy = length < buffer_size ? length : buffer_size - 1;
            memcpy(buffer, text.data, copy);
            buffer[copy] = '\0';
        }
    }
    xx_buf_free(&text);
    return length;
}

size_t xxbyte_format(const xxbyte_instruction *instruction, uint32_t flags, char *buffer, size_t buffer_size)
{
    return xxbyte_format_ex(instruction, flags, NULL, NULL, buffer, buffer_size);
}
