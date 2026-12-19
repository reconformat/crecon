crecon
======

Web and network friendly simulation data formats, C interface.

Implementation Copyright 2014 CyDesign Limited

See also:
* Specification and conformance fixtures: https://github.com/reconformat/recon-spec
* Python interface: https://github.com/reconformat/pyrecon
* Java interface: https://github.com/reconformat/jrecon
* TypeScript interface: https://github.com/reconformat/tsrecon


## Building

crecon builds with CMake 3.20 or later (presets need 3.25) on Linux and Windows, with gcc, clang,
MinGW-w64 or MSVC. It reads and writes the `wall` format; `meld` support is planned.
It depends on [msgpack-c](https://github.com/msgpack/msgpack-c) 6 or 7 (the C library): an
installed copy is used if CMake finds one (set `CMAKE_PREFIX_PATH`), otherwise msgpack-c 7.0.2 is
downloaded, built and installed with crecon (`-DCRECON_FETCH_MSGPACK=OFF` to forbid that).

```
cmake --preset gcc          # or clang, mingw, msvc; add -DBUILD_SHARED_LIBS=ON for a shared library
cmake --build --preset gcc
ctest --preset gcc
cmake --install build/gcc --prefix /usr/local
```

`cmake --preset sanitize` builds with AddressSanitizer and UndefinedBehaviorSanitizer (clang).
Without presets: `cmake -S . -B build && cmake --build build && ctest --test-dir build`.

Once installed, use it from CMake:

```cmake
find_package(crecon 1 REQUIRED)
target_link_libraries(app PRIVATE crecon::crecon)
```

or with pkg-config: `cc app.c $(pkg-config --cflags --libs crecon)`. (`crecon.pc` can be moved with the install,
but a msgpack-c built by crecon writes its install prefix into `msgpack-c.pc`: for pkg-config, set
`CMAKE_INSTALL_PREFIX` when configuring rather than `cmake --install --prefix`.)

The format is specified in [recon-spec](https://github.com/reconformat/recon-spec).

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

