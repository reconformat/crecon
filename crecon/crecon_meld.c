/*
 * Reading meld files (SPEC.md "Meld Format", CLARIFICATIONS 1.3, 3, 5.3, 5.4, 6, 7)
 *
 * Copyright (c) 2026 CAE Tech Limited
 * SPDX-License-Identifier: MIT
 */
#include "crecon_impl.h"

#define RECON_MELD_ID "recon:meld:v01"
#define RECON_ID_SIZE 14
#define RECON_FIXED_HEADER 18

static void meta_free(recon_meta* meta) {
    if (meta != NULL) {
        recon_meta_destroy(meta);
        free(meta);
    }
}

static void table_free(recon_meld_table* table) {
    size_t i;
    recon_index_free(&(table->names));
    recon_index_free(&(table->vmetaindex));
    for (i = 0; i < table->nvariables; i++) {
        free(table->variables[i].name);
        free(table->variables[i].transform);
        meta_free(table->variables[i].meta);
    }
    free(table->variables);
    recon_meta_destroy(&(table->meta));
    free(table->name);
    free(table);
}

static void object_free(recon_meld_object* object) {
    uint32_t i;
    for (i = 0; i < object->nfields; i++) {
        free(object->fieldnames[i]);
    }
    free(object->fieldnames);
    msgpack_sbuffer_destroy(&(object->fields));
    recon_meta_destroy(&(object->meta));
    free(object->name);
    free(object);
}

static void meld_free(recon_meld* meld) {
    size_t i;
    for (i = 0; i < meld->ntables; i++) {
        table_free(meld->tables[i]);
    }
    free(meld->tables);
    for (i = 0; i < meld->nobjects; i++) {
        object_free(meld->objects[i]);
    }
    free(meld->objects);
    for (i = 0; i < meld->nblocks; i++) {
        msgpack_unpacked_destroy(&(meld->blocks[i]->unpacked));
        free(meld->blocks[i]->data);
        free(meld->blocks[i]);
    }
    free(meld->blocks);
    recon_index_free(&(meld->blockindex));
    recon_meta_destroy(&(meld->meta));
    msgpack_unpacked_destroy(&(meld->header));
    free(meld->headerdata);
    free(meld);
}

static recon_status meld_close_free(recon_meld* meld, recon_status status) {
    if (meld->io.close != NULL && meld->io.close(meld->io.context) != 0 && status == RECON_OK) {
        status = meld->reading ? RECON_READ_ERROR : RECON_WRITE_ERROR;
    }
    meld_free(meld);
    return status;
}

/* HEADER */

/* A header value that must be a map, or absent or nil (NULL) */
static recon_status header_map(const msgpack_object* parent, const char* key, const msgpack_object** out) {
    const msgpack_object* v = recon_map_find(parent, key);
    *out = NULL;
    if (v == NULL || v->type == MSGPACK_OBJECT_NIL) {
        return RECON_OK;
    }
    if (v->type != MSGPACK_OBJECT_MAP) {
        return RECON_DESERIALIZATION_ERROR;
    }
    *out = v;
    return RECON_OK;
}

/* "i" and "l": unsigned integers, or the data is missing (6.4) */
static recon_block_ref block_ref(const msgpack_object* map) {
    recon_block_ref ref;
    const msgpack_object* i = recon_map_find(map, "i");
    const msgpack_object* l = recon_map_find(map, "l");
    ref.present = i != NULL && l != NULL && i->type == MSGPACK_OBJECT_POSITIVE_INTEGER && l->type == MSGPACK_OBJECT_POSITIVE_INTEGER;
    ref.offset = ref.present ? i->via.u64 : 0;
    ref.length = ref.present ? l->via.u64 : 0;
    return ref;
}


static recon_status read_table_variables(recon_meld_table* table, const msgpack_object* vars, const msgpack_object* toff,
        recon_index* offsets);

