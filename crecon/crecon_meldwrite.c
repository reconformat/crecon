/*
 * Writing meld files (SPEC.md "Meld Format", CLARIFICATIONS 3, 5.3, 6, 7), and converting walls
 * to melds.
 *
 * The header is written when the meld is finalized, with a 9-byte placeholder (the string
 * "????????") for every offset and length, and rewritten in place at close with each as a
 * 9-byte uint 64: the same length, so no 4 GiB limit (6.1). A block not written keeps its
 * placeholder, which readers take as missing data (6.4), as they do for a meld whose writer
 * never closed it.
 *
 * Blocks are compressed with the meld's codec (7.1): gzip, or bzip2. With gzip and shuffling,
 * which columns are shuffled (7.7) is known only once they are written, so the first header
 * gives every variable "f": "shuffle"; at close the columns not shuffled lose it, the header is
 * that much shorter, and the bytes after it are zeroed padding (6.2, 6.3). Without shuffling
 * the header keeps its length and there is no padding.
 *
 * Copyright (c) 2026 CAE Tech Limited
 * SPDX-License-Identifier: MIT
 */
#include "crecon_impl.h"

#define RECON_MELD_ID "recon:meld:v01"

/* CREATING */

void recon_meld_write_options_init(recon_meld_write_options* options) {
    if (options != NULL) {
        options->codec = RECON_CODEC_GZIP;
        options->shuffle = true;
        options->single = false;
    }
}

/* 2.1's options: compress is the default codec (gzip, shuffled) */
static const recon_meld_write_options* convert_options(const recon_meld_options* from, recon_meld_write_options* to) {
    if (from == NULL) {
        return NULL;
    }
    recon_meld_write_options_init(to);
    if (!from->compress) {
        to->codec = RECON_CODEC_NONE;
    }
    to->single = from->single;
    return to;
}

static recon_status check_options(const recon_meld_write_options* options) {
    if (options == NULL) {
        return RECON_OK;
    }
    if (options->codec != RECON_CODEC_NONE && options->codec != RECON_CODEC_GZIP && options->codec != RECON_CODEC_BZIP2) {
        return RECON_INVALID_ARGUMENT;
    }
    return recon_supports_codec(options->codec) ? RECON_OK : RECON_UNSUPPORTED;
}

recon_status recon_meld_create_io(const recon_io* io, const recon_meld_options* options, recon_meld** out) {
    recon_meld_write_options converted;
    return recon_meld_create_io_ex(io, convert_options(options, &converted), out);
}

recon_status recon_meld_create(const char* path, const recon_meld_options* options, recon_meld** out) {
    recon_meld_write_options converted;
    return recon_meld_create_ex(path, convert_options(options, &converted), out);
}

recon_status recon_meld_create_io_ex(const recon_io* io, const recon_meld_write_options* options, recon_meld** out) {
    recon_meld* meld;
    recon_status status;
    if (out != NULL) {
        *out = NULL;
    }
    if (io == NULL || out == NULL || io->write_at == NULL) {
        return RECON_INVALID_ARGUMENT;
    }
    status = check_options(options);
    if (status != RECON_OK) {
        return status;
    }
    meld = (recon_meld*) calloc(1, sizeof (recon_meld));
    if (meld == NULL) {
        return RECON_OUT_OF_MEMORY;
    }
    meld->io = *io;
    meld->reading = false;
    msgpack_unpacked_init(&(meld->header));
    recon_meta_init(&(meld->meta), NULL);
    meld->meta.meld = meld;
    if (options != NULL) {
        meld->codec = options->codec;
        /* Filters only with a codec named by a string (7.7): gzip, never bzip2 */
        meld->shuffle = options->codec == RECON_CODEC_GZIP && options->shuffle;
        meld->single = options->single;
    }
    *out = meld;
    return RECON_OK;
}

recon_status recon_meld_create_ex(const char* path, const recon_meld_write_options* options, recon_meld** out) {
    recon_io io;
    recon_status status;
    if (out != NULL) {
        *out = NULL;
    }
    if (path == NULL || out == NULL) {
        return RECON_INVALID_ARGUMENT;
    }
    status = check_options(options);
    if (status != RECON_OK) {
        return status;
    }
    status = recon_io_file(path, true, &io);
    if (status != RECON_OK) {
        return status;
    }
    status = recon_meld_create_io_ex(&io, options, out);
    if (status != RECON_OK && io.close != NULL) {
        io.close(io.context);
    }
    return status;
}

recon_status recon_meld_can_declare(recon_meld* meld) {
    if (meld == NULL) {
        return RECON_INVALID_ARGUMENT;
    }
    if (meld->reading) {
        return RECON_WRONG_MODE;
    }
    return meld->finalized ? RECON_ALREADY_FINALIZED : RECON_OK;
}

