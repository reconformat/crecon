/*
 * The meld writer and wall to meld conversion: every value type, aliases, metadata, objects,
 * float 32 storage, compression (gzip through 2.1's options and 2.2's, bzip2), the shuffle
 * filter (which columns get it, aliases, the header shortened and padded), missing data, a
 * writer stopped before close, the errors, and,
 * with the fixtures directory as argument, every meld fixture written again and every wall
 * fixture converted, read back value for value.
 *
 * Copyright (c) 2026 CAE Tech Limited
 * SPDX-License-Identifier: MIT
 */
#include "test.h"
#include <math.h>

static const char* dir;

/* A meld in memory */
typedef struct {
    unsigned char* data;
    size_t size, capacity;
    size_t fail_at; /* writes reaching this offset fail; 0 for never */
    int closed;
} memory;

static int64_t memory_read(void* context, uint64_t offset, void* buffer, size_t size) {
    memory* m = (memory*) context;
    if (offset >= m->size) {
        return 0;
    }
    if (size > m->size - offset) {
        size = m->size - (size_t) offset;
    }
    memcpy(buffer, m->data + offset, size);
    return (int64_t) size;
}

static int memory_write(void* context, uint64_t offset, const void* buffer, size_t size) {
    memory* m = (memory*) context;
    unsigned char* grown;
    if (m->fail_at > 0 && offset + size >= m->fail_at) {
        return -1;
    }
    if (offset + size > m->capacity) {
        m->capacity = (size_t) (offset + size) * 2;
        grown = (unsigned char*) realloc(m->data, m->capacity);
        if (grown == NULL) {
            return -1;
        }
        m->data = grown;
    }
    memcpy(m->data + offset, buffer, size);
    if (offset + size > m->size) {
        m->size = (size_t) (offset + size);
    }
    return 0;
}

static int memory_close(void* context) {
    ((memory*) context)->closed++;
    return 0;
}

static recon_io memory_io(memory* m) {
    recon_io io;
    io.context = m;
    io.read_at = memory_read;
    io.write_at = memory_write;
    io.close = memory_close;
    return io;
}

static void memory_init(memory* m) {
    memset(m, 0, sizeof (memory));
}

static recon_meld* create(memory* m, bool compress, bool single) {
    recon_meld* meld = NULL;
    recon_meld_options options;
    recon_io io = memory_io(m);
    options.compress = compress;
    options.single = single;
    CHECK_OK(recon_meld_create_io(&io, &options, &meld));
    return meld;
}

static recon_meld* create_ex(memory* m, recon_codec codec, bool shuffle, bool single) {
    recon_meld* meld = NULL;
    recon_meld_write_options options;
    recon_io io = memory_io(m);
    recon_meld_write_options_init(&options);
    options.codec = codec;
    options.shuffle = shuffle;
    options.single = single;
    CHECK_OK(recon_meld_create_io_ex(&io, &options, &meld));
    return meld;
}

/* Opens what was written for reading (a separate io: the writer's is closed) */
static recon_meld* reopen(memory* m) {
    recon_meld* meld = NULL;
    memory* copy = m;
    recon_io io = memory_io(copy);
    io.close = NULL;
    CHECK_OK(recon_meld_open_io(&io, &meld));
    return meld;
}

static msgpack_object scalar_int(int64_t i) {
    msgpack_object o;
    if (i < 0) {
        o.type = MSGPACK_OBJECT_NEGATIVE_INTEGER;
        o.via.i64 = i;
    } else {
        o.type = MSGPACK_OBJECT_POSITIVE_INTEGER;
        o.via.u64 = (uint64_t) i;
    }
    return o;
}

static msgpack_object scalar_str(const char* s) {
    msgpack_object o;
    o.type = MSGPACK_OBJECT_STR;
    o.via.str.ptr = s;
    o.via.str.size = (uint32_t) strlen(s);
    return o;
}

/* EVERY TYPE */

#define ROWS 4

