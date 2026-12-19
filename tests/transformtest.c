/*
 * Transform strings (recon-spec CLARIFICATIONS section 8): the grammar, x*s + o, booleans,
 * integers, writing them, and independence from the C locale's decimal point.
 *
 * Copyright (c) 2026 CAE Tech Limited
 * SPDX-License-Identifier: MIT
 */
#include <locale.h>
#include <math.h>
#include "test.h"

#define NONE 0
#define INV 1
#define AFF 2

/* A valid transform, seen through what it does to 3 and to true */
static void valid(const char* s, int kind, double scale, double offset) {
    double d = 0;
    bool b = false;
    double expected = kind == INV ? -3.0 : kind == AFF ? 3.0 * scale + offset : 3.0;
    CHECK(recon_transform_check(s) == RECON_OK, "\"%s\" should be valid", s ? s : "(null)");
    CHECK(recon_transform_apply_double(s, 3.0, &d) == RECON_OK && d == expected, "\"%s\" of 3 is %.17g, not %.17g", s ? s : "(null)", d, expected);
    CHECK(recon_transform_apply_bool(s, true, &b) == RECON_OK && b == (kind != INV), "\"%s\" of true", s ? s : "(null)");
}

static void invalid(const char* s) {
    double d = 0;
    CHECK(recon_transform_check(s) == RECON_INVALID_TRANSFORM, "\"%s\" should be invalid", s);
    CHECK(recon_transform_apply_double(s, 3.0, &d) == RECON_INVALID_TRANSFORM && d == 3.0, "\"%s\" leaves the value", s);
}

static void grammar(void) {
    valid(NULL, NONE, 1, 0);
    valid("", NONE, 1, 0);
    valid("   ", NONE, 1, 0);
    valid("inv", INV, 1, 0);
    valid(" i n v ", INV, 1, 0);
    valid("aff(2,1)", AFF, 2, 1);
    valid(" aff( 2.5e0 , -1 ) ", AFF, 2.5, -1);
    valid("aff(1.,.5)", AFF, 1, 0.5);
    valid("aff(+1E+2,-0.5e-1)", AFF, 100, -0.05);
    valid("aff(1 0,2)", AFF, 10, 2); /* spaces are ignored anywhere */
    valid("aff(0.1,1e-300)", AFF, 0.1, 1e-300);
    /* Not inv: aff(-1,0) leaves booleans unchanged */
    valid("aff(-1,0)", AFF, -1, 0);
    invalid("INV");
    invalid("inverse");
    invalid("aff(1,2");
    invalid("aff 1,2");
    invalid("aff(1;2)");
    invalid("aff(1,2,3)");
    invalid("aff(1)");
    invalid("aff(,1)");
    invalid("aff(.,1)");
    invalid("aff(1e,2)");
    invalid("aff(1e+,2)");
    invalid("aff(inf,0)");
    invalid("aff(nan,0)");
    invalid("aff(0x10,0)");
    invalid("aff(1,2)x");
    invalid("aff(1,,2)");
    invalid("aff(--1,2)");
}

static void apply(void) {
    double d = 0;
    /* Multiply, then add: 3*2 + 1 = 7, not (3 + 1)*2 = 8 */
    CHECK(recon_transform_apply_double("aff(2,1)", 3.0, &d) == RECON_OK && d == 7.0, "aff(2,1) of 3 is %g", d);
    CHECK_STATUS(recon_transform_apply_double("inv", 3.0, NULL), RECON_INVALID_ARGUMENT);
}

static double parsed_scale(const char* t) {
    double one = 0, zero = 0;
    recon_transform_apply_double(t, 0.0, &zero);
    recon_transform_apply_double(t, 1.0, &one);
    return one - zero;
}

static void create(void) {
    char t[64];
    double d = 0;
    CHECK(recon_transform_affine(2.5, -1.0, t, sizeof t) == RECON_OK && strcmp(t, "aff(2.5,-1)") == 0, "aff(2.5,-1) written as %s", t);
    CHECK(recon_transform_affine(0.1, 1e-300, t, sizeof t) == RECON_OK, "aff(0.1,1e-300)");
    CHECK(recon_transform_apply_double(t, 0.0, &d) == RECON_OK && d == 1e-300, "%s: the offset reads back exactly", t);
    CHECK(recon_transform_affine(1.0 / 3.0, 0.0, t, sizeof t) == RECON_OK && parsed_scale(t) == 1.0 / 3.0, "1/3 reads back exactly: %s", t);
    CHECK(recon_transform_affine(-1.0, 0.0, t, sizeof t) == RECON_OK && strcmp(t, "aff(-1,0)") == 0, "aff(-1,0)");
    CHECK(recon_transform_affine(-1.2345678901234567e-300, 9.8765432109876543e300, t, sizeof t) == RECON_OK
            && recon_transform_check(t) == RECON_OK && strlen(t) < 64, "the longest numbers fit: %s", t);
    CHECK_STATUS(recon_transform_affine(INFINITY, 0.0, t, sizeof t), RECON_INVALID_TRANSFORM);
    CHECK_STATUS(recon_transform_affine(1.0, NAN, t, sizeof t), RECON_INVALID_TRANSFORM);
    CHECK_STATUS(recon_transform_affine(2.5, -1.0, t, 11), RECON_BUFFER_TOO_SMALL);
    CHECK(recon_transform_affine(2.5, -1.0, t, 12) == RECON_OK && strcmp(t, "aff(2.5,-1)") == 0, "exactly room");
}

