/*
 * Wall objects: field entries written, and read in file order (CLARIFICATIONS 5.2)
 *
 * Copyright (c) 2014-2015 CyDesign Limited
 * Copyright (c) 2026 CAE Tech Limited
 * SPDX-License-Identifier: MIT
 */
#include "crecon_impl.h"

recon_status recon_wall_object_new(recon_wall* wall, const char* name, recon_wall_object** out) {
    recon_wall_object* object;
    if (!recon_grow((void**) &(wall->objects), &(wall->aobjects), wall->nobjects, sizeof (recon_wall_object*))) {
        return RECON_OUT_OF_MEMORY;
    }
    object = (recon_wall_object*) calloc(1, sizeof (recon_wall_object));
    if (object == NULL) {
        return RECON_OUT_OF_MEMORY;
    }
    object->name = recon_strdup(name);
    if (object->name == NULL) {
        free(object);
        return RECON_OUT_OF_MEMORY;
    }
    object->wall = wall;
    recon_meta_init(&(object->meta), wall);
    msgpack_sbuffer_init(&(object->pending));
    msgpack_packer_init(&(object->pendingpk), &(object->pending), msgpack_sbuffer_write);
    wall->objects[wall->nobjects++] = object;
    *out = object;
    return RECON_OK;
}

static void clear_pending(recon_wall_object* object) {
    size_t i;
    for (i = 0; i < object->npending; i++) {
        free(object->pendingnames[i]);
    }
    object->npending = 0;
    object->pending.size = 0;
}

void recon_wall_object_free(recon_wall_object* object) {
    size_t i;
    clear_pending(object);
    free(object->pendingnames);
    msgpack_sbuffer_destroy(&(object->pending));
    for (i = 0; i < object->nfields; i++) {
        free(object->fields[i].name);
    }
    free(object->fields);
    free(object->entries);
    recon_meta_destroy(&(object->meta));
    free(object->name);
    free(object);
}

recon_status recon_wall_add_object(recon_wall* wall, const char* name, recon_wall_object** object) {
    recon_status status = recon_wall_can_declare(wall);
    if (status != RECON_OK) {
        return status;
    }
    if (name == NULL || object == NULL) {
        return RECON_INVALID_ARGUMENT;
    }
    if (recon_wall_name_taken(wall, name)) {
        return RECON_NAME_NOT_UNIQUE;
    }
    return recon_wall_object_new(wall, name, object);
}

recon_status recon_wall_object_name(recon_wall_object* object, const char** name) {
    if (object == NULL || name == NULL) {
        return RECON_INVALID_ARGUMENT;
    }
    *name = object->name;
    return RECON_OK;
}

recon_status recon_wall_object_meta(recon_wall_object* object, recon_meta** meta) {
    if (object == NULL || meta == NULL) {
        return RECON_INVALID_ARGUMENT;
    }
    *meta = &(object->meta);
    return RECON_OK;
}

/* WRITING FIELDS */

recon_status recon_wall_object_begin_fields(recon_wall_object* object) {
    recon_wall* wall;
    recon_status status;
    if (object == NULL) {
        return RECON_INVALID_ARGUMENT;
    }
    wall = object->wall;
    if (wall->reading) {
        return RECON_WRONG_MODE;
    }
    if (wall->rowtable != NULL) {
        return RECON_INCOMPLETE_ROW;
    }
    if (wall->fieldobject != NULL) {
        return RECON_INCOMPLETE_FIELD;
    }
    /* The header is written first, so nothing more can be declared */
    status = recon_wall_finalize(wall);
    if (status != RECON_OK) {
        return status;
    }
    wall->fieldobject = object;
    return RECON_OK;
}

/* Packs the field's name; its value is packed next */
static recon_status next_field(recon_wall_object* object, const char* field, msgpack_packer** pk) {
    size_t i;
    char* copy;
    if (object == NULL || field == NULL) {
        return RECON_INVALID_ARGUMENT;
    }
    if (object->wall->reading) {
        return RECON_WRONG_MODE;
    }
    if (object->wall->fieldobject != object) {
        return RECON_INCOMPLETE_FIELD;
    }
    for (i = 0; i < object->npending; i++) {
        if (strcmp(object->pendingnames[i], field) == 0) {
            return RECON_ALREADY_DEFINED;
        }
    }
    if (object->npending >= UINT32_MAX
            || !recon_grow((void**) &(object->pendingnames), &(object->apending), object->npending, sizeof (char*))) {
        return RECON_OUT_OF_MEMORY;
    }
    copy = recon_strdup(field);
    if (copy == NULL) {
        return RECON_OUT_OF_MEMORY;
    }
    object->pendingnames[object->npending++] = copy;
    recon_pack_string(&(object->pendingpk), field);
    *pk = &(object->pendingpk);
    return RECON_OK;
}

recon_status recon_wall_object_write_double(recon_wall_object* object, const char* field, double value) {
    msgpack_packer* pk;
    recon_status status = next_field(object, field, &pk);
    if (status == RECON_OK) {
        msgpack_pack_double(pk, value);
    }
    return status;
}

recon_status recon_wall_object_write_int64(recon_wall_object* object, const char* field, int64_t value) {
    msgpack_packer* pk;
    recon_status status = next_field(object, field, &pk);
    if (status == RECON_OK) {
        msgpack_pack_int64(pk, value);
    }
    return status;
}

