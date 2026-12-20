# CLAUDE.md

This file provides guidance to Claude Code (claude.ai/code) when working with code in this repository.

## What this is

`crecon` is the C implementation of the recon simulation-results formats. It reads and writes
the `wall` and `meld` formats (meld reading C5, writing and wall2meld C6). The format specification lives in
`../recon-spec/SPEC.md` plus the normative `../recon-spec/CLARIFICATIONS.md` (github.com/reconformat/recon-spec). Sibling implementations: `../pyrecon` (reference), `../jrecon` (Java).

## Build

CMake (3.20+, presets need 3.25):

```
cmake --preset gcc            # or clang, mingw (Windows), msvc (Windows: Ninja + cl, from a Developer Command Prompt), sanitize (clang ASan+UBSan), fuzz (clang libFuzzer, Linux)
cmake --build --preset gcc
ctest --preset gcc            # the tests below + install-consumer
python ../recon-spec/tools/check.py build/gcc/bin/recon-dump   # every recon-spec fixture
```

On Windows give `check.py` a Windows path to `recon-dump.exe` (`cygpath -w`).

- `CMakeLists.txt` builds one library target `crecon` (alias `crecon::crecon`), static unless
  `BUILD_SHARED_LIBS=ON`. Public functions are marked `CRECON_API` (from the generated
  `crecon_export.h`, `cmake/crecon_export.h.in`, installed beside `crecon.h`); everything else is
  hidden (`C_VISIBILITY_PRESET hidden`, no export-all on crecon), so a shared crecon exports exactly
  the public API. A fetched msgpack-c's DLL still uses `CMAKE_WINDOWS_EXPORT_ALL_SYMBOLS`. Installs a CMake package (`find_package(crecon)`,
  `cmake/creconConfig.cmake.in`, which finds msgpack-c) and a relocatable `crecon.pc`
  (`Requires: msgpack-c`).
