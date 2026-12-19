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
ctest --preset gcc            # wallwritetest + install-consumer
```

- `CMakeLists.txt` builds one library target `crecon` (alias `crecon::crecon`), static unless
  `BUILD_SHARED_LIBS=ON`. There are no export annotations, so `CMAKE_WINDOWS_EXPORT_ALL_SYMBOLS`
  makes the DLL (and a fetched msgpack-c's). Installs a CMake package (`find_package(crecon)`,
  `cmake/creconConfig.cmake.in`, which finds msgpack-c) and a relocatable `crecon.pc`
  (`Requires: msgpack-c`).
- msgpack-c (the C library, 6.x or 7.x, CMake package and target `msgpack-c`) is a public
  dependency: `crecon.h` includes `<msgpack.h>` and its API takes `msgpack_packer`/`msgpack_object`.
  An installed copy is used if found (`CMAKE_PREFIX_PATH`), else 7.0.2 is downloaded and built
  (FetchContent, `CRECON_FETCH_MSGPACK=ON`, hash pinned) and installed alongside crecon. Executables
  and DLLs go to `build/<preset>/bin` so tests find both DLLs.
- Tests in `tests/`: `wallwritetest.c` (white-box, includes `crecon_impl.h`; writes `test.wll`,
  reads it back, exits non-zero on any `%TEST_FAILED%`), `str8test.c` (names of 32-255 bytes are
  written and read as msgpack str 8), and `install-consumer`
  (`tests/consumer/run.cmake`: installs into the build tree, then builds and runs
  `tests/consumer/main.c` with `find_package`).
- Newer gcc (14+) and clang make implicit function declarations and int-to-pointer assignments
  errors: every internal function needs a prototype in `crecon_impl.h`.
- CI (`.github/workflows/ci.yml`): Linux gcc/clang × static/shared (plus a pkg-config build),
  Linux clang ASan+UBSan (leak detection off until C3 fixes ownership: rows read back, mobj
  buffers and transform strings are never freed), Windows MSVC static/shared, Windows MinGW-w64 (MSYS2
  UCRT64). No macOS (free-plan runners never start).
- No local CMake on this machine: `pip install cmake` into a venv works; MinGW gcc/clang/ninja are
  in `C:\Tools\mingw64\bin`. ASan does not work with MinGW, so the sanitizer build is Linux only.

## Architecture

- Public API: `crecon/crecon.h`. Opaque `void*` handles (`recon_wall`, `recon_wall_table`,
  `recon_wall_object`, ...); every function returns a `recon_status` (`RECON_OK` = 0, negative codes).
- `crecon_impl.h` - internal structs (`wall_file`, `wall_table`, `wall_object`, row buffer).
- `crecon_wall.c` - open/create/finalize/flush/close, header pack and parse.
  `recon_wall_create` takes the number of tables and objects up front;
  `recon_wall_add_table` takes the number of signals and aliases up front.
- `crecon_wall_table.c`, `crecon_wall_table_row.c` - signal/alias definition, row writing
  (`start_row` / `row_add_*` / `end_row`), reading columns back by scanning entries.
- `crecon_wall_object.c` - object field entries and nested msgpack objects ("mobj" helpers).
- `crecon_transform.c` - transform strings and their application.
- `crecon_util.c` - big-endian lengths, `recon_util_key_is` (exact key match: the key must be a
  msgpack str), `recon_util_sbuffer_overwrite` (patches an entry's length prefix in place).
- msgpack-c usage: strings are `msgpack_pack_str`/`_body` and `via.str`; doubles are read from
  `MSGPACK_OBJECT_FLOAT64` and `FLOAT32` (`via.f64`); `msgpack_unpack_next` returns
  `MSGPACK_UNPACK_SUCCESS` (2) on success and a negative value on error, so compare, don't test truth.
  The vendored msgpack-c 0.5.6 was removed in C2 (it wrote strings as raw and could not read str 8).

## Known defects

Fixed in C1 because they stopped the round-trip test: `recon_wall_flush` seeked to the start of
the file before writing (every flush overwrote the header), `recon_wall_create` opened the file in
text mode (`\n` became `\r\n` on Windows), `wall_file.nrows` was a `size_t` tested `< 0` (rows
were never read), `recon_wall_visit_rows` rewound after every entry, the row buffer was allocated
`sizeof(pointer)` bytes, and `wall_file` was not zero-initialised (closing a wall with no objects
freed a garbage pointer). Still open (C3):

- `recon_wall_add_meta_double/int/string` are declared but not implemented; `fmeta`, `tmeta` and
  `vmeta` are always written as empty maps.
- `recon_transform_apply_double` applies affine as `(x + o) * s`; the spec says `x * s + o`.
- `RECON_TRUE` / `RECON_FALSE` macros include a trailing `;`.
- Header keys are matched with `memcmp(key, "...", key_size)`, i.e. by prefix of the key.

The work plan for modernising all implementations is in `../PLAN.md`.
