#include "crecon_impl.h"
#include <math.h>

/* DECLARING */

recon_status recon_wall_table_new(recon_wall* wall, const char* name, recon_wall_table** out) {
    recon_wall_table* table;
    if (!recon_grow((void**) &(wall->tables), &(wall->atables), wall->ntables, sizeof (recon_wall_table*))) {
        return RECON_OUT_OF_MEMORY;
    }
    table = (recon_wall_table*) calloc(1, sizeof (recon_wall_table));
    if (table == NULL) {
        return RECON_OUT_OF_MEMORY;
    }
    table->name = recon_strdup(name);
    if (table->name == NULL) {
        free(table);
        return RECON_OUT_OF_MEMORY;
    }
    table->wall = wall;
    table->vmeta.type = MSGPACK_OBJECT_NIL;
    recon_meta_init(&(table->meta), wall);
    wall->tables[wall->ntables++] = table;
    *out = table;
    return RECON_OK;
}

static void meta_free(recon_meta* meta) {
    if (meta != NULL) {
        recon_meta_destroy(meta);
        free(meta);
    }
}

void recon_wall_table_free(recon_wall_table* table) {
    size_t i;
    for (i = 0; i < table->nsignals; i++) {
        free(table->signals[i].name);
        meta_free(table->signals[i].meta);
    }
    free(table->signals);
    for (i = 0; i < table->naliases; i++) {
        free(table->aliases[i].name);
        free(table->aliases[i].signal);
        free(table->aliases[i].transform);
        meta_free(table->aliases[i].meta);
    }
    free(table->aliases);
    recon_meta_destroy(&(table->meta));
    free(table->rows);
    free(table->name);
    free(table);
}

recon_status recon_wall_add_table(recon_wall* wall, const char* name, recon_wall_table** table) {
    recon_status status = recon_wall_can_declare(wall);
    if (status != RECON_OK) {
        return status;
    }
    if (name == NULL || table == NULL) {
        return RECON_INVALID_ARGUMENT;
    }
    /* Tables and objects share one namespace (CLARIFICATIONS 4.1) */
    if (recon_wall_name_taken(wall, name)) {
        return RECON_NAME_NOT_UNIQUE;
    }
    return recon_wall_table_new(wall, name, table);
}

static long find_signal(const recon_wall_table* table, const char* name) {
    size_t i;
    for (i = 0; i < table->nsignals; i++) {
        if (strcmp(table->signals[i].name, name) == 0) {
            return (long) i;
        }
    }
    return -1;
}

static long find_alias(const recon_wall_table* table, const char* name) {
    size_t i;
    for (i = 0; i < table->naliases; i++) {
        if (strcmp(table->aliases[i].name, name) == 0) {
            return (long) i;
        }
    }
    return -1;
}

recon_status recon_wall_table_add_signal_unchecked(recon_wall_table* table, const char* name) {
    char* copy;
    if (!recon_grow((void**) &(table->signals), &(table->asignals), table->nsignals, sizeof (recon_signal))) {
        return RECON_OUT_OF_MEMORY;
    }
    copy = recon_strdup(name);
    if (copy == NULL) {
        return RECON_OUT_OF_MEMORY;
    }
    table->signals[table->nsignals].name = copy;
    table->signals[table->nsignals].meta = NULL;
    table->nsignals++;
    return RECON_OK;
}

recon_status recon_wall_table_add_alias_unchecked(recon_wall_table* table, const char* name, const char* signal, const char* transform) {
    recon_alias* alias;
    if (!recon_grow((void**) &(table->aliases), &(table->aaliases), table->naliases, sizeof (recon_alias))) {
        return RECON_OUT_OF_MEMORY;
    }
    alias = &(table->aliases[table->naliases]);
    memset(alias, 0, sizeof (recon_alias));
    alias->name = recon_strdup(name);
    alias->signal = recon_strdup(signal);
    /* "" is no transform (8.1) */
    alias->transform = transform != NULL && transform[0] != '\0' ? recon_strdup(transform) : NULL;
    if (alias->name == NULL || alias->signal == NULL || (transform != NULL && transform[0] != '\0' && alias->transform == NULL)) {
        free(alias->name);
        free(alias->signal);
        free(alias->transform);
        return RECON_OUT_OF_MEMORY;
    }
    table->naliases++;
    return RECON_OK;
}

