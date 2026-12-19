#include "crecon_impl.h"
#include <math.h>

/* Writing rows */

recon_status recon_wall_table_start_row(recon_wall_table tab) {
    wall_table* table = (wall_table*) tab;
    wall_file* file = (wall_file*) table->wall;
    recon_status status;
    if (file->currentrowtable != NULL || file->currentfield != NULL) {
        return RECON_INCOMPLETE_ROW;
    }
    if (file->reading) {
        return RECON_ALREADY_FINALIZED;
    }
    /* The header must be written before the first entry */
    status = recon_wall_finalize(file);
    if (status != RECON_OK) {
        return status;
    }
    file->currentrowtable = table;
    file->currentrowtablesize = table->nsignals;
    file->currentrowwritten = 0;
    file->positionatrowstart = file->buffer->size;
    msgpack_sbuffer_write(file->buffer, recon_size_placeholder, 4);
    msgpack_pack_map(file->packer, 1);
    recon_util_pack_string(file->packer, table->name);
    msgpack_pack_array(file->packer, table->nsignals);
    return RECON_OK;
}

/* The wall whose current row belongs to this table and has room for another value, or NULL */
static wall_file* row_with_room(recon_wall_table tab) {
    wall_table* table = (wall_table*) tab;
    wall_file* file = (wall_file*) table->wall;
    if (file->currentrowtable != table || file->currentrowwritten >= file->currentrowtablesize) {
        return NULL;
    }
    file->currentrowwritten++;
    return file;
}

recon_status recon_wall_table_row_add_double(recon_wall_table tab, double v) {
    wall_file* file = row_with_room(tab);
    if (file == NULL) {
        return RECON_INCOMPLETE_ROW;
    }
    msgpack_pack_double(file->packer, v);
    return RECON_OK;
}

recon_status recon_wall_table_row_add_int(recon_wall_table tab, int v) {
    wall_file* file = row_with_room(tab);
    if (file == NULL) {
        return RECON_INCOMPLETE_ROW;
    }
    msgpack_pack_int(file->packer, v);
    return RECON_OK;
}

recon_status recon_wall_table_row_add_string(recon_wall_table tab, const char* v) {
    wall_file* file;
    if (v == NULL) {
        return RECON_UNDEFINED;
    }
    file = row_with_room(tab);
    if (file == NULL) {
        return RECON_INCOMPLETE_ROW;
    }
    recon_util_pack_string(file->packer, v);
    return RECON_OK;
}

recon_status recon_wall_table_row_add_double_array(recon_wall_table tab, const double *v, int nv) {
    int i;
    wall_file* file;
    if (nv < 0 || (nv > 0 && v == NULL)) {
        return RECON_UNDEFINED;
    }
    file = row_with_room(tab);
    if (file == NULL) {
        return RECON_INCOMPLETE_ROW;
    }
    msgpack_pack_array(file->packer, (size_t) nv);
    for (i = 0; i < nv; i++) {
        msgpack_pack_double(file->packer, v[i]);
    }
    return RECON_OK;
}

recon_status recon_wall_table_row_add_int_array(recon_wall_table tab, const int *v, int nv) {
    int i;
    wall_file* file;
    if (nv < 0 || (nv > 0 && v == NULL)) {
        return RECON_UNDEFINED;
    }
    file = row_with_room(tab);
    if (file == NULL) {
        return RECON_INCOMPLETE_ROW;
    }
    msgpack_pack_array(file->packer, (size_t) nv);
    for (i = 0; i < nv; i++) {
        msgpack_pack_int(file->packer, v[i]);
    }
    return RECON_OK;
}

recon_status recon_wall_table_row_add_string_array(recon_wall_table tab, const char* const* v, int nv) {
    int i;
    wall_file* file;
    if (nv < 0 || (nv > 0 && v == NULL)) {
        return RECON_UNDEFINED;
    }
    for (i = 0; i < nv; i++) {
        if (v[i] == NULL) {
            return RECON_UNDEFINED;
        }
    }
    file = row_with_room(tab);
    if (file == NULL) {
        return RECON_INCOMPLETE_ROW;
    }
    msgpack_pack_array(file->packer, (size_t) nv);
    for (i = 0; i < nv; i++) {
        recon_util_pack_string(file->packer, v[i]);
    }
    return RECON_OK;
}

