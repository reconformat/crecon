/*
 * Alias transforms: the grammar, aff and inv (CLARIFICATIONS 8)
 *
 * Copyright (c) 2014-2015 CyDesign Limited
 * Copyright (c) 2026 CAE Tech Limited
 * SPDX-License-Identifier: MIT
 */
#include "crecon_impl.h"
#include <locale.h>
#include <math.h>

/*
 * Transform strings (recon-spec CLARIFICATIONS section 8):
 *   transform = "inv" / "aff(" number "," number ")"
 *   number    = [ "+" / "-" ] ( 1*DIGIT [ "." *DIGIT ] / "." 1*DIGIT ) [ exponent ]
 *   exponent  = ( "e" / "E" ) [ "+" / "-" ] 1*DIGIT
 * Spaces are ignored anywhere; numbers use "." whatever the locale.
 */

static int is_digit(char c) {
    return c >= '0' && c <= '9';
}

/* Whether s[0..n) matches the number rule */
static int is_number(const char* s, size_t n) {
    size_t i = 0, digits = 0;
    if (i < n && (s[i] == '+' || s[i] == '-')) {
        i++;
    }
    while (i < n && is_digit(s[i])) {
        i++;
        digits++;
    }
    if (i < n && s[i] == '.') {
        i++;
        while (i < n && is_digit(s[i])) {
            i++;
            digits++;
        }
    }
    if (digits == 0) {
        return 0;
    }
    if (i < n && (s[i] == 'e' || s[i] == 'E')) {
        i++;
        if (i < n && (s[i] == '+' || s[i] == '-')) {
            i++;
        }
        if (i >= n || !is_digit(s[i])) {
            return 0;
        }
        while (i < n && is_digit(s[i])) {
            i++;
        }
    }
    return i == n;
}

/* Converts a number already checked with is_number, whatever the C locale's decimal point */
static double to_double(const char* s, size_t n) {
    const char* point = localeconv()->decimal_point;
    size_t pointlength = (point != NULL && point[0] != '\0') ? strlen(point) : 1;
    char* buffer = (char*) malloc(n * pointlength + 1);
    size_t i, j = 0;
    double value;
    if (buffer == NULL) {
        return NAN;
    }
    for (i = 0; i < n; i++) {
        if (s[i] == '.' && point != NULL && point[0] != '\0') {
            memcpy(buffer + j, point, pointlength);
            j += pointlength;
        } else {
            buffer[j++] = s[i];
        }
    }
    buffer[j] = '\0';
    value = strtod(buffer, NULL);
    free(buffer);
    return value;
}

recon_status recon_transform_parse(const char* transform, recon_transform* out) {
    size_t length, i, n = 0, comma = 0, commas = 0;
    char* s;
    recon_status status = RECON_INVALID_TRANSFORM;
    out->kind = RECON_TRANSFORM_NONE;
    out->scale = 1.0;
    out->offset = 0.0;
    if (transform == NULL) {
        return RECON_OK;
    }
    length = strlen(transform);
    s = (char*) malloc(length + 1);
    if (s == NULL) {
        return RECON_INVALID_TRANSFORM;
    }
    for (i = 0; i < length; i++) {
        if (transform[i] != ' ') {
            s[n++] = transform[i];
        }
    }
    s[n] = '\0';
    if (n == 0) {
        status = RECON_OK;
    } else if (strcmp(s, "inv") == 0) {
        out->kind = RECON_TRANSFORM_INV;
        status = RECON_OK;
    } else if (n > 5 && memcmp(s, "aff(", 4) == 0 && s[n - 1] == ')') {
        for (i = 4; i < n - 1; i++) {
            if (s[i] == ',') {
                comma = i;
                commas++;
            }
        }
        if (commas == 1 && is_number(s + 4, comma - 4) && is_number(s + comma + 1, n - 2 - comma)) {
            out->kind = RECON_TRANSFORM_AFF;
            out->scale = to_double(s + 4, comma - 4);
            out->offset = to_double(s + comma + 1, n - 2 - comma);
            status = RECON_OK;
        }
    }
    free(s);
    return status;
}

double recon_transform_double(const recon_transform* t, double x) {
    switch (t->kind) {
        case RECON_TRANSFORM_INV:
            return -x;
        case RECON_TRANSFORM_AFF:
            return x * t->scale + t->offset;
        default:
            return x;
    }
}

bool recon_transform_bool(const recon_transform* t, bool x) {
    /* Booleans are not numbers: aff leaves them unchanged, inv is a logical not */
    return t->kind == RECON_TRANSFORM_INV ? !x : x;
}

