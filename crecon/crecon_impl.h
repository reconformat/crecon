/*
 * Internal to crecon: not installed
 *
 * Copyright (c) 2014-2015 CyDesign Limited
 * Copyright (c) 2026 CAE Tech Limited
 * SPDX-License-Identifier: MIT
 */
#ifndef CRECON_IMPL_H
#define CRECON_IMPL_H

#include "crecon.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stddef.h>

/* A name index over an array the caller owns: open addressing, each slot an array position + 1.
   key gives item i's key bytes (NULL: not indexed). A key already present keeps its first item,
   as a linear search would. The array may move between calls; pass it each time. */
typedef const char* (*recon_index_key)(const void* items, size_t i, size_t* length);
typedef struct {
    size_t* slots;
    size_t capacity, count;
} recon_index;

/* A growable array of n elements of the given size: makes room for one more */
int recon_grow(void** array, size_t* alloc, size_t n, size_t size);

/* Metadata: written as packed key/value pairs, read from a map in the header. wall or meld is
 * its owner, which says whether it can still be written. */
struct recon_meta {
    recon_wall* wall;
    recon_meld* meld;
    msgpack_sbuffer sbuf;
    msgpack_packer pk;
    uint32_t n;
    char** keys;
    size_t alloc;
    msgpack_object map;
};

void recon_meta_init(recon_meta* meta, recon_wall* wall);
/* For reading: the map (nil, absent or not a map is empty) */
void recon_meta_set_map(recon_meta* meta, const msgpack_object* map);
void recon_meta_destroy(recon_meta* meta);
/* Packs the metadata as a map */
void recon_meta_pack(msgpack_packer* pk, const recon_meta* meta);
/* A heap metadata for a variable, made on first use */
recon_status recon_meta_get_or_make(recon_meta** meta, recon_wall* wall);

typedef struct {
    char* name;
    recon_meta* meta;
} recon_signal;

typedef struct {
    char* name;
    char* signal;
    char* transform; /* NULL for none */
    recon_meta* meta;
} recon_alias;

struct recon_wall_table {
    recon_wall* wall;
    char* name;
    recon_signal* signals;
    size_t nsignals, asignals;
    recon_alias* aliases;
    size_t naliases, aaliases;
    recon_index signalindex, aliasindex; /* by name */
    recon_index vmetaindex; /* vmeta's keys, made on first use */
    bool vmetaindexed;
    recon_meta meta;
    /* Reading: vmeta from the header, and each row (an array of nsignals values) in file order */
    msgpack_object vmeta;
    const msgpack_object_array** rows;
    size_t nrows, arows;
};

typedef struct {
    char* name;
    msgpack_object value;
} recon_field;

struct recon_wall_object {
    recon_wall* wall;
    char* name;
    recon_meta meta;
    /* Writing: the fields of the entry being written, packed as key/value pairs */
    msgpack_sbuffer pending;
    msgpack_packer pendingpk;
    char** pendingnames;
    size_t npending, apending;
    /* Reading: the field entries (maps) in file order, and the fields they make */
    const msgpack_object_map** entries;
    size_t nentries, aentries;
    recon_field* fields;
    size_t nfields, afields;
    bool fieldsapplied;
};

/* One wall entry: its bytes and the value decoded from them */
typedef struct {
    char* data;
    msgpack_unpacked unpacked;
} recon_entry;

struct recon_wall {
    recon_io io;
    bool reading;
    bool finalized;
    recon_wall_table** tables;
    size_t ntables, atables;
    recon_wall_object** objects;
    size_t nobjects, aobjects;
    recon_meta meta;
    /* Writing: entries not yet written, and where the next write goes */
    msgpack_sbuffer buffer;
    msgpack_packer pk;
    uint64_t written;
    recon_wall_table* rowtable;   /* the table whose row is being written */
    recon_wall_object* fieldobject; /* the object whose field entry is being written */
    size_t entrystart;
    size_t rowvalues;
    /* Reading */
    char* headerdata;
    msgpack_unpacked header;
    bool haveheader;
    uint64_t datastart;
    recon_entry* entries;
    size_t nentries, aentries;
    bool loaded, truncated, corrupt;
};

