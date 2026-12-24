/* Copyright (c) 2026 hors<horsicq@gmail.com> */

/*
 * The Z-machine instruction set (Z-Machine Standards Document 1.1, section
 * 14 and 15): name, class, number, versions, store / branch / text, the
 * variable-reference operand, the operand role and the group.
 */

#include "xxbyte_zmachine_internal.h"

#if XXBYTE_USE_ZMACHINE

#define C2 XXBYTE_ZMACHINE_CLASS_2OP
#define C1 XXBYTE_ZMACHINE_CLASS_1OP
#define C0 XXBYTE_ZMACHINE_CLASS_0OP
#define CV XXBYTE_ZMACHINE_CLASS_VAR
#define CE XXBYTE_ZMACHINE_CLASS_EXT
#define RC XXBYTE_ZMACHINE_ROLE_CALL
#define RP XXBYTE_ZMACHINE_ROLE_PSTRING
#define RJ XXBYTE_ZMACHINE_ROLE_JUMP
#define G_CALL XXBYTE_GROUP_CALL
#define G_COND XXBYTE_GROUP_CONDITIONAL
#define G_RET (XXBYTE_GROUP_RETURN | XXBYTE_GROUP_STOP)
#define G_STOP XXBYTE_GROUP_STOP
#define G_JUMP (XXBYTE_GROUP_JUMP | XXBYTE_GROUP_STOP)

