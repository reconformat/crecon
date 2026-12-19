#include "crecon_impl.h"

/* Writing metadata: each owner has a builder of packed key/value pairs, created on first use */

recon_status recon_meta_builder_key(recon_meta_builder** pb, const char* key, msgpack_packer** pk) {
    recon_meta_builder* b = *pb;
    size_t i;
    char** keys;
    if (key == NULL) {
        return RECON_UNDEFINED;
    }
    if (b == NULL) {
        b = (recon_meta_builder*) calloc(1, sizeof (recon_meta_builder));
        if (b == NULL) {
            return RECON_SERIALIZATION_ERROR;
        }
        msgpack_sbuffer_init(&(b->sbuf));
        msgpack_packer_init(&(b->pk), &(b->sbuf), msgpack_sbuffer_write);
        *pb = b;
    }
    for (i = 0; i < b->n; i++) {
        if (strcmp(b->keys[i], key) == 0) {
            return RECON_NAME_NOT_UNIQUE;
        }
    }
    if (b->n >= b->alloc) {
        keys = (char**) realloc(b->keys, (b->alloc + 8) * sizeof (char*));
        if (keys == NULL) {
            return RECON_SERIALIZATION_ERROR;
        }
        b->keys = keys;
        b->alloc += 8;
    }
    b->keys[b->n] = recon_util_strdup(key);
    if (b->keys[b->n] == NULL) {
        return RECON_SERIALIZATION_ERROR;
    }
    b->n++;
    recon_util_pack_string(&(b->pk), key);
    *pk = &(b->pk);
    return RECON_OK;
}

void recon_meta_builder_pack(msgpack_packer* pk, const recon_meta_builder* b) {
    if (b == NULL) {
        msgpack_pack_map(pk, 0);
        return;
    }
    msgpack_pack_map(pk, b->n);
    /* The packer writes to the wall's sbuffer: append the packed pairs as they are */
    msgpack_sbuffer_write(pk->data, b->sbuf.data, b->sbuf.size);
}

void recon_meta_builder_free(recon_meta_builder* b) {
    uint32_t i;
    if (b == NULL) {
        return;
    }
    for (i = 0; i < b->n; i++) {
        free(b->keys[i]);
    }
    free(b->keys);
    msgpack_sbuffer_destroy(&(b->sbuf));
    free(b);
}

/* Packs one value; the key has been packed */
typedef enum {
    META_DOUBLE, META_INT, META_STRING, META_BOOLEAN, META_OBJECT
} meta_type;

typedef struct {
    meta_type type;
    double d;
    int i;
    const char* s;
    recon_booleantype b;
    recon_wall_object_mobj o;
} meta_value;

static recon_status meta_check_value(const meta_value* v) {
    msgpack_object* data;
    if (v->type == META_STRING && v->s == NULL) {
        return RECON_UNDEFINED;
    }
    if (v->type == META_OBJECT) {
        if (v->o == NULL) {
            return RECON_UNDEFINED;
        }
        if (recon_wall_object_get_mobj_data(v->o, &data) != RECON_OK) {
            return RECON_OBJECT_DEFINITION_ERROR;
        }
    }
    return RECON_OK;
}

static void meta_pack_value(msgpack_packer* pk, const meta_value* v) {
    msgpack_object* data;
    switch (v->type) {
        case META_DOUBLE:
            msgpack_pack_double(pk, v->d);
            break;
        case META_INT:
            msgpack_pack_int(pk, v->i);
            break;
        case META_STRING:
            recon_util_pack_string(pk, v->s);
            break;
        case META_BOOLEAN:
            if (v->b) {
                msgpack_pack_true(pk);
            } else {
                msgpack_pack_false(pk);
            }
            break;
        case META_OBJECT:
            recon_wall_object_get_mobj_data(v->o, &data);
            msgpack_pack_object(pk, *data);
            break;
    }
}

static recon_status meta_add(wall_file* file, recon_meta_builder** pb, const char* key, const meta_value* v) {
    msgpack_packer* pk;
    recon_status status;
    if (file->finalized) {
        return RECON_ALREADY_FINALIZED;
    }
    status = meta_check_value(v);
    if (status != RECON_OK) {
        return status;
    }
    status = recon_meta_builder_key(pb, key, &pk);
    if (status != RECON_OK) {
        return status;
    }
    meta_pack_value(pk, v);
    return RECON_OK;
}

static recon_status wall_meta(recon_wall wall, const char* key, const meta_value* v) {
    wall_file* file = (wall_file*) wall;
    return meta_add(file, &(file->meta), key, v);
}

static recon_status table_meta(recon_wall_table tab, const char* key, const meta_value* v) {
    wall_table* table = (wall_table*) tab;
    return meta_add((wall_file*) table->wall, &(table->meta), key, v);
}