static recon_status read_table(recon_meld* meld, const msgpack_object* key, const msgpack_object* value) {
    const msgpack_object *vars, *toff;
    recon_meld_table* table;
    recon_index offsets = {NULL, 0, 0};
    recon_status status;
    if (value->type != MSGPACK_OBJECT_MAP) {
        return RECON_DESERIALIZATION_ERROR;
    }
    vars = recon_map_find(value, "vars");
    if (vars != NULL && vars->type != MSGPACK_OBJECT_ARRAY && vars->type != MSGPACK_OBJECT_NIL) {
        return RECON_DESERIALIZATION_ERROR;
    }
    status = header_map(value, "toff", &toff);
    if (status != RECON_OK) {
        return status;
    }
    if (!recon_grow((void**) &(meld->tables), &(meld->atables), meld->ntables, sizeof (recon_meld_table*))) {
        return RECON_OUT_OF_MEMORY;
    }
    table = (recon_meld_table*) calloc(1, sizeof (recon_meld_table));
    if (table == NULL) {
        return RECON_OUT_OF_MEMORY;
    }
    table->meld = meld;
    table->name = recon_str_copy(key);
    recon_meta_init(&(table->meta), NULL);
    table->meta.meld = meld;
    meld->tables[meld->ntables++] = table;
    if (table->name == NULL) {
        return RECON_DESERIALIZATION_ERROR;
    }
    recon_meta_set_map(&(table->meta), recon_map_find(value, "tmeta"));
    table->vmeta.type = MSGPACK_OBJECT_NIL;
    if (recon_map_find(value, "vmeta") != NULL) {
        table->vmeta = *recon_map_find(value, "vmeta");
    }
    /* toff indexed once, not searched for each variable */
    if (!recon_index_map(&offsets, toff)) {
        recon_index_free(&offsets);
        return RECON_OUT_OF_MEMORY;
    }
    status = read_table_variables(table, vars, toff, &offsets);
    recon_index_free(&offsets);
    return status;
}

static const char* variable_key(const void* items, size_t i, size_t* length) {
    const char* name = ((const recon_meld_variable*) items)[i].name;
    *length = strlen(name);
    return name;
}

recon_meld_variable* recon_meld_find_variable(recon_meld_table* table, const char* name) {
    ptrdiff_t i = recon_index_find(&(table->names), table->variables, variable_key, name, strlen(name));
    return i < 0 ? NULL : &(table->variables[i]);
}

bool recon_meld_index_variable(recon_meld_table* table) {
    return recon_index_add(&(table->names), table->variables, variable_key, table->nvariables - 1);
}

static recon_status read_table_variables(recon_meld_table* table, const msgpack_object* vars, const msgpack_object* toff,
        recon_index* offsets) {
    const msgpack_object *off, *t, *f;
    recon_meld_variable* variable;
    uint32_t i;
    for (i = 0; vars != NULL && vars->type == MSGPACK_OBJECT_ARRAY && i < vars->via.array.size; i++) {
        if (!recon_grow((void**) &(table->variables), &(table->avariables), table->nvariables, sizeof (recon_meld_variable))) {
            return RECON_OUT_OF_MEMORY;
        }
        variable = &(table->variables[table->nvariables]);
        memset(variable, 0, sizeof (recon_meld_variable));
        variable->name = recon_str_copy(&(vars->via.array.ptr[i]));
        if (variable->name == NULL) {
            return RECON_DESERIALIZATION_ERROR;
        }
        table->nvariables++;
        if (!recon_meld_index_variable(table)) {
            return RECON_OUT_OF_MEMORY;
        }
        /* Every variable has an entry in toff (5.3.2) */
        off = recon_index_map_find(offsets, toff, variable->name);
        if (off == NULL || off->type != MSGPACK_OBJECT_MAP) {
            return RECON_DESERIALIZATION_ERROR;
        }
        variable->block = block_ref(off);
        t = recon_map_find(off, "t");
        if (t != NULL && t->type != MSGPACK_OBJECT_STR && t->type != MSGPACK_OBJECT_NIL) {
            return RECON_DESERIALIZATION_ERROR;
        }
        /* A filter (7.7): absent or nil is none; one crecon does not know is refused when read */
        f = recon_map_find(off, "f");
        if (f != NULL && f->type != MSGPACK_OBJECT_NIL) {
            variable->filter = f->type == MSGPACK_OBJECT_STR && f->via.str.size == 7 && memcmp(f->via.str.ptr, "shuffle", 7) == 0
                    ? RECON_FILTER_SHUFFLE : RECON_FILTER_UNKNOWN;
        }
        /* "" is no transform (8.1); an invalid one is kept and refused when read (8.3) */
        if (t != NULL && t->type == MSGPACK_OBJECT_STR && t->via.str.size > 0) {
            variable->transform = recon_str_copy(t);
            if (variable->transform == NULL) {
                return RECON_OUT_OF_MEMORY;
            }
        }
    }
    return RECON_OK;
}