/* DECLARING */

static bool name_taken(const recon_meld* meld, const char* name) {
    size_t i;
    for (i = 0; i < meld->ntables; i++) {
        if (strcmp(meld->tables[i]->name, name) == 0) {
            return true;
        }
    }
    for (i = 0; i < meld->nobjects; i++) {
        if (strcmp(meld->objects[i]->name, name) == 0) {
            return true;
        }
    }
    return false;
}

recon_status recon_meld_add_table(recon_meld* meld, const char* name, recon_meld_table** out) {
    recon_meld_table* table;
    recon_status status;
    if (meld == NULL || name == NULL || out == NULL) {
        return RECON_INVALID_ARGUMENT;
    }
    status = recon_meld_can_declare(meld);
    if (status != RECON_OK) {
        return status;
    }
    /* Tables and objects share one namespace (4.1) */
    if (name_taken(meld, name)) {
        return RECON_NAME_NOT_UNIQUE;
    }
    if (!recon_grow((void**) &(meld->tables), &(meld->atables), meld->ntables, sizeof (recon_meld_table*))) {
        return RECON_OUT_OF_MEMORY;
    }
    table = (recon_meld_table*) calloc(1, sizeof (recon_meld_table));
    if (table == NULL) {
        return RECON_OUT_OF_MEMORY;
    }
    table->name = recon_strdup(name);
    if (table->name == NULL) {
        free(table);
        return RECON_OUT_OF_MEMORY;
    }
    table->meld = meld;
    recon_meta_init(&(table->meta), NULL);
    table->meta.meld = meld;
    table->vmeta.type = MSGPACK_OBJECT_NIL;
    meld->tables[meld->ntables++] = table;
    *out = table;
    return RECON_OK;
}

static ptrdiff_t find_variable_index(recon_meld_table* table, const char* name) {
    recon_meld_variable* variable = recon_meld_find_variable(table, name);
    return variable == NULL ? -1 : variable - table->variables;
}

static recon_status add_variable(recon_meld_table* table, const char* name, ptrdiff_t signal, const char* transform) {
    recon_meld_variable* variable;
    bool transformed = transform != NULL && transform[0] != '\0';
    if (!recon_grow((void**) &(table->variables), &(table->avariables), table->nvariables, sizeof (recon_meld_variable))) {
        return RECON_OUT_OF_MEMORY;
    }
    variable = &(table->variables[table->nvariables]);
    memset(variable, 0, sizeof (recon_meld_variable));
    variable->signal = signal;
    variable->name = recon_strdup(name);
    /* "" is no transform (8.1) */
    variable->transform = transformed ? recon_strdup(transform) : NULL;
    if (variable->name == NULL || (transformed && variable->transform == NULL)) {
        free(variable->name);
        free(variable->transform);
        return RECON_OUT_OF_MEMORY;
    }
    table->nvariables++;
    if (!recon_meld_index_variable(table)) {
        table->nvariables--;
        free(variable->name);
        free(variable->transform);
        return RECON_OUT_OF_MEMORY;
    }
    return RECON_OK;
}

recon_status recon_meld_table_add_signal(recon_meld_table* table, const char* name) {
    recon_status status;
    if (table == NULL || name == NULL) {
        return RECON_INVALID_ARGUMENT;
    }
    status = recon_meld_can_declare(table->meld);
    if (status != RECON_OK) {
        return status;
    }
    /* Signals and aliases share one namespace (4.2) */
    if (find_variable_index(table, name) >= 0) {
        return RECON_NAME_NOT_UNIQUE;
    }
    return add_variable(table, name, -1, NULL);
}

recon_status recon_meld_table_add_alias(recon_meld_table* table, const char* name, const char* signal, const char* transform) {
    ptrdiff_t base;
    recon_status status;
    if (table == NULL || name == NULL || signal == NULL) {
        return RECON_INVALID_ARGUMENT;
    }
    status = recon_meld_can_declare(table->meld);
    if (status != RECON_OK) {
        return status;
    }
    if (find_variable_index(table, name) >= 0) {
        return RECON_NAME_NOT_UNIQUE;
    }
    /* An alias's base is a signal, and the alias is stored as that signal's block (5.3.3) */
    base = find_variable_index(table, signal);
    if (base < 0 || table->variables[base].signal >= 0) {
        return RECON_NOT_FOUND;
    }
    status = recon_transform_check(transform);
    if (status != RECON_OK) {
        return status;
    }
    return add_variable(table, name, base, transform);
}

