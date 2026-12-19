/*
 * recon-dump FILE: prints a wall or meld file as the canonical JSON of recon-spec's
 * fixtures/README.md, so recon-spec's tools/check.py can check crecon:
 *
 *     python recon-spec/tools/check.py build/gcc/bin/recon-dump
 *
 * Exit status 0 on success, 1 if the file cannot be read, 2 for usage. Warnings (a truncated
 * or corrupt wall) go to stderr.
 *
 * Copyright (c) 2026 CAE Tech Limited
 * SPDX-License-Identifier: MIT
 */
#include <crecon.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char* program = "recon-dump";
static const char* path;

static void fail(const char* what, recon_status status) {
    fprintf(stderr, "%s: %s: %s: %s\n", program, path, what, recon_status_string(status));
    exit(1);
}

#define TRY(what, call) do { recon_status s_ = (call); if (s_ != RECON_OK) fail(what, s_); } while (0)

/* JSON */

static void put_char_escaped(unsigned long c) {
    if (c == '"' || c == '\\') {
        printf("\\%c", (int) c);
    } else if (c < 0x20) {
        printf("\\u%04lx", c);
    } else if (c < 0x80) {
        putchar((int) c);
    } else if (c < 0x800) {
        putchar((int) (0xC0 | (c >> 6)));
        putchar((int) (0x80 | (c & 0x3F)));
    } else if (c < 0x10000) {
        putchar((int) (0xE0 | (c >> 12)));
        putchar((int) (0x80 | ((c >> 6) & 0x3F)));
        putchar((int) (0x80 | (c & 0x3F)));
    } else {
        putchar((int) (0xF0 | (c >> 18)));
        putchar((int) (0x80 | ((c >> 12) & 0x3F)));
        putchar((int) (0x80 | ((c >> 6) & 0x3F)));
        putchar((int) (0x80 | (c & 0x3F)));
    }
}

/* A string of UTF-8 bytes; invalid UTF-8 becomes U+FFFD, one per maximal invalid part, as
 * Python's "replace" does (the reference reader decodes with it, CLARIFICATIONS 2.1) */
static void put_string(const char* s, size_t n) {
    const unsigned char* b = (const unsigned char*) s;
    size_t i = 0, need, k;
    unsigned long c;
    unsigned char lo, hi;
    putchar('"');
    while (i < n) {
        if (b[i] < 0x80) {
            put_char_escaped(b[i++]);
            continue;
        }
        lo = 0x80;
        hi = 0xBF;
        if (b[i] >= 0xC2 && b[i] <= 0xDF) {
            need = 1;
            c = b[i] & 0x1F;
        } else if (b[i] >= 0xE0 && b[i] <= 0xEF) {
            need = 2;
            c = b[i] & 0x0F;
            lo = b[i] == 0xE0 ? 0xA0 : 0x80;
            hi = b[i] == 0xED ? 0x9F : 0xBF;
        } else if (b[i] >= 0xF0 && b[i] <= 0xF4) {
            need = 3;
            c = b[i] & 0x07;
            lo = b[i] == 0xF0 ? 0x90 : 0x80;
            hi = b[i] == 0xF4 ? 0x8F : 0xBF;
        } else {
            put_char_escaped(0xFFFD);
            i++;
            continue;
        }
        for (k = 1; k <= need; k++) {
            if (i + k >= n || b[i + k] < (k == 1 ? lo : 0x80) || b[i + k] > (k == 1 ? hi : 0xBF)) {
                break;
            }
            c = (c << 6) | (b[i + k] & 0x3F);
        }
        if (k <= need) {
            put_char_escaped(0xFFFD);
            i += k;
        } else {
            put_char_escaped(c);
            i += need + 1;
        }
    }
    putchar('"');
}

static void put_cstring(const char* s) {
    put_string(s, strlen(s));
}

/* A double as JSON that reads back to the same double, as Python's json reads it */
static void put_double(double x) {
    char buffer[40];
    if (isnan(x)) {
        printf("NaN");
    } else if (isinf(x)) {
        printf(x > 0 ? "Infinity" : "-Infinity");
    } else {
        snprintf(buffer, sizeof buffer, "%.17g", x);
        /* Still a float to a JSON reader ("-0" would be the integer 0) */
        if (strpbrk(buffer, ".eE") == NULL) {
            strcat(buffer, ".0");
        }
        printf("%s", buffer);
    }
}

static void put_value(const msgpack_object* o);

/* A map key: JSON keys are strings, so other keys are written as Python's json writes them */
static void put_key(const msgpack_object* k) {
    switch (k->type) {
        case MSGPACK_OBJECT_STR:
            put_string(k->via.str.ptr, k->via.str.size);
            break;
        case MSGPACK_OBJECT_BIN:
            put_string(k->via.bin.ptr, k->via.bin.size);
            break;
        case MSGPACK_OBJECT_NIL:
            printf("\"null\"");
            break;
        case MSGPACK_OBJECT_BOOLEAN:
            printf(k->via.boolean ? "\"true\"" : "\"false\"");
            break;
        default:
            putchar('"');
            put_value(k);
            putchar('"');
            break;
    }
}