static recon_status read_object(recon_meld* meld, const msgpack_object* key, const msgpack_object* value) {
    recon_meld_object* object;
    if (value->type != MSGPACK_OBJECT_MAP) {
        return RECON_DESERIALIZATION_ERROR;
    }
    if (!recon_grow((void**) &(meld->objects), &(meld->aobjects), meld->nobjects, sizeof (recon_meld_object*))) {
        return RECON_OUT_OF_MEMORY;
    }
    object = (recon_meld_object*) calloc(1, sizeof (recon_meld_object));
    if (object == NULL) {
        return RECON_OUT_OF_MEMORY;
    }
    object->meld = meld;
    object->name = recon_str_copy(key);
    recon_meta_init(&(object->meta), NULL);
    object->meta.meld = meld;
    meld->objects[meld->nobjects++] = object;
    if (object->name == NULL) {
        return RECON_DESERIALIZATION_ERROR;
    }
    recon_meta_set_map(&(object->meta), recon_map_find(value, "ometa"));
    object->block = block_ref(value);
    return RECON_OK;
}

static recon_status read_header(recon_meld* meld, const msgpack_object* root) {
    const msgpack_object *tabs, *objs, *comp;
    uint32_t i;
    recon_status status;
    if (root->type != MSGPACK_OBJECT_MAP) {
        return RECON_DESERIALIZATION_ERROR;
    }
    recon_meta_set_map(&(meld->meta), recon_map_find(root, "fmeta"));
    /* comp (3, 7.1): absent, false or nil uncompressed, true bzip2, "gzip"; anything else is a
       codec crecon does not know, whose blocks are never read as uncompressed (7.5) */
    comp = recon_map_find(root, "comp");
    if (comp == NULL || comp->type == MSGPACK_OBJECT_NIL || (comp->type == MSGPACK_OBJECT_BOOLEAN && !comp->via.boolean)) {
        meld->codec = RECON_CODEC_NONE;
    } else if (comp->type == MSGPACK_OBJECT_BOOLEAN) {
        meld->codec = RECON_CODEC_BZIP2;
    } else if (comp->type == MSGPACK_OBJECT_STR && comp->via.str.size == 4 && memcmp(comp->via.str.ptr, "gzip", 4) == 0) {
        meld->codec = RECON_CODEC_GZIP;
    } else {
        meld->codec = RECON_CODEC_UNKNOWN;
    }
    /* Whether comp is a string, which filters need (7.7) */
    meld->shuffle = comp != NULL && comp->type == MSGPACK_OBJECT_STR;
    status = header_map(root, "tabs", &tabs);
    if (status == RECON_OK) {
        status = header_map(root, "objs", &objs);
    }
    for (i = 0; status == RECON_OK && tabs != NULL && i < tabs->via.map.size; i++) {
        status = read_table(meld, &(tabs->via.map.ptr[i].key), &(tabs->via.map.ptr[i].val));
    }
    for (i = 0; status == RECON_OK && objs != NULL && i < objs->via.map.size; i++) {
        status = read_object(meld, &(objs->via.map.ptr[i].key), &(objs->via.map.ptr[i].val));
    }
    return status;
}

