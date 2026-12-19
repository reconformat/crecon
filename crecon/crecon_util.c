/*
 * Status and version strings, msgpack helpers, big-endian lengths and the name index
 *
 * Copyright (c) 2014-2015 CyDesign Limited
 * Copyright (c) 2026 CAE Tech Limited
 * SPDX-License-Identifier: MIT
 */
#include "crecon_impl.h"

const char* recon_status_string(recon_status status) {
    switch (status) {
        case RECON_OK: return "ok";
        case RECON_ALREADY_DEFINED: return "already defined";
        case RECON_NAME_NOT_UNIQUE: return "name not unique";
        case RECON_NOT_FOUND: return "not found";
        case RECON_WRITE_ERROR: return "write error";
        case RECON_READ_ERROR: return "read error";
        case RECON_WRONG_FILE_TYPE: return "not a recon wall file";
        case RECON_DESERIALIZATION_ERROR: return "invalid data in the file";
        case RECON_SERIALIZATION_ERROR: return "value could not be written";
        case RECON_INCOMPLETE_ROW: return "incomplete row";
        case RECON_INCOMPLETE_FIELD: return "incomplete field entry";
        case RECON_OUT_OF_MEMORY: return "out of memory";
        case RECON_ALREADY_FINALIZED: return "header already written";
        case RECON_INVALID_TRANSFORM: return "invalid transform";
        case RECON_TYPE_MISMATCH: return "type mismatch";
        case RECON_INVALID_ARGUMENT: return "invalid argument";
        case RECON_BUFFER_TOO_SMALL: return "buffer too small";
        case RECON_WRONG_MODE: return "not possible on a wall opened in this mode";
        case RECON_MISSING_DATA: return "the file holds no data for this (an incomplete meld)";
        case RECON_UNSUPPORTED: return "compressed data, and crecon was built without bzip2";
    }
    return "unknown status";
}

#define RECON_STR(x) #x
#define RECON_XSTR(x) RECON_STR(x)

const char* recon_version_string(void) {
    return RECON_XSTR(CRECON_VERSION_MAJOR) "." RECON_XSTR(CRECON_VERSION_MINOR) "." RECON_XSTR(CRECON_VERSION_PATCH);
}

void recon_pack_value(msgpack_packer* pk, const msgpack_object* o, bool single) {
    uint32_t i;
    switch (o->type) {
        case MSGPACK_OBJECT_FLOAT64:
            if (single) {
                msgpack_pack_float(pk, (float) o->via.f64);
            } else {
                msgpack_pack_double(pk, o->via.f64);
            }
            break;
        case MSGPACK_OBJECT_ARRAY:
            msgpack_pack_array(pk, o->via.array.size);
            for (i = 0; i < o->via.array.size; i++) {
                recon_pack_value(pk, &(o->via.array.ptr[i]), single);
            }
            break;
        case MSGPACK_OBJECT_MAP:
            msgpack_pack_map(pk, o->via.map.size);
            for (i = 0; i < o->via.map.size; i++) {
                recon_pack_value(pk, &(o->via.map.ptr[i].key), single);
                recon_pack_value(pk, &(o->via.map.ptr[i].val), single);
            }
            break;
        default:
            msgpack_pack_object(pk, *o);
            break;
    }
}

bool recon_supports_compression(void) {
#ifdef CRECON_HAVE_BZIP2
    return true;
#else
    return false;
#endif
}

int recon_grow(void** array, size_t* alloc, size_t n, size_t size) {
    size_t larger;
    void* grown;
    if (n < *alloc) {
        return 1;
    }
    larger = *alloc < 8 ? 8 : *alloc * 2;
    grown = realloc(*array, larger * size);
    if (grown == NULL) {
        return 0;
    }
    *array = grown;
    *alloc = larger;
    return 1;
}