- zlib (gzip melds, required since C9 / 2.2): an installed zlib (`find_package(ZLIB)`; a static
  crecon then needs it in `creconConfig.cmake` and `crecon.pc` `Libs`), else zlib 1.3.1's ten
  library sources (no gz* file I/O) downloaded (`CRECON_FETCH_ZLIB`, hash pinned, `SOURCE_SUBDIR`
  pointing nowhere so zlib's own CMakeLists.txt is not used) and compiled into crecon with
  `Z_PREFIX` (symbols renamed `z_*`, hidden like crecon's) and no warnings; its LICENSE is
  installed as `LICENSE.zlib` (the release check requires it on Windows only: Linux runners have
  zlib1g-dev). CI's no-bzip2 job forces the bundled path with `CMAKE_DISABLE_FIND_PACKAGE_ZLIB`.
- bzip2 (bzip2 melds, `CRECON_BZIP2`, default ON): an installed libbz2 (`find_package(BZip2)`;
  a static crecon then needs it in `creconConfig.cmake` and `crecon.pc` `Libs`), else bzip2
  1.0.8's seven library sources downloaded (`CRECON_FETCH_BZIP2`, hash pinned) and compiled into
  crecon with `BZ_NO_STDIO` (crecon defines `bz_internal_error`) and no warnings; its LICENSE is
  installed as `share/doc/crecon/LICENSE.bzip2`. bzlib.h defines `BZ_EXPORT` itself unless
  `BZ_IMPORT`, so its functions are plain declarations on Windows. Without bzip2,
  `CRECON_HAVE_BZIP2` is undefined and bzip2 data is `RECON_UNSUPPORTED`.
- `recon-dump` (`tools/recon-dump.c`, `CRECON_BUILD_TOOLS`): a wall or meld as recon-spec's
  canonical JSON (doubles `%.17g`, a `.0` added to whole ones; invalid UTF-8 replaced per maximal
  invalid part, as Python's "replace"; non-string keys written as Python's json writes them).
  `recon-wall2meld [-z | -j] [-n] [-s] WALL MELD` (`tools/recon-wall2meld.c`; `-z` gzip shuffled,
  `-j` bzip2, `-n` no shuffle).
- `tests/conformance/check_wall2meld.py RECON_SPEC WALL2MELD [DUMP]`: every wall fixture
  converted (plain, `-z`, `-z -n`, `-j`) and read by recon-spec's `reference_reader.py` (needs `pip install
  msgpack`) and recon-dump, against expected.json. pyrecon and tsrecon also read crecon's melds
  (checked by hand when C6 was written).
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
  `fixturetest.c` (recon-spec's wall fixtures, the gzip melds, and
  the `data_only` fixture error-unknown-codec: header opens, data refused), `meldtest.c` (melds built in memory: aliases
  sharing a block, missing data, blocks outside the file or over the header, short columns,
  blocks of the wrong type, invalid transforms, opening failures; unknown comp values, gzip blocks
  built as stored deflate (no zlib in the test) and damaged every way, shuffled float 64/32
  columns of 0/1/20/70000 values, malformed shuffled blocks, unknown and nil filters, filters
  without a string comp; the compressed fixture with and without bzip2, and with a damaged byte), `meldwritetest.c` (every value type, aliases,
  metadata, objects, float 32 storage, compression (2.1 options = gzip, 2.2 options with each
  codec), which columns get shuffled and the shortened, zero-padded header, missing data, a writer stopped before close,
  the errors, a failing io, 20000 x 20 doubles; every meld fixture read and written again and
  every wall fixture converted, compared value for value), all of recon-spec's `fixtures/` copied verbatim into
  `tests/fixtures/` (recon-spec 7e7793b, 23 fixtures; refresh with `cp -r ../recon-spec/fixtures/. tests/fixtures/`), and `install-consumer` (`tests/consumer/run.cmake`: installs into the build
  tree, then builds and runs `tests/consumer/main.c` with `find_package(crecon 2)`).
- Fuzzing (C7): `tests/fuzz/fuzz_read.c` is one target, `-DFUZZ_WALL` or `-DFUZZ_MELD`: open from
  memory, read everything every way (every conversion, rows, metadata, objects); the wall target
  then converts to a meld in memory and reads that back, so it fuzzes the writer too (by input size: uncompressed, gzip shuffled or not,
  bzip2; half float 32). `tests/fuzz/regressions/seed-*.mld` are gzip/shuffle seeds, not crashes. `CRECON_FUZZ` (preset `fuzz`, clang, implies
  `CRECON_SANITIZE`) builds `fuzz-wall`/`fuzz-meld` with libFuzzer, crecon itself with
  `-fsanitize=fuzzer-no-link`. Every build has `fuzz-replay-wall`/`-meld` (`standalone.c`): each
  fixture and `tests/fuzz/regressions/*` whole, cut at every length to 1 KiB and 64 beyond, and
  with bytes changed (fewer for files over 16 KiB / 1 MiB, to stay under ~10 s in Debug). The Fuzz
  workflow (`.github/workflows/fuzz.yml`) runs libFuzzer 2 min/target per push, 30 min weekly,
  with `tests/fuzz/recon.dict`; crashing inputs are uploaded as artifacts. MinGW clang has no
  libFuzzer, so libFuzzer only runs in CI here.
- Releases (C8): `.github/workflows/release.yml` on a `vX.Y.Z` tag (checked against
  `project(VERSION)`): Release build, ctest, `cpack` (TGZ on Linux, ZIP on Windows) for linux-x64
  and windows-x64 (MSVC) x static/shared, a check that each archive has `share/doc/crecon/`
  `LICENSE`, `LICENSE.msgpack-c`, `NOTICE.msgpack-c`, `LICENSE.bzip2`, then a draft GitHub release
  with SHA256SUMS. Pull requests touching packaging build the archives only. `ports/crecon` is a
  vcpkg overlay port (`version` must equal `project(VERSION)`, checked in CI; `SHA512` is the tag's
  source tarball hash, so a version bump sets `SHA512 0` until the new tag exists, then a follow-up
  sets the hash: v2.2.0 was released 2026-12-20, the first published 2.x); CI's `vcpkg` job installs it from the checkout (`CRECON_SOURCE_DIR`) and builds
  `tests/consumer` with vcpkg's toolchain.
- Licence headers: files derived from the 2014-2015 code (`crecon.h`, `crecon_impl.h`,
  `crecon_wall.c`, `crecon_transform.c`, `crecon_util.c`, and C4's rewrites `crecon_meta.c`,
  `crecon_object.c`, `crecon_table.c`, `tests/apitest.c`) name CyDesign Limited then CAE Tech
  Limited; files new in 2026 name CAE Tech Limited; all say `SPDX-License-Identifier: MIT`. New
  files get the CAE header.
- MinGW's default printf has no `%zu`: the tests define `__USE_MINGW_ANSI_STDIO`.
- Newer gcc (14+) and clang make implicit function declarations and int-to-pointer assignments
  errors: every internal function needs a prototype in `crecon_impl.h`.
- CI (`.github/workflows/ci.yml`): Linux gcc/clang × static/shared (plus a pkg-config build),
  installed msgpack-c, libbz2 and zlib (no downloads), no bzip2 with bundled zlib, recon-spec's `check.py` (pinned to
  7e7793b) against an ASan+UBSan `recon-dump` plus `check_wall2meld.py`, Linux clang ASan+UBSan (leak detection on), the vcpkg port, Windows MSVC static/shared, Windows
  MinGW-w64 (MSYS2 UCRT64); `fuzz.yml` (libFuzzer) and `release.yml` (archives) beside it. No macOS
  (free-plan runners never start).
- No local CMake on this machine: `pip install cmake` into a venv works; MinGW gcc/clang/ninja are
  in `C:\Tools\mingw64\bin`. ASan does not work with MinGW, so the sanitizer build is Linux only.

## Architecture

- Public API: `crecon/crecon.h` (2.2). Typed opaque handles (`recon_wall*`, `recon_wall_table*`, `recon_meld*`,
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
  array (`RECON_BUFFER_TOO_SMALL` gives the size needed) through `crecon_column.c`.
- `crecon_object.c` - field entries (pending fields packed in the object until `end_fields`),
  reading applies entries in file order, a later value replacing an earlier one.
- `crecon_meld.c` - meld reading. Open reads the 18 fixed bytes and the header only, and builds
  tables (`vars` order; every var needs a `toff` map, 5.3.2) and objects; `i`/`l` that are not
  unsigned integers mark the data missing (6.4, `RECON_MISSING_DATA` on read). Blocks are read on
  first use by `load_block`, checked to lie after the header (1.3.3), decompressed by `comp`
  (`recon_codec`: absent/false/nil none, true bzip2, "gzip"; anything else `RECON_CODEC_UNKNOWN`,
  data `RECON_UNSUPPORTED`, 7.5), unshuffled if toff's `f` is "shuffle" (only with a string comp,
  else `RECON_DESERIALIZATION_ERROR`; any other `f` makes that variable `RECON_UNSUPPORTED` and is
  skipped by `n_rows`), unpacked, and kept in `meld->blocks` keyed by offset, length and filter,
  so aliases reuse their signal's.
  A column must be an array of the table's row count (the first variable with data); an object a
  map. `recon_meta.wall` is NULL for meld metadata (read only).
- `crecon_meldwrite.c` - meld writing, on the same `recon_meld` handle (`reading` false; reads
  refused with `RECON_WRONG_MODE`, `load_block` checks). Declarations are `recon_meld_table`
  variables in declaration order, an alias holding its signal's index (`signal`, -1 for a
  signal). The header (`pack_header`) is written at finalize with a 9-byte placeholder for each
  `i`/`l` (fixstr `"????????"`) and rewritten at close (`recon_meld_finish`, from
  `recon_meld_close`) with 9-byte uint 64s: no 4 GiB limit, and a stopped writer leaves
  placeholders (6.4). With gzip + shuffle the first header gives every variable `"f": "shuffle"`
  and the rewrite drops it from columns not shuffled (an alias follows its signal), so the header
  shrinks and the gap is zeroed (6.2, 6.3); otherwise it keeps its length. Blocks are appended at
  `meld->end` as written (`write_block`: shuffled when the column is all float 64 or all float 32,
  then gzip or bzip2 by `codec`); the first write error is kept in `failed` and returned by every
  later write. `single` packs doubles as float 32 (also inside values, `recon_pack_value`).
  `recon_wall_to_meld` declares objects then tables, finalizes, writes objects then columns
  (`read_value` -> `write_value`, so types are kept); aliases with invalid transforms are skipped.
- `crecon_column.c` - `recon_column` (a wall column: a value index into each row; a meld column:
  one array) and the conversions every `read_*` and `column_type` uses, for walls and melds alike.
- `crecon_codec.c` - `recon_gunzip` (every member; output grown from gzip's ISIZE as a guess,
  never past 1032x the input + 4 KiB, deflate's maximum, else a deserialization error),
  `recon_gzip` (one member, OS 255, no time: identical bytes on every platform), and
  `recon_shuffle`/`recon_unshuffle` (the array header must agree exactly with the bytes after it;
  nothing is allocated from a declared size).
  2.2's API: `recon_codec`, `recon_supports_codec`, `recon_meld_codec`, and
  `recon_meld_write_options` {codec, shuffle, single} (a new struct, so 2.1 binaries passing the
  2-byte `recon_meld_options` keep working) with `_init` (gzip, shuffle, float 64),
  `recon_meld_create_ex`/`_create_io_ex`, `recon_wall2meld_ex`; 2.1's `compress` maps to gzip +
  shuffle.
- `crecon_bzip2.c` - `recon_bunzip2`: every concatenated stream in a block, output grown as
  needed, fed in `unsigned int` chunks; anything not complete bzip2 is a deserialization error.
- `crecon_meta.c` - one `recon_meta` per wall, meld, table, object, and (made on first use) variable.
  Writing: packed key/value pairs, refused with `RECON_ALREADY_FINALIZED` once the header is
  written (the first row or field entry does that). Reading: the header's map. Getters only read,
  setters only write (`RECON_WRONG_MODE` otherwise).
- `crecon_transform.c` - transform strings: own grammar check, numbers parsed and written with
  the locale's decimal point swapped for `.`, `x*s + o`, booleans unchanged by aff; an invalid
  transform makes only that alias unreadable (`RECON_INVALID_TRANSFORM`).
- `crecon_util.c` - status and version strings, `recon_packed` (build any msgpack value with
  msgpack-c's packer), exact key matching (`recon_key_is`), big-endian lengths, and `recon_index`:
  an open-addressing name index over an array the caller owns (slots hold position + 1; a key's
  first item wins, as a linear search's would). It indexes wall signals and aliases, meld
  variables (read and write), the meld block cache (key: offset and length), and the header maps
  searched per variable (meld `toff` while opening; `vmeta` on first use, walls and melds). Before
  it, reading a meld of 5,900 variables spent seconds in linear searches (C7's fuzz target found
  it).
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
rows indexed once instead of rescanning every entry per read. C5 (2.1, additive) added the meld
reader, bzip2, `recon-dump` and recon-spec's conformance check (all 20 fixtures). C6 added the
meld writer, `recon_wall_to_meld`/`recon_wall2meld` and `recon-wall2meld` (still 2.1, unreleased).
C7 added the fuzz targets and replay tests, and the name index (fuzzing found the linear
searches); bzip2 blocks are compressed with a block size fitted to them. C8 added licence
headers, installed third-party licences, release archives and the vcpkg overlay port. C9 (2.2,
recon-spec's amended section 7) added gzip (zlib required) and the shuffle filter, and fixed
melds whose `comp` names another codec being read as uncompressed (they are now refused).

The work plan for modernising all implementations is in `../PLAN.md`.