/* Writing and reading must not depend on the C locale's decimal point */
static void locale(void) {
    static const char* names[] = {"de_DE.UTF-8", "de_DE.utf8", "de_DE", "fr_FR.UTF-8", "German_Germany.1252", "German", NULL};
    char t[64];
    int i;
    for (i = 0; names[i] != NULL; i++) {
        if (setlocale(LC_NUMERIC, names[i]) != NULL && strcmp(localeconv()->decimal_point, ",") == 0) {
            break;
        }
    }
    if (names[i] == NULL) {
        printf("No locale with a decimal comma: skipping the locale checks\n");
        setlocale(LC_NUMERIC, "C");
        return;
    }
    printf("Locale %s\n", names[i]);
    valid("aff(2.5,-0.5)", AFF, 2.5, -0.5);
    CHECK(recon_transform_affine(2.5, -0.5, t, sizeof t) == RECON_OK && strcmp(t, "aff(2.5,-0.5)") == 0, "written as %s", t);
    CHECK_STATUS(recon_transform_check("aff(2,5,1)"), RECON_INVALID_TRANSFORM);
    setlocale(LC_NUMERIC, "C");
}

/* Aliases: an invalid transform is refused, an empty one is no transform; integers */
static void aliases(void) {
    recon_wall* wall;
    recon_wall_table* table;
    const char *signal, *transform;
    double d[2];
    int64_t i[2];
    msgpack_object v[2];
    size_t n;
    const int64_t row1[] = {3}, row2[] = {-2};
    CHECK_OK(recon_wall_create("transform.wll", &wall));
    CHECK_OK(recon_wall_add_table(wall, "T", &table));
    CHECK_OK(recon_wall_table_add_signal(table, "x"));
    CHECK_STATUS(recon_wall_table_add_alias(table, "bad", "x", "aff(1,2"), RECON_INVALID_TRANSFORM);
    CHECK_STATUS(recon_wall_table_add_alias(table, "y", "nothing", NULL), RECON_NOT_FOUND);
    CHECK_STATUS(recon_wall_table_add_alias(table, "x", "x", NULL), RECON_NAME_NOT_UNIQUE);
    CHECK_OK(recon_wall_table_add_alias(table, "y", "x", ""));
    CHECK_STATUS(recon_wall_table_add_alias(table, "z2", "y", NULL), RECON_NOT_FOUND); /* an alias of an alias */
    CHECK_OK(recon_wall_table_add_alias(table, "z", "x", "aff(2,1)"));
    CHECK_OK(recon_wall_table_add_alias(table, "r", "x", "aff(2.5,-1)"));
    CHECK_OK(recon_wall_table_add_alias(table, "q", "x", "aff(1,-0.25)"));
    CHECK_OK(recon_wall_table_add_alias(table, "m", "x", "inv"));
    CHECK_OK(recon_wall_table_write_row_int64(table, row1, 1));
    CHECK_OK(recon_wall_table_write_row_int64(table, row2, 1));
    CHECK_OK(recon_wall_close(wall));

    CHECK_OK(recon_wall_open("transform.wll", &wall));
    CHECK_OK(recon_wall_find_table(wall, "T", &table));
    CHECK(recon_wall_table_alias(table, 0, NULL, &signal, &transform) == RECON_OK && strcmp(signal, "x") == 0 && transform == NULL,
            "no t written for an empty transform");
    CHECK(recon_wall_table_read_double(table, "z", d, 2, &n) == RECON_OK && d[0] == 7.0 && d[1] == -3.0, "z is %g %g", d[0], d[1]);
    /* An affine integer is computed as a double, then rounded half away from zero */
    CHECK(recon_wall_table_read_int64(table, "r", i, 2, &n) == RECON_OK && i[0] == 7 && i[1] == -6, "r: 6.5 -> %lld, -6 -> %lld",
            (long long) i[0], (long long) i[1]);
    CHECK(recon_wall_table_read_int64(table, "q", i, 2, &n) == RECON_OK && i[0] == 3 && i[1] == -2, "q: 2.75 -> %lld, -2.25 -> %lld",
            (long long) i[0], (long long) i[1]);
    CHECK(recon_wall_table_read_value(table, "r", v, 2, &n) == RECON_OK && v[0].type == MSGPACK_OBJECT_FLOAT64 && v[0].via.f64 == 6.5,
            "aff of an integer is a float");
    CHECK(recon_wall_table_read_value(table, "m", v, 2, &n) == RECON_OK && v[0].type == MSGPACK_OBJECT_NEGATIVE_INTEGER
            && v[0].via.i64 == -3 && v[1].type == MSGPACK_OBJECT_POSITIVE_INTEGER && v[1].via.u64 == 2, "inv of an integer is an integer");
    CHECK_OK(recon_wall_close(wall));
}

int main(void) {
    grammar();
    apply();
    create();
    locale();
    aliases();
    return report();
}
