#ifndef CUIVIEWER_CLI_H
#define CUIVIEWER_CLI_H

#include <stdbool.h>
#include <stddef.h>

#define CLI_PATH_MAX 4096

typedef struct {
    bool help;
    bool version;
    bool start_slideshow;
    bool startup_shuffle;
    bool has_shuffle;
    bool startup_recursive;
    bool startup_fullscreen;
    bool startup_maximized;
    bool startup_windowed;
    bool startup_no_thumbs;
    bool has_interval;
    bool has_startup_dir;      /* a directory was given with --dir or as a PATH */
    double startup_interval;
    char startup_dir[CLI_PATH_MAX];   /* resolved absolute path, empty if none */
    char startup_image[CLI_PATH_MAX]; /* resolved absolute path, empty if none */
    char startup_theme[16];
    char startup_lang[16];
    char startup_thumb_loc[16];
} cli_options;

/* Resolve input to a normalized absolute path. Relative inputs are resolved
 * against base_dir, or the current working directory when base_dir is NULL.
 * Returns false on invalid input or insufficient output capacity. */
bool cli_resolve_path(const char *input, const char *base_dir, char *out, size_t out_cap);

/* Copy the parent directory of path into out. Returns false when path has no
 * parent (root) or is invalid. */
bool cli_parent_path(const char *path, char *out, size_t out_cap);

/* Parse command-line arguments into opts. When base_dir is non-NULL it is used
 * as the working directory for relative paths (mainly for testing).
 * On error writes a message to err and returns non-zero. */
int cli_parse_from(int argc, char **argv, const char *base_dir,
                   cli_options *opts, char *err, size_t err_cap);

/* Equivalent to cli_parse_from with base_dir = NULL (current directory). */
int cli_parse(int argc, char **argv, cli_options *opts, char *err, size_t err_cap);

#endif
