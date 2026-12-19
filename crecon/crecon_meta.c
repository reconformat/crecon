/*
 * Metadata: one recon_meta per wall, meld, table, variable and object (SPEC.md, CLARIFICATIONS 4)
 *
 * Copyright (c) 2014-2015 CyDesign Limited
 * Copyright (c) 2026 CAE Tech Limited
 * SPDX-License-Identifier: MIT
 */
#include "crecon_impl.h"

void recon_meta_init(recon_meta* meta, recon_wall* wall) {
    memset(meta, 0, sizeof (recon_meta));
    meta->wall = wall;
    meta->map.type = MSGPACK_OBJECT_NIL;
    msgpack_sbuffer_init(&(meta->sbuf));
    msgpack_packer_init(&(meta->pk), &(meta->sbuf), msgpack_sbuffer_write);
}

void recon_meta_set_map(recon_meta* meta, const msgpack_object* map) {
    if (map != NULL && map->type == MSGPACK_OBJECT_MAP) {
        meta->map = *map;
    } else {
        meta->map.type = MSGPACK_OBJECT_NIL;
    }
}

void recon_meta_destroy(recon_meta* meta) {
    uint32_t i;
    for (i = 0; i < meta->n; i++) {
        free(meta->keys[i]);
    }
    free(meta->keys);
    meta->keys = NULL;
    meta->n = 0;
    msgpack_sbuffer_destroy(&(meta->sbuf));
}

recon_status recon_meta_get_or_make(recon_meta** meta, recon_wall* wall) {
    if (*meta == NULL) {
        *meta = (recon_meta*) malloc(sizeof (recon_meta));
        if (*meta == NULL) {
            return RECON_OUT_OF_MEMORY;
        }
        recon_meta_init(*meta, wall);
    }
    return RECON_OK;
}

void recon_meta_pack(msgpack_packer* pk, const recon_meta* meta) {
    msgpack_pack_map(pk, meta->n);
    if (meta->sbuf.size > 0) {
        /* The pairs are already packed */
        msgpack_sbuffer_write(pk->data, meta->sbuf.data, meta->sbuf.size);
    }
}

/* Checks a key can be added and packs it; the value is packed next */
static recon_status add_key(recon_meta* meta, const char* key) {
    uint32_t i;
    char* copy;
    recon_status status;
    if (meta == NULL || key == NULL) {
        return RECON_INVALID_ARGUMENT;
    }
    if (meta->wall != NULL) {
        status = recon_wall_can_declare(meta->wall);
    } else if (meta->meld != NULL) {
        status = recon_meld_can_declare(meta->meld);
    } else {
        status = RECON_WRONG_MODE;
    }
    if (status != RECON_OK) {
        return status;
    }
    for (i = 0; i < meta->n; i++) {
        if (strcmp(meta->keys[i], key) == 0) {
            return RECON_ALREADY_DEFINED;
        }
    }
    if (meta->n == UINT32_MAX || !recon_grow((void**) &(meta->keys), &(meta->alloc), meta->n, sizeof (char*))) {
        return RECON_OUT_OF_MEMORY;
    }
    copy = recon_strdup(key);
    if (copy == NULL) {
        return RECON_OUT_OF_MEMORY;
    }
    meta->keys[meta->n++] = copy;
    recon_pack_string(&(meta->pk), key);
    return RECON_OK;
}

recon_status recon_meta_set_double(recon_meta* meta, const char* key, double value) {
    recon_status status = add_key(meta, key);
    if (status == RECON_OK) {
        msgpack_pack_double(&(meta->pk), value);
    }
    return status;
}

recon_status recon_meta_set_int64(recon_meta* meta, const char* key, int64_t value) {
    recon_status status = add_key(meta, key);
    if (status == RECON_OK) {
        msgpack_pack_int64(&(meta->pk), value);
    }
    return status;
}

recon_status recon_meta_set_bool(recon_meta* meta, const char* key, bool value) {
    recon_status status = add_key(meta, key);
    if (status == RECON_OK) {
        if (value) {
            msgpack_pack_true(&(meta->pk));
        } else {
            msgpack_pack_false(&(meta->pk));
        }
    }
    return status;
}

recon_status recon_meta_set_string(recon_meta* meta, const char* key, const char* value) {
    recon_status status;
    if (value == NULL) {
        return RECON_INVALID_ARGUMENT;
    }
    status = add_key(meta, key);
    if (status == RECON_OK) {
        recon_pack_string(&(meta->pk), value);
    }
    return status;
}

recon_status recon_meta_set_value(recon_meta* meta, const char* key, const msgpack_object* value) {
    recon_status status;
    if (value == NULL) {
        return RECON_INVALID_ARGUMENT;
    }
    status = add_key(meta, key);
    if (status == RECON_OK) {
        msgpack_pack_object(&(meta->pk), *value);
    }
    return status;
}

