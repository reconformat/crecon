/*
 * The MIT License
 *
 * Copyright 2014 CyDesign Limited
 * Copyright (c) 2026 CAE Tech Limited
 * SPDX-License-Identifier: MIT
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in
 * all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
 * THE SOFTWARE.
 */

/*
 * crecon 2: reading and writing recon wall and meld files (recon-spec SPEC.md and
 * CLARIFICATIONS.md).
 *
 * Every function returns a recon_status: RECON_OK (0) or a negative error code, which
 * recon_status_string describes. Handles are opaque: a wall owns its tables and objects, and
 * everything it hands out (names, metadata, values) stays valid until recon_wall_close.
 *
 * Writing has two stages, as in the other implementations: declare tables, signals, aliases,
 * objects and metadata; then write rows and field entries. The first row or field entry (or
 * recon_wall_finalize) writes the header, after which nothing more can be declared.
 *
 *     recon_wall* wall;
 *     recon_wall_table* table;
 *     recon_wall_create("run.wll", &wall);
 *     recon_wall_add_table(wall, "run", &table);
 *     recon_wall_table_add_signal(table, "time");
 *     recon_wall_table_add_signal(table, "x");
 *     recon_wall_table_add_alias(table, "x_mm", "x", "aff(1000,0)");
 *     double row[2] = {0.0, 1.5};
 *     recon_wall_table_write_row_double(table, row, 2);
 *     recon_wall_close(wall);
 *
 * Reading:
 *
 *     recon_wall_open("run.wll", &wall);
 *     recon_wall_find_table(wall, "run", &table);
 *     size_t n;
 *     recon_wall_table_n_rows(table, &n);
 *     double* x_mm = malloc(n * sizeof(double));
 *     recon_wall_table_read_double(table, "x_mm", x_mm, n, &n);
 *
 * Reading a meld reads only the header, then each column's own bytes when it is asked for:
 *
 *     recon_meld* meld;
 *     recon_meld_table* mtable;
 *     recon_meld_open("run.mld", &meld);
 *     recon_meld_find_table(meld, "run", &mtable);
 *     recon_meld_table_n_rows(mtable, &n);
 *     recon_meld_table_read_double(mtable, "x_mm", x_mm, n, &n);
 *     recon_meld_close(meld);
 *
 * Writing a meld: declare, then each signal's column once (recon_wall2meld converts a wall):
 *
 *     recon_meld_create("run.mld", NULL, &meld);
 *     recon_meld_add_table(meld, "run", &mtable);
 *     recon_meld_table_add_signal(mtable, "x");
 *     recon_meld_table_add_alias(mtable, "x_mm", "x", "aff(1000,0)");
 *     recon_meld_table_write_double(mtable, "x", x, n);
 *     recon_meld_close(meld);
 */
#ifndef CRECON_H
#define CRECON_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <msgpack.h>
#include "crecon_export.h"

#define CRECON_VERSION_MAJOR 2
#define CRECON_VERSION_MINOR 2
#define CRECON_VERSION_PATCH 0

