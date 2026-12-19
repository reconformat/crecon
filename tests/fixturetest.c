/*
 * Reads recon-spec's wall fixtures (tests/fixtures, copied from recon-spec) and checks values
 * from each fixture's expected.json: metadata, aliases with every transform, object fields
 * replaced in file order, tolerated header oddities, empty tables, truncated and corrupt files,
 * and walls written by crecon 1.0. Then the gzip melds (7.1, 7.7: gzip, shuffled float 64 and
 * float 32 columns, an alias of a shuffled signal), and the fixture index.json marks data_only:
 * error-unknown-codec, whose header opens and whose data is refused (7.4, 7.5). Every other meld
 * fixture is read value for value by meldwritetest.
 *
 * Copyright (c) 2026 CAE Tech Limited
 * SPDX-License-Identifier: MIT
 */
#include <math.h>
#include "test.h"

static const char* dir;

static recon_wall* open_fixture(const char* name) {
    char path[512];
    recon_wall* wall = NULL;
    recon_status status;
    snprintf(path, sizeof path, "%s/%s", dir, name);
    status = recon_wall_open(path, &wall);
    CHECK(status == RECON_OK, "open %s: %s", name, recon_status_string(status));
    return wall;
}

static recon_wall_table* table_of(recon_wall* wall, const char* name, size_t rows) {
    recon_wall_table* table = NULL;
    size_t n = 0;
    CHECK(recon_wall_find_table(wall, name, &table) == RECON_OK, "table %s", name);
    if (table != NULL) {
        CHECK(recon_wall_table_n_rows(table, &n) == RECON_OK && n == rows, "table %s has %zu rows, not %zu", name, n, rows);
    }
    return table;
}

static void doubles(recon_wall_table* table, const char* name, size_t n, const double* expected) {
    double values[64];
    size_t i, got = 0;
    recon_status status = recon_wall_table_read_double(table, name, values, 64, &got);
    CHECK(status == RECON_OK && got >= n, "read %s: %s, %zu rows", name, recon_status_string(status), got);
    for (i = 0; status == RECON_OK && i < n; i++) {
        CHECK(values[i] == expected[i] && signbit(values[i]) == signbit(expected[i]), "%s[%zu] is %.17g, not %.17g", name, i, values[i], expected[i]);
    }
}

static void ints(recon_wall_table* table, const char* name, size_t n, const int64_t* expected) {
    int64_t values[64];
    size_t i, got = 0;
    recon_status status = recon_wall_table_read_int64(table, name, values, 64, &got);
    CHECK(status == RECON_OK && got == n, "read %s: %s", name, recon_status_string(status));
    for (i = 0; status == RECON_OK && i < n; i++) {
        CHECK(values[i] == expected[i], "%s[%zu] is %lld, not %lld", name, i, (long long) values[i], (long long) expected[i]);
    }
}

static void booleans(recon_wall_table* table, const char* name, size_t n, const char* expected) {
    bool values[64];
    size_t i, got = 0;
    recon_status status = recon_wall_table_read_bool(table, name, values, 64, &got);
    CHECK(status == RECON_OK && got == n, "read %s: %s", name, recon_status_string(status));
    for (i = 0; status == RECON_OK && i < n; i++) {
        CHECK(values[i] == (expected[i] == 'T'), "%s[%zu]", name, i);
    }
}

static recon_meta* meta_of_wall(recon_wall* wall) {
    recon_meta* meta = NULL;
    recon_wall_meta(wall, &meta);
    return meta;
}

static recon_meta* meta_of_table(recon_wall_table* table) {
    recon_meta* meta = NULL;
    recon_wall_table_meta(table, &meta);
    return meta;
}

static recon_meta* meta_of_variable(recon_wall_table* table, const char* name) {
    recon_meta* meta = NULL;
    CHECK(recon_wall_table_variable_meta(table, name, &meta) == RECON_OK, "metadata of %s", name);
    return meta;
}