recon_status recon_wall_object_write_bool(recon_wall_object* object, const char* field, bool value) {
    msgpack_packer* pk;
    recon_status status = next_field(object, field, &pk);
    if (status == RECON_OK) {
        if (value) {
            msgpack_pack_true(pk);
        } else {
            msgpack_pack_false(pk);
        }
    }
    return status;
}

recon_status recon_wall_object_write_string(recon_wall_object* object, const char* field, const char* value) {
    msgpack_packer* pk;
    recon_status status;
    if (value == NULL) {
        return RECON_INVALID_ARGUMENT;
    }
    status = next_field(object, field, &pk);
    if (status == RECON_OK) {
        recon_pack_string(pk, value);
    }
    return status;
}

recon_status recon_wall_object_write_value(recon_wall_object* object, const char* field, const msgpack_object* value) {
    msgpack_packer* pk;
    recon_status status;
    if (value == NULL) {
        return RECON_INVALID_ARGUMENT;
    }
    status = next_field(object, field, &pk);
    if (status == RECON_OK) {
        msgpack_pack_object(pk, *value);
    }
    return status;
}

recon_status recon_wall_object_end_fields(recon_wall_object* object) {
    recon_wall* wall;
    recon_status status;
    if (object == NULL) {
        return RECON_INVALID_ARGUMENT;
    }
    wall = object->wall;
    if (wall->reading) {
        return RECON_WRONG_MODE;
    }
    /* An entry with no fields stays open: add one or cancel it */
    if (wall->fieldobject != object || object->npending == 0) {
        return RECON_INCOMPLETE_FIELD;
    }
    status = recon_wall_begin_entry(wall);
    if (status != RECON_OK) {
        return status;
    }
    msgpack_pack_map(&(wall->pk), 1);
    recon_pack_string(&(wall->pk), object->name);
    msgpack_pack_map(&(wall->pk), (uint32_t) object->npending);
    msgpack_sbuffer_write(&(wall->buffer), object->pending.data, object->pending.size);
    clear_pending(object);
    wall->fieldobject = NULL;
    return recon_wall_end_entry(wall);
}

recon_status recon_wall_object_cancel_fields(recon_wall_object* object) {
    if (object == NULL) {
        return RECON_INVALID_ARGUMENT;
    }
    if (object->wall->reading) {
        return RECON_WRONG_MODE;
    }
    if (object->wall->fieldobject != object) {
        return RECON_INCOMPLETE_FIELD;
    }
    clear_pending(object);
    object->wall->fieldobject = NULL;
    return RECON_OK;
}

/* READING FIELDS */

/* Applies the field entries in file order: a later value replaces an earlier one (5.1.5) */
static recon_status apply_fields(recon_wall_object* object) {
    size_t e, f;
    uint32_t i;
    const msgpack_object_kv* kv;
    recon_status status;
    if (object == NULL) {
        return RECON_INVALID_ARGUMENT;
    }
    status = recon_wall_load(object->wall);
    if (status != RECON_OK || object->fieldsapplied) {
        return status;
    }
    for (e = 0; e < object->nentries; e++) {
        for (i = 0; i < object->entries[e]->size; i++) {
            kv = &(object->entries[e]->ptr[i]);
            /* Field names are strings; anything else is ignored */
            if (kv->key.type != MSGPACK_OBJECT_STR) {
                continue;
            }
            for (f = 0; f < object->nfields; f++) {
                if (recon_key_is(&(kv->key), object->fields[f].name)) {
                    break;
                }
            }
            if (f == object->nfields) {
                if (!recon_grow((void**) &(object->fields), &(object->afields), object->nfields, sizeof (recon_field))) {
                    return RECON_OUT_OF_MEMORY;
                }
                object->fields[f].name = recon_str_copy(&(kv->key));
                if (object->fields[f].name == NULL) {
                    return RECON_OUT_OF_MEMORY;
                }
                object->nfields++;
            }
            object->fields[f].value = kv->val;
        }
    }
    object->fieldsapplied = true;
    return RECON_OK;
}

recon_status recon_wall_object_n_fields(recon_wall_object* object, size_t* n) {
    recon_status status = apply_fields(object);
    if (status == RECON_OK) {
        if (n == NULL) {
            return RECON_INVALID_ARGUMENT;
        }
        *n = object->nfields;
    }
    return status;
}

recon_status recon_wall_object_field(recon_wall_object* object, size_t index, const char** name, msgpack_object* value) {
    recon_status status = apply_fields(object);
    if (status != RECON_OK) {
        return status;
    }
    if (index >= object->nfields) {
        return RECON_NOT_FOUND;
    }
    if (name != NULL) {
        *name = object->fields[index].name;
    }
    if (value != NULL) {
        *value = object->fields[index].value;
    }
    return RECON_OK;
}

recon_status recon_wall_object_find_field(recon_wall_object* object, const char* name, msgpack_object* value) {
    size_t f;
    recon_status status = apply_fields(object);
    if (status != RECON_OK) {
        return status;
    }
    if (name == NULL || value == NULL) {
        return RECON_INVALID_ARGUMENT;
    }
    for (f = 0; f < object->nfields; f++) {
        if (strcmp(object->fields[f].name, name) == 0) {
            *value = object->fields[f].value;
            return RECON_OK;
        }
    }
    return RECON_NOT_FOUND;
}