static recon_status variable_meta(recon_wall_table tab, const char* variable, const char* key, const meta_value* v) {
    wall_table* table = (wall_table*) tab;
    int index = variable == NULL ? -1 : recon_wall_table_variable_index(table, variable);
    if (index < 0) {
        return RECON_NOT_FOUND;
    }
    return meta_add((wall_file*) table->wall, &(table->varmeta[index]), key, v);
}

static recon_status object_meta(recon_wall_object obj, const char* key, const meta_value* v) {
    wall_object* object = (wall_object*) obj;
    return meta_add((wall_file*) object->wall, &(object->meta), key, v);
}

static meta_value md(double d) {
    meta_value v = {META_DOUBLE, 0.0, 0, NULL, 0, NULL};
    v.d = d;
    return v;
}

static meta_value mi(int i) {
    meta_value v = {META_INT, 0.0, 0, NULL, 0, NULL};
    v.i = i;
    return v;
}

static meta_value ms(const char* s) {
    meta_value v = {META_STRING, 0.0, 0, NULL, 0, NULL};
    v.s = s;
    return v;
}

static meta_value mb(recon_booleantype b) {
    meta_value v = {META_BOOLEAN, 0.0, 0, NULL, 0, NULL};
    v.b = b;
    return v;
}

static meta_value mo(recon_wall_object_mobj o) {
    meta_value v = {META_OBJECT, 0.0, 0, NULL, 0, NULL};
    v.o = o;
    return v;
}

recon_status recon_wall_add_meta_double(recon_wall w, const char* k, double x) {
    meta_value v = md(x);
    return wall_meta(w, k, &v);
}

recon_status recon_wall_add_meta_int(recon_wall w, const char* k, int x) {
    meta_value v = mi(x);
    return wall_meta(w, k, &v);
}

recon_status recon_wall_add_meta_string(recon_wall w, const char* k, const char* x) {
    meta_value v = ms(x);
    return wall_meta(w, k, &v);
}

recon_status recon_wall_add_meta_boolean(recon_wall w, const char* k, recon_booleantype x) {
    meta_value v = mb(x);
    return wall_meta(w, k, &v);
}

recon_status recon_wall_add_meta_object(recon_wall w, const char* k, recon_wall_object_mobj x) {
    meta_value v = mo(x);
    return wall_meta(w, k, &v);
}

recon_status recon_wall_table_add_meta_double(recon_wall_table t, const char* k, double x) {
    meta_value v = md(x);
    return table_meta(t, k, &v);
}

recon_status recon_wall_table_add_meta_int(recon_wall_table t, const char* k, int x) {
    meta_value v = mi(x);
    return table_meta(t, k, &v);
}

recon_status recon_wall_table_add_meta_string(recon_wall_table t, const char* k, const char* x) {
    meta_value v = ms(x);
    return table_meta(t, k, &v);
}

recon_status recon_wall_table_add_meta_boolean(recon_wall_table t, const char* k, recon_booleantype x) {
    meta_value v = mb(x);
    return table_meta(t, k, &v);
}

recon_status recon_wall_table_add_meta_object(recon_wall_table t, const char* k, recon_wall_object_mobj x) {
    meta_value v = mo(x);
    return table_meta(t, k, &v);
}

recon_status recon_wall_table_add_variable_meta_double(recon_wall_table t, const char* n, const char* k, double x) {
    meta_value v = md(x);
    return variable_meta(t, n, k, &v);
}

recon_status recon_wall_table_add_variable_meta_int(recon_wall_table t, const char* n, const char* k, int x) {
    meta_value v = mi(x);
    return variable_meta(t, n, k, &v);
}

recon_status recon_wall_table_add_variable_meta_string(recon_wall_table t, const char* n, const char* k, const char* x) {
    meta_value v = ms(x);
    return variable_meta(t, n, k, &v);
}

recon_status recon_wall_table_add_variable_meta_boolean(recon_wall_table t, const char* n, const char* k, recon_booleantype x) {
    meta_value v = mb(x);
    return variable_meta(t, n, k, &v);
}

recon_status recon_wall_table_add_variable_meta_object(recon_wall_table t, const char* n, const char* k, recon_wall_object_mobj x) {
    meta_value v = mo(x);
    return variable_meta(t, n, k, &v);
}

recon_status recon_wall_object_add_meta_double(recon_wall_object o, const char* k, double x) {
    meta_value v = md(x);
    return object_meta(o, k, &v);
}

recon_status recon_wall_object_add_meta_int(recon_wall_object o, const char* k, int x) {
    meta_value v = mi(x);
    return object_meta(o, k, &v);
}

recon_status recon_wall_object_add_meta_string(recon_wall_object o, const char* k, const char* x) {
    meta_value v = ms(x);
    return object_meta(o, k, &v);
}

