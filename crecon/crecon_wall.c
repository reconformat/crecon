/*
 * Wall files: open, create, finalize, flush and close, the header and entries (SPEC.md "Wall Format")
 *
 * Copyright (c) 2014-2015 CyDesign Limited
 * Copyright (c) 2026 CAE Tech Limited
 * SPDX-License-Identifier: MIT
 */
#include "crecon_impl.h"

#define RECON_WALL_ID "recon:wall:v01"
#define RECON_WALL_ID_SIZE 14
#define RECON_FIXED_HEADER 18
/* Complete entries are written once this much is buffered */
#define RECON_FLUSH_SIZE ((size_t) 1 << 16)

static void wall_free(recon_wall* wall) {
    size_t i;
    for (i = 0; i < wall->ntables; i++) {
        recon_wall_table_free(wall->tables[i]);
    }
    free(wall->tables);
    for (i = 0; i < wall->nobjects; i++) {
        recon_wall_object_free(wall->objects[i]);
    }
    free(wall->objects);
    recon_meta_destroy(&(wall->meta));
    msgpack_sbuffer_destroy(&(wall->buffer));
    for (i = 0; i < wall->nentries; i++) {
        msgpack_unpacked_destroy(&(wall->entries[i].unpacked));
        free(wall->entries[i].data);
    }
    free(wall->entries);
    msgpack_unpacked_destroy(&(wall->header));
    free(wall->headerdata);
    free(wall);
}

static recon_status wall_new(const recon_io* io, bool reading, recon_wall** out) {
    recon_wall* wall = (recon_wall*) calloc(1, sizeof (recon_wall));
    if (wall == NULL) {
        return RECON_OUT_OF_MEMORY;
    }
    wall->io = *io;
    wall->reading = reading;
    msgpack_sbuffer_init(&(wall->buffer));
    msgpack_packer_init(&(wall->pk), &(wall->buffer), msgpack_sbuffer_write);
    msgpack_unpacked_init(&(wall->header));
    recon_meta_init(&(wall->meta), wall);
    *out = wall;
    return RECON_OK;
}

/* Closes the io and frees the wall: the status, or the close's error if that is all that failed */
static recon_status wall_close_free(recon_wall* wall, recon_status status) {
    if (wall->io.close != NULL && wall->io.close(wall->io.context) != 0 && status == RECON_OK) {
        status = wall->reading ? RECON_READ_ERROR : RECON_WRITE_ERROR;
    }
    wall_free(wall);
    return status;
}

bool recon_wall_name_taken(const recon_wall* wall, const char* name) {
    size_t i;
    for (i = 0; i < wall->ntables; i++) {
        if (strcmp(name, wall->tables[i]->name) == 0) {
            return true;
        }
    }
    for (i = 0; i < wall->nobjects; i++) {
        if (strcmp(name, wall->objects[i]->name) == 0) {
            return true;
        }
    }
    return false;
}

recon_status recon_wall_can_declare(recon_wall* wall) {
    if (wall == NULL) {
        return RECON_INVALID_ARGUMENT;
    }
    if (wall->reading) {
        return RECON_WRONG_MODE;
    }
    return wall->finalized ? RECON_ALREADY_FINALIZED : RECON_OK;
}

/* READING THE HEADER */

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