static recon_meta* meta_of_object(recon_wall_object* object) {
    recon_meta* meta = NULL;
    recon_wall_object_meta(object, &meta);
    return meta;
}

static msgpack_object field(recon_wall_object* object, const char* name) {
    msgpack_object value;
    value.type = MSGPACK_OBJECT_EXT; /* never in these files: "not found" */
    recon_wall_object_find_field(object, name, &value);
    return value;
}

static void truncation(recon_wall* wall, bool truncated, bool corrupt) {
    bool t = !truncated, c = !corrupt;
    CHECK(recon_wall_is_truncated(wall, &t, &c) == RECON_OK && t == truncated && c == corrupt,
            "truncated %d corrupt %d, expected %d %d", t, c, truncated, corrupt);
}

static void basic(void) {
    static const double time[] = {0.0, 0.25, 0.5, 0.75, 1.0}, x[] = {0.0, 0.0625, 0.25, 0.5625, 1.0};
    recon_wall* wall = open_fixture("wall-basic/basic.wll");
    recon_wall_table* table;
    recon_column_type type;
    if (wall == NULL) {
        return;
    }
    table = table_of(wall, "T", 5);
    doubles(table, "time", 5, time);
    doubles(table, "x", 5, x);
    CHECK(recon_wall_table_column_type(table, "x", &type) == RECON_OK && type == RECON_COLUMN_DOUBLE, "x is doubles");
    /* Every optional key omitted: metadata is empty */
    CHECK(meta_size(meta_of_wall(wall)) == 0, "no file metadata");
    CHECK(meta_size(meta_of_table(table)) == 0, "no table metadata");
    truncation(wall, false, false);
    CHECK_OK(recon_wall_close(wall));
}