recon_status recon_wall_table_add_signal(recon_wall_table* table, const char* name) {
    recon_status status;
    if (table == NULL || name == NULL) {
        return RECON_INVALID_ARGUMENT;
    }
    status = recon_wall_can_declare(table->wall);
    if (status != RECON_OK) {
        return status;
    }
    /* Signals and aliases share one namespace (4.2) */
    if (find_signal(table, name) >= 0 || find_alias(table, name) >= 0) {
        return RECON_NAME_NOT_UNIQUE;
    }
    return recon_wall_table_add_signal_unchecked(table, name);
}

recon_status recon_wall_table_add_alias(recon_wall_table* table, const char* name, const char* signal, const char* transform) {
    recon_status status;
    if (table == NULL || name == NULL || signal == NULL) {
        return RECON_INVALID_ARGUMENT;
    }
    status = recon_wall_can_declare(table->wall);
    if (status != RECON_OK) {
        return status;
    }
    if (find_signal(table, name) >= 0 || find_alias(table, name) >= 0) {
        return RECON_NAME_NOT_UNIQUE;
    }
    /* An alias's base is a signal (5.2) */
    if (find_signal(table, signal) < 0) {
        return RECON_NOT_FOUND;
    }
    status = recon_transform_check(transform);
    if (status != RECON_OK) {
        return status;
    }
    return recon_wall_table_add_alias_unchecked(table, name, signal, transform);
}

recon_status recon_wall_table_name(recon_wall_table* table, const char** name) {
    if (table == NULL || name == NULL) {
        return RECON_INVALID_ARGUMENT;
    }
    *name = table->name;
    return RECON_OK;
}

recon_status recon_wall_table_meta(recon_wall_table* table, recon_meta** meta) {
    if (table == NULL || meta == NULL) {
        return RECON_INVALID_ARGUMENT;
    }
    *meta = &(table->meta);
    return RECON_OK;
}

recon_status recon_wall_table_n_signals(recon_wall_table* table, size_t* n) {
    if (table == NULL || n == NULL) {
        return RECON_INVALID_ARGUMENT;
    }
    *n = table->nsignals;
    return RECON_OK;
}

recon_status recon_wall_table_n_aliases(recon_wall_table* table, size_t* n) {
    if (table == NULL || n == NULL) {
        return RECON_INVALID_ARGUMENT;
    }
    *n = table->naliases;
    return RECON_OK;
}

recon_status recon_wall_table_signal_name(recon_wall_table* table, size_t index, const char** name) {
    if (table == NULL || name == NULL) {
        return RECON_INVALID_ARGUMENT;
    }
    if (index >= table->nsignals) {
        return RECON_NOT_FOUND;
    }
    *name = table->signals[index].name;
    return RECON_OK;
}

recon_status recon_wall_table_alias(recon_wall_table* table, size_t index, const char** name, const char** signal, const char** transform) {
    if (table == NULL) {
        return RECON_INVALID_ARGUMENT;
    }
    if (index >= table->naliases) {
        return RECON_NOT_FOUND;
    }
    if (name != NULL) {
        *name = table->aliases[index].name;
    }
    if (signal != NULL) {
        *signal = table->aliases[index].signal;
    }
    if (transform != NULL) {
        *transform = table->aliases[index].transform;
    }
    return RECON_OK;
}

recon_status recon_wall_table_variable_meta(recon_wall_table* table, const char* variable, recon_meta** meta) {
    recon_meta** slot;
    long i;
    recon_status status;
    if (table == NULL || variable == NULL || meta == NULL) {
        return RECON_INVALID_ARGUMENT;
    }
    i = find_signal(table, variable);
    if (i >= 0) {
        slot = &(table->signals[i].meta);
    } else if ((i = find_alias(table, variable)) >= 0) {
        slot = &(table->aliases[i].meta);
    } else {
        return RECON_NOT_FOUND;
    }
    status = recon_meta_get_or_make(slot, table->wall);
    if (status != RECON_OK) {
        return status;
    }
    if (table->wall->reading) {
        recon_meta_set_map(*slot, recon_map_find(&(table->vmeta), variable));
    }
    *meta = *slot;
    return RECON_OK;
}

/* WRITING ROWS */

