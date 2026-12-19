# CLAUDE.md

This file provides guidance to Claude Code (claude.ai/code) when working with code in this repository.

## What this is

`crecon` is the C implementation of the recon simulation-results formats. **It implements only the
`wall` format** (read and write); there is no `meld` support. The format specification lives in
`../recon-spec/SPEC.md` plus the normative `../recon-spec/CLARIFICATIONS.md` (github.com/reconformat/recon-spec). Sibling implementations: `../pyrecon` (reference), `../jrecon` (Java).

## Build

CMake (3.20+, presets need 3.25):

```
cmake --preset gcc            # or clang, mingw (Windows), msvc (Windows: Ninja + cl, from a Developer Command Prompt), sanitize (clang ASan+UBSan)
cmake --build --preset gcc
ctest --preset gcc            # the tests below + install-consumer
```

- `CMakeLists.txt` builds one library target `crecon` (alias `crecon::crecon`), static unless
  `BUILD_SHARED_LIBS=ON`. Public functions are marked `CRECON_API` (from the generated
  `crecon_export.h`, `cmake/crecon_export.h.in`, installed beside `crecon.h`); everything else is
  hidden (`C_VISIBILITY_PRESET hidden`, no export-all on crecon), so a shared crecon exports exactly
  the public API. A fetched msgpack-c's DLL still uses `CMAKE_WINDOWS_EXPORT_ALL_SYMBOLS`. Installs a CMake package (`find_package(crecon)`,
  `cmake/creconConfig.cmake.in`, which finds msgpack-c) and a relocatable `crecon.pc`
  (`Requires: msgpack-c`).
- msgpack-c (the C library, 6.x or 7.x, CMake package and target `msgpack-c`) is a public
  dependency: `crecon.h` includes `<msgpack.h>` and its API takes `msgpack_packer`/`msgpack_object`.
  An installed copy is used if found (`CMAKE_PREFIX_PATH`), else 7.0.2 is downloaded and built
  (FetchContent, `CRECON_FETCH_MSGPACK=ON`, hash pinned) and installed alongside crecon. Executables
  and DLLs go to `build/<preset>/bin` so tests find both DLLs.
- Tests in `tests/`, all through the public API only (internal symbols are hidden in a shared
  build), sharing `test.h` (`CHECK`, `CHECK_STATUS`): `apitest.c` (every value type round trip,
  interleaved entries, field replacement, the error codes, walls in memory through `recon_io`,
  a 20000-row wall flushed as it is written), `str8test.c` (names of 32-255 bytes are msgpack
  str 8), `metatest.c` (metadata of every owner and type), `transformtest.c` (grammar,
  `x*s + o`, booleans, integers through aliases, a decimal-comma locale when one exists),
  `fixturetest.c` (recon-spec's wall fixtures, copied byte for byte into `tests/fixtures/` from
  recon-spec a37d51b), and `install-consumer` (`tests/consumer/run.cmake`: installs into the build
  tree, then builds and runs `tests/consumer/main.c` with `find_package(crecon 2)`).
- MinGW's default printf has no `%zu`: the tests define `__USE_MINGW_ANSI_STDIO`.
- Newer gcc (14+) and clang make implicit function declarations and int-to-pointer assignments
  errors: every internal function needs a prototype in `crecon_impl.h`.
- CI (`.github/workflows/ci.yml`): Linux gcc/clang × static/shared (plus a pkg-config build),
  Linux clang ASan+UBSan (leak detection on), Windows MSVC static/shared, Windows MinGW-w64 (MSYS2
  UCRT64). No macOS (free-plan runners never start).
- No local CMake on this machine: `pip install cmake` into a venv works; MinGW gcc/clang/ninja are
  in `C:\Tools\mingw64\bin`. ASan does not work with MinGW, so the sanitizer build is Linux only.

## Architecture

- Public API: `crecon/crecon.h` (2.0). Typed opaque handles (`recon_wall*`, `recon_wall_table*`,
  `recon_wall_object*`, `recon_meta*`, `recon_packed*`); every function returns a `recon_status`
  (`RECON_OK` = 0, negative codes, `recon_status_string`). Nothing is declared up front: tables,
  signals, aliases and objects are growable arrays (`recon_grow`). Handles stay valid until close.