static void every_type(bool compress, bool single) {
    memory m;
    recon_meld* meld;
    recon_meld_table* table;
    recon_meld_object *object, *empty;
    recon_meta* meta;
    const double d[ROWS] = {0.1, -2.5, 1e300, 0.0};
    const float f[ROWS] = {0.1f, 1.5f, -3.25f, 0.0f};
    const int64_t i64[ROWS] = {0, -1, INT64_MIN, INT64_MAX};
    const uint64_t u64[ROWS] = {0, 1, 255, UINT64_MAX};
    const bool b[ROWS] = {true, false, false, true};
    const char* s[ROWS] = {"a", "", NULL, "a string longer than thirty-one bytes, so str 8"};
    msgpack_object inner[2], v[ROWS], value, values[ROWS];
    double dd[ROWS];
    int64_t ii[ROWS];
    bool bb[ROWS], compressed;
    size_t n;
    const char* name;
    const char* transform;

    memory_init(&m);
    meld = create(&m, compress, single);
    if (meld == NULL) {
        return;
    }
    CHECK_OK(recon_meld_meta(meld, &meta));
    CHECK_OK(recon_meta_set_string(meta, "tool", "meldwritetest"));
    CHECK_OK(recon_meld_add_object(meld, "o", &object));
    CHECK_OK(recon_meld_object_meta(object, &meta));
    CHECK_OK(recon_meta_set_int64(meta, "version", 3));
    CHECK_OK(recon_meld_add_object(meld, "e", &empty));
    CHECK_OK(recon_meld_add_table(meld, "T", &table));
    CHECK_OK(recon_meld_table_meta(table, &meta));
    CHECK_OK(recon_meta_set_string(meta, "units", "SI"));
    CHECK_OK(recon_meld_table_add_signal(table, "d"));
    CHECK_OK(recon_meld_table_add_alias(table, "neg", "d", "inv"));
    CHECK_OK(recon_meld_table_add_signal(table, "f"));
    CHECK_OK(recon_meld_table_add_signal(table, "i"));
    CHECK_OK(recon_meld_table_add_alias(table, "lin", "i", "aff(2, 1)"));
    CHECK_OK(recon_meld_table_add_alias(table, "plain", "i", ""));
    CHECK_OK(recon_meld_table_add_signal(table, "u"));
    CHECK_OK(recon_meld_table_add_signal(table, "b"));
    CHECK_OK(recon_meld_table_add_signal(table, "s"));
    CHECK_OK(recon_meld_table_add_signal(table, "v"));
    CHECK_OK(recon_meld_table_variable_meta(table, "d", &meta));
    CHECK_OK(recon_meta_set_string(meta, "units", "m"));
    CHECK_OK(recon_meld_table_variable_meta(table, "neg", &meta));
    CHECK_OK(recon_meta_set_bool(meta, "derived", true));
    /* Getters only read */
    CHECK_STATUS(recon_meta_n_keys(meta, &n), RECON_WRONG_MODE);

    CHECK_OK(recon_meld_table_write_double(table, "d", d, ROWS));
    CHECK_OK(recon_meld_table_write_float(table, "f", f, ROWS));
    CHECK_OK(recon_meld_table_write_int64(table, "i", i64, ROWS));
    CHECK_OK(recon_meld_table_write_uint64(table, "u", u64, ROWS));
    CHECK_OK(recon_meld_table_write_bool(table, "b", b, ROWS));
    CHECK_OK(recon_meld_table_write_string(table, "s", s, ROWS));
    inner[0] = scalar_int(-7);
    inner[1].type = MSGPACK_OBJECT_FLOAT64;
    inner[1].via.f64 = 0.1;
    v[0].type = MSGPACK_OBJECT_ARRAY;
    v[0].via.array.size = 2;
    v[0].via.array.ptr = inner;
    v[1].type = MSGPACK_OBJECT_NIL;
    v[2] = scalar_str("x");
    v[3].type = MSGPACK_OBJECT_FLOAT64;
    v[3].via.f64 = 2.5;
    CHECK_OK(recon_meld_table_write_value(table, "v", v, ROWS));
    /* Metadata is part of the header: fixed once the first column is written */
    CHECK_OK(recon_meld_meta(meld, &meta));
    CHECK_STATUS(recon_meta_set_string(meta, "late", "x"), RECON_ALREADY_FINALIZED);

    CHECK_OK(recon_meld_object_begin_fields(object));
    CHECK_OK(recon_meld_object_write_double(object, "x", 0.1));
    CHECK_OK(recon_meld_object_write_int64(object, "n", -42));
    CHECK_OK(recon_meld_object_write_bool(object, "ok", true));
    CHECK_OK(recon_meld_object_write_string(object, "name", "obj"));
    CHECK_OK(recon_meld_object_write_value(object, "list", &(v[0])));
    CHECK_OK(recon_meld_object_end_fields(object));
    CHECK_OK(recon_meld_object_begin_fields(empty));
    CHECK_OK(recon_meld_object_end_fields(empty));
    CHECK_OK(recon_meld_close(meld));
    CHECK(m.closed == 1, "io closed %d times", m.closed);

    meld = reopen(&m);
    if (meld == NULL) {
        free(m.data);
        return;
    }
    CHECK_OK(recon_meld_is_compressed(meld, &compressed));
    CHECK(compressed == compress, "compressed %d", (int) compressed);
    CHECK_OK(recon_meld_meta(meld, &meta));
    CHECK(meta_string_is(meta, "tool", "meldwritetest") && meta_size(meta) == 1, "fmeta");
    CHECK_OK(recon_meld_find_table(meld, "T", &table));
    CHECK_OK(recon_meld_table_meta(table, &meta));
    CHECK(meta_string_is(meta, "units", "SI"), "tmeta");
    CHECK_OK(recon_meld_table_variable_meta(table, "d", &meta));
    CHECK(meta_string_is(meta, "units", "m"), "vmeta d");
    CHECK_OK(recon_meld_table_variable_meta(table, "neg", &meta));
    CHECK(meta_size(meta) == 1, "vmeta neg");
    CHECK_OK(recon_meld_table_variable_meta(table, "f", &meta));
    CHECK(meta_size(meta) == 0, "vmeta f");

    /* Declaration order, signals and aliases together */
    CHECK_OK(recon_meld_table_n_variables(table, &n));
    CHECK(n == 10, "%zu variables", n);
    CHECK_OK(recon_meld_table_variable(table, 1, &name, &transform));
    CHECK(strcmp(name, "neg") == 0 && transform != NULL && strcmp(transform, "inv") == 0, "variable 1 %s", name);
    CHECK_OK(recon_meld_table_variable(table, 5, &name, &transform));
    CHECK(strcmp(name, "plain") == 0 && transform == NULL, "variable 5 %s", name);

    CHECK_OK(recon_meld_table_n_rows(table, &n));
    CHECK(n == ROWS, "%zu rows", n);
    CHECK_OK(recon_meld_table_read_value(table, "d", values, ROWS, &n));
    CHECK(values[0].type == (single ? MSGPACK_OBJECT_FLOAT32 : MSGPACK_OBJECT_FLOAT64), "d stored as type %d", (int) values[0].type);
    CHECK_OK(recon_meld_table_read_double(table, "d", dd, ROWS, &n));
    if (single) {
        CHECK(dd[0] == (double) 0.1f && isinf(dd[2]), "d as float 32: %.17g %g", dd[0], dd[2]);
    } else {
        CHECK(dd[0] == 0.1 && dd[1] == -2.5 && dd[2] == 1e300, "d %.17g %g %g", dd[0], dd[1], dd[2]);
    }
    CHECK_OK(recon_meld_table_read_double(table, "neg", dd, ROWS, &n));
    CHECK(dd[1] == 2.5, "neg %g", dd[1]);
    CHECK_OK(recon_meld_table_read_value(table, "f", values, ROWS, &n));
    CHECK(values[0].type == MSGPACK_OBJECT_FLOAT32 && values[0].via.f64 == (double) 0.1f, "f");
    CHECK_OK(recon_meld_table_read_int64(table, "i", ii, ROWS, &n));
    CHECK(ii[1] == -1 && ii[2] == INT64_MIN && ii[3] == INT64_MAX, "i");
    CHECK_OK(recon_meld_table_read_double(table, "lin", dd, ROWS, &n));
    CHECK(dd[0] == 1.0 && dd[1] == -1.0, "lin %g %g", dd[0], dd[1]);
    CHECK_OK(recon_meld_table_read_value(table, "plain", values, ROWS, &n));
    CHECK(values[3].type == MSGPACK_OBJECT_POSITIVE_INTEGER && values[3].via.u64 == (uint64_t) INT64_MAX, "plain");
    CHECK_OK(recon_meld_table_read_value(table, "u", values, ROWS, &n));
    CHECK(values[3].type == MSGPACK_OBJECT_POSITIVE_INTEGER && values[3].via.u64 == UINT64_MAX, "u");
    CHECK_OK(recon_meld_table_read_bool(table, "b", bb, ROWS, &n));
    CHECK(bb[0] && !bb[1] && !bb[2] && bb[3], "b");
    CHECK_OK(recon_meld_table_read_value(table, "s", values, ROWS, &n));
    CHECK(str_is(&values[0], "a") && str_is(&values[1], "") && values[2].type == MSGPACK_OBJECT_NIL
            && str_is(&values[3], s[3]), "s");
    CHECK_OK(recon_meld_table_read_value(table, "v", values, ROWS, &n));
    CHECK(values[0].type == MSGPACK_OBJECT_ARRAY && values[0].via.array.size == 2
            && values[0].via.array.ptr[0].type == MSGPACK_OBJECT_NEGATIVE_INTEGER
            && values[0].via.array.ptr[1].type == (single ? MSGPACK_OBJECT_FLOAT32 : MSGPACK_OBJECT_FLOAT64)
            && values[1].type == MSGPACK_OBJECT_NIL && str_is(&values[2], "x"), "v");

    CHECK_OK(recon_meld_find_object(meld, "o", &object));
    CHECK_OK(recon_meld_object_meta(object, &meta));
    CHECK(recon_meta_get_value(meta, "version", &value) == RECON_OK && value.via.u64 == 3, "ometa");
    CHECK_OK(recon_meld_object_n_fields(object, &n));
    CHECK(n == 5, "%zu fields", n);
    CHECK_OK(recon_meld_object_find_field(object, "n", &value));
    CHECK(value.type == MSGPACK_OBJECT_NEGATIVE_INTEGER && value.via.i64 == -42, "field n");
    CHECK_OK(recon_meld_object_find_field(object, "x", &value));
    CHECK(value.via.f64 == (single ? (double) 0.1f : 0.1), "field x %.17g", value.via.f64);
    CHECK_OK(recon_meld_object_find_field(object, "name", &value));
    CHECK(str_is(&value, "obj"), "field name");
    CHECK_OK(recon_meld_find_object(meld, "e", &empty));
    CHECK_OK(recon_meld_object_n_fields(empty, &n));
    CHECK(n == 0, "empty object has %zu fields", n);
    CHECK_OK(recon_meld_close(meld));
    free(m.data);
}

