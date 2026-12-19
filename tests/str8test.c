/*
 * Names of 32-255 bytes are msgpack str 8 (0xd9), which msgpack-c 0.5.6 could neither write nor
 * read. Writes a wall whose table and signal names need str 8, checks the file holds str 8 and
 * reads the values back.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "crecon.h"

#define FAIL(...) do { printf("FAILED: " __VA_ARGS__); printf("\n"); return EXIT_FAILURE; } while (0)

int main(void) {
    const char* table_name = "a table name long enough to need msgpack str 8";
    const char* signal_name = "a.signal.name.that.is.longer.than.thirty.one.bytes";
    recon_wall wall;
    recon_wall_table table;
    double values[3];
    int nrows = 0, i, found = 0;
    FILE* fp;
    unsigned char bytes[512];
    size_t n;

    if (recon_wall_create("str8.wll", 1, 0, &wall) != RECON_OK) FAIL("create");
    if (recon_wall_add_table(wall, table_name, 1, 0, &table) != RECON_OK) FAIL("add table");
    if (recon_wall_table_add_signal(table, signal_name) != RECON_OK) FAIL("add signal");
    if (recon_wall_finalize(wall) != RECON_OK) FAIL("finalize");
    for (i = 0; i < 3; i++) {
        if (recon_wall_table_start_row(table) != RECON_OK) FAIL("start row");
        if (recon_wall_table_row_add_double(table, 0.5 * i) != RECON_OK) FAIL("add double");
        if (recon_wall_table_end_row(table) != RECON_OK) FAIL("end row");
    }
    if (recon_wall_close(wall) != RECON_OK) FAIL("close");

    /* The header must hold 0xd9 followed by the signal name's length */
    fp = fopen("str8.wll", "rb");
    if (fp == NULL) FAIL("reopen");
    n = fread(bytes, 1, sizeof bytes, fp);
    fclose(fp);
    for (i = 0; i + 1 < (int) n; i++) {
        if (bytes[i] == 0xd9 && bytes[i + 1] == strlen(signal_name)) found = 1;
    }
    if (!found) FAIL("no str 8 for the signal name in the file");

    if (recon_wall_open("str8.wll", &wall) != RECON_OK) FAIL("open");
    if (recon_wall_find_table(wall, table_name, &table) != RECON_OK) FAIL("find table");
    if (recon_wall_table_count_rows(table, &nrows) != RECON_OK || nrows != 3) FAIL("rows: %d", nrows);
    if (recon_wall_table_get_signal_double(table, (char*) signal_name, values) != RECON_OK) FAIL("read signal");
    for (i = 0; i < 3; i++) {
        if (values[i] != 0.5 * i) FAIL("row %d is %f", i, values[i]);
    }
    if (recon_wall_close(wall) != RECON_OK) FAIL("close after reading");
    puts("ok");
    return EXIT_SUCCESS;
}
