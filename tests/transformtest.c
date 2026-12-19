/*
 * Transform strings (recon-spec CLARIFICATIONS section 8): the grammar, x*s + o, booleans,
 * integers, writing them, and independence from the C locale's decimal point.
 */
#include <locale.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "crecon.h"
#include "crecon_impl.h"

static int failures = 0;

#define CHECK(cond, ...) do { if (!(cond)) { failures++; printf("FAILED line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static void valid(const char* s, int kind, double scale, double offset) {
    recon_transform_parsed t;
    recon_status status = recon_transform_parse(s, &t);
    CHECK(status == RECON_OK && t.kind == kind && t.scale == scale && t.offset == offset,
            "\"%s\": status %d kind %d scale %.17g offset %.17g", s ? s : "(null)", status, t.kind, t.scale, t.offset);
}

static void invalid(const char* s) {
    recon_transform_parsed t;
    CHECK(recon_transform_parse(s, &t) == RECON_INVALID_TRANSFORM, "\"%s\" should be invalid", s);
}

static void grammar(void) {
    valid(NULL, RECON_TRANSFORM_NONE, 1, 0);
    valid("", RECON_TRANSFORM_NONE, 1, 0);
    valid("   ", RECON_TRANSFORM_NONE, 1, 0);
    valid("inv", RECON_TRANSFORM_INV, 1, 0);
    valid(" i n v ", RECON_TRANSFORM_INV, 1, 0);
    valid("aff(2,1)", RECON_TRANSFORM_AFF, 2, 1);
    valid(" aff( 2.5e0 , -1 ) ", RECON_TRANSFORM_AFF, 2.5, -1);
    valid("aff(1.,.5)", RECON_TRANSFORM_AFF, 1, 0.5);
    valid("aff(+1E+2,-0.5e-1)", RECON_TRANSFORM_AFF, 100, -0.05);
    valid("aff(1 0,2)", RECON_TRANSFORM_AFF, 10, 2); /* spaces are ignored anywhere */
    valid("aff(0.1,1e-300)", RECON_TRANSFORM_AFF, 0.1, 1e-300);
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
    double d;
    int i;
    recon_booleantype b;
    /* Multiply, then add: 3*2 + 1 = 7, not (3 + 1)*2 = 8 */
    CHECK(recon_transform_apply_double("aff(2,1)", 3.0, &d) == RECON_OK && d == 7.0, "aff(2,1) of 3 is %g", d);
    CHECK(recon_transform_apply_double("inv", 3.0, &d) == RECON_OK && d == -3.0, "inv of 3 is %g", d);
    CHECK(recon_transform_apply_double(NULL, 3.0, &d) == RECON_OK && d == 3.0, "none of 3 is %g", d);
    CHECK(recon_transform_apply_double("bad", 3.0, &d) == RECON_INVALID_TRANSFORM && d == 3.0, "an invalid transform leaves the value");
    CHECK(recon_transform_apply_int("inv", 5, &i) == RECON_OK && i == -5, "inv of 5 is %d", i);
    CHECK(recon_transform_apply_int("aff(2.5,-1)", 3, &i) == RECON_OK && i == 7, "aff(2.5,-1) of 3 rounds 6.5 to %d", i);
    CHECK(recon_transform_apply_int("aff(1,-0.25)", -2, &i) == RECON_OK && i == -2, "aff(1,-0.25) of -2 rounds -2.25 to %d", i);
    /* Booleans are not numbers: aff leaves them, inv is not */
    CHECK(recon_transform_apply_boolean("aff(2,1)", RECON_TRUE, &b) == RECON_OK && b == RECON_TRUE, "aff leaves a boolean");
    CHECK(recon_transform_apply_boolean("aff(-1,0)", RECON_FALSE, &b) == RECON_OK && b == RECON_FALSE, "aff(-1,0) leaves a boolean");
    CHECK(recon_transform_apply_boolean("inv", RECON_TRUE, &b) == RECON_OK && b == RECON_FALSE, "inv of true");
}

static void objects(void) {
    recon_transform_parsed inv, aff;
    msgpack_object o, r;
    recon_transform_parse("inv", &inv);
    recon_transform_parse("aff(2,0.5)", &aff);
    memset(&o, 0, sizeof o);
    o.type = MSGPACK_OBJECT_POSITIVE_INTEGER;
    o.via.u64 = 3;
    r = recon_transform_parsed_object(&inv, o);
    CHECK(r.type == MSGPACK_OBJECT_NEGATIVE_INTEGER && r.via.i64 == -3, "inv of the integer 3");
    r = recon_transform_parsed_object(&aff, o);
    CHECK(r.type == MSGPACK_OBJECT_FLOAT64 && r.via.f64 == 6.5, "aff of an integer is a float");
    o.type = MSGPACK_OBJECT_NEGATIVE_INTEGER;
    o.via.i64 = -2;
    r = recon_transform_parsed_object(&inv, o);
    CHECK(r.type == MSGPACK_OBJECT_POSITIVE_INTEGER && r.via.u64 == 2, "inv of the integer -2");
    o.type = MSGPACK_OBJECT_STR;
    o.via.str.ptr = "a";
    o.via.str.size = 1;
    r = recon_transform_parsed_object(&inv, o);
    CHECK(r.type == MSGPACK_OBJECT_STR && r.via.str.ptr == o.via.str.ptr, "inv leaves a string");
}