recon_status recon_meld_open_io(const recon_io* io, recon_meld** out) {
    recon_meld* meld;
    unsigned char fixed[RECON_FIXED_HEADER];
    uint32_t size;
    size_t got, offset = 0;
    msgpack_unpack_return ret;
    recon_status status;
    if (out != NULL) {
        *out = NULL;
    }
    if (io == NULL || out == NULL || io->read_at == NULL) {
        return RECON_INVALID_ARGUMENT;
    }
    meld = (recon_meld*) calloc(1, sizeof (recon_meld));
    if (meld == NULL) {
        if (io->close != NULL) {
            io->close(io->context);
        }
        return RECON_OUT_OF_MEMORY;
    }
    meld->io = *io;
    msgpack_unpacked_init(&(meld->header));
    meld->reading = true;
    recon_meta_init(&(meld->meta), NULL);
    meld->meta.meld = meld;
    status = recon_io_read(io, 0, fixed, RECON_FIXED_HEADER, &got);
    if (status != RECON_OK) {
        return meld_close_free(meld, status);
    }
    /* 1.1.4 */
    if (got < RECON_FIXED_HEADER || memcmp(fixed, RECON_MELD_ID, RECON_ID_SIZE) != 0) {
        return meld_close_free(meld, RECON_WRONG_FILE_TYPE);
    }
    size = recon_get_u32(fixed + RECON_ID_SIZE);
    status = recon_io_read_alloc(io, RECON_FIXED_HEADER, size, &(meld->headerdata), &got);
    if (status != RECON_OK) {
        return meld_close_free(meld, status);
    }
    if (got < size) {
        return meld_close_free(meld, RECON_READ_ERROR);
    }
    ret = recon_unpack(&(meld->header), meld->headerdata, size, &offset);
    if (ret != MSGPACK_UNPACK_SUCCESS && ret != MSGPACK_UNPACK_EXTRA_BYTES) {
        return meld_close_free(meld, RECON_DESERIALIZATION_ERROR);
    }
    meld->datastart = RECON_FIXED_HEADER + (uint64_t) size;
    status = read_header(meld, &(meld->header.data));
    if (status != RECON_OK) {
        return meld_close_free(meld, status);
    }
    *out = meld;
    return RECON_OK;
}

recon_status recon_meld_open(const char* path, recon_meld** out) {
    recon_io io;
    recon_status status;
    if (out != NULL) {
        *out = NULL;
    }
    if (path == NULL || out == NULL) {
        return RECON_INVALID_ARGUMENT;
    }
    status = recon_io_file(path, false, &io);
    return status == RECON_OK ? recon_meld_open_io(&io, out) : status;
}

recon_status recon_meld_close(recon_meld* meld) {
    if (meld == NULL) {
        return RECON_OK;
    }
    /* Being written: the header rewritten with the offsets (crecon_meldwrite.c) */
    return meld_close_free(meld, meld->reading ? RECON_OK : recon_meld_finish(meld));
}

recon_status recon_meld_is_compressed(recon_meld* meld, bool* compressed) {
    if (meld == NULL || compressed == NULL) {
        return RECON_INVALID_ARGUMENT;
    }
    *compressed = meld->codec != RECON_CODEC_NONE;
    return RECON_OK;
}

recon_status recon_meld_codec(recon_meld* meld, recon_codec* codec) {
    if (meld == NULL || codec == NULL) {
        return RECON_INVALID_ARGUMENT;
    }
    *codec = meld->codec;
    return RECON_OK;
}

recon_status recon_meld_meta(recon_meld* meld, recon_meta** meta) {
    if (meld == NULL || meta == NULL) {
        return RECON_INVALID_ARGUMENT;
    }
    *meta = &(meld->meta);
    return RECON_OK;
}

