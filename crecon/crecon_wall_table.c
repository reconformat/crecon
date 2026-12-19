#include "crecon_impl.h"

recon_status recon_wall_add_table(recon_wall wall, const char* name, int nSignals, int nAliases, recon_wall_table* out) {
    wall_table* table;
    wall_file* file = (wall_file*) wall;
    if (file->finalized) {
        return RECON_ALREADY_FINALIZED;
    }
    if (file->ndefinedtables >= file->ntables) {
        return RECON_ALREADY_DEFINED;
    }
    if (nSignals < 0 || nAliases < 0) {
        return RECON_INVALID_NUMBER_SIGNALS;
    }
    if (name == NULL) {
        return RECON_UNDEFINED;
    }
    /* Tables and objects share one namespace (4.1) */
    if (recon_wall_name_taken(file, name)) {
        return RECON_NAME_NOT_UNIQUE;
    }
    table = &(file->tables[file->ndefinedtables]);
    memset(table, 0, sizeof (wall_table));
    table->wall = wall;
    table->name = recon_util_strdup(name);
    table->nsignals = (size_t) nSignals;
    table->naliases = (size_t) nAliases;
    /* One spare element each, so that none is a zero-size allocation */
    table->signals = (char**) calloc(table->nsignals + 1, sizeof (char*));
    table->aliases = (char**) calloc(table->naliases + 1, sizeof (char*));
    table->aliased = (char**) calloc(table->naliases + 1, sizeof (char*));
    table->transforms = (char**) calloc(table->naliases + 1, sizeof (char*));
    table->varmeta = (recon_meta_builder**) calloc(table->nsignals + table->naliases + 1, sizeof (recon_meta_builder*));
    if (table->name == NULL || table->signals == NULL || table->aliases == NULL || table->aliased == NULL
            || table->transforms == NULL || table->varmeta == NULL) {
        recon_wall_free_table(table);
        return RECON_BUFFER_RESIZE_ERROR;
    }
    file->ndefinedtables++;
    *out = table;
    return RECON_OK;
}

recon_status recon_wall_n_tables(recon_wall wall, int* n) {
    wall_file* file = (wall_file*) wall;
    *n = (int) file->ndefinedtables;
    return RECON_OK;
}

recon_status recon_wall_table_n_signals(recon_wall_table tab, int* nsignals, int* naliases) {
    wall_table* table = (wall_table*) tab;
    *nsignals = (int) table->nsignals;
    *naliases = (int) table->naliases;
    return RECON_OK;
}

recon_status recon_wall_free_table(wall_table* table) {
    size_t i;
    for (i = 0; table->signals != NULL && i < table->ndefinedsignals; i++) {
        free(table->signals[i]);
    }
    for (i = 0; table->aliases != NULL && i < table->ndefinedaliases; i++) {
        free(table->aliases[i]);
        free(table->aliased[i]);
        free(table->transforms[i]);
    }
    for (i = 0; table->varmeta != NULL && i < table->nsignals + table->naliases; i++) {
        recon_meta_builder_free(table->varmeta[i]);
    }
    free(table->signals);
    free(table->aliases);
    free(table->aliased);
    free(table->transforms);
    free(table->varmeta);
    recon_meta_builder_free(table->meta);
    free(table->name);
    memset(table, 0, sizeof (wall_table));
    return RECON_OK;
}

int recon_wall_table_variable_index(const wall_table* table, const char* name) {
    size_t i;
    for (i = 0; i < table->ndefinedsignals; i++) {
        if (strcmp(name, table->signals[i]) == 0) {
            return (int) i;
        }
    }
    for (i = 0; i < table->ndefinedaliases; i++) {
        if (strcmp(name, table->aliases[i]) == 0) {
            return (int) (table->nsignals + i);
        }
    }
    return -1;
}

recon_status recon_wall_table_add_signal(recon_wall_table tab, const char* name) {
    wall_table* table = (wall_table*) tab;
    if (((wall_file*) table->wall)->finalized) {
        return RECON_ALREADY_FINALIZED;
    }
    if (table->ndefinedsignals >= table->nsignals) {
        return RECON_ALREADY_DEFINED;
    }
    if (name == NULL) {
        return RECON_UNDEFINED;
    }
    /* Signals and aliases share one namespace (4.2) */
    if (recon_wall_table_variable_index(table, name) >= 0) {
        return RECON_NAME_NOT_UNIQUE;
    }
    table->signals[table->ndefinedsignals] = recon_util_strdup(name);
    if (table->signals[table->ndefinedsignals] == NULL) {
        return RECON_BUFFER_RESIZE_ERROR;
    }
    table->ndefinedsignals++;
    return RECON_OK;
}

recon_status recon_wall_table_find_signal(recon_wall_table tab, const char* name, int* index) {
    size_t i;
    wall_table* table = (wall_table*) tab;
    for (i = 0; i < table->ndefinedsignals; i++) {
        if (strcmp(name, table->signals[i]) == 0) {
            *index = (int) i;
            return RECON_OK;
        }
    }
    return RECON_NOT_FOUND;
}