recon_status recon_meld_add_object(recon_meld* meld, const char* name, recon_meld_object** out) {
    recon_meld_object* object;
    recon_status status;
    if (meld == NULL || name == NULL || out == NULL) {
        return RECON_INVALID_ARGUMENT;
    }
    status = recon_meld_can_declare(meld);
    if (status != RECON_OK) {
        return status;
    }
    if (name_taken(meld, name)) {
        return RECON_NAME_NOT_UNIQUE;
    }
    if (!recon_grow((void**) &(meld->objects), &(meld->aobjects), meld->nobjects, sizeof (recon_meld_object*))) {
        return RECON_OUT_OF_MEMORY;
    }
    object = (recon_meld_object*) calloc(1, sizeof (recon_meld_object));
    if (object == NULL) {
        return RECON_OUT_OF_MEMORY;
    }
    object->name = recon_strdup(name);
    if (object->name == NULL) {
        free(object);
        return RECON_OUT_OF_MEMORY;
    }
    object->meld = meld;
    recon_meta_init(&(object->meta), NULL);
    object->meta.meld = meld;
    msgpack_sbuffer_init(&(object->fields));
    msgpack_packer_init(&(object->pk), &(object->fields), msgpack_sbuffer_write);
    meld->objects[meld->nobjects++] = object;
    *out = object;
    return RECON_OK;
}

/* THE HEADER */

/* An offset or length: a 9-byte uint 64 once known, else a 9-byte placeholder (6.1) */
static void pack_ref_value(msgpack_packer* pk, bool present, uint64_t value) {
    unsigned char bytes[9];
    int i;
    if (present) {
        bytes[0] = 0xcf;
        for (i = 0; i < 8; i++) {
            bytes[1 + i] = (unsigned char) (value >> (56 - 8 * i));
        }
    } else {
        bytes[0] = 0xa8;
        memset(bytes + 1, '?', 8);
    }
    pk->callback(pk->data, (const char*) bytes, 9);
}

static void pack_ref(msgpack_packer* pk, const recon_block_ref* ref) {
    recon_pack_string(pk, "i");
    pack_ref_value(pk, ref->present, ref->offset);
    recon_pack_string(pk, "l");
    pack_ref_value(pk, ref->present, ref->length);
}

static bool has_meta(const recon_meta* meta) {
    return meta != NULL && meta->n > 0;
}

static void pack_header(msgpack_packer* pk, const recon_meld* meld) {
    size_t i, j, n;
    const recon_meld_table* table;
    const recon_meld_variable *variable, *signal;
    bool filtered;
    /* Metadata maps and comp are written even when empty or false, for older readers */
    msgpack_pack_map(pk, 4);
    recon_pack_string(pk, "fmeta");
    recon_meta_pack(pk, &(meld->meta));
    recon_pack_string(pk, "tabs");
    msgpack_pack_map(pk, (uint32_t) meld->ntables);
    for (i = 0; i < meld->ntables; i++) {
        table = meld->tables[i];
        recon_pack_string(pk, table->name);
        msgpack_pack_map(pk, 4);
        recon_pack_string(pk, "tmeta");
        recon_meta_pack(pk, &(table->meta));
        recon_pack_string(pk, "vars");
        msgpack_pack_array(pk, (uint32_t) table->nvariables);
        for (j = 0; j < table->nvariables; j++) {
            recon_pack_string(pk, table->variables[j].name);
        }
        recon_pack_string(pk, "toff");
        msgpack_pack_map(pk, (uint32_t) table->nvariables);
        for (j = 0; j < table->nvariables; j++) {
            variable = &(table->variables[j]);
            /* An alias is its signal's block, with its own transform and its signal's filter
               (5.3.3, 7.7) */
            signal = variable->signal >= 0 ? &(table->variables[variable->signal]) : variable;
            /* Shuffled, or (shuffling) not written yet, so possibly shuffled later: the first
               header has room for every filter */
            filtered = meld->shuffle && (signal->filter == RECON_FILTER_SHUFFLE || !signal->block.present);
            recon_pack_string(pk, variable->name);
            msgpack_pack_map(pk, (uint32_t) (2 + (variable->transform != NULL) + filtered));
            pack_ref(pk, &(signal->block));
            if (variable->transform != NULL) {
                recon_pack_string(pk, "t");
                recon_pack_string(pk, variable->transform);
            }
            if (filtered) {
                recon_pack_string(pk, "f");
                recon_pack_string(pk, "shuffle");
            }
        }
        /* Only variables with metadata */
        recon_pack_string(pk, "vmeta");
        n = 0;
        for (j = 0; j < table->nvariables; j++) {
            n += has_meta(table->variables[j].meta);
        }
        msgpack_pack_map(pk, (uint32_t) n);
        for (j = 0; j < table->nvariables; j++) {
            if (has_meta(table->variables[j].meta)) {
                recon_pack_string(pk, table->variables[j].name);
                recon_meta_pack(pk, table->variables[j].meta);
            }
        }
    }
    recon_pack_string(pk, "objs");
    msgpack_pack_map(pk, (uint32_t) meld->nobjects);
    for (i = 0; i < meld->nobjects; i++) {
        recon_pack_string(pk, meld->objects[i]->name);
        msgpack_pack_map(pk, 3);
        recon_pack_string(pk, "ometa");
        recon_meta_pack(pk, &(meld->objects[i]->meta));
        pack_ref(pk, &(meld->objects[i]->block));
    }
    /* 7.1: false, true (bzip2) or "gzip" */
    recon_pack_string(pk, "comp");
    if (meld->codec == RECON_CODEC_GZIP) {
        recon_pack_string(pk, "gzip");
    } else if (meld->codec == RECON_CODEC_BZIP2) {
        msgpack_pack_true(pk);
    } else {
        msgpack_pack_false(pk);
    }
}

