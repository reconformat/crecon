/*
 * recon-write SCENARIO OUT: writes a recon-spec read/write matrix scenario (recon-spec
 * matrix/README.md) with crecon's writers, as a wall if OUT ends in .wll and otherwise a meld.
 *
 * Exit status 0 on success, 1 if writing fails, 2 for usage. (3, "not supported", is never
 * needed: crecon writes float 32 per value in walls and per column in melds.)
 *
 * Copyright (c) 2026 CAE Tech Limited
 * SPDX-License-Identifier: MIT
 */
#include <crecon.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(call)                                                                     \
    do {                                                                                \
        recon_status s_ = (call);                                                       \
        if (s_ != RECON_OK) {                                                           \
            fprintf(stderr, "recon-write: %s: %s\n", #call, recon_status_string(s_));   \
            return 1;                                                                   \
        }                                                                               \
    } while (0)

/* A key of a scenario map, or NULL */
static const msgpack_object* get(const msgpack_object* map, const char* key) {
    size_t n = strlen(key);
    uint32_t i;
    if (map == NULL || map->type != MSGPACK_OBJECT_MAP) {
        return NULL;
    }
    for (i = 0; i < map->via.map.size; i++) {
        const msgpack_object* k = &map->via.map.ptr[i].key;
        if (k->type == MSGPACK_OBJECT_STR && k->via.str.size == n && memcmp(k->via.str.ptr, key, n) == 0) {
            return &map->via.map.ptr[i].val;
        }
    }
    return NULL;
}

static uint32_t count(const msgpack_object* array) {
    return array != NULL && array->type == MSGPACK_OBJECT_ARRAY ? array->via.array.size : 0;
}

static const msgpack_object* item(const msgpack_object* array, uint32_t i) {
    return &array->via.array.ptr[i];
}

/* A string as a NUL-terminated copy (freed by the caller) */
static char* text(const msgpack_object* o) {
    char* s;
    if (o == NULL || o->type != MSGPACK_OBJECT_STR) {
        return NULL;
    }
    s = malloc(o->via.str.size + 1);
    if (s != NULL) {
        memcpy(s, o->via.str.ptr, o->via.str.size);
        s[o->via.str.size] = '\0';
    }
    return s;
}

static int is_type(const msgpack_object* signal, const char* type) {
    const msgpack_object* t = get(signal, "type");
    size_t n = strlen(type);
    return t != NULL && t->type == MSGPACK_OBJECT_STR && t->via.str.size == n && memcmp(t->via.str.ptr, type, n) == 0;
}

static double number(const msgpack_object* o) {
    switch (o->type) {
        case MSGPACK_OBJECT_POSITIVE_INTEGER:
            return (double)o->via.u64;
        case MSGPACK_OBJECT_NEGATIVE_INTEGER:
            return (double)o->via.i64;
        default:
            return o->via.f64;
    }
}

/* Sets every key of a scenario metadata map */
static int set_meta(recon_meta* meta, const msgpack_object* map) {
    uint32_t i;
    if (map == NULL || map->type != MSGPACK_OBJECT_MAP) {
        return 0;
    }
    for (i = 0; i < map->via.map.size; i++) {
        char* key = text(&map->via.map.ptr[i].key);
        recon_status s;
        if (key == NULL) {
            return 1;
        }
        s = recon_meta_set_value(meta, key, &map->via.map.ptr[i].val);
        free(key);
        if (s != RECON_OK) {
            fprintf(stderr, "recon-write: metadata: %s\n", recon_status_string(s));
            return 1;
        }
    }
    return 0;
}

static int write_wall(const msgpack_object* sc, const char* out) {
    const msgpack_object* tables = get(sc, "tables");
    const msgpack_object* objects = get(sc, "objects");
    recon_wall* wall;
    recon_meta* meta;
    recon_wall_table** tws = calloc(count(tables) + 1, sizeof *tws);
    recon_wall_object** ows = calloc(count(objects) + 1, sizeof *ows);
    uint32_t k, j, r, e;
    CHECK(recon_wall_create(out, &wall));
    CHECK(recon_wall_meta(wall, &meta));
    if (set_meta(meta, get(sc, "metadata"))) return 1;
    for (k = 0; k < count(tables); k++) {
        const msgpack_object* t = item(tables, k);
        const msgpack_object* signals = get(t, "signals");
        const msgpack_object* aliases = get(t, "aliases");
        char* name = text(get(t, "name"));
        CHECK(recon_wall_add_table(wall, name, &tws[k]));
        free(name);
        CHECK(recon_wall_table_meta(tws[k], &meta));
        if (set_meta(meta, get(t, "metadata"))) return 1;
        for (j = 0; j < count(signals); j++) {
            char* v = text(get(item(signals, j), "name"));
            CHECK(recon_wall_table_add_signal(tws[k], v));
            CHECK(recon_wall_table_variable_meta(tws[k], v, &meta));
            free(v);
            if (set_meta(meta, get(item(signals, j), "metadata"))) return 1;
        }
        for (j = 0; j < count(aliases); j++) {
            const msgpack_object* a = item(aliases, j);
            char* v = text(get(a, "name"));
            char* of = text(get(a, "of"));
            char* transform = text(get(a, "transform"));
            CHECK(recon_wall_table_add_alias(tws[k], v, of, transform));
            CHECK(recon_wall_table_variable_meta(tws[k], v, &meta));
            free(v);
            free(of);
            free(transform);
            if (set_meta(meta, get(a, "metadata"))) return 1;
        }
    }
    for (k = 0; k < count(objects); k++) {
        char* name = text(get(item(objects, k), "name"));
        CHECK(recon_wall_add_object(wall, name, &ows[k]));
        free(name);
        CHECK(recon_wall_object_meta(ows[k], &meta));
        if (set_meta(meta, get(item(objects, k), "metadata"))) return 1;
    }
    CHECK(recon_wall_finalize(wall));
    for (k = 0; k < count(tables); k++) {
        const msgpack_object* signals = get(item(tables, k), "signals");
        const msgpack_object* rows = get(item(tables, k), "rows");
        for (r = 0; r < count(rows); r++) {
            const msgpack_object* row = item(rows, r);
            CHECK(recon_wall_table_begin_row(tws[k]));
            for (j = 0; j < count(row); j++) {
                const msgpack_object* signal = item(signals, j);
                const msgpack_object* x = item(row, j);
                if (is_type(signal, "float64")) {
                    CHECK(recon_wall_table_write_double(tws[k], number(x)));
                } else if (is_type(signal, "float32")) {
                    CHECK(recon_wall_table_write_float(tws[k], (float)number(x)));
                } else {
                    CHECK(recon_wall_table_write_value(tws[k], x));
                }
            }
            CHECK(recon_wall_table_end_row(tws[k]));
        }
    }
    for (k = 0; k < count(objects); k++) {
        const msgpack_object* entries = get(item(objects, k), "fields");
        for (e = 0; e < count(entries); e++) {
            const msgpack_object* entry = item(entries, e);
            CHECK(recon_wall_object_begin_fields(ows[k]));
            for (j = 0; j < entry->via.map.size; j++) {
                char* field = text(&entry->via.map.ptr[j].key);
                CHECK(recon_wall_object_write_value(ows[k], field, &entry->via.map.ptr[j].val));
                free(field);
            }
            CHECK(recon_wall_object_end_fields(ows[k]));
        }
    }
    free(tws);
    free(ows);
    CHECK(recon_wall_close(wall));
    return 0;
}

/* Writes one meld column of a signal of the given scenario type */
static recon_status write_column(recon_meld_table* tw, const char* name, const msgpack_object* signal,
                                 const msgpack_object* rows, uint32_t j) {
    uint32_t n = count(rows), r;
    recon_status s;
    if (is_type(signal, "float64") || is_type(signal, "float32")) {
        double* d = malloc((n + 1) * sizeof *d);
        float* f = malloc((n + 1) * sizeof *f);
        for (r = 0; r < n; r++) {
            d[r] = number(item(item(rows, r), j));
            f[r] = (float)d[r];
        }
        s = is_type(signal, "float32") ? recon_meld_table_write_float(tw, name, f, n)
                                       : recon_meld_table_write_double(tw, name, d, n);
        free(d);
        free(f);
    } else {
        msgpack_object* v = malloc((n + 1) * sizeof *v);
        for (r = 0; r < n; r++) {
            v[r] = *item(item(rows, r), j);
        }
        s = recon_meld_table_write_value(tw, name, v, n);
        free(v);
    }
    return s;
}

static int write_meld(const msgpack_object* sc, const char* out) {
    const msgpack_object* tables = get(sc, "tables");
    const msgpack_object* objects = get(sc, "objects");
    recon_meld* meld;
    recon_meta* meta;
    recon_meld_table** tws = calloc(count(tables) + 1, sizeof *tws);
    recon_meld_object** ows = calloc(count(objects) + 1, sizeof *ows);
    uint32_t k, j, e, i;
    CHECK(recon_meld_create(out, NULL, &meld));
    CHECK(recon_meld_meta(meld, &meta));
    if (set_meta(meta, get(sc, "metadata"))) return 1;
    for (k = 0; k < count(tables); k++) {
        const msgpack_object* t = item(tables, k);
        const msgpack_object* signals = get(t, "signals");
        const msgpack_object* aliases = get(t, "aliases");
        char* name = text(get(t, "name"));
        CHECK(recon_meld_add_table(meld, name, &tws[k]));
        free(name);
        CHECK(recon_meld_table_meta(tws[k], &meta));
        if (set_meta(meta, get(t, "metadata"))) return 1;
        for (j = 0; j < count(signals); j++) {
            char* v = text(get(item(signals, j), "name"));
            CHECK(recon_meld_table_add_signal(tws[k], v));
            CHECK(recon_meld_table_variable_meta(tws[k], v, &meta));
            free(v);
            if (set_meta(meta, get(item(signals, j), "metadata"))) return 1;
        }
        for (j = 0; j < count(aliases); j++) {
            const msgpack_object* a = item(aliases, j);
            char* v = text(get(a, "name"));
            char* of = text(get(a, "of"));
            char* transform = text(get(a, "transform"));
            CHECK(recon_meld_table_add_alias(tws[k], v, of, transform));
            CHECK(recon_meld_table_variable_meta(tws[k], v, &meta));
            free(v);
            free(of);
            free(transform);
            if (set_meta(meta, get(a, "metadata"))) return 1;
        }
    }
    for (k = 0; k < count(objects); k++) {
        char* name = text(get(item(objects, k), "name"));
        CHECK(recon_meld_add_object(meld, name, &ows[k]));
        free(name);
        CHECK(recon_meld_object_meta(ows[k], &meta));
        if (set_meta(meta, get(item(objects, k), "metadata"))) return 1;
    }
    CHECK(recon_meld_finalize(meld));
    for (k = 0; k < count(tables); k++) {
        const msgpack_object* signals = get(item(tables, k), "signals");
        const msgpack_object* rows = get(item(tables, k), "rows");
        for (j = 0; j < count(signals); j++) {
            char* v = text(get(item(signals, j), "name"));
            CHECK(write_column(tws[k], v, item(signals, j), rows, j));
            free(v);
        }
    }
    for (k = 0; k < count(objects); k++) {
        /* A meld object is one entry: the wall's entries merged, a later value of a field
         * replacing an earlier one (CLARIFICATIONS 5.1.5) */
        const msgpack_object* entries = get(item(objects, k), "fields");
        CHECK(recon_meld_object_begin_fields(ows[k]));
        for (e = 0; e < count(entries); e++) {
            const msgpack_object* entry = item(entries, e);
            for (i = 0; i < entry->via.map.size; i++) {
                const msgpack_object* key = &entry->via.map.ptr[i].key;
                const msgpack_object* value = &entry->via.map.ptr[i].val;
                uint32_t later, m;
                int replaced = 0;
                char* field;
                /* written at its first appearance, with its last value */
                for (later = 0; later < e && !replaced; later++) {
                    const msgpack_object* before = item(entries, later);
                    for (m = 0; m < before->via.map.size; m++) {
                        if (msgpack_object_equal(before->via.map.ptr[m].key, *key)) {
                            replaced = 1;
                        }
                    }
                }
                if (replaced) {
                    continue;
                }
                for (later = e + 1; later < count(entries); later++) {
                    const msgpack_object* after = item(entries, later);
                    for (m = 0; m < after->via.map.size; m++) {
                        if (msgpack_object_equal(after->via.map.ptr[m].key, *key)) {
                            value = &after->via.map.ptr[m].val;
                        }
                    }
                }
                field = text(key);
                CHECK(recon_meld_object_write_value(ows[k], field, value));
                free(field);
            }
        }
        CHECK(recon_meld_object_end_fields(ows[k]));
    }
    free(tws);
    free(ows);
    CHECK(recon_meld_close(meld));
    return 0;
}

int main(int argc, char** argv) {
    FILE* f;
    long size;
    char* bytes;
    msgpack_unpacked scenario;
    size_t offset = 0;
    size_t n;
    int status;
    if (argc != 3) {
        fprintf(stderr, "usage: recon-write SCENARIO OUT\n\n"
                "Writes a recon-spec read/write matrix scenario (msgpack) as a wall (OUT ending\n"
                "in .wll) or a meld.\n");
        return 2;
    }
    f = fopen(argv[1], "rb");
    if (f == NULL || fseek(f, 0, SEEK_END) != 0 || (size = ftell(f)) < 0 || fseek(f, 0, SEEK_SET) != 0) {
        fprintf(stderr, "recon-write: cannot read %s\n", argv[1]);
        return 1;
    }
    bytes = malloc((size_t)size + 1);
    if (bytes == NULL || fread(bytes, 1, (size_t)size, f) != (size_t)size) {
        fprintf(stderr, "recon-write: cannot read %s\n", argv[1]);
        return 1;
    }
    fclose(f);
    msgpack_unpacked_init(&scenario);
    if (msgpack_unpack_next(&scenario, bytes, (size_t)size, &offset) != MSGPACK_UNPACK_SUCCESS ||
        scenario.data.type != MSGPACK_OBJECT_MAP) {
        fprintf(stderr, "recon-write: %s is not a scenario\n", argv[1]);
        return 1;
    }
    n = strlen(argv[2]);
    if (n >= 4 && strcmp(argv[2] + n - 4, ".wll") == 0) {
        status = write_wall(&scenario.data, argv[2]);
    } else {
        status = write_meld(&scenario.data, argv[2]);
    }
    msgpack_unpacked_destroy(&scenario);
    free(bytes);
    return status;
}
