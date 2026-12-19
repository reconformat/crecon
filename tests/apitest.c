/*
 * The crecon 2 API: every value type written and read back, tables, aliases and objects declared
 * without counts, interleaved entries, field entries replacing earlier values, the error codes,
 * walls in memory through recon_io, and a wall large enough to be flushed as it is written.
 *
 * Copyright (c) 2014-2015 CyDesign Limited
 * Copyright (c) 2026 CAE Tech Limited
 * SPDX-License-Identifier: MIT
 */
#include <math.h>
#include "test.h"

/* A wall in memory */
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

/* Writes the round-trip wall through any io */
static void write_types(recon_wall* wall) {
    recon_wall_table *t, *u;
    recon_wall_object* o;
    recon_packed* packed;
    msgpack_packer* pk;
    const msgpack_object* array;
    static const double ud[] = {10.0};

    CHECK_OK(recon_wall_add_table(wall, "T", &t));
    CHECK_OK(recon_wall_table_add_signal(t, "d"));
    CHECK_OK(recon_wall_table_add_signal(t, "f"));
    CHECK_OK(recon_wall_table_add_signal(t, "i"));
    CHECK_OK(recon_wall_table_add_signal(t, "u"));
    CHECK_OK(recon_wall_table_add_signal(t, "b"));
    CHECK_OK(recon_wall_table_add_signal(t, "s"));
    CHECK_OK(recon_wall_table_add_signal(t, "v"));
    CHECK_OK(recon_wall_table_add_alias(t, "minus_d", "d", "inv"));
    CHECK_OK(recon_wall_add_object(wall, "o", &o));
    CHECK_OK(recon_wall_add_table(wall, "U", &u));
    CHECK_OK(recon_wall_table_add_signal(u, "x"));

    CHECK_OK(recon_packed_new(&packed));
    CHECK_OK(recon_packed_packer(packed, &pk));
    msgpack_pack_array(pk, 2);
    msgpack_pack_int(pk, 1);
    msgpack_pack_double(pk, 2.5);
    CHECK_OK(recon_packed_value(packed, &array));

    CHECK_OK(recon_wall_table_begin_row(t));
    CHECK_OK(recon_wall_table_write_double(t, 0.1));
    CHECK_OK(recon_wall_table_write_float(t, 0.25f));
    CHECK_OK(recon_wall_table_write_int64(t, INT64_MIN));
    CHECK_OK(recon_wall_table_write_uint64(t, UINT64_MAX));
    CHECK_OK(recon_wall_table_write_bool(t, true));
    CHECK_OK(recon_wall_table_write_string(t, "first"));
    CHECK_OK(recon_wall_table_write_value(t, array));
    CHECK_OK(recon_wall_table_end_row(t));

    CHECK_OK(recon_wall_table_write_row_double(u, ud, 1));
    CHECK_OK(recon_wall_object_begin_fields(o));
    CHECK_OK(recon_wall_object_write_int64(o, "n", 1));
    CHECK_OK(recon_wall_object_write_string(o, "name", "a"));
    CHECK_OK(recon_wall_object_write_value(o, "array", array));
    CHECK_OK(recon_wall_object_end_fields(o));

    CHECK_OK(recon_wall_table_begin_row(t));
    CHECK_OK(recon_wall_table_write_double(t, -2.0));
    CHECK_OK(recon_wall_table_write_float(t, -1.5f));
    CHECK_OK(recon_wall_table_write_int64(t, INT64_MAX));
    CHECK_OK(recon_wall_table_write_uint64(t, 7));
    CHECK_OK(recon_wall_table_write_bool(t, false));
    CHECK_OK(recon_wall_table_write_nil(t));
    CHECK_OK(recon_wall_table_write_string(t, ""));
    CHECK_OK(recon_wall_table_end_row(t));

    CHECK_OK(recon_wall_object_begin_fields(o));
    CHECK_OK(recon_wall_object_write_double(o, "n", 2.5));
    CHECK_OK(recon_wall_object_write_bool(o, "done", true));
    CHECK_OK(recon_wall_object_end_fields(o));
    recon_packed_free(packed);
}

