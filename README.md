crecon
======

Web and network friendly simulation data formats, C interface.

Implementation Copyright (c) 2014-2015 CyDesign Limited and Copyright (c) 2026 CAE Tech Limited,
MIT licence (see below).

See also:
* Specification and conformance fixtures: https://github.com/reconformat/recon-spec
* Python interface: https://github.com/reconformat/pyrecon
* Java interface: https://github.com/reconformat/jrecon
* TypeScript interface: https://github.com/reconformat/tsrecon


## Getting it

- **Release archives** (GitHub releases): Linux x64 and Windows x64 (MSVC), each static or
  shared, with the headers, the CMake package and `crecon.pc`, msgpack-c, the two tools and every
  licence. The Linux archives are built on the current Ubuntu LTS runner (its glibc or newer).
- **vcpkg**: `ports/crecon` is an overlay port (`vcpkg install crecon --overlay-ports=ports`,
  with msgpack-c, zlib and bzip2 from vcpkg); it builds a release by its tag, or this checkout when
  `CRECON_SOURCE_DIR` is set and kept (`VCPKG_KEEP_ENV_VARS=CRECON_SOURCE_DIR`).
- **From source**, below.

## Building

crecon builds with CMake 3.20 or later (presets need 3.25) on Linux and Windows, with gcc, clang,
MinGW-w64 or MSVC. It reads and writes the `wall` and `meld` formats, and converts walls to
melds.
It depends on [msgpack-c](https://github.com/msgpack/msgpack-c) 6 or 7 (the C library): an
installed copy is used if CMake finds one (set `CMAKE_PREFIX_PATH`), otherwise msgpack-c 7.0.2 is
downloaded, built and installed with crecon (`-DCRECON_FETCH_MSGPACK=OFF` to forbid that).
It also needs [zlib](https://zlib.net), for gzip melds: an installed zlib is used if CMake finds
one, otherwise zlib 1.3.1's library sources are downloaded and compiled into crecon, their symbols
renamed (`Z_PREFIX`) and hidden (`-DCRECON_FETCH_ZLIB=OFF` to forbid that).
bzip2 melds (the older codec) need bzip2: an installed libbz2 is used if CMake finds one, otherwise
bzip2 1.0.8's library sources are downloaded and compiled into crecon (`-DCRECON_FETCH_BZIP2=OFF`
to forbid that; `-DCRECON_BZIP2=OFF` builds without bzip2, and bzip2 melds' data is then refused
with `RECON_UNSUPPORTED`, though their names and metadata still read).

```
cmake --preset gcc          # or clang, mingw, msvc; add -DBUILD_SHARED_LIBS=ON for a shared library
cmake --build --preset gcc
ctest --preset gcc
cmake --install build/gcc --prefix /usr/local
```

`cmake --preset sanitize` builds with AddressSanitizer and UndefinedBehaviorSanitizer (clang).
`cmake --preset fuzz` (clang with libFuzzer, Linux) builds the fuzz targets `fuzz-wall` and
`fuzz-meld` (`tests/fuzz`): run one on a directory of seed files, e.g. `build/fuzz/bin/fuzz-wall
corpus -dict=tests/fuzz/recon.dict`. Every other build replays them over the fixtures and
`tests/fuzz/regressions` as the `fuzz-replay-*` tests; a crash's input belongs in
`tests/fuzz/regressions` with its fix.
Without presets: `cmake -S . -B build && cmake --build build && ctest --test-dir build`.

Once installed, use it from CMake:

```cmake
find_package(crecon 2 REQUIRED)
target_link_libraries(app PRIVATE crecon::crecon)
```

or with pkg-config: `cc app.c $(pkg-config --cflags --libs crecon)`. (`crecon.pc` can be moved with the install,
but a msgpack-c built by crecon writes its install prefix into `msgpack-c.pc`: for pkg-config, set
`CMAKE_INSTALL_PREFIX` when configuring rather than `cmake --install --prefix`.)

The format is specified in [recon-spec](https://github.com/reconformat/recon-spec).

## Using it

The API is `crecon.h`. Every function returns a `recon_status` (`RECON_OK`, or a negative code
that `recon_status_string` describes). Declare tables, signals, aliases, objects and metadata
first; the first row or field entry writes the header, after which nothing more can be declared.

```c
#include <crecon.h>

recon_wall* wall;
recon_wall_table* table;
recon_meta* meta;
recon_wall_create("run.wll", &wall);
recon_wall_add_table(wall, "run", &table);
recon_wall_table_add_signal(table, "time");
recon_wall_table_add_signal(table, "x");
recon_wall_table_add_alias(table, "x_mm", "x", "aff(1000,0)");   /* x*1000 + 0 */
recon_wall_table_variable_meta(table, "x", &meta);
recon_meta_set_string(meta, "units", "m");
for (int i = 0; i < 100; i++) {
    double row[2] = {0.01 * i, 0.5 * i};
    recon_wall_table_write_row_double(table, row, 2);
}
recon_wall_close(wall);

size_t n;
recon_wall_open("run.wll", &wall);
recon_wall_find_table(wall, "run", &table);
recon_wall_table_n_rows(table, &n);
double* x_mm = malloc(n * sizeof (double));
recon_wall_table_read_double(table, "x_mm", x_mm, n, &n);
recon_wall_close(wall);
```

Rows can also be written value by value (`begin_row`, `write_double`/`_float`/`_int64`/`_bool`/
`_string`/`_value`, `end_row`), and columns read as `double`, `float`, `int64_t`, `bool` or msgpack
values. Objects take field entries (`recon_wall_object_begin_fields` ... `end_fields`). A wall can
be read from or written to any storage through `recon_io` callbacks (`recon_wall_open_io`,
`recon_wall_create_io`). Truncated files open, and read up to their last complete entry
(`recon_wall_is_truncated`).

Melds are read the same way. Opening reads only the header; a column's bytes are read and decoded
when it is first asked for, and kept until close (aliases share their signal's):

```c
recon_meld* meld;
recon_meld_table* mtable;
recon_meld_open("run.mld", &meld);              /* or recon_meld_open_io */
recon_meld_find_table(meld, "run", &mtable);
recon_meld_table_n_rows(mtable, &n);
recon_meld_table_read_double(mtable, "x_mm", x_mm, n, &n);
recon_meld_close(meld);
```

A variable an interrupted writer left without data gives `RECON_MISSING_DATA`; the others still
read.

Melds may be compressed (recon-spec CLARIFICATIONS 7): `comp` `"gzip"` (each block a gzip
member, always readable) or `true` (bzip2, when crecon has bzip2); float columns of a gzip meld
may carry the shuffle filter (`"f": "shuffle"`, their bytes split into planes), which crecon
undoes. `recon_meld_codec` says which codec a meld uses (`RECON_CODEC_NONE`, `_GZIP`, `_BZIP2`,
or `_UNKNOWN` for any other `comp`). Data crecon cannot decode - an unknown codec, bzip2 without
bzip2, an unknown filter - is refused with `RECON_UNSUPPORTED`, never read as something else; the
header (names, metadata) still reads. An unknown filter makes only its own variable unreadable.

A meld is written in two stages too: declare everything, then write each signal's column once,
whole (aliases are stored as their signal's data), and each object's fields once. Options choose
the codec and store doubles as float 32:

```c
recon_meld_write_options options;
recon_meld_write_options_init(&options);        /* gzip, shuffled, float 64 */
options.single = false;
recon_meld_create_ex("run.mld", &options, &meld);  /* or recon_meld_create_io_ex; options may be NULL (uncompressed) */
recon_meld_add_table(meld, "run", &mtable);
recon_meld_table_add_signal(mtable, "time");
recon_meld_table_add_signal(mtable, "x");
recon_meld_table_add_alias(mtable, "x_mm", "x", "aff(1000,0)");
recon_meld_table_write_double(mtable, "time", time, n);
recon_meld_table_write_double(mtable, "x", x, n);
recon_meld_close(meld);       /* RECON_MISSING_DATA if a signal or object was never written */
```

`codec` is `RECON_CODEC_GZIP` (what recon-spec says writers should use), `RECON_CODEC_BZIP2`
(for readers that predate gzip) or `RECON_CODEC_NONE`. With gzip and `shuffle` (the default),
every column that is all float 64 or all float 32 is stored shuffled, which usually compresses
doubles markedly better; bzip2 blocks are never shuffled. A zero-initialised
`recon_meld_write_options` means uncompressed, float 64. crecon 2.1's `recon_meld_options`
(`{compress, single}`, with `recon_meld_create`, `_create_io` and `recon_wall2meld`) still works:
`compress` now means the default codec, gzip, shuffled (in 2.1 it was bzip2); it is kept as it
was, and the new options are a separate struct, so programs built against 2.1 keep working with a
newer shared crecon.

The header is rewritten in place at close, so a meld whose writer stopped early still opens (its
data reads as missing), and there is no 4 GiB limit. `recon_wall2meld_ex(wall, meld, options,
&skipped)` converts a file, `recon_wall_to_meld` an open wall.

Three tools are built with crecon (`CRECON_BUILD_TOOLS`): `recon-dump FILE` prints a wall or meld
as recon-spec's canonical JSON, which recon-spec's `tools/check.py` compares with its fixtures;
`recon-wall2meld [-z | -j] [-n] [-s] WALL MELD` converts a wall (`-z` gzip, float columns shuffled;
`-j` bzip2; `-n` no shuffling; `-s` doubles as float 32); `recon-write SCENARIO OUT` writes a
scenario of recon-spec's read/write matrix (`matrix/README.md`) as a wall (`OUT` ending in
`.wll`) or a meld, so the matrix can check that every implementation reads what crecon writes.

## Licence

MIT (`LICENSE`): Copyright (c) 2014-2015 CyDesign Limited (the original crecon) and Copyright
(c) 2026 CAE Tech Limited (crecon 2). Source files carry `SPDX-License-Identifier: MIT`.

Third-party code, with its licence installed in `share/doc/crecon` beside crecon's own `LICENSE`
(and so in every release archive):

- [msgpack-c](https://github.com/msgpack/msgpack-c) (the C library), Boost Software License 1.0:
  a runtime dependency. When crecon downloads and builds it, it is installed alongside crecon
  with `LICENSE.msgpack-c` and `NOTICE.msgpack-c`; an installed copy carries its own.
- [zlib](https://zlib.net) 1.3.1, the zlib licence: when no zlib is installed, its library
  sources are compiled into crecon and its licence is installed as `LICENSE.zlib`.
- [bzip2](https://sourceware.org/bzip2/) 1.0.8, a BSD-style licence: when no libbz2 is
  installed, its library sources are compiled into crecon and its licence is installed as
  `LICENSE.bzip2`.

crecon 2.0 replaced the 1.x API (`void*` handles, counts given up front); it reads every wall
1.x wrote.

# Recon File Format

The goal of the `recon` file format (or more precisely, suite of file
formats) is to provide a compact format for storing (typically
time-series oriented) simulation data in a network friendly way.
Along the way, we've added support for embedding metadata at the file,
table, object and signal level as well.

Obviously compactness is important to keep the size of files down.
Disk space is less an issue these days than it has been in the past.
Nevertheless, one our requirements was to be competitive in terms of
how much disk space is required to store signals.

In trying to develop a network friendly format, we quickly found
ourselves facing two conflicting goals.  On the one hand, we wanted
the ability to stream data from simulations to files.  This meant,
essentially, having a format that was "append friendly".  On the other
hand, we wanted a format where data for an individual signal could be
accomplished with a "single" read (i.e. single request over the
network).  Note, our definition of "single" has some caveats.

We recognized that we could not accomplish this goal with a single
format (at least not without making the implementation extremely
complicated and involving lots of extra writes).  So we opted to
specify to file formats that could easily be converted.

## The "Wall" Format

The wall format is the "append friendly" format.  You can think of the
wall format as a series of "bricks" being laid down.  Each "brick"
represents some data being added to the file.  One of the nice
advantages of this format is that it allows concurrent writing to
multiple tables of data.  So in a simulation where different results
are reported at different intervals, this file format can be used to
append different results to different tables.  In other words, it
supports appending to multiple tables, not just one.

## The "Meld" Format

The meld format is mainly an archival format.  It rearranges the data
so that individual signals can be easily extracted.  This is what
enables data to be extracted with a minimal number of "reads" from the
data source.  The key issue with reads is the case where the data is
being read over a network.

As simulation moves to cloud based systems, it will be come
increasingly cumbersome to move entire files back and forth between
the cloud and the desktop/browser.  Having a format that supports
"pulling" just the information that is required on demand facilitates
utilizing cloud/remote storage solutions which will lead to more
responsive interfaces and better data management practices and
capacity.  The meld format is designed for this use case.