/* MISSING DATA AND STOPPED WRITERS */

static void missing(bool compress) {
    memory m, snapshot;
    recon_meld* meld;
    recon_meld_table* table;
    recon_meld_object* object;
    recon_meta* meta;
    const double a[2] = {1.0, 2.0};
    double d[2];
    size_t n;

    memory_init(&m);
    meld = create(&m, compress, false);
    if (meld == NULL) {
        return;
    }
    CHECK_OK(recon_meld_meta(meld, &meta));
    CHECK_OK(recon_meta_set_string(meta, "k", "v"));
    CHECK_OK(recon_meld_add_table(meld, "T", &table));
    CHECK_OK(recon_meld_table_add_signal(table, "a"));
    CHECK_OK(recon_meld_table_add_signal(table, "b"));
    CHECK_OK(recon_meld_table_add_alias(table, "c", "b", NULL));
    CHECK_OK(recon_meld_add_object(meld, "o", &object));
    CHECK_OK(recon_meld_table_write_double(table, "a", a, 2));

    /* A writer stopped here: the header still has its placeholders, so nothing reads */
    snapshot = m;
    snapshot.data = (unsigned char*) malloc(m.size);
    memcpy(snapshot.data, m.data, m.size);
    {
        recon_meld* stopped = reopen(&snapshot);
        if (stopped != NULL) {
            CHECK_OK(recon_meld_meta(stopped, &meta));
            CHECK(meta_string_is(meta, "k", "v"), "stopped meld's metadata");
            CHECK_OK(recon_meld_find_table(stopped, "T", &table));
            CHECK_STATUS(recon_meld_table_read_double(table, "a", d, 2, &n), RECON_MISSING_DATA);
            CHECK_OK(recon_meld_table_n_rows(table, &n));
            CHECK(n == 0, "stopped meld has %zu rows", n);
            CHECK_OK(recon_meld_close(stopped));
        }
        free(snapshot.data);
    }

    /* Closed with b and o never written: complete, they are missing */
    CHECK_STATUS(recon_meld_close(meld), RECON_MISSING_DATA);
    meld = reopen(&m);
    if (meld != NULL) {
        CHECK_OK(recon_meld_find_table(meld, "T", &table));
        CHECK_OK(recon_meld_table_read_double(table, "a", d, 2, &n));
        CHECK(n == 2 && d[1] == 2.0, "a");
        CHECK_STATUS(recon_meld_table_read_double(table, "b", d, 2, &n), RECON_MISSING_DATA);
        CHECK_STATUS(recon_meld_table_read_double(table, "c", d, 2, &n), RECON_MISSING_DATA);
        CHECK_OK(recon_meld_find_object(meld, "o", &object));
        CHECK_STATUS(recon_meld_object_n_fields(object, &n), RECON_MISSING_DATA);
        CHECK_OK(recon_meld_close(meld));
    }
    free(m.data);
}

/* ERRORS */

