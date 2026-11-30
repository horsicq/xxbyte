# Python foundations

P2 adds `xxbyte_python_open_pyc_bounded` and `xxbyte_python_reader_limits`.
Optional absolute budgets bound nodes, child slots, unique code objects,
references, nesting, container counts, text/byte payloads and long digits before
allocation. Mandatory limits must be nonzero; the four payload/item limits use
zero for the existing input-relative policy. Exceeding a budget returns the new
additive status `XXBYTE_STATUS_LIMIT_REACHED`. Existing opens retain their
previous behavior. Capacity growth stays below twice the configured count
limits, with a minimum initial capacity of 64 slots. xxdecompiler uses this
entry point before constructing its separate legacy method projection.

The public contracts are in `include/xxbyte/xxbyte_python.h`. Existing file opens,
the `dis` walk, selection, resolvers and raw formatting keep their behavior.
The new stack, positions and strict validation interfaces target CPython wordcode,
3.6 through 3.14. They add no support for older releases.

## Typed objects and immutable views

Open a pyc or marshal stream, then obtain its root with `xxbyte_python_root_object`.
Object handles are node indexes plus one. Zero is invalid. Shared references and
cycles point to the original handle. Six singleton nodes exist even when unused;
their span is empty until first encountered. A shared object's span describes its
first encoding, including its original FLAG_REF bit, rather than a later reference.

`object_info` returns the kind, flags, count, full encoding and payload spans,
small-integer value, float/complex values and IEEE bits. Text float kinds remain
distinguishable from binary ones; HAS_FLOAT is absent for invalid text accepted by
the lenient reader. Binary NaN payloads and negative zero retain their exact bits.
HAS_INT64 indicates a checked conversion; arbitrary long values remain available
as little-endian base-32768 digits. Non-normalized longs are not silently normalized.
`string_bytes` returns an explicitly bounded borrowed subspan without a terminator.
Container children and dict key/value pairs retain stream order.

`get_code_view` uses a legacy walk index. `object_code_view` uses identity and also
reaches code objects inside tuples, lists and other containers outside that walk.
`parsed_code_count`/`parsed_code` enumerate each parsed code object once in marshal
completion order. This enumeration is separate from the existing preorder walk,
which repeats shared code objects and follows only direct constant slots.

A code view has metadata, a handle for every object member, and borrowed code,
line-table and exception-table bytes. Absent members have handle zero. Code counts
and flags live in metadata; 3.11+ localsplus names/kinds are separate members from
the pre-3.11 varnames/cellvars/freevars fields. All views, handles and pointers are
valid until file close, and the caller must keep the original input unchanged and
alive. None of these accessors allocate or consult mutable selection. Concurrent
readers may use separate views without selecting a code object.

## Stack and positions

`stack_effect(mode, instruction, jump, info)` gives the net change and the deepest
stack slot read for one edge. It matches `dis.stack_effect` accounting, including
the 3.11 PRECALL/CALL split. It does not fold calls or interpret NULL markers.
Collection updates include the container below popped items in minimum_depth.
COPY, SWAP, ROT and DUP expose a symbolic permutation and width; `stack_source`
maps a top-numbered output slot to its input slot without allocating a map.
Legacy finally effects follow the compiler's worst-case exception-stack accounting;
the decompiler must model dynamic unwind state separately.

Base instructions are covered for each release; runtime specializations and
instrumented instructions fail explicitly. Zero COPY/SWAP/ROT_N depths fail. Counts
whose mathematical net effect exceeds the C-int range fail rather than reproduce
old interpreters' overflow (for example BUILD_MAP INT_MAX returning +3).