static recon_status write_at(recon_meld* meld, uint64_t offset, const void* data, size_t size) {
    if (meld->io.write_at(meld->io.context, offset, data, size) != 0) {
        meld->failed = RECON_WRITE_ERROR;
        return RECON_WRITE_ERROR;
    }
    return RECON_OK;
}

/* Writes the header at the start of the file: first with placeholders, at close with offsets */
static recon_status write_header(recon_meld* meld) {
    msgpack_sbuffer sbuf;
    msgpack_packer pk;
    char fixed[18];
    char* padding;
    recon_status status;
    msgpack_sbuffer_init(&sbuf);
    msgpack_packer_init(&pk, &sbuf, msgpack_sbuffer_write);
    pack_header(&pk, meld);
    if (sbuf.data == NULL) {
        return RECON_OUT_OF_MEMORY;
    }
    /* The length must fit its 4 bytes, and a rewritten header the first one's space (6) */
    if (sbuf.size > UINT32_MAX || (meld->finalized && sbuf.size > meld->headersize)) {
        msgpack_sbuffer_destroy(&sbuf);
        return RECON_SERIALIZATION_ERROR;
    }
    memcpy(fixed, RECON_MELD_ID, 14);
    recon_put_u32((uint32_t) sbuf.size, fixed + 14);
    status = write_at(meld, 0, fixed, sizeof fixed);
    if (status == RECON_OK) {
        status = write_at(meld, sizeof fixed, sbuf.data, sbuf.size);
    }
    /* A shorter rewritten header: zeros up to the first block (6.3) */
    if (status == RECON_OK && meld->finalized && sbuf.size < meld->headersize) {
        padding = (char*) calloc(1, meld->headersize - sbuf.size);
        status = padding == NULL ? RECON_OUT_OF_MEMORY
                : write_at(meld, sizeof fixed + sbuf.size, padding, meld->headersize - sbuf.size);
        free(padding);
    }
    if (status == RECON_OK && !meld->finalized) {
        meld->headersize = (uint32_t) sbuf.size;
        meld->end = sizeof fixed + sbuf.size;
    }
    msgpack_sbuffer_destroy(&sbuf);
    return status;
}

recon_status recon_meld_finalize(recon_meld* meld) {
    recon_status status = recon_meld_can_declare(meld);
    if (status != RECON_OK) {
        return status;
    }
    if (meld->failed != RECON_OK) {
        return meld->failed;
    }
    status = write_header(meld);
    if (status == RECON_OK) {
        meld->finalized = true;
    }
    return status;
}

/* Ready to write data: being written, finalized (now if not yet), no earlier write error */
static recon_status begin_data(recon_meld* meld) {
    if (meld->reading) {
        return RECON_WRONG_MODE;
    }
    if (meld->failed != RECON_OK) {
        return meld->failed;
    }
    return meld->finalized ? RECON_OK : recon_meld_finalize(meld);
}

/* Writes a block at the end of the data, compressed with the meld's codec (7.1), and sets ref.
 * A column (filter not NULL) of floats of one width is shuffled first if the meld shuffles
 * (7.7), and filter says whether it was. */