static void put_value(const msgpack_object* o) {
    uint32_t i;
    switch (o->type) {
        case MSGPACK_OBJECT_NIL:
            printf("null");
            break;
        case MSGPACK_OBJECT_BOOLEAN:
            printf(o->via.boolean ? "true" : "false");
            break;
        case MSGPACK_OBJECT_POSITIVE_INTEGER:
            printf("%llu", (unsigned long long) o->via.u64);
            break;
        case MSGPACK_OBJECT_NEGATIVE_INTEGER:
            printf("%lld", (long long) o->via.i64);
            break;
        case MSGPACK_OBJECT_FLOAT32:
        case MSGPACK_OBJECT_FLOAT64:
            put_double(o->via.f64);
            break;
        case MSGPACK_OBJECT_STR:
            put_string(o->via.str.ptr, o->via.str.size);
            break;
        case MSGPACK_OBJECT_BIN:
            put_string(o->via.bin.ptr, o->via.bin.size);
            break;
        case MSGPACK_OBJECT_ARRAY:
            putchar('[');
            for (i = 0; i < o->via.array.size; i++) {
                if (i > 0) {
                    putchar(',');
                }
                put_value(&(o->via.array.ptr[i]));
            }
            putchar(']');
            break;
        case MSGPACK_OBJECT_MAP:
            putchar('{');
            for (i = 0; i < o->via.map.size; i++) {
                if (i > 0) {
                    putchar(',');
                }
                put_key(&(o->via.map.ptr[i].key));
                putchar(':');
                put_value(&(o->via.map.ptr[i].val));
            }
            putchar('}');
            break;
        default:
            /* ext: no JSON form */
            printf("null");
            break;
    }
}

static void put_meta(recon_meta* meta) {
    size_t n, i, length;
    const char* key;
    msgpack_object value;
    TRY("metadata", recon_meta_n_keys(meta, &n));
    putchar('{');
    for (i = 0; i < n; i++) {
        TRY("metadata", recon_meta_entry(meta, i, &key, &length, &value));
        if (i > 0) {
            putchar(',');
        }
        if (key != NULL) {
            put_string(key, length);
        } else {
            printf("\"\"");
        }
        putchar(':');
        put_value(&value);
    }
    putchar('}');
}

static void put_values(const msgpack_object* values, size_t n) {
    size_t i;
    putchar('[');
    for (i = 0; i < n; i++) {
        if (i > 0) {
            putchar(',');
        }
        put_value(&(values[i]));
    }
    putchar(']');
}

/* A variable: its metadata and its values, read with the given reader */
typedef recon_status (*column_reader)(void* table, const char* variable, msgpack_object* values, size_t capacity, size_t* n);

static void put_variable(void* table, const char* name, recon_meta* meta, column_reader read) {
    msgpack_object* values = NULL;
    size_t n = 0;
    recon_status status = read(table, name, NULL, 0, &n);
    if (status == RECON_BUFFER_TOO_SMALL) {
        values = (msgpack_object*) malloc(n * sizeof (msgpack_object));
        if (values == NULL) {
            fail(name, RECON_OUT_OF_MEMORY);
        }
        status = read(table, name, values, n, &n);
    }
    if (status != RECON_OK) {
        fail(name, status);
    }
    put_cstring(name);
    printf(":{\"metadata\":");
    put_meta(meta);
    printf(",\"values\":");
    put_values(values, n);
    putchar('}');
    free(values);
}

static recon_status wall_read(void* table, const char* variable, msgpack_object* values, size_t capacity, size_t* n) {
    return recon_wall_table_read_value((recon_wall_table*) table, variable, values, capacity, n);
}

static recon_status meld_read(void* table, const char* variable, msgpack_object* values, size_t capacity, size_t* n) {
    return recon_meld_table_read_value((recon_meld_table*) table, variable, values, capacity, n);
}

/* WALL */

