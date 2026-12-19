/*
 * Reads recon-spec's wall fixtures (tests/fixtures, copied from recon-spec) and checks values
 * from each fixture's expected.json: metadata, aliases with every transform, object fields
 * replaced in file order, tolerated header oddities, empty tables, truncated and corrupt files,
 * and walls written by crecon 1.0.
 */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "crecon.h"

static int failures = 0;
static const char* dir;

#define CHECK(cond, ...) do { if (!(cond)) { failures++; printf("FAILED line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static recon_wall open_fixture(const char* name) {
    char path[512];
    recon_wall wall = NULL;
    recon_status status;
    snprintf(path, sizeof path, "%s/%s", dir, name);
    status = recon_wall_open(path, &wall);
    CHECK(status == RECON_OK, "open %s: %d", name, status);
    return status == RECON_OK ? wall : NULL;
}

static recon_wall_table table_of(recon_wall wall, const char* name, int rows) {
    recon_wall_table table = NULL;
    int n = -1;
    CHECK(recon_wall_find_table(wall, name, &table) == RECON_OK, "table %s", name);
    if (table != NULL) {
        CHECK(recon_wall_table_count_rows(table, &n) == RECON_OK && n == rows, "table %s has %d rows, not %d", name, n, rows);
    }
    return table;
}

static void doubles(recon_wall_table table, const char* name, int n, const double* expected) {
    double values[64];
    int i;
    recon_status status = recon_wall_table_get_signal_double(table, name, values);
    CHECK(status == RECON_OK, "read %s: %d", name, status);
    for (i = 0; status == RECON_OK && i < n; i++) {
        CHECK(values[i] == expected[i] && signbit(values[i]) == signbit(expected[i]), "%s[%d] is %.17g, not %.17g", name, i, values[i], expected[i]);
    }
}

static void ints(recon_wall_table table, const char* name, int n, const int* expected) {
    int values[64];
    int i;
    recon_status status = recon_wall_table_get_signal_int(table, name, values);
    CHECK(status == RECON_OK, "read %s: %d", name, status);
    for (i = 0; status == RECON_OK && i < n; i++) {
        CHECK(values[i] == expected[i], "%s[%d] is %d, not %d", name, i, values[i], expected[i]);
    }
}

static void booleans(recon_wall_table table, const char* name, int n, const char* expected) {
    recon_booleantype values[64];
    int i;
    recon_status status = recon_wall_table_get_signal_boolean(table, name, values);
    CHECK(status == RECON_OK, "read %s: %d", name, status);
    for (i = 0; status == RECON_OK && i < n; i++) {
        CHECK(values[i] == (expected[i] == 'T'), "%s[%d]", name, i);
    }
}

static int str_is(const msgpack_object* o, const char* s) {
    return o->type == MSGPACK_OBJECT_STR && o->via.str.size == strlen(s) && memcmp(o->via.str.ptr, s, o->via.str.size) == 0;
}

static int meta_string_is(const msgpack_object* meta, const char* key, const char* expected) {
    const char* s;
    size_t n;
    return recon_meta_find_string(meta, key, &s, &n) == RECON_OK && n == strlen(expected) && memcmp(s, expected, n) == 0;
}

/* The value of an object's field after its entries are applied */
static const msgpack_object* field(recon_wall_object object, const char* name, msgpack_object* scratch) {
    int index;
    recon_wall_object_field f;
    recon_booleantype ischar;
    void* value;
    msgpack_object* data;
    if (recon_wall_object_find_field(object, name, &index) != RECON_OK
            || recon_wall_object_get_field(object, index, &f) != RECON_OK
            || recon_wall_object_get_field_ischar(f, &ischar) != RECON_OK
            || recon_wall_object_get_field_value(f, &value) != RECON_OK) {
        return NULL;
    }
    if (ischar) {
        scratch->type = MSGPACK_OBJECT_STR;
        scratch->via.str.ptr = (const char*) value;
        scratch->via.str.size = (uint32_t) strlen((const char*) value);
        return scratch;
    }
    return recon_wall_object_get_mobj_data(value, &data) == RECON_OK ? data : NULL;
}