static recon_status read_table(recon_wall* wall, const msgpack_object* key, const msgpack_object* value) {
    const msgpack_object *sigs, *als, *alias, *base, *transform;
    recon_wall_table* table;
    char *name, *aliasname, *basename, *transformstring;
    uint32_t i;
    recon_status status;
    if (value->type != MSGPACK_OBJECT_MAP) {
        return RECON_DESERIALIZATION_ERROR;
    }
    sigs = recon_map_find(value, "sigs");
    if (sigs != NULL && sigs->type != MSGPACK_OBJECT_ARRAY && sigs->type != MSGPACK_OBJECT_NIL) {
        return RECON_DESERIALIZATION_ERROR;
    }
    status = header_map(value, "als", &als);
    if (status != RECON_OK) {
        return status;
    }
    name = recon_str_copy(key);
    if (name == NULL) {
        return RECON_DESERIALIZATION_ERROR;
    }
    status = recon_wall_table_new(wall, name, &table);
    free(name);
    if (status != RECON_OK) {
        return status;
    }
    for (i = 0; sigs != NULL && sigs->type == MSGPACK_OBJECT_ARRAY && i < sigs->via.array.size; i++) {
        name = recon_str_copy(&(sigs->via.array.ptr[i]));
        if (name == NULL) {
            return RECON_DESERIALIZATION_ERROR;
        }
        status = recon_wall_table_add_signal_unchecked(table, name);
        free(name);
        if (status != RECON_OK) {
            return status;
        }
    }
    for (i = 0; als != NULL && i < als->via.map.size; i++) {
        alias = &(als->via.map.ptr[i].val);
        if (alias->type != MSGPACK_OBJECT_MAP) {
            return RECON_DESERIALIZATION_ERROR;
        }
        base = recon_map_find(alias, "s");
        transform = recon_map_find(alias, "t");
        if (transform != NULL && transform->type != MSGPACK_OBJECT_STR && transform->type != MSGPACK_OBJECT_NIL) {
            return RECON_DESERIALIZATION_ERROR;
        }
        aliasname = recon_str_copy(&(als->via.map.ptr[i].key));
        basename = recon_str_copy(base);
        transformstring = recon_str_copy(transform);
        status = aliasname == NULL || basename == NULL ? RECON_DESERIALIZATION_ERROR
                /* An alias of something not a signal is unavailable (5.2.1); an invalid transform
                 * is kept, and refused when the alias is read (8.3) */
                : recon_wall_table_add_alias_unchecked(table, aliasname, basename, transformstring);
        free(aliasname);
        free(basename);
        free(transformstring);
        if (status != RECON_OK) {
            return status;
        }
    }
    recon_meta_set_map(&(table->meta), recon_map_find(value, "tmeta"));
    if (recon_map_find(value, "vmeta") != NULL) {
        table->vmeta = *recon_map_find(value, "vmeta");
    }
    return RECON_OK;
}

static recon_status read_header(recon_wall* wall, const msgpack_object* root) {
    const msgpack_object *tabs, *objs;
    recon_wall_object* object;
    char* name;
    uint32_t i;
    recon_status status;
    if (root->type != MSGPACK_OBJECT_MAP) {
        return RECON_DESERIALIZATION_ERROR;
    }
    recon_meta_set_map(&(wall->meta), recon_map_find(root, "fmeta"));
    status = header_map(root, "tabs", &tabs);
    if (status == RECON_OK) {
        status = header_map(root, "objs", &objs);
    }
    for (i = 0; status == RECON_OK && tabs != NULL && i < tabs->via.map.size; i++) {
        status = read_table(wall, &(tabs->via.map.ptr[i].key), &(tabs->via.map.ptr[i].val));
    }
    for (i = 0; status == RECON_OK && objs != NULL && i < objs->via.map.size; i++) {
        name = recon_str_copy(&(objs->via.map.ptr[i].key));
        if (name == NULL) {
            return RECON_DESERIALIZATION_ERROR;
        }
        status = recon_wall_object_new(wall, name, &object);
        free(name);
        if (status == RECON_OK) {
            /* An object's value is its metadata */
            recon_meta_set_map(&(object->meta), &(objs->via.map.ptr[i].val));
        }
    }
    return status;
}

