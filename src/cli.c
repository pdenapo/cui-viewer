#define _POSIX_C_SOURCE 200809L
#include "cli.h"

#include <ctype.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#ifdef _WIN32
#include <direct.h>
#define CLI_GETCWD _getcwd
#define CLI_SEP '\\'
#else
#include <unistd.h>
#define CLI_GETCWD getcwd
#define CLI_SEP '/'
#endif

static bool cli_is_sep(char c) {
    return c == '/' || c == '\\';
}

static bool cli_is_absolute(const char *p) {
    if (!p || !p[0]) return false;
    if (cli_is_sep(p[0])) return true;
#ifdef _WIN32
    if (isalpha((unsigned char)p[0]) && p[1] == ':') return true;
#else
    (void)p;
#endif
    return false;
}

static void cli_set_error(char *err, size_t err_cap, const char *fmt, ...) {
    if (!err || err_cap == 0) return;
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(err, err_cap, fmt, ap);
    va_end(ap);
}

static bool cli_append_segment(char *out, size_t cap, size_t *len,
                               const char *seg, size_t seg_len) {
    if (*len + 1 + seg_len + 1 > cap) return false;
    if (*len > 0 && !cli_is_sep(out[*len - 1])) out[(*len)++] = CLI_SEP;
    memcpy(out + *len, seg, seg_len);
    *len += seg_len;
    out[*len] = '\0';
    return true;
}

static void cli_pop_segment(char *out, size_t *len, size_t root_len) {
    if (*len <= root_len) return;
    while (*len > root_len && !cli_is_sep(out[*len - 1])) (*len)--;
    while (*len > root_len && cli_is_sep(out[*len - 1])) (*len)--;
    out[*len] = '\0';
}

bool cli_resolve_path(const char *input, const char *base_dir, char *out, size_t out_cap) {
    if (!input || !input[0] || !out || out_cap < 2) return false;

    char combined[CLI_PATH_MAX];
    if (cli_is_absolute(input)) {
        if (strlen(input) >= sizeof combined) return false;
        memcpy(combined, input, strlen(input) + 1);
    } else {
        const char *base = base_dir;
        char cwdbuf[CLI_PATH_MAX];
        if (!base || !base[0]) {
            if (!CLI_GETCWD(cwdbuf, sizeof cwdbuf)) return false;
            base = cwdbuf;
        }
        int n = snprintf(combined, sizeof combined, "%s%c%s", base, CLI_SEP, input);
        if (n < 0 || (size_t)n >= sizeof combined) return false;
    }

    size_t root_in = 0, root_len = 0;
    out[0] = '\0';
#if defined(_WIN32)
    if (cli_is_sep(combined[0]) && cli_is_sep(combined[1])) {
        /* UNC path: keep \\host\share as the root. */
        const char *p = combined + 2;
        while (cli_is_sep(*p)) p++;
        const char *host = p;
        while (*p && !cli_is_sep(*p)) p++;
        size_t hl = (size_t)(p - host);
        while (cli_is_sep(*p)) p++;
        const char *share = p;
        while (*p && !cli_is_sep(*p)) p++;
        size_t sl = (size_t)(p - share);
        if (hl == 0 || sl == 0) return false;
        int n = snprintf(out, out_cap, "//%.*s/%.*s", (int)hl, host, (int)sl, share);
        if (n < 0 || (size_t)n >= out_cap) return false;
        root_in = (size_t)(p - combined);
        root_len = strlen(out);
    } else
#endif
    if (cli_is_sep(combined[0])) {
        out[0] = CLI_SEP;
        out[1] = '\0';
        root_in = 1;
        root_len = 1;
    } else if (isalpha((unsigned char)combined[0]) && combined[1] == ':') {
        int n = snprintf(out, out_cap, "%c:%c", combined[0], CLI_SEP);
        if (n < 0 || (size_t)n >= out_cap) return false;
        root_in = 2;
        root_len = 3;
        if (cli_is_sep(combined[2])) root_in = 3;
    } else {
        return false;
    }

    size_t len = strlen(out);
    const char *p = combined + root_in;
    while (*p) {
        while (cli_is_sep(*p)) p++;
        const char *seg = p;
        while (*p && !cli_is_sep(*p)) p++;
        size_t seg_len = (size_t)(p - seg);
        if (seg_len == 0) break;
        if (seg_len == 1 && seg[0] == '.') continue;
        if (seg_len == 2 && seg[0] == '.' && seg[1] == '.') {
            cli_pop_segment(out, &len, root_len);
            continue;
        }
        if (!cli_append_segment(out, out_cap, &len, seg, seg_len)) return false;
    }
    if (len == 0) {
        out[0] = CLI_SEP;
        out[1] = '\0';
    }
    return true;
}