recon_status recon_wall_table_find_alias(recon_wall_table tab, const char* name, char** of, char** transform) {
    size_t i;
    wall_table* table = (wall_table*) tab;
    for (i = 0; i < table->ndefinedaliases; i++) {
        if (strcmp(name, table->aliases[i]) == 0) {
            *of = table->aliased[i];
            *transform = table->transforms[i];
            return RECON_OK;
        }
    }
    return RECON_NOT_FOUND;
}

recon_status recon_wall_table_resolve(wall_table* table, const char* name, int* column, recon_transform_parsed* transform) {
    char* of;
    char* t;
    recon_status status;
    if (recon_wall_table_find_signal(table, name, column) == RECON_OK) {
        return recon_transform_parse(NULL, transform);
    }
    status = recon_wall_table_find_alias(table, name, &of, &t);
    if (status != RECON_OK) {
        return status;
    }
    /* The base must be a signal: an alias of anything else is unavailable (5.2.1) */
    status = recon_wall_table_find_signal(table, of, column);
    if (status != RECON_OK) {
        return status;
    }
    return recon_transform_parse(t, transform);
}

recon_status recon_wall_table_get_signal(recon_wall_table tab, int index, char** name) {
    wall_table* table = (wall_table*) tab;
    if (index < 0 || (size_t) index >= table->ndefinedsignals) {
        return RECON_UNDEFINED;
    }
    *name = table->signals[index];
    return RECON_OK;
}

recon_status recon_wall_table_get_alias(recon_wall_table tab, int index, char** name) {
    wall_table* table = (wall_table*) tab;
    if (index < 0 || (size_t) index >= table->ndefinedaliases) {
        return RECON_UNDEFINED;
    }
    *name = table->aliases[index];
    return RECON_OK;
}

recon_status recon_wall_table_add_alias_unchecked(recon_wall_table tab, const char* alias, const char* signal, const char* transform) {
    wall_table* table = (wall_table*) tab;
    size_t i = table->ndefinedaliases;
    if (table->ndefinedaliases >= table->naliases) {
        return RECON_ALREADY_DEFINED;
    }
    if (recon_wall_table_variable_index(table, alias) >= 0) {
        return RECON_NAME_NOT_UNIQUE;
    }
    table->aliases[i] = recon_util_strdup(alias);
    table->aliased[i] = recon_util_strdup(signal);
    /* An empty transform is no transform, and is not written (8.1.4) */
    table->transforms[i] = (transform == NULL || transform[0] == '\0') ? NULL : recon_util_strdup(transform);
    if (table->aliases[i] == NULL || table->aliased[i] == NULL || (transform != NULL && transform[0] != '\0' && table->transforms[i] == NULL)) {
        free(table->aliases[i]);
        free(table->aliased[i]);
        free(table->transforms[i]);
        table->aliases[i] = table->aliased[i] = table->transforms[i] = NULL;
        return RECON_BUFFER_RESIZE_ERROR;
    }
    table->ndefinedaliases++;
    return RECON_OK;
}

recon_status recon_wall_table_add_alias(recon_wall_table tab, const char* alias, const char* signal, const char* transform) {
    int other;
    recon_transform_parsed parsed;
    wall_table* table = (wall_table*) tab;
    if (((wall_file*) table->wall)->finalized) {
        return RECON_ALREADY_FINALIZED;
    }
    if (alias == NULL || signal == NULL) {
        return RECON_UNDEFINED;
    }
    /* The base must be a signal, not another alias (5.2.1) */
    if (recon_wall_table_find_signal(table, signal, &other) != RECON_OK) {
        return RECON_NOT_FOUND;
    }
    if (recon_transform_parse(transform, &parsed) != RECON_OK) {
        return RECON_INVALID_TRANSFORM;
    }
    return recon_wall_table_add_alias_unchecked(tab, alias, signal, transform);
}

recon_status recon_wall_get_table(recon_wall wall, int n, recon_wall_table* out) {
    wall_file* file = (wall_file*) wall;
    if (n < 0 || (size_t) n >= file->ndefinedtables) {
        return RECON_UNDEFINED;
    }
    *out = (recon_wall_table) &(file->tables[n]);
    return RECON_OK;
}

recon_status recon_wall_find_table(recon_wall wall, const char* name, recon_wall_table* out) {
    size_t i;
    wall_file* file = (wall_file*) wall;
    for (i = 0; i < file->ndefinedtables; i++) {
        if (strcmp(name, file->tables[i].name) == 0) {
            *out = (recon_wall_table) &(file->tables[i]);
            return RECON_OK;
        }
    }
    return RECON_NOT_FOUND;
}

recon_status recon_wall_find_table_for_signal(recon_wall wall, const char* signalname, recon_wall_table* out) {
    size_t i;
    wall_file* file = (wall_file*) wall;
    for (i = 0; i < file->ndefinedtables; i++) {
        if (recon_wall_table_variable_index(&(file->tables[i]), signalname) >= 0) {
            *out = (recon_wall_table) &(file->tables[i]);
            return RECON_OK;
        }
    }
    return RECON_NOT_FOUND;
}
