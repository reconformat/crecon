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
  makes the DLL. `crecon.h` includes `msgpack.h`, so the msgpack headers are installed beside it
  (`include/crecon/`) and that directory is the public include path. Installs a CMake package
  (`find_package(crecon)`, `cmake/creconConfig.cmake.in`) and `crecon.pc`.
- Tests in `tests/`: `wallwritetest.c` (white-box, includes `crecon_impl.h`; writes `test.wll`,
  reads it back, exits non-zero on any `%TEST_FAILED%`), and `install-consumer`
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
- `msgpack/`, `objectc.c`, `unpack.c`, `zone.c`, `vrefbuffer.c`, `version.c` - **vendored
  msgpack-c 0.5.6** (2013, pre-str/bin spec: packs strings as `raw`, cannot decode `str8` (0xd9)
  written by modern msgpack libraries).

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
