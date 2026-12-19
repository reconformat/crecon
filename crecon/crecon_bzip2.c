/*
 * bzip2 compression and decompression for compressed melds (CLARIFICATIONS 7), when crecon has bzip2
 *
 * Copyright (c) 2026 CAE Tech Limited
 * SPDX-License-Identifier: MIT
 */
#include "crecon_impl.h"

#ifdef CRECON_HAVE_BZIP2
#include <limits.h>
#include <bzlib.h>

#ifdef BZ_NO_STDIO
/* bzip2 built without stdio calls this on an internal inconsistency, and must not return */
void bz_internal_error(int errcode);
void bz_internal_error(int errcode) {
    (void) errcode;
    abort();
}
#endif

/* Decompresses the streams one after another, as a block may hold more than one */
recon_status recon_bunzip2(const char* in, size_t size, char** out, size_t* outsize) {
    bz_stream s;
    char* buffer = NULL;
    char* grown;
    size_t allocated = 0, used = 0, consumed = 0;
    size_t chunk;
    int ret;
    *out = NULL;
    *outsize = 0;
    /* The signature of a bzip2 stream: anything else is not bzip2 (7.1) */
    if (size < 3 || memcmp(in, "BZh", 3) != 0) {
        return RECON_DESERIALIZATION_ERROR;
    }
    while (consumed < size) {
        memset(&s, 0, sizeof s);
        if (BZ2_bzDecompressInit(&s, 0, 0) != BZ_OK) {
            free(buffer);
            return RECON_OUT_OF_MEMORY;
        }
        do {
            if (used == allocated) {
                allocated = allocated == 0 ? (size < 1024 ? 4096 : size * 4) : allocated * 2;
                grown = (char*) realloc(buffer, allocated);
                if (grown == NULL) {
                    BZ2_bzDecompressEnd(&s);
                    free(buffer);
                    return RECON_OUT_OF_MEMORY;
                }
                buffer = grown;
            }
            /* bzip2 counts in unsigned int: feed and fill at most that much at a time */
            chunk = size - consumed < UINT_MAX ? size - consumed : UINT_MAX;
            s.next_in = (char*) in + consumed;
            s.avail_in = (unsigned int) chunk;
            s.next_out = buffer + used;
            s.avail_out = (unsigned int) (allocated - used < UINT_MAX ? allocated - used : UINT_MAX);
            ret = BZ2_bzDecompress(&s);
            consumed += chunk - s.avail_in;
            used = (size_t) (s.next_out - buffer);
            /* No progress with input left and room to write: the stream is damaged or cut short */
            if (ret == BZ_OK && consumed == size && s.avail_out > 0) {
                ret = BZ_UNEXPECTED_EOF;
            }
        } while (ret == BZ_OK);
        BZ2_bzDecompressEnd(&s);
        if (ret != BZ_STREAM_END) {
            free(buffer);
            return RECON_DESERIALIZATION_ERROR;
        }
    }
    *out = buffer;
    *outsize = used;
    return RECON_OK;
}

/* One stream at the largest block size (900 kB), as pyrecon and Python's bz2 write */
recon_status recon_bzip2(const char* in, size_t size, char** out, size_t* outsize) {
    bz_stream s;
    char* buffer;
    char* grown;
    size_t allocated, used = 0, consumed = 0, chunk;
    int ret;
    *out = NULL;
    *outsize = 0;
    /* bzip2's worst case is about 1% larger than its input, plus 600 bytes */
    allocated = size + size / 100 + 1024;
    buffer = (char*) malloc(allocated);
    if (buffer == NULL) {
        return RECON_OUT_OF_MEMORY;
    }
    memset(&s, 0, sizeof s);
    /* Block size in 100 kB: no larger than the data needs (the same output, as one block either
       way, with far less memory to write and to read), up to bzip2's best, 9 */
    if (BZ2_bzCompressInit(&s, size >= 800000 ? 9 : (int) (size / 100000) + 1, 0, 0) != BZ_OK) {
        free(buffer);
        return RECON_OUT_OF_MEMORY;
    }
    do {
        if (used == allocated) {
            allocated *= 2;
            grown = (char*) realloc(buffer, allocated);
            if (grown == NULL) {
                BZ2_bzCompressEnd(&s);
                free(buffer);
                return RECON_OUT_OF_MEMORY;
            }
            buffer = grown;
        }
        chunk = size - consumed < UINT_MAX ? size - consumed : UINT_MAX;
        s.next_in = (char*) in + consumed;
        s.avail_in = (unsigned int) chunk;
        s.next_out = buffer + used;
        s.avail_out = (unsigned int) (allocated - used < UINT_MAX ? allocated - used : UINT_MAX);
        /* Finish once the last of the input has been given */
        ret = BZ2_bzCompress(&s, chunk == size - consumed ? BZ_FINISH : BZ_RUN);
        consumed += chunk - s.avail_in;
        used = (size_t) (s.next_out - buffer);
    } while (ret == BZ_RUN_OK || ret == BZ_FINISH_OK);
    BZ2_bzCompressEnd(&s);
    if (ret != BZ_STREAM_END) {
        free(buffer);
        return RECON_SERIALIZATION_ERROR;
    }
    *out = buffer;
    *outsize = used;
    return RECON_OK;
}

#else

recon_status recon_bunzip2(const char* in, size_t size, char** out, size_t* outsize) {
    (void) in;
    (void) size;
    *out = NULL;
    *outsize = 0;
    return RECON_UNSUPPORTED;
}

recon_status recon_bzip2(const char* in, size_t size, char** out, size_t* outsize) {
    return recon_bunzip2(in, size, out, outsize);
}

#endif
