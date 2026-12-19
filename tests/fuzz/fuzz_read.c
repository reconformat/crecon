/*
 * Fuzz targets for crecon's readers: built with -DFUZZ_WALL or -DFUZZ_MELD, and run either by
 * libFuzzer (-fsanitize=fuzzer, CRECON_FUZZ) or by standalone.c, which replays files.
 *
 * Each input is opened from memory and everything it offers is read: tables, every variable in
 * every conversion, rows, column types, metadata and objects. The wall target then converts what
 * it read to a meld in memory and reads that back, so the meld writer and wall2meld are fuzzed
 * by every wall input too, with every codec and the shuffle filter. Any status is fine; a crash, a sanitizer report, a leak or a hang is
 * not.
 *
 * Copyright (c) 2026 CAE Tech Limited
 * SPDX-License-Identifier: MIT
 */
#include <crecon.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

/* Columns longer than this are not read: their size comes from the input */
#define MAX_VALUES ((size_t) 1 << 20)

typedef struct {
    const uint8_t* data;
    size_t size;
    /* Written: the meld a wall is converted to */
    uint8_t* out;
    size_t outsize, capacity;
} buffer;

static int64_t buffer_read(void* context, uint64_t offset, void* into, size_t size) {
    const buffer* b = (const buffer*) context;
    if (offset >= b->size) {
        return 0;
    }
    if (size > b->size - offset) {
        size = b->size - (size_t) offset;
    }
    memcpy(into, b->data + offset, size);
    return (int64_t) size;
}

#ifdef FUZZ_WALL

static int buffer_write(void* context, uint64_t offset, const void* from, size_t size) {
    buffer* b = (buffer*) context;
    uint8_t* grown;
    /* Inputs are small; a meld made from one is too */
    if (offset + size > ((uint64_t) 1 << 28)) {
        return -1;
    }
    if (offset + size > b->capacity) {
        b->capacity = (size_t) (offset + size) * 2;
        grown = (uint8_t*) realloc(b->out, b->capacity);
        if (grown == NULL) {
            return -1;
        }
        b->out = grown;
    }
    memcpy(b->out + offset, from, size);
    if (offset + size > b->outsize) {
        b->outsize = (size_t) (offset + size);
    }
    return 0;
}

#endif

static recon_io reader(buffer* b) {
    recon_io io;
    io.context = b;
    io.read_at = buffer_read;
    io.write_at = NULL;
    io.close = NULL;
    return io;
}

static void read_meta(recon_meta* meta) {
    size_t n, i, length;
    const char* key;
    msgpack_object value;
    double d;
    int64_t i64;
    bool b;
    const char* s;
    if (recon_meta_n_keys(meta, &n) != RECON_OK) {
        return;
    }
    for (i = 0; i < n; i++) {
        if (recon_meta_entry(meta, i, &key, &length, &value) == RECON_OK && key != NULL && length < 256 && memchr(key, 0, length) == NULL) {
            char name[256];
            memcpy(name, key, length);
            name[length] = '\0';
            recon_meta_get_value(meta, name, &value);
            recon_meta_get_double(meta, name, &d);
            recon_meta_get_int64(meta, name, &i64);
            recon_meta_get_bool(meta, name, &b);
            recon_meta_get_string(meta, name, &s, &length);
        }
    }
}

typedef recon_status (*read_value_fn)(void*, const char*, msgpack_object*, size_t, size_t*);
typedef recon_status (*read_double_fn)(void*, const char*, double*, size_t, size_t*);
typedef recon_status (*read_float_fn)(void*, const char*, float*, size_t, size_t*);
typedef recon_status (*read_int64_fn)(void*, const char*, int64_t*, size_t, size_t*);
typedef recon_status (*read_bool_fn)(void*, const char*, bool*, size_t, size_t*);
typedef recon_status (*column_type_fn)(void*, const char*, recon_column_type*);

typedef struct {
    read_value_fn value;
    read_double_fn dbl;
    read_float_fn flt;
    read_int64_fn i64;
    read_bool_fn bln;
    column_type_fn type;
} readers;

/* A variable in every conversion */
static void read_variable(const readers* r, void* table, const char* name) {
    size_t n = 0;
    recon_column_type type;
    void* values;
    r->type(table, name, &type);
    if (r->value(table, name, NULL, 0, &n) != RECON_BUFFER_TOO_SMALL || n > MAX_VALUES) {
        return;
    }
    values = malloc(n * sizeof (msgpack_object));
    if (values == NULL) {
        return;
    }
    r->value(table, name, (msgpack_object*) values, n, &n);
    r->dbl(table, name, (double*) values, n, &n);
    r->flt(table, name, (float*) values, n, &n);
    r->i64(table, name, (int64_t*) values, n, &n);
    r->bln(table, name, (bool*) values, n, &n);
    /* Too small by one: refused, nothing written */
    if (n > 0) {
        r->dbl(table, name, (double*) values, n - 1, &n);
    }
    free(values);
}

