/*
 * Names of 32-255 bytes are msgpack str 8 (0xd9), which msgpack-c 0.5.6 could neither write nor
 * read. Writes a wall whose table and signal names need str 8, checks the file holds str 8 and
 * reads the values back.
 *
 * Copyright (c) 2026 CAE Tech Limited
 * SPDX-License-Identifier: MIT
 */
#include "test.h"

int main(void) {
    const char* table_name = "a table name long enough to need msgpack str 8";
    const char* signal_name = "a.signal.name.that.is.longer.than.thirty.one.bytes";
    recon_wall* wall;
    recon_wall_table* table;
    double values[3];
    size_t nrows = 0, n, i;
    int found = 0;
    FILE* fp;
    unsigned char bytes[512];

    CHECK_OK(recon_wall_create("str8.wll", &wall));
    CHECK_OK(recon_wall_add_table(wall, table_name, &table));
    CHECK_OK(recon_wall_table_add_signal(table, signal_name));
    for (i = 0; i < 3; i++) {
        CHECK_OK(recon_wall_table_begin_row(table));
        CHECK_OK(recon_wall_table_write_double(table, 0.5 * (double) i));
        CHECK_OK(recon_wall_table_end_row(table));
    }
    CHECK_OK(recon_wall_close(wall));

    /* The header must hold 0xd9 followed by the signal name's length */
    fp = fopen("str8.wll", "rb");
    if (fp == NULL) {
        CHECK(0, "reopen");
        return report();
    }
    n = fread(bytes, 1, sizeof bytes, fp);
    fclose(fp);
    for (i = 0; i + 1 < n; i++) {
        if (bytes[i] == 0xd9 && bytes[i + 1] == strlen(signal_name)) {
            found = 1;
        }
    }
    CHECK(found, "no str 8 for the signal name in the file");

    CHECK_OK(recon_wall_open("str8.wll", &wall));
    CHECK_OK(recon_wall_find_table(wall, table_name, &table));
    CHECK(recon_wall_table_n_rows(table, &nrows) == RECON_OK && nrows == 3, "rows: %zu", nrows);
    CHECK_OK(recon_wall_table_read_double(table, signal_name, values, 3, &n));
    for (i = 0; i < 3; i++) {
        CHECK(values[i] == 0.5 * (double) i, "row %zu is %f", i, values[i]);
    }
    CHECK_OK(recon_wall_close(wall));
    return report();
}
