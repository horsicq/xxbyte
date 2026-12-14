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
(464/481 event slots; 595/630 ordinal names). Operand review covers all 2,296 mode/slot mappings and 1,519 handler entries
for the pinned VB5/VB6 DLLs, with zero pending or undecidable mappings. V33
completion explicitly assumes that runtime-computed buffers do not overwrite
callee-saved register slots or return addresses unless derived from those slots;
this is a frame-safety assumption, not a proved memory-safety property.
Reviewed fixed fixtures cover 1,980 mappings / 7,920 boundary vectors and 20,384 truncated prefixes;
40 variable mappings retain separate proofs. Q2 hardens import membership and nested pointer extents
and preserves complete UTF16 member names. Q3 corrects ParmAry1St's second word
to a signed element index in both modes. Catalog round trips are shared-decoder checks, distinct from the
runtime-derived reviews. No DLL execution or compiler-produced procedure
coverage is claimed. Exact listings preserve procedure
extents; ordinary STOP trimming remains heuristic.