static void errors(void) {
    memory m;
    recon_meld* meld;
    recon_meld_table *table, *other;
    recon_meld_object* object;
    recon_meta* meta;
    const double a[2] = {1.0, 2.0};
    double d[2];
    size_t n;

    memory_init(&m);
    meld = create(&m, false, false);
    if (meld == NULL) {
        return;
    }
    CHECK_OK(recon_meld_add_table(meld, "T", &table));
    CHECK_STATUS(recon_meld_add_table(meld, "T", &other), RECON_NAME_NOT_UNIQUE);
    CHECK_STATUS(recon_meld_add_object(meld, "T", &object), RECON_NAME_NOT_UNIQUE);
    CHECK_OK(recon_meld_add_object(meld, "o", &object));
    CHECK_STATUS(recon_meld_add_table(meld, "o", &other), RECON_NAME_NOT_UNIQUE);
    CHECK_OK(recon_meld_table_add_signal(table, "a"));
    CHECK_OK(recon_meld_table_add_signal(table, "b"));
    CHECK_STATUS(recon_meld_table_add_signal(table, "a"), RECON_NAME_NOT_UNIQUE);
    CHECK_OK(recon_meld_table_add_alias(table, "x", "a", "aff(2,0)"));
    CHECK_STATUS(recon_meld_table_add_alias(table, "a", "b", NULL), RECON_NAME_NOT_UNIQUE);
    /* Aliases of aliases and of nothing; transforms checked (8.1) */
    CHECK_STATUS(recon_meld_table_add_alias(table, "y", "x", NULL), RECON_NOT_FOUND);
    CHECK_STATUS(recon_meld_table_add_alias(table, "y", "nope", NULL), RECON_NOT_FOUND);
    CHECK_STATUS(recon_meld_table_add_alias(table, "y", "a", "aff(2)"), RECON_INVALID_TRANSFORM);
    /* Not readable while written */
    CHECK_STATUS(recon_meld_table_read_double(table, "a", d, 2, &n), RECON_WRONG_MODE);

    CHECK_OK(recon_meld_table_write_double(table, "a", a, 2));
    CHECK_STATUS(recon_meld_table_add_signal(table, "c"), RECON_ALREADY_FINALIZED);
    CHECK_STATUS(recon_meld_finalize(meld), RECON_ALREADY_FINALIZED);
    CHECK_OK(recon_meld_meta(meld, &meta));
    CHECK_STATUS(recon_meta_set_bool(meta, "late", true), RECON_ALREADY_FINALIZED);
    CHECK_STATUS(recon_meld_table_write_double(table, "a", a, 2), RECON_ALREADY_DEFINED);
    CHECK_STATUS(recon_meld_table_write_double(table, "x", a, 2), RECON_TYPE_MISMATCH);
    CHECK_STATUS(recon_meld_table_write_double(table, "nope", a, 2), RECON_NOT_FOUND);
    CHECK_STATUS(recon_meld_table_write_double(table, "b", a, 1), RECON_INCOMPLETE_ROW);
    CHECK_STATUS(recon_meld_table_write_double(table, "b", NULL, 2), RECON_INVALID_ARGUMENT);
    CHECK_STATUS(recon_meld_table_read_double(table, "a", d, 2, &n), RECON_WRONG_MODE);

    CHECK_STATUS(recon_meld_object_write_int64(object, "f", 1), RECON_INCOMPLETE_FIELD);
    CHECK_STATUS(recon_meld_object_end_fields(object), RECON_INCOMPLETE_FIELD);
    CHECK_OK(recon_meld_object_begin_fields(object));
    CHECK_STATUS(recon_meld_object_begin_fields(object), RECON_ALREADY_DEFINED);
    CHECK_OK(recon_meld_object_write_int64(object, "f", 1));
    CHECK_STATUS(recon_meld_object_write_int64(object, "f", 2), RECON_ALREADY_DEFINED);
    CHECK_STATUS(recon_meld_object_write_string(object, "g", NULL), RECON_INVALID_ARGUMENT);
    CHECK_OK(recon_meld_object_cancel_fields(object));
    CHECK_OK(recon_meld_object_begin_fields(object));
    CHECK_OK(recon_meld_object_write_int64(object, "f", 2));
    CHECK_OK(recon_meld_object_end_fields(object));
    CHECK_STATUS(recon_meld_object_begin_fields(object), RECON_ALREADY_DEFINED);
    CHECK_OK(recon_meld_table_write_double(table, "b", a, 2));
    CHECK_OK(recon_meld_close(meld));
    free(m.data);

    /* Fields begun and never ended: dropped, and said so */
    memory_init(&m);
    meld = create(&m, false, false);
    if (meld != NULL) {
        CHECK_OK(recon_meld_add_object(meld, "o", &object));
        CHECK_OK(recon_meld_object_begin_fields(object));
        CHECK_OK(recon_meld_object_write_bool(object, "f", true));
        CHECK_STATUS(recon_meld_close(meld), RECON_INCOMPLETE_FIELD);
    }
    free(m.data);

    /* A write that fails: reported, and every later write refused with it */
    memory_init(&m);
    m.fail_at = 300;
    meld = create(&m, false, false);
    if (meld != NULL) {
        double big[100] = {0};
        CHECK_OK(recon_meld_add_table(meld, "T", &table));
        CHECK_OK(recon_meld_table_add_signal(table, "a"));
        CHECK_OK(recon_meld_table_add_signal(table, "b"));
        CHECK_STATUS(recon_meld_table_write_double(table, "a", big, 100), RECON_WRITE_ERROR);
        CHECK_STATUS(recon_meld_table_write_double(table, "b", big, 100), RECON_WRITE_ERROR);
        CHECK_STATUS(recon_meld_close(meld), RECON_WRITE_ERROR);
        CHECK(m.closed == 1, "io closed %d times", m.closed);
    }
    free(m.data);

    /* No bzip2: bzip2 refused up front; a codec that is not one, always */
    {
        recon_meld_write_options options;
        recon_io io;
        memory_init(&m);
        io = memory_io(&m);
        recon_meld_write_options_init(&options);
        options.codec = RECON_CODEC_UNKNOWN;
        meld = (recon_meld*) &m;
        CHECK_STATUS(recon_meld_create_io_ex(&io, &options, &meld), RECON_INVALID_ARGUMENT);
        CHECK(meld == NULL, "handle set on failure");
        options.codec = (recon_codec) 42;
        CHECK_STATUS(recon_meld_create_ex("never.mld", &options, &meld), RECON_INVALID_ARGUMENT);
        if (!recon_supports_compression()) {
            options.codec = RECON_CODEC_BZIP2;
            meld = (recon_meld*) &m;
            CHECK_STATUS(recon_meld_create_io_ex(&io, &options, &meld), RECON_UNSUPPORTED);
            CHECK(meld == NULL, "handle set on failure");
        }
    }
    CHECK_STATUS(recon_meld_create_io(NULL, NULL, &meld), RECON_INVALID_ARGUMENT);
}

/* A LARGER MELD */

static void large(bool compress) {
    enum { N = 20000, COLUMNS = 20 };
    memory m;
    recon_meld* meld;
    recon_meld_table* table;
    char name[16];
    double* column = (double*) malloc(N * sizeof (double));
    double* back = (double*) malloc(N * sizeof (double));
    size_t i, c, n;
    int wrong = 0;
    memory_init(&m);
    meld = create(&m, compress, false);
    if (meld == NULL || column == NULL || back == NULL) {
        free(column);
        free(back);
        return;
    }
    CHECK_OK(recon_meld_add_table(meld, "T", &table));
    for (c = 0; c < COLUMNS; c++) {
        snprintf(name, sizeof name, "s%zu", c);
        CHECK_OK(recon_meld_table_add_signal(table, name));
    }
    for (c = 0; c < COLUMNS; c++) {
        for (i = 0; i < N; i++) {
            column[i] = (double) i * (double) (c + 1) / 7.0;
        }
        snprintf(name, sizeof name, "s%zu", c);
        CHECK_OK(recon_meld_table_write_double(table, name, column, N));
    }
    CHECK_OK(recon_meld_close(meld));
    meld = reopen(&m);
    if (meld != NULL) {
        CHECK_OK(recon_meld_find_table(meld, "T", &table));
        for (c = 0; c < COLUMNS; c += 7) {
            snprintf(name, sizeof name, "s%zu", c);
            CHECK_OK(recon_meld_table_read_double(table, name, back, N, &n));
            for (i = 0; i < n; i++) {
                wrong += back[i] != (double) i * (double) (c + 1) / 7.0;
            }
            CHECK(n == N && wrong == 0, "%s: %zu rows, %d wrong", name, n, wrong);
        }
        CHECK_OK(recon_meld_close(meld));
    }
    printf("%d x %d doubles: %zu bytes%s\n", N, COLUMNS, m.size, compress ? " compressed" : "");
    free(m.data);
    free(column);
    free(back);
}

/* MANY VARIABLES: found by name through the index as it grows (and its metadata's) */