static recon_status write_block(recon_meld* meld, const msgpack_sbuffer* data, recon_block_ref* ref, recon_filter* filter) {
    char* compressed = NULL;
    char* shuffled = NULL;
    const char* bytes = data->data;
    size_t size = data->size;
    bool isshuffled = false;
    recon_status status = RECON_OK;
    if (filter != NULL && meld->shuffle) {
        status = recon_shuffle(data->data, data->size, &shuffled, &isshuffled);
        if (status != RECON_OK) {
            return status;
        }
        if (isshuffled) {
            bytes = shuffled;
        }
    }
    if (meld->codec == RECON_CODEC_GZIP) {
        status = recon_gzip(bytes, size, &compressed, &size);
    } else if (meld->codec == RECON_CODEC_BZIP2) {
        status = recon_bzip2(bytes, size, &compressed, &size);
    }
    free(shuffled);
    if (status != RECON_OK) {
        return status;
    }
    if (compressed != NULL) {
        bytes = compressed;
    }
    status = write_at(meld, meld->end, bytes, size);
    if (status == RECON_OK) {
        ref->offset = meld->end;
        ref->length = size;
        ref->present = true;
        meld->end += size;
        if (filter != NULL) {
            *filter = isshuffled ? RECON_FILTER_SHUFFLE : RECON_FILTER_NONE;
        }
    }
    free(compressed);
    return status;
}

/* COLUMNS */

/* Checks a column can be written: a signal of the table, not yet written, the table's length */
static recon_status begin_column(recon_meld_table* table, const char* name, const void* values, size_t n,
        recon_meld_variable** out) {
    ptrdiff_t index;
    recon_meld_variable* variable;
    recon_status status;
    if (table == NULL || name == NULL || (values == NULL && n > 0) || n > UINT32_MAX) {
        return RECON_INVALID_ARGUMENT;
    }
    status = begin_data(table->meld);
    if (status != RECON_OK) {
        return status;
    }
    index = find_variable_index(table, name);
    if (index < 0) {
        return RECON_NOT_FOUND;
    }
    variable = &(table->variables[index]);
    /* An alias is written with its signal */
    if (variable->signal >= 0) {
        return RECON_TYPE_MISMATCH;
    }
    if (variable->block.present) {
        return RECON_ALREADY_DEFINED;
    }
    /* A table's columns have one length (5.3.4) */
    if (table->hasrows && n != table->nrows) {
        return RECON_INCOMPLETE_ROW;
    }
    *out = variable;
    return RECON_OK;
}

static recon_status end_column(recon_meld_table* table, recon_meld_variable* variable, size_t n, msgpack_sbuffer* sbuf) {
    recon_status status = sbuf->data == NULL ? RECON_OUT_OF_MEMORY : RECON_OK;
    if (status == RECON_OK) {
        status = write_block(table->meld, sbuf, &(variable->block), &(variable->filter));
    }
    if (status == RECON_OK) {
        table->nrows = n;
        table->hasrows = true;
    }
    msgpack_sbuffer_destroy(sbuf);
    return status;
}

static void pack_string_or_nil(msgpack_packer* pk, const char* s) {
    if (s == NULL) {
        msgpack_pack_nil(pk);
    } else {
        recon_pack_string(pk, s);
    }
}

static void pack_bool(msgpack_packer* pk, bool b) {
    if (b) {
        msgpack_pack_true(pk);
    } else {
        msgpack_pack_false(pk);
    }
}

static void pack_double(msgpack_packer* pk, double x, bool single) {
    if (single) {
        msgpack_pack_float(pk, (float) x);
    } else {
        msgpack_pack_double(pk, x);
    }
}

#define RECON_WRITE_COLUMN(name, type, pack) \
    recon_status recon_meld_table_write_##name(recon_meld_table* table, const char* signal, const type* values, size_t n) { \
        recon_meld_variable* variable; \
        msgpack_sbuffer sbuf; \
        msgpack_packer pk; \
        size_t i; \
        bool single; \
        recon_status status = begin_column(table, signal, values, n, &variable); \
        if (status != RECON_OK) { \
            return status; \
        } \
        single = table->meld->single; \
        (void) single; \
        msgpack_sbuffer_init(&sbuf); \
        msgpack_packer_init(&pk, &sbuf, msgpack_sbuffer_write); \
        msgpack_pack_array(&pk, (uint32_t) n); \
        for (i = 0; i < n; i++) { \
            pack; \
        } \
        return end_column(table, variable, n, &sbuf); \
    }

RECON_WRITE_COLUMN(double, double, pack_double(&pk, values[i], single))
RECON_WRITE_COLUMN(float, float, msgpack_pack_float(&pk, values[i]))
RECON_WRITE_COLUMN(int64, int64_t, msgpack_pack_int64(&pk, values[i]))
RECON_WRITE_COLUMN(uint64, uint64_t, msgpack_pack_uint64(&pk, values[i]))
RECON_WRITE_COLUMN(bool, bool, pack_bool(&pk, values[i]))
RECON_WRITE_COLUMN(string, char* const, pack_string_or_nil(&pk, values[i]))
RECON_WRITE_COLUMN(value, msgpack_object, recon_pack_value(&pk, &(values[i]), single))