/* BLOCKS */

/* A block's value, read and decoded on first use and kept: aliases share their signal's block */
static const char* block_key(const void* items, size_t i, size_t* length) {
    *length = sizeof (((recon_block*) NULL)->key);
    return (const char*) ((recon_block* const*) items)[i]->key;
}

/* Decompresses a block as the meld's codec says (7.1); raw is freed */
static recon_status decompress(recon_meld* meld, char* raw, size_t got, char** data, size_t* size) {
    recon_status status = RECON_OK;
    switch (meld->codec) {
        case RECON_CODEC_NONE:
            *data = raw;
            *size = got;
            return RECON_OK;
        case RECON_CODEC_GZIP:
            status = recon_gunzip(raw, got, data, size);
            break;
        case RECON_CODEC_BZIP2:
            status = recon_bunzip2(raw, got, data, size);
            break;
        default:
            status = RECON_UNSUPPORTED;
            break;
    }
    free(raw);
    return status;
}

static recon_status load_block(recon_meld* meld, const recon_block_ref* ref, recon_filter filter, const msgpack_object** value) {
    recon_block* block;
    char *raw, *data, *unshuffled;
    uint64_t key[3];
    ptrdiff_t found;
    size_t got, size, offset = 0;
    recon_status status;
    msgpack_unpack_return ret;
    /* A meld being written is not read back */
    if (!meld->reading) {
        return RECON_WRONG_MODE;
    }
    if (!ref->present) {
        return RECON_MISSING_DATA;
    }
    key[0] = ref->offset;
    key[1] = ref->length;
    /* The filter too: two variables naming one block with different filters decode it apart */
    key[2] = (uint64_t) filter;
    found = recon_index_find(&(meld->blockindex), meld->blocks, block_key, (const char*) key, sizeof key);
    if (found >= 0) {
        *value = &(meld->blocks[found]->unpacked.data);
        return RECON_OK;
    }
    /* A block lies after the header and within the file (1.3.3) */
    if (ref->offset < meld->datastart || ref->length > (uint64_t) SIZE_MAX || ref->offset > UINT64_MAX - ref->length) {
        return RECON_DESERIALIZATION_ERROR;
    }
    /* A codec or filter crecon cannot decode: refused, never read as something else (7.4, 7.5,
       7.7); a filter is only allowed with a codec named by a string (7.7) */
    if (!recon_supports_codec(meld->codec) || filter == RECON_FILTER_UNKNOWN) {
        return RECON_UNSUPPORTED;
    }
    if (filter == RECON_FILTER_SHUFFLE && !meld->shuffle) {
        return RECON_DESERIALIZATION_ERROR;
    }
    status = recon_io_read_alloc(&(meld->io), ref->offset, (size_t) ref->length, &raw, &got);
    if (status != RECON_OK) {
        return status;
    }
    if (got < ref->length) {
        free(raw);
        return RECON_DESERIALIZATION_ERROR;
    }
    status = decompress(meld, raw, got, &data, &size);
    if (status == RECON_OK && filter == RECON_FILTER_SHUFFLE) {
        status = recon_unshuffle(data, size, &unshuffled, &size);
        free(data);
        data = unshuffled;
    }
    if (status != RECON_OK) {
        return status;
    }
    if (!recon_grow((void**) &(meld->blocks), &(meld->ablocks), meld->nblocks, sizeof (recon_block*))
            || (block = (recon_block*) calloc(1, sizeof (recon_block))) == NULL) {
        free(data);
        return RECON_OUT_OF_MEMORY;
    }
    block->key[0] = ref->offset;
    block->key[1] = ref->length;
    block->key[2] = key[2];
    block->data = data;
    msgpack_unpacked_init(&(block->unpacked));
    ret = recon_unpack(&(block->unpacked), data, size, &offset);
    if (ret != MSGPACK_UNPACK_SUCCESS && ret != MSGPACK_UNPACK_EXTRA_BYTES) {
        msgpack_unpacked_destroy(&(block->unpacked));
        free(data);
        free(block);
        return RECON_DESERIALIZATION_ERROR;
    }
    meld->blocks[meld->nblocks++] = block;
    if (!recon_index_add(&(meld->blockindex), meld->blocks, block_key, meld->nblocks - 1)) {
        return RECON_OUT_OF_MEMORY;
    }
    *value = &(block->unpacked.data);
    return RECON_OK;
}

