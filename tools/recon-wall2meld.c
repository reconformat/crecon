/*
 * recon-wall2meld [-z] [-s] WALL MELD: converts a wall file to a meld file.
 *
 *   -z  compress every block with bzip2
 *   -s  store doubles as float 32
 *
 * Exit status 0 on success, 1 if the conversion fails, 2 for usage. Aliases a meld cannot hold
 * (an invalid transform) are left out with a warning.
 *
 * Copyright (c) 2026 CAE Tech Limited
 * SPDX-License-Identifier: MIT
 */
#include <crecon.h>
#include <stdio.h>
#include <string.h>

static int usage(void) {
    fprintf(stderr, "usage: recon-wall2meld [-z] [-s] WALL MELD\n\n"
            "Converts a recon wall file to a meld file.\n"
            "  -z  compress every block with bzip2\n"
            "  -s  store doubles as float 32\n");
    return 2;
}

int main(int argc, char** argv) {
    recon_meld_options options = {false, false};
    const char* paths[2];
    size_t npaths = 0, skipped = 0;
    recon_status status;
    int i;
    for (i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-z") == 0) {
            options.compress = true;
        } else if (strcmp(argv[i], "-s") == 0) {
            options.single = true;
        } else if (argv[i][0] == '-' || npaths == 2) {
            return usage();
        } else {
            paths[npaths++] = argv[i];
        }
    }
    if (npaths != 2) {
        return usage();
    }
    status = recon_wall2meld(paths[0], paths[1], &options, &skipped);
    if (skipped > 0) {
        fprintf(stderr, "recon-wall2meld: %s: warning: %zu alias(es) with an invalid transform left out\n", paths[0], skipped);
    }
    if (status != RECON_OK) {
        fprintf(stderr, "recon-wall2meld: %s: %s\n", paths[0], recon_status_string(status));
        return 1;
    }
    return 0;
}