recon_status recon_wall_open_io(const recon_io* io, recon_wall** out) {
    recon_wall* wall;
    recon_status status;
    unsigned char fixed[RECON_FIXED_HEADER];
    uint32_t size;
    size_t got, offset = 0;
    msgpack_unpack_return ret;
    if (out != NULL) {
        *out = NULL;
    }
    if (io == NULL || out == NULL || io->read_at == NULL) {
        return RECON_INVALID_ARGUMENT;
    }
    status = wall_new(io, true, &wall);
    if (status != RECON_OK) {
        if (io->close != NULL) {
            io->close(io->context);
        }
        return status;
    }
    status = recon_io_read(io, 0, fixed, RECON_FIXED_HEADER, &got);
    if (status != RECON_OK) {
        return wall_close_free(wall, status);
    }
    if (got < RECON_FIXED_HEADER || memcmp(fixed, RECON_WALL_ID, RECON_WALL_ID_SIZE) != 0) {
        return wall_close_free(wall, RECON_WRONG_FILE_TYPE);
    }
    size = recon_get_u32(fixed + RECON_WALL_ID_SIZE);
    status = recon_io_read_alloc(io, RECON_FIXED_HEADER, size, &(wall->headerdata), &got);
    if (status != RECON_OK) {
        return wall_close_free(wall, status);
    }
    /* The header must lie within the file (1.1) */
    if (got < size) {
        return wall_close_free(wall, RECON_READ_ERROR);
    }
    ret = msgpack_unpack_next(&(wall->header), wall->headerdata, size, &offset);
    if (ret != MSGPACK_UNPACK_SUCCESS && ret != MSGPACK_UNPACK_EXTRA_BYTES) {
        return wall_close_free(wall, RECON_DESERIALIZATION_ERROR);
    }
    wall->haveheader = true;
    wall->datastart = RECON_FIXED_HEADER + (uint64_t) size;
    status = read_header(wall, &(wall->header.data));
    if (status != RECON_OK) {
        return wall_close_free(wall, status);
    }
    wall->finalized = true;
    *out = wall;
    return RECON_OK;
}

recon_status recon_wall_open(const char* path, recon_wall** out) {
    recon_io io;
    recon_status status;
    if (out != NULL) {
        *out = NULL;
    }
    if (path == NULL || out == NULL) {
        return RECON_INVALID_ARGUMENT;
    }
    status = recon_io_file(path, false, &io);
    return status == RECON_OK ? recon_wall_open_io(&io, out) : status;
}

/* READING ENTRIES */

/* Whether an entry is usable (5.1): a map whose rows have one value per signal and whose field
 * entries are maps; other keys are ignored (5.1.4) */
static bool entry_is_valid(const recon_wall* wall, const msgpack_object* entry) {
    uint32_t i;
    size_t t;
    const msgpack_object_kv* kv;
    if (entry->type != MSGPACK_OBJECT_MAP) {
        return false;
    }
    for (i = 0; i < entry->via.map.size; i++) {
        kv = &(entry->via.map.ptr[i]);
        for (t = 0; t < wall->ntables; t++) {
            if (recon_key_is(&(kv->key), wall->tables[t]->name)
                    && (kv->val.type != MSGPACK_OBJECT_ARRAY || kv->val.via.array.size != wall->tables[t]->nsignals)) {
                return false;
            }
        }
        for (t = 0; t < wall->nobjects; t++) {
            if (recon_key_is(&(kv->key), wall->objects[t]->name) && kv->val.type != MSGPACK_OBJECT_MAP) {
                return false;
            }
        }
    }
    return true;
}

/* Files an entry's rows with their tables and field entries with their objects */
static recon_status index_entry(recon_wall* wall, const msgpack_object* entry) {
    uint32_t i;
    size_t t;
    const msgpack_object_kv* kv;
    recon_wall_table* table;
    recon_wall_object* object;
    for (i = 0; i < entry->via.map.size; i++) {
        kv = &(entry->via.map.ptr[i]);
        for (t = 0; t < wall->ntables; t++) {
            table = wall->tables[t];
            if (recon_key_is(&(kv->key), table->name)) {
                if (!recon_grow((void**) &(table->rows), &(table->arows), table->nrows, sizeof (const msgpack_object_array*))) {
                    return RECON_OUT_OF_MEMORY;
                }
                table->rows[table->nrows++] = &(kv->val.via.array);
                break;
            }
        }
        for (t = 0; t < wall->nobjects; t++) {
            object = wall->objects[t];
            if (recon_key_is(&(kv->key), object->name)) {
                if (!recon_grow((void**) &(object->entries), &(object->aentries), object->nentries, sizeof (const msgpack_object_map*))) {
                    return RECON_OUT_OF_MEMORY;
                }
                object->entries[object->nentries++] = &(kv->val.via.map);
                break;
            }
        }
    }
    return RECON_OK;
}