/* Reading entries: done once, on first need */
recon_status recon_wall_load(recon_wall* wall);
/* Writing: whether declarations can still be made */
recon_status recon_wall_can_declare(recon_wall* wall);
/* Writing: the header, if not yet written; then an entry can be started */
recon_status recon_wall_begin_entry(recon_wall* wall);
/* Writing: patches the entry's length, and flushes if enough is buffered */
recon_status recon_wall_end_entry(recon_wall* wall);
/* Whether a name is a table or object of the wall */
bool recon_wall_name_taken(const recon_wall* wall, const char* name);
/* For reading: tables and objects from the header, without the writing checks */
recon_status recon_wall_table_new(recon_wall* wall, const char* name, recon_wall_table** table);
recon_status recon_wall_object_new(recon_wall* wall, const char* name, recon_wall_object** object);
recon_status recon_wall_table_add_signal_unchecked(recon_wall_table* table, const char* name);
recon_status recon_wall_table_add_alias_unchecked(recon_wall_table* table, const char* name, const char* signal, const char* transform);
void recon_wall_table_free(recon_wall_table* table);
void recon_wall_object_free(recon_wall_object* object);

/* I/O on files */
recon_status recon_io_file(const char* path, bool write, recon_io* io);
/* Reads exactly size bytes at offset: RECON_OK, or RECON_READ_ERROR (*got says how many came,
 * fewer at the end of the data) */
recon_status recon_io_read(const recon_io* io, uint64_t offset, void* buffer, size_t size, size_t* got);
/* Reads size bytes at offset into a new buffer, growing it as data arrives so a corrupt length
 * does not allocate it all up front; *got < size at the end of the data */
recon_status recon_io_read_alloc(const recon_io* io, uint64_t offset, size_t size, char** buffer, size_t* got);

/* Transforms */
typedef struct {
    int kind; /* RECON_TRANSFORM_NONE, _INV or _AFF */
    double scale;
    double offset;
} recon_transform;
#define RECON_TRANSFORM_NONE 0
#define RECON_TRANSFORM_INV 1
#define RECON_TRANSFORM_AFF 2
recon_status recon_transform_parse(const char* s, recon_transform* t);
double recon_transform_double(const recon_transform* t, double x);
bool recon_transform_bool(const recon_transform* t, bool x);
/* Numbers and booleans per CLARIFICATIONS 8.2; other values unchanged */
msgpack_object recon_transform_value(const recon_transform* t, msgpack_object o);

/* Columns: a wall column is one value of each row, a meld column one array */
typedef struct {
    const msgpack_object_array* const* rows; /* wall: each row */
    size_t column;                           /* wall: the value's index in a row */
    const msgpack_object_array* array;       /* meld: the column */
    size_t n;
} recon_column;

void recon_column_read_double(const recon_column* c, const recon_transform* t, double* values);
void recon_column_read_float(const recon_column* c, const recon_transform* t, float* values);
void recon_column_read_int64(const recon_column* c, const recon_transform* t, int64_t* values);
void recon_column_read_bool(const recon_column* c, const recon_transform* t, bool* values);
void recon_column_read_value(const recon_column* c, const recon_transform* t, msgpack_object* values);
recon_column_type recon_column_type_of(const recon_column* c, const recon_transform* t);
double recon_object_to_double(const msgpack_object* o);

/* Meld */
typedef struct {
    uint64_t offset, length;
    bool present; /* false when "i" or "l" is not an unsigned integer (6.4) */
} recon_block_ref;

/* A block read and decoded */
typedef struct {
    uint64_t key[3]; /* offset, length, filter: the block cache's key (recon_meld.blockindex) */
    char* data;
    msgpack_unpacked unpacked;
} recon_block;

/* A meld variable's filter, "f" in toff (CLARIFICATIONS 7.7) */
typedef enum {
    RECON_FILTER_NONE = 0,    /* absent or nil */
    RECON_FILTER_SHUFFLE = 1, /* "shuffle" */
    RECON_FILTER_UNKNOWN = 2  /* anything else: the data is RECON_UNSUPPORTED */
} recon_filter;

typedef struct {
    char* name;
    char* transform; /* NULL for none */
    recon_block_ref block;
    /* Reading: the filter from toff. Writing: whether the signal's block was shuffled. */
    recon_filter filter;
    recon_meta* meta;
    /* Writing: an alias's signal (its index), or -1 for a signal */
    ptrdiff_t signal;
} recon_meld_variable;

struct recon_meld_table {
    recon_meld* meld;
    char* name;
    recon_meta meta;
    msgpack_object vmeta;
    recon_meld_variable* variables;
    size_t nvariables, avariables;
    recon_index names; /* variables by name */
    recon_index vmetaindex; /* vmeta's keys, made on first use */
    bool vmetaindexed;
    /* Writing: the length of the first column written */
    size_t nrows;
    bool hasrows;
};

struct recon_meld_object {
    recon_meld* meld;
    char* name;
    recon_meta meta;
    recon_block_ref block;
    /* Writing: the fields of the entry being written, packed as key/value pairs */
    bool begun;
    msgpack_sbuffer fields;
    msgpack_packer pk;
    uint32_t nfields;
    char** fieldnames;
    size_t afieldnames;
};

