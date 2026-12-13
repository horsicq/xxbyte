# xxbyte

C11 library for disassembling bytecode such as .NET, Java, Python, WebAssembly,
Lua, and Visual Basic 5/6 P-code. Requires xxfclib.

VB exact formatting (`XXBYTE_FORMAT_EXACT`, CLI `--exact`) preserves opcode
aliases, raw float/UI1 fields, numeric pool indices and full procedure extents.
See [VB API](include/xxbyte/xxbyte_vb.h).

[Build](docs/BUILD.md) · [API](include/xxbyte/) · [MIT license](LICENSE)

Python consumers can read the typed marshal graph and immutable code views,
query raw per-edge stack effects, decode complete position tables, and opt in
to structural validation. See [Python foundations](docs/PYTHON.md) for ownership,
limits and the compile-only interpreter gates.

The Python APIs also accept CPython 2.7 variable-length bytecode. END_FINALLY and WITH_CLEANUP require the explicit-state xxbyte_python_py27_cleanup_effect API; see its public header contract.

VB5/VB6 intrinsic event names use separately validated runtime tables
(464/481 event slots; 595/630 ordinal names). Independent operand review covers
368 handlers / 728 mode/slot mappings; 1,151 handlers / 1,568 mappings
remain pending. Five newly completed batches cover frame/index/literal operands,
conditional branches and CopyBytes paths, with 1,808 owned boundary cases and
5,632 truncated prefixes. Catalog round trips and fixed-width leaf agreement are not
complete independent semantic validation. Exact listings preserve procedure
extents; ordinary STOP trimming remains heuristic.