msgpack_object recon_transform_value(const recon_transform* t, msgpack_object o) {
    msgpack_object r = o;
    double x;
    if (t->kind == RECON_TRANSFORM_NONE) {
        return o;
    }
    switch (o.type) {
        case MSGPACK_OBJECT_BOOLEAN:
            r.via.boolean = recon_transform_bool(t, o.via.boolean);
            return r;
        case MSGPACK_OBJECT_FLOAT32:
        case MSGPACK_OBJECT_FLOAT64:
            r.type = MSGPACK_OBJECT_FLOAT64;
            r.via.f64 = recon_transform_double(t, o.via.f64);
            return r;
        case MSGPACK_OBJECT_POSITIVE_INTEGER:
            if (t->kind == RECON_TRANSFORM_INV) {
                if (o.via.u64 == 0) {
                    return o;
                }
                if (o.via.u64 <= (uint64_t) INT64_MAX + 1) {
                    r.type = MSGPACK_OBJECT_NEGATIVE_INTEGER;
                    r.via.i64 = o.via.u64 == (uint64_t) INT64_MAX + 1 ? INT64_MIN : -(int64_t) o.via.u64;
                    return r;
                }
                /* Beyond the int64 range: negated as a double */
                r.type = MSGPACK_OBJECT_FLOAT64;
                r.via.f64 = -(double) o.via.u64;
                return r;
            }
            x = (double) o.via.u64;
            break;
        case MSGPACK_OBJECT_NEGATIVE_INTEGER:
            if (t->kind == RECON_TRANSFORM_INV) {
                r.type = MSGPACK_OBJECT_POSITIVE_INTEGER;
                r.via.u64 = o.via.i64 == INT64_MIN ? (uint64_t) INT64_MAX + 1 : (uint64_t) (-o.via.i64);
                return r;
            }
            x = (double) o.via.i64;
            break;
        default:
            return o;
    }
    /* An affine transform of an integer is a float (8.2.2) */
    r.type = MSGPACK_OBJECT_FLOAT64;
    r.via.f64 = recon_transform_double(t, x);
    return r;
}

/* The shortest %g form of x that reads back exactly, with "." as the decimal point */
static void format_number(char* out, size_t size, double x) {
    const char* point = localeconv()->decimal_point;
    char buffer[64];
    int precision;
    size_t i, j = 0, pointlength = (point != NULL && point[0] != '\0') ? strlen(point) : 0;
    for (precision = 1; precision <= 17; precision++) {
        snprintf(buffer, sizeof buffer, "%.*g", precision, x);
        if (strtod(buffer, NULL) == x) {
            break;
        }
    }
    for (i = 0; buffer[i] != '\0' && j + 1 < size;) {
        if (pointlength > 0 && strncmp(buffer + i, point, pointlength) == 0) {
            out[j++] = '.';
            i += pointlength;
        } else {
            out[j++] = buffer[i++];
        }
    }
    out[j] = '\0';
}

recon_status recon_transform_affine(double scale, double offset, char* buffer, size_t size) {
    char s[40], o[40];
    if (buffer == NULL) {
        return RECON_INVALID_ARGUMENT;
    }
    if (!isfinite(scale) || !isfinite(offset)) {
        return RECON_INVALID_TRANSFORM;
    }
    format_number(s, sizeof s, scale);
    format_number(o, sizeof o, offset);
    if (strlen(s) + strlen(o) + strlen("aff(,)") + 1 > size) {
        return RECON_BUFFER_TOO_SMALL;
    }
    snprintf(buffer, size, "aff(%s,%s)", s, o);
    return RECON_OK;
}

recon_status recon_transform_check(const char* transform) {
    recon_transform t;
    return recon_transform_parse(transform, &t);
}

recon_status recon_transform_apply_double(const char* transform, double in, double* out) {
    recon_transform t;
    recon_status status;
    if (out == NULL) {
        return RECON_INVALID_ARGUMENT;
    }
    status = recon_transform_parse(transform, &t);
    *out = status == RECON_OK ? recon_transform_double(&t, in) : in;
    return status;
}

recon_status recon_transform_apply_bool(const char* transform, bool in, bool* out) {
    recon_transform t;
    recon_status status;
    if (out == NULL) {
        return RECON_INVALID_ARGUMENT;
    }
    status = recon_transform_parse(transform, &t);
    *out = status == RECON_OK ? recon_transform_bool(&t, in) : in;
    return status;
}