static void truncation(recon_wall wall, recon_booleantype truncated, recon_booleantype corrupt) {
    recon_booleantype t = 2, c = 2;
    CHECK(recon_wall_is_truncated(wall, &t, &c) == RECON_OK && t == truncated && c == corrupt,
            "truncated %d corrupt %d, expected %d %d", t, c, truncated, corrupt);
}

static void basic(void) {
    static const double time[] = {0.0, 0.25, 0.5, 0.75, 1.0}, x[] = {0.0, 0.0625, 0.25, 0.5625, 1.0};
    recon_wall wall = open_fixture("wall-basic/basic.wll");
    recon_wall_table table;
    msgpack_object meta;
    if (wall == NULL) {
        return;
    }
    table = table_of(wall, "T", 5);
    doubles(table, "time", 5, time);
    doubles(table, "x", 5, x);
    /* Every optional key omitted: metadata is empty */
    CHECK(recon_wall_get_meta(wall, &meta) == RECON_OK && meta.type == MSGPACK_OBJECT_MAP && meta.via.map.size == 0, "no file metadata");
    CHECK(recon_wall_table_get_meta(table, &meta) == RECON_OK && meta.via.map.size == 0, "no table metadata");
    truncation(wall, RECON_FALSE, RECON_FALSE);
    CHECK(recon_wall_close(wall) == RECON_OK, "close");
}

static void full(void) {
    static const double pos[] = {0.0, 0.125, -0.5, 2.0}, neg_pos[] = {-0.0, -0.125, 0.5, -2.0};
    static const double pos_mm[] = {0.0, 125.0, -500.0, 2000.0}, n_scaled[] = {-1.0, 1.5, -6.0, 6.5};
    static const int n[] = {0, 1, -2, 3}, neg_n[] = {0, -1, 2, -3};
    recon_wall wall = open_fixture("wall-full/full.wll");
    recon_wall_table table;
    recon_wall_object params, result;
    msgpack_object meta, scratch, values[4], c;
    const msgpack_object* v;
    double d, row[5];
    int i, version;
    if (wall == NULL) {
        return;
    }
    CHECK(recon_wall_get_meta(wall, &meta) == RECON_OK && meta_string_is(&meta, "title", "full"), "title");
    CHECK(recon_meta_find_int(&meta, "version", &version) == RECON_OK && version == 1, "version");
    table = table_of(wall, "run", 4);
    CHECK(recon_wall_table_get_meta(table, &meta) == RECON_OK && meta_string_is(&meta, "solver", "dassl"), "solver");
    CHECK(recon_meta_find_double(&meta, "tolerance", &d) == RECON_OK && d == 1e-6, "tolerance");
    CHECK(recon_wall_table_get_variable_meta(table, "pos", &meta) == RECON_OK && meta_string_is(&meta, "units", "m") && meta_string_is(&meta, "desc", "position"), "pos metadata");
    CHECK(recon_wall_table_get_variable_meta(table, "pos_mm", &meta) == RECON_OK && meta_string_is(&meta, "units", "mm"), "pos_mm metadata");
    CHECK(recon_wall_table_get_variable_meta(table, "flag", &meta) == RECON_OK && meta.via.map.size == 0, "flag has none");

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
    CHECK(recon_wall_table_get_signal_object(table, "n_scaled", values) == RECON_OK
            && values[1].type == MSGPACK_OBJECT_FLOAT64 && values[1].via.f64 == 1.5, "n_scaled as objects");
    CHECK(recon_wall_table_get_signal_object(table, "neg_n", values) == RECON_OK
            && values[2].type == MSGPACK_OBJECT_POSITIVE_INTEGER && values[2].via.u64 == 2, "neg_n as objects");
    CHECK(recon_wall_table_get_signal_object(table, "label_inv", values) == RECON_OK, "label_inv");
    for (i = 0; i < 4; i++) {
        char s[2] = {(char) ('a' + i), '\0'};
        CHECK(str_is(&values[i], s), "label_inv[%d] is unchanged", i);
    }
    /* The last row: time, n, flag, label, pos; a string reads as NaN */
    CHECK(recon_wall_table_get_row_double(table, 3, row) == RECON_OK && row[0] == 1.5 && row[1] == 3.0
            && row[2] == 0.0 && isnan(row[3]) && row[4] == 2.0, "row 3");
    CHECK(recon_wall_table_get_row_double(table, 4, row) == RECON_NOT_FOUND, "there is no row 4");

    CHECK(recon_wall_find_object(wall, "params", &params) == RECON_OK, "params");
    CHECK(recon_wall_object_get_meta(params, &meta) == RECON_OK && meta_string_is(&meta, "source", "model.mo"), "params metadata");
    CHECK(recon_wall_object_get_fields(params) == RECON_OK, "params fields");
    v = field(params, "k", &scratch);
    CHECK(v != NULL && v->type == MSGPACK_OBJECT_FLOAT64 && v->via.f64 == 1.5, "k");
    v = field(params, "name", &scratch);
    CHECK(v != NULL && str_is(v, "x"), "name");
    /* Replaced, not merged: {"c": 3} only */
    v = field(params, "nested", &scratch);
    CHECK(v != NULL && v->type == MSGPACK_OBJECT_MAP && v->via.map.size == 1
            && recon_meta_find(v, "c", &c) == RECON_OK && c.via.u64 == 3, "nested");
    CHECK(recon_wall_find_object(wall, "result", &result) == RECON_OK && recon_wall_object_get_fields(result) == RECON_OK, "result");
    v = field(result, "ok", &scratch);
    CHECK(v != NULL && v->type == MSGPACK_OBJECT_BOOLEAN && v->via.boolean, "ok");
    v = field(result, "err", &scratch);
    CHECK(v != NULL && v->type == MSGPACK_OBJECT_NIL, "err is nil");
    CHECK(recon_wall_object_get_meta(result, &meta) == RECON_OK && meta.via.map.size == 0, "result metadata");
    CHECK(recon_wall_close(wall) == RECON_OK, "close");
}

