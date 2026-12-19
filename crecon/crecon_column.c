/*
 * Columns, wall or meld: the conversions every read_* uses
 *
 * Copyright (c) 2026 CAE Tech Limited
 * SPDX-License-Identifier: MIT
 */
#include "crecon_impl.h"
#include <math.h>

static const msgpack_object* cell(const recon_column* c, size_t r) {
    return c->array != NULL ? &(c->array->ptr[r]) : &(c->rows[r]->ptr[c->column]);
}

/* A cell, transformed */
static msgpack_object value(const recon_column* c, const recon_transform* t, size_t r) {
    return recon_transform_value(t, *cell(c, r));
}

double recon_object_to_double(const msgpack_object* o) {
    switch (o->type) {
        case MSGPACK_OBJECT_FLOAT32:
        case MSGPACK_OBJECT_FLOAT64:
            return o->via.f64;
        case MSGPACK_OBJECT_POSITIVE_INTEGER:
            return (double) o->via.u64;
        case MSGPACK_OBJECT_NEGATIVE_INTEGER:
            return (double) o->via.i64;
        case MSGPACK_OBJECT_BOOLEAN:
            return o->via.boolean ? 1.0 : 0.0;
        default:
            return NAN;
    }
}

static int64_t to_int64(const msgpack_object* o) {
    double x;
    switch (o->type) {
        case MSGPACK_OBJECT_POSITIVE_INTEGER:
            return o->via.u64 > (uint64_t) INT64_MAX ? INT64_MAX : (int64_t) o->via.u64;
        case MSGPACK_OBJECT_NEGATIVE_INTEGER:
            return o->via.i64;
        case MSGPACK_OBJECT_BOOLEAN:
            return o->via.boolean ? 1 : 0;
        case MSGPACK_OBJECT_FLOAT32:
        case MSGPACK_OBJECT_FLOAT64:
            x = o->via.f64;
            if (isnan(x)) {
                return 0;
            }
            /* Half away from zero, saturating */
            x = x < 0 ? ceil(x - 0.5) : floor(x + 0.5);
            if (x >= 9223372036854775808.0) {
                return INT64_MAX;
            }
            if (x < -9223372036854775808.0) {
                return INT64_MIN;
            }
            return (int64_t) x;
        default:
            return 0;
    }
}

static bool to_bool(const msgpack_object* o) {
    switch (o->type) {
        case MSGPACK_OBJECT_BOOLEAN:
            return o->via.boolean;
        case MSGPACK_OBJECT_POSITIVE_INTEGER:
            return o->via.u64 != 0;
        case MSGPACK_OBJECT_NEGATIVE_INTEGER:
            return o->via.i64 != 0;
        case MSGPACK_OBJECT_FLOAT32:
        case MSGPACK_OBJECT_FLOAT64:
            return o->via.f64 != 0.0;
        default:
            return false;
    }
}

void recon_column_read_double(const recon_column* c, const recon_transform* t, double* values) {
    size_t r;
    msgpack_object o;
    for (r = 0; r < c->n; r++) {
        o = value(c, t, r);
        values[r] = recon_object_to_double(&o);
    }
}

void recon_column_read_float(const recon_column* c, const recon_transform* t, float* values) {
    size_t r;
    msgpack_object o;
    for (r = 0; r < c->n; r++) {
        o = value(c, t, r);
        values[r] = (float) recon_object_to_double(&o);
    }
}

void recon_column_read_int64(const recon_column* c, const recon_transform* t, int64_t* values) {
    size_t r;
    msgpack_object o;
    for (r = 0; r < c->n; r++) {
        o = value(c, t, r);
        values[r] = to_int64(&o);
    }
}

void recon_column_read_bool(const recon_column* c, const recon_transform* t, bool* values) {
    size_t r;
    msgpack_object o;
    for (r = 0; r < c->n; r++) {
        o = value(c, t, r);
        values[r] = to_bool(&o);
    }
}

void recon_column_read_value(const recon_column* c, const recon_transform* t, msgpack_object* values) {
    size_t r;
    for (r = 0; r < c->n; r++) {
        values[r] = value(c, t, r);
    }
}

recon_column_type recon_column_type_of(const recon_column* c, const recon_transform* t) {
    size_t r;
    msgpack_object o;
    bool allbool = true, allint = true, allnum = true, inexact = false;
    /* A double holds integers up to 2^53 exactly */
    const uint64_t exact = (uint64_t) 1 << 53;
    if (c->n == 0) {
        return RECON_COLUMN_EMPTY;
    }
    for (r = 0; r < c->n && (allbool || allnum); r++) {
        o = value(c, t, r);
        switch (o.type) {
            case MSGPACK_OBJECT_BOOLEAN:
                allint = allnum = false;
                break;
            case MSGPACK_OBJECT_POSITIVE_INTEGER:
                allbool = false;
                allint = allint && o.via.u64 <= (uint64_t) INT64_MAX;
                inexact = inexact || o.via.u64 > exact;
                break;
            case MSGPACK_OBJECT_NEGATIVE_INTEGER:
                allbool = false;
                inexact = inexact || o.via.i64 < -(int64_t) exact;
                break;
            case MSGPACK_OBJECT_FLOAT32:
            case MSGPACK_OBJECT_FLOAT64:
                allbool = allint = false;
                break;
            default:
                allbool = allint = allnum = false;
                break;
        }
    }
    return allbool ? RECON_COLUMN_BOOL : allint ? RECON_COLUMN_INT64 : allnum && !inexact ? RECON_COLUMN_DOUBLE : RECON_COLUMN_MIXED;
}