static void full(void) {
    static const double pos[] = {0.0, 0.125, -0.5, 2.0}, neg_pos[] = {-0.0, -0.125, 0.5, -2.0};
    static const double pos_mm[] = {0.0, 125.0, -500.0, 2000.0}, n_scaled[] = {-1.0, 1.5, -6.0, 6.5};
    static const int64_t n[] = {0, 1, -2, 3}, neg_n[] = {0, -1, 2, -3};
    recon_wall* wall = open_fixture("wall-full/full.wll");
    recon_wall_table* table;
    recon_wall_object *params, *result;
    recon_meta* meta;
    msgpack_object values[4], v;
    double d, row[5];
    int64_t version;
    size_t i, got;
    recon_column_type type;
    if (wall == NULL) {
        return;
    }
    meta = meta_of_wall(wall);
    CHECK(meta_string_is(meta, "title", "full"), "title");
    CHECK(recon_meta_get_int64(meta, "version", &version) == RECON_OK && version == 1, "version");
    table = table_of(wall, "run", 4);
    meta = meta_of_table(table);
    CHECK(meta_string_is(meta, "solver", "dassl"), "solver");
    CHECK(recon_meta_get_double(meta, "tolerance", &d) == RECON_OK && d == 1e-6, "tolerance");
    meta = meta_of_variable(table, "pos");
    CHECK(meta_string_is(meta, "units", "m") && meta_string_is(meta, "desc", "position"), "pos metadata");
    CHECK(meta_string_is(meta_of_variable(table, "pos_mm"), "units", "mm"), "pos_mm metadata");
    CHECK(meta_size(meta_of_variable(table, "flag")) == 0, "flag has none");

    doubles(table, "pos", 4, pos);
    doubles(table, "neg_pos", 4, neg_pos);
    doubles(table, "pos_mm", 4, pos_mm);
    /* " aff( 2.5e0 , -1 ) " of integers: x*2.5 - 1, a float */
    doubles(table, "n_scaled", 4, n_scaled);
    ints(table, "n", 4, n);
    ints(table, "neg_n", 4, neg_n);
    booleans(table, "flag", 4, "TFTF");
    booleans(table, "notflag", 4, "FTFT");
    booleans(table, "flag_aff", 4, "TFTF");
    CHECK(recon_wall_table_read_value(table, "n_scaled", values, 4, &got) == RECON_OK
            && values[1].type == MSGPACK_OBJECT_FLOAT64 && values[1].via.f64 == 1.5, "n_scaled as values");
    CHECK(recon_wall_table_read_value(table, "neg_n", values, 4, &got) == RECON_OK
            && values[2].type == MSGPACK_OBJECT_POSITIVE_INTEGER && values[2].via.u64 == 2, "neg_n as values");
    CHECK(recon_wall_table_read_value(table, "label_inv", values, 4, &got) == RECON_OK, "label_inv");
    for (i = 0; i < 4; i++) {
        char s[2] = {(char) ('a' + i), '\0'};
        CHECK(str_is(&values[i], s), "label_inv[%zu] is unchanged", i);
    }
    CHECK(recon_wall_table_column_type(table, "n", &type) == RECON_OK && type == RECON_COLUMN_INT64, "n is integers");
    CHECK(recon_wall_table_column_type(table, "n_scaled", &type) == RECON_OK && type == RECON_COLUMN_DOUBLE, "n_scaled is doubles");
    CHECK(recon_wall_table_column_type(table, "flag", &type) == RECON_OK && type == RECON_COLUMN_BOOL, "flag is booleans");
    CHECK(recon_wall_table_column_type(table, "label_inv", &type) == RECON_OK && type == RECON_COLUMN_MIXED, "labels are mixed");
    /* The last row: time, n, flag, label, pos; a string reads as NaN */
    CHECK(recon_wall_table_read_row_double(table, 3, row, 5) == RECON_OK && row[0] == 1.5 && row[1] == 3.0
            && row[2] == 0.0 && isnan(row[3]) && row[4] == 2.0, "row 3");
    CHECK_STATUS(recon_wall_table_read_row_double(table, 4, row, 5), RECON_NOT_FOUND);
    CHECK_STATUS(recon_wall_table_read_row_double(table, 0, row, 4), RECON_BUFFER_TOO_SMALL);

    CHECK(recon_wall_find_object(wall, "params", &params) == RECON_OK, "params");
    CHECK(meta_string_is(meta_of_object(params), "source", "model.mo"), "params metadata");
    v = field(params, "k");
    CHECK(v.type == MSGPACK_OBJECT_FLOAT64 && v.via.f64 == 1.5, "k");
    v = field(params, "name");
    CHECK(str_is(&v, "x"), "name");
    /* Replaced, not merged: {"c": 3} only */
    v = field(params, "nested");
    CHECK(v.type == MSGPACK_OBJECT_MAP && v.via.map.size == 1 && v.via.map.ptr[0].val.via.u64 == 3, "nested");
    CHECK(recon_wall_find_object(wall, "result", &result) == RECON_OK, "result");
    v = field(result, "ok");
    CHECK(v.type == MSGPACK_OBJECT_BOOLEAN && v.via.boolean, "ok");
    v = field(result, "err");
    CHECK(v.type == MSGPACK_OBJECT_NIL, "err is nil");
    CHECK(meta_size(meta_of_object(result)) == 0, "result metadata");
    CHECK_OK(recon_wall_close(wall));
}

static void interleaved(void) {
    static const double fast[] = {0.0, 1.0, 2.0, 3.0, 4.0, 5.0}, slow[] = {-2.0, -5.0};
    recon_wall* wall = open_fixture("wall-interleaved/interleaved.wll");
    recon_wall_object* status;
    msgpack_object step;
    if (wall == NULL) {
        return;
    }
    doubles(table_of(wall, "fast", 6), "v", 6, fast);
    doubles(table_of(wall, "slow", 2), "w", 2, slow);
    CHECK(recon_wall_find_object(wall, "status", &status) == RECON_OK, "status");
    step = field(status, "step");
    CHECK(step.type == MSGPACK_OBJECT_POSITIVE_INTEGER && step.via.u64 == 5, "the last step wins");
    CHECK_OK(recon_wall_close(wall));
}