recon_status recon_wall_load(recon_wall* wall) {
    unsigned char length[4];
    uint64_t position;
    uint32_t n;
    size_t got, offset;
    char* data;
    recon_entry* entry;
    recon_status status;
    msgpack_unpack_return ret;
    if (!wall->reading) {
        return RECON_WRONG_MODE;
    }
    if (wall->loaded) {
        return RECON_OK;
    }
    position = wall->datastart;
    for (;;) {
        status = recon_io_read(&(wall->io), position, length, 4, &got);
        if (status != RECON_OK) {
            return status;
        }
        if (got == 0) {
            break;
        }
        /* An incomplete length or entry ends the file (9.1) */
        if (got < 4) {
            wall->truncated = true;
            break;
        }
        n = recon_get_u32(length);
        status = recon_io_read_alloc(&(wall->io), position + 4, n, &data, &got);
        if (status != RECON_OK) {
            return status;
        }
        if (got < n) {
            free(data);
            wall->truncated = true;
            break;
        }
        if (!recon_grow((void**) &(wall->entries), &(wall->aentries), wall->nentries, sizeof (recon_entry))) {
            free(data);
            return RECON_OUT_OF_MEMORY;
        }
        entry = &(wall->entries[wall->nentries]);
        entry->data = data;
        msgpack_unpacked_init(&(entry->unpacked));
        offset = 0;
        ret = msgpack_unpack_next(&(entry->unpacked), data, n, &offset);
        /* An entry that is not exactly one usable value ends the file too (9.2) */
        if (ret != MSGPACK_UNPACK_SUCCESS || offset != n || !entry_is_valid(wall, &(entry->unpacked.data))) {
            msgpack_unpacked_destroy(&(entry->unpacked));
            free(data);
            wall->truncated = true;
            wall->corrupt = true;
            break;
        }
        wall->nentries++;
        status = index_entry(wall, &(entry->unpacked.data));
        if (status != RECON_OK) {
            return status;
        }
        position += 4 + (uint64_t) n;
    }
    wall->loaded = true;
    return RECON_OK;
}

recon_status recon_wall_is_truncated(recon_wall* wall, bool* truncated, bool* corrupt) {
    recon_status status;
    if (wall == NULL || truncated == NULL) {
        return RECON_INVALID_ARGUMENT;
    }
    status = recon_wall_load(wall);
    if (status != RECON_OK) {
        return status;
    }
    *truncated = wall->truncated;
    if (corrupt != NULL) {
        *corrupt = wall->corrupt;
    }
    return RECON_OK;
}

/* WRITING */

recon_status recon_wall_create_io(const recon_io* io, recon_wall** out) {
    if (out != NULL) {
        *out = NULL;
    }
    if (io == NULL || out == NULL || io->write_at == NULL) {
        return RECON_INVALID_ARGUMENT;
    }
    return wall_new(io, false, out);
}

recon_status recon_wall_create(const char* path, recon_wall** out) {
    recon_io io;
    recon_status status;
    if (out != NULL) {
        *out = NULL;
    }
    if (path == NULL || out == NULL) {
        return RECON_INVALID_ARGUMENT;
    }
    status = recon_io_file(path, true, &io);
    if (status != RECON_OK) {
        return status;
    }
    status = recon_wall_create_io(&io, out);
    if (status != RECON_OK) {
        io.close(io.context);
    }
    return status;
}