Positions are decoded once per call over the whole code object, with no allocation.
Query capacity zero for a count, allocate a caller-owned buffer, then fill it. Short
buffers receive a prefix and the total count. Failures set count to zero and any
partially written entries must be ignored. Ranges use byte offsets and -1 for
absent fields. Legacy lnotab deltas are signed, including -128. The 3.10 format has
no end lines or columns. From 3.11, expanding each range over two-byte units gives
`co_positions()`. Equal adjacent lines may have distinct column ranges; the oracle
checks `co_lines()` by complete code-unit coverage, independent of range grouping.
Malformed varints, arithmetic overflow, missing bytes and incomplete modern code
coverage fail. Position access through a view does not depend on the file's walk.

## Strict structural validation

`validate_code` accepts a walk index; `validate_object_code` accepts a handle.
It checks code-member and name-element types, count relationships, supported flags,
localsplus kind bits and ordering, opcode/operand validity, table indexes, zeroed
caches, merged instruction boundaries and jump targets, complete exception varints,
entry markers, ranges, boundary alignment, handler depth and complete positions.
Diagnostics carry a distinct Python validation status, code member, offset and
static English message. Runtime-specialized EXTENDED_ARG prefixes are checked too.
3.13 closure creation may LOAD_FAST a cell/free slot; inlined comprehensions from
3.12 may MAKE_CELL in a saved free slot. These compiler forms are allowed.

`validate_file` separately enforces the caller's trailing-data policy and rejects
a truncated legacy walk. Embedded marshal callers may allow trailing bytes. Code
validation does not perform stack dataflow, exception protocol recovery, Unicode
identifier validation, literal representability or source generation. These remain
decompiler responsibilities. Run file validation and validate every unique parsed
code handle before attempting structured decompilation.

Default limits: 16 MiB code/line/exception table, 1,048,576 table entries and stack
slots, 8,388,608 instructions. Custom limits must all be nonzero. Validation allocates
one boundary byte per code unit plus a sentinel and frees it before returning. Work
is linear in code, tables and fields under those limits. The existing input-relative
marshal allocation bounds, 500-object nesting limit and bounded walk stay in place.

## Verification

With tests enabled, `xxbyte_python_foundations_unit` exercises typed graph access,
cycles/references, hostile marshal data, immutable views, structural refusals,
permutations and all three position formats. The existing Python suite also stays
enabled, including pre-wordcode release regressions.

Set `XXBYTE_PYTHON_INTERPRETERS` to a semicolon-separated executable list to register
one full standard-library CTest gate per interpreter. An empty value uses
`XXDECOMPILER_PYTHON_INTERPRETERS`. `XXBYTE_PYTHON_FIXTURES` optionally identifies the
matching MIT fixture tree; its default is the sibling decompiler's compiled tree.

Each interpreter runs with `-I -B`, compiles every installed standard-library `.py`
source with `dont_inherit=True`, optimization 0, and never imports or executes it.
The driver only parses marshal data. Tests include the matching checked-in fixtures,
all recursively nested code objects, both jump effects for every decoded instruction,
prefix/cache accounting, all code-unit lines and all available position tuples.
Additional probes cover base opcodes at varied arguments, including EXTENDED_ARG
boundaries and explicit malformed/overflow refusals. Syntax failures in installed
test-data sources are named in the JSON report and never counted as verified code.
The JSON includes hashes of every input, interpreter/version/magic, counts, failures
and elapsed time. Each driver response has a 60-second timeout; CTest has 30 minutes.

CPython 3.10 through 3.13 are checked here. The 3.6-3.9 and 3.14 rules have synthetic
semantic tests but are **not checked against an interpreter**. They need matching
interpreter gates before any verified support claim. No upstream GPL implementation,
test harness, fixture pattern or expected output is used to implement these APIs.

## Header dialect identification

`xxbyte_python_dialect_from_header(data, size)` reads at most four bytes and
returns CPYTHON, PYTHON1, PYPY or UNKNOWN. It includes Python 1.0-1.2 magics
that predate CR/LF headers and known PyPy magics. It does not parse marshal,
validate the remaining header or promise decompiler support. Existing header
parsing and release-table acceptance remain unchanged.
