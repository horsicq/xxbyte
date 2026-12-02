# xxbyte

C11 library for disassembling bytecode such as .NET, Java, Python, WebAssembly,
and Lua. Requires xxfclib.

[Build](docs/BUILD.md) · [API](include/xxbyte/) · [MIT license](LICENSE)

Python consumers can read the typed marshal graph and immutable code views,
query raw per-edge stack effects, decode complete position tables, and opt in
to structural validation. See [Python foundations](docs/PYTHON.md) for ownership,
limits and the compile-only interpreter gates.

The Python APIs also accept CPython 2.7 variable-length bytecode. END_FINALLY and WITH_CLEANUP require the explicit-state xxbyte_python_py27_cleanup_effect API; see its public header contract.
