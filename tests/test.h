/*
 * Shared by the tests: CHECK counts failures and goes on
 *
 * Copyright (c) 2026 CAE Tech Limited
 * SPDX-License-Identifier: MIT
 */
#ifndef CRECON_TEST_H
#define CRECON_TEST_H

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "crecon.h"

static int failures = 0;

#define CHECK(cond, ...) \
    do { \
        if (!(cond)) { \
            failures++; \
            printf("FAILED line %d: ", __LINE__); \
            printf(__VA_ARGS__); \
            printf("\n"); \
        } \
    } while (0)

/* CHECK that a call returns a status, naming both if not */
#define CHECK_STATUS(call, expected) \
    do { \
        recon_status s_ = (call); \
        CHECK(s_ == (expected), "%s: %s (%d), expected %s", #call, recon_status_string(s_), (int) s_, \
                recon_status_string(expected)); \
    } while (0)

#define CHECK_OK(call) CHECK_STATUS(call, RECON_OK)

static inline int report(void) {
    printf("%d failure(s)\n", failures);
    return failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}

static inline int str_is(const msgpack_object* o, const char* s) {
    return o->type == MSGPACK_OBJECT_STR && o->via.str.size == strlen(s)
            && (o->via.str.size == 0 || memcmp(o->via.str.ptr, s, o->via.str.size) == 0);
}

static inline int meta_string_is(recon_meta* meta, const char* key, const char* expected) {
    const char* s;
    size_t n;
    return recon_meta_get_string(meta, key, &s, &n) == RECON_OK && n == strlen(expected) && memcmp(s, expected, n) == 0;
}

static inline size_t meta_size(recon_meta* meta) {
    size_t n = (size_t) -1;
    recon_meta_n_keys(meta, &n);
    return n;
}

#endif
