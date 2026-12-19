/*
 * The meld reader on melds built here in memory: what the recon-spec fixtures do not cover.
 * Aliases sharing a block, missing data (CLARIFICATIONS 6.4), blocks outside the file (1.3),
 * columns of different lengths (5.3.4), blocks of the wrong type, invalid transforms (8.3),
 * buffers too small, read-only metadata, and opening failures. Codecs and filters (7.5-7.7):
 * comp values crecon does not know, gzip blocks (built here as stored deflate blocks, so the
 * test needs no zlib) damaged in every way, the shuffle filter on float 64 and float 32 columns
 * of 0, 1, 20 and 70000 values, malformed shuffled blocks, unknown filters, and filters without
 * a string comp. With the fixtures directory as argument, also compressed melds with and
 * without bzip2 (7.4).
 *
 * Copyright (c) 2026 CAE Tech Limited
 * SPDX-License-Identifier: MIT
 */
#include "test.h"
#include <math.h>

/* A meld in memory */
typedef struct {
    unsigned char* data;
    size_t size;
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

static int memory_close(void* context) {
    ((memory*) context)->closed++;
    return 0;
}

static recon_io memory_io(memory* m) {
    recon_io io;
    io.context = m;
    io.read_at = memory_read;
    io.write_at = NULL;
    io.close = memory_close;
    return io;
}

/* BUILDING */

#define MAX_BLOCKS 8

typedef struct {
    msgpack_sbuffer blocks[MAX_BLOCKS];
    msgpack_packer pk[MAX_BLOCKS];
    int n;
    uint64_t offset[MAX_BLOCKS];
} blocks;

static void blocks_init(blocks* b, int n) {
    int i;
    b->n = n;
    for (i = 0; i < n; i++) {
        msgpack_sbuffer_init(&(b->blocks[i]));
        msgpack_packer_init(&(b->pk[i]), &(b->blocks[i]), msgpack_sbuffer_write);
    }
}

static void blocks_destroy(blocks* b) {
    int i;
    for (i = 0; i < b->n; i++) {
        msgpack_sbuffer_destroy(&(b->blocks[i]));
    }
}

static void str(msgpack_packer* pk, const char* s) {
    msgpack_pack_str(pk, strlen(s));
    msgpack_pack_str_body(pk, s, strlen(s));
}

/* "i" and "l" of block i (two map entries) */
static void ref(msgpack_packer* pk, const blocks* b, int i) {
    str(pk, "i");
    msgpack_pack_uint64(pk, b->offset[i]);
    str(pk, "l");
    msgpack_pack_uint64(pk, b->blocks[i].size);
}

typedef void (*header_fn)(msgpack_packer* pk, const blocks* b);

/* The identifier, header and blocks, the header packed until its length settles */
static void build(memory* m, header_fn header, blocks* b) {
    msgpack_sbuffer h;
    msgpack_packer pk;
    size_t length = 0, at;
    int i, tries;
    msgpack_sbuffer_init(&h);
    for (tries = 0; tries < 10; tries++) {
        at = 18 + length;
        for (i = 0; i < b->n; i++) {
            b->offset[i] = at;
            at += b->blocks[i].size;
        }
        msgpack_sbuffer_clear(&h);
        msgpack_packer_init(&pk, &h, msgpack_sbuffer_write);
        header(&pk, b);
        if (h.size == length) {
            break;
        }
        length = h.size;
    }
    m->size = at;
    m->data = (unsigned char*) malloc(at);
    m->closed = 0;
    memcpy(m->data, "recon:meld:v01", 14);
    m->data[14] = (unsigned char) (length >> 24);
    m->data[15] = (unsigned char) (length >> 16);
    m->data[16] = (unsigned char) (length >> 8);
    m->data[17] = (unsigned char) length;
    memcpy(m->data + 18, h.data, length);
    for (i = 0; i < b->n; i++) {
        memcpy(m->data + b->offset[i], b->blocks[i].data, b->blocks[i].size);
    }
    msgpack_sbuffer_destroy(&h);
}

static recon_meld* open_memory(memory* m) {
    recon_meld* meld = NULL;
    recon_io io = memory_io(m);
    CHECK_OK(recon_meld_open_io(&io, &meld));
    return meld;
}

static void close_memory(recon_meld* meld, memory* m) {
    CHECK_OK(recon_meld_close(meld));
    CHECK(m->closed == 1, "io closed %d times", m->closed);
    free(m->data);
}

/* A variable's toff entry: a block, or -1 for "????" (a placeholder: missing data) */
static void var(msgpack_packer* pk, const blocks* b, const char* name, int block, const char* transform) {
    str(pk, name);
    msgpack_pack_map(pk, transform != NULL ? 3 : 2);
    if (block >= 0) {
        ref(pk, b, block);
    } else {
        str(pk, "i");
        str(pk, "????");
        str(pk, "l");
        str(pk, "????");
    }
    if (transform != NULL) {
        str(pk, "t");
        str(pk, transform);
    }
}

/* ALIASES, OBJECTS, METADATA */

/* T: x [1,2,3]; neg = inv x; lin = aff(2,1) x; flags [true,false,true] (tmeta, vmeta of x);
 * object o {"a": 1, "b": "s"}; fmeta {"k": "v"} */
static void basic_header(msgpack_packer* pk, const blocks* b) {
    msgpack_pack_map(pk, 4);
    str(pk, "fmeta");
    msgpack_pack_map(pk, 1);
    str(pk, "k");
    str(pk, "v");
    str(pk, "tabs");
    msgpack_pack_map(pk, 1);
    str(pk, "T");
    msgpack_pack_map(pk, 4);
    str(pk, "tmeta");
    msgpack_pack_map(pk, 1);
    str(pk, "units");
    str(pk, "SI");
    str(pk, "vars");
    msgpack_pack_array(pk, 4);
    str(pk, "x");
    str(pk, "neg");
    str(pk, "lin");
    str(pk, "flags");
    str(pk, "toff");
    msgpack_pack_map(pk, 4);
    var(pk, b, "x", 0, NULL);
    var(pk, b, "neg", 0, "inv");
    var(pk, b, "lin", 0, "aff(2, 1)");
    var(pk, b, "flags", 1, "");
    str(pk, "vmeta");
    msgpack_pack_map(pk, 1);
    str(pk, "x");
    msgpack_pack_map(pk, 1);
    str(pk, "units");
    str(pk, "m");
    str(pk, "objs");
    msgpack_pack_map(pk, 1);
    str(pk, "o");
    msgpack_pack_map(pk, 3);
    ref(pk, b, 2);
    str(pk, "ometa");
    msgpack_pack_map(pk, 0);
    str(pk, "comp");
    msgpack_pack_false(pk);
}

static void basic(void) {
    blocks b;
    memory m;
    recon_meld* meld;
    recon_meld_table* table;
    recon_meld_object* object;
    recon_meta* meta;
    const char *name, *transform;
    size_t n, length;
    double d[3];
    int64_t i64[3];
    bool flags[3], compressed = true;
    msgpack_object value, values[3];
    recon_column_type type;

    blocks_init(&b, 3);
    msgpack_pack_array(&(b.pk[0]), 3);
    msgpack_pack_double(&(b.pk[0]), 1.0);
    msgpack_pack_double(&(b.pk[0]), 2.0);
    msgpack_pack_double(&(b.pk[0]), 3.0);
    msgpack_pack_array(&(b.pk[1]), 3);
    msgpack_pack_true(&(b.pk[1]));
    msgpack_pack_false(&(b.pk[1]));
    msgpack_pack_true(&(b.pk[1]));
    msgpack_pack_map(&(b.pk[2]), 2);
    str(&(b.pk[2]), "a");
    msgpack_pack_int(&(b.pk[2]), 1);
    str(&(b.pk[2]), "b");
    str(&(b.pk[2]), "s");
    build(&m, basic_header, &b);
    blocks_destroy(&b);

    meld = open_memory(&m);
    if (meld == NULL) {
        return;
    }
    CHECK_OK(recon_meld_is_compressed(meld, &compressed));
    CHECK(!compressed, "comp false read as compressed");
    CHECK_OK(recon_meld_meta(meld, &meta));
    CHECK(meta_string_is(meta, "k", "v"), "fmeta");
    /* Read only */
    CHECK_STATUS(recon_meta_set_string(meta, "x", "y"), RECON_WRONG_MODE);

    CHECK_OK(recon_meld_n_tables(meld, &n));
    CHECK(n == 1, "%zu tables", n);
    CHECK_STATUS(recon_meld_find_table(meld, "U", &table), RECON_NOT_FOUND);
    CHECK_STATUS(recon_meld_get_table(meld, 1, &table), RECON_NOT_FOUND);
    CHECK_OK(recon_meld_find_table(meld, "T", &table));
    CHECK_OK(recon_meld_table_name(table, &name));
    CHECK(strcmp(name, "T") == 0, "table name %s", name);
    CHECK_OK(recon_meld_table_meta(table, &meta));
    CHECK(meta_string_is(meta, "units", "SI"), "tmeta");
    CHECK_OK(recon_meld_table_variable_meta(table, "x", &meta));
    CHECK(meta_string_is(meta, "units", "m"), "vmeta of x");
    CHECK_OK(recon_meld_table_variable_meta(table, "neg", &meta));
    CHECK(meta_size(meta) == 0, "vmeta of neg has %zu keys", meta_size(meta));
    CHECK_STATUS(recon_meld_table_variable_meta(table, "nope", &meta), RECON_NOT_FOUND);

    /* The file's order, transforms as written ("" is none) */
    CHECK_OK(recon_meld_table_n_variables(table, &n));
    CHECK(n == 4, "%zu variables", n);
    CHECK_OK(recon_meld_table_variable(table, 0, &name, &transform));
    CHECK(strcmp(name, "x") == 0 && transform == NULL, "variable 0: %s", name);
    CHECK_OK(recon_meld_table_variable(table, 2, &name, &transform));
    CHECK(strcmp(name, "lin") == 0 && transform != NULL && strcmp(transform, "aff(2, 1)") == 0, "variable 2: %s", name);
    CHECK_OK(recon_meld_table_variable(table, 3, &name, &transform));
    CHECK(strcmp(name, "flags") == 0 && transform == NULL, "variable 3: %s %s", name, transform != NULL ? transform : "");
    CHECK_STATUS(recon_meld_table_variable(table, 4, &name, &transform), RECON_NOT_FOUND);

    CHECK_OK(recon_meld_table_n_rows(table, &n));
    CHECK(n == 3, "%zu rows", n);
    CHECK_OK(recon_meld_table_read_double(table, "x", d, 3, &n));
    CHECK(n == 3 && d[0] == 1.0 && d[1] == 2.0 && d[2] == 3.0, "x");
    /* Aliases share the block: transformed, the signal not */
    CHECK_OK(recon_meld_table_read_double(table, "neg", d, 3, &n));
    CHECK(n == 3 && d[0] == -1.0 && d[2] == -3.0, "neg %g %g", d[0], d[2]);
    CHECK_OK(recon_meld_table_read_double(table, "lin", d, 3, &n));
    CHECK(n == 3 && d[0] == 3.0 && d[1] == 5.0 && d[2] == 7.0, "lin %g %g %g", d[0], d[1], d[2]);
    CHECK_OK(recon_meld_table_read_double(table, "x", d, 3, &n));
    CHECK(d[0] == 1.0, "x changed by reading an alias: %g", d[0]);
    CHECK_OK(recon_meld_table_read_int64(table, "lin", i64, 3, &n));
    CHECK(i64[1] == 5, "lin as int64 %lld", (long long) i64[1]);
    CHECK_OK(recon_meld_table_read_bool(table, "flags", flags, 3, &n));
    CHECK(flags[0] && !flags[1] && flags[2], "flags");
    CHECK_OK(recon_meld_table_read_value(table, "neg", values, 3, &n));
    CHECK(values[1].type == MSGPACK_OBJECT_FLOAT64 && values[1].via.f64 == -2.0, "neg as values");
    CHECK_OK(recon_meld_table_column_type(table, "flags", &type));
    CHECK(type == RECON_COLUMN_BOOL, "flags type %d", (int) type);
    CHECK_OK(recon_meld_table_column_type(table, "lin", &type));
    CHECK(type == RECON_COLUMN_DOUBLE, "lin type %d", (int) type);

    /* Too small: nothing read, the size needed given */
    n = 0;
    CHECK_STATUS(recon_meld_table_read_double(table, "x", d, 2, &n), RECON_BUFFER_TOO_SMALL);
    CHECK(n == 3, "size needed %zu", n);
    CHECK_STATUS(recon_meld_table_read_double(table, "x", NULL, 0, &n), RECON_BUFFER_TOO_SMALL);
    CHECK_STATUS(recon_meld_table_read_double(table, "x", NULL, 3, &n), RECON_INVALID_ARGUMENT);
    CHECK_STATUS(recon_meld_table_read_double(table, "nope", d, 3, &n), RECON_NOT_FOUND);

    CHECK_OK(recon_meld_n_objects(meld, &n));
    CHECK(n == 1, "%zu objects", n);
    CHECK_OK(recon_meld_find_object(meld, "o", &object));
    CHECK_OK(recon_meld_object_name(object, &name));
    CHECK(strcmp(name, "o") == 0, "object name");
    CHECK_OK(recon_meld_object_meta(object, &meta));
    CHECK(meta_size(meta) == 0, "ometa");
    CHECK_OK(recon_meld_object_n_fields(object, &n));
    CHECK(n == 2, "%zu fields", n);
    CHECK_OK(recon_meld_object_field(object, 1, &name, &length, &value));
    CHECK(length == 1 && name[0] == 'b' && str_is(&value, "s"), "field 1");
    CHECK_OK(recon_meld_object_find_field(object, "a", &value));
    CHECK(value.type == MSGPACK_OBJECT_POSITIVE_INTEGER && value.via.u64 == 1, "field a");
    CHECK_STATUS(recon_meld_object_find_field(object, "c", &value), RECON_NOT_FOUND);
    CHECK_STATUS(recon_meld_object_field(object, 2, &name, &length, &value), RECON_NOT_FOUND);
    close_memory(meld, &m);
}

/* DAMAGE */

static int damage;
enum { MISSING, OUTSIDE, OVER_HEADER, SHORT_COLUMN, NOT_ARRAY, BAD_TRANSFORM, OBJECT_NOT_MAP, OBJECT_MISSING };

/* T: a [1,2] (block 0), and b, whose block or toff entry is damaged as `damage` says; object o
 * (block 2, a map unless NOT_MAP) */
static void damaged_header(msgpack_packer* pk, const blocks* b) {
    msgpack_pack_map(pk, 2);
    str(pk, "tabs");
    msgpack_pack_map(pk, 1);
    str(pk, "T");
    msgpack_pack_map(pk, 2);
    str(pk, "vars");
    msgpack_pack_array(pk, 2);
    str(pk, "a");
    str(pk, "b");
    str(pk, "toff");
    msgpack_pack_map(pk, 2);
    var(pk, b, "a", 0, NULL);
    switch (damage) {
        case MISSING:
            var(pk, b, "b", -1, NULL);
            break;
        case OUTSIDE:
        case OVER_HEADER:
            str(pk, "b");
            msgpack_pack_map(pk, 2);
            str(pk, "i");
            msgpack_pack_uint64(pk, damage == OUTSIDE ? b->offset[1] + 1 : 10);
            str(pk, "l");
            msgpack_pack_uint64(pk, b->blocks[1].size);
            break;
        case BAD_TRANSFORM:
            var(pk, b, "b", 1, "aff(2)");
            break;
        default:
            var(pk, b, "b", 1, NULL);
            break;
    }
    str(pk, "objs");
    msgpack_pack_map(pk, 1);
    str(pk, "o");
    if (damage == OBJECT_MISSING) {
        msgpack_pack_map(pk, 0);
    } else {
        msgpack_pack_map(pk, 2);
        ref(pk, b, 2);
    }
}

static void damaged(int which, recon_status b_status, recon_status object_status) {
    blocks b;
    memory m;
    recon_meld* meld;
    recon_meld_table* table;
    recon_meld_object* object;
    size_t n;
    double d[2];
    damage = which;
    blocks_init(&b, 3);
    msgpack_pack_array(&(b.pk[0]), 2);
    msgpack_pack_double(&(b.pk[0]), 1.0);
    msgpack_pack_double(&(b.pk[0]), 2.0);
    if (which == NOT_ARRAY) {
        msgpack_pack_double(&(b.pk[1]), 1.0);
    } else {
        msgpack_pack_array(&(b.pk[1]), which == SHORT_COLUMN ? 1 : 2);
        msgpack_pack_int(&(b.pk[1]), 3);
        if (which != SHORT_COLUMN) {
            msgpack_pack_int(&(b.pk[1]), 4);
        }
    }
    if (which == OBJECT_NOT_MAP) {
        msgpack_pack_array(&(b.pk[2]), 0);
    } else {
        msgpack_pack_map(&(b.pk[2]), 0);
    }
    build(&m, damaged_header, &b);
    blocks_destroy(&b);
    meld = open_memory(&m);
    if (meld == NULL) {
        return;
    }
    CHECK_OK(recon_meld_find_table(meld, "T", &table));
    /* b's damage is b's alone */
    CHECK_OK(recon_meld_table_read_double(table, "a", d, 2, &n));
    CHECK(n == 2 && d[1] == 2.0, "damage %d: a", which);
    CHECK_STATUS(recon_meld_table_read_double(table, "b", d, 2, &n), b_status);
    CHECK_OK(recon_meld_table_n_rows(table, &n));
    CHECK(n == 2, "damage %d: %zu rows", which, n);
    CHECK_OK(recon_meld_find_object(meld, "o", &object));
    CHECK_STATUS(recon_meld_object_n_fields(object, &n), object_status);
    close_memory(meld, &m);
}

/* OPENING */

static void not_melds(void) {
    memory m;
    recon_io io;
    recon_meld* meld = (recon_meld*) &m;
    unsigned char wall[18] = {'r', 'e', 'c', 'o', 'n', ':', 'w', 'a', 'l', 'l', ':', 'v', '0', '1', 0, 0, 0, 1};
    unsigned char cut[20] = {'r', 'e', 'c', 'o', 'n', ':', 'm', 'e', 'l', 'd', ':', 'v', '0', '1', 0, 0, 0, 9, 0x80, 0};
    unsigned char notmap[19] = {'r', 'e', 'c', 'o', 'n', ':', 'm', 'e', 'l', 'd', ':', 'v', '0', '1', 0, 0, 0, 1, 0x90};

    /* A wall: the wrong type, the io closed, the handle NULL */
    m.data = wall;
    m.size = sizeof wall;
    m.closed = 0;
    io = memory_io(&m);
    CHECK_STATUS(recon_meld_open_io(&io, &meld), RECON_WRONG_FILE_TYPE);
    CHECK(meld == NULL && m.closed == 1, "failed open: handle %p, io closed %d times", (void*) meld, m.closed);
    /* A header longer than the file */
    m.data = cut;
    m.size = sizeof cut;
    m.closed = 0;
    CHECK_STATUS(recon_meld_open_io(&io, &meld), RECON_READ_ERROR);
    CHECK(m.closed == 1, "io closed %d times", m.closed);
    /* A header that is not a map */
    m.data = notmap;
    m.size = sizeof notmap;
    CHECK_STATUS(recon_meld_open_io(&io, &meld), RECON_DESERIALIZATION_ERROR);
    CHECK_STATUS(recon_meld_open("no such file.mld", &meld), RECON_READ_ERROR);
    CHECK_STATUS(recon_meld_open_io(NULL, &meld), RECON_INVALID_ARGUMENT);
    CHECK_OK(recon_meld_close(NULL));
}

/* COMPRESSION */

/* The compressed fixture with a byte near its end changed: the block holding it is refused
 * (bzip2's CRC), the others still read */
static void damaged_compressed(const char* path) {
    const char* names[] = {"time", "x", "x_plus", "minus_x"};
    memory m;
    recon_meld* meld;
    recon_meld_table* table;
    recon_meld_object* object;
    recon_status s;
    FILE* f = fopen(path, "rb");
    size_t n;
    double d[10];
    int i, refused = 0;
    if (f == NULL) {
        CHECK(0, "cannot open %s", path);
        return;
    }
    m.data = (unsigned char*) malloc(1 << 16);
    m.size = fread(m.data, 1, 1 << 16, f);
    m.closed = 0;
    fclose(f);
    m.data[m.size - 20] ^= 0xFF;
    meld = open_memory(&m);
    if (meld != NULL) {
        CHECK_OK(recon_meld_find_table(meld, "T", &table));
        for (i = 0; i < 4; i++) {
            s = recon_meld_table_read_double(table, names[i], d, 10, &n);
            CHECK(s == RECON_OK || s == RECON_DESERIALIZATION_ERROR, "%s: %s", names[i], recon_status_string(s));
            refused += s == RECON_DESERIALIZATION_ERROR;
        }
        CHECK_OK(recon_meld_find_object(meld, "o", &object));
        s = recon_meld_object_n_fields(object, &n);
        CHECK(s == RECON_OK || s == RECON_DESERIALIZATION_ERROR, "o: %s", recon_status_string(s));
        refused += s == RECON_DESERIALIZATION_ERROR;
        CHECK(refused > 0, "a damaged compressed block was read");
        CHECK_OK(recon_meld_close(meld));
    }
    free(m.data);
}

static void compressed(const char* dir) {
    char path[1024];
    recon_meld* meld;
    recon_meld_table* table;
    recon_meld_object* object;
    recon_meta* meta;
    bool comp = false;
    size_t n;
    double d[10];
    snprintf(path, sizeof path, "%s/meld-compressed/compressed.mld", dir);
    CHECK_OK(recon_meld_open(path, &meld));
    if (meld == NULL) {
        return;
    }
    CHECK_OK(recon_meld_is_compressed(meld, &comp));
    CHECK(comp, "compressed fixture not compressed");
    /* The header is readable either way (7.4) */
    CHECK_OK(recon_meld_find_table(meld, "T", &table));
    CHECK_OK(recon_meld_table_variable_meta(table, "x", &meta));
    CHECK_OK(recon_meld_find_object(meld, "o", &object));
    if (recon_supports_compression()) {
        CHECK_OK(recon_meld_table_read_double(table, "x_plus", d, 10, &n));
        CHECK(n == 10 && d[9] == 81.5, "x_plus %zu %g", n, d[9]);
        CHECK_OK(recon_meld_object_n_fields(object, &n));
        CHECK(n == 1, "%zu fields", n);
    } else {
        printf("crecon has no bzip2: checking compressed data is refused\n");
        CHECK_STATUS(recon_meld_table_read_double(table, "x", d, 10, &n), RECON_UNSUPPORTED);
        CHECK_STATUS(recon_meld_table_n_rows(table, &n), RECON_UNSUPPORTED);
        CHECK_STATUS(recon_meld_object_n_fields(object, &n), RECON_UNSUPPORTED);
    }
    CHECK_OK(recon_meld_close(meld));
    if (recon_supports_compression()) {
        damaged_compressed(path);
    }
}

/* CODECS AND FILTERS (7.5-7.7) */

static uint32_t crc32_of(const unsigned char* p, size_t n) {
    uint32_t c = 0xFFFFFFFFu;
    size_t i;
    int k;
    for (i = 0; i < n; i++) {
        c ^= p[i];
        for (k = 0; k < 8; k++) {
            c = (c >> 1) ^ (0xEDB88320u & (0u - (c & 1u)));
        }
    }
    return c ^ 0xFFFFFFFFu;
}

static void put_le32(msgpack_sbuffer* sb, uint32_t v) {
    unsigned char b[4];
    b[0] = (unsigned char) v;
    b[1] = (unsigned char) (v >> 8);
    b[2] = (unsigned char) (v >> 16);
    b[3] = (unsigned char) (v >> 24);
    msgpack_sbuffer_write(sb, (const char*) b, 4);
}

/* Replaces block i with a gzip member of it: stored deflate blocks of at most 65535 bytes */
static void gzip_block(blocks* b, int i) {
    static const unsigned char head[10] = {0x1f, 0x8b, 8, 0, 0, 0, 0, 0, 0, 255};
    msgpack_sbuffer out;
    const unsigned char* data = (const unsigned char*) b->blocks[i].data;
    size_t size = b->blocks[i].size, at = 0, n;
    unsigned char h[5];
    msgpack_sbuffer_init(&out);
    msgpack_sbuffer_write(&out, (const char*) head, 10);
    do {
        n = size - at < 65535 ? size - at : 65535;
        h[0] = at + n == size ? 1 : 0;
        h[1] = (unsigned char) n;
        h[2] = (unsigned char) (n >> 8);
        h[3] = (unsigned char) ~n;
        h[4] = (unsigned char) (~n >> 8);
        msgpack_sbuffer_write(&out, (const char*) h, 5);
        if (n > 0) {
            msgpack_sbuffer_write(&out, (const char*) data + at, n);
        }
        at += n;
    } while (at < size);
    put_le32(&out, crc32_of(data, size));
    put_le32(&out, (uint32_t) size);
    msgpack_sbuffer_destroy(&(b->blocks[i]));
    b->blocks[i] = out;
}

/* Block i's column in byte planes (7.7): after its array header, n records of one width */
static void shuffle_block(blocks* b, int i, size_t n, size_t record) {
    unsigned char* p = (unsigned char*) b->blocks[i].data;
    size_t head = b->blocks[i].size - n * record, k, r;
    unsigned char* copy = (unsigned char*) malloc(n * record + 1);
    memcpy(copy, p + head, n * record);
    for (k = 0; k < n; k++) {
        for (r = 0; r < record; r++) {
            p[head + r * n + k] = copy[k * record + r];
        }
    }
    free(copy);
}

/* What the header holds: comp packed by comp_fn; variables x (block 0, filter fx, plus an alias
 * negx of it), y (block 1, filter fy), z (block 0, no filter); object o (block 2) */
static void (*comp_fn)(msgpack_packer* pk);
static const char* fx;
static int fy_kind; /* 0: none, 1: "shuffle", 2: a number, 3: nil */

static void filtered_var(msgpack_packer* pk, const blocks* b, const char* name, int block, const char* transform, int kind,
        const char* filter) {
    str(pk, name);
    msgpack_pack_map(pk, 2 + (transform != NULL) + (kind != 0));
    ref(pk, b, block);
    if (transform != NULL) {
        str(pk, "t");
        str(pk, transform);
    }
    if (kind == 1) {
        str(pk, "f");
        str(pk, filter);
    } else if (kind == 2) {
        str(pk, "f");
        msgpack_pack_int(pk, 7);
    } else if (kind == 3) {
        str(pk, "f");
        msgpack_pack_nil(pk);
    }
}

static void codec_header(msgpack_packer* pk, const blocks* b) {
    msgpack_pack_map(pk, 3);
    str(pk, "tabs");
    msgpack_pack_map(pk, 1);
    str(pk, "T");
    msgpack_pack_map(pk, 2);
    str(pk, "vars");
    msgpack_pack_array(pk, 4);
    str(pk, "x");
    str(pk, "negx");
    str(pk, "y");
    str(pk, "z");
    str(pk, "toff");
    msgpack_pack_map(pk, 4);
    filtered_var(pk, b, "x", 0, NULL, fx != NULL, fx);
    filtered_var(pk, b, "negx", 0, "inv", fx != NULL, fx);
    filtered_var(pk, b, "y", 1, NULL, fy_kind, "shuffle");
    filtered_var(pk, b, "z", 0, NULL, 0, NULL);
    str(pk, "objs");
    msgpack_pack_map(pk, 1);
    str(pk, "o");
    msgpack_pack_map(pk, 2);
    ref(pk, b, 2);
    str(pk, "comp");
    comp_fn(pk);
}

static void comp_gzip(msgpack_packer* pk) { str(pk, "gzip"); }
static void comp_lzma(msgpack_packer* pk) { str(pk, "lzma"); }
static void comp_upper(msgpack_packer* pk) { str(pk, "GZIP"); }
static void comp_empty(msgpack_packer* pk) { str(pk, ""); }
static void comp_number(msgpack_packer* pk) { msgpack_pack_int(pk, 1); }
static void comp_map(msgpack_packer* pk) { msgpack_pack_map(pk, 0); }
static void comp_false(msgpack_packer* pk) { msgpack_pack_false(pk); }
static void comp_true(msgpack_packer* pk) { msgpack_pack_true(pk); }
static void comp_nil(msgpack_packer* pk) { msgpack_pack_nil(pk); }

/* Blocks: x a column of n float 64 (i + 0.5) or float 32 values, y n float 64 (i + 1.5), o {} */
static void codec_blocks(blocks* b, size_t n, bool single) {
    size_t i;
    blocks_init(b, 3);
    msgpack_pack_array(&(b->pk[0]), (uint32_t) n);
    for (i = 0; i < n; i++) {
        if (single) {
            msgpack_pack_float(&(b->pk[0]), (float) i + 0.5f);
        } else {
            msgpack_pack_double(&(b->pk[0]), (double) i + 0.5);
        }
    }
    msgpack_pack_array(&(b->pk[1]), (uint32_t) n);
    for (i = 0; i < n; i++) {
        msgpack_pack_double(&(b->pk[1]), (double) i + 1.5);
    }
    msgpack_pack_map(&(b->pk[2]), 0);
}

static void gzip_all(blocks* b) {
    int i;
    for (i = 0; i < b->n; i++) {
        gzip_block(b, i);
    }
}

/* A meld of the codec blocks: comp, x's filter, y's filter, how the blocks were stored */
static recon_meld* codec_meld(memory* m, blocks* b, void (*comp)(msgpack_packer*), const char* x_filter, int y_filter) {
    comp_fn = comp;
    fx = x_filter;
    fy_kind = y_filter;
    build(m, codec_header, b);
    blocks_destroy(b);
    return open_memory(m);
}

/* Every comp crecon does not know: header read, data refused, never read as uncompressed */
static void unknown_codecs(void) {
    void (*comps[])(msgpack_packer*) = {comp_lzma, comp_upper, comp_empty, comp_number, comp_map};
    size_t i, n;
    blocks b;
    memory m;
    recon_meld* meld;
    recon_meld_table* table;
    recon_meld_object* object;
    recon_codec codec = RECON_CODEC_NONE;
    bool compressed = false;
    const char* name;
    double d[4];
    for (i = 0; i < sizeof comps / sizeof comps[0]; i++) {
        codec_blocks(&b, 3, false);
        meld = codec_meld(&m, &b, comps[i], NULL, 0);
        if (meld == NULL) {
            free(m.data);
            continue;
        }
        CHECK_OK(recon_meld_codec(meld, &codec));
        CHECK(codec == RECON_CODEC_UNKNOWN, "comp %zu: codec %d", i, (int) codec);
        CHECK_OK(recon_meld_is_compressed(meld, &compressed));
        CHECK(compressed, "comp %zu: not compressed", i);
        CHECK_OK(recon_meld_find_table(meld, "T", &table));
        CHECK_OK(recon_meld_table_variable(table, 1, &name, NULL));
        CHECK(strcmp(name, "negx") == 0, "comp %zu: %s", i, name);
        CHECK_STATUS(recon_meld_table_read_double(table, "x", d, 4, &n), RECON_UNSUPPORTED);
        CHECK_STATUS(recon_meld_table_read_double(table, "z", d, 4, &n), RECON_UNSUPPORTED);
        CHECK_STATUS(recon_meld_table_n_rows(table, &n), RECON_UNSUPPORTED);
        CHECK_OK(recon_meld_find_object(meld, "o", &object));
        CHECK_STATUS(recon_meld_object_n_fields(object, &n), RECON_UNSUPPORTED);
        close_memory(meld, &m);
    }
    CHECK(!recon_supports_codec(RECON_CODEC_UNKNOWN) && recon_supports_codec(RECON_CODEC_GZIP)
            && recon_supports_codec(RECON_CODEC_NONE) && recon_supports_codec(RECON_CODEC_BZIP2) == recon_supports_compression(),
            "recon_supports_codec");
    /* false, nil: uncompressed */
    codec_blocks(&b, 3, false);
    meld = codec_meld(&m, &b, comp_nil, NULL, 0);
    if (meld != NULL) {
        CHECK_OK(recon_meld_codec(meld, &codec));
        CHECK(codec == RECON_CODEC_NONE, "nil: codec %d", (int) codec);
        CHECK_OK(recon_meld_find_table(meld, "T", &table));
        CHECK_OK(recon_meld_table_read_double(table, "z", d, 4, &n));
        CHECK(n == 3 && d[2] == 2.5, "nil: %zu %g", n, d[2]);
        close_memory(meld, &m);
    }
}

/* x shuffled (float 64 or 32, n values) and y not, gzip: values, the alias, and z (x's block
 * without the filter) not mistaken for x through the block cache */
static void shuffled(size_t n, bool single) {
    blocks b;
    memory m;
    recon_meld* meld;
    recon_meld_table* table;
    recon_codec codec = RECON_CODEC_NONE;
    double* d = (double*) malloc((n + 1) * sizeof (double));
    size_t got = 99, i;
    int wrong = 0;
    recon_status s;
    codec_blocks(&b, n, single);
    shuffle_block(&b, 0, n, single ? 5 : 9);
    gzip_all(&b);
    meld = codec_meld(&m, &b, comp_gzip, "shuffle", 0);
    if (meld != NULL) {
        CHECK_OK(recon_meld_codec(meld, &codec));
        CHECK(codec == RECON_CODEC_GZIP, "codec %d", (int) codec);
        CHECK_OK(recon_meld_find_table(meld, "T", &table));
        /* z first: x's block read without the filter, which must not be what x then gets */
        s = recon_meld_table_read_double(table, "z", d, n + 1, &got);
        (void) s;
        CHECK_OK(recon_meld_table_read_double(table, "x", d, n + 1, &got));
        for (i = 0; i < got; i++) {
            wrong += d[i] != (double) i + 0.5;
        }
        CHECK(got == n && wrong == 0, "shuffled %s x %zu: %zu values, %d wrong", single ? "float 32" : "float 64", n, got, wrong);
        CHECK_OK(recon_meld_table_read_double(table, "negx", d, n + 1, &got));
        CHECK(got == n && (n == 0 || d[n - 1] == -((double) (n - 1) + 0.5)), "negx %zu", got);
        close_memory(meld, &m);
    } else {
        free(m.data);
    }
    free(d);
}

/* A shuffled block that is not a column of floats of one width: refused */
static void bad_shuffle(int kind) {
    blocks b;
    memory m;
    recon_meld* meld;
    recon_meld_table* table;
    double d[8];
    size_t n;
    unsigned char bytes[32];
    size_t size = 0;
    blocks_init(&b, 3);
    switch (kind) {
        case 0: /* records of 9 bytes but the markers plane is not all CB */
            bytes[size++] = 0x92;
            memset(bytes + size, 0, 18);
            bytes[size] = 0xcb;
            bytes[size + 1] = 0xca;
            size += 18;
            break;
        case 1: /* not a multiple of the length */
            bytes[size++] = 0x92;
            bytes[size++] = 0xcb;
            bytes[size++] = 0xcb;
            memset(bytes + size, 0, 15);
            size += 15;
            break;
        case 2: /* records of 7 bytes */
            bytes[size++] = 0x92;
            bytes[size++] = 0xcb;
            bytes[size++] = 0xcb;
            memset(bytes + size, 0, 12);
            size += 12;
            break;
        case 3: /* no values, then a byte */
            bytes[size++] = 0x90;
            bytes[size++] = 0;
            break;
        case 4: /* not an array */
            bytes[size++] = 0xcb;
            memset(bytes + size, 0, 8);
            size += 8;
            break;
        case 5: /* array 32 with no length bytes */
            bytes[size++] = 0xdd;
            bytes[size++] = 0;
            break;
        default: /* integers of 5 bytes (uint 32) */
            bytes[size++] = 0x91;
            bytes[size++] = 0xce;
            memset(bytes + size, 1, 4);
            size += 4;
            break;
    }
    msgpack_sbuffer_write(&(b.blocks[0]), (const char*) bytes, size);
    msgpack_pack_array(&(b.pk[1]), 0);
    msgpack_pack_map(&(b.pk[2]), 0);
    gzip_all(&b);
    meld = codec_meld(&m, &b, comp_gzip, "shuffle", 0);
    if (meld != NULL) {
        CHECK_OK(recon_meld_find_table(meld, "T", &table));
        CHECK_STATUS(recon_meld_table_read_double(table, "x", d, 8, &n), RECON_DESERIALIZATION_ERROR);
        close_memory(meld, &m);
    } else {
        free(m.data);
    }
}

/* Filters crecon does not know make only that variable unreadable; nil is no filter; a filter
 * without a string comp is an error */
static void filters(void) {
    blocks b;
    memory m;
    recon_meld* meld;
    recon_meld_table* table;
    recon_meld_object* object;
    double d[4];
    size_t n;
    int kind;
    codec_blocks(&b, 3, false);
    gzip_all(&b);
    meld = codec_meld(&m, &b, comp_gzip, "zstd-shuffle", 2);
    if (meld != NULL) {
        CHECK_OK(recon_meld_find_table(meld, "T", &table));
        CHECK_STATUS(recon_meld_table_read_double(table, "x", d, 4, &n), RECON_UNSUPPORTED);
        CHECK_STATUS(recon_meld_table_read_double(table, "negx", d, 4, &n), RECON_UNSUPPORTED);
        CHECK_STATUS(recon_meld_table_read_double(table, "y", d, 4, &n), RECON_UNSUPPORTED);
        /* The block itself is fine without the filter */
        CHECK_OK(recon_meld_table_read_double(table, "z", d, 4, &n));
        CHECK(n == 3 && d[1] == 1.5, "z %zu %g", n, d[1]);
        CHECK_OK(recon_meld_find_object(meld, "o", &object));
        CHECK_OK(recon_meld_object_n_fields(object, &n));
        close_memory(meld, &m);
    }
    /* nil: no filter */
    codec_blocks(&b, 3, false);
    gzip_all(&b);
    meld = codec_meld(&m, &b, comp_gzip, NULL, 3);
    if (meld != NULL) {
        CHECK_OK(recon_meld_find_table(meld, "T", &table));
        CHECK_OK(recon_meld_table_read_double(table, "y", d, 4, &n));
        CHECK(n == 3 && d[1] == 2.5, "y %zu %g", n, d[1]);
        close_memory(meld, &m);
    }
    /* "shuffle" with comp false, nil or true */
    for (kind = 0; kind < 3; kind++) {
        codec_blocks(&b, 2, false);
        shuffle_block(&b, 1, 2, 9);
        meld = codec_meld(&m, &b, kind == 0 ? comp_false : kind == 1 ? comp_nil : comp_true, NULL, 1);
        if (meld != NULL) {
            CHECK_OK(recon_meld_find_table(meld, "T", &table));
            CHECK_STATUS(recon_meld_table_read_double(table, "y", d, 4, &n),
                    kind == 2 && !recon_supports_compression() ? RECON_UNSUPPORTED : RECON_DESERIALIZATION_ERROR);
            if (kind < 2) {
                CHECK_OK(recon_meld_table_read_double(table, "x", d, 4, &n));
            }
            close_memory(meld, &m);
        }
    }
}

/* gzip blocks damaged: each refused (not gzip, a bad CRC, cut short, bytes after it); two
 * members one after another are read as one */
static void damaged_gzip(int kind) {
    blocks b;
    memory m;
    recon_meld* meld;
    recon_meld_table* table;
    recon_meld_object* object;
    msgpack_sbuffer* x;
    double d[4];
    size_t n;
    codec_blocks(&b, 3, false);
    if (kind == 4) {
        /* x: [0.5, then a second member with 1.5, 2.5]: a split array is still one column */
        msgpack_sbuffer_clear(&(b.blocks[0]));
        msgpack_pack_array(&(b.pk[0]), 3);
        msgpack_pack_double(&(b.pk[0]), 0.5);
        gzip_block(&b, 0);
        x = &(b.blocks[0]);
        {
            blocks second;
            blocks_init(&second, 1);
            msgpack_pack_double(&(second.pk[0]), 1.5);
            msgpack_pack_double(&(second.pk[0]), 2.5);
            gzip_block(&second, 0);
            msgpack_sbuffer_write(x, second.blocks[0].data, second.blocks[0].size);
            blocks_destroy(&second);
        }
        gzip_block(&b, 1);
        gzip_block(&b, 2);
    } else {
        gzip_all(&b);
        x = &(b.blocks[0]);
        if (kind == 0) {
            x->data[1] = 0x8c;
        } else if (kind == 1) {
            x->data[x->size - 6] ^= 1;
        } else if (kind == 2) {
            x->size -= 3;
        } else if (kind == 3) {
            msgpack_sbuffer_write(x, "\0\0", 2);
        } else {
            x->data[x->size - 1] ^= 1;
        }
    }
    meld = codec_meld(&m, &b, comp_gzip, NULL, 0);
    if (meld != NULL) {
        CHECK_OK(recon_meld_find_table(meld, "T", &table));
        if (kind == 4) {
            CHECK_OK(recon_meld_table_read_double(table, "x", d, 4, &n));
            CHECK(n == 3 && d[2] == 2.5, "two members: %zu %g", n, d[2]);
        } else {
            CHECK_STATUS(recon_meld_table_read_double(table, "x", d, 4, &n), RECON_DESERIALIZATION_ERROR);
        }
        /* The object's block is intact */
        CHECK_OK(recon_meld_find_object(meld, "o", &object));
        CHECK_OK(recon_meld_object_n_fields(object, &n));
        close_memory(meld, &m);
    } else {
        free(m.data);
    }
}

static void codecs(void) {
    const size_t lengths[] = {0, 1, 20, 70000};
    size_t i;
    int k;
    unknown_codecs();
    for (i = 0; i < sizeof lengths / sizeof lengths[0]; i++) {
        shuffled(lengths[i], false);
        shuffled(lengths[i], true);
    }
    for (k = 0; k < 7; k++) {
        bad_shuffle(k);
    }
    filters();
    for (k = 0; k < 6; k++) {
        damaged_gzip(k);
    }
}

int main(int argc, char** argv) {
    basic();
    damaged(MISSING, RECON_MISSING_DATA, RECON_OK);
    damaged(OUTSIDE, RECON_DESERIALIZATION_ERROR, RECON_OK);
    damaged(OVER_HEADER, RECON_DESERIALIZATION_ERROR, RECON_OK);
    damaged(SHORT_COLUMN, RECON_DESERIALIZATION_ERROR, RECON_OK);
    damaged(NOT_ARRAY, RECON_DESERIALIZATION_ERROR, RECON_OK);
    damaged(BAD_TRANSFORM, RECON_INVALID_TRANSFORM, RECON_OK);
    damaged(OBJECT_NOT_MAP, RECON_OK, RECON_DESERIALIZATION_ERROR);
    damaged(OBJECT_MISSING, RECON_OK, RECON_MISSING_DATA);
    not_melds();
    codecs();
    if (argc > 1) {
        compressed(argv[1]);
    }
    return report();
}