/* Reading */

static recon_status readable(const recon_meta* meta) {
    if (meta == NULL) {
        return RECON_INVALID_ARGUMENT;
    }
    if (meta->wall != NULL) {
        return meta->wall->reading ? RECON_OK : RECON_WRONG_MODE;
    }
    return meta->meld == NULL || meta->meld->reading ? RECON_OK : RECON_WRONG_MODE;
}

recon_status recon_meta_n_keys(recon_meta* meta, size_t* n) {
    recon_status status = readable(meta);
    if (status != RECON_OK || n == NULL) {
        return status != RECON_OK ? status : RECON_INVALID_ARGUMENT;
    }
    *n = meta->map.type == MSGPACK_OBJECT_MAP ? meta->map.via.map.size : 0;
    return RECON_OK;
}

recon_status recon_meta_entry(recon_meta* meta, size_t index, const char** key, size_t* key_length, msgpack_object* value) {
    const msgpack_object_kv* kv;
    size_t n;
    recon_status status = recon_meta_n_keys(meta, &n);
    if (status != RECON_OK) {
        return status;
    }
    if (key == NULL || key_length == NULL || value == NULL) {
        return RECON_INVALID_ARGUMENT;
    }
    if (index >= n) {
        return RECON_NOT_FOUND;
    }
    kv = &(meta->map.via.map.ptr[index]);
    /* A key that is not a string is given as NULL */
    *key = kv->key.type == MSGPACK_OBJECT_STR ? kv->key.via.str.ptr : NULL;
    *key_length = kv->key.type == MSGPACK_OBJECT_STR ? kv->key.via.str.size : 0;
    *value = kv->val;
    return RECON_OK;
}

recon_status recon_meta_get_value(recon_meta* meta, const char* key, msgpack_object* value) {
    const msgpack_object* v;
    recon_status status = readable(meta);
    if (status != RECON_OK) {
        return status;
    }
    if (key == NULL || value == NULL) {
        return RECON_INVALID_ARGUMENT;
    }
    v = recon_map_find(&(meta->map), key);
    if (v == NULL) {
        return RECON_NOT_FOUND;
    }
    *value = *v;
    return RECON_OK;
}

recon_status recon_meta_get_double(recon_meta* meta, const char* key, double* value) {
    msgpack_object v;
    recon_status status = value == NULL ? RECON_INVALID_ARGUMENT : recon_meta_get_value(meta, key, &v);
    if (status != RECON_OK) {
        return status;
    }
    switch (v.type) {
        case MSGPACK_OBJECT_FLOAT32:
        case MSGPACK_OBJECT_FLOAT64:
            *value = v.via.f64;
            return RECON_OK;
        case MSGPACK_OBJECT_POSITIVE_INTEGER:
            *value = (double) v.via.u64;
            return RECON_OK;
        case MSGPACK_OBJECT_NEGATIVE_INTEGER:
            *value = (double) v.via.i64;
            return RECON_OK;
        default:
            return RECON_TYPE_MISMATCH;
    }
}

recon_status recon_meta_get_int64(recon_meta* meta, const char* key, int64_t* value) {
    msgpack_object v;
    recon_status status = value == NULL ? RECON_INVALID_ARGUMENT : recon_meta_get_value(meta, key, &v);
    if (status != RECON_OK) {
        return status;
    }
    if (v.type == MSGPACK_OBJECT_POSITIVE_INTEGER && v.via.u64 <= (uint64_t) INT64_MAX) {
        *value = (int64_t) v.via.u64;
        return RECON_OK;
    }
    if (v.type == MSGPACK_OBJECT_NEGATIVE_INTEGER) {
        *value = v.via.i64;
        return RECON_OK;
    }
    return RECON_TYPE_MISMATCH;
}

recon_status recon_meta_get_bool(recon_meta* meta, const char* key, bool* value) {
    msgpack_object v;
    recon_status status = value == NULL ? RECON_INVALID_ARGUMENT : recon_meta_get_value(meta, key, &v);
    if (status != RECON_OK) {
        return status;
    }
    if (v.type != MSGPACK_OBJECT_BOOLEAN) {
        return RECON_TYPE_MISMATCH;
    }
    *value = v.via.boolean;
    return RECON_OK;
}

recon_status recon_meta_get_string(recon_meta* meta, const char* key, const char** value, size_t* length) {
    msgpack_object v;
    recon_status status;
    if (value == NULL || length == NULL) {
        return RECON_INVALID_ARGUMENT;
    }
    status = recon_meta_get_value(meta, key, &v);
    if (status != RECON_OK) {
        return status;
    }
    if (v.type != MSGPACK_OBJECT_STR) {
        return RECON_TYPE_MISMATCH;
    }
    *value = v.via.str.ptr;
    *length = v.via.str.size;
    return RECON_OK;
}