static void dump_wall(recon_wall* wall) {
    size_t ntables, nobjects, nsignals, naliases, nfields, t, v, f;
    recon_wall_table* table;
    recon_wall_object* object;
    recon_meta* meta;
    const char *name, *signal, *transform;
    msgpack_object value;
    bool truncated, corrupt;
    TRY("tables", recon_wall_n_tables(wall, &ntables));
    TRY("objects", recon_wall_n_objects(wall, &nobjects));
    TRY("reading", recon_wall_is_truncated(wall, &truncated, &corrupt));
    if (truncated) {
        fprintf(stderr, "%s: %s: warning: the file ends in an incomplete entry%s\n", program, path,
                corrupt ? " (an entry could not be decoded)" : "");
    }
    printf("{\"format\":\"wall\",\"metadata\":");
    TRY("metadata", recon_wall_meta(wall, &meta));
    put_meta(meta);
    printf(",\"tables\":{");
    for (t = 0; t < ntables; t++) {
        TRY("table", recon_wall_get_table(wall, t, &table));
        TRY("table", recon_wall_table_name(table, &name));
        TRY("table", recon_wall_table_n_signals(table, &nsignals));
        TRY("table", recon_wall_table_n_aliases(table, &naliases));
        printf(t > 0 ? "," : "");
        put_cstring(name);
        printf(":{\"metadata\":");
        TRY("metadata", recon_wall_table_meta(table, &meta));
        put_meta(meta);
        printf(",\"variables\":{");
        for (v = 0; v < nsignals + naliases; v++) {
            if (v < nsignals) {
                TRY("signal", recon_wall_table_signal_name(table, v, &name));
            } else {
                TRY("alias", recon_wall_table_alias(table, v - nsignals, &name, &signal, &transform));
            }
            TRY("metadata", recon_wall_table_variable_meta(table, name, &meta));
            printf(v > 0 ? "," : "");
            put_variable(table, name, meta, wall_read);
        }
        printf("}}");
    }
    printf("},\"objects\":{");
    for (t = 0; t < nobjects; t++) {
        TRY("object", recon_wall_get_object(wall, t, &object));
        TRY("object", recon_wall_object_name(object, &name));
        TRY("object", recon_wall_object_meta(object, &meta));
        TRY("object", recon_wall_object_n_fields(object, &nfields));
        printf(t > 0 ? "," : "");
        put_cstring(name);
        printf(":{\"metadata\":");
        put_meta(meta);
        printf(",\"fields\":{");
        for (f = 0; f < nfields; f++) {
            TRY("field", recon_wall_object_field(object, f, &name, &value));
            printf(f > 0 ? "," : "");
            put_cstring(name);
            putchar(':');
            put_value(&value);
        }
        printf("}}");
    }
    printf("}}\n");
}

/* MELD */

static void dump_meld(recon_meld* meld) {
    size_t ntables, nobjects, nvariables, nfields, t, v, f, length;
    recon_meld_table* table;
    recon_meld_object* object;
    recon_meta* meta;
    const char *name, *transform;
    msgpack_object value;
    TRY("tables", recon_meld_n_tables(meld, &ntables));
    TRY("objects", recon_meld_n_objects(meld, &nobjects));
    printf("{\"format\":\"meld\",\"metadata\":");
    TRY("metadata", recon_meld_meta(meld, &meta));
    put_meta(meta);
    printf(",\"tables\":{");
    for (t = 0; t < ntables; t++) {
        TRY("table", recon_meld_get_table(meld, t, &table));
        TRY("table", recon_meld_table_name(table, &name));
        TRY("table", recon_meld_table_n_variables(table, &nvariables));
        printf(t > 0 ? "," : "");
        put_cstring(name);
        printf(":{\"metadata\":");
        TRY("metadata", recon_meld_table_meta(table, &meta));
        put_meta(meta);
        printf(",\"variables\":{");
        for (v = 0; v < nvariables; v++) {
            TRY("variable", recon_meld_table_variable(table, v, &name, &transform));
            TRY("metadata", recon_meld_table_variable_meta(table, name, &meta));
            printf(v > 0 ? "," : "");
            put_variable(table, name, meta, meld_read);
        }
        printf("}}");
    }
    printf("},\"objects\":{");
    for (t = 0; t < nobjects; t++) {
        TRY("object", recon_meld_get_object(meld, t, &object));
        TRY("object", recon_meld_object_name(object, &name));
        TRY("object", recon_meld_object_meta(object, &meta));
        TRY(name, recon_meld_object_n_fields(object, &nfields));
        printf(t > 0 ? "," : "");
        put_cstring(name);
        printf(":{\"metadata\":");
        put_meta(meta);
        printf(",\"fields\":{");
        for (f = 0; f < nfields; f++) {
            TRY("field", recon_meld_object_field(object, f, &name, &length, &value));
            printf(f > 0 ? "," : "");
            if (name != NULL) {
                put_string(name, length);
            } else {
                printf("\"\"");
            }
            putchar(':');
            put_value(&value);
        }
        printf("}}");
    }
    printf("}}\n");
}

int main(int argc, char** argv) {
    recon_meld* meld;
    recon_wall* wall;
    recon_status status;
    if (argc != 2) {
        fprintf(stderr, "usage: %s FILE\n\nPrints a recon wall or meld file as canonical JSON.\n", program);
        return 2;
    }
    path = argv[1];
    status = recon_meld_open(path, &meld);
    if (status == RECON_OK) {
        dump_meld(meld);
        TRY("closing", recon_meld_close(meld));
        return 0;
    }
    if (status != RECON_WRONG_FILE_TYPE) {
        fail("opening", status);
    }
    TRY("opening", recon_wall_open(path, &wall));
    dump_wall(wall);
    TRY("closing", recon_wall_close(wall));
    return 0;
}
