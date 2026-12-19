/*
 * bzip2 decompression for compressed melds (CLARIFICATIONS 7), when crecon has bzip2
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

#else

recon_status recon_bunzip2(const char* in, size_t size, char** out, size_t* outsize) {
    (void) in;
    (void) size;
    *out = NULL;
    *outsize = 0;
    return RECON_UNSUPPORTED;
}

#endif