- `crecon_impl.h` - the structs (`struct recon_wall`, `recon_wall_table`, `recon_wall_object`,
  `recon_meta`) and every internal prototype (gcc 14+ and clang make implicit declarations errors).
- `crecon_wall.c` - open/create/finalize/flush/close, the header (written by `pack_header`, read by
  `read_header`: absent, nil and `{}` alike, unknown keys ignored, every value type-checked), and
  entries. Writing: entries go to `wall->buffer`, each with a length placeholder patched at its end
  (`recon_wall_begin_entry`/`_end_entry`); complete entries are written at 64 KiB, on flush and
  on close, never a partial row. Reading: `recon_wall_load` reads every entry once, on first need;
  an incomplete length or entry ends the file (`truncated`), so does an entry that is not exactly
  one usable value (`corrupt`, CLARIFICATIONS 9); each row's msgpack array is filed with its
  table (`table->rows`) and each field entry with its object, so a column read is one pass.
- `crecon_io.c` - `recon_io` (read_at/write_at/close callbacks at absolute offsets) over `FILE*`,
  64-bit offsets (`_fseeki64`/`fseeko`), binary mode. `recon_io_read_alloc` grows its buffer as
  data arrives so a corrupt length cannot allocate gigabytes.
- `crecon_table.c` - signals/aliases (one namespace; an alias's base must be a signal), rows
  (`begin_row`/`write_*`/`end_row`, `cancel_row`, `write_row_*`), column reads into the caller's
  array (`RECON_BUFFER_TOO_SMALL` gives the size needed), conversions, `column_type`.
- `crecon_object.c` - field entries (pending fields packed in the object until `end_fields`),
  reading applies entries in file order, a later value replacing an earlier one.
- `crecon_meta.c` - one `recon_meta` per wall, table, object, and (made on first use) variable.
  Writing: packed key/value pairs, refused with `RECON_ALREADY_FINALIZED` once the header is
  written (the first row or field entry does that). Reading: the header's map. Getters only read,
  setters only write (`RECON_WRONG_MODE` otherwise).
- `crecon_transform.c` - transform strings: own grammar check, numbers parsed and written with
  the locale's decimal point swapped for `.`, `x*s + o`, booleans unchanged by aff; an invalid
  transform makes only that alias unreadable (`RECON_INVALID_TRANSFORM`).
- `crecon_util.c` - status and version strings, `recon_packed` (build any msgpack value with
  msgpack-c's packer), exact key matching (`recon_key_is`), big-endian lengths.
- msgpack-c usage: strings are `msgpack_pack_str`/`_body` and `via.str`; doubles are read from
  `MSGPACK_OBJECT_FLOAT64` and `FLOAT32` (`via.f64`); `msgpack_unpack_next` returns
  `MSGPACK_UNPACK_SUCCESS` (2) on success and a negative value on error, so compare, don't test truth.
- Ownership: the wall frees everything at close, also when open fails part way, and calls the
  io's close. Values given to `write_value`/`set_value` are copied. Strings, metadata and values
  read from a wall point into it and last until close.

## History

C1 fixed what stopped the round-trip test (flush overwrote the header, text-mode fopen, rows never
read). C3 rewrote the reading side and objects: `get_row_*` always failed (a switch fell through),
`get_signal_int` was declared but defined as `_integer`, field entries kept only their first field,
fields read from a file could not be accessed, integer and double fields were written as strings,
affine was `(x + o)*s`, `""` transforms were written, the header reader rejected unknown keys and
read an absent `als` uninitialised, tables could not have zero signals, `recon_wall_open` used
`"ab+"` (creating missing files), rows written before finalize were counted as header, and most
reads, ownership and leaks were unchecked. C4 made the API 2.0 (breaking, decision D5): typed
handles, no up-front counts, int64/uint64/float/bool/nil/any-value writers and readers, column
reads into the caller's array, `recon_io` callbacks, status strings, exported symbols marked, and
rows indexed once instead of rescanning every entry per read.

The work plan for modernising all implementations is in `../PLAN.md`.