static void many_variables(void) {
    enum { SIGNALS = 5000 };
    memory m;
    recon_meld* meld;
    recon_meld_table* table;
    recon_meta* meta;
    char name[32], base[32];
    double row[2], back[2];
    int64_t tag;
    size_t i, n;
    int wrong = 0;
    memory_init(&m);
    meld = create(&m, false, false);
    if (meld == NULL) {
        return;
    }
    CHECK_OK(recon_meld_add_table(meld, "T", &table));
    for (i = 0; i < SIGNALS; i++) {
        snprintf(name, sizeof name, "s%zu", i);
        CHECK_OK(recon_meld_table_add_signal(table, name));
        if (i % 10 == 0) {
            snprintf(name, sizeof name, "a%zu", i);
            snprintf(base, sizeof base, "s%zu", i);
            CHECK_OK(recon_meld_table_add_alias(table, name, base, "inv"));
            CHECK_OK(recon_meld_table_variable_meta(table, name, &meta));
            CHECK_OK(recon_meta_set_int64(meta, "i", (int64_t) i));
        }
    }
    /* Names already taken, wherever they are in the index */
    CHECK_STATUS(recon_meld_table_add_signal(table, "s4999"), RECON_NAME_NOT_UNIQUE);
    CHECK_STATUS(recon_meld_table_add_alias(table, "a0", "s1", NULL), RECON_NAME_NOT_UNIQUE);
    CHECK_STATUS(recon_meld_table_add_alias(table, "b", "s5000", NULL), RECON_NOT_FOUND);
    for (i = 0; i < SIGNALS; i++) {
        snprintf(name, sizeof name, "s%zu", i);
        row[0] = (double) i;
        row[1] = (double) i + 0.5;
        CHECK_OK(recon_meld_table_write_double(table, name, row, 2));
    }
    CHECK_OK(recon_meld_close(meld));
    meld = reopen(&m);
    if (meld != NULL) {
        CHECK_OK(recon_meld_find_table(meld, "T", &table));
        CHECK_OK(recon_meld_table_n_variables(table, &n));
        CHECK(n == SIGNALS + SIGNALS / 10, "%zu variables", n);
        /* In reverse, so nothing is found by being next */
        for (i = SIGNALS; i-- > 0;) {
            snprintf(name, sizeof name, "s%zu", i);
            wrong += recon_meld_table_read_double(table, name, back, 2, &n) != RECON_OK || back[1] != (double) i + 0.5;
            if (i % 10 == 0) {
                snprintf(name, sizeof name, "a%zu", i);
                wrong += recon_meld_table_read_double(table, name, back, 2, &n) != RECON_OK || back[1] != -((double) i + 0.5);
                wrong += recon_meld_table_variable_meta(table, name, &meta) != RECON_OK
                        || recon_meta_get_int64(meta, "i", &tag) != RECON_OK || tag != (int64_t) i;
            }
        }
        CHECK(wrong == 0, "%d variables read wrong", wrong);
        CHECK_STATUS(recon_meld_table_read_double(table, "s5000", back, 2, &n), RECON_NOT_FOUND);
        CHECK_STATUS(recon_meld_table_read_double(table, "", back, 2, &n), RECON_NOT_FOUND);
        CHECK_OK(recon_meld_close(meld));
    }
    free(m.data);
}

/* FIXTURES WRITTEN AGAIN */

/* Two metadata maps: the same entries in the same order */
static bool same_meta(recon_meta* a, recon_meta* b) {
    size_t na, nb, i, la, lb;
    const char *ka, *kb;
    msgpack_object va, vb;
    if (recon_meta_n_keys(a, &na) != RECON_OK || recon_meta_n_keys(b, &nb) != RECON_OK || na != nb) {
        return false;
    }
    for (i = 0; i < na; i++) {
        if (recon_meta_entry(a, i, &ka, &la, &va) != RECON_OK || recon_meta_entry(b, i, &kb, &lb, &vb) != RECON_OK) {
            return false;
        }
        /* Keys that are not strings are not copied */
        if (ka == NULL) {
            continue;
        }
        if (kb == NULL || la != lb || memcmp(ka, kb, la) != 0 || !msgpack_object_equal(va, vb)) {
            return false;
        }
    }
    return true;
}

static void read_all(recon_status (*read)(void*, const char*, msgpack_object*, size_t, size_t*), void* table,
        const char* name, msgpack_object** values, size_t* n, recon_status* status) {
    *values = NULL;
    *status = read(table, name, NULL, 0, n);
    if (*status == RECON_BUFFER_TOO_SMALL) {
        *values = (msgpack_object*) malloc((*n + 1) * sizeof (msgpack_object));
        *status = read(table, name, *values, *n, n);
    }
}

static recon_status meld_read(void* t, const char* v, msgpack_object* values, size_t c, size_t* n) {
    return recon_meld_table_read_value((recon_meld_table*) t, v, values, c, n);
}

static recon_status wall_read(void* t, const char* v, msgpack_object* values, size_t c, size_t* n) {
    return recon_wall_table_read_value((recon_wall_table*) t, v, values, c, n);
}

/* A variable of the original (read) and of the copy: the same values, read the same way */
static void same_variable(const char* where, recon_status (*read)(void*, const char*, msgpack_object*, size_t, size_t*),
        void* from, recon_meld_table* to, const char* name) {
    msgpack_object *a, *b;
    size_t na, nb, i;
    recon_status sa, sb;
    read_all(read, from, name, &a, &na, &sa);
    read_all(meld_read, to, name, &b, &nb, &sb);
    if (sa == RECON_INVALID_TRANSFORM) {
        /* An alias a meld cannot store is left out */
        CHECK(sb == RECON_NOT_FOUND, "%s %s: unreadable alias copied (%s)", where, name, recon_status_string(sb));
    } else {
        CHECK(sa == sb, "%s %s: %s, copy %s", where, name, recon_status_string(sa), recon_status_string(sb));
        CHECK(sa != RECON_OK || na == nb, "%s %s: %zu values, copy %zu", where, name, na, nb);
        for (i = 0; sa == RECON_OK && sb == RECON_OK && i < na && i < nb; i++) {
            if (!msgpack_object_equal(a[i], b[i])) {
                CHECK(0, "%s %s: value %zu differs", where, name, i);
                break;
            }
        }
    }
    free(a);
    free(b);
}

static bool same_fields(recon_meld_object* copy, size_t n, recon_status (*field)(void*, size_t, const char**, msgpack_object*),
        void* original) {
    size_t m, i;
    const char* name;
    msgpack_object a, b;
    if (recon_meld_object_n_fields(copy, &m) != RECON_OK || m != n) {
        return false;
    }
    for (i = 0; i < n; i++) {
        if (field(original, i, &name, &a) != RECON_OK || recon_meld_object_find_field(copy, name, &b) != RECON_OK
                || !msgpack_object_equal(a, b)) {
            return false;
        }
    }
    return true;
}