static void read_types(recon_wall* wall) {
    recon_wall_table *t, *u;
    recon_wall_object* o;
    msgpack_object v[2];
    double d[2];
    float f[2];
    int64_t i[2];
    bool b[2];
    size_t n = 0;
    const char* name;
    recon_column_type type;

    CHECK(recon_wall_n_tables(wall, &n) == RECON_OK && n == 2, "2 tables");
    CHECK(recon_wall_get_table(wall, 1, &u) == RECON_OK && recon_wall_table_name(u, &name) == RECON_OK && strcmp(name, "U") == 0, "table 1 is U");
    CHECK_STATUS(recon_wall_get_table(wall, 2, &u), RECON_NOT_FOUND);
    CHECK(recon_wall_n_objects(wall, &n) == RECON_OK && n == 1, "1 object");
    CHECK_OK(recon_wall_find_table(wall, "T", &t));
    CHECK_STATUS(recon_wall_find_table(wall, "o", &u), RECON_NOT_FOUND);
    CHECK(recon_wall_table_n_signals(t, &n) == RECON_OK && n == 7, "7 signals");
    CHECK(recon_wall_table_signal_name(t, 6, &name) == RECON_OK && strcmp(name, "v") == 0, "signal 6");
    CHECK(recon_wall_table_n_rows(t, &n) == RECON_OK && n == 2, "2 rows");

    CHECK(recon_wall_table_read_double(t, "d", d, 2, &n) == RECON_OK && d[0] == 0.1 && d[1] == -2.0, "d");
    CHECK(recon_wall_table_read_double(t, "minus_d", d, 2, &n) == RECON_OK && d[0] == -0.1 && d[1] == 2.0, "minus_d");
    CHECK(recon_wall_table_read_value(t, "f", v, 2, &n) == RECON_OK && v[0].type == MSGPACK_OBJECT_FLOAT32, "f is float 32");
    CHECK(recon_wall_table_read_float(t, "f", f, 2, &n) == RECON_OK && f[0] == 0.25f && f[1] == -1.5f, "f");
    CHECK(recon_wall_table_read_int64(t, "i", i, 2, &n) == RECON_OK && i[0] == INT64_MIN && i[1] == INT64_MAX, "i");
    CHECK(recon_wall_table_column_type(t, "i", &type) == RECON_OK && type == RECON_COLUMN_INT64, "i is int64");
    CHECK(recon_wall_table_read_value(t, "u", v, 2, &n) == RECON_OK && v[0].type == MSGPACK_OBJECT_POSITIVE_INTEGER
            && v[0].via.u64 == UINT64_MAX, "u as a value");
    CHECK(recon_wall_table_read_int64(t, "u", i, 2, &n) == RECON_OK && i[0] == INT64_MAX && i[1] == 7, "u saturates");
    CHECK(recon_wall_table_column_type(t, "u", &type) == RECON_OK && type == RECON_COLUMN_MIXED, "u fits neither");
    CHECK(recon_wall_table_read_bool(t, "b", b, 2, &n) == RECON_OK && b[0] && !b[1], "b");
    CHECK(recon_wall_table_column_type(t, "b", &type) == RECON_OK && type == RECON_COLUMN_BOOL, "b is bool");
    CHECK(recon_wall_table_read_bool(t, "d", b, 2, &n) == RECON_OK && b[0] && b[1], "numbers as booleans");
    CHECK(recon_wall_table_read_value(t, "s", v, 2, &n) == RECON_OK && str_is(&v[0], "first") && v[1].type == MSGPACK_OBJECT_NIL, "s");
    CHECK(recon_wall_table_read_double(t, "s", d, 2, &n) == RECON_OK && isnan(d[0]) && isnan(d[1]), "strings as NaN");
    CHECK(recon_wall_table_read_value(t, "v", v, 2, &n) == RECON_OK && v[0].type == MSGPACK_OBJECT_ARRAY
            && v[0].via.array.size == 2 && v[0].via.array.ptr[1].via.f64 == 2.5 && str_is(&v[1], ""), "v");
    CHECK_STATUS(recon_wall_table_read_double(t, "nothing", d, 2, &n), RECON_NOT_FOUND);
    CHECK(recon_wall_table_read_double(t, "d", d, 1, &n) == RECON_BUFFER_TOO_SMALL && n == 2, "a short array");

    CHECK_OK(recon_wall_find_table(wall, "U", &u));
    CHECK(recon_wall_table_read_double(u, "x", d, 2, &n) == RECON_OK && n == 1 && d[0] == 10.0, "U");

    CHECK_OK(recon_wall_find_object(wall, "o", &o));
    CHECK(recon_wall_object_n_fields(o, &n) == RECON_OK && n == 4, "4 fields: %zu", n);
    CHECK(recon_wall_object_find_field(o, "n", v) == RECON_OK && v[0].type == MSGPACK_OBJECT_FLOAT64 && v[0].via.f64 == 2.5, "n replaced");
    CHECK(recon_wall_object_find_field(o, "name", v) == RECON_OK && str_is(&v[0], "a"), "name kept");
    CHECK(recon_wall_object_field(o, 3, &name, v) == RECON_OK && strcmp(name, "done") == 0 && v[0].via.boolean, "field 3");
    CHECK(recon_wall_object_find_field(o, "array", v) == RECON_OK && v[0].type == MSGPACK_OBJECT_ARRAY, "array field");
    CHECK_STATUS(recon_wall_object_find_field(o, "absent", v), RECON_NOT_FOUND);
}

