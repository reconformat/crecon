/*
 * Metadata round trip: file, table, variable (signal and alias) and object metadata of every
 * type, including a nested value, written and read back; and the errors the writers give.
 *
 * Copyright (c) 2026 CAE Tech Limited
 * SPDX-License-Identifier: MIT
 */
#include "test.h"

static void write_wall(const char* path) {
    recon_wall* wall;
    recon_wall_table* table;
    recon_wall_object* object;
    recon_meta* meta;
    recon_packed* nested;
    msgpack_packer* pk;
    const msgpack_object* value;
    size_t n;
    int i;

    CHECK_OK(recon_wall_create(path, &wall));
    CHECK_OK(recon_wall_meta(wall, &meta));
    CHECK_OK(recon_meta_set_string(meta, "title", "meta test"));
    CHECK_OK(recon_meta_set_int64(meta, "version", 3));
    CHECK_OK(recon_meta_set_double(meta, "scale", 0.25));
    CHECK_OK(recon_meta_set_bool(meta, "final", true));
    CHECK_STATUS(recon_meta_set_int64(meta, "version", 4), RECON_ALREADY_DEFINED);
    CHECK_STATUS(recon_meta_set_string(meta, "x", NULL), RECON_INVALID_ARGUMENT);
    /* Written metadata is not read back while writing */
    CHECK_STATUS(recon_meta_n_keys(meta, &n), RECON_WRONG_MODE);

    /* A nested value: {"tags": ["a", "b"], "n": -1} */
    CHECK_OK(recon_packed_new(&nested));
    CHECK_OK(recon_packed_packer(nested, &pk));
    msgpack_pack_map(pk, 2);
    msgpack_pack_str(pk, 4);
    msgpack_pack_str_body(pk, "tags", 4);
    msgpack_pack_array(pk, 2);
    msgpack_pack_str(pk, 1);
    msgpack_pack_str_body(pk, "a", 1);
    msgpack_pack_str(pk, 1);
    msgpack_pack_str_body(pk, "b", 1);
    msgpack_pack_str(pk, 1);
    msgpack_pack_str_body(pk, "n", 1);
    msgpack_pack_int(pk, -1);
    CHECK_OK(recon_packed_value(nested, &value));
    CHECK_OK(recon_meta_set_value(meta, "extra", value));

    CHECK_OK(recon_wall_add_table(wall, "run", &table));
    CHECK_OK(recon_wall_table_add_signal(table, "time"));
    CHECK_OK(recon_wall_table_add_signal(table, "pos"));
    CHECK_OK(recon_wall_table_add_alias(table, "pos_mm", "pos", "aff(1000,0)"));
    CHECK_OK(recon_wall_table_meta(table, &meta));
    CHECK_OK(recon_meta_set_string(meta, "solver", "dassl"));
    CHECK_OK(recon_meta_set_double(meta, "tolerance", 1e-6));
    CHECK_OK(recon_meta_set_value(meta, "extra", value));
    CHECK_OK(recon_wall_table_variable_meta(table, "time", &meta));
    CHECK_OK(recon_meta_set_string(meta, "units", "s"));
    CHECK_OK(recon_wall_table_variable_meta(table, "pos_mm", &meta));
    CHECK_OK(recon_meta_set_string(meta, "units", "mm"));
    CHECK_OK(recon_meta_set_int64(meta, "digits", 2));
    CHECK_STATUS(recon_wall_table_variable_meta(table, "nothing", &meta), RECON_NOT_FOUND);

    CHECK_OK(recon_wall_add_object(wall, "params", &object));
    CHECK_OK(recon_wall_object_meta(object, &meta));
    CHECK_OK(recon_meta_set_string(meta, "source", "model.mo"));
    CHECK_OK(recon_meta_set_bool(meta, "fixed", false));
    recon_packed_free(nested);

    for (i = 0; i < 3; i++) {
        double row[2];
        row[0] = 0.5 * i;
        row[1] = 0.125 * i;
        CHECK_OK(recon_wall_table_write_row_double(table, row, 2));
    }
    /* The first row wrote the header: no more metadata */
    CHECK_OK(recon_wall_meta(wall, &meta));
    CHECK_STATUS(recon_meta_set_int64(meta, "late", 1), RECON_ALREADY_FINALIZED);
    CHECK_OK(recon_wall_table_meta(table, &meta));
    CHECK_STATUS(recon_meta_set_int64(meta, "late", 1), RECON_ALREADY_FINALIZED);
    CHECK_OK(recon_wall_close(wall));
}