/* nil for optional maps, unknown keys at every level, an entry for an undeclared name */
static void tolerant(void) {
    static const int64_t a[] = {1, 2}, b[] = {-1, -2};
    recon_wall* wall = open_fixture("wall-tolerant/tolerant.wll");
    recon_wall_table* table;
    recon_wall_object* o;
    msgpack_object x;
    if (wall == NULL) {
        return;
    }
    CHECK(meta_size(meta_of_wall(wall)) == 0, "nil fmeta is empty");
    table = table_of(wall, "T", 2);
    ints(table, "a", 2, a);
    ints(table, "b", 2, b);
    CHECK(meta_size(meta_of_variable(table, "a")) == 0, "nil vmeta is empty");
    CHECK(recon_wall_find_object(wall, "o", &o) == RECON_OK, "o");
    CHECK(meta_size(meta_of_object(o)) == 0, "nil object metadata is empty");
    x = field(o, "x");
    CHECK(x.type == MSGPACK_OBJECT_POSITIVE_INTEGER && x.via.u64 == 1, "x");
    truncation(wall, false, false);
    CHECK_OK(recon_wall_close(wall));
}

static void empty(void) {
    recon_wall* wall = open_fixture("wall-empty/empty.wll");
    recon_wall_table* table;
    recon_wall_object* o;
    size_t n = 1;
    recon_column_type type;
    if (wall == NULL) {
        return;
    }
    table = table_of(wall, "T", 0);
    CHECK(recon_wall_table_read_double(table, "a", NULL, 0, &n) == RECON_OK && n == 0, "a column with no rows");
    CHECK(recon_wall_table_column_type(table, "a", &type) == RECON_OK && type == RECON_COLUMN_EMPTY, "empty column");
    table = table_of(wall, "E", 0);
    CHECK(recon_wall_table_n_signals(table, &n) == RECON_OK && n == 0, "E has no signals");
    CHECK(recon_wall_table_n_aliases(table, &n) == RECON_OK && n == 0, "E has no aliases");
    CHECK(recon_wall_find_object(wall, "o", &o) == RECON_OK && recon_wall_object_n_fields(o, &n) == RECON_OK && n == 0, "o has no fields");
    CHECK_OK(recon_wall_close(wall));
}

static void truncated(void) {
    static const double t2[] = {0.0, 1.0}, t1[] = {0.0};
    recon_wall* wall = open_fixture("wall-truncated-entry/truncated-entry.wll");
    if (wall != NULL) {
        doubles(table_of(wall, "T", 2), "t", 2, t2);
        truncation(wall, true, false);
        CHECK_OK(recon_wall_close(wall));
    }
    wall = open_fixture("wall-truncated-length/truncated-length.wll");
    if (wall != NULL) {
        doubles(table_of(wall, "T", 1), "t", 1, t1);
        truncation(wall, true, false);
        CHECK_OK(recon_wall_close(wall));
    }
}

/* Walls written by crecon 1.0 (msgpack-c 0.5.6, raw strings), including a broken one */
static void legacy(void) {
    static const double two[] = {2.0, 2.0, 2.0}, minus_one[] = {-1.0, -1.0, -1.0}, eight[] = {8.0, 8.0, 8.0};
    double all[64];
    size_t n;
    recon_wall* wall = open_fixture("legacy-crecon-wall/crecon.wll");
    recon_wall_table* table;
    recon_wall_object* o;
    msgpack_object f;
    if (wall != NULL) {
        table = table_of(wall, "myTable", 49);
        CHECK_STATUS(recon_wall_table_read_double(table, "variable1", all, 3, &n), RECON_BUFFER_TOO_SMALL);
        CHECK(n == 49, "the rows needed: %zu", n);
        doubles(table, "variable1", 3, two);
        doubles(table, "variable7", 3, eight);
        /* aff(-1,1) of 2 and aff(-1,7) of 8: x*s + o */
        doubles(table, "1elbairav", 3, minus_one);
        doubles(table, "7elbairav", 3, minus_one);
        CHECK(recon_wall_find_object(wall, "object1", &o) == RECON_OK, "object1");
        /* crecon 1.0 wrote integer fields as strings */
        f = field(o, "field9");
        CHECK(str_is(&f, "9"), "field9");
        truncation(wall, false, false);
        CHECK_OK(recon_wall_close(wall));
    }
    /* Its first entry has length 0: not msgpack, so reading stops there (9.2) */
    wall = open_fixture("legacy-crecon-broken-wall/crecon-broken.wll");
    if (wall != NULL) {
        table_of(wall, "myTable", 0);
        truncation(wall, true, true);
        CHECK_OK(recon_wall_close(wall));
    }
}