static void round_trip(void) {
    recon_wall* wall;
    memory m;
    recon_io io;
    FILE* fp;
    unsigned char file[4096];
    size_t size;
    bool truncated, corrupt;

    CHECK_OK(recon_wall_create("api.wll", &wall));
    write_types(wall);
    CHECK_OK(recon_wall_close(wall));
    CHECK_OK(recon_wall_open("api.wll", &wall));
    read_types(wall);
    CHECK(recon_wall_is_truncated(wall, &truncated, &corrupt) == RECON_OK && !truncated && !corrupt, "complete");
    CHECK_OK(recon_wall_close(wall));

    /* The same in memory: the same bytes */
    memset(&m, 0, sizeof m);
    io = memory_io(&m);
    CHECK_OK(recon_wall_create_io(&io, &wall));
    write_types(wall);
    CHECK_OK(recon_wall_close(wall));
    CHECK(m.closed == 1, "closed once");
    fp = fopen("api.wll", "rb");
    size = fp == NULL ? 0 : fread(file, 1, sizeof file, fp);
    if (fp != NULL) {
        fclose(fp);
    }
    CHECK(size == m.size && memcmp(file, m.data, size) == 0, "memory and file walls differ: %zu, %zu bytes", size, m.size);
    CHECK_OK(recon_wall_open_io(&io, &wall));
    read_types(wall);
    CHECK_OK(recon_wall_close(wall));

    /* Cut short: the last entry is lost, the rest read */
    m.size -= 3;
    CHECK_OK(recon_wall_open_io(&io, &wall));
    CHECK(recon_wall_is_truncated(wall, &truncated, &corrupt) == RECON_OK && truncated && !corrupt, "truncated");
    CHECK_OK(recon_wall_close(wall));
    free(m.data);
}