/* name, class, number, versions, store, branch, text, varref, role, group */
const xxbyte_zm_op xxbyte_zm_ops[] = {
    {NULL, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0},
    /* 2OP */
    {"je", C2, 1, 1, 8, 0, 1, 0, 0, 0, G_COND},
    {"jl", C2, 2, 1, 8, 0, 1, 0, 0, 0, G_COND},
    {"jg", C2, 3, 1, 8, 0, 1, 0, 0, 0, G_COND},
    {"dec_chk", C2, 4, 1, 8, 0, 1, 0, 1, 0, G_COND},
    {"inc_chk", C2, 5, 1, 8, 0, 1, 0, 1, 0, G_COND},
    {"jin", C2, 6, 1, 8, 0, 1, 0, 0, 0, G_COND},
    {"test", C2, 7, 1, 8, 0, 1, 0, 0, 0, G_COND},
    {"or", C2, 8, 1, 8, 1, 0, 0, 0, 0, 0},
    {"and", C2, 9, 1, 8, 1, 0, 0, 0, 0, 0},
    {"test_attr", C2, 10, 1, 8, 0, 1, 0, 0, 0, G_COND},
    {"set_attr", C2, 11, 1, 8, 0, 0, 0, 0, 0, 0},
    {"clear_attr", C2, 12, 1, 8, 0, 0, 0, 0, 0, 0},
    {"store", C2, 13, 1, 8, 0, 0, 0, 1, 0, 0},
    {"insert_obj", C2, 14, 1, 8, 0, 0, 0, 0, 0, 0},
    {"loadw", C2, 15, 1, 8, 1, 0, 0, 0, 0, 0},
    {"loadb", C2, 16, 1, 8, 1, 0, 0, 0, 0, 0},
    {"get_prop", C2, 17, 1, 8, 1, 0, 0, 0, 0, 0},
    {"get_prop_addr", C2, 18, 1, 8, 1, 0, 0, 0, 0, 0},
    {"get_next_prop", C2, 19, 1, 8, 1, 0, 0, 0, 0, 0},
    {"add", C2, 20, 1, 8, 1, 0, 0, 0, 0, 0},
    {"sub", C2, 21, 1, 8, 1, 0, 0, 0, 0, 0},
    {"mul", C2, 22, 1, 8, 1, 0, 0, 0, 0, 0},
    {"div", C2, 23, 1, 8, 1, 0, 0, 0, 0, 0},
    {"mod", C2, 24, 1, 8, 1, 0, 0, 0, 0, 0},
    {"call_2s", C2, 25, 4, 8, 1, 0, 0, 0, RC, G_CALL},
    {"call_2n", C2, 26, 5, 8, 0, 0, 0, 0, RC, G_CALL},
    {"set_colour", C2, 27, 5, 8, 0, 0, 0, 0, 0, 0},
    {"throw", C2, 28, 5, 8, 0, 0, 0, 0, 0, G_RET},
    /* 1OP */
    {"jz", C1, 0, 1, 8, 0, 1, 0, 0, 0, G_COND},
    {"get_sibling", C1, 1, 1, 8, 1, 1, 0, 0, 0, G_COND},
    {"get_child", C1, 2, 1, 8, 1, 1, 0, 0, 0, G_COND},
    {"get_parent", C1, 3, 1, 8, 1, 0, 0, 0, 0, 0},
    {"get_prop_len", C1, 4, 1, 8, 1, 0, 0, 0, 0, 0},
    {"inc", C1, 5, 1, 8, 0, 0, 0, 1, 0, 0},
    {"dec", C1, 6, 1, 8, 0, 0, 0, 1, 0, 0},
    {"print_addr", C1, 7, 1, 8, 0, 0, 0, 0, 0, 0},
    {"call_1s", C1, 8, 4, 8, 1, 0, 0, 0, RC, G_CALL},
    {"remove_obj", C1, 9, 1, 8, 0, 0, 0, 0, 0, 0},
    {"print_obj", C1, 10, 1, 8, 0, 0, 0, 0, 0, 0},
    {"ret", C1, 11, 1, 8, 0, 0, 0, 0, 0, G_RET},
    {"jump", C1, 12, 1, 8, 0, 0, 0, 0, RJ, G_JUMP},
    {"print_paddr", C1, 13, 1, 8, 0, 0, 0, 0, RP, 0},
    {"load", C1, 14, 1, 8, 1, 0, 0, 1, 0, 0},
    {"not", C1, 15, 1, 4, 1, 0, 0, 0, 0, 0},
    {"call_1n", C1, 15, 5, 8, 0, 0, 0, 0, RC, G_CALL},
    /* 0OP */
    {"rtrue", C0, 0, 1, 8, 0, 0, 0, 0, 0, G_RET},
    {"rfalse", C0, 1, 1, 8, 0, 0, 0, 0, 0, G_RET},
    {"print", C0, 2, 1, 8, 0, 0, 1, 0, 0, 0},
    {"print_ret", C0, 3, 1, 8, 0, 0, 1, 0, 0, G_RET},
    {"nop", C0, 4, 1, 8, 0, 0, 0, 0, 0, 0},
    {"save", C0, 5, 1, 3, 0, 1, 0, 0, 0, G_COND},
    {"save", C0, 5, 4, 4, 1, 0, 0, 0, 0, 0},
    {"restore", C0, 6, 1, 3, 0, 1, 0, 0, 0, G_COND},
    {"restore", C0, 6, 4, 4, 1, 0, 0, 0, 0, 0},
    {"restart", C0, 7, 1, 8, 0, 0, 0, 0, 0, G_STOP},
    {"ret_popped", C0, 8, 1, 8, 0, 0, 0, 0, 0, G_RET},
    {"pop", C0, 9, 1, 4, 0, 0, 0, 0, 0, 0},
    {"catch", C0, 9, 5, 8, 1, 0, 0, 0, 0, 0},
    {"quit", C0, 10, 1, 8, 0, 0, 0, 0, 0, G_STOP},
    {"new_line", C0, 11, 1, 8, 0, 0, 0, 0, 0, 0},
    {"show_status", C0, 12, 3, 3, 0, 0, 0, 0, 0, 0},
    {"verify", C0, 13, 3, 8, 0, 1, 0, 0, 0, G_COND},
    {"piracy", C0, 15, 5, 8, 0, 1, 0, 0, 0, G_COND},
    /* VAR */
    {"call", CV, 0, 1, 3, 1, 0, 0, 0, RC, G_CALL},
    {"call_vs", CV, 0, 4, 8, 1, 0, 0, 0, RC, G_CALL},
    {"storew", CV, 1, 1, 8, 0, 0, 0, 0, 0, 0},
    {"storeb", CV, 2, 1, 8, 0, 0, 0, 0, 0, 0},
    {"put_prop", CV, 3, 1, 8, 0, 0, 0, 0, 0, 0},
    {"sread", CV, 4, 1, 4, 0, 0, 0, 0, 0, 0},
    {"aread", CV, 4, 5, 8, 1, 0, 0, 0, 0, 0},
    {"print_char", CV, 5, 1, 8, 0, 0, 0, 0, 0, 0},
    {"print_num", CV, 6, 1, 8, 0, 0, 0, 0, 0, 0},
    {"random", CV, 7, 1, 8, 1, 0, 0, 0, 0, 0},
    {"push", CV, 8, 1, 8, 0, 0, 0, 0, 0, 0},
    {"pull", CV, 9, 1, 5, 0, 0, 0, 1, 0, 0},
    {"pull", CV, 9, 6, 6, 1, 0, 0, 0, 0, 0},
    {"pull", CV, 9, 7, 8, 0, 0, 0, 1, 0, 0},
    {"split_window", CV, 10, 3, 8, 0, 0, 0, 0, 0, 0},
    {"set_window", CV, 11, 3, 8, 0, 0, 0, 0, 0, 0},
    {"call_vs2", CV, 12, 4, 8, 1, 0, 0, 0, RC, G_CALL},
    {"erase_window", CV, 13, 4, 8, 0, 0, 0, 0, 0, 0},
    {"erase_line", CV, 14, 4, 8, 0, 0, 0, 0, 0, 0},
    {"set_cursor", CV, 15, 4, 8, 0, 0, 0, 0, 0, 0},
    {"get_cursor", CV, 16, 4, 8, 0, 0, 0, 0, 0, 0},
    {"set_text_style", CV, 17, 4, 8, 0, 0, 0, 0, 0, 0},
    {"buffer_mode", CV, 18, 4, 8, 0, 0, 0, 0, 0, 0},
    {"output_stream", CV, 19, 3, 8, 0, 0, 0, 0, 0, 0},
    {"input_stream", CV, 20, 3, 8, 0, 0, 0, 0, 0, 0},
    {"sound_effect", CV, 21, 3, 8, 0, 0, 0, 0, 0, 0},
    {"read_char", CV, 22, 4, 8, 1, 0, 0, 0, 0, 0},
    {"scan_table", CV, 23, 4, 8, 1, 1, 0, 0, 0, G_COND},
    {"not", CV, 24, 5, 8, 1, 0, 0, 0, 0, 0},
    {"call_vn", CV, 25, 5, 8, 0, 0, 0, 0, RC, G_CALL},
    {"call_vn2", CV, 26, 5, 8, 0, 0, 0, 0, RC, G_CALL},
    {"tokenise", CV, 27, 5, 8, 0, 0, 0, 0, 0, 0},
    {"encode_text", CV, 28, 5, 8, 0, 0, 0, 0, 0, 0},
    {"copy_table", CV, 29, 5, 8, 0, 0, 0, 0, 0, 0},
    {"print_table", CV, 30, 5, 8, 0, 0, 0, 0, 0, 0},
    {"check_arg_count", CV, 31, 5, 8, 0, 1, 0, 0, 0, G_COND},
    /* EXT */
    {"save", CE, 0, 5, 8, 1, 0, 0, 0, 0, 0},
    {"restore", CE, 1, 5, 8, 1, 0, 0, 0, 0, 0},
    {"log_shift", CE, 2, 5, 8, 1, 0, 0, 0, 0, 0},
    {"art_shift", CE, 3, 5, 8, 1, 0, 0, 0, 0, 0},
    {"set_font", CE, 4, 5, 8, 1, 0, 0, 0, 0, 0},
    {"draw_picture", CE, 5, 6, 6, 0, 0, 0, 0, 0, 0},
    {"picture_data", CE, 6, 6, 6, 0, 1, 0, 0, 0, G_COND},
    {"erase_picture", CE, 7, 6, 6, 0, 0, 0, 0, 0, 0},
    {"set_margins", CE, 8, 6, 6, 0, 0, 0, 0, 0, 0},
    {"save_undo", CE, 9, 5, 8, 1, 0, 0, 0, 0, 0},
    {"restore_undo", CE, 10, 5, 8, 1, 0, 0, 0, 0, 0},
    {"print_unicode", CE, 11, 5, 8, 0, 0, 0, 0, 0, 0},
    {"check_unicode", CE, 12, 5, 8, 1, 0, 0, 0, 0, 0},
    {"set_true_colour", CE, 13, 5, 8, 0, 0, 0, 0, 0, 0},
    {"move_window", CE, 16, 6, 6, 0, 0, 0, 0, 0, 0},
    {"window_size", CE, 17, 6, 6, 0, 0, 0, 0, 0, 0},
    {"window_style", CE, 18, 6, 6, 0, 0, 0, 0, 0, 0},
    {"get_wind_prop", CE, 19, 6, 6, 1, 0, 0, 0, 0, 0},
    {"scroll_window", CE, 20, 6, 6, 0, 0, 0, 0, 0, 0},
    {"pop_stack", CE, 21, 6, 6, 0, 0, 0, 0, 0, 0},
    {"read_mouse", CE, 22, 6, 6, 0, 0, 0, 0, 0, 0},
    {"mouse_window", CE, 23, 6, 6, 0, 0, 0, 0, 0, 0},
    {"push_stack", CE, 24, 6, 6, 0, 1, 0, 0, 0, G_COND},
    {"put_wind_prop", CE, 25, 6, 6, 0, 0, 0, 0, 0, 0},
    {"print_form", CE, 26, 6, 6, 0, 0, 0, 0, 0, 0},
    {"make_menu", CE, 27, 6, 6, 0, 1, 0, 0, 0, G_COND},
    {"picture_table", CE, 28, 6, 6, 0, 0, 0, 0, 0, 0},
    {"buffer_screen", CE, 29, 6, 6, 1, 0, 0, 0, 0, 0},
};