recon_status recon_wall_table_begin_row(recon_wall_table* table) {
    recon_wall* wall;
    recon_status status;
    if (table == NULL) {
        return RECON_INVALID_ARGUMENT;
    }
    wall = table->wall;
    if (wall->reading) {
        return RECON_WRONG_MODE;
    }
    if (wall->rowtable != NULL) {
        return RECON_INCOMPLETE_ROW;
    }
    if (wall->fieldobject != NULL) {
        return RECON_INCOMPLETE_FIELD;
    }
    status = recon_wall_begin_entry(wall);
    if (status != RECON_OK) {
        return status;
    }
    msgpack_pack_map(&(wall->pk), 1);
    recon_pack_string(&(wall->pk), table->name);
    msgpack_pack_array(&(wall->pk), table->nsignals);
    wall->rowtable = table;
    wall->rowvalues = 0;
    return RECON_OK;
}

/* The packer for the next value of the table's row */
static recon_status next_value(recon_wall_table* table, msgpack_packer** pk) {
    if (table == NULL) {
        return RECON_INVALID_ARGUMENT;
    }
    if (table->wall->reading) {
        return RECON_WRONG_MODE;
    }
    if (table->wall->rowtable != table || table->wall->rowvalues >= table->nsignals) {
        return RECON_INCOMPLETE_ROW;
    }
    table->wall->rowvalues++;
    *pk = &(table->wall->pk);
    return RECON_OK;
}

recon_status recon_wall_table_write_double(recon_wall_table* table, double value) {
    msgpack_packer* pk;
    recon_status status = next_value(table, &pk);
    if (status == RECON_OK) {
        msgpack_pack_double(pk, value);
    }
    return status;
}

recon_status recon_wall_table_write_float(recon_wall_table* table, float value) {
    msgpack_packer* pk;
    recon_status status = next_value(table, &pk);
    if (status == RECON_OK) {
        msgpack_pack_float(pk, value);
    }
    return status;
}

recon_status recon_wall_table_write_int64(recon_wall_table* table, int64_t value) {
    msgpack_packer* pk;
    recon_status status = next_value(table, &pk);
    if (status == RECON_OK) {
        msgpack_pack_int64(pk, value);
    }
    return status;
}

recon_status recon_wall_table_write_uint64(recon_wall_table* table, uint64_t value) {
    msgpack_packer* pk;
    recon_status status = next_value(table, &pk);
    if (status == RECON_OK) {
        msgpack_pack_uint64(pk, value);
    }
    return status;
}

recon_status recon_wall_table_write_bool(recon_wall_table* table, bool value) {
    msgpack_packer* pk;
    recon_status status = next_value(table, &pk);
    if (status == RECON_OK) {
        if (value) {
            msgpack_pack_true(pk);
        } else {
            msgpack_pack_false(pk);
        }
    }
    return status;
}

recon_status recon_wall_table_write_string(recon_wall_table* table, const char* value) {
    msgpack_packer* pk;
    recon_status status;
    if (value == NULL) {
        return RECON_INVALID_ARGUMENT;
    }
    status = next_value(table, &pk);
    if (status == RECON_OK) {
        recon_pack_string(pk, value);
    }
    return status;
}

recon_status recon_wall_table_write_nil(recon_wall_table* table) {
    msgpack_packer* pk;
    recon_status status = next_value(table, &pk);
    if (status == RECON_OK) {
        msgpack_pack_nil(pk);
    }
    return status;
}

recon_status recon_wall_table_write_value(recon_wall_table* table, const msgpack_object* value) {
    msgpack_packer* pk;
    recon_status status;
    if (value == NULL) {
        return RECON_INVALID_ARGUMENT;
    }
    status = next_value(table, &pk);
    if (status == RECON_OK) {
        msgpack_pack_object(pk, *value);
    }
    return status;
}

recon_status recon_wall_table_end_row(recon_wall_table* table) {
    recon_wall* wall;
    if (table == NULL) {
        return RECON_INVALID_ARGUMENT;
    }
    wall = table->wall;
    if (wall->reading) {
        return RECON_WRONG_MODE;
    }
    /* A row not complete stays open: complete it or cancel it */
    if (wall->rowtable != table || wall->rowvalues != table->nsignals) {
        return RECON_INCOMPLETE_ROW;
    }
    wall->rowtable = NULL;
    return recon_wall_end_entry(wall);
}