recon_status recon_wall_table_end_row(recon_wall_table tab) {
    size_t size;
    char bytes[4];
    wall_table* table = (wall_table*) tab;
    wall_file* file = (wall_file*) table->wall;
    if (file->currentrowtable != table || file->currentrowwritten < file->currentrowtablesize) {
        return RECON_INCOMPLETE_ROW;
    }
    size = file->buffer->size - (file->positionatrowstart + 4);
    if (size > 0xFFFFFFFFu) {
        return RECON_SERIALIZATION_ERROR;
    }
    recon_util_int_to_bytes((uint32_t) size, bytes);
    recon_util_sbuffer_overwrite(file->buffer, file->positionatrowstart, bytes, 4);
    file->currentrowtable = NULL;
    file->currentrowtablesize = 0;
    file->currentrowwritten = 0;
    return RECON_OK;
}

/* The entries read from the file */

#define RECON_WALL_ROW_BUFFER_SIZE 100

recon_status recon_object_buffer_create(recon_wall_row_buffer** buffer) {
    *buffer = (recon_wall_row_buffer*) malloc(sizeof (recon_wall_row_buffer));
    if (*buffer == NULL) {
        return RECON_BUFFER_RESIZE_ERROR;
    }
    (*buffer)->data = (recon_wall_row*) malloc(RECON_WALL_ROW_BUFFER_SIZE * sizeof (recon_wall_row));
    (*buffer)->alloc = (*buffer)->data == NULL ? 0 : RECON_WALL_ROW_BUFFER_SIZE;
    (*buffer)->size = 0;
    return RECON_OK;
}

recon_status recon_wall_row_buffer_size(recon_wall_row_buffer* buffer, int* size) {
    *size = (int) buffer->size;
    return RECON_OK;
}

recon_status recon_wall_row_buffer_get(recon_wall_row_buffer* buffer, int i, recon_wall_row** obj) {
    if (i < 0 || (size_t) i >= buffer->size) {
        return RECON_NOT_FOUND;
    }
    *obj = &(buffer->data[i]);
    return RECON_OK;
}

recon_status recon_wall_row_buffer_get_object(recon_wall_row_buffer* buffer, int i, msgpack_object** obj) {
    if (i < 0 || (size_t) i >= buffer->size) {
        return RECON_NOT_FOUND;
    }
    *obj = &(buffer->data[i].unpacked->data);
    return RECON_OK;
}

recon_status recon_wall_row_buffer_append(recon_wall_row_buffer* buffer, char* data, size_t size) {
    recon_wall_row* row;
    size_t offset = 0;
    msgpack_unpack_return ret;
    if (buffer->alloc - buffer->size < 1) {
        size_t nsize = (buffer->alloc) ? buffer->alloc * 2 : RECON_WALL_ROW_BUFFER_SIZE;
        void* tmp = realloc(buffer->data, nsize * sizeof (recon_wall_row));
        if (!tmp) {
            return RECON_BUFFER_RESIZE_ERROR;
        }
        buffer->data = (recon_wall_row*) tmp;
        buffer->alloc = nsize;
    }
    row = buffer->data + buffer->size;
    row->data = (char*) malloc(size > 0 ? size : 1);
    row->unpacked = (msgpack_unpacked*) malloc(sizeof (msgpack_unpacked));
    if (row->data == NULL || row->unpacked == NULL) {
        free(row->data);
        free(row->unpacked);
        return RECON_BUFFER_RESIZE_ERROR;
    }
    if (size > 0) {
        memcpy(row->data, data, size);
    }
    msgpack_unpacked_init(row->unpacked);
    /* One entry is exactly one msgpack value */
    ret = msgpack_unpack_next(row->unpacked, row->data, size, &offset);
    if (ret == MSGPACK_UNPACK_SUCCESS && offset == size) {
        buffer->size++;
        return RECON_OK;
    }
    msgpack_unpacked_destroy(row->unpacked);
    free(row->unpacked);
    free(row->data);
    return RECON_DESERIALIZATION_ERROR;
}

recon_status recon_wall_row_destroy(recon_wall_row* row) {
    msgpack_unpacked_destroy(row->unpacked);
    free(row->unpacked);
    free(row->data);
    return RECON_OK;
}

