#include "crecon_impl.h"

uint32_t recon_util_bytes_to_int(const unsigned char* bytes) {
    return (((uint32_t) bytes[0]) << 24) + (((uint32_t) bytes[1]) << 16) + (((uint32_t) bytes[2]) << 8) + (uint32_t) bytes[3];
}

void recon_util_int_to_bytes(uint32_t i, char* bytes) {
    bytes[0] = (char) ((i >> 24) & 0xFF);
    bytes[1] = (char) ((i >> 16) & 0xFF);
    bytes[2] = (char) ((i >> 8) & 0xFF);
    bytes[3] = (char) (i & 0xFF);
}

int recon_util_sbuffer_overwrite(msgpack_sbuffer* sbuf, size_t position, const char* buf, size_t len) {
    if (position > sbuf->size || len > sbuf->size - position) {
        return -1;
    }
    memcpy(sbuf->data + position, buf, len);
    return 0;
}

int recon_util_key_is(msgpack_object key, const char* name) {
    size_t length = strlen(name);
    return key.type == MSGPACK_OBJECT_STR && key.via.str.size == length
            && (length == 0 || memcmp(key.via.str.ptr, name, length) == 0);
}

const msgpack_object* recon_util_map_find(const msgpack_object* map, const char* key) {
    uint32_t i;
    if (map == NULL || map->type != MSGPACK_OBJECT_MAP) {
        return NULL;
    }
    for (i = 0; i < map->via.map.size; i++) {
        if (recon_util_key_is(map->via.map.ptr[i].key, key)) {
            return &(map->via.map.ptr[i].val);
        }
    }
    return NULL;
}

char* recon_util_strdup(const char* s) {
    size_t length = strlen(s);
    char* copy = (char*) malloc(length + 1);
    if (copy != NULL) {
        memcpy(copy, s, length + 1);
    }
    return copy;
}

char* recon_util_str_copy(const msgpack_object* o) {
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

void recon_util_pack_string(msgpack_packer* pk, const char* s) {
    size_t length = strlen(s);
    msgpack_pack_str(pk, length);
    msgpack_pack_str_body(pk, s, length);
}

int recon_util_digits(int n) {
    int count = 1;
    while (n != 0) {
        n /= 10;
        ++count;
    }
    return count;
}