struct recon_meld {
    recon_io io;
    bool reading;
    char* headerdata;
    msgpack_unpacked header;
    uint64_t datastart;
    recon_codec codec;
    /* Writing: float columns shuffled (gzip only). Reading: comp is a string, so filters are
     * allowed (7.7). */
    bool shuffle;
    /* Writing: doubles stored as float 32; the header written; the end of the data written; the
     * header's length; the first write error, after which nothing more is written */
    bool single;
    bool finalized;
    uint64_t end;
    uint32_t headersize;
    recon_status failed;
    recon_meta meta;
    recon_meld_table** tables;
    size_t ntables, atables;
    recon_meld_object** objects;
    size_t nobjects, aobjects;
    recon_block** blocks;
    size_t nblocks, ablocks;
    recon_index blockindex;
};

/* bzip2: decompresses every stream in the input into a new buffer; RECON_UNSUPPORTED without
 * bzip2, RECON_DESERIALIZATION_ERROR if the data is not complete bzip2 */
recon_status recon_bunzip2(const char* in, size_t size, char** out, size_t* outsize);
/* bzip2: compresses the input as one stream into a new buffer; RECON_UNSUPPORTED without bzip2 */
recon_status recon_bzip2(const char* in, size_t size, char** out, size_t* outsize);

/* gzip (zlib): decompresses every member in the input into a new buffer, at most what deflate
 * can produce from it; RECON_DESERIALIZATION_ERROR if the data is not complete gzip */
recon_status recon_gunzip(const char* in, size_t size, char** out, size_t* outsize);
/* gzip: compresses the input as one member into a new buffer */
recon_status recon_gzip(const char* in, size_t size, char** out, size_t* outsize);
/* The shuffle filter (7.7) on a packed column: a new buffer of the same size and shuffled true
 * if the column is one or more values all float 64 or all float 32, else nothing (shuffled
 * false) */
recon_status recon_shuffle(const char* in, size_t size, char** out, bool* shuffled);
/* Reassembles a shuffled column into a new buffer; RECON_DESERIALIZATION_ERROR if it is not an
 * array header followed by the byte planes of floats of one width */
recon_status recon_unshuffle(const char* in, size_t size, char** out, size_t* outsize);

/* Whether a meld's declarations can still change: written, not finalized */
recon_status recon_meld_can_declare(recon_meld* meld);
/* At close of a meld being written: finalizes if not yet, rewrites the header with the offsets;
 * RECON_MISSING_DATA if a signal or object was never written, RECON_INCOMPLETE_FIELD if an
 * object's fields were not ended */
recon_status recon_meld_finish(recon_meld* meld);
/* A table's variable by name (its index), or NULL; the last variable added to the index */
recon_meld_variable* recon_meld_find_variable(recon_meld_table* table, const char* name);
bool recon_meld_index_variable(recon_meld_table* table);
/* Packs a value, doubles as float 32 when single (in arrays and maps too) */
void recon_pack_value(msgpack_packer* pk, const msgpack_object* o, bool single);

/* Strings */
char* recon_strdup(const char* s);
/* A NUL-terminated copy of a msgpack str, or NULL if it is not a str */
char* recon_str_copy(const msgpack_object* o);
void recon_pack_string(msgpack_packer* pk, const char* s);
bool recon_key_is(const msgpack_object* key, const char* name);
/* A map's value for a key, or NULL (also when it is not a map) */
const msgpack_object* recon_map_find(const msgpack_object* map, const char* key);

/* msgpack_unpack_next for data from a file: a value whose arrays, maps, strings, bins or exts
   declare more than the bytes left could hold is MSGPACK_UNPACK_CONTINUE (cut short), never
   given to msgpack-c, which would allocate the declared size first */
msgpack_unpack_return recon_unpack(msgpack_unpacked* result, const char* data, size_t size, size_t* offset);

/* recon_index (declared above) */
void recon_index_free(recon_index* index);
bool recon_index_add(recon_index* index, const void* items, recon_index_key key, size_t i);
/* Item position, or -1 */
ptrdiff_t recon_index_find(const recon_index* index, const void* items, recon_index_key key, const char* name, size_t length);
/* Every key of a msgpack map (items: the map's msgpack_object_kv array); string keys only */
const char* recon_map_key(const void* items, size_t i, size_t* length);
/* A map indexed (once, by the caller) and searched: the value or NULL */
bool recon_index_map(recon_index* index, const msgpack_object* map);
const msgpack_object* recon_index_map_find(const recon_index* index, const msgpack_object* map, const char* key);
void recon_put_u32(uint32_t value, char* bytes);
uint32_t recon_get_u32(const unsigned char* bytes);

#endif /* CRECON_IMPL_H */
