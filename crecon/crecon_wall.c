#include "crecon_impl.h"

/* Frees the wall and everything it owns, closing the file if it is open */
static void wall_free(wall_file* wall) {
    size_t i;
    if (wall->fp != NULL) {
        fclose(wall->fp);
        wall->fp = NULL;
    }
    if (wall->packer != NULL) {
        msgpack_packer_free(wall->packer);
    }
    if (wall->buffer != NULL) {
        msgpack_sbuffer_free(wall->buffer);
    }
    for (i = 0; i < wall->ndefinedtables; i++) {
        recon_wall_free_table(&(wall->tables[i]));
    }
    free(wall->tables);
    for (i = 0; i < wall->ndefinedobjects; i++) {
        recon_wall_free_object(&(wall->objects[i]));
    }
    free(wall->objects);
    recon_meta_builder_free(wall->meta);
    if (wall->rows != NULL) {
        recon_wall_row_buffer_destroy(wall->rows);
        free(wall->rows);
    }
    if (wall->header != NULL) {
        msgpack_unpacked_destroy(wall->header);
        free(wall->header);
    }
    free(wall->headerdata);
    free(wall);
}

/* A header map's value for a key that must be a map: NULL when absent or nil */
static recon_status header_map(const msgpack_object* parent, const char* key, const msgpack_object** out) {
    const msgpack_object* v = recon_util_map_find(parent, key);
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

static recon_status read_table(wall_file* wall, const msgpack_object* key, const msgpack_object* value) {
    const msgpack_object* sigs;
    const msgpack_object* als;
    const msgpack_object* alias;
    const msgpack_object* base;
    const msgpack_object* transform;
    recon_wall_table handle;
    wall_table* table;
    char *name, *aliasname, *basename, *transformstring;
    uint32_t i, nsignals = 0;
    recon_status status;
    if (value->type != MSGPACK_OBJECT_MAP) {
        return RECON_DESERIALIZATION_ERROR;
    }
    name = recon_util_str_copy(key);
    if (name == NULL) {
        return RECON_DESERIALIZATION_ERROR;
    }
    sigs = recon_util_map_find(value, "sigs");
    if (sigs != NULL && sigs->type == MSGPACK_OBJECT_ARRAY) {
        nsignals = sigs->via.array.size;
    } else if (sigs != NULL && sigs->type != MSGPACK_OBJECT_NIL) {
        free(name);
        return RECON_DESERIALIZATION_ERROR;
    }
    status = header_map(value, "als", &als);
    if (status != RECON_OK) {
        free(name);
        return status;
    }
    status = recon_wall_add_table(wall, name, (int) nsignals, als == NULL ? 0 : (int) als->via.map.size, &handle);
    free(name);
    if (status != RECON_OK) {
        return status;
    }
    table = (wall_table*) handle;
    for (i = 0; i < nsignals; i++) {
        name = recon_util_str_copy(&(sigs->via.array.ptr[i]));
        if (name == NULL) {
            return RECON_DESERIALIZATION_ERROR;
        }
        status = recon_wall_table_add_signal(handle, name);
        free(name);
        if (status != RECON_OK) {
            return status;
        }
    }
    for (i = 0; als != NULL && i < als->via.map.size; i++) {
        alias = &(als->via.map.ptr[i].val);
        base = recon_util_map_find(alias, "s");
        transform = recon_util_map_find(alias, "t");
        aliasname = recon_util_str_copy(&(als->via.map.ptr[i].key));
        basename = recon_util_str_copy(base);
        transformstring = recon_util_str_copy(transform);
        if (aliasname == NULL || alias->type != MSGPACK_OBJECT_MAP || basename == NULL
                || (transform != NULL && transform->type != MSGPACK_OBJECT_STR && transform->type != MSGPACK_OBJECT_NIL)) {
            free(aliasname);
            free(basename);
            free(transformstring);
            return RECON_DESERIALIZATION_ERROR;
        }
        /* An alias of something that is not a signal is unavailable (5.2.1); an invalid transform
         * is kept, and refused when the alias is read (8.3) */
        status = recon_wall_table_add_alias_unchecked(handle, aliasname, basename, transformstring);
        free(aliasname);
        free(basename);
        free(transformstring);
        if (status != RECON_OK) {
            return status;
        }
    }
    table->naliases = table->ndefinedaliases;
    table->readmeta = recon_meta_read(recon_util_map_find(value, "tmeta"));
    table->readvmeta = recon_meta_read(recon_util_map_find(value, "vmeta"));
    return RECON_OK;
}

static recon_status read_header(wall_file* wall, const msgpack_object* root) {
    const msgpack_object* tabs;
    const msgpack_object* objs;
    recon_wall_object handle;
    wall_object* object;
    char* name;
    uint32_t i;
    recon_status status;
    if (root->type != MSGPACK_OBJECT_MAP) {
        return RECON_DESERIALIZATION_ERROR;
    }
    wall->readmeta = recon_meta_read(recon_util_map_find(root, "fmeta"));
    status = header_map(root, "tabs", &tabs);
    if (status != RECON_OK) {
        return status;
    }
    status = header_map(root, "objs", &objs);
    if (status != RECON_OK) {
        return status;
    }
    wall->ntables = tabs == NULL ? 0 : tabs->via.map.size;
    wall->nobjects = objs == NULL ? 0 : objs->via.map.size;
    wall->tables = (wall_table*) calloc(wall->ntables + 1, sizeof (wall_table));
    wall->objects = (wall_object*) calloc(wall->nobjects + 1, sizeof (wall_object));
    if (wall->tables == NULL || wall->objects == NULL) {
        return RECON_READ_ERROR;
    }
    for (i = 0; i < wall->ntables; i++) {
        status = read_table(wall, &(tabs->via.map.ptr[i].key), &(tabs->via.map.ptr[i].val));
        if (status != RECON_OK) {
            return status;
        }
    }
    for (i = 0; i < wall->nobjects; i++) {
        name = recon_util_str_copy(&(objs->via.map.ptr[i].key));
        if (name == NULL) {
            return RECON_DESERIALIZATION_ERROR;
        }
        status = recon_wall_add_object(wall, name, &handle);
        free(name);
        if (status != RECON_OK) {
            return status;
        }
        object = (wall_object*) handle;
        object->readmeta = recon_meta_read(&(objs->via.map.ptr[i].val));
    }
    return RECON_OK;
}

recon_status recon_wall_open(const char *filename, recon_wall* out) {
    wall_file* wall;
    recon_status status;
    uint32_t header_size;
    msgpack_unpack_return ret;
    FILE *fp = fopen(filename, "rb");
    *out = NULL;
    if (fp == NULL) {
        return RECON_READ_ERROR;
    }
    wall = (wall_file*) calloc(1, sizeof (wall_file));
    if (wall == NULL) {
        fclose(fp);
        return RECON_READ_ERROR;
    }
    wall->fp = fp;
    wall->reading = RECON_TRUE;
    wall->nrows = -1;
    wall->buffer = msgpack_sbuffer_new();
    wall->packer = msgpack_packer_new(wall->buffer, msgpack_sbuffer_write);
    if (0 != fseek(fp, 0, SEEK_END) || (wall->filesize = ftell(fp)) < 0) {
        wall_free(wall);
        return RECON_READ_ERROR;
    }
    status = recon_wall_unpack_fixed_header(wall, &header_size);
    if (RECON_OK != status) {
        wall_free(wall);
        return status;
    }
    /* The header must lie within the file (1.1) */
    if ((long) header_size > wall->filesize - 18) {
        wall_free(wall);
        return RECON_READ_ERROR;
    }
    wall->datastart = 18 + (long) header_size;
    wall->headerdata = (char*) malloc(header_size + 1);
    wall->header = (msgpack_unpacked*) malloc(sizeof (msgpack_unpacked));
    if (wall->headerdata == NULL || wall->header == NULL) {
        wall_free(wall);
        return RECON_READ_ERROR;
    }
    msgpack_unpacked_init(wall->header);
    if (header_size != fread(wall->headerdata, 1, header_size, wall->fp)) {
        wall_free(wall);
        return RECON_READ_ERROR;
    }
    ret = msgpack_unpack_next(wall->header, wall->headerdata, header_size, NULL);
    if (ret != MSGPACK_UNPACK_SUCCESS && ret != MSGPACK_UNPACK_EXTRA_BYTES) {
        wall_free(wall);
        return RECON_DESERIALIZATION_ERROR;
    }
    status = read_header(wall, &(wall->header->data));
    if (status != RECON_OK) {
        wall_free(wall);
        return status;
    }
    wall->finalized = RECON_TRUE;
    *out = (recon_wall) wall;
    return RECON_OK;
}

recon_status recon_wall_create(const char* filename, int nTables, int nObjects, recon_wall* out) {
    wall_file* wall;
    *out = NULL;
    if (nTables < 0 || nObjects < 0) {
        return RECON_UNDEFINED;
    }
    wall = (wall_file*) calloc(1, sizeof (wall_file));
    if (wall == NULL) {
        return RECON_WRITE_ERROR;
    }
    wall->ntables = (size_t) nTables;
    wall->nobjects = (size_t) nObjects;
    wall->nrows = -1;
    /* One spare element, so that none is a zero-size allocation */
    wall->tables = (wall_table*) calloc(wall->ntables + 1, sizeof (wall_table));
    wall->objects = (wall_object*) calloc(wall->nobjects + 1, sizeof (wall_object));
    wall->buffer = msgpack_sbuffer_new();
    wall->packer = msgpack_packer_new(wall->buffer, msgpack_sbuffer_write);
    wall->fp = fopen(filename, "wb");
    if (wall->fp == NULL || wall->tables == NULL || wall->objects == NULL || wall->buffer == NULL || wall->packer == NULL) {
        wall_free(wall);
        return RECON_WRITE_ERROR;
    }
    *out = (recon_wall) wall;
    return RECON_OK;
}

recon_status recon_wall_close(recon_wall wall) {
    wall_file* file = (wall_file*) wall;
    recon_status status;
    if (file == NULL) {
        return RECON_UNDEFINED;
    }
    status = recon_wall_flush(wall);
    if (0 != fclose(file->fp) && status == RECON_OK) {
        status = RECON_WRITE_ERROR;
    }
    file->fp = NULL;
    wall_free(file);
    return status;
}

int recon_wall_name_taken(const wall_file* file, const char* name) {
    size_t i;
    for (i = 0; i < file->ndefinedtables; i++) {
        if (strcmp(name, file->tables[i].name) == 0) {
            return 1;
        }
    }
    for (i = 0; i < file->ndefinedobjects; i++) {
        if (strcmp(name, file->objects[i].name) == 0) {
            return 1;
        }
    }
    return 0;
}

recon_status recon_wall_finalize(recon_wall wall) {
    size_t size, i, j, n;
    wall_file* file = (wall_file*) wall;
    wall_table* table;
    wall_object* object;
    msgpack_packer* pk = file->packer;
    recon_status status;
    if (file->finalized) {
        return RECON_OK;
    }
    if (file->ntables != file->ndefinedtables || file->nobjects != file->ndefinedobjects) {
        return RECON_NOT_FULLY_DEFINED;
    }
    for (i = 0; i < file->ntables; i++) {
        table = &(file->tables[i]);
        if (table->ndefinedsignals < table->nsignals || table->ndefinedaliases < table->naliases) {
            return RECON_NOT_FULLY_DEFINED;
        }
    }
    /* Every key is written, metadata maps empty when there is none, for older readers */
    msgpack_pack_map(pk, 3);
    recon_util_pack_string(pk, "fmeta");
    recon_meta_builder_pack(pk, file->meta);
    recon_util_pack_string(pk, "tabs");
    msgpack_pack_map(pk, file->ntables);
    for (i = 0; i < file->ntables; i++) {
        table = &(file->tables[i]);
        recon_util_pack_string(pk, table->name);
        msgpack_pack_map(pk, 4);
        recon_util_pack_string(pk, "tmeta");
        recon_meta_builder_pack(pk, table->meta);
        recon_util_pack_string(pk, "sigs");
        msgpack_pack_array(pk, table->nsignals);
        for (j = 0; j < table->nsignals; j++) {
            recon_util_pack_string(pk, table->signals[j]);
        }
        recon_util_pack_string(pk, "als");
        msgpack_pack_map(pk, table->naliases);
        for (j = 0; j < table->naliases; j++) {
            recon_util_pack_string(pk, table->aliases[j]);
            msgpack_pack_map(pk, table->transforms[j] == NULL ? 1 : 2);
            recon_util_pack_string(pk, "s");
            recon_util_pack_string(pk, table->aliased[j]);
            if (table->transforms[j] != NULL) {
                recon_util_pack_string(pk, "t");
                recon_util_pack_string(pk, table->transforms[j]);
            }
        }
        /* Variables with metadata only */
        recon_util_pack_string(pk, "vmeta");
        for (n = 0, j = 0; j < table->nsignals + table->naliases; j++) {
            n += table->varmeta[j] != NULL;
        }
        msgpack_pack_map(pk, n);
        for (j = 0; j < table->nsignals + table->naliases; j++) {
            if (table->varmeta[j] != NULL) {
                recon_util_pack_string(pk, j < table->nsignals ? table->signals[j] : table->aliases[j - table->nsignals]);
                recon_meta_builder_pack(pk, table->varmeta[j]);
            }
        }
    }
    recon_util_pack_string(pk, "objs");
    msgpack_pack_map(pk, file->nobjects);
    for (i = 0; i < file->nobjects; i++) {
        object = &(file->objects[i]);
        recon_util_pack_string(pk, object->name);
        recon_meta_builder_pack(pk, object->meta);
    }

    size = file->buffer->size;
    status = recon_wall_pack_fixed_header(file, (uint32_t) size);
    if (status != RECON_OK) {
        msgpack_sbuffer_clear(file->buffer);
        return status;
    }
    if (size != fwrite(file->buffer->data, 1, size, file->fp)) {
        msgpack_sbuffer_clear(file->buffer);
        return RECON_WRITE_ERROR;
    }
    msgpack_sbuffer_clear(file->buffer);
    file->finalized = RECON_TRUE;
    return RECON_OK;
}

recon_status recon_wall_flush(recon_wall wall) {
    size_t size;
    wall_file* file = (wall_file*) wall;
    recon_status status = recon_wall_finalize(wall);
    if (status != RECON_OK) {
        return status;
    }
    if (file->reading) {
        return RECON_OK;
    }
    /* Only complete entries are written: an entry being written stays in the buffer */
    if (file->currentrowtable != NULL) {
        size = file->positionatrowstart;
    } else if (file->currentfield != NULL) {
        size = file->positionatfieldstart;
    } else {
        size = file->buffer->size;
    }
    if (size > 0) {
        if (0 != fseek(file->fp, 0, SEEK_END)) {
            return RECON_WRITE_ERROR;
        }
        if (size != fwrite(file->buffer->data, 1, size, file->fp) || 0 != fflush(file->fp)) {
            return RECON_WRITE_ERROR;
        }
        memmove(file->buffer->data, file->buffer->data + size, file->buffer->size - size);
        file->buffer->size -= size;
        if (file->currentrowtable != NULL) {
            file->positionatrowstart -= size;
        } else if (file->currentfield != NULL) {
            file->positionatfieldstart -= size;
        }
    }
    return RECON_OK;
}

recon_status recon_wall_unpack_fixed_header(wall_file* file, uint32_t* out) {
    unsigned char header[18];
    rewind(file->fp);
    if (18 != fread(header, 1, 18, file->fp)) {
        return RECON_READ_ERROR;
    }
    if (memcmp(header, "recon:wall:v01", 14) != 0) {
        return RECON_WRONG_FILE_TYPE;
    }
    *out = recon_util_bytes_to_int(header + 14);
    return RECON_OK;
}

recon_status recon_wall_pack_fixed_header(wall_file* file, uint32_t header_size) {
    char header[18];
    memcpy(header, "recon:wall:v01", 14);
    recon_util_int_to_bytes(header_size, header + 14);
    if (0 != fseek(file->fp, 0, SEEK_SET)) {
        return RECON_WRITE_ERROR;
    }
    if (18 != fwrite(header, 1, 18, file->fp)) {
        return RECON_WRITE_ERROR;
    }
    return RECON_OK;
}

/* Whether a decoded entry is one this reader can use (5.1): a map whose table rows have one
 * value per signal and whose field entries are maps. Other keys are ignored (5.1.4). */
static int entry_is_valid(const wall_file* file, const msgpack_object* entry) {
    uint32_t i;
    size_t t;
    const msgpack_object_kv* kv;
    if (entry->type != MSGPACK_OBJECT_MAP) {
        return 0;
    }
    for (i = 0; i < entry->via.map.size; i++) {
        kv = &(entry->via.map.ptr[i]);
        for (t = 0; t < file->ndefinedtables; t++) {
            if (recon_util_key_is(kv->key, file->tables[t].name)) {
                if (kv->val.type != MSGPACK_OBJECT_ARRAY || kv->val.via.array.size != file->tables[t].nsignals) {
                    return 0;
                }
            }
        }
        for (t = 0; t < file->ndefinedobjects; t++) {
            if (recon_util_key_is(kv->key, file->objects[t].name) && kv->val.type != MSGPACK_OBJECT_MAP) {
                return 0;
            }
        }
    }
    return 1;
}

recon_status recon_wall_visit_rows(wall_file* file) {
    recon_status status;
    unsigned char sizeindicator[4];
    char* entry = NULL;
    long position = file->datastart;
    uint32_t n;
    msgpack_object* object;
    if (file->rows != NULL) {
        return RECON_OK;
    }
    status = recon_object_buffer_create(&(file->rows));
    if (status != RECON_OK) {
        return status;
    }
    file->nrows = 0;
    if (!file->reading) {
        /* A wall being written has nothing to read back */
        return RECON_OK;
    }
    if (0 != fseek(file->fp, file->datastart, SEEK_SET)) {
        return RECON_READ_ERROR;
    }
    while (position < file->filesize) {
        /* An incomplete length or entry ends the file (9.1) */
        if (file->filesize - position < 4 || 4 != fread(sizeindicator, 1, 4, file->fp)) {
            file->truncated = RECON_TRUE;
            break;
        }
        n = recon_util_bytes_to_int(sizeindicator);
        if ((long) n > file->filesize - position - 4) {
            file->truncated = RECON_TRUE;
            break;
        }
        entry = (char*) malloc(n > 0 ? n : 1);
        if (entry == NULL) {
            return RECON_READ_ERROR;
        }
        if (n != fread(entry, 1, n, file->fp)) {
            free(entry);
            return RECON_READ_ERROR;
        }
        /* An entry that cannot be decoded ends the file too (9.2), and no partial row is kept */
        status = recon_wall_row_buffer_append(file->rows, entry, n);
        free(entry);
        if (status == RECON_OK) {
            recon_wall_row_buffer_get_object(file->rows, (int) file->rows->size - 1, &object);
            if (!entry_is_valid(file, object)) {
                file->rows->size--;
                recon_wall_row_destroy(file->rows->data + file->rows->size);
                status = RECON_DESERIALIZATION_ERROR;
            }
        }
        if (status == RECON_DESERIALIZATION_ERROR) {
            file->truncated = RECON_TRUE;
            file->corrupt = RECON_TRUE;
            break;
        }
        if (status != RECON_OK) {
            return status;
        }
        file->nrows++;
        position += 4 + (long) n;
    }
    return RECON_OK;
}

recon_status recon_wall_is_truncated(recon_wall wall, recon_booleantype* truncated, recon_booleantype* corrupt) {
    wall_file* file = (wall_file*) wall;
    recon_status status = recon_wall_visit_rows(file);
    if (status != RECON_OK) {
        return status;
    }
    *truncated = file->truncated;
    if (corrupt != NULL) {
        *corrupt = file->corrupt;
    }
    return RECON_OK;
}