static void create(void) {
    char* t = NULL;
    recon_transform_parsed p;
    CHECK(recon_transform_create_affine(&t, 2.5, -1.0) == RECON_OK && t != NULL && strcmp(t, "aff(2.5,-1)") == 0, "aff(2.5,-1) written as %s", t ? t : "(null)");
    free(t);
    CHECK(recon_transform_create_affine(&t, 0.1, 1e-300) == RECON_OK && t != NULL, "aff(0.1,1e-300)");
    CHECK(t != NULL && recon_transform_parse(t, &p) == RECON_OK && p.scale == 0.1 && p.offset == 1e-300, "%s reads back exactly", t ? t : "(null)");
    free(t);
    CHECK(recon_transform_create_affine(&t, 1.0 / 3.0, 0.0) == RECON_OK && recon_transform_parse(t, &p) == RECON_OK && p.scale == 1.0 / 3.0, "1/3 reads back exactly");
    free(t);
    /* Not inv: aff(-1,0) leaves booleans unchanged */
    CHECK(recon_transform_create_affine(&t, -1.0, 0.0) == RECON_OK && t != NULL && strcmp(t, "aff(-1,0)") == 0, "aff(-1,0)");
    free(t);
    CHECK(recon_transform_create_affine(&t, 1.0, 0.0) == RECON_OK && t == NULL, "aff(1,0) is no transform");
    CHECK(recon_transform_create_affine(&t, INFINITY, 0.0) == RECON_INVALID_TRANSFORM && t == NULL, "infinite scale");
    CHECK(recon_transform_create_affine(&t, 1.0, NAN) == RECON_INVALID_TRANSFORM && t == NULL, "NaN offset");
    CHECK(recon_transform_create_inverse(&t) == RECON_OK && strcmp(t, "inv") == 0, "inv");
    free(t);
}

/* Writing and reading must not depend on the C locale's decimal point */
static void locale(void) {
    static const char* names[] = {"de_DE.UTF-8", "de_DE.utf8", "de_DE", "fr_FR.UTF-8", "German_Germany.1252", "German", NULL};
    char* t = NULL;
    recon_transform_parsed p;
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
    valid("aff(2.5,-0.5)", RECON_TRANSFORM_AFF, 2.5, -0.5);
    CHECK(recon_transform_create_affine(&t, 2.5, -0.5) == RECON_OK && t != NULL && strcmp(t, "aff(2.5,-0.5)") == 0, "written as %s", t ? t : "(null)");
    free(t);
    CHECK(recon_transform_parse("aff(2,5,1)", &p) == RECON_INVALID_TRANSFORM, "a comma is not a decimal point");
    setlocale(LC_NUMERIC, "C");
}

/* Aliases: an invalid transform is refused, an empty one is no transform */
static void aliases(void) {
    recon_wall wall;
    recon_wall_table table;
    char* of;
    char* transform;
    double values[1];
    CHECK(recon_wall_create("transform.wll", 1, 0, &wall) == RECON_OK, "create");
    CHECK(recon_wall_add_table(wall, "T", 1, 2, &table) == RECON_OK, "table");
    CHECK(recon_wall_table_add_signal(table, "x") == RECON_OK, "signal");
    CHECK(recon_wall_table_add_alias(table, "bad", "x", "aff(1,2") == RECON_INVALID_TRANSFORM, "invalid transform refused");
    CHECK(recon_wall_table_add_alias(table, "y", "nothing", NULL) == RECON_NOT_FOUND, "alias of a missing signal");
    CHECK(recon_wall_table_add_alias(table, "x", "x", NULL) == RECON_NAME_NOT_UNIQUE, "alias named as a signal");
    CHECK(recon_wall_table_add_alias(table, "y", "x", "") == RECON_OK, "empty transform");
    CHECK(recon_wall_table_add_alias(table, "z", "x", "aff(2,1)") == RECON_OK, "aff");
    CHECK(recon_wall_table_start_row(table) == RECON_OK && recon_wall_table_row_add_double(table, 3.0) == RECON_OK
            && recon_wall_table_end_row(table) == RECON_OK, "row");
    CHECK(recon_wall_close(wall) == RECON_OK, "close");
    CHECK(recon_wall_open("transform.wll", &wall) == RECON_OK, "open");
    CHECK(recon_wall_find_table(wall, "T", &table) == RECON_OK, "find table");
    CHECK(recon_wall_table_find_alias(table, "y", &of, &transform) == RECON_OK && transform == NULL, "no t written for an empty transform");
    CHECK(recon_wall_table_get_signal_double(table, "z", values) == RECON_OK && values[0] == 7.0, "z is %g", values[0]);
    CHECK(recon_wall_close(wall) == RECON_OK, "close");
}

int main(void) {
    grammar();
    apply();
    objects();
    create();
    locale();
    aliases();
    printf("%d failure(s)\n", failures);
    return failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
