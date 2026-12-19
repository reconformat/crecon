/*
 * Metadata round trip: file, table, variable (signal and alias) and object metadata of every
 * type, including a nested value, written and read back; and the errors the writers give.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "crecon.h"

static int failures = 0;

#define CHECK(cond, ...) do { if (!(cond)) { failures++; printf("FAILED line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static int string_is(const msgpack_object* meta, const char* key, const char* expected) {
    const char* s;
    size_t n;
    return recon_meta_find_string(meta, key, &s, &n) == RECON_OK && n == strlen(expected) && memcmp(s, expected, n) == 0;
}

static void write_wall(const char* path) {
    recon_wall wall;
    recon_wall_table table;
    recon_wall_object object;
    recon_wall_object_mobj nested;
    msgpack_packer* pk;
    recon_status status;
    int i;

    CHECK(recon_wall_create(path, 1, 1, &wall) == RECON_OK, "create");
    CHECK(recon_wall_add_meta_string(wall, "title", "meta test") == RECON_OK, "file string");
    CHECK(recon_wall_add_meta_int(wall, "version", 3) == RECON_OK, "file int");
    CHECK(recon_wall_add_meta_double(wall, "scale", 0.25) == RECON_OK, "file double");
    CHECK(recon_wall_add_meta_boolean(wall, "final", RECON_TRUE) == RECON_OK, "file boolean");
    CHECK(recon_wall_add_meta_int(wall, "version", 4) == RECON_NAME_NOT_UNIQUE, "duplicate key");

    /* A nested value: {"tags": ["a", "b"], "n": -1} */
    CHECK(recon_wall_object_new_mobj(&nested) == RECON_OK, "new mobj");
    CHECK(recon_wall_object_get_mobj_packer(nested, &pk) == RECON_OK, "packer");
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
    CHECK(recon_wall_object_finish_mobj(nested) == RECON_OK, "finish mobj");
    CHECK(recon_wall_add_meta_object(wall, "extra", nested) == RECON_OK, "file object");

    CHECK(recon_wall_add_table(wall, "run", 2, 1, &table) == RECON_OK, "add table");
    CHECK(recon_wall_table_add_signal(table, "time") == RECON_OK, "signal");
    CHECK(recon_wall_table_add_signal(table, "pos") == RECON_OK, "signal");
    CHECK(recon_wall_table_add_alias(table, "pos_mm", "pos", "aff(1000,0)") == RECON_OK, "alias");
    CHECK(recon_wall_table_add_meta_string(table, "solver", "dassl") == RECON_OK, "table string");
    CHECK(recon_wall_table_add_meta_double(table, "tolerance", 1e-6) == RECON_OK, "table double");
    CHECK(recon_wall_table_add_meta_object(table, "extra", nested) == RECON_OK, "table object");
    CHECK(recon_wall_table_add_variable_meta_string(table, "time", "units", "s") == RECON_OK, "signal meta");
    CHECK(recon_wall_table_add_variable_meta_string(table, "pos_mm", "units", "mm") == RECON_OK, "alias meta");
    CHECK(recon_wall_table_add_variable_meta_int(table, "pos_mm", "digits", 2) == RECON_OK, "alias meta int");
    CHECK(recon_wall_table_add_variable_meta_string(table, "nothing", "units", "m") == RECON_NOT_FOUND, "unknown variable");

    CHECK(recon_wall_add_object(wall, "params", &object) == RECON_OK, "add object");
    CHECK(recon_wall_object_add_meta_string(object, "source", "model.mo") == RECON_OK, "object string");
    CHECK(recon_wall_object_add_meta_boolean(object, "fixed", RECON_FALSE) == RECON_OK, "object boolean");
    recon_wall_object_free_mobj(nested);

    for (i = 0; i < 3; i++) {
        CHECK(recon_wall_table_start_row(table) == RECON_OK, "start row");
        CHECK(recon_wall_table_row_add_double(table, 0.5 * i) == RECON_OK, "time");
        CHECK(recon_wall_table_row_add_double(table, 0.125 * i) == RECON_OK, "pos");
        CHECK(recon_wall_table_end_row(table) == RECON_OK, "end row");
    }
    /* The first row wrote the header: no more metadata */
    status = recon_wall_add_meta_int(wall, "late", 1);
    CHECK(status == RECON_ALREADY_FINALIZED, "metadata after finalize: %d", status);
    CHECK(recon_wall_table_add_meta_int(table, "late", 1) == RECON_ALREADY_FINALIZED, "table metadata after finalize");
    CHECK(recon_wall_close(wall) == RECON_OK, "close");
}

