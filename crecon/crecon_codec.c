/*
 * gzip compression and decompression (zlib), and the shuffle filter, for melds (CLARIFICATIONS
 * 7.1, 7.6, 7.7). bzip2 is in crecon_bzip2.c.
 *
 * Every input here comes from a file, so nothing is allocated from a size the data declares:
 * gzip's ISIZE is only a first guess, bounded by what deflate can produce from the block (at
 * most 1032 bytes per byte), and the output grows from there up to that bound; a shuffled
 * block's array header must agree exactly with the bytes that follow it.
 *
 * Copyright (c) 2026 CAE Tech Limited
 * SPDX-License-Identifier: MIT
 */
#include "crecon_impl.h"

#include <limits.h>
#include <zlib.h>

/* deflate's largest expansion is 1032:1 (258 bytes from each 2-bit code); the slack covers a
 * member's header and trailer */
#define RECON_INFLATE_RATIO 1032
#define RECON_INFLATE_SLACK 4096

static unsigned int uint_chunk(size_t n) {
    return n < UINT_MAX ? (unsigned int) n : UINT_MAX;
}

/* Decompresses every gzip member in the input, one after another, into a new buffer */
recon_status recon_gunzip(const char* in, size_t size, char** out, size_t* outsize) {
    z_stream s;
    const unsigned char* u = (const unsigned char*) in;
    char* buffer;
    char* grown;
    size_t limit, allocated, hint, used = 0, consumed = 0, chunk;
    int ret;
    recon_status status = RECON_OK;
    *out = NULL;
    *outsize = 0;
    /* A gzip member starts 1F 8B and is at least 18 bytes (7.1) */
    if (size < 18 || u[0] != 0x1f || u[1] != 0x8b) {
        return RECON_DESERIALIZATION_ERROR;
    }
    limit = size > (SIZE_MAX - RECON_INFLATE_SLACK) / RECON_INFLATE_RATIO ? SIZE_MAX
            : size * RECON_INFLATE_RATIO + RECON_INFLATE_SLACK;
    /* ISIZE, the last member's length mod 2^32: a first guess only */
    hint = (size_t) u[size - 4] | (size_t) u[size - 3] << 8 | (size_t) u[size - 2] << 16 | (size_t) u[size - 1] << 24;
    allocated = hint < 64 ? 64 : hint;
    if (allocated > limit) {
        allocated = limit;
    }
    buffer = (char*) malloc(allocated);
    if (buffer == NULL) {
        return RECON_OUT_OF_MEMORY;
    }
    memset(&s, 0, sizeof s);
    if (inflateInit2(&s, 16 + MAX_WBITS) != Z_OK) {
        free(buffer);
        return RECON_OUT_OF_MEMORY;
    }
    for (;;) {
        if (used == allocated) {
            /* More than deflate can produce: not a valid member */
            if (allocated == limit) {
                status = RECON_DESERIALIZATION_ERROR;
                break;
            }
            allocated = allocated > limit / 2 ? limit : allocated * 2;
            grown = (char*) realloc(buffer, allocated);
            if (grown == NULL) {
                status = RECON_OUT_OF_MEMORY;
                break;
            }
            buffer = grown;
        }
        chunk = uint_chunk(size - consumed);
        s.next_in = (Bytef*) (u + consumed);
        s.avail_in = (uInt) chunk;
        s.next_out = (Bytef*) (buffer + used);
        s.avail_out = uint_chunk(allocated - used);
        ret = inflate(&s, Z_NO_FLUSH);
        consumed += chunk - s.avail_in;
        used = (size_t) ((char*) s.next_out - buffer);
        if (ret == Z_STREAM_END) {
            if (consumed == size) {
                break;
            }
            /* Another member follows, or the block has bytes that are not gzip */
            if (size - consumed < 18 || u[consumed] != 0x1f || u[consumed + 1] != 0x8b || inflateReset(&s) != Z_OK) {
                status = RECON_DESERIALIZATION_ERROR;
                break;
            }
            continue;
        }
        if (ret == Z_MEM_ERROR) {
            status = RECON_OUT_OF_MEMORY;
            break;
        }
        /* Damaged (Z_DATA_ERROR, Z_NEED_DICT), or cut short: every byte given, room left, no end */
        if ((ret != Z_OK && ret != Z_BUF_ERROR) || (consumed == size && s.avail_out > 0)) {
            status = RECON_DESERIALIZATION_ERROR;
            break;
        }
    }
    inflateEnd(&s);
    if (status != RECON_OK) {
        free(buffer);
        return status;
    }
    *out = buffer;
    *outsize = used;
    return RECON_OK;
}

/* One gzip member, zlib's default level; no name or time and OS "unknown" (255), so the output
 * is the same on every platform */