static void read_wall(const char* path) {
    recon_wall* wall;
    recon_wall_table* table;
    recon_wall_object* object;
    recon_meta* meta;
    msgpack_object extra, v;
    const char* key;
    size_t n, length;
    double d;
    int64_t i;
    bool b;
    double values[3];

    if (recon_wall_open(path, &wall) != RECON_OK) {
        CHECK(0, "open");
        return;
    }
    CHECK_OK(recon_wall_meta(wall, &meta));
    CHECK(meta_size(meta) == 5, "file meta has 5 keys");
    CHECK(meta_string_is(meta, "title", "meta test"), "title");
    CHECK(recon_meta_get_int64(meta, "version", &i) == RECON_OK && i == 3, "version");
    CHECK(recon_meta_get_double(meta, "scale", &d) == RECON_OK && d == 0.25, "scale");
    CHECK(recon_meta_get_double(meta, "version", &d) == RECON_OK && d == 3.0, "an int read as a double");
    CHECK(recon_meta_get_bool(meta, "final", &b) == RECON_OK && b, "final");
    CHECK_STATUS(recon_meta_get_int64(meta, "title", &i), RECON_TYPE_MISMATCH);
    CHECK_STATUS(recon_meta_get_int64(meta, "scale", &i), RECON_TYPE_MISMATCH);
    CHECK_STATUS(recon_meta_get_int64(meta, "absent", &i), RECON_NOT_FOUND);
    CHECK_STATUS(recon_meta_set_int64(meta, "x", 1), RECON_WRONG_MODE);
    CHECK(recon_meta_entry(meta, 0, &key, &length, &v) == RECON_OK && length == 5 && memcmp(key, "title", 5) == 0
            && str_is(&v, "meta test"), "the first entry");
    CHECK_STATUS(recon_meta_entry(meta, 5, &key, &length, &v), RECON_NOT_FOUND);
    CHECK(recon_meta_get_value(meta, "extra", &extra) == RECON_OK && extra.type == MSGPACK_OBJECT_MAP && extra.via.map.size == 2, "nested map");
    CHECK(str_is(&extra.via.map.ptr[0].key, "tags") && extra.via.map.ptr[0].val.type == MSGPACK_OBJECT_ARRAY
            && extra.via.map.ptr[0].val.via.array.size == 2, "nested tags");
    CHECK(extra.via.map.ptr[1].val.type == MSGPACK_OBJECT_NEGATIVE_INTEGER && extra.via.map.ptr[1].val.via.i64 == -1, "nested n");

    CHECK_OK(recon_wall_find_table(wall, "run", &table));
    CHECK_OK(recon_wall_table_meta(table, &meta));
    CHECK(meta_string_is(meta, "solver", "dassl"), "solver");
    CHECK(recon_meta_get_double(meta, "tolerance", &d) == RECON_OK && d == 1e-6, "tolerance");
    CHECK(recon_meta_get_value(meta, "extra", &extra) == RECON_OK && extra.type == MSGPACK_OBJECT_MAP, "table nested");
    CHECK(recon_wall_table_variable_meta(table, "time", &meta) == RECON_OK && meta_string_is(meta, "units", "s"), "time units");
    CHECK(recon_wall_table_variable_meta(table, "pos_mm", &meta) == RECON_OK && meta_string_is(meta, "units", "mm"), "pos_mm units");
    CHECK(recon_meta_get_int64(meta, "digits", &i) == RECON_OK && i == 2, "pos_mm digits");
    CHECK(recon_wall_table_variable_meta(table, "pos", &meta) == RECON_OK && meta_size(meta) == 0, "pos has none");
    CHECK_STATUS(recon_wall_table_variable_meta(table, "nothing", &meta), RECON_NOT_FOUND);
    CHECK(recon_wall_table_read_double(table, "pos_mm", values, 3, &n) == RECON_OK && n == 3 && values[2] == 250.0, "pos_mm values");

    CHECK_OK(recon_wall_find_object(wall, "params", &object));
    CHECK_OK(recon_wall_object_meta(object, &meta));
    CHECK(meta_string_is(meta, "source", "model.mo"), "source");
    CHECK(recon_meta_get_bool(meta, "fixed", &b) == RECON_OK && !b, "fixed");
    CHECK_OK(recon_wall_close(wall));
}

int main(void) {
    write_wall("meta.wll");
    read_wall("meta.wll");
    return report();
}