/* A meld read and written again, every variable a signal (a meld does not record aliases) */
static void rewrite_meld(const char* file, recon_codec codec) {
    char path[1024];
    memory m;
    recon_meld *from, *to;
    recon_meld_table *ft, *tt;
    recon_meld_object *fo, *to_object;
    recon_meta *fm, *tm;
    size_t nt, no, nv, nf, t, v, f, n, length;
    const char *name, *transform;
    msgpack_object* values;
    msgpack_object value;
    recon_status status;
    char* key;
    snprintf(path, sizeof path, "%s/%s", dir, file);
    CHECK_OK(recon_meld_open(path, &from));
    if (from == NULL) {
        return;
    }
    memory_init(&m);
    to = create_ex(&m, codec, true, false);
    if (to == NULL) {
        recon_meld_close(from);
        return;
    }
    /* Declarations */
    CHECK_OK(recon_meld_meta(from, &fm));
    CHECK_OK(recon_meld_meta(to, &tm));
    CHECK_OK(recon_meld_n_tables(from, &nt));
    CHECK_OK(recon_meld_n_objects(from, &no));
    {
        size_t k, nk;
        CHECK_OK(recon_meta_n_keys(fm, &nk));
        for (k = 0; k < nk; k++) {
            CHECK_OK(recon_meta_entry(fm, k, &name, &length, &value));
            if (name != NULL) {
                key = (char*) malloc(length + 1);
                memcpy(key, name, length);
                key[length] = '\0';
                CHECK_OK(recon_meta_set_value(tm, key, &value));
                free(key);
            }
        }
    }
    for (t = 0; t < nt; t++) {
        CHECK_OK(recon_meld_get_table(from, t, &ft));
        CHECK_OK(recon_meld_table_name(ft, &name));
        CHECK_OK(recon_meld_add_table(to, name, &tt));
        CHECK_OK(recon_meld_table_n_variables(ft, &nv));
        for (v = 0; v < nv; v++) {
            CHECK_OK(recon_meld_table_variable(ft, v, &name, &transform));
            CHECK_OK(recon_meld_table_add_signal(tt, name));
        }
    }
    for (t = 0; t < no; t++) {
        CHECK_OK(recon_meld_get_object(from, t, &fo));
        CHECK_OK(recon_meld_object_name(fo, &name));
        CHECK_OK(recon_meld_add_object(to, name, &to_object));
    }
    /* Data: each variable as read (transformed); a missing one left unwritten */
    for (t = 0; t < nt; t++) {
        tt = NULL;
        CHECK_OK(recon_meld_get_table(from, t, &ft));
        CHECK_OK(recon_meld_get_table(to, t, &tt));
        CHECK_OK(recon_meld_table_n_variables(ft, &nv));
        for (v = 0; v < nv; v++) {
            CHECK_OK(recon_meld_table_variable(ft, v, &name, &transform));
            read_all(meld_read, ft, name, &values, &n, &status);
            if (status == RECON_OK) {
                CHECK_OK(recon_meld_table_write_value(tt, name, values, n));
            }
            free(values);
        }
    }
    for (t = 0; t < no; t++) {
        CHECK_OK(recon_meld_get_object(from, t, &fo));
        CHECK_OK(recon_meld_get_object(to, t, &to_object));
        if (recon_meld_object_n_fields(fo, &nf) == RECON_OK) {
            CHECK_OK(recon_meld_object_begin_fields(to_object));
            for (f = 0; f < nf; f++) {
                CHECK_OK(recon_meld_object_field(fo, f, &name, &length, &value));
                key = (char*) malloc(length + 1);
                memcpy(key, name, length);
                key[length] = '\0';
                CHECK_OK(recon_meld_object_write_value(to_object, key, &value));
                free(key);
            }
            CHECK_OK(recon_meld_object_end_fields(to_object));
        }
    }
    status = recon_meld_close(to);
    CHECK(status == RECON_OK || status == RECON_MISSING_DATA, "%s: closing %s", file, recon_status_string(status));

    /* Read back: the same */
    to = reopen(&m);
    if (to != NULL) {
        CHECK_OK(recon_meld_meta(to, &tm));
        CHECK(same_meta(fm, tm), "%s: file metadata", file);
        for (t = 0; t < nt; t++) {
            CHECK_OK(recon_meld_get_table(from, t, &ft));
            CHECK_OK(recon_meld_get_table(to, t, &tt));
            CHECK_OK(recon_meld_table_n_variables(ft, &nv));
            for (v = 0; v < nv; v++) {
                CHECK_OK(recon_meld_table_variable(ft, v, &name, &transform));
                same_variable(file, meld_read, ft, tt, name);
            }
        }
        for (t = 0; t < no; t++) {
            CHECK_OK(recon_meld_get_object(from, t, &fo));
            CHECK_OK(recon_meld_get_object(to, t, &to_object));
            if (recon_meld_object_n_fields(fo, &nf) == RECON_OK) {
                size_t i;
                CHECK_OK(recon_meld_object_n_fields(to_object, &n));
                CHECK(n == nf, "%s: %zu fields, copy %zu", file, nf, n);
                for (i = 0; i < nf && i < n; i++) {
                    msgpack_object a, b;
                    const char *an, *bn;
                    size_t al, bl;
                    CHECK_OK(recon_meld_object_field(fo, i, &an, &al, &a));
                    CHECK_OK(recon_meld_object_field(to_object, i, &bn, &bl, &b));
                    CHECK(al == bl && memcmp(an, bn, al) == 0 && msgpack_object_equal(a, b), "%s: field %zu", file, i);
                }
            }
        }
        CHECK_OK(recon_meld_close(to));
    }
    CHECK_OK(recon_meld_close(from));
    free(m.data);
}

static recon_status wall_field(void* object, size_t i, const char** name, msgpack_object* value) {
    return recon_wall_object_field((recon_wall_object*) object, i, name, value);
}