/* TABLES */

recon_status recon_meld_n_tables(recon_meld* meld, size_t* n) {
    if (meld == NULL || n == NULL) {
        return RECON_INVALID_ARGUMENT;
    }
    *n = meld->ntables;
    return RECON_OK;
}

recon_status recon_meld_get_table(recon_meld* meld, size_t index, recon_meld_table** table) {
    if (meld == NULL || table == NULL) {
        return RECON_INVALID_ARGUMENT;
    }
    if (index >= meld->ntables) {
        return RECON_NOT_FOUND;
    }
    *table = meld->tables[index];
    return RECON_OK;
}

recon_status recon_meld_find_table(recon_meld* meld, const char* name, recon_meld_table** table) {
    size_t i;
    if (meld == NULL || name == NULL || table == NULL) {
        return RECON_INVALID_ARGUMENT;
    }
    for (i = 0; i < meld->ntables; i++) {
        if (strcmp(meld->tables[i]->name, name) == 0) {
            *table = meld->tables[i];
            return RECON_OK;
        }
    }
    return RECON_NOT_FOUND;
}

recon_status recon_meld_table_name(recon_meld_table* table, const char** name) {
    if (table == NULL || name == NULL) {
        return RECON_INVALID_ARGUMENT;
    }
    *name = table->name;
    return RECON_OK;
}

recon_status recon_meld_table_meta(recon_meld_table* table, recon_meta** meta) {
    if (table == NULL || meta == NULL) {
        return RECON_INVALID_ARGUMENT;
    }
    *meta = &(table->meta);
    return RECON_OK;
}

recon_status recon_meld_table_n_variables(recon_meld_table* table, size_t* n) {
    if (table == NULL || n == NULL) {
        return RECON_INVALID_ARGUMENT;
    }
    *n = table->nvariables;
    return RECON_OK;
}

recon_status recon_meld_table_variable(recon_meld_table* table, size_t index, const char** name, const char** transform) {
    if (table == NULL) {
        return RECON_INVALID_ARGUMENT;
    }
    if (index >= table->nvariables) {
        return RECON_NOT_FOUND;
    }
    if (name != NULL) {
        *name = table->variables[index].name;
    }
    if (transform != NULL) {
        *transform = table->variables[index].transform;
    }
    return RECON_OK;
}


recon_status recon_meld_table_variable_meta(recon_meld_table* table, const char* name, recon_meta** meta) {
    recon_meld_variable* variable;
    recon_status status;
    if (table == NULL || name == NULL || meta == NULL) {
        return RECON_INVALID_ARGUMENT;
    }
    variable = recon_meld_find_variable(table, name);
    if (variable == NULL) {
        return RECON_NOT_FOUND;
    }
    status = recon_meta_get_or_make(&(variable->meta), NULL);
    if (status != RECON_OK) {
        return status;
    }
    variable->meta->meld = table->meld;
    /* vmeta indexed on first use, not searched for each variable */
    if (!table->vmetaindexed) {
        if (!recon_index_map(&(table->vmetaindex), &(table->vmeta))) {
            recon_index_free(&(table->vmetaindex));
            return RECON_OUT_OF_MEMORY;
        }
        table->vmetaindexed = true;
    }
    recon_meta_set_map(variable->meta, recon_index_map_find(&(table->vmetaindex), &(table->vmeta), name));
    *meta = variable->meta;
    return RECON_OK;
}