static void not_walls(void) {
    char path[512];
    recon_wall* wall = NULL;
    snprintf(path, sizeof path, "%s/does-not-exist.wll", dir);
    CHECK(recon_wall_open(path, &wall) == RECON_READ_ERROR && wall == NULL, "a missing file");
    snprintf(path, sizeof path, "%s/README.md", dir);
    CHECK(recon_wall_open(path, &wall) == RECON_WRONG_FILE_TYPE && wall == NULL, "not a wall");
}

/* MELDS */

static recon_meld_table* meld_table(recon_meld** meld, const char* file) {
    char path[512];
    recon_meld_table* table = NULL;
    recon_status status;
    snprintf(path, sizeof path, "%s/%s", dir, file);
    status = recon_meld_open(path, meld);
    CHECK(status == RECON_OK, "open %s: %s", file, recon_status_string(status));
    if (*meld != NULL) {
        CHECK_OK(recon_meld_find_table(*meld, "T", &table));
    }
    return table;
}

static void meld_doubles(recon_meld_table* table, const char* name, size_t n, double first, double step) {
    double values[64];
    size_t i, got = 0;
    int wrong = 0;
    recon_status status = recon_meld_table_read_double(table, name, values, 64, &got);
    CHECK(status == RECON_OK && got == n, "read %s: %s, %zu rows", name, recon_status_string(status), got);
    for (i = 0; status == RECON_OK && i < got; i++) {
        wrong += values[i] != first + step * (double) i;
    }
    CHECK(wrong == 0, "%s: %d wrong", name, wrong);
}

/* meld-gzip: time 0.5 i, x i^2, minus_x -x, n i, object o {"a": [1, 2, 3]} */
static void gzip_meld(void) {
    recon_meld* meld = NULL;
    recon_meld_table* table = meld_table(&meld, "meld-gzip/gzip.mld");
    recon_meld_object* object;
    recon_codec codec = RECON_CODEC_NONE;
    double x[10];
    int64_t n[10];
    size_t got = 0, i;
    msgpack_object a;
    if (table == NULL) {
        recon_meld_close(meld);
        return;
    }
    CHECK_OK(recon_meld_codec(meld, &codec));
    CHECK(codec == RECON_CODEC_GZIP, "meld-gzip: codec %d", (int) codec);
    meld_doubles(table, "time", 10, 0.0, 0.5);
    CHECK_OK(recon_meld_table_read_double(table, "minus_x", x, 10, &got));
    for (i = 0; i < got; i++) {
        CHECK(x[i] == -(double) (i * i), "minus_x[%zu] %g", i, x[i]);
    }
    CHECK_OK(recon_meld_table_read_int64(table, "n", n, 10, &got));
    CHECK(got == 10 && n[9] == 9, "n");
    CHECK_OK(recon_meld_find_object(meld, "o", &object));
    CHECK_OK(recon_meld_object_find_field(object, "a", &a));
    CHECK(a.type == MSGPACK_OBJECT_ARRAY && a.via.array.size == 3, "o.a");
    CHECK_OK(recon_meld_close(meld));
}