bool cli_parent_path(const char *path, char *out, size_t out_cap) {
    if (!path || !path[0] || !out || out_cap < 2) return false;
    size_t n = strlen(path);
    if (n >= out_cap) return false;
    while (n > 1 && cli_is_sep(path[n - 1])) n--;
    size_t k = n;
    while (k > 0 && !cli_is_sep(path[k - 1])) k--;
    if (k == 0) return false;
    bool is_drive_root = (k == 3 && path[1] == ':');
    size_t len = (k == 1 || is_drive_root) ? k : k - 1;
    if (len == n) return false;   /* already at the root */
    if (k == 1) {
        out[0] = CLI_SEP;
        out[1] = '\0';
    } else if (is_drive_root) {
        int written = snprintf(out, out_cap, "%c:%c", path[0], CLI_SEP);
        if (written < 0 || (size_t)written >= out_cap) return false;
    } else {
        if (len + 1 > out_cap) return false;
        memcpy(out, path, len);
        out[len] = '\0';
    }
    return true;
}

static bool cli_valid_lang(const char *code) {
    static const char *const codes[] = { "en", "de", "es", "fr", "it", "pt" };
    for (size_t i = 0; i < sizeof codes / sizeof codes[0]; i++) {
        if (strcmp(code, codes[i]) == 0) return true;
    }
    return false;
}

static bool cli_valid_thumb_loc(const char *loc) {
    return strcmp(loc, "per-directory") == 0 ||
           strcmp(loc, "global") == 0 ||
           strcmp(loc, "none") == 0;
}