/* OBJECTS */

recon_status recon_meld_object_begin_fields(recon_meld_object* object) {
    recon_status status;
    if (object == NULL) {
        return RECON_INVALID_ARGUMENT;
    }
    status = begin_data(object->meld);
    if (status != RECON_OK) {
        return status;
    }
    /* A meld object is one block, written once */
    if (object->begun || object->block.present) {
        return RECON_ALREADY_DEFINED;
    }
    object->begun = true;
    return RECON_OK;
}

static void clear_fields(recon_meld_object* object) {
    uint32_t i;
    for (i = 0; i < object->nfields; i++) {
        free(object->fieldnames[i]);
    }
    object->nfields = 0;
    msgpack_sbuffer_clear(&(object->fields));
    object->begun = false;
}

/* Checks a field can be added and packs its name; the value is packed next */
static recon_status add_field(recon_meld_object* object, const char* field) {
    uint32_t i;
    char* copy;
    if (object == NULL || field == NULL) {
        return RECON_INVALID_ARGUMENT;
    }
    if (!object->begun) {
        return RECON_INCOMPLETE_FIELD;
    }
    for (i = 0; i < object->nfields; i++) {
        if (strcmp(object->fieldnames[i], field) == 0) {
            return RECON_ALREADY_DEFINED;
        }
    }
    if (object->nfields == UINT32_MAX
            || !recon_grow((void**) &(object->fieldnames), &(object->afieldnames), object->nfields, sizeof (char*))) {
        return RECON_OUT_OF_MEMORY;
    }
    copy = recon_strdup(field);
    if (copy == NULL) {
        return RECON_OUT_OF_MEMORY;
    }
    object->fieldnames[object->nfields++] = copy;
    recon_pack_string(&(object->pk), field);
    return RECON_OK;
}

recon_status recon_meld_object_write_double(recon_meld_object* object, const char* field, double value) {
    recon_status status = add_field(object, field);
    if (status == RECON_OK) {
        pack_double(&(object->pk), value, object->meld->single);
    }
    return status;
}

recon_status recon_meld_object_write_int64(recon_meld_object* object, const char* field, int64_t value) {
    recon_status status = add_field(object, field);
    if (status == RECON_OK) {
        msgpack_pack_int64(&(object->pk), value);
    }
    return status;
}

recon_status recon_meld_object_write_bool(recon_meld_object* object, const char* field, bool value) {
    recon_status status = add_field(object, field);
    if (status == RECON_OK) {
        pack_bool(&(object->pk), value);
    }
    return status;
}

recon_status recon_meld_object_write_string(recon_meld_object* object, const char* field, const char* value) {
    recon_status status;
    if (value == NULL) {
        return RECON_INVALID_ARGUMENT;
    }
    status = add_field(object, field);
    if (status == RECON_OK) {
        recon_pack_string(&(object->pk), value);
    }
    return status;
}

recon_status recon_meld_object_write_value(recon_meld_object* object, const char* field, const msgpack_object* value) {
    recon_status status;
    if (value == NULL) {
        return RECON_INVALID_ARGUMENT;
    }
    status = add_field(object, field);
    if (status == RECON_OK) {
        recon_pack_value(&(object->pk), value, object->meld->single);
    }
    return status;
}

recon_status recon_meld_object_cancel_fields(recon_meld_object* object) {
    if (object == NULL) {
        return RECON_INVALID_ARGUMENT;
    }
    if (!object->begun) {
        return RECON_INCOMPLETE_FIELD;
    }
    clear_fields(object);
    return RECON_OK;
}

/* Writes the fields as the object's block: a map (5.4), which may be empty */
recon_status recon_meld_object_end_fields(recon_meld_object* object) {
    msgpack_sbuffer sbuf;
    msgpack_packer pk;
    recon_status status;
    if (object == NULL) {
        return RECON_INVALID_ARGUMENT;
    }
    if (!object->begun) {
        return RECON_INCOMPLETE_FIELD;
    }
    msgpack_sbuffer_init(&sbuf);
    msgpack_packer_init(&pk, &sbuf, msgpack_sbuffer_write);
    msgpack_pack_map(&pk, object->nfields);
    if (object->fields.size > 0) {
        msgpack_sbuffer_write(&sbuf, object->fields.data, object->fields.size);
    }
    status = sbuf.data == NULL ? RECON_OUT_OF_MEMORY : write_block(object->meld, &sbuf, &(object->block), NULL);
    msgpack_sbuffer_destroy(&sbuf);
    clear_fields(object);
    return status;
}

/* CLOSING */