/* meld-gzip-shuffle: time 0.25 i and y 1 + 0.125 i shuffled (float 64 and 32), minus_y = inv y
 * (shuffled through its base), n i not filtered, object o {"a": 1.5} */
static void gzip_shuffle_meld(void) {
    recon_meld* meld = NULL;
    recon_meld_table* table = meld_table(&meld, "meld-gzip-shuffle/shuffle.mld");
    recon_meld_object* object;
    int64_t n[20];
    size_t got = 0;
    msgpack_object a;
    if (table == NULL) {
        recon_meld_close(meld);
        return;
    }
    meld_doubles(table, "time", 20, 0.0, 0.25);
    meld_doubles(table, "y", 20, 1.0, 0.125);
    meld_doubles(table, "minus_y", 20, -1.0, -0.125);
    CHECK_OK(recon_meld_table_read_int64(table, "n", n, 20, &got));
    CHECK(got == 20 && n[19] == 19, "n");
    CHECK_OK(recon_meld_find_object(meld, "o", &object));
    CHECK_OK(recon_meld_object_find_field(object, "a", &a));
    CHECK(a.type == MSGPACK_OBJECT_FLOAT64 && a.via.f64 == 1.5, "o.a");
    CHECK_OK(recon_meld_close(meld));
}

/* data_only fixtures (index.json): the header may be read, the data must be refused */
static void unknown_codec(void) {
    recon_meld* meld = NULL;
    recon_meld_table* table = meld_table(&meld, "error-unknown-codec/unknown-codec.mld");
    recon_codec codec = RECON_CODEC_NONE;
    const char* name = NULL;
    double d[4];
    size_t n;
    bool compressed = false;
    if (table == NULL) {
        recon_meld_close(meld);
        return;
    }
    CHECK_OK(recon_meld_codec(meld, &codec));
    CHECK(codec == RECON_CODEC_UNKNOWN, "unknown codec read as %d", (int) codec);
    CHECK_OK(recon_meld_is_compressed(meld, &compressed));
    CHECK(compressed, "unknown codec read as uncompressed");
    CHECK_OK(recon_meld_table_variable(table, 0, &name, NULL));
    CHECK(name != NULL && strcmp(name, "x") == 0, "variable x");
    CHECK_STATUS(recon_meld_table_read_double(table, "x", d, 4, &n), RECON_UNSUPPORTED);
    CHECK_STATUS(recon_meld_table_n_rows(table, &n), RECON_UNSUPPORTED);
    CHECK_OK(recon_meld_close(meld));
}

/* Every fixture index.json marks data_only is one this test knows */
static void data_only_fixtures(void) {
    char path[512];
    char* text;
    long size;
    const char* at;
    int found = 0;
    FILE* f;
    snprintf(path, sizeof path, "%s/index.json", dir);
    f = fopen(path, "rb");
    CHECK(f != NULL, "no %s", path);
    if (f == NULL) {
        return;
    }
    fseek(f, 0, SEEK_END);
    size = ftell(f);
    fseek(f, 0, SEEK_SET);
    text = (char*) calloc(1, (size_t) size + 1);
    if (text != NULL && fread(text, 1, (size_t) size, f) == (size_t) size) {
        for (at = strstr(text, "\"data_only\": true"); at != NULL; at = strstr(at + 1, "\"data_only\": true")) {
            found++;
        }
        CHECK(found == 1 && strstr(text, "\"error-unknown-codec\"") != NULL, "%d data_only fixtures: check them here", found);
    }
    free(text);
    fclose(f);
}

int main(int argc, char** argv) {
    if (argc != 2) {
        fprintf(stderr, "usage: fixturetest FIXTURES_DIR\n");
        return 2;
    }
    dir = argv[1];
    basic();
    full();
    interleaved();
    tolerant();
    empty();
    truncated();
    legacy();
    not_walls();
    gzip_meld();
    gzip_shuffle_meld();
    unknown_codec();
    data_only_fixtures();
    return report();
}