static void interleaved(void) {
    static const double fast[] = {0.0, 1.0, 2.0, 3.0, 4.0, 5.0}, slow[] = {-2.0, -5.0};
    recon_wall wall = open_fixture("wall-interleaved/interleaved.wll");
    recon_wall_object status;
    msgpack_object scratch;
    const msgpack_object* step;
    if (wall == NULL) {
        return;
    }
    doubles(table_of(wall, "fast", 6), "v", 6, fast);
    doubles(table_of(wall, "slow", 2), "w", 2, slow);
    CHECK(recon_wall_find_object(wall, "status", &status) == RECON_OK && recon_wall_object_get_fields(status) == RECON_OK, "status");
    step = field(status, "step", &scratch);
    CHECK(step != NULL && step->type == MSGPACK_OBJECT_POSITIVE_INTEGER && step->via.u64 == 5, "the last step wins");
    CHECK(recon_wall_close(wall) == RECON_OK, "close");
}

/* nil for optional maps, unknown keys at every level, an entry for an undeclared name */
static void tolerant(void) {
    static const int a[] = {1, 2}, b[] = {-1, -2};
    recon_wall wall = open_fixture("wall-tolerant/tolerant.wll");
    recon_wall_table table;
    recon_wall_object o;
    msgpack_object meta, scratch;
    const msgpack_object* x;
    if (wall == NULL) {
        return;
    }
    CHECK(recon_wall_get_meta(wall, &meta) == RECON_OK && meta.type == MSGPACK_OBJECT_MAP && meta.via.map.size == 0, "nil fmeta is empty");
    table = table_of(wall, "T", 2);
    ints(table, "a", 2, a);
    ints(table, "b", 2, b);
    CHECK(recon_wall_table_get_variable_meta(table, "a", &meta) == RECON_OK && meta.via.map.size == 0, "nil vmeta is empty");
    CHECK(recon_wall_find_object(wall, "o", &o) == RECON_OK && recon_wall_object_get_fields(o) == RECON_OK, "o");
    CHECK(recon_wall_object_get_meta(o, &meta) == RECON_OK && meta.type == MSGPACK_OBJECT_MAP && meta.via.map.size == 0, "nil object metadata is empty");
    x = field(o, "x", &scratch);
    CHECK(x != NULL && x->type == MSGPACK_OBJECT_POSITIVE_INTEGER && x->via.u64 == 1, "x");
    truncation(wall, RECON_FALSE, RECON_FALSE);
    CHECK(recon_wall_close(wall) == RECON_OK, "close");
}