/* A wall converted to a meld: every signal and alias, metadata and object the same */
static void convert_wall(const char* file, recon_codec codec, bool shuffle) {
    char path[1024];
    memory m;
    recon_wall* wall;
    recon_meld* meld;
    recon_wall_table* wt;
    recon_meld_table* mt;
    recon_wall_object* wo;
    recon_meld_object* mo;
    recon_meta *a, *b;
    size_t nt, no, ns, na, nf, t, v, skipped = 99;
    const char *name, *signal, *transform;
    snprintf(path, sizeof path, "%s/%s", dir, file);
    CHECK_OK(recon_wall_open(path, &wall));
    if (wall == NULL) {
        return;
    }
    memory_init(&m);
    meld = create_ex(&m, codec, shuffle, false);
    if (meld != NULL) {
        CHECK_OK(recon_wall_to_meld(wall, meld, &skipped));
        CHECK_OK(recon_meld_close(meld));
    }
    meld = reopen(&m);
    if (meld != NULL) {
        CHECK_OK(recon_wall_meta(wall, &a));
        CHECK_OK(recon_meld_meta(meld, &b));
        CHECK(same_meta(a, b), "%s: file metadata", file);
        CHECK_OK(recon_wall_n_tables(wall, &nt));
        for (t = 0; t < nt; t++) {
            CHECK_OK(recon_wall_get_table(wall, t, &wt));
            CHECK_OK(recon_wall_table_name(wt, &name));
            CHECK_OK(recon_meld_find_table(meld, name, &mt));
            CHECK_OK(recon_wall_table_meta(wt, &a));
            CHECK_OK(recon_meld_table_meta(mt, &b));
            CHECK(same_meta(a, b), "%s: table %s metadata", file, name);
            CHECK_OK(recon_wall_table_n_signals(wt, &ns));
            CHECK_OK(recon_wall_table_n_aliases(wt, &na));
            for (v = 0; v < ns + na; v++) {
                if (v < ns) {
                    CHECK_OK(recon_wall_table_signal_name(wt, v, &name));
                } else {
                    CHECK_OK(recon_wall_table_alias(wt, v - ns, &name, &signal, &transform));
                }
                same_variable(file, wall_read, wt, mt, name);
                if (recon_meld_table_variable_meta(mt, name, &b) == RECON_OK) {
                    CHECK_OK(recon_wall_table_variable_meta(wt, name, &a));
                    CHECK(same_meta(a, b), "%s: %s metadata", file, name);
                }
            }
        }
        CHECK_OK(recon_wall_n_objects(wall, &no));
        for (t = 0; t < no; t++) {
            CHECK_OK(recon_wall_get_object(wall, t, &wo));
            CHECK_OK(recon_wall_object_name(wo, &name));
            CHECK_OK(recon_meld_find_object(meld, name, &mo));
            CHECK_OK(recon_wall_object_meta(wo, &a));
            CHECK_OK(recon_meld_object_meta(mo, &b));
            CHECK(same_meta(a, b), "%s: object %s metadata", file, name);
            CHECK_OK(recon_wall_object_n_fields(wo, &nf));
            CHECK(same_fields(mo, nf, wall_field, wo), "%s: object %s fields", file, name);
        }
        CHECK_OK(recon_meld_close(meld));
    }
    CHECK_OK(recon_wall_close(wall));
    free(m.data);
}

static void fixtures(void) {
    const char* melds[] = {"meld-float64/float64.mld", "meld-float32/float32.mld", "meld-compressed/compressed.mld",
        "meld-gzip/gzip.mld", "meld-gzip-shuffle/shuffle.mld",
        "meld-types/types.mld", "meld-unicode/unicode.mld", "meld-empty/empty.mld", "meld-jrecon-style/jrecon-style.mld",
        "meld-wide-reservation/wide-reservation.mld", "meld-tolerant/tolerant.mld", "legacy-pyrecon-py2-meld/fullRobot.mld"};
    const char* walls[] = {"wall-basic/basic.wll", "wall-full/full.wll", "wall-interleaved/interleaved.wll",
        "wall-tolerant/tolerant.wll", "wall-empty/empty.wll", "wall-truncated-entry/truncated-entry.wll",
        "wall-truncated-length/truncated-length.wll", "legacy-crecon-wall/crecon.wll", "legacy-crecon-broken-wall/crecon-broken.wll"};
    size_t i;
    for (i = 0; i < sizeof melds / sizeof melds[0]; i++) {
        if (recon_supports_compression() || strstr(melds[i], "compressed") == NULL) {
            rewrite_meld(melds[i], RECON_CODEC_NONE);
            rewrite_meld(melds[i], RECON_CODEC_GZIP);
        }
    }
    for (i = 0; i < sizeof walls / sizeof walls[0]; i++) {
        convert_wall(walls[i], RECON_CODEC_NONE, false);
        convert_wall(walls[i], RECON_CODEC_GZIP, true);
        convert_wall(walls[i], RECON_CODEC_GZIP, false);
        if (recon_supports_compression()) {
            convert_wall(walls[i], RECON_CODEC_BZIP2, true);
        }
    }
}

/* CODECS AND THE SHUFFLE FILTER */

static const msgpack_object* map_get(const msgpack_object* map, const char* key) {
    uint32_t i;
    for (i = 0; map != NULL && map->type == MSGPACK_OBJECT_MAP && i < map->via.map.size; i++) {
        if (str_is(&(map->via.map.ptr[i].key), key)) {
            return &(map->via.map.ptr[i].val);
        }
    }
    return NULL;
}

/* The written header's toff entry of a variable of table T: whether it has "f": "shuffle" (-1
 * if the header or entry cannot be found, or f is something else) */
static int has_filter(const memory* m, const char* name) {
    msgpack_unpacked u;
    size_t length, off = 0;
    const msgpack_object *entry = NULL, *f;
    int result = -1;
    if (m->size < 18) {
        return -1;
    }
    length = (size_t) m->data[14] << 24 | (size_t) m->data[15] << 16 | (size_t) m->data[16] << 8 | m->data[17];
    msgpack_unpacked_init(&u);
    if (msgpack_unpack_next(&u, (const char*) m->data + 18, length, &off) == MSGPACK_UNPACK_SUCCESS) {
        entry = map_get(map_get(map_get(map_get(&(u.data), "tabs"), "T"), "toff"), name);
    }
    if (entry != NULL) {
        f = map_get(entry, "f");
        result = f == NULL ? 0 : str_is(f, "shuffle") ? 1 : -1;
    }
    msgpack_unpacked_destroy(&u);
    return result;
}

/* The header's length field */
static size_t header_length(const memory* m) {
    return (size_t) m->data[14] << 24 | (size_t) m->data[15] << 16 | (size_t) m->data[16] << 8 | m->data[17];
}

/* A table of every kind of column, n rows, written with a codec: which are shuffled, and every
 * value read back */
