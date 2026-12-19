#include "crecon_impl.h"

recon_status recon_wall_add_object(recon_wall wall, const char* name, recon_wall_object* out) {
    wall_object* object;
    wall_file* file = (wall_file*) wall;
    if (file->finalized) {
        return RECON_ALREADY_FINALIZED;
    }
    if (file->ndefinedobjects >= file->nobjects) {
        return RECON_ALREADY_DEFINED;
    }
    if (name == NULL) {
        return RECON_UNDEFINED;
    }
    /* Tables and objects share one namespace (4.1) */
    if (recon_wall_name_taken(file, name)) {
        return RECON_NAME_NOT_UNIQUE;
    }
    object = &(file->objects[file->ndefinedobjects]);
    memset(object, 0, sizeof (wall_object));
    object->wall = wall;
    object->name = recon_util_strdup(name);
    if (object->name == NULL) {
        return RECON_BUFFER_RESIZE_ERROR;
    }
    *out = object;
    file->ndefinedobjects++;
    return RECON_OK;
}

static void free_buffered_fields(wall_object* object) {
    size_t i;
    for (i = 0; i < object->nbufferedfields; i++) {
        free(object->bufferedfields[i].name);
        msgpack_sbuffer_destroy(&(object->bufferedfields[i].value));
    }
    free(object->bufferedfields);
    object->bufferedfields = NULL;
    object->nbufferedfields = 0;
    object->sizebufferedfields = 0;
}

static void free_field_value(wall_field* field) {
    size_t i, j;
    if (field->fieldischar) {
        free(field->field);
    } else if (field->field != NULL) {
        recon_wall_object_free_mobj(field->field);
    }
    field->field = NULL;
    for (i = 0; i < field->nelements; i++) {
        free(field->elements[i].name);
        for (j = 0; j < field->elements[i].novalues; j++) {
            free(field->elements[i].values[j]);
        }
        free(field->elements[i].values);
    }
    free(field->elements);
    field->elements = NULL;
    field->nelements = 0;
}

recon_status recon_wall_free_object(wall_object* object) {
    size_t i;
    free(object->name);
    for (i = 0; i < object->ndefinedfields; i++) {
        recon_wall_free_object_field(&(object->fields[i]));
    }
    free(object->fields);
    free_buffered_fields(object);
    recon_meta_builder_free(object->meta);
    memset(object, 0, sizeof (wall_object));
    return RECON_OK;
}

recon_status recon_wall_free_object_field(wall_field* field) {
    free(field->name);
    field->name = NULL;
    free_field_value(field);
    return RECON_OK;
}

recon_status recon_wall_n_objects(recon_wall wall, int* n) {
    wall_file* file = (wall_file*) wall;
    *n = (int) file->ndefinedobjects;
    return RECON_OK;
}

recon_status recon_wall_get_object(recon_wall wall, int n, recon_wall_object* out) {
    wall_file* file = (wall_file*) wall;
    if (n < 0 || (size_t) n >= file->ndefinedobjects) {
        return RECON_UNDEFINED;
    }
    *out = (recon_wall_object) &(file->objects[n]);
    return RECON_OK;
}

recon_status recon_wall_find_object(recon_wall wall, const char* name, recon_wall_object* out) {
    size_t i;
    wall_file* file = (wall_file*) wall;
    for (i = 0; i < file->ndefinedobjects; i++) {
        if (strcmp(name, file->objects[i].name) == 0) {
            *out = (recon_wall_object) &(file->objects[i]);
            return RECON_OK;
        }
    }
    return RECON_NOT_FOUND;
}

/* Writing field entries */