recon_status recon_wall_row_buffer_destroy(recon_wall_row_buffer* buffer) {
    size_t i;
    for (i = 0; i < buffer->size; i++) {
        recon_wall_row_destroy(buffer->data + i);
    }
    free(buffer->data);
    buffer->data = NULL;
    buffer->size = 0;
    buffer->alloc = 0;
    return RECON_OK;
}

/* Reading rows. The entries were checked when they were read (recon_wall_visit_rows): every
 * value under a table's name is an array with one element per signal. */

typedef struct {
    size_t entry;
    uint32_t kv;
} row_cursor;

/* The table's next row at or after the cursor, which then moves past it; NULL at the end */
static const msgpack_object_array* next_row(wall_file* file, const wall_table* table, row_cursor* cursor) {
    const msgpack_object* entry;
    const msgpack_object_kv* kv;
    for (; cursor->entry < file->rows->size; cursor->entry++, cursor->kv = 0) {
        entry = &(file->rows->data[cursor->entry].unpacked->data);
        for (; cursor->kv < entry->via.map.size; cursor->kv++) {
            kv = &(entry->via.map.ptr[cursor->kv]);
            if (recon_util_key_is(kv->key, table->name)) {
                cursor->kv++;
                return &(kv->val.via.array);
            }
        }
    }
    return NULL;
}

static recon_status load_rows(wall_file* file) {
    if (file->nrows < 0 || file->rows == NULL) {
        return recon_wall_visit_rows(file);
    }
    return RECON_OK;
}

recon_status recon_wall_table_count_rows(recon_wall_table tab, int* nrows) {
    wall_table* table = (wall_table*) tab;
    wall_file* file = (wall_file*) table->wall;
    row_cursor cursor = {0, 0};
    int n = 0;
    recon_status status = load_rows(file);
    if (status != RECON_OK) {
        return status;
    }
    while (next_row(file, table, &cursor) != NULL) {
        n++;
    }
    *nrows = n;
    return RECON_OK;
}

/* Find nth row of table in the entries, return the index of its entry */
recon_status recon_wall_table_find_row_index(recon_wall_table tab, int tableIndex, int *bufferIndex) {
    wall_table* table = (wall_table*) tab;
    wall_file* file = (wall_file*) table->wall;
    row_cursor cursor = {0, 0};
    int n = 0;
    recon_status status = load_rows(file);
    if (status != RECON_OK) {
        return status;
    }
    while (next_row(file, table, &cursor) != NULL) {
        if (n == tableIndex) {
            *bufferIndex = (int) cursor.entry;
            return RECON_OK;
        }
        n++;
    }
    return RECON_NOT_FOUND;
}