static void read_wall(const char* path) {
    recon_wall wall;
    recon_wall_table table;
    recon_wall_object object;
    msgpack_object meta, extra, tags;
    double d;
    int n;
    recon_booleantype b;
    double values[3];

    if (recon_wall_open(path, &wall) != RECON_OK) {
        CHECK(0, "open");
        return;
    }
    CHECK(recon_wall_get_meta(wall, &meta) == RECON_OK, "file meta");
    CHECK(meta.type == MSGPACK_OBJECT_MAP && meta.via.map.size == 5, "file meta has 5 keys");
    CHECK(string_is(&meta, "title", "meta test"), "title");
    CHECK(recon_meta_find_int(&meta, "version", &n) == RECON_OK && n == 3, "version");
    CHECK(recon_meta_find_double(&meta, "scale", &d) == RECON_OK && d == 0.25, "scale");
    CHECK(recon_meta_find_double(&meta, "version", &d) == RECON_OK && d == 3.0, "an int read as a double");
    CHECK(recon_meta_find_boolean(&meta, "final", &b) == RECON_OK && b == RECON_TRUE, "final");
    CHECK(recon_meta_find_int(&meta, "title", &n) == RECON_TYPE_MISMATCH, "a string is not an int");
    CHECK(recon_meta_find_int(&meta, "absent", &n) == RECON_NOT_FOUND, "absent key");
    CHECK(recon_meta_find(&meta, "extra", &extra) == RECON_OK && extra.type == MSGPACK_OBJECT_MAP, "nested map");
    CHECK(recon_meta_find_int(&extra, "n", &n) == RECON_OK && n == -1, "nested n");
    CHECK(recon_meta_find(&extra, "tags", &tags) == RECON_OK && tags.type == MSGPACK_OBJECT_ARRAY && tags.via.array.size == 2, "nested tags");

    CHECK(recon_wall_find_table(wall, "run", &table) == RECON_OK, "table");
    CHECK(recon_wall_table_get_meta(table, &meta) == RECON_OK && string_is(&meta, "solver", "dassl"), "solver");
    CHECK(recon_meta_find_double(&meta, "tolerance", &d) == RECON_OK && d == 1e-6, "tolerance");
    CHECK(recon_meta_find(&meta, "extra", &extra) == RECON_OK && extra.type == MSGPACK_OBJECT_MAP, "table nested");
    CHECK(recon_wall_table_get_variable_meta(table, "time", &meta) == RECON_OK && string_is(&meta, "units", "s"), "time units");
    CHECK(recon_wall_table_get_variable_meta(table, "pos_mm", &meta) == RECON_OK && string_is(&meta, "units", "mm"), "pos_mm units");
    CHECK(recon_meta_find_int(&meta, "digits", &n) == RECON_OK && n == 2, "pos_mm digits");
    CHECK(recon_wall_table_get_variable_meta(table, "pos", &meta) == RECON_OK && meta.type == MSGPACK_OBJECT_MAP && meta.via.map.size == 0, "pos has none");
    CHECK(recon_wall_table_get_variable_meta(table, "nothing", &meta) == RECON_NOT_FOUND, "unknown variable");
    CHECK(recon_wall_table_get_signal_double(table, "pos_mm", values) == RECON_OK && values[2] == 250.0, "pos_mm values");

    CHECK(recon_wall_find_object(wall, "params", &object) == RECON_OK, "object");
    CHECK(recon_wall_object_get_meta(object, &meta) == RECON_OK && string_is(&meta, "source", "model.mo"), "source");
    CHECK(recon_meta_find_boolean(&meta, "fixed", &b) == RECON_OK && b == RECON_FALSE, "fixed");
    CHECK(recon_wall_close(wall) == RECON_OK, "close");
}

int main(void) {
    write_wall("meta.wll");
    read_wall("meta.wll");
    printf("%d failure(s)\n", failures);
    return failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
