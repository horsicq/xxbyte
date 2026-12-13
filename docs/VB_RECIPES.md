# VB P-code encoding recipes

`xxbyte_vb_get_recipe(mode, opcode, &recipe)` returns immutable name/layout
strings and numeric metadata from the same tables the decoder uses. API version
is `XXBYTE_VB_RECIPE_API == 1`. Modes 0/6 select VB6, mode 5 selects VB5.
Opcodes are 00..FA or FB00..FFFF; undefined cells fail and clear the result.
This exposes the existing catalog; it is not evidence of an independent handler audit.

Each layout character denotes one little-endian field:

| Code | Field |
|---|---|
| a | signed16 frame offset |
| c, i, v | uint16 constant index, import index, vtable byte offset |
| t | uint16 Redim type; FFFF is immediate; VB6 also uses immediate with the following FADF flags' 0x80 bit, otherwise constant index |
| l | uint16 procedure-relative target |
| e | OnErrorGoto target; 0/FFFE/FFFF are immediate states |
| r | Resume target; FFFE/FFFF are immediate states |
| m, n | uint16 member offset or count/size/flags |
| M | signed16 member offset |
| b, B | uint8 immediate, signed8 literal |
| w | signed16 literal |
| u | uint16 storage, low byte semantic literal; raw word in operand.extra |
| d, D | signed32 literal, uint32 immediate |
| f, F | IEEE binary32/binary64 bits |
| y, Y | signed64/signed32 currency in units of 1/10000 |
| x | uint8 list data |

A layout `*fields:entry` stores a uint16 byte count after the opcode, followed by
fixed fields and repeated entries. The count includes the fixed fields, excludes
the opcode and count word, and must be divisible by the entry width after fixed
fields. Frame lists require positive even counts below 0x8000; branch lists
allow zero and require even counts below 0x8000. Byte lists allow up to 65535.
The largest prefixed instruction is 65539 bytes. Fixed `recipe.size` is zero
for these layouts. `xxbyte_vb_list_entry` reads lazy entries while the original
instruction buffer remains alive.

`XXBYTE_FORMAT_EXACT` appends `.opHH` or `.opHHHH` to every VB mnemonic,
prints all float fields as `bits32(0xXXXXXXXX)`/`bits64(0xXXXXXXXXXXXXXXXX)`
and UI1 as `bits16(0xXXXX)`, and disables resolver substitution. Currency
remains an exact decimal. The equivalent listing flag is `XXBYTE_LISTING_EXACT`;
CLI `--exact` forwards it. Container listings retain the full `proc_size`, including
bytes normally trimmed after STOP. This flag currently has no effect on other
families. Listing addresses/byte columns can be disabled with `-A -B`.

ParmAry1St uses `aw`: a signed frame reference and signed 16-bit element
index. Both pinned runtimes sign-extend the index before scaling it by 16
and adding it to array data (VB5 RVA103978; VB6 RVAfef44). It is not an
unsigned dimension count. This describes encoding, not array bounds validity.
