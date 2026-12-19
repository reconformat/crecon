/*
 * recon_io: reads and writes at absolute offsets, over FILE* (64-bit offsets) or callbacks
 *
 * Copyright (c) 2026 CAE Tech Limited
 * SPDX-License-Identifier: MIT
 */
/* 64-bit file offsets on POSIX (fseeko/ftello) */
#if !defined(_WIN32)
#define _FILE_OFFSET_BITS 64
#define _POSIX_C_SOURCE 200809L
#endif
#include "crecon_impl.h"

typedef struct {
    FILE* fp;
    uint64_t position; /* where the next read or write happens without a seek */
    bool known;
} file_context;

static int file_seek(file_context* f, uint64_t offset) {
    if (f->known && f->position == offset) {
        return 0;
    }
    if (offset > (uint64_t) INT64_MAX) {
        return -1;
    }
#if defined(_WIN32)
    if (_fseeki64(f->fp, (int64_t) offset, SEEK_SET) != 0) {
        return -1;
    }
#else
    if (fseeko(f->fp, (off_t) offset, SEEK_SET) != 0) {
        return -1;
    }
#endif
    f->position = offset;
    f->known = true;
    return 0;
}

static int64_t file_read_at(void* context, uint64_t offset, void* buffer, size_t size) {
    file_context* f = (file_context*) context;
    size_t got;
    if (file_seek(f, offset) != 0) {
        return -1;
    }
    got = fread(buffer, 1, size, f->fp);
    if (got < size && ferror(f->fp)) {
        f->known = false;
        return -1;
    }
    f->position += got;
    return (int64_t) got;
}

static int file_write_at(void* context, uint64_t offset, const void* buffer, size_t size) {
    file_context* f = (file_context*) context;
    if (file_seek(f, offset) != 0) {
        return -1;
    }
    if (fwrite(buffer, 1, size, f->fp) != size) {
        f->known = false;
        return -1;
    }
    f->position += size;
    return 0;
}

static int file_close(void* context) {
    file_context* f = (file_context*) context;
    int result = fclose(f->fp) == 0 ? 0 : -1;
    free(f);
    return result;
}

recon_status recon_io_file(const char* path, bool write, recon_io* io) {
    file_context* f = (file_context*) calloc(1, sizeof (file_context));
    if (f == NULL) {
        return RECON_OUT_OF_MEMORY;
    }
    /* Binary mode: no newline translation on Windows */
    f->fp = fopen(path, write ? "wb" : "rb");
    if (f->fp == NULL) {
        free(f);
        return write ? RECON_WRITE_ERROR : RECON_READ_ERROR;
    }
    f->known = true;
    memset(io, 0, sizeof (recon_io));
    io->context = f;
    io->read_at = file_read_at;
    io->write_at = file_write_at;
    io->close = file_close;
    return RECON_OK;
}

recon_status recon_io_read(const recon_io* io, uint64_t offset, void* buffer, size_t size, size_t* got) {
    int64_t n;
    *got = 0;
    while (*got < size) {
        n = io->read_at(io->context, offset + *got, (char*) buffer + *got, size - *got);
        if (n < 0) {
            return RECON_READ_ERROR;
        }
        if (n == 0) {
            break;
        }
        *got += (size_t) n;
    }
    return RECON_OK;
}

#define RECON_READ_CHUNK ((size_t) 1 << 20)

recon_status recon_io_read_alloc(const recon_io* io, uint64_t offset, size_t size, char** buffer, size_t* got) {
    char* data = NULL;
    char* grown;
    size_t allocated = 0, chunk, n;
    recon_status status;
    *got = 0;
    *buffer = NULL;
    do {
        chunk = size - *got < RECON_READ_CHUNK ? size - *got : RECON_READ_CHUNK;
        if (*got + chunk > allocated || data == NULL) {
            allocated = *got + chunk;
            grown = (char*) realloc(data, allocated > 0 ? allocated : 1);
            if (grown == NULL) {
                free(data);
                return RECON_OUT_OF_MEMORY;
            }
            data = grown;
        }
        status = recon_io_read(io, offset + *got, data + *got, chunk, &n);
        if (status != RECON_OK) {
            free(data);
            return status;
        }
        *got += n;
    } while (n == chunk && *got < size);
    *buffer = data;
    return RECON_OK;
}
