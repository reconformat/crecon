/*
 * Replays files through a fuzz target without libFuzzer: `fuzz_wall FILE...`. Used as a test on
 * every compiler (the fixtures and tests/fuzz/regressions are its inputs), and to reproduce a
 * crash libFuzzer found. Each file is also replayed cut short at every length up to 1 KiB and at
 * 64 lengths beyond, and with single bytes changed at 128 places, so truncation and corruption
 * paths run even without a fuzzer (fewer in files over 16 KiB and 1 MiB, to keep it quick).
 *
 * Copyright (c) 2026 CAE Tech Limited
 * SPDX-License-Identifier: MIT
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size);

static unsigned char* read_file(const char* path, size_t* size) {
    FILE* f = fopen(path, "rb");
    unsigned char* data = NULL;
    long length;
    if (f == NULL) {
        return NULL;
    }
    if (fseek(f, 0, SEEK_END) == 0 && (length = ftell(f)) >= 0 && fseek(f, 0, SEEK_SET) == 0) {
        data = (unsigned char*) malloc((size_t) length + 1);
        if (data != NULL && fread(data, 1, (size_t) length, f) != (size_t) length) {
            free(data);
            data = NULL;
        }
        *size = (size_t) length;
    }
    fclose(f);
    return data;
}

int main(int argc, char** argv) {
    int i, failed = 0;
    size_t size, n, at, runs = 0, beyond, places;
    unsigned char* data;
    unsigned char* copy;
    for (i = 1; i < argc; i++) {
        data = read_file(argv[i], &size);
        if (data == NULL) {
            fprintf(stderr, "cannot read %s\n", argv[i]);
            failed = 1;
            continue;
        }
        copy = (unsigned char*) malloc(size + 1);
        if (copy == NULL) {
            free(data);
            return 1;
        }
        beyond = size > ((size_t) 1 << 20) ? 8 : 64;
        places = size > ((size_t) 1 << 20) ? 2 : size > 16384 ? 32 : 128;
        /* Whole, then cut short (into a buffer of exactly that size, so a read past it is seen) */
        for (n = size + 1; n-- > 0;) {
            if (n < size && n > 1024 && n % (size / beyond + 1) != 0) {
                continue;
            }
            unsigned char* cut = (unsigned char*) malloc(n > 0 ? n : 1);
            if (cut == NULL) {
                break;
            }
            memcpy(cut, data, n);
            LLVMFuzzerTestOneInput(cut, n);
            free(cut);
            runs++;
        }
        /* One byte changed, at a spread of places, to a few values */
        for (at = 0; at < size; at += size / places + 1) {
            static const unsigned char values[] = {0x00, 0xff, 0x7f, 0x80, 0xc0, 0xcf, 0xdb, 0xdd};
            size_t v;
            for (v = 0; v < sizeof values; v++) {
                memcpy(copy, data, size);
                copy[at] = values[v];
                LLVMFuzzerTestOneInput(copy, size);
                runs++;
            }
        }
        free(copy);
        free(data);
    }
    printf("%zu runs over %d file(s)\n", runs, argc - 1);
    return failed;
}
