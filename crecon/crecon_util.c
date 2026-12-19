#include "crecon_impl.h"

uint32_t recon_util_bytes_to_int(unsigned char* bytes) {
    return (((uint32_t) bytes[0]) << 24) + (((uint32_t) bytes[1]) << 16) + (((uint32_t) bytes[2]) << 8) + (uint32_t) bytes[3];
}

void recon_util_int_to_bytes(uint32_t i, char* bytes) {
    bytes[0] = (i >> 24) & 0xFF;
    bytes[1] = (i >> 16) & 0xFF;
    bytes[2] = (i >> 8) & 0xFF;
    bytes[3] = i & 0xFF;
}

int recon_util_sbuffer_overwrite(msgpack_sbuffer* sbuf, size_t position, const char* buf, size_t len) {
    if (position > sbuf->size || len > sbuf->size - position) {
        return -1;
    }
    memcpy(sbuf->data + position, buf, len);
    return 0;
}

void recon_util_tic(void** t) {
    //gettimeofday()
}

long recon_util_toc(void* t) {
    return 0L;
}

int recon_util_key_is(msgpack_object key, const char* name) {
    size_t length = strlen(name);
    return key.type == MSGPACK_OBJECT_STR && key.via.str.size == length
            && (length == 0 || memcmp(key.via.str.ptr, name, length) == 0);
}

int recon_util_digits(int n) {
    int count = 1;
    while (n != 0) {
        n /= 10;
        ++count;
    }
    return count;
}