/* The readers through void* tables: wrappers, since calling a function through a pointer of
   another type is undefined (and UBSan's -fsanitize=function says so) */
#define READERS(kind, T)                                                                                          \
    static recon_status kind##_value(void* t, const char* v, msgpack_object* o, size_t c, size_t* n) {          \
        return recon_##kind##_table_read_value((T*) t, v, o, c, n);                                             \
    }                                                                                                            \
    static recon_status kind##_double(void* t, const char* v, double* o, size_t c, size_t* n) {                 \
        return recon_##kind##_table_read_double((T*) t, v, o, c, n);                                            \
    }                                                                                                            \
    static recon_status kind##_float(void* t, const char* v, float* o, size_t c, size_t* n) {                   \
        return recon_##kind##_table_read_float((T*) t, v, o, c, n);                                             \
    }                                                                                                            \
    static recon_status kind##_int64(void* t, const char* v, int64_t* o, size_t c, size_t* n) {                 \
        return recon_##kind##_table_read_int64((T*) t, v, o, c, n);                                             \
    }                                                                                                            \
    static recon_status kind##_bool(void* t, const char* v, bool* o, size_t c, size_t* n) {                     \
        return recon_##kind##_table_read_bool((T*) t, v, o, c, n);                                              \
    }                                                                                                            \
    static recon_status kind##_type(void* t, const char* v, recon_column_type* type) {                          \
        return recon_##kind##_table_column_type((T*) t, v, type);                                               \
    }                                                                                                            \
    static const readers kind##_readers = {kind##_value, kind##_double, kind##_float, kind##_int64, kind##_bool, \
        kind##_type};

#ifdef FUZZ_WALL
READERS(wall, recon_wall_table)
#endif
READERS(meld, recon_meld_table)

static void read_meld(recon_meld* meld) {
    size_t nt, no, nv, nf, t, v, f, n, length;
    recon_meld_table* table;
    recon_meld_object* object;
    recon_meta* meta;
    const char *name, *transform;
    bool compressed;
    recon_codec codec;
    msgpack_object value;
    recon_meld_is_compressed(meld, &compressed);
    recon_meld_codec(meld, &codec);
    if (recon_meld_meta(meld, &meta) == RECON_OK) {
        read_meta(meta);
    }
    if (recon_meld_n_tables(meld, &nt) == RECON_OK) {
        for (t = 0; t < nt; t++) {
            if (recon_meld_get_table(meld, t, &table) != RECON_OK) {
                continue;
            }
            recon_meld_table_name(table, &name);
            recon_meld_find_table(meld, name, &table);
            if (recon_meld_table_meta(table, &meta) == RECON_OK) {
                read_meta(meta);
            }
            recon_meld_table_n_rows(table, &n);
            if (recon_meld_table_n_variables(table, &nv) != RECON_OK) {
                continue;
            }
            for (v = 0; v < nv; v++) {
                if (recon_meld_table_variable(table, v, &name, &transform) != RECON_OK) {
                    continue;
                }
                if (recon_meld_table_variable_meta(table, name, &meta) == RECON_OK) {
                    read_meta(meta);
                }
                read_variable(&meld_readers, table, name);
            }
        }
    }
    if (recon_meld_n_objects(meld, &no) == RECON_OK) {
        for (t = 0; t < no; t++) {
            if (recon_meld_get_object(meld, t, &object) != RECON_OK) {
                continue;
            }
            recon_meld_object_name(object, &name);
            recon_meld_find_object(meld, name, &object);
            if (recon_meld_object_meta(object, &meta) == RECON_OK) {
                read_meta(meta);
            }
            if (recon_meld_object_n_fields(object, &nf) != RECON_OK) {
                continue;
            }
            for (f = 0; f < nf; f++) {
                if (recon_meld_object_field(object, f, &name, &length, &value) == RECON_OK && name != NULL && length < 256
                        && memchr(name, 0, length) == NULL) {
                    char field[256];
                    memcpy(field, name, length);
                    field[length] = '\0';
                    recon_meld_object_find_field(object, field, &value);
                }
            }
        }
    }
}

#ifdef FUZZ_WALL