/* A variable's column: an array (5.3.4) */
static recon_status load_column(recon_meld_table* table, const recon_meld_variable* variable, const msgpack_object_array** array) {
    const msgpack_object* value;
    recon_status status = load_block(table->meld, &(variable->block), variable->filter, &value);
    if (status != RECON_OK) {
        return status;
    }
    if (value->type != MSGPACK_OBJECT_ARRAY) {
        return RECON_DESERIALIZATION_ERROR;
    }
    *array = &(value->via.array);
    return RECON_OK;
}

recon_status recon_meld_table_n_rows(recon_meld_table* table, size_t* n) {
    const msgpack_object_array* array;
    size_t i;
    recon_status status;
    if (table == NULL || n == NULL) {
        return RECON_INVALID_ARGUMENT;
    }
    /* A variable with a filter crecon does not know is left out: only its own data is unreadable
       (7.7) */
    for (i = 0; i < table->nvariables; i++) {
        if (table->variables[i].block.present && table->variables[i].filter != RECON_FILTER_UNKNOWN) {
            status = load_column(table, &(table->variables[i]), &array);
            if (status != RECON_OK) {
                return status;
            }
            *n = array->size;
            return RECON_OK;
        }
    }
    *n = 0;
    return RECON_OK;
}

/* Checks a column read (the variable, its data and room for it) and sets up the column */
static recon_status begin_read(recon_meld_table* table, const char* name, const void* values, size_t capacity, size_t* n,
        recon_column* c, recon_transform* t) {
    recon_meld_variable* variable;
    const msgpack_object_array* array;
    size_t rows;
    recon_status status;
    if (table == NULL || name == NULL || n == NULL || (values == NULL && capacity > 0)) {
        return RECON_INVALID_ARGUMENT;
    }
    variable = recon_meld_find_variable(table, name);
    if (variable == NULL) {
        return RECON_NOT_FOUND;
    }
    status = recon_transform_parse(variable->transform, t);
    if (status == RECON_OK) {
        status = load_column(table, variable, &array);
    }
    if (status == RECON_OK) {
        status = recon_meld_table_n_rows(table, &rows);
    }
    if (status != RECON_OK) {
        return status;
    }
    /* A table's columns have one length (5.3.4) */
    if (array->size != rows) {
        return RECON_DESERIALIZATION_ERROR;
    }
    c->rows = NULL;
    c->column = 0;
    c->array = array;
    c->n = array->size;
    *n = array->size;
    return array->size > capacity ? RECON_BUFFER_TOO_SMALL : RECON_OK;
}

#define RECON_READ_COLUMN(type, reader) \
    recon_status recon_meld_table_read_##type(recon_meld_table* table, const char* variable, reader* values, size_t capacity, size_t* n) { \
        recon_column c; \
        recon_transform t; \
        recon_status status = begin_read(table, variable, values, capacity, n, &c, &t); \
        if (status == RECON_OK) { \
            recon_column_read_##type(&c, &t, values); \
        } \
        return status; \
    }

RECON_READ_COLUMN(double, double)
RECON_READ_COLUMN(float, float)
RECON_READ_COLUMN(int64, int64_t)
RECON_READ_COLUMN(bool, bool)
RECON_READ_COLUMN(value, msgpack_object)

recon_status recon_meld_table_column_type(recon_meld_table* table, const char* variable, recon_column_type* type) {
    recon_column c;
    recon_transform t;
    size_t n;
    recon_status status;
    if (type == NULL) {
        return RECON_INVALID_ARGUMENT;
    }
    status = begin_read(table, variable, NULL, 0, &n, &c, &t);
    if (status != RECON_OK && status != RECON_BUFFER_TOO_SMALL) {
        return status;
    }
    *type = recon_column_type_of(&c, &t);
    return RECON_OK;
}

/* OBJECTS */