recon_status recon_gzip(const char* in, size_t size, char** out, size_t* outsize) {
    z_stream s;
    gz_header header;
    char* buffer;
    char* grown;
    size_t allocated, used = 0, consumed = 0, chunk;
    int ret = Z_OK;
    *out = NULL;
    *outsize = 0;
    /* deflate's stored blocks add 5 bytes in 16 KiB; the member's header and trailer 18 */
    allocated = size + size / 1024 + 64;
    if (allocated < size) {
        return RECON_OUT_OF_MEMORY;
    }
    buffer = (char*) malloc(allocated);
    if (buffer == NULL) {
        return RECON_OUT_OF_MEMORY;
    }
    memset(&s, 0, sizeof s);
    if (deflateInit2(&s, Z_DEFAULT_COMPRESSION, Z_DEFLATED, 16 + MAX_WBITS, 8, Z_DEFAULT_STRATEGY) != Z_OK) {
        free(buffer);
        return RECON_OUT_OF_MEMORY;
    }
    memset(&header, 0, sizeof header);
    header.os = 255;
    if (deflateSetHeader(&s, &header) != Z_OK) {
        deflateEnd(&s);
        free(buffer);
        return RECON_SERIALIZATION_ERROR;
    }
    while (ret != Z_STREAM_END) {
        if (used == allocated) {
            grown = allocated > SIZE_MAX / 2 ? NULL : (char*) realloc(buffer, allocated * 2);
            if (grown == NULL) {
                deflateEnd(&s);
                free(buffer);
                return RECON_OUT_OF_MEMORY;
            }
            buffer = grown;
            allocated *= 2;
        }
        chunk = uint_chunk(size - consumed);
        s.next_in = (Bytef*) (in + consumed);
        s.avail_in = (uInt) chunk;
        s.next_out = (Bytef*) (buffer + used);
        s.avail_out = uint_chunk(allocated - used);
        /* Finish once the last of the input has been given */
        ret = deflate(&s, chunk == size - consumed ? Z_FINISH : Z_NO_FLUSH);
        consumed += chunk - s.avail_in;
        used = (size_t) ((char*) s.next_out - buffer);
        if (ret != Z_OK && ret != Z_BUF_ERROR && ret != Z_STREAM_END) {
            deflateEnd(&s);
            free(buffer);
            return RECON_SERIALIZATION_ERROR;
        }
    }
    deflateEnd(&s);
    *out = buffer;
    *outsize = used;
    return RECON_OK;
}

/* SHUFFLE (7.7) */

/* A msgpack array header: its length and size, false if the data does not start with one */
static bool array_header(const unsigned char* p, size_t size, size_t* n, size_t* head) {
    if (size >= 1 && p[0] >= 0x90 && p[0] <= 0x9f) {
        *n = p[0] & 0x0f;
        *head = 1;
    } else if (size >= 3 && p[0] == 0xdc) {
        *n = (size_t) p[1] << 8 | p[2];
        *head = 3;
    } else if (size >= 5 && p[0] == 0xdd) {
        *n = (size_t) recon_get_u32(p + 1);
        *head = 5;
    } else {
        return false;
    }
    return true;
}

/* The record size (5 or 9) if the n records after the array header are all one float width:
 * the bytes exactly n records, and every record's first byte (at stride apart) its marker */
static size_t float_records(const unsigned char* p, size_t size, size_t n, size_t head, size_t stride) {
    size_t record, k;
    unsigned char marker;
    if (n == 0 || (size - head) % n != 0) {
        return 0;
    }
    record = (size - head) / n;
    if (record != 5 && record != 9) {
        return 0;
    }
    marker = record == 5 ? 0xca : 0xcb;
    for (k = 0; k < n; k++) {
        if (p[head + k * (stride == 0 ? record : stride)] != marker) {
            return 0;
        }
    }
    return record;
}

recon_status recon_shuffle(const char* in, size_t size, char** out, bool* shuffled) {
    const unsigned char* p = (const unsigned char*) in;
    unsigned char* q;
    size_t n, head, record, k, b;
    *out = NULL;
    *shuffled = false;
    /* Only a column of at least one value, all float 64 or all float 32 */
    if (!array_header(p, size, &n, &head) || (record = float_records(p, size, n, head, 0)) == 0) {
        return RECON_OK;
    }
    q = (unsigned char*) malloc(size);
    if (q == NULL) {
        return RECON_OUT_OF_MEMORY;
    }
    memcpy(q, p, head);
    /* Plane b holds byte b of every record */
    for (k = 0; k < n; k++) {
        for (b = 0; b < record; b++) {
            q[head + b * n + k] = p[head + k * record + b];
        }
    }
    *out = (char*) q;
    *shuffled = true;
    return RECON_OK;
}

recon_status recon_unshuffle(const char* in, size_t size, char** out, size_t* outsize) {
    const unsigned char* p = (const unsigned char*) in;
    unsigned char* q;
    size_t n, head, record = 0, k, b;
    *out = NULL;
    *outsize = 0;
    if (!array_header(p, size, &n, &head)) {
        return RECON_DESERIALIZATION_ERROR;
    }
    /* No values: the array header alone. Else the first plane is n markers, one per record. */
    if (n == 0 ? size != head : (record = float_records(p, size, n, head, 1)) == 0) {
        return RECON_DESERIALIZATION_ERROR;
    }
    q = (unsigned char*) malloc(size);
    if (q == NULL) {
        return RECON_OUT_OF_MEMORY;
    }
    memcpy(q, p, head);
    for (k = 0; k < n; k++) {
        for (b = 0; b < record; b++) {
            q[head + k * record + b] = p[head + b * n + k];
        }
    }
    *out = (char*) q;
    *outsize = size;
    return RECON_OK;
}
