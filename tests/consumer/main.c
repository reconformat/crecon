/* Builds against the installed crecon and writes a small wall file. */
#include <crecon.h>
#include <stdio.h>

int main(void) {
    recon_wall wall;
    recon_wall_table table;
    if (recon_wall_create("consumer.wll", 1, 0, &wall) != RECON_OK) return 1;
    if (recon_wall_add_table(wall, "t", 1, 0, &table) != RECON_OK) return 1;
    if (recon_wall_table_add_signal(table, "x") != RECON_OK) return 1;
    if (recon_wall_finalize(wall) != RECON_OK) return 1;
    if (recon_wall_table_start_row(table) != RECON_OK) return 1;
    if (recon_wall_table_row_add_double(table, 1.5) != RECON_OK) return 1;
    if (recon_wall_table_end_row(table) != RECON_OK) return 1;
    if (recon_wall_close(wall) != RECON_OK) return 1;
    puts("ok");
    return 0;
}