recon_status recon_wall_object_add_meta_boolean(recon_wall_object o, const char* k, recon_booleantype x) {
    meta_value v = mb(x);
    return object_meta(o, k, &v);
}

recon_status recon_wall_object_add_meta_object(recon_wall_object o, const char* k, recon_wall_object_mobj x) {
    meta_value v = mo(x);
    return object_meta(o, k, &v);
}

/* Reading metadata */

msgpack_object recon_meta_read(const msgpack_object* o) {
    msgpack_object empty;
    if (o != NULL && o->type == MSGPACK_OBJECT_MAP) {
        return *o;
    }
    memset(&empty, 0, sizeof empty);
    empty.type = MSGPACK_OBJECT_MAP;
    return empty;
}

recon_status recon_wall_get_meta(recon_wall w, msgpack_object* out) {
    wall_file* file = (wall_file*) w;
    if (!file->reading) {
        return RECON_UNDEFINED;
    }
    *out = recon_meta_read(&(file->readmeta));
    return RECON_OK;
}

recon_status recon_wall_table_get_meta(recon_wall_table t, msgpack_object* out) {
    wall_table* table = (wall_table*) t;
    if (!((wall_file*) table->wall)->reading) {
        return RECON_UNDEFINED;
    }
    *out = recon_meta_read(&(table->readmeta));
    return RECON_OK;
}

recon_status recon_wall_table_get_variable_meta(recon_wall_table t, const char* variable, msgpack_object* out) {
    wall_table* table = (wall_table*) t;
    if (!((wall_file*) table->wall)->reading) {
        return RECON_UNDEFINED;
    }
    if (variable == NULL || recon_wall_table_variable_index(table, variable) < 0) {
        return RECON_NOT_FOUND;
    }
    *out = recon_meta_read(recon_util_map_find(&(table->readvmeta), variable));
    return RECON_OK;
}

recon_status recon_wall_object_get_meta(recon_wall_object o, msgpack_object* out) {
    wall_object* object = (wall_object*) o;
    if (!((wall_file*) object->wall)->reading) {
        return RECON_UNDEFINED;
    }
    *out = recon_meta_read(&(object->readmeta));
    return RECON_OK;
}

recon_status recon_meta_find(const msgpack_object* map, const char* key, msgpack_object* out) {
    const msgpack_object* v = (key == NULL) ? NULL : recon_util_map_find(map, key);
    if (v == NULL) {
        return RECON_NOT_FOUND;
    }
    *out = *v;
    return RECON_OK;
}

recon_status recon_meta_find_double(const msgpack_object* map, const char* key, double* out) {
    msgpack_object v;
    recon_status status = recon_meta_find(map, key, &v);
    if (status != RECON_OK) {
        return status;
    }
    switch (v.type) {
        case MSGPACK_OBJECT_FLOAT32:
        case MSGPACK_OBJECT_FLOAT64:
            *out = v.via.f64;
            return RECON_OK;
        case MSGPACK_OBJECT_POSITIVE_INTEGER:
            *out = (double) v.via.u64;
            return RECON_OK;
        case MSGPACK_OBJECT_NEGATIVE_INTEGER:
            *out = (double) v.via.i64;
            return RECON_OK;
        default:
            return RECON_TYPE_MISMATCH;
    }
}

recon_status recon_meta_find_int(const msgpack_object* map, const char* key, int* out) {
    msgpack_object v;
    recon_status status = recon_meta_find(map, key, &v);
    if (status != RECON_OK) {
        return status;
    }
    if (v.type == MSGPACK_OBJECT_POSITIVE_INTEGER && v.via.u64 <= 2147483647u) {
        *out = (int) v.via.u64;
        return RECON_OK;
    }
    if (v.type == MSGPACK_OBJECT_NEGATIVE_INTEGER && v.via.i64 >= -2147483647 - 1) {
        *out = (int) v.via.i64;
        return RECON_OK;
    }
    return RECON_TYPE_MISMATCH;
}

recon_status recon_meta_find_string(const msgpack_object* map, const char* key, const char** out, size_t* length) {
    msgpack_object v;
    recon_status status = recon_meta_find(map, key, &v);
    if (status != RECON_OK) {
        return status;
    }
    if (v.type != MSGPACK_OBJECT_STR) {
        return RECON_TYPE_MISMATCH;
    }
    *out = v.via.str.ptr;
    *length = v.via.str.size;
    return RECON_OK;
}

recon_status recon_meta_find_boolean(const msgpack_object* map, const char* key, recon_booleantype* out) {
    msgpack_object v;
    recon_status status = recon_meta_find(map, key, &v);
    if (status != RECON_OK) {
        return status;
    }
    if (v.type != MSGPACK_OBJECT_BOOLEAN) {
        return RECON_TYPE_MISMATCH;
    }
    *out = v.via.boolean ? RECON_TRUE : RECON_FALSE;
    return RECON_OK;
}
