#ifndef CRECON_IMPL_H
#define	CRECON_IMPL_H

#include "crecon.h"
#include <stdio.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>

#ifdef	__cplusplus
extern "C" {
#endif

	/* Written where an entry's length goes, then overwritten once the entry is complete */
	static const char recon_size_placeholder[4] = {'X', 'X', 'X', 'X'};

	/* One wall entry: its bytes and the msgpack value decoded from them */
	typedef struct {
		char* data;
		msgpack_unpacked* unpacked;
	} recon_wall_row;

	typedef struct {
		size_t size;
		recon_wall_row* data;
		size_t alloc;
	} recon_wall_row_buffer;

	/* Metadata being written: packed key/value pairs, to go in a map of n entries */
	typedef struct {
		msgpack_sbuffer sbuf;
		msgpack_packer pk;
		uint32_t n;
		char** keys;
		size_t alloc;
	} recon_meta_builder;

	typedef struct {
		recon_wall wall;
		char* name;
		size_t nsignals;
		size_t ndefinedsignals;
		size_t naliases;
		size_t ndefinedaliases;
		char** signals;
		char** aliases;
		char** aliased;
		char** transforms; /* NULL where an alias has no transform */
		size_t nrows;
		/* Writing: table metadata, and per variable (signals, then aliases) */
		recon_meta_builder* meta;
		recon_meta_builder** varmeta;
		/* Reading: tmeta and vmeta maps from the header (nil when absent) */
		msgpack_object readmeta;
		msgpack_object readvmeta;
	} wall_table;
        
        typedef struct {
            char *name;
            char **values;
            size_t novalues;
        } wall_field_element;

	typedef struct {
		msgpack_sbuffer* buffer;
		msgpack_packer* packer;
                msgpack_unpacked* msg;
                msgpack_object* data;
                recon_booleantype finalized;
        } wall_object_mobj;

	/* A field read from the file: a NUL-terminated string, or a wall_object_mobj referring to
	 * the value in the entry */
	typedef struct {
		char* name;
		void* field;
		recon_booleantype fieldischar;
                wall_field_element* elements;
                size_t nelements;
	} wall_field;

	/* A field being written: its packed value */
	typedef struct {
		char* name;
		msgpack_sbuffer value;
	} wall_buffered_field;

	typedef struct {
		recon_wall wall;
		char* name;
		wall_field* fields;
		size_t sizefields;
		size_t ndefinedfields;
		wall_buffered_field* bufferedfields;
		size_t sizebufferedfields;
		size_t nbufferedfields;
		recon_meta_builder* meta;
		msgpack_object readmeta;
	} wall_object;

	typedef struct {
		FILE* fp;
		recon_booleantype finalized;
		recon_booleantype reading;
		size_t ntables;
		size_t ndefinedtables;
		wall_table* tables;
		size_t nobjects;
		size_t ndefinedobjects;
		wall_object *objects;
		// Serialization
		msgpack_sbuffer* buffer;
		msgpack_packer* packer;
		recon_meta_builder* meta;
		// Row writing variables
		wall_table* currentrowtable;
		size_t currentrowtablesize;
		size_t currentrowwritten;
		size_t positionatrowstart;
		//Field writing variables
		wall_object* currentfield;
		size_t positionatfieldstart;
		// Reading: the header, kept for the metadata and names it holds
		char* headerdata;
		msgpack_unpacked* header;
		msgpack_object readmeta;
		long filesize;
		// Row reading: nrows is -1 until the entries have been read
		long nrows;
		long datastart;
		recon_wall_row_buffer* rows;
		recon_booleantype truncated;
		recon_booleantype corrupt;
	} wall_file;

	/* A parsed transform string */
	typedef struct {
		int kind; /* RECON_TRANSFORM_NONE, _INV or _AFF */
		double scale;
		double offset;
	} recon_transform_parsed;
#define RECON_TRANSFORM_NONE 0
#define RECON_TRANSFORM_INV 1
#define RECON_TRANSFORM_AFF 2

	/* Parses a transform string (NULL or "" is none); RECON_INVALID_TRANSFORM if invalid */
	recon_status recon_transform_parse(const char*, recon_transform_parsed*);
	double recon_transform_parsed_double(const recon_transform_parsed*, double);
	int recon_transform_parsed_int(const recon_transform_parsed*, int);
	recon_booleantype recon_transform_parsed_boolean(const recon_transform_parsed*, recon_booleantype);
	/* Transforms a msgpack value: numbers and booleans per CLARIFICATIONS 8.2, others unchanged */
	msgpack_object recon_transform_parsed_object(const recon_transform_parsed*, msgpack_object);

	uint32_t recon_util_bytes_to_int(const unsigned char*);
	void recon_util_int_to_bytes(uint32_t, char*);

	/* Overwrites len bytes of the buffer at position (which must already be written) */
	int recon_util_sbuffer_overwrite(msgpack_sbuffer*, size_t, const char*, size_t);
	int recon_util_digits(int);
	/* A NUL-terminated copy of a string */
	char* recon_util_strdup(const char*);
	/* A NUL-terminated copy of a msgpack str, or NULL if it is not a str */
	char* recon_util_str_copy(const msgpack_object*);
	/* Packs a NUL-terminated string as a msgpack str */
	void recon_util_pack_string(msgpack_packer*, const char*);

	/* Whether a msgpack key is exactly the string name (not merely a prefix of it) */
	int recon_util_key_is(msgpack_object key, const char* name);
	/* The value of a key in a msgpack map, or NULL (also when the object is not a map) */
	const msgpack_object* recon_util_map_find(const msgpack_object* map, const char* key);

	/* Metadata being written */
	recon_status recon_meta_builder_key(recon_meta_builder**, const char*, msgpack_packer**);
	void recon_meta_builder_pack(msgpack_packer*, const recon_meta_builder*);
	void recon_meta_builder_free(recon_meta_builder*);
	/* The metadata map read from a header: a map, or an empty one for nil or anything else */
	msgpack_object recon_meta_read(const msgpack_object*);

	recon_status recon_wall_free_object(wall_object*);
	recon_status recon_wall_free_object_field(wall_field*);
	recon_status recon_wall_object_find_buffered_field(recon_wall_object , const char* , int* );
	recon_status recon_wall_pack_fixed_header(wall_file* , uint32_t );
	recon_status recon_wall_free_table(wall_table* );
	recon_status recon_wall_unpack_fixed_header(wall_file* , uint32_t* );
	recon_status recon_wall_visit_rows(wall_file* );
	recon_status recon_object_buffer_create(recon_wall_row_buffer** );
	recon_status recon_wall_row_buffer_size(recon_wall_row_buffer* , int* );
	recon_status recon_wall_row_buffer_get(recon_wall_row_buffer* , int , recon_wall_row** );
	recon_status recon_wall_row_buffer_get_object(recon_wall_row_buffer* , int, msgpack_object** );
	recon_status recon_wall_row_buffer_append(recon_wall_row_buffer*, char*, size_t);
	recon_status recon_wall_row_destroy(recon_wall_row* );
	recon_status recon_wall_row_buffer_destroy(recon_wall_row_buffer* );
	recon_status recon_wall_object_read_field(recon_wall_object obj, const msgpack_object_map *fieldmap);
	recon_status recon_wall_table_find_alias(recon_wall_table tab, const char* name, char** of, char** transform);
	/* Adds an alias without checking its base or transform (for reading) */
	recon_status recon_wall_table_add_alias_unchecked(recon_wall_table, const char*, const char*, const char*);
	/* Resolves a signal or alias to its column and transform */
	recon_status recon_wall_table_resolve(wall_table*, const char*, int*, recon_transform_parsed*);
	/* The index of a signal (0..nsignals-1) or alias (nsignals + its index), or -1 */
	int recon_wall_table_variable_index(const wall_table*, const char*);
	/* Whether a name is already a table or object of the wall */
	int recon_wall_name_taken(const wall_file*, const char*);

#ifdef	__cplusplus
}
#endif

#endif	/* CRECON_IMPL_H */
