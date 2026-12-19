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

recon_status recon_transform_parse(const char* transform, recon_transform_parsed* out) {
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

double recon_transform_parsed_double(const recon_transform_parsed* t, double x) {
    switch (t->kind) {
        case RECON_TRANSFORM_INV:
            return -x;
        case RECON_TRANSFORM_AFF:
            return x * t->scale + t->offset;
        default:
            return x;
    }
}

static int round_to_int(double x) {
    if (x != x) {
        return 0;
    }
    if (x >= 2147483647.0) {
        return 2147483647;
    }
    if (x <= -2147483648.0) {
        return -2147483647 - 1;
    }
    return (int) (x < 0 ? x - 0.5 : x + 0.5);
}

int recon_transform_parsed_int(const recon_transform_parsed* t, int x) {
    switch (t->kind) {
        case RECON_TRANSFORM_INV:
            return x == -2147483647 - 1 ? 2147483647 : -x;
        case RECON_TRANSFORM_AFF:
            return round_to_int((double) x * t->scale + t->offset);
        default:
            return x;
    }
}

recon_booleantype recon_transform_parsed_boolean(const recon_transform_parsed* t, recon_booleantype x) {
    /* Booleans are not numbers: aff leaves them unchanged, inv is a logical not */
    if (t->kind == RECON_TRANSFORM_INV) {
        return x ? RECON_FALSE : RECON_TRUE;
    }
    return x;
}

msgpack_object recon_transform_parsed_object(const recon_transform_parsed* t, msgpack_object o) {
    msgpack_object r = o;
    double x;
    if (t->kind == RECON_TRANSFORM_NONE) {
        return o;
    }
    switch (o.type) {
        case MSGPACK_OBJECT_BOOLEAN:
            r.via.boolean = recon_transform_parsed_boolean(t, o.via.boolean ? RECON_TRUE : RECON_FALSE) ? true : false;
            return r;
        case MSGPACK_OBJECT_FLOAT32:
        case MSGPACK_OBJECT_FLOAT64:
            r.type = MSGPACK_OBJECT_FLOAT64;
            r.via.f64 = recon_transform_parsed_double(t, o.via.f64);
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
    r.via.f64 = recon_transform_parsed_double(t, x);
    return r;
}

/* Pass unallocated strings as parameters */
recon_status recon_transform_create_none(char** t) {
    *t = NULL;
    return RECON_OK;
}

recon_status recon_transform_create_inverse(char** t) {
    *t = recon_util_strdup("inv");
    return *t == NULL ? RECON_SERIALIZATION_ERROR : RECON_OK;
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

recon_status recon_transform_create_affine(char** t, double scale, double offset) {
    char s[64], o[64];
    size_t length;
    *t = NULL;
    if (!isfinite(scale) || !isfinite(offset)) {
        return RECON_INVALID_TRANSFORM;
    }
    if (scale == 1.0 && offset == 0.0) {
        return recon_transform_create_none(t);
    }
    format_number(s, sizeof s, scale);
    format_number(o, sizeof o, offset);
    length = strlen("aff(,)") + strlen(s) + strlen(o);
    *t = (char*) malloc(length + 1);
    if (*t == NULL) {
        return RECON_SERIALIZATION_ERROR;
    }
    snprintf(*t, length + 1, "aff(%s,%s)", s, o);
    return RECON_OK;
}

recon_status recon_transform_apply_double(const char* transform, double in, double* out) {
    recon_transform_parsed t;
    recon_status status = recon_transform_parse(transform, &t);
    *out = status == RECON_OK ? recon_transform_parsed_double(&t, in) : in;
    return status;
}

recon_status recon_transform_apply_int(const char* transform, int in, int* out) {
    recon_transform_parsed t;
    recon_status status = recon_transform_parse(transform, &t);
    *out = status == RECON_OK ? recon_transform_parsed_int(&t, in) : in;
    return status;
}

recon_status recon_transform_apply_boolean(const char* transform, recon_booleantype in, recon_booleantype* out) {
    recon_transform_parsed t;
    recon_status status = recon_transform_parse(transform, &t);
    *out = status == RECON_OK ? recon_transform_parsed_boolean(&t, in) : in;
    return status;
}
