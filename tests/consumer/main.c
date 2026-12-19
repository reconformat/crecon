/*
 * Builds against the installed crecon, writes a small wall file and reads it back.
 *
 * Copyright (c) 2026 CAE Tech Limited
 * SPDX-License-Identifier: MIT
 */
#include <crecon.h>
#include <stdio.h>

int main(void) {
    recon_wall* wall;
    recon_wall_table* table;
    double x = 1.5, back = 0.0;
    size_t n = 0;
    if (recon_wall_create("consumer.wll", &wall) != RECON_OK) return 1;
    if (recon_wall_add_table(wall, "t", &table) != RECON_OK) return 1;
    if (recon_wall_table_add_signal(table, "x") != RECON_OK) return 1;
    if (recon_wall_table_write_row_double(table, &x, 1) != RECON_OK) return 1;
    if (recon_wall_close(wall) != RECON_OK) return 1;
    if (recon_wall_open("consumer.wll", &wall) != RECON_OK) return 1;
    if (recon_wall_find_table(wall, "t", &table) != RECON_OK) return 1;
    if (recon_wall_table_read_double(table, "x", &back, 1, &n) != RECON_OK || n != 1 || back != 1.5) return 1;
    if (recon_wall_close(wall) != RECON_OK) return 1;
    printf("ok (crecon %s)\n", recon_version_string());
    return 0;
}