recon_status recon_wall_table_cancel_row(recon_wall_table* table) {
    recon_wall* wall;
    if (table == NULL) {
        return RECON_INVALID_ARGUMENT;
    }
    wall = table->wall;
    if (wall->reading) {
        return RECON_WRONG_MODE;
    }
    if (wall->rowtable != table) {
        return RECON_INCOMPLETE_ROW;
    }
    wall->buffer.size = wall->entrystart;
    wall->rowtable = NULL;
    return RECON_OK;
}

/* A whole row of one type: n must be the number of signals */
#define RECON_WRITE_ROW(table, values, n, write) \
    do { \
        size_t i_; \
        recon_status s_; \
        if ((table) == NULL || ((values) == NULL && (n) > 0)) { \
            return RECON_INVALID_ARGUMENT; \
        } \
        if ((n) != (table)->nsignals) { \
            return RECON_INCOMPLETE_ROW; \
        } \
        s_ = recon_wall_table_begin_row(table); \
        for (i_ = 0; s_ == RECON_OK && i_ < (n); i_++) { \
            s_ = write((table), (values)[i_]); \
        } \
        if (s_ != RECON_OK) { \
            recon_wall_table_cancel_row(table); \
            return s_; \
        } \
        return recon_wall_table_end_row(table); \
    } while (0)

recon_status recon_wall_table_write_row_double(recon_wall_table* table, const double* values, size_t n) {
    RECON_WRITE_ROW(table, values, n, recon_wall_table_write_double);
}

recon_status recon_wall_table_write_row_float(recon_wall_table* table, const float* values, size_t n) {
    RECON_WRITE_ROW(table, values, n, recon_wall_table_write_float);
}

recon_status recon_wall_table_write_row_int64(recon_wall_table* table, const int64_t* values, size_t n) {
    RECON_WRITE_ROW(table, values, n, recon_wall_table_write_int64);
}

/* READING */

static recon_status loaded(recon_wall_table* table) {
    if (table == NULL) {
        return RECON_INVALID_ARGUMENT;
    }
    return recon_wall_load(table->wall);
}

recon_status recon_wall_table_n_rows(recon_wall_table* table, size_t* n) {
    recon_status status = loaded(table);
    if (status != RECON_OK) {
        return status;
    }
    if (n == NULL) {
        return RECON_INVALID_ARGUMENT;
    }
    *n = table->nrows;
    return RECON_OK;
}

/* A variable's column and transform; an alias of a non-signal is not found (5.2.1) */
static recon_status resolve(recon_wall_table* table, const char* variable, size_t* column, recon_transform* t) {
    long signal, i = find_signal(table, variable);
    if (i >= 0) {
        *column = (size_t) i;
        t->kind = RECON_TRANSFORM_NONE;
        return RECON_OK;
    }
    i = find_alias(table, variable);
    if (i < 0) {
        return RECON_NOT_FOUND;
    }
    signal = find_signal(table, table->aliases[i].signal);
    if (signal < 0) {
        return RECON_NOT_FOUND;
    }
    *column = (size_t) signal;
    return recon_transform_parse(table->aliases[i].transform, t);
}

/* Checks a column read: the variable, and room for every row */
static recon_status begin_read(recon_wall_table* table, const char* variable, const void* values, size_t capacity, size_t* n,
        size_t* column, recon_transform* t) {
    recon_status status = loaded(table);
    if (status != RECON_OK) {
        return status;
    }
    if (variable == NULL || n == NULL || (values == NULL && capacity > 0)) {
        return RECON_INVALID_ARGUMENT;
    }
    status = resolve(table, variable, column, t);
    if (status != RECON_OK) {
        return status;
    }
    *n = table->nrows;
    return table->nrows > capacity ? RECON_BUFFER_TOO_SMALL : RECON_OK;
}