#ifdef __cplusplus
extern "C" {
#endif

    typedef enum {
        RECON_OK = 0,
        /* Already declared: a second declaration of the same thing */
        RECON_ALREADY_DEFINED = -1,
        /* A name used twice where names must be unique (CLARIFICATIONS 4) */
        RECON_NAME_NOT_UNIQUE = -2,
        RECON_NOT_FOUND = -4,
        RECON_WRITE_ERROR = -5,
        RECON_READ_ERROR = -6,
        /* Not a recon file of the kind opened (a wall for recon_wall_open, a meld for recon_meld_open) */
        RECON_WRONG_FILE_TYPE = -7,
        /* The file's msgpack data is not what the format requires */
        RECON_DESERIALIZATION_ERROR = -8,
        RECON_SERIALIZATION_ERROR = -9,
        /* A row with the wrong number of values, or an entry not ended */
        RECON_INCOMPLETE_ROW = -12,
        /* A field entry with no fields, or not started */
        RECON_INCOMPLETE_FIELD = -13,
        RECON_OUT_OF_MEMORY = -15,
        /* A declaration after the header was written */
        RECON_ALREADY_FINALIZED = -18,
        /* A transform that is not "inv" or "aff(s,o)" (CLARIFICATIONS 8.1) */
        RECON_INVALID_TRANSFORM = -19,
        /* A value of another type than the one asked for */
        RECON_TYPE_MISMATCH = -20,
        /* An argument that is NULL, negative or otherwise invalid */
        RECON_INVALID_ARGUMENT = -21,
        /* The caller's array is too small; the size needed is given back */
        RECON_BUFFER_TOO_SMALL = -22,
        /* Reading from a wall being written, or writing to one being read */
        RECON_WRONG_MODE = -23,
        /* A meld variable or object whose data the file does not hold: its offset is not a number,
         * as an interrupted writer leaves it (CLARIFICATIONS 6.4) */
        RECON_MISSING_DATA = -24,
        /* Meld data crecon cannot decode (CLARIFICATIONS 7.4): a codec it does not know (7.5) or
         * was built without (bzip2), or a filter it does not know (7.7) */
        RECON_UNSUPPORTED = -25
    } recon_status;

    /* A description of a status, such as "not found" */
    CRECON_API const char* recon_status_string(recon_status status);
    /* The library's version, such as "2.1.0" */
    CRECON_API const char* recon_version_string(void);
    /* Whether compressed (bzip2) meld data can be read and written (crecon built with bzip2) */
    CRECON_API bool recon_supports_compression(void);

    /* How a meld's data blocks are stored: its header's comp (CLARIFICATIONS 7.1) */
    typedef enum {
        RECON_CODEC_NONE = 0,   /* comp absent, false or nil: uncompressed */
        RECON_CODEC_GZIP = 1,   /* comp "gzip": each block a gzip member (zlib, always available) */
        RECON_CODEC_BZIP2 = 2,  /* comp true: each block a bzip2 stream (if crecon has bzip2) */
        RECON_CODEC_UNKNOWN = 3 /* any other comp (reading only): the data is RECON_UNSUPPORTED (7.5) */
    } recon_codec;
    /* Whether crecon can read and write a codec: NONE and GZIP always, BZIP2 when built with
     * bzip2, UNKNOWN never (2.2) */
    CRECON_API bool recon_supports_codec(recon_codec codec);

    typedef struct recon_wall recon_wall;
    typedef struct recon_wall_table recon_wall_table;
    typedef struct recon_wall_object recon_wall_object;
    typedef struct recon_meta recon_meta;
    typedef struct recon_packed recon_packed;
    typedef struct recon_meld recon_meld;
    typedef struct recon_meld_table recon_meld_table;
    typedef struct recon_meld_object recon_meld_object;

    /*
     * Where a wall or meld is read from or written to, for callers with their own storage
     * (memory, network, archive). Offsets are absolute. A wall or meld reads and writes from one
     * thread at a time.
     */
    typedef struct {
        void* context;
        /* Reads up to size bytes at offset into buffer: the number read, fewer only at the end
         * of the data, or -1 on error. Needed for reading. */
        int64_t (*read_at)(void* context, uint64_t offset, void* buffer, size_t size);
        /* Writes size bytes at offset: 0, or -1 on error. Needed for writing. */
        int (*write_at)(void* context, uint64_t offset, const void* buffer, size_t size);
        /* Called once by recon_wall_close or recon_meld_close, after the last write; may be
         * NULL. 0, or -1 on error. */
        int (*close)(void* context);
    } recon_io;

    /* WALLS */

    /* Opens a wall file for reading */
    CRECON_API recon_status recon_wall_open(const char* path, recon_wall** wall);
    /* Opens a wall for reading through callbacks. The io is copied; its close is called by
     * recon_wall_close, or here if opening fails. */
    CRECON_API recon_status recon_wall_open_io(const recon_io* io, recon_wall** wall);
    /* Creates (or replaces) a wall file for writing */
    CRECON_API recon_status recon_wall_create(const char* path, recon_wall** wall);
    /* Creates a wall written through callbacks, from offset 0. The io is copied; its close is
     * called by recon_wall_close. */
    CRECON_API recon_status recon_wall_create_io(const recon_io* io, recon_wall** wall);
    /* Writes the header; done by the first row or field entry if not called */
    CRECON_API recon_status recon_wall_finalize(recon_wall* wall);
    /* Writes the complete entries written so far (finalizing first) */
    CRECON_API recon_status recon_wall_flush(recon_wall* wall);
    /* Flushes, closes and frees the wall; it is freed even when flushing fails. A row or field
     * entry not ended is dropped (RECON_INCOMPLETE_ROW or _FIELD). NULL is allowed. */
    CRECON_API recon_status recon_wall_close(recon_wall* wall);

    /* Whether a wall being read ended part way through an entry (CLARIFICATIONS 9.1), or had an
     * entry that could not be decoded (9.2); reading stops before it. corrupt may be NULL. */
    CRECON_API recon_status recon_wall_is_truncated(recon_wall* wall, bool* truncated, bool* corrupt);

    /* The file's metadata */
    CRECON_API recon_status recon_wall_meta(recon_wall* wall, recon_meta** meta);

    /* TABLES */

    /* Adds a table (tables and objects share one namespace) */
    CRECON_API recon_status recon_wall_add_table(recon_wall* wall, const char* name, recon_wall_table** table);
    CRECON_API recon_status recon_wall_n_tables(recon_wall* wall, size_t* n);
    CRECON_API recon_status recon_wall_get_table(recon_wall* wall, size_t index, recon_wall_table** table);
    CRECON_API recon_status recon_wall_find_table(recon_wall* wall, const char* name, recon_wall_table** table);
    CRECON_API recon_status recon_wall_table_name(recon_wall_table* table, const char** name);
    CRECON_API recon_status recon_wall_table_meta(recon_wall_table* table, recon_meta** meta);

    /* Signals are the table's columns, in order; aliases are other names for signals, with an
     * optional transform: NULL or "" for none, "inv", or "aff(s,o)" (see recon_transform_*).
     * Signals and aliases share one namespace; an alias's base must be a signal. */
    CRECON_API recon_status recon_wall_table_add_signal(recon_wall_table* table, const char* name);
    CRECON_API recon_status recon_wall_table_add_alias(recon_wall_table* table, const char* name, const char* signal, const char* transform);
    CRECON_API recon_status recon_wall_table_n_signals(recon_wall_table* table, size_t* n);
    CRECON_API recon_status recon_wall_table_n_aliases(recon_wall_table* table, size_t* n);
    CRECON_API recon_status recon_wall_table_signal_name(recon_wall_table* table, size_t index, const char** name);
    /* An alias's name, base signal and transform (NULL when none) */
    CRECON_API recon_status recon_wall_table_alias(recon_wall_table* table, size_t index, const char** name, const char** signal, const char** transform);
    /* The metadata of a signal or alias */
    CRECON_API recon_status recon_wall_table_variable_meta(recon_wall_table* table, const char* variable, recon_meta** meta);

    /* WRITING ROWS
     *
     * A row is a value per signal, in order: begin, one write_* per signal, end. A row is
     * written whole or not at all. A table's rows and other entries can be interleaved, but one
     * entry at a time. The write_row_* functions write a whole row of one type.
     */
    CRECON_API recon_status recon_wall_table_begin_row(recon_wall_table* table);
    CRECON_API recon_status recon_wall_table_write_double(recon_wall_table* table, double value);
    /* Written as msgpack float 32 */
    CRECON_API recon_status recon_wall_table_write_float(recon_wall_table* table, float value);
    CRECON_API recon_status recon_wall_table_write_int64(recon_wall_table* table, int64_t value);
    CRECON_API recon_status recon_wall_table_write_uint64(recon_wall_table* table, uint64_t value);
    CRECON_API recon_status recon_wall_table_write_bool(recon_wall_table* table, bool value);
    CRECON_API recon_status recon_wall_table_write_string(recon_wall_table* table, const char* value);
    CRECON_API recon_status recon_wall_table_write_nil(recon_wall_table* table);
    /* Any msgpack value, such as an array or map (see recon_packed) */
    CRECON_API recon_status recon_wall_table_write_value(recon_wall_table* table, const msgpack_object* value);
    CRECON_API recon_status recon_wall_table_end_row(recon_wall_table* table);
    /* Abandons the row being written */
    CRECON_API recon_status recon_wall_table_cancel_row(recon_wall_table* table);
    CRECON_API recon_status recon_wall_table_write_row_double(recon_wall_table* table, const double* values, size_t n);
    CRECON_API recon_status recon_wall_table_write_row_float(recon_wall_table* table, const float* values, size_t n);
    CRECON_API recon_status recon_wall_table_write_row_int64(recon_wall_table* table, const int64_t* values, size_t n);

    /* READING COLUMNS AND ROWS
     *
     * A column is a signal's or alias's value in every row, an alias's transform applied
     * (CLARIFICATIONS 8.2; RECON_INVALID_TRANSFORM if it cannot be parsed). It is read into the
     * caller's array of capacity values; *n is set to the number of rows, and if that is more
     * than capacity, nothing is read and RECON_BUFFER_TOO_SMALL is returned.
     *
     * Conversions: _double and _float read numbers, booleans as 0/1 and anything else as NaN;
     * _int64 reads integers (out-of-range unsigned values saturate), booleans as 0/1,
     * floating-point values rounded, and anything else as 0 (an affine alias is computed in
     * double precision, then rounded); _bool reads booleans, numbers as non-zero, anything else
     * as false; _value gives the msgpack values (a transformed number is a new scalar).
     * recon_wall_table_column_type says which conversion loses nothing.
     */
    CRECON_API recon_status recon_wall_table_n_rows(recon_wall_table* table, size_t* n);
    CRECON_API recon_status recon_wall_table_read_double(recon_wall_table* table, const char* variable, double* values, size_t capacity, size_t* n);
    CRECON_API recon_status recon_wall_table_read_float(recon_wall_table* table, const char* variable, float* values, size_t capacity, size_t* n);
    CRECON_API recon_status recon_wall_table_read_int64(recon_wall_table* table, const char* variable, int64_t* values, size_t capacity, size_t* n);
    CRECON_API recon_status recon_wall_table_read_bool(recon_wall_table* table, const char* variable, bool* values, size_t capacity, size_t* n);
    CRECON_API recon_status recon_wall_table_read_value(recon_wall_table* table, const char* variable, msgpack_object* values, size_t capacity, size_t* n);
    /* One row: a value per signal (no aliases), into an array of capacity values */
    CRECON_API recon_status recon_wall_table_read_row_double(recon_wall_table* table, size_t row, double* values, size_t capacity);
    CRECON_API recon_status recon_wall_table_read_row_value(recon_wall_table* table, size_t row, msgpack_object* values, size_t capacity);

    typedef enum {
        RECON_COLUMN_EMPTY,   /* no rows */
        RECON_COLUMN_BOOL,    /* all booleans */
        RECON_COLUMN_INT64,   /* all integers that fit int64 */
        RECON_COLUMN_DOUBLE,  /* all numbers (integers that a double holds exactly, or floats) */
        RECON_COLUMN_MIXED    /* anything else: read values */
    } recon_column_type;
    /* The type of a column's values, after its transform */
    CRECON_API recon_status recon_wall_table_column_type(recon_wall_table* table, const char* variable, recon_column_type* type);

    /* OBJECTS
     *
     * An object's fields are written as field entries: begin, one or more write_field_*, end.
     * Reading applies the entries in file order: a later value of a field replaces an earlier
     * one (CLARIFICATIONS 5.1.5).
     */
    CRECON_API recon_status recon_wall_add_object(recon_wall* wall, const char* name, recon_wall_object** object);
    CRECON_API recon_status recon_wall_n_objects(recon_wall* wall, size_t* n);
    CRECON_API recon_status recon_wall_get_object(recon_wall* wall, size_t index, recon_wall_object** object);
    CRECON_API recon_status recon_wall_find_object(recon_wall* wall, const char* name, recon_wall_object** object);
    CRECON_API recon_status recon_wall_object_name(recon_wall_object* object, const char** name);
    CRECON_API recon_status recon_wall_object_meta(recon_wall_object* object, recon_meta** meta);

    CRECON_API recon_status recon_wall_object_begin_fields(recon_wall_object* object);
    CRECON_API recon_status recon_wall_object_write_double(recon_wall_object* object, const char* field, double value);
    CRECON_API recon_status recon_wall_object_write_int64(recon_wall_object* object, const char* field, int64_t value);
    CRECON_API recon_status recon_wall_object_write_bool(recon_wall_object* object, const char* field, bool value);
    CRECON_API recon_status recon_wall_object_write_string(recon_wall_object* object, const char* field, const char* value);
    CRECON_API recon_status recon_wall_object_write_value(recon_wall_object* object, const char* field, const msgpack_object* value);
    CRECON_API recon_status recon_wall_object_end_fields(recon_wall_object* object);
    CRECON_API recon_status recon_wall_object_cancel_fields(recon_wall_object* object);

    CRECON_API recon_status recon_wall_object_n_fields(recon_wall_object* object, size_t* n);
    CRECON_API recon_status recon_wall_object_field(recon_wall_object* object, size_t index, const char** name, msgpack_object* value);
    CRECON_API recon_status recon_wall_object_find_field(recon_wall_object* object, const char* name, msgpack_object* value);

    /* MELD FILES (reading; writing is below)
     *
     * A meld holds each variable (signal or alias) and each object as one block, found through its
     * header, so reading one column reads only that column's bytes. Opening reads the header
     * alone; names and metadata come from it. Blocks are read and decoded on first use and kept
     * (aliases of one signal share one) until recon_meld_close. A meld does not record which
     * variables are aliases (5.3).
     *
     * Columns are read as for walls (the conversions above recon_wall_table_read_double), with
     * two more outcomes: RECON_MISSING_DATA for a variable an interrupted writer left without
     * data, and RECON_UNSUPPORTED for data crecon cannot decode: a codec it does not know (a comp
     * other than absent, false, nil, true or "gzip"; CLARIFICATIONS 7.5), bzip2 when crecon has
     * no bzip2, or a variable whose filter ("f" in toff) is not "shuffle" (7.7). Such a meld
     * still opens: its names and metadata can be read. A block outside the file, one that is not
     * an array (a map for an object), one that does not decompress completely, one that is
     * shuffled but not a column of floats of one width, a "shuffle" filter in a meld whose comp
     * is not a string, and a column whose length differs from the table's are all
     * RECON_DESERIALIZATION_ERROR. Decompressed data is limited to what the codec can produce
     * from the block (about 1032 times its size for gzip).
     */
    CRECON_API recon_status recon_meld_open(const char* path, recon_meld** meld);
    /* Opens a meld through callbacks (read_at). The io is copied; its close is called by
     * recon_meld_close, or here if opening fails. */
    CRECON_API recon_status recon_meld_open_io(const recon_io* io, recon_meld** meld);
    /* Closes and frees the meld; NULL is allowed */
    CRECON_API recon_status recon_meld_close(recon_meld* meld);
    /* Whether the meld's data blocks are compressed: any codec but RECON_CODEC_NONE */
    CRECON_API recon_status recon_meld_is_compressed(recon_meld* meld, bool* compressed);
    /* The meld's codec (2.2); RECON_CODEC_UNKNOWN when comp names one crecon does not know */
    CRECON_API recon_status recon_meld_codec(recon_meld* meld, recon_codec* codec);
    CRECON_API recon_status recon_meld_meta(recon_meld* meld, recon_meta** meta);

    CRECON_API recon_status recon_meld_n_tables(recon_meld* meld, size_t* n);
    CRECON_API recon_status recon_meld_get_table(recon_meld* meld, size_t index, recon_meld_table** table);
    CRECON_API recon_status recon_meld_find_table(recon_meld* meld, const char* name, recon_meld_table** table);
    CRECON_API recon_status recon_meld_table_name(recon_meld_table* table, const char** name);
    CRECON_API recon_status recon_meld_table_meta(recon_meld_table* table, recon_meta** meta);
    /* Variables (signals and aliases), in the file's order */
    CRECON_API recon_status recon_meld_table_n_variables(recon_meld_table* table, size_t* n);
    /* A variable's name and transform (NULL when none) */
    CRECON_API recon_status recon_meld_table_variable(recon_meld_table* table, size_t index, const char** name, const char** transform);
    CRECON_API recon_status recon_meld_table_variable_meta(recon_meld_table* table, const char* variable, recon_meta** meta);
    /* The number of rows: the length of the first variable with data and no unknown filter (0
     * when none has) */
    CRECON_API recon_status recon_meld_table_n_rows(recon_meld_table* table, size_t* n);
    CRECON_API recon_status recon_meld_table_read_double(recon_meld_table* table, const char* variable, double* values, size_t capacity, size_t* n);
    CRECON_API recon_status recon_meld_table_read_float(recon_meld_table* table, const char* variable, float* values, size_t capacity, size_t* n);
    CRECON_API recon_status recon_meld_table_read_int64(recon_meld_table* table, const char* variable, int64_t* values, size_t capacity, size_t* n);
    CRECON_API recon_status recon_meld_table_read_bool(recon_meld_table* table, const char* variable, bool* values, size_t capacity, size_t* n);
    CRECON_API recon_status recon_meld_table_read_value(recon_meld_table* table, const char* variable, msgpack_object* values, size_t capacity, size_t* n);
    CRECON_API recon_status recon_meld_table_column_type(recon_meld_table* table, const char* variable, recon_column_type* type);

    CRECON_API recon_status recon_meld_n_objects(recon_meld* meld, size_t* n);
    CRECON_API recon_status recon_meld_get_object(recon_meld* meld, size_t index, recon_meld_object** object);
    CRECON_API recon_status recon_meld_find_object(recon_meld* meld, const char* name, recon_meld_object** object);
    CRECON_API recon_status recon_meld_object_name(recon_meld_object* object, const char** name);
    CRECON_API recon_status recon_meld_object_meta(recon_meld_object* object, recon_meta** meta);
    CRECON_API recon_status recon_meld_object_n_fields(recon_meld_object* object, size_t* n);
    /* A field's name (its bytes, not NUL-terminated; NULL if the key is not a string) and value */
    CRECON_API recon_status recon_meld_object_field(recon_meld_object* object, size_t index, const char** name, size_t* name_length, msgpack_object* value);
    CRECON_API recon_status recon_meld_object_find_field(recon_meld_object* object, const char* name, msgpack_object* value);

    /* MELD FILES (writing)
     *
     * Two stages, as for walls: declare tables, signals, aliases, objects and metadata; then
     * write. The header is written at finalize (or by the first column or object written), with
     * room for every offset, and rewritten in place at close. Each signal's column is written
     * once, whole (all of a table's columns the same length); an alias is stored as its signal's
     * data with its own transform. Each object's fields are written once, as one entry.
     *
     * recon_meld_close returns RECON_MISSING_DATA if a signal or object was never written (the
     * file is complete, and readers report those as missing), RECON_INCOMPLETE_FIELD if an
     * object's fields were begun and not ended (they are dropped). A meld whose writer stopped
     * before close reads as if nothing had been written, its header and metadata intact.
     */
    typedef struct {
        /* Every data block compressed with the default codec: gzip, float columns shuffled, as
         * recon_meld_write_options_init gives (2.2; in 2.1 this was bzip2, now
         * recon_meld_write_options' codec RECON_CODEC_BZIP2) */
        bool compress;
        /* Doubles stored as float 32 (columns and objects; the header's metadata is not) */
        bool single;
    } recon_meld_options;

    /* Creates (or replaces) a meld file; options may be NULL (uncompressed, float 64) */
    CRECON_API recon_status recon_meld_create(const char* path, const recon_meld_options* options, recon_meld** meld);
    /* Creates a meld written through callbacks (write_at). The io is copied; its close is called
     * by recon_meld_close. */
    CRECON_API recon_status recon_meld_create_io(const recon_io* io, const recon_meld_options* options, recon_meld** meld);

    /* Options with a choice of codec (2.2). A separate struct, so that programs built against
     * 2.1's recon_meld_options keep working with a newer shared crecon. Zero-initialised it means
     * uncompressed, float 64, no shuffling; recon_meld_write_options_init sets the defaults. */
    typedef struct {
        /* RECON_CODEC_NONE, _GZIP (what writers should use, 7.6) or _BZIP2 (for readers that
         * predate gzip; RECON_UNSUPPORTED if crecon has no bzip2); _UNKNOWN is
         * RECON_INVALID_ARGUMENT */
        recon_codec codec;
        /* With gzip: each column that is all float 64 or all float 32 (of at least one value)
         * stored with the shuffle filter (7.7), its bytes split into planes, which usually
         * compresses doubles better. Ignored with any other codec (filters need a codec named
         * by a string; bzip2 is never shuffled). Aliases follow their signal; objects are never
         * shuffled. */
        bool shuffle;
        /* Doubles stored as float 32 (columns and objects; the header's metadata is not) */
        bool single;
    } recon_meld_write_options;

    /* The defaults: gzip, shuffled, float 64 */
    CRECON_API void recon_meld_write_options_init(recon_meld_write_options* options);
    /* recon_meld_create and _create_io with the new options; options may be NULL
     * (uncompressed, float 64) */
    CRECON_API recon_status recon_meld_create_ex(const char* path, const recon_meld_write_options* options, recon_meld** meld);
    CRECON_API recon_status recon_meld_create_io_ex(const recon_io* io, const recon_meld_write_options* options, recon_meld** meld);
    /* Writes the header; after it nothing more can be declared */
    CRECON_API recon_status recon_meld_finalize(recon_meld* meld);

    /* Tables and objects share one namespace; signals and aliases one per table; an alias's base
     * is a signal; transforms as for walls */
    CRECON_API recon_status recon_meld_add_table(recon_meld* meld, const char* name, recon_meld_table** table);
    CRECON_API recon_status recon_meld_table_add_signal(recon_meld_table* table, const char* name);
    CRECON_API recon_status recon_meld_table_add_alias(recon_meld_table* table, const char* name, const char* signal, const char* transform);
    CRECON_API recon_status recon_meld_add_object(recon_meld* meld, const char* name, recon_meld_object** object);

    /* A signal's column of n values. RECON_TYPE_MISMATCH for an alias, RECON_ALREADY_DEFINED if
     * written before, RECON_INCOMPLETE_ROW for a length other than the table's columns so far.
     * _double writes float 64 (float 32 if the meld is single), _float float 32, _string NULL
     * as nil, _value any msgpack values (see recon_packed). */
    CRECON_API recon_status recon_meld_table_write_double(recon_meld_table* table, const char* signal, const double* values, size_t n);
    CRECON_API recon_status recon_meld_table_write_float(recon_meld_table* table, const char* signal, const float* values, size_t n);
    CRECON_API recon_status recon_meld_table_write_int64(recon_meld_table* table, const char* signal, const int64_t* values, size_t n);
    CRECON_API recon_status recon_meld_table_write_uint64(recon_meld_table* table, const char* signal, const uint64_t* values, size_t n);
    CRECON_API recon_status recon_meld_table_write_bool(recon_meld_table* table, const char* signal, const bool* values, size_t n);
    CRECON_API recon_status recon_meld_table_write_string(recon_meld_table* table, const char* signal, const char* const* values, size_t n);
    CRECON_API recon_status recon_meld_table_write_value(recon_meld_table* table, const char* signal, const msgpack_object* values, size_t n);

    /* An object's fields: begin, write_* (each field once), end. A meld object is written once;
     * it may have no fields. */
    CRECON_API recon_status recon_meld_object_begin_fields(recon_meld_object* object);
    CRECON_API recon_status recon_meld_object_write_double(recon_meld_object* object, const char* field, double value);
    CRECON_API recon_status recon_meld_object_write_int64(recon_meld_object* object, const char* field, int64_t value);
    CRECON_API recon_status recon_meld_object_write_bool(recon_meld_object* object, const char* field, bool value);
    CRECON_API recon_status recon_meld_object_write_string(recon_meld_object* object, const char* field, const char* value);
    CRECON_API recon_status recon_meld_object_write_value(recon_meld_object* object, const char* field, const msgpack_object* value);
    CRECON_API recon_status recon_meld_object_end_fields(recon_meld_object* object);
    CRECON_API recon_status recon_meld_object_cancel_fields(recon_meld_object* object);

    /* WALL TO MELD
     *
     * recon_wall_to_meld copies a wall opened for reading into a meld just created (nothing
     * declared): metadata, tables, signals, aliases, objects (their fields as the wall applies
     * them), and every column, values as stored. It neither finalizes the wall nor closes
     * either. An alias a meld cannot store (one with an invalid transform) is left out and
     * counted in skipped (may be NULL). recon_wall2meld does it file to file.
     */
    CRECON_API recon_status recon_wall_to_meld(recon_wall* wall, recon_meld* meld, size_t* skipped);
    CRECON_API recon_status recon_wall2meld(const char* wall_path, const char* meld_path, const recon_meld_options* options, size_t* skipped);
    CRECON_API recon_status recon_wall2meld_ex(const char* wall_path, const char* meld_path, const recon_meld_write_options* options, size_t* skipped);

    /* METADATA
     *
     * Metadata maps keys to values. Each wall, meld, table, variable and object has one; while
     * writing it can be added to until the header is written (a key once), while reading it can
     * be read.
     */
    CRECON_API recon_status recon_meta_set_double(recon_meta* meta, const char* key, double value);
    CRECON_API recon_status recon_meta_set_int64(recon_meta* meta, const char* key, int64_t value);
    CRECON_API recon_status recon_meta_set_bool(recon_meta* meta, const char* key, bool value);
    CRECON_API recon_status recon_meta_set_string(recon_meta* meta, const char* key, const char* value);
    CRECON_API recon_status recon_meta_set_value(recon_meta* meta, const char* key, const msgpack_object* value);

    CRECON_API recon_status recon_meta_n_keys(recon_meta* meta, size_t* n);
    /* The index-th key (its bytes, not NUL-terminated) and value */
    CRECON_API recon_status recon_meta_entry(recon_meta* meta, size_t index, const char** key, size_t* key_length, msgpack_object* value);
    /* RECON_NOT_FOUND if absent, RECON_TYPE_MISMATCH if of another type. Strings are their
     * bytes (not NUL-terminated) and length. A double is read from any number. */
    CRECON_API recon_status recon_meta_get_value(recon_meta* meta, const char* key, msgpack_object* value);
    CRECON_API recon_status recon_meta_get_double(recon_meta* meta, const char* key, double* value);
    CRECON_API recon_status recon_meta_get_int64(recon_meta* meta, const char* key, int64_t* value);
    CRECON_API recon_status recon_meta_get_bool(recon_meta* meta, const char* key, bool* value);
    CRECON_API recon_status recon_meta_get_string(recon_meta* meta, const char* key, const char** value, size_t* length);

    /* PACKED VALUES: building a msgpack value (a map, an array, ...) with msgpack-c's packer
     *
     *     recon_packed* p;
     *     msgpack_packer* pk;
     *     const msgpack_object* value;
     *     recon_packed_new(&p);
     *     recon_packed_packer(p, &pk);
     *     msgpack_pack_array(pk, 2); msgpack_pack_int(pk, 1); msgpack_pack_int(pk, 2);
     *     recon_packed_value(p, &value);
     *     recon_meta_set_value(meta, "pair", value);   // copied
     *     recon_packed_free(p);
     */
    CRECON_API recon_status recon_packed_new(recon_packed** packed);
    CRECON_API recon_status recon_packed_packer(recon_packed* packed, msgpack_packer** packer);
    /* The value packed: exactly one, else RECON_SERIALIZATION_ERROR. Valid until freed. */
    CRECON_API recon_status recon_packed_value(recon_packed* packed, const msgpack_object** value);
    CRECON_API void recon_packed_free(recon_packed* packed);

    /* TRANSFORMS (CLARIFICATIONS section 8): "inv", or "aff(scale,offset)" meaning x*scale + offset */

    /* Writes "aff(scale,offset)" into buffer, numbers in their shortest exact form and
     * independent of the locale (64 bytes is always enough); RECON_INVALID_TRANSFORM if either
     * is not finite */
    CRECON_API recon_status recon_transform_affine(double scale, double offset, char* buffer, size_t size);
    /* Whether a transform is valid: RECON_OK or RECON_INVALID_TRANSFORM (NULL and "" are valid) */
    CRECON_API recon_status recon_transform_check(const char* transform);
    /* Applies a transform; an invalid one leaves the value and returns RECON_INVALID_TRANSFORM */
    CRECON_API recon_status recon_transform_apply_double(const char* transform, double in, double* out);
    CRECON_API recon_status recon_transform_apply_bool(const char* transform, bool in, bool* out);

#ifdef __cplusplus
}
#endif

#endif /* CRECON_H */
