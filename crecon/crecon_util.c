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