static void errors(void) {
    recon_wall *wall, *reading;
    recon_wall_table *t, *t2;
    recon_wall_object* o;
    recon_meta* meta;
    double d[2] = {1.0, 2.0};
    size_t n;
    memory m;
    recon_io io;

    CHECK_STATUS(recon_wall_create(NULL, &wall), RECON_INVALID_ARGUMENT);
    CHECK_STATUS(recon_wall_open("does-not-exist.wll", &wall), RECON_READ_ERROR);
    CHECK_OK(recon_wall_close(NULL));
    CHECK_OK(recon_wall_create("errors.wll", &wall));
    CHECK_OK(recon_wall_add_table(wall, "T", &t));
    CHECK_STATUS(recon_wall_add_table(wall, "T", &t2), RECON_NAME_NOT_UNIQUE);
    CHECK_STATUS(recon_wall_add_object(wall, "T", &o), RECON_NAME_NOT_UNIQUE);
    CHECK_OK(recon_wall_add_object(wall, "O", &o));
    CHECK_STATUS(recon_wall_add_table(wall, "O", &t2), RECON_NAME_NOT_UNIQUE);
    CHECK_STATUS(recon_wall_add_table(wall, NULL, &t2), RECON_INVALID_ARGUMENT);
    CHECK_OK(recon_wall_table_add_signal(t, "a"));
    CHECK_OK(recon_wall_table_add_signal(t, "b"));
    CHECK_STATUS(recon_wall_table_add_signal(t, "a"), RECON_NAME_NOT_UNIQUE);
    /* Reading a wall being written */
    CHECK_STATUS(recon_wall_table_n_rows(t, &n), RECON_WRONG_MODE);

    /* Rows: one value per signal */
    CHECK_STATUS(recon_wall_table_write_double(t, 1.0), RECON_INCOMPLETE_ROW);
    CHECK_STATUS(recon_wall_table_end_row(t), RECON_INCOMPLETE_ROW);
    CHECK_STATUS(recon_wall_table_write_row_double(t, d, 1), RECON_INCOMPLETE_ROW);
    CHECK_OK(recon_wall_table_begin_row(t));
    CHECK_STATUS(recon_wall_table_begin_row(t), RECON_INCOMPLETE_ROW);
    CHECK_STATUS(recon_wall_object_begin_fields(o), RECON_INCOMPLETE_ROW);
    CHECK_OK(recon_wall_table_write_double(t, 1.0));
    CHECK_STATUS(recon_wall_table_end_row(t), RECON_INCOMPLETE_ROW);
    CHECK_OK(recon_wall_table_write_double(t, 2.0));
    CHECK_STATUS(recon_wall_table_write_double(t, 3.0), RECON_INCOMPLETE_ROW);
    CHECK_OK(recon_wall_table_cancel_row(t));
    CHECK_STATUS(recon_wall_table_cancel_row(t), RECON_INCOMPLETE_ROW);
    /* The header is written: nothing more can be declared */
    CHECK_STATUS(recon_wall_table_add_signal(t, "c"), RECON_ALREADY_FINALIZED);
    CHECK_STATUS(recon_wall_add_table(wall, "late", &t2), RECON_ALREADY_FINALIZED);
    CHECK_OK(recon_wall_meta(wall, &meta));
    CHECK_STATUS(recon_meta_set_bool(meta, "late", true), RECON_ALREADY_FINALIZED);
    CHECK_OK(recon_wall_table_write_row_double(t, d, 2));

    /* Field entries */
    CHECK_STATUS(recon_wall_object_write_int64(o, "x", 1), RECON_INCOMPLETE_FIELD);
    CHECK_OK(recon_wall_object_begin_fields(o));
    CHECK_STATUS(recon_wall_object_end_fields(o), RECON_INCOMPLETE_FIELD);
    CHECK_STATUS(recon_wall_table_begin_row(t), RECON_INCOMPLETE_FIELD);
    CHECK_OK(recon_wall_object_write_int64(o, "x", 1));
    CHECK_STATUS(recon_wall_object_write_int64(o, "x", 2), RECON_ALREADY_DEFINED);
    CHECK_OK(recon_wall_object_cancel_fields(o));
    CHECK_OK(recon_wall_object_begin_fields(o));
    CHECK_OK(recon_wall_object_write_int64(o, "x", 3));
    CHECK_OK(recon_wall_object_end_fields(o));
    CHECK_OK(recon_wall_flush(wall));

    /* A row left open is dropped at close, and said so */
    CHECK_OK(recon_wall_table_begin_row(t));
    CHECK_OK(recon_wall_table_write_double(t, 9.0));
    CHECK_STATUS(recon_wall_close(wall), RECON_INCOMPLETE_ROW);

    CHECK_OK(recon_wall_open("errors.wll", &reading));
    CHECK_OK(recon_wall_find_table(reading, "T", &t));
    CHECK(recon_wall_table_read_double(t, "b", d, 2, &n) == RECON_OK && n == 1 && d[0] == 2.0, "only the complete row");
    CHECK_OK(recon_wall_find_object(reading, "O", &o));
    CHECK(recon_wall_object_n_fields(o, &n) == RECON_OK && n == 1, "only the ended entry");
    /* Writing a wall being read */
    CHECK_STATUS(recon_wall_table_begin_row(t), RECON_WRONG_MODE);
    CHECK_STATUS(recon_wall_object_begin_fields(o), RECON_WRONG_MODE);
    CHECK_STATUS(recon_wall_add_table(reading, "X", &t2), RECON_WRONG_MODE);
    CHECK_STATUS(recon_wall_finalize(reading), RECON_WRONG_MODE);
    CHECK_OK(recon_wall_close(reading));

    /* A failing write */
    memset(&m, 0, sizeof m);
    m.fail_at = 1;
    io = memory_io(&m);
    CHECK_OK(recon_wall_create_io(&io, &wall));
    CHECK_OK(recon_wall_add_table(wall, "T", &t));
    CHECK_STATUS(recon_wall_finalize(wall), RECON_WRITE_ERROR);
    CHECK_STATUS(recon_wall_close(wall), RECON_WRITE_ERROR);
    CHECK(m.closed == 1, "closed after a failure");
    free(m.data);

    /* Not a wall */
    memset(&m, 0, sizeof m);
    io = memory_io(&m);
    CHECK_STATUS(recon_wall_open_io(&io, &wall), RECON_WRONG_FILE_TYPE);
    CHECK(m.closed == 1, "closed after failing to open");
}

