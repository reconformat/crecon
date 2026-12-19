/*
 * The MIT License
 *
 * Copyright 2014 CyDesign Limited
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in
 * all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
 * THE SOFTWARE.
 */
#ifndef CRECON_H
#define	CRECON_H
#include <stdio.h>
#include <msgpack.h>
#define RECON_OK 0
#define RECON_ALREADY_DEFINED -1
#define RECON_NAME_NOT_UNIQUE -2
#define RECON_INVALID_NUMBER_SIGNALS -3
#define RECON_NOT_FOUND -4
#define RECON_WRITE_ERROR -5
#define RECON_READ_ERROR -6
#define RECON_WRONG_FILE_TYPE -7
#define RECON_DESERIALIZATION_ERROR -8
#define RECON_SERIALIZATION_ERROR -9
#define RECON_NOT_FULLY_DEFINED -10
#define RECON_UNDEFINED -11
#define RECON_INCOMPLETE_ROW -12
#define RECON_INCOMPLETE_FIELD -13
#define RECON_OBJECT_DEFINITION_ERROR -14
#define RECON_BUFFER_RESIZE_ERROR -15
#define RECON_SCALAR_FIELD_VALUE -16
#define RECON_FIELD_DESERIALIZATION_ERROR -17
/* A definition or metadata added after the header was written */
#define RECON_ALREADY_FINALIZED -18
/* A transform string that is not "inv" or "aff(s,o)" (recon-spec CLARIFICATIONS 8.1) */
#define RECON_INVALID_TRANSFORM -19
/* A value of another type than the one asked for */
#define RECON_TYPE_MISMATCH -20