recon_status recon_meld_n_objects(recon_meld* meld, size_t* n) {
    if (meld == NULL || n == NULL) {
        return RECON_INVALID_ARGUMENT;
    }
    *n = meld->nobjects;
    return RECON_OK;
}

recon_status recon_meld_get_object(recon_meld* meld, size_t index, recon_meld_object** object) {
    if (meld == NULL || object == NULL) {
        return RECON_INVALID_ARGUMENT;
    }
    if (index >= meld->nobjects) {
        return RECON_NOT_FOUND;
    }
    *object = meld->objects[index];
    return RECON_OK;
}

recon_status recon_meld_find_object(recon_meld* meld, const char* name, recon_meld_object** object) {
    size_t i;
    if (meld == NULL || name == NULL || object == NULL) {
        return RECON_INVALID_ARGUMENT;
    }
    for (i = 0; i < meld->nobjects; i++) {
        if (strcmp(meld->objects[i]->name, name) == 0) {
            *object = meld->objects[i];
            return RECON_OK;
        }
    }
    return RECON_NOT_FOUND;
}

recon_status recon_meld_object_name(recon_meld_object* object, const char** name) {
    if (object == NULL || name == NULL) {
        return RECON_INVALID_ARGUMENT;
    }
    *name = object->name;
    return RECON_OK;
}

recon_status recon_meld_object_meta(recon_meld_object* object, recon_meta** meta) {
    if (object == NULL || meta == NULL) {
        return RECON_INVALID_ARGUMENT;
    }
    *meta = &(object->meta);
    return RECON_OK;
}

/* An object's fields: a map (5.4) */
static recon_status load_fields(recon_meld_object* object, const msgpack_object_map** map) {
    const msgpack_object* value;
    recon_status status;
    if (object == NULL) {
        return RECON_INVALID_ARGUMENT;
    }
    status = load_block(object->meld, &(object->block), RECON_FILTER_NONE, &value);
    if (status != RECON_OK) {
        return status;
    }
    if (value->type != MSGPACK_OBJECT_MAP) {
        return RECON_DESERIALIZATION_ERROR;
    }
    *map = &(value->via.map);
    return RECON_OK;
}

recon_status recon_meld_object_n_fields(recon_meld_object* object, size_t* n) {
    const msgpack_object_map* map;
    recon_status status = load_fields(object, &map);
    if (status == RECON_OK) {
        if (n == NULL) {
            return RECON_INVALID_ARGUMENT;
        }
        *n = map->size;
    }
    return status;
}

recon_status recon_meld_object_field(recon_meld_object* object, size_t index, const char** name, size_t* name_length, msgpack_object* value) {
    const msgpack_object_map* map;
    const msgpack_object* key;
    recon_status status = load_fields(object, &map);
    if (status != RECON_OK) {
        return status;
    }
    if (index >= map->size) {
        return RECON_NOT_FOUND;
    }
    key = &(map->ptr[index].key);
    if (name != NULL) {
        *name = key->type == MSGPACK_OBJECT_STR ? key->via.str.ptr : NULL;
    }
    if (name_length != NULL) {
        *name_length = key->type == MSGPACK_OBJECT_STR ? key->via.str.size : 0;
    }
    if (value != NULL) {
        *value = map->ptr[index].val;
    }
    return RECON_OK;
}

recon_status recon_meld_object_find_field(recon_meld_object* object, const char* name, msgpack_object* value) {
    const msgpack_object_map* map;
    uint32_t i;
    recon_status status = load_fields(object, &map);
    if (status != RECON_OK) {
        return status;
    }
    if (name == NULL || value == NULL) {
        return RECON_INVALID_ARGUMENT;
    }
    for (i = 0; i < map->size; i++) {
        if (recon_key_is(&(map->ptr[i].key), name)) {
            *value = map->ptr[i].val;
            return RECON_OK;
        }
    }
    return RECON_NOT_FOUND;
}