static void empty(void) {
    recon_wall wall = open_fixture("wall-empty/empty.wll");
    recon_wall_table table;
    recon_wall_object o;
    int nsignals = -1, naliases = -1, nfields = -1;
    double values[1];
    if (wall == NULL) {
        return;
    }
    table = table_of(wall, "T", 0);
    CHECK(recon_wall_table_get_signal_double(table, "a", values) == RECON_OK, "a column with no rows");
    table = table_of(wall, "E", 0);
    CHECK(recon_wall_table_n_signals(table, &nsignals, &naliases) == RECON_OK && nsignals == 0 && naliases == 0, "E has no signals");
    CHECK(recon_wall_find_object(wall, "o", &o) == RECON_OK && recon_wall_object_get_fields(o) == RECON_OK
            && recon_wall_object_get_n_fields(o, &nfields) == RECON_OK && nfields == 0, "o has no fields");
    CHECK(recon_wall_close(wall) == RECON_OK, "close");
}

static void truncated(void) {
    static const double t2[] = {0.0, 1.0}, t1[] = {0.0};
    recon_wall wall = open_fixture("wall-truncated-entry/truncated-entry.wll");
    if (wall != NULL) {
        doubles(table_of(wall, "T", 2), "t", 2, t2);
        truncation(wall, RECON_TRUE, RECON_FALSE);
        CHECK(recon_wall_close(wall) == RECON_OK, "close");
    }
    wall = open_fixture("wall-truncated-length/truncated-length.wll");
    if (wall != NULL) {
        doubles(table_of(wall, "T", 1), "t", 1, t1);
        truncation(wall, RECON_TRUE, RECON_FALSE);
        CHECK(recon_wall_close(wall) == RECON_OK, "close");
    }
}

/* Walls written by crecon 1.0 (msgpack-c 0.5.6, raw strings), including a broken one */
static void legacy(void) {
    static const double two[] = {2.0, 2.0, 2.0}, minus_one[] = {-1.0, -1.0, -1.0}, eight[] = {8.0, 8.0, 8.0};
    recon_wall wall = open_fixture("legacy-crecon-wall/crecon.wll");
    recon_wall_table table;
    recon_wall_object o;
    msgpack_object scratch;
    const msgpack_object* f;
    if (wall != NULL) {
        table = table_of(wall, "myTable", 49);
        doubles(table, "variable1", 3, two);
        doubles(table, "variable7", 3, eight);
        /* aff(-1,1) of 2 and aff(-1,7) of 8: x*s + o */
        doubles(table, "1elbairav", 3, minus_one);
        doubles(table, "7elbairav", 3, minus_one);
        CHECK(recon_wall_find_object(wall, "object1", &o) == RECON_OK && recon_wall_object_get_fields(o) == RECON_OK, "object1");
        /* crecon 1.0 wrote integer fields as strings */
        f = field(o, "field9", &scratch);
        CHECK(f != NULL && str_is(f, "9"), "field9");
        truncation(wall, RECON_FALSE, RECON_FALSE);
        CHECK(recon_wall_close(wall) == RECON_OK, "close");
    }
    /* Its first entry has length 0: not msgpack, so reading stops there (9.2) */
    wall = open_fixture("legacy-crecon-broken-wall/crecon-broken.wll");
    if (wall != NULL) {
        table_of(wall, "myTable", 0);
        truncation(wall, RECON_TRUE, RECON_TRUE);
        CHECK(recon_wall_close(wall) == RECON_OK, "close");
    }
}

static void not_walls(void) {
    char path[512];
    recon_wall wall = NULL;
    snprintf(path, sizeof path, "%s/does-not-exist.wll", dir);
    CHECK(recon_wall_open(path, &wall) == RECON_READ_ERROR && wall == NULL, "a missing file");
    snprintf(path, sizeof path, "%s/README.md", dir);
    CHECK(recon_wall_open(path, &wall) == RECON_WRONG_FILE_TYPE && wall == NULL, "not a wall");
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
    printf("%d failure(s)\n", failures);
    return failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