static void shuffle_columns(recon_codec codec, bool shuffle, bool old_api, size_t n) {
    memory m;
    recon_meld* meld;
    recon_meld_table* table;
    recon_meld_object* object;
    recon_codec got_codec = RECON_CODEC_NONE;
    double* d = (double*) malloc((n + 1) * sizeof (double));
    float* f = (float*) malloc((n + 1) * sizeof (float));
    int64_t* k = (int64_t*) malloc((n + 1) * sizeof (int64_t));
    msgpack_object* mixed = (msgpack_object*) malloc((n + 1) * sizeof (msgpack_object));
    double* back = (double*) malloc((n + 1) * sizeof (double));
    size_t i, got;
    int wrong = 0, expect;
    bool shuffles = shuffle && codec == RECON_CODEC_GZIP;
    for (i = 0; i < n; i++) {
        d[i] = (double) i / 3.0 - 7.0;
        f[i] = (float) i * 0.25f;
        k[i] = (int64_t) i * 1000;
        mixed[i].type = i % 2 == 0 ? MSGPACK_OBJECT_FLOAT64 : MSGPACK_OBJECT_POSITIVE_INTEGER;
        if (i % 2 == 0) {
            mixed[i].via.f64 = 0.5;
        } else {
            mixed[i].via.u64 = i;
        }
    }
    memory_init(&m);
    meld = old_api ? create(&m, true, false) : create_ex(&m, codec, shuffle, false);
    if (meld == NULL) {
        free(d), free(f), free(k), free(mixed), free(back);
        return;
    }
    CHECK_OK(recon_meld_add_table(meld, "T", &table));
    CHECK_OK(recon_meld_table_add_signal(table, "d"));
    CHECK_OK(recon_meld_table_add_signal(table, "f"));
    CHECK_OK(recon_meld_table_add_signal(table, "k"));
    CHECK_OK(recon_meld_table_add_signal(table, "mixed"));
    CHECK_OK(recon_meld_table_add_alias(table, "neg_d", "d", "inv"));
    CHECK_OK(recon_meld_table_add_alias(table, "k2", "k", "aff(2,0)"));
    CHECK_OK(recon_meld_add_object(meld, "o", &object));
    CHECK_OK(recon_meld_object_begin_fields(object));
    CHECK_OK(recon_meld_object_write_double(object, "x", 0.5));
    CHECK_OK(recon_meld_object_end_fields(object));
    CHECK_OK(recon_meld_table_write_double(table, "d", d, n));
    CHECK_OK(recon_meld_table_write_float(table, "f", f, n));
    CHECK_OK(recon_meld_table_write_int64(table, "k", k, n));
    CHECK_OK(recon_meld_table_write_value(table, "mixed", mixed, n));
    CHECK_OK(recon_meld_close(meld));

    /* Floats of one width, of at least one value, shuffled with gzip only; aliases as their signal */
    expect = shuffles && n > 0;
    CHECK(has_filter(&m, "d") == expect && has_filter(&m, "neg_d") == expect && has_filter(&m, "f") == expect,
            "codec %d shuffle %d n %zu: float columns filtered %d %d %d", (int) codec, (int) shuffle, n,
            has_filter(&m, "d"), has_filter(&m, "neg_d"), has_filter(&m, "f"));
    CHECK(has_filter(&m, "k") == 0 && has_filter(&m, "k2") == 0 && (has_filter(&m, "mixed") == 0 || n == 1),
            "codec %d n %zu: other columns filtered", (int) codec, n);
    /* The header shrank by the filters taken off (k and k2 never keep one); then zeros up to
       the first block, object o's gzip member */
    if (shuffles) {
        size_t first = 18 + header_length(&m);
        while (first + 1 < m.size && m.data[first] == 0) {
            first++;
        }
        CHECK(m.data[first] == 0x1f && m.data[first + 1] == 0x8b && first > 18 + header_length(&m),
                "n %zu: header %zu, first block at %zu", n, header_length(&m), first);
    }

    meld = reopen(&m);
    if (meld != NULL) {
        CHECK_OK(recon_meld_codec(meld, &got_codec));
        CHECK(got_codec == (old_api ? RECON_CODEC_GZIP : codec), "codec %d", (int) got_codec);
        CHECK_OK(recon_meld_find_table(meld, "T", &table));
        CHECK_OK(recon_meld_table_read_double(table, "d", back, n + 1, &got));
        for (i = 0; i < got; i++) {
            wrong += back[i] != d[i];
        }
        CHECK_OK(recon_meld_table_read_double(table, "neg_d", back, n + 1, &got));
        for (i = 0; i < got; i++) {
            wrong += back[i] != -d[i];
        }
        CHECK_OK(recon_meld_table_read_double(table, "f", back, n + 1, &got));
        for (i = 0; i < got; i++) {
            wrong += back[i] != (double) f[i];
        }
        CHECK_OK(recon_meld_table_read_double(table, "k2", back, n + 1, &got));
        for (i = 0; i < got; i++) {
            wrong += back[i] != 2.0 * (double) k[i];
        }
        CHECK_OK(recon_meld_table_read_double(table, "mixed", back, n + 1, &got));
        for (i = 0; i < got; i++) {
            wrong += back[i] != (i % 2 == 0 ? 0.5 : (double) i);
        }
        CHECK(got == n && wrong == 0, "codec %d shuffle %d n %zu: %zu rows, %d wrong", (int) codec, (int) shuffle, n, got, wrong);
        CHECK_OK(recon_meld_find_object(meld, "o", &object));
        CHECK_OK(recon_meld_object_n_fields(object, &got));
        CHECK(got == 1, "object fields %zu", got);
        CHECK_OK(recon_meld_close(meld));
    }
    free(m.data);
    free(d), free(f), free(k), free(mixed), free(back);
}

/* Doubles stored as float 32 are shuffled as float 32 */
static void shuffle_single(void) {
    memory m;
    recon_meld* meld;
    recon_meld_table* table;
    const double d[3] = {0.5, 1.5, -2.25};
    double back[3];
    size_t n;
    memory_init(&m);
    meld = create_ex(&m, RECON_CODEC_GZIP, true, true);
    if (meld == NULL) {
        return;
    }
    CHECK_OK(recon_meld_add_table(meld, "T", &table));
    CHECK_OK(recon_meld_table_add_signal(table, "d"));
    CHECK_OK(recon_meld_table_write_double(table, "d", d, 3));
    CHECK_OK(recon_meld_close(meld));
    CHECK(has_filter(&m, "d") == 1, "single: not filtered");
    meld = reopen(&m);
    if (meld != NULL) {
        CHECK_OK(recon_meld_find_table(meld, "T", &table));
        CHECK_OK(recon_meld_table_read_double(table, "d", back, 3, &n));
        CHECK(n == 3 && back[2] == -2.25, "single: %zu %g", n, back[2]);
        CHECK_OK(recon_meld_close(meld));
    }
    free(m.data);
}

static void codecs(void) {
    const size_t lengths[] = {0, 1, 2, 17, 5000};
    recon_meld_write_options options;
    size_t i;
    memset(&options, 0x55, sizeof options);
    recon_meld_write_options_init(&options);
    CHECK(options.codec == RECON_CODEC_GZIP && options.shuffle && !options.single, "write options defaults");
    for (i = 0; i < sizeof lengths / sizeof lengths[0]; i++) {
        shuffle_columns(RECON_CODEC_GZIP, true, false, lengths[i]);
        shuffle_columns(RECON_CODEC_GZIP, false, false, lengths[i]);
        shuffle_columns(RECON_CODEC_NONE, true, false, lengths[i]);
        /* 2.1's compress: gzip, shuffled */
        shuffle_columns(RECON_CODEC_GZIP, true, true, lengths[i]);
        /* bzip2 when asked for (never shuffled) */
        if (recon_supports_compression()) {
            shuffle_columns(RECON_CODEC_BZIP2, true, false, lengths[i]);
        }
    }
    shuffle_single();
}

int main(int argc, char** argv) {
    every_type(false, false);
    every_type(false, true);
    every_type(true, false);
    every_type(true, true);
    missing(false);
    missing(true);
    errors();
    codecs();
    many_variables();
    large(false);
    large(true);
    if (argc > 1) {
        dir = argv[1];
        fixtures();
    }
    return report();
}