static void read_wall(recon_wall* wall) {
    size_t nt, no, ns, na, nf, nr, t, v, f;
    recon_wall_table* table;
    recon_wall_object* object;
    recon_meta* meta;
    const char *name, *signal, *transform;
    bool truncated, corrupt;
    msgpack_object value;
    double row[64];
    msgpack_object rowv[64];
    recon_wall_is_truncated(wall, &truncated, &corrupt);
    if (recon_wall_meta(wall, &meta) == RECON_OK) {
        read_meta(meta);
    }
    if (recon_wall_n_tables(wall, &nt) == RECON_OK) {
        for (t = 0; t < nt; t++) {
            if (recon_wall_get_table(wall, t, &table) != RECON_OK) {
                continue;
            }
            recon_wall_table_name(table, &name);
            recon_wall_find_table(wall, name, &table);
            if (recon_wall_table_meta(table, &meta) == RECON_OK) {
                read_meta(meta);
            }
            if (recon_wall_table_n_signals(table, &ns) != RECON_OK || recon_wall_table_n_aliases(table, &na) != RECON_OK) {
                continue;
            }
            for (v = 0; v < ns + na; v++) {
                if (v < ns ? recon_wall_table_signal_name(table, v, &name) != RECON_OK
                           : recon_wall_table_alias(table, v - ns, &name, &signal, &transform) != RECON_OK) {
                    continue;
                }
                if (recon_wall_table_variable_meta(table, name, &meta) == RECON_OK) {
                    read_meta(meta);
                }
                read_variable(&wall_readers, table, name);
            }
            if (recon_wall_table_n_rows(table, &nr) == RECON_OK && nr > 0) {
                recon_wall_table_read_row_double(table, 0, row, 64);
                recon_wall_table_read_row_value(table, nr - 1, rowv, 64);
                recon_wall_table_read_row_double(table, nr, row, 64);
            }
        }
    }
    if (recon_wall_n_objects(wall, &no) == RECON_OK) {
        for (t = 0; t < no; t++) {
            if (recon_wall_get_object(wall, t, &object) != RECON_OK) {
                continue;
            }
            recon_wall_object_name(object, &name);
            recon_wall_find_object(wall, name, &object);
            if (recon_wall_object_meta(object, &meta) == RECON_OK) {
                read_meta(meta);
            }
            if (recon_wall_object_n_fields(object, &nf) != RECON_OK) {
                continue;
            }
            for (f = 0; f < nf; f++) {
                if (recon_wall_object_field(object, f, &name, &value) == RECON_OK) {
                    recon_wall_object_find_field(object, name, &value);
                }
            }
        }
    }
}

int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size);
int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size) {
    buffer b = {data, size, NULL, 0, 0};
    buffer m = {NULL, 0, NULL, 0, 0};
    recon_io io = reader(&b);
    recon_wall* wall;
    recon_meld* meld;
    recon_meld_write_options options;
    if (recon_wall_open_io(&io, &wall) != RECON_OK) {
        return 0;
    }
    read_wall(wall);
    /* Converted to a meld and read back: by the input's size, uncompressed, gzip shuffled, gzip
       not shuffled, and (an eighth, being the slow part) bzip2; half single, so every
       combination is reached and the shuffle filter sees float 32 and float 64 columns */
    recon_meld_write_options_init(&options);
    switch (size & 7) {
        case 0: case 4:
            options.codec = RECON_CODEC_NONE;
            break;
        case 2: case 5: case 6:
            options.codec = RECON_CODEC_GZIP;
            break;
        case 3:
            options.codec = RECON_CODEC_GZIP;
            options.shuffle = false;
            break;
        default:
            options.codec = recon_supports_compression() ? RECON_CODEC_BZIP2 : RECON_CODEC_GZIP;
            break;
    }
    options.single = (size & 2) != 0;
    io.context = &m;
    io.read_at = buffer_read;
    io.write_at = buffer_write;
    if (recon_meld_create_io_ex(&io, &options, &meld) == RECON_OK) {
        recon_wall_to_meld(wall, meld, NULL);
        recon_meld_close(meld);
        m.data = m.out;
        m.size = m.outsize;
        io = reader(&m);
        if (recon_meld_open_io(&io, &meld) == RECON_OK) {
            read_meld(meld);
            recon_meld_close(meld);
        }
    }
    free(m.out);
    recon_wall_close(wall);
    return 0;
}

#else

int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size);
int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size) {
    buffer b = {data, size, NULL, 0, 0};
    recon_io io = reader(&b);
    recon_meld* meld;
    if (recon_meld_open_io(&io, &meld) != RECON_OK) {
        return 0;
    }
    read_meld(meld);
    recon_meld_close(meld);
    return 0;
}

#endif