recon_status recon_wall_start_field_entry(recon_wall_object obj) {
    wall_object* object = (wall_object*) obj;
    wall_file* file = (wall_file*) object->wall;
    recon_status status;
    if (file->currentfield != NULL || file->currentrowtable != NULL) {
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
    file->currentfield = object;
    file->positionatfieldstart = file->buffer->size;
    free_buffered_fields(object);
    return RECON_OK;
}

recon_status recon_wall_end_field_entry(recon_wall_object obj) {
    size_t size, i;
    char bytes[4];
    wall_object* object = (wall_object*) obj;
    wall_file* file = (wall_file*) object->wall;
    if (file->currentfield != object) {
        return RECON_INCOMPLETE_FIELD;
    }
    if (object->nbufferedfields == 0) {
        return RECON_INCOMPLETE_FIELD;
    }
    msgpack_sbuffer_write(file->buffer, recon_size_placeholder, 4);
    msgpack_pack_map(file->packer, 1);
    recon_util_pack_string(file->packer, object->name);
    msgpack_pack_map(file->packer, object->nbufferedfields);
    for (i = 0; i < object->nbufferedfields; i++) {
        recon_util_pack_string(file->packer, object->bufferedfields[i].name);
        msgpack_sbuffer_write(file->buffer, object->bufferedfields[i].value.data, object->bufferedfields[i].value.size);
    }
    size = file->buffer->size - (file->positionatfieldstart + 4);
    if (size > 0xFFFFFFFFu) {
        return RECON_SERIALIZATION_ERROR;
    }
    recon_util_int_to_bytes((uint32_t) size, bytes);
    recon_util_sbuffer_overwrite(file->buffer, file->positionatfieldstart, bytes, 4);
    file->currentfield = NULL;
    free_buffered_fields(object);
    return RECON_OK;
}

recon_status recon_wall_object_find_buffered_field(recon_wall_object obj, const char* name, int* out) {
    size_t i;
    wall_object* object = (wall_object*) obj;
    for (i = 0; i < object->nbufferedfields; i++) {
        if (strcmp(object->bufferedfields[i].name, name) == 0) {
            *out = (int) i;
            return RECON_OK;
        }
    }
    return RECON_NOT_FOUND;
}

/* A new buffered field of the entry being written: its value is to be packed with *pk */
static recon_status buffer_field(recon_wall_object obj, const char* name, msgpack_packer* pk) {
    wall_object* object = (wall_object*) obj;
    wall_file* file = (wall_file*) object->wall;
    wall_buffered_field* fields;
    wall_buffered_field* field;
    int i;
    if (file->currentfield != object) {
        return RECON_INCOMPLETE_FIELD;
    }
    if (name == NULL) {
        return RECON_UNDEFINED;
    }
    if (recon_wall_object_find_buffered_field(obj, name, &i) == RECON_OK) {
        return RECON_NAME_NOT_UNIQUE;
    }
    if (object->nbufferedfields >= object->sizebufferedfields) {
        fields = (wall_buffered_field*) realloc(object->bufferedfields, (object->sizebufferedfields + 10) * sizeof (wall_buffered_field));
        if (fields == NULL) {
            return RECON_BUFFER_RESIZE_ERROR;
        }
        object->bufferedfields = fields;
        object->sizebufferedfields += 10;
    }
    field = &(object->bufferedfields[object->nbufferedfields]);
    field->name = recon_util_strdup(name);
    if (field->name == NULL) {
        return RECON_BUFFER_RESIZE_ERROR;
    }
    msgpack_sbuffer_init(&(field->value));
    msgpack_packer_init(pk, &(field->value), msgpack_sbuffer_write);
    object->nbufferedfields++;
    return RECON_OK;
}

recon_status recon_wall_object_add_field_string(recon_wall_object obj, const char* name, const char* v) {
    msgpack_packer pk;
    recon_status status;
    if (v == NULL) {
        return RECON_UNDEFINED;
    }
    status = buffer_field(obj, name, &pk);
    if (status == RECON_OK) {
        recon_util_pack_string(&pk, v);
    }
    return status;
}

recon_status recon_wall_object_add_field_double(recon_wall_object obj, const char* name, double v) {
    msgpack_packer pk;
    recon_status status = buffer_field(obj, name, &pk);
    if (status == RECON_OK) {
        msgpack_pack_double(&pk, v);
    }
    return status;
}

recon_status recon_wall_object_add_field_int(recon_wall_object obj, const char* name, int v) {
    msgpack_packer pk;
    recon_status status = buffer_field(obj, name, &pk);
    if (status == RECON_OK) {
        msgpack_pack_int(&pk, v);
    }
    return status;
}

recon_status recon_wall_object_add_field_boolean(recon_wall_object obj, const char* name, recon_booleantype v) {
    msgpack_packer pk;
    recon_status status = buffer_field(obj, name, &pk);
    if (status == RECON_OK) {
        if (v) {
            msgpack_pack_true(&pk);
        } else {
            msgpack_pack_false(&pk);
        }
    }
    return status;
}

recon_status recon_wall_object_add_field_object(recon_wall_object obj, const char* name, recon_wall_object_mobj v) {
    msgpack_packer pk;
    msgpack_object* data;
    recon_status status;
    if (v == NULL || recon_wall_object_get_mobj_data(v, &data) != RECON_OK) {
        return RECON_OBJECT_DEFINITION_ERROR;
    }
    status = buffer_field(obj, name, &pk);
    if (status == RECON_OK) {
        msgpack_pack_object(&pk, *data);
    }
    return status;
}

/* mobj: a msgpack value built with a packer, or referring to a value read from a file */

recon_status recon_wall_object_new_mobj(recon_wall_object_mobj *mobj) {
    wall_object_mobj *m_obj = (wall_object_mobj*) calloc(1, sizeof (wall_object_mobj));
    *mobj = NULL;
    if (m_obj == NULL) {
        return RECON_OBJECT_DEFINITION_ERROR;
    }
    m_obj->buffer = msgpack_sbuffer_new();
    m_obj->packer = msgpack_packer_new(m_obj->buffer, msgpack_sbuffer_write);
    if (m_obj->buffer == NULL || m_obj->packer == NULL) {
        recon_wall_object_free_mobj(m_obj);
        return RECON_OBJECT_DEFINITION_ERROR;
    }
    m_obj->finalized = RECON_FALSE;
    *mobj = (recon_wall_object_mobj) m_obj;
    return RECON_OK;
}

recon_status recon_wall_object_new_mobj_from_file(recon_wall_object_mobj *mobj, const msgpack_object *obj_in) {
    wall_object_mobj *m_obj = (wall_object_mobj*) calloc(1, sizeof (wall_object_mobj));
    *mobj = NULL;
    if (m_obj == NULL) {
        return RECON_OBJECT_DEFINITION_ERROR;
    }
    m_obj->data = (msgpack_object*) obj_in;
    m_obj->finalized = RECON_TRUE;
    *mobj = (recon_wall_object_mobj) m_obj;
    return RECON_OK;
}

recon_status recon_wall_object_finish_mobj(recon_wall_object_mobj mobj) {
    wall_object_mobj *m_obj = (wall_object_mobj*) mobj;
    size_t offset = 0;
    if (m_obj->finalized || m_obj->buffer == NULL) {
        return RECON_OBJECT_DEFINITION_ERROR;
    }
    m_obj->msg = (msgpack_unpacked*) malloc(sizeof (msgpack_unpacked));
    if (m_obj->msg == NULL) {
        return RECON_SERIALIZATION_ERROR;
    }
    msgpack_unpacked_init(m_obj->msg);
    /* Exactly one value must have been packed */
    if (msgpack_unpack_next(m_obj->msg, m_obj->buffer->data, m_obj->buffer->size, &offset) != MSGPACK_UNPACK_SUCCESS
            || offset != m_obj->buffer->size) {
        msgpack_unpacked_destroy(m_obj->msg);
        free(m_obj->msg);
        m_obj->msg = NULL;
        return RECON_SERIALIZATION_ERROR;
    }
    m_obj->data = &(m_obj->msg->data);
    m_obj->finalized = RECON_TRUE;
    return RECON_OK;
}

recon_status recon_wall_object_free_mobj(recon_wall_object_mobj mobj) {
    wall_object_mobj *m_obj = (wall_object_mobj*) mobj;
    if (m_obj == NULL) {
        return RECON_OK;
    }
    if (m_obj->packer) {
        msgpack_packer_free(m_obj->packer);
    }
    if (m_obj->buffer) {
        msgpack_sbuffer_free(m_obj->buffer);
    }
    if (m_obj->msg) {
        msgpack_unpacked_destroy(m_obj->msg);
        free(m_obj->msg);
    }
    free(m_obj);
    return RECON_OK;
}

recon_status recon_wall_object_get_mobj_packer(recon_wall_object_mobj mobj, msgpack_packer **pack) {
    wall_object_mobj *m_obj = (wall_object_mobj*) mobj;
    if (!m_obj->packer || m_obj->finalized) {
        return RECON_OBJECT_DEFINITION_ERROR;
    }
    *pack = m_obj->packer;
    return RECON_OK;
}

recon_status recon_wall_object_get_mobj_buffer(recon_wall_object_mobj mobj, msgpack_sbuffer **buff) {
    wall_object_mobj *m_obj = (wall_object_mobj*) mobj;
    if (!m_obj->buffer) {
        return RECON_OBJECT_DEFINITION_ERROR;
    }
    *buff = m_obj->buffer;
    return RECON_OK;
}

recon_status recon_wall_object_get_mobj_data(recon_wall_object_mobj mobj, msgpack_object **data) {
    wall_object_mobj *m_obj = (wall_object_mobj*) mobj;
    if (!m_obj->finalized || m_obj->data == NULL) {
        return RECON_OBJECT_DEFINITION_ERROR;
    }
    *data = m_obj->data;
    return RECON_OK;
}

recon_status recon_wall_object_print_mobj(recon_wall_object_mobj mobj) {
    wall_object_mobj *m_obj = (wall_object_mobj*) mobj;
    if (!m_obj->finalized) {
        return RECON_NOT_FULLY_DEFINED;
    }
    msgpack_object_print(stdout, *(m_obj->data));
    printf("\n");
    return RECON_OK;
}

/* Reading fields */

recon_status recon_wall_object_find_field(recon_wall_object obj, const char* name, int* out) {
    size_t i;
    wall_object* object = (wall_object*) obj;
    for (i = 0; i < object->ndefinedfields; i++) {
        if (strcmp(object->fields[i].name, name) == 0) {
            *out = (int) i;
            return RECON_OK;
        }
    }
    return RECON_NOT_FOUND;
}

/* Sets a field to a value from the file, replacing any earlier value (5.1.5) */
static recon_status set_field(wall_object* object, const msgpack_object* key, const msgpack_object* value) {
    wall_field* fields;
    wall_field* field;
    char* name = recon_util_str_copy(key);
    int index;
    recon_status status;
    if (name == NULL) {
        /* A field name must be a str (2.1.1) */
        return RECON_FIELD_DESERIALIZATION_ERROR;
    }
    if (recon_wall_object_find_field(object, name, &index) == RECON_OK) {
        field = &(object->fields[index]);
        free(name);
        free_field_value(field);
    } else {
        if (object->ndefinedfields >= object->sizefields) {
            fields = (wall_field*) realloc(object->fields, (object->sizefields + 10) * sizeof (wall_field));
            if (fields == NULL) {
                free(name);
                return RECON_BUFFER_RESIZE_ERROR;
            }
            object->fields = fields;
            object->sizefields += 10;
        }
        field = &(object->fields[object->ndefinedfields++]);
        memset(field, 0, sizeof (wall_field));
        field->name = name;
    }
    field->fieldischar = value->type == MSGPACK_OBJECT_STR ? RECON_TRUE : RECON_FALSE;
    if (field->fieldischar) {
        field->field = recon_util_str_copy(value);
        status = field->field == NULL ? RECON_BUFFER_RESIZE_ERROR : RECON_OK;
    } else {
        status = recon_wall_object_new_mobj_from_file(&(field->field), value);
    }
    return status;
}

recon_status recon_wall_object_read_field(recon_wall_object obj, const msgpack_object_map *fieldmap) {
    uint32_t i;
    recon_status status;
    for (i = 0; i < fieldmap->size; i++) {
        status = set_field((wall_object*) obj, &(fieldmap->ptr[i].key), &(fieldmap->ptr[i].val));
        if (status != RECON_OK) {
            return status;
        }
    }
    return RECON_OK;
}

recon_status recon_wall_object_get_fields(recon_wall_object obj) {
    recon_status status;
    wall_object* object = (wall_object*) obj;
    wall_file* file = (wall_file*) object->wall;
    const msgpack_object* entry;
    size_t i, f;
    uint32_t k;
    if (file->rows == NULL) {
        status = recon_wall_visit_rows(file);
        if (status != RECON_OK) {
            return status;
        }
    }
    /* Start again, so that calling this twice gives the same fields */
    for (f = 0; f < object->ndefinedfields; f++) {
        recon_wall_free_object_field(&(object->fields[f]));
    }
    object->ndefinedfields = 0;
    for (i = 0; i < file->rows->size; i++) {
        entry = &(file->rows->data[i].unpacked->data);
        for (k = 0; k < entry->via.map.size; k++) {
            /* Checked when the entries were read: the value under an object's name is a map */
            if (recon_util_key_is(entry->via.map.ptr[k].key, object->name)) {
                status = recon_wall_object_read_field(obj, &(entry->via.map.ptr[k].val.via.map));
                if (status != RECON_OK) {
                    return status;
                }
            }
        }
    }
    return RECON_OK;
}

recon_status recon_wall_object_get_field(recon_wall_object obj, int index, recon_wall_object_field *out) {
    wall_object* object = (wall_object*) obj;
    if (index < 0 || (size_t) index >= object->ndefinedfields) {
        return RECON_UNDEFINED;
    }
    *out = (recon_wall_object_field) &(object->fields[index]);
    return RECON_OK;
}

recon_status recon_wall_object_get_n_fields(recon_wall_object obj, int *n) {
    wall_object* object = (wall_object*) obj;
    *n = (int) object->ndefinedfields;
    return RECON_OK;
}

recon_status recon_wall_object_get_field_name(recon_wall_object_field field, char **name) {
    *name = ((wall_field*) field)->name;
    return RECON_OK;
}

recon_status recon_wall_object_get_field_value(recon_wall_object_field field, void **value) {
    *value = ((wall_field*) field)->field;
    return RECON_OK;
}

recon_status recon_wall_object_get_field_ischar(recon_wall_object_field field, recon_booleantype *ischar) {
    *ischar = ((wall_field*) field)->fieldischar;
    return RECON_OK;
}

/* Field elements: a map-valued field split into its keys, each with its string value or
 * array of string values */

recon_status recon_wall_object_extract_field_value_element(recon_wall_object_field_element elem, char **name, char ***values, int *no_values) {
    wall_field_element *element = (wall_field_element*) elem;
    *name = element->name;
    *values = element->values;
    *no_values = (int) element->novalues;
    return RECON_OK;
}

recon_status recon_wall_object_get_field_value_n_elements(recon_wall_object_field field, int *n) {
    *n = (int) ((wall_field*) field)->nelements;
    return RECON_OK;
}

recon_status recon_wall_object_get_field_value_element(recon_wall_object_field field, int i, recon_wall_object_field_element *elem) {
    wall_field *wf = (wall_field*) field;
    if (i < 0 || (size_t) i >= wf->nelements) {
        return RECON_UNDEFINED;
    }
    *elem = (recon_wall_object_field_element) &(wf->elements[i]);
    return RECON_OK;
}

recon_status recon_wall_object_find_field_value_element(recon_wall_object_field field, const char *name, recon_wall_object_field_element *elem) {
    size_t i;
    wall_field *wf = (wall_field*) field;
    for (i = 0; i < wf->nelements; i++) {
        if (strcmp(wf->elements[i].name, name) == 0) {
            *elem = (recon_wall_object_field_element) &(wf->elements[i]);
            return RECON_OK;
        }
    }
    return RECON_NOT_FOUND;
}

static void free_element(wall_field_element* element) {
    size_t j;
    free(element->name);
    for (j = 0; j < element->novalues; j++) {
        free(element->values[j]);
    }
    free(element->values);
}

/* One key of a map-valued field: strings and arrays of strings are kept, other values have no
 * strings */
static recon_status visit_element(const msgpack_object* key, const msgpack_object* value, wall_field_element *element) {
    uint32_t i;
    const msgpack_object_array* array;
    memset(element, 0, sizeof (wall_field_element));
    element->name = recon_util_str_copy(key);
    if (element->name == NULL) {
        return RECON_FIELD_DESERIALIZATION_ERROR;
    }
    if (value->type == MSGPACK_OBJECT_STR) {
        element->values = (char**) malloc(sizeof (char*));
        if (element->values == NULL) {
            free_element(element);
            return RECON_BUFFER_RESIZE_ERROR;
        }
        element->values[0] = recon_util_str_copy(value);
        element->novalues = 1;
    } else if (value->type == MSGPACK_OBJECT_ARRAY) {
        array = &(value->via.array);
        element->values = (char**) calloc(array->size + 1, sizeof (char*));
        if (element->values == NULL) {
            free_element(element);
            return RECON_BUFFER_RESIZE_ERROR;
        }
        for (i = 0; i < array->size; i++) {
            if (array->ptr[i].type != MSGPACK_OBJECT_STR) {
                free_element(element);
                return RECON_FIELD_DESERIALIZATION_ERROR;
            }
            element->values[i] = recon_util_str_copy(&(array->ptr[i]));
            element->novalues = i + 1;
        }
    }
    return RECON_OK;
}

recon_status recon_wall_object_parse_field_value_elements(recon_wall_object_field field) {
    recon_status status;
    wall_field *wf = (wall_field*) field;
    const msgpack_object* data;
    wall_field_element *elements;
    uint32_t i;
    size_t j;
    if (wf->fieldischar) {
        //Can use recon_wall_object_get_field_value
        return RECON_SCALAR_FIELD_VALUE;
    }
    data = ((wall_object_mobj*) wf->field)->data;
    if (data->type != MSGPACK_OBJECT_MAP) {
        return RECON_SCALAR_FIELD_VALUE;
    }
    elements = (wall_field_element*) calloc(data->via.map.size + 1, sizeof (wall_field_element));
    if (elements == NULL) {
        return RECON_BUFFER_RESIZE_ERROR;
    }
    for (i = 0; i < data->via.map.size; i++) {
        status = visit_element(&(data->via.map.ptr[i].key), &(data->via.map.ptr[i].val), &(elements[i]));
        if (status != RECON_OK) {
            for (j = 0; j < i; j++) {
                free_element(&(elements[j]));
            }
            free(elements);
            return status;
        }
    }
    for (j = 0; j < wf->nelements; j++) {
        free_element(&(wf->elements[j]));
    }
    free(wf->elements);
    wf->elements = elements;
    wf->nelements = data->via.map.size;
    return RECON_OK;
}