static void pack_header(msgpack_packer* pk, const recon_wall* wall) {
    size_t i, j, n;
    const recon_wall_table* table;
    /* Metadata maps are written even when empty, for older readers */
    msgpack_pack_map(pk, 3);
    recon_pack_string(pk, "fmeta");
    recon_meta_pack(pk, &(wall->meta));
    recon_pack_string(pk, "tabs");
    msgpack_pack_map(pk, wall->ntables);
    for (i = 0; i < wall->ntables; i++) {
        table = wall->tables[i];
        recon_pack_string(pk, table->name);
        msgpack_pack_map(pk, 4);
        recon_pack_string(pk, "tmeta");
        recon_meta_pack(pk, &(table->meta));
        recon_pack_string(pk, "sigs");
        msgpack_pack_array(pk, table->nsignals);
        for (j = 0; j < table->nsignals; j++) {
            recon_pack_string(pk, table->signals[j].name);
        }
        recon_pack_string(pk, "als");
        msgpack_pack_map(pk, table->naliases);
        for (j = 0; j < table->naliases; j++) {
            recon_pack_string(pk, table->aliases[j].name);
            /* No transform is no "t" (CLARIFICATIONS 8.1) */
            msgpack_pack_map(pk, table->aliases[j].transform == NULL ? 1 : 2);
            recon_pack_string(pk, "s");
            recon_pack_string(pk, table->aliases[j].signal);
            if (table->aliases[j].transform != NULL) {
                recon_pack_string(pk, "t");
                recon_pack_string(pk, table->aliases[j].transform);
            }
        }
        /* Only variables with metadata */
        recon_pack_string(pk, "vmeta");
        n = 0;
        for (j = 0; j < table->nsignals; j++) {
            n += table->signals[j].meta != NULL && table->signals[j].meta->n > 0;
        }
        for (j = 0; j < table->naliases; j++) {
            n += table->aliases[j].meta != NULL && table->aliases[j].meta->n > 0;
        }
        msgpack_pack_map(pk, n);
        for (j = 0; j < table->nsignals; j++) {
            if (table->signals[j].meta != NULL && table->signals[j].meta->n > 0) {
                recon_pack_string(pk, table->signals[j].name);
                recon_meta_pack(pk, table->signals[j].meta);
            }
        }
        for (j = 0; j < table->naliases; j++) {
            if (table->aliases[j].meta != NULL && table->aliases[j].meta->n > 0) {
                recon_pack_string(pk, table->aliases[j].name);
                recon_meta_pack(pk, table->aliases[j].meta);
            }
        }
    }
    recon_pack_string(pk, "objs");
    msgpack_pack_map(pk, wall->nobjects);
    for (i = 0; i < wall->nobjects; i++) {
        recon_pack_string(pk, wall->objects[i]->name);
        recon_meta_pack(pk, &(wall->objects[i]->meta));
    }
}

recon_status recon_wall_finalize(recon_wall* wall) {
    msgpack_sbuffer sbuf;
    msgpack_packer pk;
    recon_status status = RECON_OK;
    char fixed[RECON_FIXED_HEADER];
    if (wall == NULL) {
        return RECON_INVALID_ARGUMENT;
    }
    if (wall->reading) {
        return RECON_WRONG_MODE;
    }
    if (wall->finalized) {
        return RECON_OK;
    }
    msgpack_sbuffer_init(&sbuf);
    msgpack_packer_init(&pk, &sbuf, msgpack_sbuffer_write);
    pack_header(&pk, wall);
    if (sbuf.size > UINT32_MAX) {
        status = RECON_SERIALIZATION_ERROR;
    } else {
        memcpy(fixed, RECON_WALL_ID, RECON_WALL_ID_SIZE);
        recon_put_u32((uint32_t) sbuf.size, fixed + RECON_WALL_ID_SIZE);
        if (wall->io.write_at(wall->io.context, 0, fixed, RECON_FIXED_HEADER) != 0
                || wall->io.write_at(wall->io.context, RECON_FIXED_HEADER, sbuf.data, sbuf.size) != 0) {
            status = RECON_WRITE_ERROR;
        } else {
            wall->written = RECON_FIXED_HEADER + (uint64_t) sbuf.size;
            wall->finalized = true;
        }
    }
    msgpack_sbuffer_destroy(&sbuf);
    return status;
}

recon_status recon_wall_begin_entry(recon_wall* wall) {
    static const char placeholder[4] = {0, 0, 0, 0};
    recon_status status = recon_wall_finalize(wall);
    if (status != RECON_OK) {
        return status;
    }
    wall->entrystart = wall->buffer.size;
    msgpack_sbuffer_write(&(wall->buffer), placeholder, 4);
    return RECON_OK;
}

recon_status recon_wall_end_entry(recon_wall* wall) {
    size_t length = wall->buffer.size - wall->entrystart - 4;
    if (length > UINT32_MAX) {
        wall->buffer.size = wall->entrystart;
        return RECON_SERIALIZATION_ERROR;
    }
    recon_put_u32((uint32_t) length, wall->buffer.data + wall->entrystart);
    wall->entrystart = wall->buffer.size;
    return wall->buffer.size >= RECON_FLUSH_SIZE ? recon_wall_flush(wall) : RECON_OK;
}