char* recon_strdup(const char* s) {
    size_t length = strlen(s);
    char* copy = (char*) malloc(length + 1);
    if (copy != NULL) {
        memcpy(copy, s, length + 1);
    }
    return copy;
}

char* recon_str_copy(const msgpack_object* o) {
    char* copy;
    if (o == NULL || o->type != MSGPACK_OBJECT_STR) {
        return NULL;
    }
    copy = (char*) malloc(o->via.str.size + 1);
    if (copy != NULL) {
        if (o->via.str.size > 0) {
            memcpy(copy, o->via.str.ptr, o->via.str.size);
        }
        copy[o->via.str.size] = '\0';
    }
    return copy;
}

void recon_pack_string(msgpack_packer* pk, const char* s) {
    size_t length = strlen(s);
    msgpack_pack_str(pk, length);
    msgpack_pack_str_body(pk, s, length);
}

bool recon_key_is(const msgpack_object* key, const char* name) {
    size_t length = strlen(name);
    return key->type == MSGPACK_OBJECT_STR && key->via.str.size == length
            && (length == 0 || memcmp(key->via.str.ptr, name, length) == 0);
}

const msgpack_object* recon_map_find(const msgpack_object* map, const char* key) {
    uint32_t i;
    if (map == NULL || map->type != MSGPACK_OBJECT_MAP) {
        return NULL;
    }
    for (i = 0; i < map->via.map.size; i++) {
        if (recon_key_is(&(map->via.map.ptr[i].key), key)) {
            return &(map->via.map.ptr[i].val);
        }
    }
    return NULL;
}

void recon_put_u32(uint32_t value, char* bytes) {
    bytes[0] = (char) ((value >> 24) & 0xFF);
    bytes[1] = (char) ((value >> 16) & 0xFF);
    bytes[2] = (char) ((value >> 8) & 0xFF);
    bytes[3] = (char) (value & 0xFF);
}

uint32_t recon_get_u32(const unsigned char* bytes) {
    return ((uint32_t) bytes[0] << 24) | ((uint32_t) bytes[1] << 16) | ((uint32_t) bytes[2] << 8) | (uint32_t) bytes[3];
}

/* Packed values */

struct recon_packed {
    msgpack_sbuffer sbuf;
    msgpack_packer pk;
    msgpack_unpacked unpacked;
};

recon_status recon_packed_new(recon_packed** packed) {
    recon_packed* p;
    if (packed == NULL) {
        return RECON_INVALID_ARGUMENT;
    }
    p = (recon_packed*) calloc(1, sizeof (recon_packed));
    *packed = p;
    if (p == NULL) {
        return RECON_OUT_OF_MEMORY;
    }
    msgpack_sbuffer_init(&(p->sbuf));
    msgpack_packer_init(&(p->pk), &(p->sbuf), msgpack_sbuffer_write);
    msgpack_unpacked_init(&(p->unpacked));
    return RECON_OK;
}

recon_status recon_packed_packer(recon_packed* packed, msgpack_packer** packer) {
    if (packed == NULL || packer == NULL) {
        return RECON_INVALID_ARGUMENT;
    }
    *packer = &(packed->pk);
    return RECON_OK;
}

recon_status recon_packed_value(recon_packed* packed, const msgpack_object** value) {
    size_t offset = 0;
    if (packed == NULL || value == NULL) {
        return RECON_INVALID_ARGUMENT;
    }
    /* Unpacked again each time, in case more was packed */
    msgpack_unpacked_destroy(&(packed->unpacked));
    msgpack_unpacked_init(&(packed->unpacked));
    if (msgpack_unpack_next(&(packed->unpacked), packed->sbuf.data, packed->sbuf.size, &offset) != MSGPACK_UNPACK_SUCCESS
            || offset != packed->sbuf.size) {
        return RECON_SERIALIZATION_ERROR;
    }
    *value = &(packed->unpacked.data);
    return RECON_OK;
}