/* Whether every signal and object has its block */
static bool complete(const recon_meld* meld) {
    size_t i, j;
    for (i = 0; i < meld->ntables; i++) {
        for (j = 0; j < meld->tables[i]->nvariables; j++) {
            if (meld->tables[i]->variables[j].signal < 0 && !meld->tables[i]->variables[j].block.present) {
                return false;
            }
        }
    }
    for (i = 0; i < meld->nobjects; i++) {
        if (!meld->objects[i]->block.present) {
            return false;
        }
    }
    return true;
}

recon_status recon_meld_finish(recon_meld* meld) {
    recon_status status = RECON_OK;
    size_t i;
    bool pending = false;
    /* An object's fields not ended are dropped */
    for (i = 0; i < meld->nobjects; i++) {
        pending = pending || meld->objects[i]->begun;
    }
    if (!meld->finalized) {
        status = recon_meld_finalize(meld);
    } else if (meld->failed == RECON_OK) {
        status = write_header(meld);
    }
    if (status == RECON_OK) {
        status = meld->failed;
    }
    if (status == RECON_OK && pending) {
        status = RECON_INCOMPLETE_FIELD;
    }
    if (status == RECON_OK && !complete(meld)) {
        status = RECON_MISSING_DATA;
    }
    return status;
}

/* WALL TO MELD */

/* Copies metadata, whose keys may not be NUL-terminated */
static recon_status copy_meta(recon_meta* from, recon_meta* to) {
    size_t n, i, length;
    const char* key;
    char* copy;
    msgpack_object value;
    recon_status status = recon_meta_n_keys(from, &n);
    for (i = 0; status == RECON_OK && i < n; i++) {
        status = recon_meta_entry(from, i, &key, &length, &value);
        /* A key that is not a string cannot be given to recon_meta_set_value */
        if (status != RECON_OK || key == NULL) {
            continue;
        }
        copy = (char*) malloc(length + 1);
        if (copy == NULL) {
            return RECON_OUT_OF_MEMORY;
        }
        memcpy(copy, key, length);
        copy[length] = '\0';
        status = recon_meta_set_value(to, copy, &value);
        free(copy);
    }
    return status;
}

/* Declares a wall table's signals and aliases, with their metadata, in a meld table */
static recon_status declare_table(recon_wall_table* wt, recon_meld_table* mt, size_t* skipped) {
    size_t ns, na, v;
    const char *name, *signal, *transform;
    recon_meta *from, *to;
    recon_status status = recon_wall_table_meta(wt, &from);
    if (status == RECON_OK) {
        status = copy_meta(from, &(mt->meta));
    }
    if (status == RECON_OK) {
        status = recon_wall_table_n_signals(wt, &ns);
    }
    if (status == RECON_OK) {
        status = recon_wall_table_n_aliases(wt, &na);
    }
    for (v = 0; status == RECON_OK && v < ns + na; v++) {
        if (v < ns) {
            status = recon_wall_table_signal_name(wt, v, &name);
            if (status == RECON_OK) {
                status = recon_meld_table_add_signal(mt, name);
            }
        } else {
            status = recon_wall_table_alias(wt, v - ns, &name, &signal, &transform);
            if (status == RECON_OK) {
                status = recon_meld_table_add_alias(mt, name, signal, transform);
                /* An alias a meld cannot hold (an invalid transform): left out, and counted */
                if (status == RECON_INVALID_TRANSFORM || status == RECON_NOT_FOUND) {
                    (*skipped)++;
                    status = RECON_OK;
                    continue;
                }
            }
        }
        if (status == RECON_OK) {
            status = recon_wall_table_variable_meta(wt, name, &from);
        }
        if (status == RECON_OK) {
            status = recon_meld_table_variable_meta(mt, name, &to);
        }
        if (status == RECON_OK) {
            status = copy_meta(from, to);
        }
    }
    return status;
}

/* Writes a wall object's fields, as the wall applies them (5.1.5), as a meld object */
static recon_status write_object(recon_wall_object* wo, recon_meld_object* mo) {
    size_t nf, f;
    const char* name;
    msgpack_object value;
    recon_status status = recon_wall_object_n_fields(wo, &nf);
    if (status == RECON_OK) {
        status = recon_meld_object_begin_fields(mo);
    }
    for (f = 0; status == RECON_OK && f < nf; f++) {
        status = recon_wall_object_field(wo, f, &name, &value);
        if (status == RECON_OK) {
            status = recon_meld_object_write_value(mo, name, &value);
        }
    }
    return status == RECON_OK ? recon_meld_object_end_fields(mo) : status;
}