int cli_parse_from(int argc, char **argv, const char *base_dir,
                   cli_options *opts, char *err, size_t err_cap) {
    if (!opts) return 1;
    memset(opts, 0, sizeof *opts);
    opts->startup_interval = 5.0;
    cli_set_error(err, err_cap, "");
    if (!argv) return 0;

    bool positional_only = false;
    for (int i = 1; i < argc; i++) {
        const char *arg = argv[i];
        if (!arg) continue;
        if (!positional_only && strcmp(arg, "--") == 0) {
            positional_only = true;
            continue;
        }
        bool is_option = !positional_only && arg[0] == '-' && arg[1] != '\0';
        const char *opt = arg;
        while (*opt == '-') opt++;

        if (!is_option) {
            char resolved[CLI_PATH_MAX];
            struct stat st;
            if (!cli_resolve_path(arg, base_dir, resolved, sizeof resolved) ||
                stat(resolved, &st) != 0) {
                cli_set_error(err, err_cap, "cannot access path: %s", arg);
                return 1;
            }
            if (S_ISDIR(st.st_mode)) {
                memcpy(opts->startup_dir, resolved, sizeof opts->startup_dir);
                opts->has_startup_dir = true;
            } else if (!opts->startup_image[0]) {
                memcpy(opts->startup_image, resolved, sizeof opts->startup_image);
            }
            continue;
        }

        if (strcmp(opt, "help") == 0 || strcmp(opt, "h") == 0) {
            opts->help = true;
            return 0;
        } else if (strcmp(opt, "version") == 0) {
            opts->version = true;
            return 0;
        } else if (strcmp(opt, "dir") == 0 || strcmp(opt, "directory") == 0) {
            if (i + 1 >= argc) { cli_set_error(err, err_cap, "missing argument for %s", arg); return 1; }
            const char *val = argv[++i];
            char resolved[CLI_PATH_MAX];
            struct stat st;
            if (!cli_resolve_path(val, base_dir, resolved, sizeof resolved) ||
                stat(resolved, &st) != 0 || !S_ISDIR(st.st_mode)) {
                cli_set_error(err, err_cap, "invalid directory: %s", val);
                return 1;
            }
            memcpy(opts->startup_dir, resolved, sizeof opts->startup_dir);
            opts->has_startup_dir = true;
        } else if (strcmp(opt, "slideshow") == 0 || strcmp(opt, "slide-show") == 0) {
            opts->start_slideshow = true;
        } else if (strcmp(opt, "interval") == 0 || strcmp(opt, "delay") == 0) {
            if (i + 1 >= argc) { cli_set_error(err, err_cap, "missing argument for %s", arg); return 1; }
            const char *val = argv[++i];
            char *end = NULL;
            double v = strtod(val, &end);
            if (end == val || *end != '\0' || !isfinite(v) || v <= 0.0) {
                cli_set_error(err, err_cap, "invalid interval: %s", val);
                return 1;
            }
            opts->startup_interval = v < 0.5 ? 0.5 : v;
            opts->has_interval = true;
        } else if (strcmp(opt, "shuffle") == 0 || strcmp(opt, "random") == 0) {
            opts->startup_shuffle = true;
            opts->has_shuffle = true;
        } else if (strcmp(opt, "order") == 0) {
            if (i + 1 >= argc) { cli_set_error(err, err_cap, "missing argument for %s", arg); return 1; }
            const char *val = argv[++i];
            if (strcmp(val, "random") == 0) opts->startup_shuffle = true;
            else if (strcmp(val, "directory") != 0) {
                cli_set_error(err, err_cap, "invalid order: %s", val);
                return 1;
            }
            opts->has_shuffle = true;
        } else if (strcmp(opt, "recursive") == 0 || strcmp(opt, "R") == 0) {
            opts->startup_recursive = true;
        } else if (strcmp(opt, "theme") == 0) {
            if (i + 1 >= argc) { cli_set_error(err, err_cap, "missing argument for %s", arg); return 1; }
            snprintf(opts->startup_theme, sizeof opts->startup_theme, "%s", argv[++i]);
            if (strcmp(opts->startup_theme, "light") != 0 && strcmp(opts->startup_theme, "dark") != 0) {
                cli_set_error(err, err_cap, "invalid theme: %s", opts->startup_theme);
                return 1;
            }
        } else if (strcmp(opt, "lang") == 0 || strcmp(opt, "language") == 0) {
            if (i + 1 >= argc) { cli_set_error(err, err_cap, "missing argument for %s", arg); return 1; }
            snprintf(opts->startup_lang, sizeof opts->startup_lang, "%s", argv[++i]);
            if (!cli_valid_lang(opts->startup_lang)) {
                cli_set_error(err, err_cap, "invalid language: %s", opts->startup_lang);
                return 1;
            }
        } else if (strcmp(opt, "fullscreen") == 0) {
            opts->startup_fullscreen = true;
        } else if (strcmp(opt, "maximized") == 0) {
            opts->startup_maximized = true;
        } else if (strcmp(opt, "windowed") == 0 || strcmp(opt, "no-maximized") == 0) {
            opts->startup_windowed = true;
        } else if (strcmp(opt, "thumbnail-location") == 0) {
            if (i + 1 >= argc) { cli_set_error(err, err_cap, "missing argument for %s", arg); return 1; }
            snprintf(opts->startup_thumb_loc, sizeof opts->startup_thumb_loc, "%s", argv[++i]);
            if (!cli_valid_thumb_loc(opts->startup_thumb_loc)) {
                cli_set_error(err, err_cap, "invalid thumbnail location: %s", opts->startup_thumb_loc);
                return 1;
            }
        } else if (strcmp(opt, "no-thumbnails") == 0) {
            opts->startup_no_thumbs = true;
        } else {
            cli_set_error(err, err_cap, "unknown option: %s", arg);
            return 1;
        }
    }
    return 0;
}

int cli_parse(int argc, char **argv, cli_options *opts, char *err, size_t err_cap) {
    return cli_parse_from(argc, argv, NULL, opts, err, err_cap);
}