/* Enough rows that the wall is flushed as it is written */
static void large(void) {
    enum { ROWS = 20000 };
    recon_wall* wall;
    recon_wall_table* table;
    double row[3], *x;
    size_t n, i;
    char name[16];
    int64_t* k;
    CHECK_OK(recon_wall_create("large.wll", &wall));
    CHECK_OK(recon_wall_add_table(wall, "T", &table));
    /* Many signals, declared one by one */
    for (i = 0; i < 100; i++) {
        snprintf(name, sizeof name, "s%zu", i);
        CHECK_OK(recon_wall_table_add_signal(table, name));
    }
    CHECK_OK(recon_wall_add_table(wall, "L", &table));
    CHECK_OK(recon_wall_table_add_signal(table, "t"));
    CHECK_OK(recon_wall_table_add_signal(table, "x"));
    CHECK_OK(recon_wall_table_add_signal(table, "k"));
    for (i = 0; i < ROWS; i++) {
        row[0] = (double) i * 0.001;
        row[1] = sin(row[0]);
        row[2] = (double) i;
        CHECK_OK(recon_wall_table_write_row_double(table, row, 3));
    }
    CHECK_OK(recon_wall_close(wall));

    x = (double*) malloc(ROWS * sizeof (double));
    k = (int64_t*) malloc(ROWS * sizeof (int64_t));
    CHECK_OK(recon_wall_open("large.wll", &wall));
    CHECK_OK(recon_wall_find_table(wall, "T", &table));
    CHECK(recon_wall_table_n_signals(table, &n) == RECON_OK && n == 100, "100 signals");
    CHECK_OK(recon_wall_find_table(wall, "L", &table));
    CHECK(recon_wall_table_read_double(table, "x", x, ROWS, &n) == RECON_OK && n == ROWS, "%zu rows", n);
    CHECK(recon_wall_table_read_int64(table, "k", k, ROWS, &n) == RECON_OK, "k");
    for (i = 0; i < ROWS && i < n; i++) {
        if (x[i] != sin((double) i * 0.001) || k[i] != (int64_t) i) {
            CHECK(0, "row %zu", i);
            break;
        }
    }
    CHECK_OK(recon_wall_close(wall));
    free(x);
    free(k);
}

static void strings(void) {
    int s;
    CHECK(strcmp(recon_version_string(), "2.2.0") == 0, "version %s", recon_version_string());
    for (s = 0; s >= -23; s--) {
        CHECK(recon_status_string((recon_status) s) != NULL, "status %d", s);
    }
    CHECK(strcmp(recon_status_string(RECON_NOT_FOUND), "not found") == 0, "not found");
    CHECK(strcmp(recon_status_string((recon_status) -99), "unknown status") == 0, "unknown");
}

int main(void) {
    round_trip();
    errors();
    large();
    strings();
    return report();
}
