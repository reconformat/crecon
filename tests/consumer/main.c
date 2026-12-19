/*
 * Builds against the installed crecon, writes a small wall file and reads it back, then converts
 * it to a gzip meld (so zlib must be linked) and reads that.
 *
 * Copyright (c) 2026 CAE Tech Limited
 * SPDX-License-Identifier: MIT
 */
#include <crecon.h>
#include <stdio.h>

int main(void) {
    recon_wall* wall;
    recon_wall_table* table;
    recon_meld* meld;
    recon_meld_table* mtable;
    recon_meld_write_options options;
    recon_codec codec = RECON_CODEC_NONE;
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
    recon_meld_write_options_init(&options);
    if (recon_wall2meld_ex("consumer.wll", "consumer.mld", &options, NULL) != RECON_OK) return 1;
    back = 0.0;
    if (recon_meld_open("consumer.mld", &meld) != RECON_OK) return 1;
    if (recon_meld_codec(meld, &codec) != RECON_OK || codec != RECON_CODEC_GZIP) return 1;
    if (recon_meld_find_table(meld, "t", &mtable) != RECON_OK) return 1;
    if (recon_meld_table_read_double(mtable, "x", &back, 1, &n) != RECON_OK || n != 1 || back != 1.5) return 1;
    if (recon_meld_close(meld) != RECON_OK) return 1;
    printf("ok (crecon %s)\n", recon_version_string());
    return 0;
}