static double cell_double(const msgpack_object* o) {
    switch (o->type) {
        case MSGPACK_OBJECT_FLOAT64:
        case MSGPACK_OBJECT_FLOAT32:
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

static int clamp_int(double x) {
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

static int cell_int(const msgpack_object* o) {
    switch (o->type) {
        case MSGPACK_OBJECT_POSITIVE_INTEGER:
            return o->via.u64 > 2147483647u ? 2147483647 : (int) o->via.u64;
        case MSGPACK_OBJECT_NEGATIVE_INTEGER:
            return o->via.i64 < -2147483647 - 1 ? -2147483647 - 1 : (int) o->via.i64;
        case MSGPACK_OBJECT_BOOLEAN:
            return o->via.boolean ? 1 : 0;
        case MSGPACK_OBJECT_FLOAT64:
        case MSGPACK_OBJECT_FLOAT32:
            return clamp_int(o->via.f64);
        default:
            return 0;
    }
}

static recon_booleantype cell_boolean(const msgpack_object* o) {
    switch (o->type) {
        case MSGPACK_OBJECT_BOOLEAN:
            return o->via.boolean ? RECON_TRUE : RECON_FALSE;
        case MSGPACK_OBJECT_POSITIVE_INTEGER:
            return o->via.u64 != 0 ? RECON_TRUE : RECON_FALSE;
        case MSGPACK_OBJECT_NEGATIVE_INTEGER:
            return RECON_TRUE;
        case MSGPACK_OBJECT_FLOAT64:
        case MSGPACK_OBJECT_FLOAT32:
            return o->via.f64 != 0.0 ? RECON_TRUE : RECON_FALSE;
        default:
            return RECON_FALSE;
    }
}

typedef enum {
    AS_DOUBLE, AS_INT, AS_BOOLEAN, AS_OBJECT
} cell_type;

static void store(cell_type type, void* out, size_t i, const msgpack_object* o, const recon_transform_parsed* t) {
    switch (type) {
        case AS_DOUBLE:
            ((double*) out)[i] = recon_transform_parsed_double(t, cell_double(o));
            break;
        case AS_INT:
            if (t->kind == RECON_TRANSFORM_AFF) {
                /* Computed in double precision (8.2.2), then rounded */
                ((int*) out)[i] = clamp_int(recon_transform_parsed_double(t, cell_double(o)));
            } else {
                ((int*) out)[i] = recon_transform_parsed_int(t, cell_int(o));
            }
            break;
        case AS_BOOLEAN:
            ((recon_booleantype*) out)[i] = recon_transform_parsed_boolean(t, cell_boolean(o));
            break;
        case AS_OBJECT:
            ((msgpack_object*) out)[i] = recon_transform_parsed_object(t, *o);
            break;
    }
}

static recon_status get_row(recon_wall_table tab, int n, cell_type type, void* out) {
    wall_table* table = (wall_table*) tab;
    wall_file* file = (wall_file*) table->wall;
    row_cursor cursor = {0, 0};
    const msgpack_object_array* row;
    recon_transform_parsed none;
    uint32_t column;
    int i = 0;
    recon_status status = load_rows(file);
    if (status != RECON_OK) {
        return status;
    }
    recon_transform_parse(NULL, &none);
    while ((row = next_row(file, table, &cursor)) != NULL) {
        if (i++ == n) {
            for (column = 0; column < row->size; column++) {
                store(type, out, column, &(row->ptr[column]), &none);
            }
            return RECON_OK;
        }
    }
    return RECON_NOT_FOUND;
}

recon_status recon_wall_table_get_row_double(recon_wall_table tab, int n, double *out) {
    return get_row(tab, n, AS_DOUBLE, out);
}

recon_status recon_wall_table_get_row_integer(recon_wall_table tab, int n, int *out) {
    return get_row(tab, n, AS_INT, out);
}

recon_status recon_wall_table_get_row_boolean(recon_wall_table tab, int n, recon_booleantype *out) {
    return get_row(tab, n, AS_BOOLEAN, out);
}

recon_status recon_wall_table_get_row_object(recon_wall_table tab, int n, msgpack_object* out) {
    return get_row(tab, n, AS_OBJECT, out);
}

static recon_status get_signal(recon_wall_table tab, const char* signal, cell_type type, void* out) {
    wall_table* table = (wall_table*) tab;
    wall_file* file = (wall_file*) table->wall;
    row_cursor cursor = {0, 0};
    const msgpack_object_array* row;
    recon_transform_parsed transform;
    int column;
    size_t n = 0;
    recon_status status;
    if (signal == NULL) {
        return RECON_NOT_FOUND;
    }
    status = recon_wall_table_resolve(table, signal, &column, &transform);
    if (status != RECON_OK) {
        return status;
    }
    status = load_rows(file);
    if (status != RECON_OK) {
        return status;
    }
    while ((row = next_row(file, table, &cursor)) != NULL) {
        store(type, out, n++, &(row->ptr[column]), &transform);
    }
    return RECON_OK;
}

recon_status recon_wall_table_get_signal_double(recon_wall_table tab, const char* signal, double* s) {
    return get_signal(tab, signal, AS_DOUBLE, s);
}

recon_status recon_wall_table_get_signal_int(recon_wall_table tab, const char* signal, int* s) {
    return get_signal(tab, signal, AS_INT, s);
}

recon_status recon_wall_table_get_signal_integer(recon_wall_table tab, const char* signal, int* s) {
    return get_signal(tab, signal, AS_INT, s);
}

recon_status recon_wall_table_get_signal_boolean(recon_wall_table tab, const char* signal, recon_booleantype* s) {
    return get_signal(tab, signal, AS_BOOLEAN, s);
}

recon_status recon_wall_table_get_signal_object(recon_wall_table tab, const char* signal, msgpack_object* s) {
    return get_signal(tab, signal, AS_OBJECT, s);
}