void recon_packed_free(recon_packed* packed) {
    if (packed == NULL) {
        return;
    }
    msgpack_unpacked_destroy(&(packed->unpacked));
    msgpack_sbuffer_destroy(&(packed->sbuf));
    free(packed);
}

/* NAME INDEX */

static uint64_t index_hash(const char* key, size_t length) {
    /* FNV-1a */
    uint64_t h = 14695981039346656037ULL;
    size_t i;
    for (i = 0; i < length; i++) {
        h ^= (unsigned char) key[i];
        h *= 1099511628211ULL;
    }
    return h;
}

void recon_index_free(recon_index* index) {
    free(index->slots);
    index->slots = NULL;
    index->capacity = 0;
    index->count = 0;
}

/* The slot for this key: its item's, or the empty one it would go in */
static size_t index_slot(const size_t* slots, size_t capacity, const void* items, recon_index_key key, const char* name,
        size_t length) {
    size_t s = (size_t) index_hash(name, length) & (capacity - 1), l = 0;
    const char* k;
    while (slots[s] != 0) {
        k = key(items, slots[s] - 1, &l);
        if (k != NULL && l == length && (length == 0 || memcmp(k, name, length) == 0)) {
            return s;
        }
        s = (s + 1) & (capacity - 1);
    }
    return s;
}

bool recon_index_add(recon_index* index, const void* items, recon_index_key key, size_t i) {
    size_t length = 0, s, j, l = 0, capacity;
    size_t* slots;
    const char* name = key(items, i, &length);
    if (name == NULL) {
        return true;
    }
    /* At most half full */
    if ((index->count + 1) * 2 > index->capacity) {
        capacity = index->capacity == 0 ? 16 : index->capacity * 2;
        if (capacity < index->capacity || capacity > SIZE_MAX / sizeof (size_t)) {
            return false;
        }
        slots = (size_t*) calloc(capacity, sizeof (size_t));
        if (slots == NULL) {
            return false;
        }
        for (j = 0; j < index->capacity; j++) {
            if (index->slots[j] != 0) {
                const char* k = key(items, index->slots[j] - 1, &l);
                slots[index_slot(slots, capacity, items, key, k, l)] = index->slots[j];
            }
        }
        free(index->slots);
        index->slots = slots;
        index->capacity = capacity;
    }
    s = index_slot(index->slots, index->capacity, items, key, name, length);
    if (index->slots[s] == 0) {
        index->slots[s] = i + 1;
        index->count++;
    }
    return true;
}

ptrdiff_t recon_index_find(const recon_index* index, const void* items, recon_index_key key, const char* name, size_t length) {
    size_t s;
    if (index->capacity == 0) {
        return -1;
    }
    s = index_slot(index->slots, index->capacity, items, key, name, length);
    return index->slots[s] == 0 ? -1 : (ptrdiff_t) (index->slots[s] - 1);
}

const char* recon_map_key(const void* items, size_t i, size_t* length) {
    const msgpack_object* key = &(((const msgpack_object_kv*) items)[i].key);
    if (key->type != MSGPACK_OBJECT_STR) {
        return NULL;
    }
    *length = key->via.str.size;
    return key->via.str.ptr;
}

bool recon_index_map(recon_index* index, const msgpack_object* map) {
    uint32_t i;
    if (map == NULL || map->type != MSGPACK_OBJECT_MAP) {
        return true;
    }
    for (i = 0; i < map->via.map.size; i++) {
        if (!recon_index_add(index, map->via.map.ptr, recon_map_key, i)) {
            return false;
        }
    }
    return true;
}

const msgpack_object* recon_index_map_find(const recon_index* index, const msgpack_object* map, const char* key) {
    ptrdiff_t i;
    if (map == NULL || map->type != MSGPACK_OBJECT_MAP) {
        return NULL;
    }
    i = recon_index_find(index, map->via.map.ptr, recon_map_key, key, strlen(key));
    return i < 0 ? NULL : &(map->via.map.ptr[i].val);
}