recon_status recon_wall_flush(recon_wall* wall) {
    size_t size;
    recon_status status = recon_wall_finalize(wall);
    if (status != RECON_OK) {
        return status;
    }
    /* Only complete entries are written: a row being written stays in the buffer */
    size = wall->rowtable != NULL ? wall->entrystart : wall->buffer.size;
    if (size == 0) {
        return RECON_OK;
    }
    if (wall->io.write_at(wall->io.context, wall->written, wall->buffer.data, size) != 0) {
        return RECON_WRITE_ERROR;
    }
    wall->written += size;
    memmove(wall->buffer.data, wall->buffer.data + size, wall->buffer.size - size);
    wall->buffer.size -= size;
    wall->entrystart -= size < wall->entrystart ? size : wall->entrystart;
    return RECON_OK;
}

recon_status recon_wall_close(recon_wall* wall) {
    recon_status status = RECON_OK;
    if (wall == NULL) {
        return RECON_OK;
    }
    if (!wall->reading) {
        /* An entry not ended is dropped, and said so */
        if (wall->rowtable != NULL) {
            wall->buffer.size = wall->entrystart;
            wall->rowtable = NULL;
            status = RECON_INCOMPLETE_ROW;
        }
        if (wall->fieldobject != NULL) {
            status = RECON_INCOMPLETE_FIELD;
        }
        if (recon_wall_flush(wall) != RECON_OK && status == RECON_OK) {
            status = RECON_WRITE_ERROR;
        }
    }
    return wall_close_free(wall, status);
}

/* TABLES AND OBJECTS OF THE WALL */

recon_status recon_wall_meta(recon_wall* wall, recon_meta** meta) {
    if (wall == NULL || meta == NULL) {
        return RECON_INVALID_ARGUMENT;
    }
    *meta = &(wall->meta);
    return RECON_OK;
}

recon_status recon_wall_n_tables(recon_wall* wall, size_t* n) {
    if (wall == NULL || n == NULL) {
        return RECON_INVALID_ARGUMENT;
    }
    *n = wall->ntables;
    return RECON_OK;
}

recon_status recon_wall_get_table(recon_wall* wall, size_t index, recon_wall_table** table) {
    if (wall == NULL || table == NULL) {
        return RECON_INVALID_ARGUMENT;
    }
    if (index >= wall->ntables) {
        return RECON_NOT_FOUND;
    }
    *table = wall->tables[index];
    return RECON_OK;
}

recon_status recon_wall_find_table(recon_wall* wall, const char* name, recon_wall_table** table) {
    size_t i;
    if (wall == NULL || name == NULL || table == NULL) {
        return RECON_INVALID_ARGUMENT;
    }
    for (i = 0; i < wall->ntables; i++) {
        if (strcmp(wall->tables[i]->name, name) == 0) {
            *table = wall->tables[i];
            return RECON_OK;
        }
    }
    return RECON_NOT_FOUND;
}

recon_status recon_wall_n_objects(recon_wall* wall, size_t* n) {
    if (wall == NULL || n == NULL) {
        return RECON_INVALID_ARGUMENT;
    }
    *n = wall->nobjects;
    return RECON_OK;
}

recon_status recon_wall_get_object(recon_wall* wall, size_t index, recon_wall_object** object) {
    if (wall == NULL || object == NULL) {
        return RECON_INVALID_ARGUMENT;
    }
    if (index >= wall->nobjects) {
        return RECON_NOT_FOUND;
    }
    *object = wall->objects[index];
    return RECON_OK;
}

recon_status recon_wall_find_object(recon_wall* wall, const char* name, recon_wall_object** object) {
    size_t i;
    if (wall == NULL || name == NULL || object == NULL) {
        return RECON_INVALID_ARGUMENT;
    }
    for (i = 0; i < wall->nobjects; i++) {
        if (strcmp(wall->objects[i]->name, name) == 0) {
            *object = wall->objects[i];
            return RECON_OK;
        }
    }
    return RECON_NOT_FOUND;
}