#ifdef	__cplusplus
extern "C" {
#endif
    typedef unsigned char recon_booleantype;

#define RECON_FALSE 0
#define RECON_TRUE 1
    typedef int recon_status;
    typedef void* recon_wall;
    typedef void* recon_wall_table;
    typedef void* recon_wall_object;
    typedef void* recon_wall_signal_pointer;
    typedef void* recon_wall_object_field;
    typedef void* recon_wall_object_mobj;
    typedef void* recon_wall_object_field_element;

    /**
     * Open an existing Wall file for reading. A file that ends part way through an entry, or
     * whose last entries cannot be decoded, still opens: its rows stop at the last complete
     * entry (see recon_wall_is_truncated).
     * @param File name
     * @param Pointer to Wall object
     * @return Status
     */
    recon_status recon_wall_open(const char*, recon_wall*);

    /**
     * Create a new Wall file
     * @param File name
     * @param Number of tables
     * @param Number of objects
     * @param Pointer to Wall object
     * @return Status
     */
    recon_status recon_wall_create(const char*, int, int, recon_wall*);

    /**
     * Close a Wall file, flushing it first, and free everything belonging to it. The wall is
     * freed even when flushing fails.
     * @param The Wall object
     * @return Status
     */
    recon_status recon_wall_close(recon_wall);

    /**
     * Finalize a Wall file (write header). Tables, signals, aliases, objects and metadata can
     * only be added before this; the first row or field entry finalizes the file.
     * @param The Wall object
     * @return Status
     */
    recon_status recon_wall_finalize(recon_wall);

    /**
     * Flush data to file, finalizing first if necessary
     * @param The Wall object
     * @return Status
     */
    recon_status recon_wall_flush(recon_wall);

    /**
     * Whether a wall opened for reading ended part way through an entry (CLARIFICATIONS 9.1),
     * or had an entry that could not be decoded (9.2); reading stops before it. Reads the
     * entries if they have not been read yet.
     * @param The Wall object
     * @param Set to RECON_TRUE if the file was truncated or corrupt
     * @param Set to RECON_TRUE if an entry could not be decoded; may be NULL
     * @return Status
     */
    recon_status recon_wall_is_truncated(recon_wall, recon_booleantype*, recon_booleantype*);

    // METADATA
    //
    // Metadata maps keys to values: numbers, strings, booleans or any msgpack value built
    // with a recon_wall_object_mobj (for nested maps and arrays). It belongs to the file, a
    // table, a variable (signal or alias) of a table, or an object, and is written in the
    // header, so it must be added before the file is finalized. A key can be added once.
    // The mobj passed to the _object variants is copied: the caller still frees it.

    recon_status recon_wall_add_meta_double(recon_wall, const char*, double);
    recon_status recon_wall_add_meta_int(recon_wall, const char*, int);
    recon_status recon_wall_add_meta_string(recon_wall, const char*, const char*);
    recon_status recon_wall_add_meta_boolean(recon_wall, const char*, recon_booleantype);
    recon_status recon_wall_add_meta_object(recon_wall, const char*, recon_wall_object_mobj);

    recon_status recon_wall_table_add_meta_double(recon_wall_table, const char*, double);
    recon_status recon_wall_table_add_meta_int(recon_wall_table, const char*, int);
    recon_status recon_wall_table_add_meta_string(recon_wall_table, const char*, const char*);
    recon_status recon_wall_table_add_meta_boolean(recon_wall_table, const char*, recon_booleantype);
    recon_status recon_wall_table_add_meta_object(recon_wall_table, const char*, recon_wall_object_mobj);

    /* The second argument names a signal or alias already added to the table */
    recon_status recon_wall_table_add_variable_meta_double(recon_wall_table, const char*, const char*, double);
    recon_status recon_wall_table_add_variable_meta_int(recon_wall_table, const char*, const char*, int);
    recon_status recon_wall_table_add_variable_meta_string(recon_wall_table, const char*, const char*, const char*);
    recon_status recon_wall_table_add_variable_meta_boolean(recon_wall_table, const char*, const char*, recon_booleantype);
    recon_status recon_wall_table_add_variable_meta_object(recon_wall_table, const char*, const char*, recon_wall_object_mobj);

    recon_status recon_wall_object_add_meta_double(recon_wall_object, const char*, double);
    recon_status recon_wall_object_add_meta_int(recon_wall_object, const char*, int);
    recon_status recon_wall_object_add_meta_string(recon_wall_object, const char*, const char*);
    recon_status recon_wall_object_add_meta_boolean(recon_wall_object, const char*, recon_booleantype);
    recon_status recon_wall_object_add_meta_object(recon_wall_object, const char*, recon_wall_object_mobj);

    /*
     * Reading metadata, from a wall opened with recon_wall_open (RECON_UNDEFINED otherwise).
     * Each gives a msgpack map, empty when there is none; it stays valid until the wall is
     * closed. Look values up with the recon_meta_find functions.
     */
    recon_status recon_wall_get_meta(recon_wall, msgpack_object*);
    recon_status recon_wall_table_get_meta(recon_wall_table, msgpack_object*);
    recon_status recon_wall_table_get_variable_meta(recon_wall_table, const char*, msgpack_object*);
    recon_status recon_wall_object_get_meta(recon_wall_object, msgpack_object*);

    /* The value of a key in a metadata map: RECON_NOT_FOUND if absent */
    recon_status recon_meta_find(const msgpack_object*, const char*, msgpack_object*);
    /* An integer or floating-point value as a double; RECON_TYPE_MISMATCH for other types */
    recon_status recon_meta_find_double(const msgpack_object*, const char*, double*);
    /* An integer value that fits an int; RECON_TYPE_MISMATCH otherwise */
    recon_status recon_meta_find_int(const msgpack_object*, const char*, int*);
    /* A string value: its bytes (not NUL-terminated) and length; RECON_TYPE_MISMATCH otherwise */
    recon_status recon_meta_find_string(const msgpack_object*, const char*, const char**, size_t*);
    recon_status recon_meta_find_boolean(const msgpack_object*, const char*, recon_booleantype*);

    // TABLE FUNCTIONS

    /**
     * Add a new table to the Wall file
     * @param The Wall object
     * @param Name
     * @param Number of signals
     * @param Number of aliases
     * @param Pointer to returned table object
     * @return Status
     */
    recon_status recon_wall_add_table(recon_wall, const char*, int, int, recon_wall_table*);

    /**
     * Get the number of tables in the Wall file
     * @param The Wall object
     * @param Pointer to number of tables
     * @return Status
     */
    recon_status recon_wall_n_tables(recon_wall, int*);

    /**
     * Fetch a table by index
     * @param The Wall object
     * @param Table index
     * @param Pointer to returned table
     * @return Status
     */
    recon_status recon_wall_get_table(recon_wall, int, recon_wall_table*);

    /**
     * Find a table by name
     * @param The Wall object
     * @param Table name
     * @param Pointer to returned table
     * @return Status
     */
    recon_status recon_wall_find_table(recon_wall, const char*, recon_wall_table*);

    /**
     * Find the first table containing the named signal
     * @param The Wall object
     * @param Signal name
     * @param Pointer to returned table
     * @return Status
     */
    recon_status recon_wall_find_table_for_signal(recon_wall, const char*, recon_wall_table*);

    /**
     * Add a signal to the table
     * @param The Table object
     * @param Signal name
     * @return Status
     */
    recon_status recon_wall_table_add_signal(recon_wall_table, const char*);

    /**
     * Add an aliased signal
     * @param The Table object
     * @param Alias name
     * @param Name of the signal it is an alias of (not another alias)
     * @param The transform, see recon_transform_xxx functions; NULL or "" for none
     * @return Status: RECON_INVALID_TRANSFORM if the transform is not valid
     */
    recon_status recon_wall_table_add_alias(recon_wall_table, const char*, const char*, const char*);

    /**
     * Find a signal by name
     * @param The Table object
     * @param Signal name
     * @param Index of the signal
     * @return Status
     */
    recon_status recon_wall_table_find_signal(recon_wall_table, const char*, int*);

    /**
     * Get an alias's name by index
     * @param The Table object
     * @param Alias index
     * @param Pointer to the name, owned by the table
     * @return Status
     */
    recon_status recon_wall_table_get_alias(recon_wall_table, int, char**);
    /**
     * Get a signal's name by index
     * @param The Table object
     * @param Signal index
     * @param Pointer to the name, owned by the table
     * @return Status
     */
    recon_status recon_wall_table_get_signal(recon_wall_table, int, char**);
    /**
     * The number of signals and aliases in the table
     * @param The Table object
     * @param Number of signals
     * @param Number of aliases
     * @return Status
     */
    recon_status recon_wall_table_n_signals(recon_wall_table, int*, int*);

    /**
     * The number of rows of the table in the file
     * @param The Table object
     * @param Number of rows
     * @return Status
     */
    recon_status recon_wall_table_count_rows(recon_wall_table, int*);

    /*
     * Read a signal or alias: one value per row into the caller's array, which must hold
     * recon_wall_table_count_rows values. An alias's transform is applied (CLARIFICATIONS 8.2);
     * RECON_INVALID_TRANSFORM if it cannot be parsed.
     *
     * Conversions: _double reads numbers (booleans as 0/1, anything else as NaN); _int reads
     * integers (booleans as 0/1, floating-point values rounded, anything else as 0), and an
     * affine alias is computed in double precision and rounded; _boolean reads booleans
     * (numbers are true when non-zero, anything else false); _object gives the msgpack values,
     * valid until the wall is closed (a transformed value is a new scalar).
     */
    recon_status recon_wall_table_get_signal_double(recon_wall_table, const char*, double*);
    recon_status recon_wall_table_get_signal_int(recon_wall_table, const char*, int*);
    recon_status recon_wall_table_get_signal_boolean(recon_wall_table, const char*, recon_booleantype*);
    recon_status recon_wall_table_get_signal_object(recon_wall_table, const char*, msgpack_object*);
    /* The previous name of recon_wall_table_get_signal_int */
    recon_status recon_wall_table_get_signal_integer(recon_wall_table, const char*, int*);

    // ROW FUNCTIONS

    /**
     * Start writing a new row, finalizing the file first if necessary
     * @param The table to be written to
     */
    recon_status recon_wall_table_start_row(recon_wall_table);

    /**
     * Append a double to the current row
     * @param The table to be written to
     * @param The value to be written
     */
    recon_status recon_wall_table_row_add_double(recon_wall_table, double);

    /**
     * Append an int to the current row
     * @param The table to be written to
     * @param The value to be written
     */
    recon_status recon_wall_table_row_add_int(recon_wall_table, int);

    /**
     * Append a string to the current row
     * @param The table to be written to
     * @param The value to be written
     */
    recon_status recon_wall_table_row_add_string(recon_wall_table, const char*);

    /**
     * Append a double array to the current row
     * @param The table to be written to
     * @param The value to be written
     * @param The number of values in the array
     */
    recon_status recon_wall_table_row_add_double_array(recon_wall_table, const double*, int);

    /**
     * Append an int array to the current row
     * @param The table to be written to
     * @param The value to be written
     * @param The number of values in the array
     */
    recon_status recon_wall_table_row_add_int_array(recon_wall_table, const int*, int);

    /**
     * Append a string array to the current row
     * @param The table to be written to
     * @param The value to be written
     * @param The number of values in the array
     */
    recon_status recon_wall_table_row_add_string_array(recon_wall_table, const char* const*, int);

    /**
     * Close the current row
     * @param The table to be written to
     */
    recon_status recon_wall_table_end_row(recon_wall_table);

    // OBJECT FUNCTIONS

    /**
     * Add an object to the Wall file
     * @param The Wall object
     * @param Object name (tables and objects share one namespace)
     * @param Pointer to returned object
     * @return Status
     */
    recon_status recon_wall_add_object(recon_wall, const char*, recon_wall_object*);
    /**
     * The number of objects
     * @param The Wall object
     * @param Number of objects
     * @return Status
     */
    recon_status recon_wall_n_objects(recon_wall, int*);
    recon_status recon_wall_get_object(recon_wall, int, recon_wall_object*);
    recon_status recon_wall_find_object(recon_wall, const char*, recon_wall_object*);

    /*
     * Writing a field entry: start, add one or more fields, end. The first entry finalizes the
     * file. The mobj passed to add_field_object is copied: the caller still frees it.
     */
    recon_status recon_wall_start_field_entry(recon_wall_object obj);
    recon_status recon_wall_object_add_field_string(recon_wall_object, const char*, const char*);
    recon_status recon_wall_object_add_field_double(recon_wall_object, const char*, double);
    recon_status recon_wall_object_add_field_int(recon_wall_object, const char*, int);
    recon_status recon_wall_object_add_field_boolean(recon_wall_object, const char*, recon_booleantype);
    recon_status recon_wall_object_add_field_object(recon_wall_object, const char*, recon_wall_object_mobj);
    recon_status recon_wall_end_field_entry(recon_wall_object obj);


    recon_status recon_wall_table_find_row_index(recon_wall_table tab, int tableIndex, int *bufferIndex);
    /* The nth row of the table: one value per signal, converted as for get_signal_* */
    recon_status recon_wall_table_get_row_double(recon_wall_table tab, int n, double *out);
    recon_status recon_wall_table_get_row_integer(recon_wall_table tab, int n, int *out);
    recon_status recon_wall_table_get_row_boolean(recon_wall_table tab, int n, recon_booleantype *out);
    recon_status recon_wall_table_get_row_object(recon_wall_table tab, int n, msgpack_object* out);

    /* Helper methods for generation of object field entries in msgpack object form. Used
     * in conjunction with direct calls to msgpack_pack functions.
     * Example form (for existing recon_wall_objet obj):
     *
     * recon_wall_object_mobj m_obj;
     * msgpack_packer *packer;
     * recon_wall_object_new_mobj(&m_obj);
     * recon_wall_object_get_mobj_packer(m_obj, &packer);
     * msgpack_pack_map(packer, ...);
     * msgpack_pack_str(packer, ...);
     * ....
     * recon_wall_object_finish_mobj(m_obj);
     * recon_wall_object_add_field_object(obj, "name", m_obj);
     * recon_wall_object_free_mobj(m_obj);
     *
     */
    recon_status recon_wall_object_new_mobj(recon_wall_object_mobj *mobj);
    recon_status recon_wall_object_finish_mobj(recon_wall_object_mobj mobj);
    recon_status recon_wall_object_free_mobj(recon_wall_object_mobj mobj);
    /* An mobj that refers to a value without copying it (the value must outlive the mobj) */
    recon_status recon_wall_object_new_mobj_from_file(recon_wall_object_mobj *mobj, const msgpack_object *obj_in);
    recon_status recon_wall_object_get_mobj_packer(recon_wall_object_mobj mobj, msgpack_packer **pack);
    recon_status recon_wall_object_get_mobj_buffer(recon_wall_object_mobj mobj, msgpack_sbuffer **buff);
    recon_status recon_wall_object_get_mobj_data(recon_wall_object_mobj mobj, msgpack_object **data);
    recon_status recon_wall_object_print_mobj(recon_wall_object_mobj mobj);

    /* Methods for processing individual object fields and their elements, on a wall opened for
     * reading. recon_wall_object_get_fields applies the object's field entries in file order
     * (a later value replaces an earlier one, CLARIFICATIONS 5.1.5). A string field's value is
     * a NUL-terminated char*; any other is a recon_wall_object_mobj. Both are owned by the
     * object. */
    recon_status recon_wall_object_get_fields(recon_wall_object obj);
    recon_status recon_wall_object_find_field(recon_wall_object obj, const char* name, int* out);
    recon_status recon_wall_object_get_field(recon_wall_object obj, int index, recon_wall_object_field *out);
    recon_status recon_wall_object_get_n_fields(recon_wall_object obj, int *n);
    recon_status recon_wall_object_get_field_name(recon_wall_object_field field, char **name);
    recon_status recon_wall_object_extract_field_value_element(recon_wall_object_field_element elem, char **name, char ***values, int *no_values);
    recon_status recon_wall_object_get_field_value_n_elements(recon_wall_object_field field, int *n);
    recon_status recon_wall_object_get_field_value_element(recon_wall_object_field field, int i, recon_wall_object_field_element *elem);
    recon_status recon_wall_object_find_field_value_element(recon_wall_object_field field, const char *name, recon_wall_object_field_element *elem);
    recon_status recon_wall_object_parse_field_value_elements(recon_wall_object_field field);
    recon_status recon_wall_object_get_field_value(recon_wall_object_field field, void **value);
    recon_status recon_wall_object_get_field_ischar(recon_wall_object_field field, recon_booleantype *ischar);
    // TRANSFORMATIONS
    //
    // A transform is a string: "inv" or "aff(scale,offset)" meaning x*scale + offset
    // (CLARIFICATIONS section 8). The create functions allocate it: free() it after use.

    /* No transform: sets the string to NULL */
    recon_status recon_transform_create_none(char**);
    recon_status recon_transform_create_inverse(char**);
    /* aff(scale,offset), or no transform for (1,0); RECON_INVALID_TRANSFORM if not finite */
    recon_status recon_transform_create_affine(char**, double, double);
    /* NULL or "" is no transform; an invalid transform gives the value unchanged and
     * RECON_INVALID_TRANSFORM */
    recon_status recon_transform_apply_double(const char*, double, double*);
    /* An affine transform of an integer is computed in double precision and rounded */
    recon_status recon_transform_apply_int(const char*, int, int*);
    recon_status recon_transform_apply_boolean(const char*, recon_booleantype, recon_booleantype*);

#ifdef	__cplusplus
}
#endif

#endif	/* CRECON_H */