/* Writes a wall table's signals as meld columns */
static recon_status write_table(recon_wall_table* wt, recon_meld_table* mt) {
    size_t ns, nr, v, got;
    const char* name;
    msgpack_object* column = NULL;
    recon_status status = recon_wall_table_n_rows(wt, &nr);
    if (status == RECON_OK) {
        status = recon_wall_table_n_signals(wt, &ns);
    }
    if (status == RECON_OK && nr > 0) {
        column = (msgpack_object*) malloc(nr * sizeof (msgpack_object));
        status = column == NULL ? RECON_OUT_OF_MEMORY : RECON_OK;
    }
    for (v = 0; status == RECON_OK && v < ns; v++) {
        status = recon_wall_table_signal_name(wt, v, &name);
        if (status == RECON_OK) {
            status = recon_wall_table_read_value(wt, name, column, nr, &got);
        }
        if (status == RECON_OK) {
            status = recon_meld_table_write_value(mt, name, column, got);
        }
    }
    free(column);
    return status;
}

recon_status recon_wall_to_meld(recon_wall* wall, recon_meld* meld, size_t* skipped) {
    size_t nt, no, i, left_out = 0;
    recon_wall_table* wt;
    recon_wall_object* wo;
    recon_meld_table* mt;
    recon_meld_object* mo;
    recon_meta* from;
    const char* name;
    recon_status status;
    if (skipped != NULL) {
        *skipped = 0;
    }
    if (wall == NULL || meld == NULL) {
        return RECON_INVALID_ARGUMENT;
    }
    status = recon_meld_can_declare(meld);
    if (status == RECON_OK) {
        status = recon_wall_n_tables(wall, &nt);
    }
    if (status == RECON_OK) {
        status = recon_wall_n_objects(wall, &no);
    }
    if (status == RECON_OK) {
        status = recon_wall_meta(wall, &from);
    }
    if (status == RECON_OK) {
        status = copy_meta(from, &(meld->meta));
    }
    /* Declarations first: objects, then tables */
    for (i = 0; status == RECON_OK && i < no; i++) {
        status = recon_wall_get_object(wall, i, &wo);
        if (status == RECON_OK) {
            status = recon_wall_object_name(wo, &name);
        }
        if (status == RECON_OK) {
            status = recon_meld_add_object(meld, name, &mo);
        }
        if (status == RECON_OK) {
            status = recon_wall_object_meta(wo, &from);
        }
        if (status == RECON_OK) {
            status = copy_meta(from, &(mo->meta));
        }
    }
    for (i = 0; status == RECON_OK && i < nt; i++) {
        status = recon_wall_get_table(wall, i, &wt);
        if (status == RECON_OK) {
            status = recon_wall_table_name(wt, &name);
        }
        if (status == RECON_OK) {
            status = recon_meld_add_table(meld, name, &mt);
        }
        if (status == RECON_OK) {
            status = declare_table(wt, mt, &left_out);
        }
    }
    if (status == RECON_OK) {
        status = recon_meld_finalize(meld);
    }
    /* Then the data, in the same order */
    for (i = 0; status == RECON_OK && i < no; i++) {
        status = recon_wall_get_object(wall, i, &wo);
        if (status == RECON_OK) {
            status = write_object(wo, meld->objects[i]);
        }
    }
    for (i = 0; status == RECON_OK && i < nt; i++) {
        status = recon_wall_get_table(wall, i, &wt);
        if (status == RECON_OK) {
            status = write_table(wt, meld->tables[i]);
        }
    }
    if (skipped != NULL) {
        *skipped = left_out;
    }
    return status;
}

recon_status recon_wall2meld(const char* wall_path, const char* meld_path, const recon_meld_options* options, size_t* skipped) {
    recon_meld_write_options converted;
    return recon_wall2meld_ex(wall_path, meld_path, convert_options(options, &converted), skipped);
}

recon_status recon_wall2meld_ex(const char* wall_path, const char* meld_path, const recon_meld_write_options* options, size_t* skipped) {
    recon_wall* wall;
    recon_meld* meld;
    recon_status status, closing;
    if (skipped != NULL) {
        *skipped = 0;
    }
    if (wall_path == NULL || meld_path == NULL) {
        return RECON_INVALID_ARGUMENT;
    }
    status = recon_wall_open(wall_path, &wall);
    if (status != RECON_OK) {
        return status;
    }
    status = recon_meld_create_ex(meld_path, options, &meld);
    if (status == RECON_OK) {
        status = recon_wall_to_meld(wall, meld, skipped);
        closing = recon_meld_close(meld);
        if (status == RECON_OK) {
            status = closing;
        }
    }
    closing = recon_wall_close(wall);
    return status == RECON_OK ? closing : status;
}