static double to_double(const msgpack_object* o) {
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

/* The value of a row's column, transformed */
#define RECON_CELL(table, row, column, t) recon_transform_value(&(t), (table)->rows[row]->ptr[column])

recon_status recon_wall_table_read_double(recon_wall_table* table, const char* variable, double* values, size_t capacity, size_t* n) {
    size_t column, r;
    recon_transform t;
    msgpack_object o;
    recon_status status = begin_read(table, variable, values, capacity, n, &column, &t);
    for (r = 0; status == RECON_OK && r < table->nrows; r++) {
        o = RECON_CELL(table, r, column, t);
        values[r] = to_double(&o);
    }
    return status;
}

recon_status recon_wall_table_read_float(recon_wall_table* table, const char* variable, float* values, size_t capacity, size_t* n) {
    size_t column, r;
    recon_transform t;
    msgpack_object o;
    recon_status status = begin_read(table, variable, values, capacity, n, &column, &t);
    for (r = 0; status == RECON_OK && r < table->nrows; r++) {
        o = RECON_CELL(table, r, column, t);
        values[r] = (float) to_double(&o);
    }
    return status;
}

recon_status recon_wall_table_read_int64(recon_wall_table* table, const char* variable, int64_t* values, size_t capacity, size_t* n) {
    size_t column, r;
    recon_transform t;
    msgpack_object o;
    recon_status status = begin_read(table, variable, values, capacity, n, &column, &t);
    for (r = 0; status == RECON_OK && r < table->nrows; r++) {
        o = RECON_CELL(table, r, column, t);
        values[r] = to_int64(&o);
    }
    return status;
}

recon_status recon_wall_table_read_bool(recon_wall_table* table, const char* variable, bool* values, size_t capacity, size_t* n) {
    size_t column, r;
    recon_transform t;
    msgpack_object o;
    recon_status status = begin_read(table, variable, values, capacity, n, &column, &t);
    for (r = 0; status == RECON_OK && r < table->nrows; r++) {
        o = RECON_CELL(table, r, column, t);
        values[r] = to_bool(&o);
    }
    return status;
}

recon_status recon_wall_table_read_value(recon_wall_table* table, const char* variable, msgpack_object* values, size_t capacity, size_t* n) {
    size_t column, r;
    recon_transform t;
    recon_status status = begin_read(table, variable, values, capacity, n, &column, &t);
    for (r = 0; status == RECON_OK && r < table->nrows; r++) {
        values[r] = RECON_CELL(table, r, column, t);
    }
    return status;
}

static recon_status begin_row_read(recon_wall_table* table, size_t row, const void* values, size_t capacity) {
    recon_status status = loaded(table);
    if (status != RECON_OK) {
        return status;
    }
    if (values == NULL && table->nsignals > 0) {
        return RECON_INVALID_ARGUMENT;
    }
    if (row >= table->nrows) {
        return RECON_NOT_FOUND;
    }
    return capacity < table->nsignals ? RECON_BUFFER_TOO_SMALL : RECON_OK;
}

recon_status recon_wall_table_read_row_double(recon_wall_table* table, size_t row, double* values, size_t capacity) {
    size_t i;
    recon_status status = begin_row_read(table, row, values, capacity);
    for (i = 0; status == RECON_OK && i < table->nsignals; i++) {
        values[i] = to_double(&(table->rows[row]->ptr[i]));
    }
    return status;
}

recon_status recon_wall_table_read_row_value(recon_wall_table* table, size_t row, msgpack_object* values, size_t capacity) {
    size_t i;
    recon_status status = begin_row_read(table, row, values, capacity);
    for (i = 0; status == RECON_OK && i < table->nsignals; i++) {
        values[i] = table->rows[row]->ptr[i];
    }
    return status;
}

recon_status recon_wall_table_column_type(recon_wall_table* table, const char* variable, recon_column_type* type) {
    size_t column, r;
    recon_transform t;
    msgpack_object o;
    bool allbool = true, allint = true, allnum = true, inexact = false;
    /* A double holds integers up to 2^53 exactly */
    const uint64_t exact = (uint64_t) 1 << 53;
    recon_status status = loaded(table);
    if (status != RECON_OK) {
        return status;
    }
    if (variable == NULL || type == NULL) {
        return RECON_INVALID_ARGUMENT;
    }
    status = resolve(table, variable, &column, &t);
    if (status != RECON_OK) {
        return status;
    }
    if (table->nrows == 0) {
        *type = RECON_COLUMN_EMPTY;
        return RECON_OK;
    }
    for (r = 0; r < table->nrows && (allbool || allnum); r++) {
        o = RECON_CELL(table, r, column, t);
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
    *type = allbool ? RECON_COLUMN_BOOL : allint ? RECON_COLUMN_INT64 : allnum && !inexact ? RECON_COLUMN_DOUBLE : RECON_COLUMN_MIXED;
    return RECON_OK;
}