const uint32_t xxbyte_zm_op_count = (uint32_t)(sizeof(xxbyte_zm_ops) / sizeof(xxbyte_zm_ops[0]));

uint32_t xxbyte_zm_lookup(uint32_t version, uint32_t op_class, uint32_t number)
{
    uint32_t i;
    for (i = 1; i < xxbyte_zm_op_count; ++i) {
        const xxbyte_zm_op *o = &xxbyte_zm_ops[i];
        if (o->op_class == op_class && o->number == number && version >= o->min_version && version <= o->max_version) return i;
    }
    return 0;
}

/* Z-characters 6-31 of the alphabets; A2 position 6 (index 0) is the ZSCII
 * escape and, from version 2 on, position 7 the newline (written '\n'). */
const char xxbyte_zm_alphabet_v1[3][27] = {
    "abcdefghijklmnopqrstuvwxyz",
    "ABCDEFGHIJKLMNOPQRSTUVWXYZ",
    " 0123456789.,!?_#'\"/\\<-:()",
};
const char xxbyte_zm_alphabet[3][27] = {
    "abcdefghijklmnopqrstuvwxyz",
    "ABCDEFGHIJKLMNOPQRSTUVWXYZ",
    " \n0123456789.,!?_#'\"/\\-:()",
};

#endif
