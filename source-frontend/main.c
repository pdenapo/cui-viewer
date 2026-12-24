#include <cui/cui.h>
#include <cui/cui_app.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdbool.h>
#ifdef _WIN32
#ifndef strcasecmp
#define strcasecmp _stricmp
#endif
#else
#include <strings.h>
#endif
#include <sys/stat.h>
#include <unistd.h>
#include <time.h>
#include <ctype.h>
#ifndef _WIN32
#include <dirent.h>
#endif

#include "settings.h"
#include "thumbnails.h"
#include "pdf_viewer.h"
#include "i18n.h"
#include "cli.h"

#ifdef HAVE_MUPDF
#include <mupdf/fitz.h>
#endif

enum { VIEW_BROWSER = 0, VIEW_VIEWER };

typedef struct { const char *code; const char *name; } lang_info;
static const lang_info LANGS[] = {
    { "en", "English" }, { "de", "Deutsch" }, { "es", "Español" },
    { "fr", "Français" }, { "it", "Italiano" }, { "pt", "Português" }
};
/* LANG_COUNT defined in i18n.h */

/* i18n provided by i18n.h / i18n.c */

enum { HELP_BROWSER = 0, HELP_VIEWER, HELP_SLIDESHOW, HELP_GLOBAL, HELP_COUNT };

typedef struct { const char *keys; int label; } shortcut_row;
typedef struct { int title; const shortcut_row *rows; int count; } shortcut_section;

static const shortcut_row browser_keys[] = {
    { "Up Down", T_KB_MOVE },
    { "Page Up Page Down", T_KB_PAGE },
    { "Home End", T_KB_ENDS },
    { "Enter", T_KB_OPEN },
    { "Backspace Esc", T_KB_PARENT },
    { "Ctrl Page Up", T_KB_PARENT },
    { "Alt Left Alt Right", T_KB_HISTORY },
    { "F5", T_KB_RELOAD },
    { "u", T_KB_THUMBS },
};
static const shortcut_row viewer_keys[] = {
    { "Esc Backspace", T_KB_RETURN },
    { "+ =", T_KB_ZOOM_IN },
    { "-", T_KB_ZOOM_OUT },
    { "0", T_KB_FIT },
    { "1", T_KB_100 },
    { "Arrow keys", T_KB_PAN },
    { "Left Right", T_KB_PREV_NEXT },
    { "Wheel Drag", T_KB_MOUSE },
};
static const shortcut_row slideshow_keys[] = {
    { "Space", T_KB_PAUSE },
    { "Right N", T_KB_NEXT },
    { "Left P", T_KB_PREV },
    { "Esc", T_KB_EXIT_SLIDESHOW },
};
static const shortcut_row global_keys[] = {
    { "F1", T_KB_HELP },
    { "Ctrl T", T_KB_THEME },
};
#define ROWS(a) (a), (int)(sizeof(a) / sizeof((a)[0]))
static const shortcut_section help_sections[HELP_COUNT] = {
    { T_BROWSER, ROWS(browser_keys) },
    { T_VIEWER, ROWS(viewer_keys) },
    { T_SLIDESHOW, ROWS(slideshow_keys) },
    { T_GLOBAL, ROWS(global_keys) },
};

typedef struct {
    char path[4096];
    cui_texture texture;
    int image_w;
    int image_h;
    cui_image_view view;
    bool checkerboard;
    pdf_viewer *pdf;
} viewer_state;

typedef struct {
    char current_dir[4096];
    char selected_path[4096];
} browser_state;

typedef struct {
    char **paths;
    int count;
    int capacity;
    int index;
    bool active;
    bool paused;
    bool shuffle;
    bool recursive;
    bool wrap;
    double interval;
    double last_time;
} slideshow_state;

typedef struct {
    int view;
    int lang;
    bool dark;

    browser_state browser;
    viewer_state viewer;
    slideshow_state slideshow;

    bool window_maximized;

    bool palette;
    bool first_frame;
    bool show_help;
    int help_tab;
    bool show_settings;
    bool show_delete_confirm;
    char delete_path[4096];
    bool show_rename;
    char rename_path[4096];
    char rename_new[256];
    bool show_move;
    char move_path[4096];
    char move_dest[4096];
    cui_texture browser_preview;
    char browser_preview_path[4096];
    int browser_preview_w;
    int browser_preview_h;
    char file_search[256];
    int file_sort;
    bool file_sort_desc;
    char thumbnails_location[16];
    bool preview_enabled;

    int custom_command_count;
    custom_command custom_commands[MAX_CUSTOM_COMMANDS];

    char saved_last_directory[4096]; /* persisted directory before any CLI override */
    bool cli_dir_override;           /* CLI directory not yet overridden by UI navigation */
    char settings_path[4096];
} app_state;

static app_state S;

static void save_settings(void) {
    app_settings st;
    settings_defaults(&st);
    st.lang = S.lang;
    st.dark = S.dark;
    /* A directory given on the command line is session-only: keep the
     * persisted last_directory until the user navigates in the UI. */
    if (S.cli_dir_override && S.saved_last_directory[0]) {
        snprintf(st.last_directory, sizeof st.last_directory, "%s", S.saved_last_directory);
    } else {
        snprintf(st.last_directory, sizeof st.last_directory, "%s", S.browser.current_dir);
    }
    st.viewer_checkerboard = S.viewer.checkerboard;
    st.window_maximized = S.window_maximized;
    st.viewer_max_zoom = 16.0f;
    st.slideshow_interval_seconds = S.slideshow.interval;
    st.slideshow_shuffle = S.slideshow.shuffle;
    st.slideshow_recursive = S.slideshow.recursive;
    st.slideshow_wrap = S.slideshow.wrap;
    st.thumbnails_size = 128;
    snprintf(st.thumbnails_location, sizeof st.thumbnails_location, "%s", S.thumbnails_location[0] ? S.thumbnails_location : "per-directory");
    st.preview_enabled = S.preview_enabled;
    st.custom_command_count = S.custom_command_count;
    for (int i = 0; i < S.custom_command_count && i < MAX_CUSTOM_COMMANDS; i++) {
        st.custom_commands[i] = S.custom_commands[i];
    }
    settings_save(&st, S.settings_path);
}

static void load_settings_into_state(void) {
    app_settings st;
    settings_load(&st, S.settings_path);
    S.lang = st.lang;
    if (S.lang < 0 || S.lang >= LANG_COUNT) S.lang = LANG_EN;
    i18n_set_language(S.lang);
    S.dark = st.dark;
    if (st.last_directory[0]) {
        snprintf(S.browser.current_dir, sizeof S.browser.current_dir, "%s", st.last_directory);
    }
    snprintf(S.saved_last_directory, sizeof S.saved_last_directory, "%s", S.browser.current_dir);
    S.cli_dir_override = false;
    S.viewer.checkerboard = st.viewer_checkerboard;
    S.window_maximized = st.window_maximized;
    S.slideshow.interval = st.slideshow_interval_seconds;
    S.slideshow.shuffle = st.slideshow_shuffle;
    S.slideshow.recursive = st.slideshow_recursive;
    S.slideshow.wrap = st.slideshow_wrap;
    snprintf(S.thumbnails_location, sizeof S.thumbnails_location, "%s", st.thumbnails_location[0] ? st.thumbnails_location : "per-directory");
    S.preview_enabled = st.preview_enabled;
    S.custom_command_count = st.custom_command_count;
    for (int i = 0; i < st.custom_command_count && i < MAX_CUSTOM_COMMANDS; i++) {
        S.custom_commands[i] = st.custom_commands[i];
    }
}

static int current_help_tab(void) {
    if (S.slideshow.active) return HELP_SLIDESHOW;
    return S.view == VIEW_BROWSER ? HELP_BROWSER : HELP_VIEWER;
}

static void toggle_theme(cui_ctx *ui) {
    S.dark = !S.dark;
    cui_set_theme(ui, S.dark ? CUI_THEME_DARK : CUI_THEME_LIGHT);
    save_settings();
}

/* Go to the parent directory of the browser (same action as the Up button in
 * the file browser toolbar). */
static void browser_go_up(cui_ctx *ui) {
    char parent[4096];
    if (!cli_parent_path(S.browser.current_dir, parent, sizeof parent)) return;
    if (strcmp(parent, S.browser.current_dir) == 0) return;
    snprintf(S.browser.current_dir, sizeof S.browser.current_dir, "%s", parent);
    S.cli_dir_override = false;
    S.browser.selected_path[0] = '\0';
    if (S.browser_preview) {
        cui_image_destroy(ui, S.browser_preview);
        S.browser_preview = 0;
    }
    S.browser_preview_path[0] = '\0';
    save_settings();
}

static bool is_image_path(const char *path) {
    if (!path) return false;
    const char *dot = strrchr(path, '.');
    if (!dot) return false;
    if (strcasecmp(dot, ".png") == 0) return true;
    if (strcasecmp(dot, ".jpg") == 0) return true;
    if (strcasecmp(dot, ".jpeg") == 0) return true;
#ifdef HAVE_MUPDF
    if (strcasecmp(dot, ".pdf") == 0) return true;
#endif
    return false;
}

static void viewer_collect_siblings(const char *path);

static void run_custom_command(cui_ctx *ui, const custom_command *cc, const char *path) {
    if (!cc || !path || !path[0]) return;
    char expanded[4096];
    size_t ei = 0;
    const char *p = cc->command;
    while (*p && ei + 1 < sizeof expanded) {
        if (p[0] == '%' && p[1] == 's') {
            size_t pl = strlen(path);
            if (ei + pl < sizeof expanded) {
                memcpy(expanded + ei, path, pl);
                ei += pl;
            }
            p += 2;
        } else {
            expanded[ei++] = *p++;
        }
    }
    expanded[ei] = '\0';

    const char *shell = cc->shell[0] ? cc->shell : "/bin/sh";
    char full[8192];
    if (cc->terminal) {
        const char *term = getenv("TERMINAL");
        if (!term || !term[0]) term = "x-terminal-emulator";
        snprintf(full, sizeof full, "%s -e %s -c '%s' >/dev/null 2>&1 &", term, shell, expanded);
    } else {
        snprintf(full, sizeof full, "%s -c '%s' >/dev/null 2>&1 &", shell, expanded);
    }
    int rc = system(full);
    if (rc == 0) cui_toast(ui, "Command launched", .tone = CUI_TONE_SUCCESS);
    else cui_toast(ui, "Command failed", .tone = CUI_TONE_DANGER);
}

static void open_image(cui_ctx *ui, const char *path) {
    if (!path || !path[0]) return;
    const char *dot = strrchr(path, '.');
    if (dot && strcasecmp(dot, ".pdf") == 0) {
        if (S.viewer.pdf && pdf_viewer_is_open(S.viewer.pdf)) {
            pdf_viewer_close(S.viewer.pdf, ui);
        }
        if (S.viewer.texture) {
            /* texture may be from a previous non-pdf image */
            cui_image_destroy(ui, S.viewer.texture);
            S.viewer.texture = 0;
        }
        if (!S.viewer.pdf) S.viewer.pdf = pdf_viewer_create();
        if (!pdf_viewer_open(S.viewer.pdf, ui, path)) {
            cui_toast(ui, msg(T_FAILED), .tone = CUI_TONE_DANGER);
            return;
        }
        S.viewer.texture = (cui_texture)pdf_viewer_texture(S.viewer.pdf);
        S.viewer.image_w = pdf_viewer_width(S.viewer.pdf);
        S.viewer.image_h = pdf_viewer_height(S.viewer.pdf);
        snprintf(S.viewer.path, sizeof S.viewer.path, "%s", path);
        S.viewer.view = *(cui_image_view *)pdf_viewer_view(S.viewer.pdf);
        S.view = VIEW_VIEWER;
        if (!S.slideshow.active) viewer_collect_siblings(path);
        return;
    }
    if (S.viewer.pdf && pdf_viewer_is_open(S.viewer.pdf)) {
        pdf_viewer_close(S.viewer.pdf, ui);
    }
    if (S.viewer.texture) {
        cui_image_destroy(ui, S.viewer.texture);
        S.viewer.texture = 0;
    }
    int w = 0, h = 0;
    cui_texture t = cui_image_load(ui, path, &w, &h);
    if (!t) {
        cui_toast(ui, msg(T_FAILED), .tone = CUI_TONE_DANGER);
        return;
    }
    S.viewer.texture = t;
    S.viewer.image_w = w;
    S.viewer.image_h = h;
    snprintf(S.viewer.path, sizeof S.viewer.path, "%s", path);
    S.viewer.view.zoom = 0.0f;
    S.viewer.view.cx = (float)w * 0.5f;
    S.viewer.view.cy = (float)h * 0.5f;
    S.view = VIEW_VIEWER;
    if (!S.slideshow.active) viewer_collect_siblings(path);
}

static void slideshow_free(void);
static void close_image(cui_ctx *ui) {
    if (S.viewer.pdf && pdf_viewer_is_open(S.viewer.pdf)) {
        pdf_viewer_close(S.viewer.pdf, ui);
    }
    if (S.viewer.texture) {
        cui_image_destroy(ui, S.viewer.texture);
        S.viewer.texture = 0;
    }
    if (!S.slideshow.active) slideshow_free();
    S.view = VIEW_BROWSER;
}

static double now_seconds(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec / 1e9;
}

static void slideshow_free(void) {
    for (int i = 0; i < S.slideshow.count; i++) free(S.slideshow.paths[i]);
    free(S.slideshow.paths);
    S.slideshow.paths = NULL;
    S.slideshow.count = 0;
    S.slideshow.capacity = 0;
    S.slideshow.index = 0;
    S.slideshow.active = false;
}

static void slideshow_add(const char *path) {
    if (S.slideshow.count == S.slideshow.capacity) {
        int nc = S.slideshow.capacity ? S.slideshow.capacity * 2 : 64;
        char **np = (char **)realloc(S.slideshow.paths, (size_t)nc * sizeof(char *));
        if (!np) return;
        S.slideshow.paths = np;
        S.slideshow.capacity = nc;
    }
    S.slideshow.paths[S.slideshow.count++] = strdup(path);
}

static int cmp_str(const void *a, const void *b) {
    const char * const *pa = a;
    const char * const *pb = b;
    return strcmp(*pa, *pb);
}

static void collect_images(const char *dir, bool recursive) {
    if (!dir || !dir[0]) return;
#ifndef _WIN32
    struct dirent **ents = NULL;
    int n = scandir(dir, &ents, NULL, alphasort);
    if (n < 0) return;
    for (int i = 0; i < n; i++) {
        if (!ents[i]) continue;
        if (strcmp(ents[i]->d_name, ".") == 0 || strcmp(ents[i]->d_name, "..") == 0) {
            free(ents[i]);
            continue;
        }
        char full[8192];
        snprintf(full, sizeof full, "%s/%s", dir, ents[i]->d_name);
        struct stat st;
        if (stat(full, &st) == 0) {
            if (S_ISDIR(st.st_mode)) {
                if (recursive) collect_images(full, recursive);
            } else if (is_image_path(full)) {
                slideshow_add(full);
            }
        }
        free(ents[i]);
    }
    free(ents);
#else
    /* Windows: non-recursive fallback only. */
    (void)recursive;
#endif
}

static void viewer_collect_siblings(const char *path) {
    if (S.slideshow.active) return;
    char path_copy[4096];
    snprintf(path_copy, sizeof path_copy, "%s", path ? path : "");
    char dir[4096];
    snprintf(dir, sizeof dir, "%s", path_copy);
    char *slash = strrchr(dir, '/');
    if (slash) *slash = '\0';
    else snprintf(dir, sizeof dir, ".");
    slideshow_free();
    collect_images(dir, false);
    if (S.slideshow.count > 0) {
        qsort(S.slideshow.paths, (size_t)S.slideshow.count, sizeof(char *), cmp_str);
        int idx = -1;
        for (int i = 0; i < S.slideshow.count; i++) {
            if (strcmp(S.slideshow.paths[i], path_copy) == 0) { idx = i; break; }
        }
        if (idx < 0) {
            /* ensure current image is in list */
            slideshow_add(path_copy);
            /* re-sort not needed; append */
            idx = S.slideshow.count - 1;
        }
        S.slideshow.index = idx;
    } else {
        slideshow_add(path_copy);
        S.slideshow.index = 0;
    }
    S.slideshow.active = false;
    S.slideshow.wrap = true;
    S.slideshow.interval = S.slideshow.interval > 0 ? S.slideshow.interval : 5.0;
}



static int cmp_file_entry(const void *a, const void *b) {
    const cui_file_entry *ea = a;
    const cui_file_entry *eb = b;
    if (ea->dir != eb->dir) return eb->dir - ea->dir; /* dirs first */
    int res = 0;
    if (S.file_sort == 1) {
        if (ea->modified < eb->modified) res = -1;
        else if (ea->modified > eb->modified) res = 1;
    } else {
        res = strcasecmp(ea->name, eb->name);
    }
    if (S.file_sort_desc) res = -res;
    return res;
}

static int cui_filtered_list(void *user, const char *path, cui_file_entry *out, int cap, char *names, size_t names_cap, bool hidden) {
    (void)user;
    int n = cui_fs_list(NULL, path, out, cap, names, names_cap, hidden);
    if (n < 0) return n;
    int m = 0;
    for (int i = 0; i < n; i++) {
        if (S.file_search[0]) {
            const char *hay = out[i].name;
            const char *needle = S.file_search;
            bool found = false;
            for (const char *p = hay; *p && !found; p++) {
                const char *a = p, *b = needle;
                while (*a && *b && tolower((unsigned char)*a) == tolower((unsigned char)*b)) { a++; b++; }
                if (*b == '\0') found = true;
            }
            if (!found) continue;
        }
        out[m++] = out[i];
    }
    if (m > 1) qsort(out, (size_t)m, sizeof(cui_file_entry), cmp_file_entry);
    return m;
}

static void slideshow_shuffle_list(void) {
    if (S.slideshow.count <= 1) return;
    for (int i = S.slideshow.count - 1; i > 0; i--) {
        int j = rand() % (i + 1);
        char *tmp = S.slideshow.paths[i];
        S.slideshow.paths[i] = S.slideshow.paths[j];
        S.slideshow.paths[j] = tmp;
    }
}

static void slideshow_start(cui_ctx *ui) {
    slideshow_free();
    if (S.slideshow.interval < 0.5) S.slideshow.interval = 5.0;
    S.slideshow.wrap = true;
    S.slideshow.paused = false;

    collect_images(S.browser.current_dir, S.slideshow.recursive);
    if (S.slideshow.count == 0) {
        cui_toast(ui, "No images found", .tone = CUI_TONE_WARNING);
        return;
    }
    qsort(S.slideshow.paths, (size_t)S.slideshow.count, sizeof(char *), cmp_str);
    if (S.slideshow.shuffle) slideshow_shuffle_list();

    S.slideshow.index = 0;
    S.slideshow.active = true;
    S.slideshow.last_time = now_seconds();
    open_image(ui, S.slideshow.paths[0]);
}

static void slideshow_advance(cui_ctx *ui, int delta) {
    if (S.slideshow.count == 0) return;
    int ni = S.slideshow.index + delta;
    if (S.slideshow.wrap) {
        ni %= S.slideshow.count;
        if (ni < 0) ni += S.slideshow.count;
    } else {
        if (ni < 0) ni = 0;
        if (ni >= S.slideshow.count) ni = S.slideshow.count - 1;
    }
    if (ni == S.slideshow.index && delta != 0 && !S.slideshow.wrap) return;
    S.slideshow.index = ni;
    open_image(ui, S.slideshow.paths[ni]);
    S.slideshow.last_time = now_seconds();
}

static int cmp_file_entry(const void *a, const void *b);
static int cui_filtered_list(void *user, const char *path, cui_file_entry *out, int cap, char *names, size_t names_cap, bool hidden);

static void frame(cui_ctx *ui, void *user) {
    (void)user;
    if (S.viewer.pdf && pdf_viewer_is_open(S.viewer.pdf)) {
        S.viewer.texture = (cui_texture)pdf_viewer_texture(S.viewer.pdf);
        S.viewer.image_w = pdf_viewer_width(S.viewer.pdf);
        S.viewer.image_h = pdf_viewer_height(S.viewer.pdf);
        S.viewer.view = *(cui_image_view *)pdf_viewer_view(S.viewer.pdf);
    }
    if (S.first_frame) {
        S.first_frame = false;
        cui_set_theme(ui, S.dark ? CUI_THEME_DARK : CUI_THEME_LIGHT);
        /* Test hook: record the applied window state so headless tests can
           verify the default-maximized / configurability wiring. */
        const char *marker_vars[] = {
            "CUI_CUIVIEWER_TEST_MARKER", "CUIVIEWER_TEST_MARKER",
            "CUI_VIEWER_TEST_MARKER", "CUI_TEST_MARKER", NULL
        };
        for (int mi = 0; marker_vars[mi]; mi++) {
            const char *marker = getenv(marker_vars[mi]);
            if (marker && marker[0]) {
                FILE *f = fopen(marker, "w");
                if (f) {
                    fprintf(f, "maximized=%s\n", S.window_maximized ? "true" : "false");
                    fprintf(f, "window_maximized=%s\n", S.window_maximized ? "true" : "false");
                    fclose(f);
                }
            }
        }
    }

    /* Slideshow timer. */
    if (S.slideshow.active && !S.slideshow.paused && S.view == VIEW_VIEWER) {
        double now = now_seconds();
        if (S.slideshow.last_time <= 0.0) S.slideshow.last_time = now;
        if (now - S.slideshow.last_time >= S.slideshow.interval) {
            slideshow_advance(ui, 1);
        }
    }

    /* Keyboard shortcuts. */
    bool modal = S.palette || S.show_help || S.show_settings ||
                 S.show_delete_confirm || S.show_rename || S.show_move ||
                 cui_wants_keyboard(ui);
    if (cui_shortcut(ui, 0, CUI_KEY_F1)) {
        if (S.show_help) S.show_help = false;
        else if (!S.show_settings && !S.show_delete_confirm && !S.show_rename &&
                 !S.show_move && !cui_wants_keyboard(ui)) {
            S.help_tab = current_help_tab();
            S.show_help = true;
        }
    }
    if (!modal) {
        if (cui_shortcut(ui, CUI_MOD_CTRL, CUI_KEY_T)) toggle_theme(ui);
        if (S.slideshow.active) {
            if (cui_shortcut(ui, 0, CUI_KEY_SPACE)) S.slideshow.paused = !S.slideshow.paused;
            if (cui_shortcut(ui, 0, CUI_KEY_RIGHT) || cui_shortcut(ui, 0, CUI_KEY_N))
                slideshow_advance(ui, 1);
            if (cui_shortcut(ui, 0, CUI_KEY_LEFT) || cui_shortcut(ui, 0, CUI_KEY_P))
                slideshow_advance(ui, -1);
            if (cui_shortcut(ui, 0, CUI_KEY_ESCAPE)) {
                S.slideshow.active = false;
                slideshow_free();
                close_image(ui);
            }
        } else if (S.view == VIEW_VIEWER) {
            if (cui_shortcut(ui, 0, CUI_KEY_ESCAPE) || cui_shortcut(ui, 0, CUI_KEY_BACKSPACE))
                close_image(ui);
            if (S.viewer.pdf && pdf_viewer_is_open(S.viewer.pdf)) {
                if (cui_shortcut(ui, 0, CUI_KEY_PAGE_DOWN) || cui_shortcut(ui, 0, CUI_KEY_DOWN))
                    pdf_viewer_next(S.viewer.pdf, ui);
                if (cui_shortcut(ui, 0, CUI_KEY_PAGE_UP) || cui_shortcut(ui, 0, CUI_KEY_UP))
                    pdf_viewer_prev(S.viewer.pdf, ui);
            }
            if (S.slideshow.count > 1) {
                if (cui_shortcut(ui, 0, CUI_KEY_RIGHT)) slideshow_advance(ui, 1);
                if (cui_shortcut(ui, 0, CUI_KEY_LEFT)) slideshow_advance(ui, -1);
            }
        } else if (S.view == VIEW_BROWSER) {
            /* Plain Page Up belongs to the file browser (page up in the list);
             * Ctrl+Page Up or Esc goes to the parent directory. */
            if (cui_shortcut(ui, CUI_MOD_CTRL, CUI_KEY_PAGE_UP) ||
                cui_shortcut(ui, 0, CUI_KEY_ESCAPE)) {
                browser_go_up(ui);
            }
            if (cui_shortcut(ui, 0, CUI_KEY_U)) {
                /* Update thumbnails in current directory. */
                slideshow_free();
                collect_images(S.browser.current_dir, false);
                int done = 0;
                for (int i = 0; i < S.slideshow.count; i++) {
                    char thumb[4096];
                    if (thumbnail_ensure(S.slideshow.paths[i], 128, S.thumbnails_location, thumb, sizeof thumb)) done++;
                }
                slideshow_free();
                char msgbuf[128];
                snprintf(msgbuf, sizeof msgbuf, "Thumbnails updated: %d", done);
                cui_toast(ui, msgbuf, .tone = CUI_TONE_SUCCESS);
            }
        }
    }

    /* Top bar */
    cui_row(ui, .width = CUI_FILL, .height = CUI_PX(44), .align = CUI_ALIGN_CENTER, .pad = 12, .gap = 8) {
        cui_label(ui, msg(T_APP));
        cui_spacer(ui);

        cui_menu(ui, msg(T_LANGUAGE), .icon = CUI_ICON_GLOBE) {
            for (int i = 0; i < LANG_COUNT; i++) {
                if (cui_menu_item(ui, LANGS[i].name, .checked = S.lang == i)) {
                    S.lang = i;
                    i18n_set_language(S.lang);
                    save_settings();
                }
            }
        }

        cui_menu(ui, msg(T_WINDOW), .icon = CUI_ICON_MAXIMIZE_2) {
            if (cui_menu_item(ui, msg(T_START_MAXIMIZED), .checked = S.window_maximized)) {
                S.window_maximized = !S.window_maximized;
                save_settings();
            }
        }

        if (S.view == VIEW_VIEWER) {
            cui_menu(ui, msg(T_ACTIONS), .icon = CUI_ICON_ELLIPSIS) {
                if (cui_menu_item(ui, msg(T_RENAME))) {
                    if (S.viewer.path[0]) {
                        snprintf(S.rename_path, sizeof S.rename_path, "%s", S.viewer.path);
                        const char *base = strrchr(S.viewer.path, '/');
                        base = base ? base + 1 : S.viewer.path;
                        snprintf(S.rename_new, sizeof S.rename_new, "%s", base);
                        S.show_rename = true;
                    }
                }
                if (cui_menu_item(ui, msg(T_MOVE))) {
                    if (S.viewer.path[0]) {
                        snprintf(S.move_path, sizeof S.move_path, "%s", S.viewer.path);
                        S.move_dest[0] = '\0';
                        S.show_move = true;
                    }
                }
                if (cui_menu_item(ui, msg(T_OPEN_SYSTEM))) {
                    if (S.viewer.path[0]) cui_app_open_url(S.viewer.path);
                }
                if (cui_menu_item(ui, msg(T_DELETE))) {
                    if (S.viewer.path[0]) {
                        snprintf(S.delete_path, sizeof S.delete_path, "%s", S.viewer.path);
                        S.show_delete_confirm = true;
                    }
                }
                for (int ci = 0; ci < S.custom_command_count; ci++) {
                    if (cui_menu_item(ui, S.custom_commands[ci].name)) {
                        run_custom_command(ui, &S.custom_commands[ci], S.viewer.path);
                    }
                }
            }
        }
        if (cui_icon_button(ui, CUI_ICON_SETTINGS, .tooltip = msg(T_SETTINGS))) S.show_settings = true;
        if (cui_icon_button(ui, CUI_ICON_CIRCLE_HELP, .tooltip = msg(T_HELP_F1))) {
            S.help_tab = current_help_tab();
            S.show_help = true;
        }
        if (cui_icon_button(ui, S.dark ? CUI_ICON_SUN : CUI_ICON_MOON, .tooltip = msg(T_THEME))) {
            toggle_theme(ui);
        }
    }
    cui_separator(ui);

    if (S.view == VIEW_BROWSER) {
        cui_column(ui, .width = CUI_FILL, .height = CUI_FILL, .gap = 8) {
            cui_row(ui, .gap = 8, .align = CUI_ALIGN_CENTER) {
                cui_box(ui, .width = CUI_FILL) {
                    cui_search(ui, "file_search", S.file_search, sizeof S.file_search, .placeholder = msg(T_SEARCH));
                }
                cui_menu(ui, msg(T_SORT), .icon = CUI_ICON_ARROW_DOWN) {
                    if (cui_menu_item(ui, "Name", .checked = S.file_sort == 0)) S.file_sort = 0;
                    if (cui_menu_item(ui, "Date modified", .checked = S.file_sort == 1)) S.file_sort = 1;
                }
                if (cui_icon_button(ui, S.file_sort_desc ? CUI_ICON_ARROW_DOWN : CUI_ICON_ARROW_UP, .tooltip = "Toggle sort order")) {
                    S.file_sort_desc = !S.file_sort_desc;
                }
                cui_menu(ui, msg(T_ACTIONS), .icon = CUI_ICON_ELLIPSIS) {
                    if (cui_menu_item(ui, "Open folder in system")) {
                        char target[4096];
                        const char *sel = S.browser.selected_path[0] ? S.browser.selected_path : S.browser.current_dir;
                        struct stat st;
                        if (stat(sel, &st) == 0 && S_ISDIR(st.st_mode)) snprintf(target, sizeof target, "%s", sel);
                        else {
                            snprintf(target, sizeof target, "%s", sel);
                            char *slash = strrchr(target, '/');
                            if (slash) *slash = '\0';
                            else snprintf(target, sizeof target, ".");
                        }
                        cui_app_open_url(target);
                    }
                    if (cui_menu_item(ui, msg(T_DELETE))) {
                        const char *sel = S.browser.selected_path[0] ? S.browser.selected_path : "";
                        if (sel[0]) {
                            snprintf(S.delete_path, sizeof S.delete_path, "%s", sel);
                            S.show_delete_confirm = true;
                        }
                    }
                    if (cui_menu_item(ui, msg(T_RENAME))) {
                        const char *sel = S.browser.selected_path[0] ? S.browser.selected_path : "";
                        if (sel[0]) {
                            snprintf(S.rename_path, sizeof S.rename_path, "%s", sel);
                            const char *base = strrchr(sel, '/');
                            base = base ? base + 1 : sel;
                            snprintf(S.rename_new, sizeof S.rename_new, "%s", base);
                            S.show_rename = true;
                        }
                    }
                    if (cui_menu_item(ui, msg(T_MOVE))) {
                        const char *sel = S.browser.selected_path[0] ? S.browser.selected_path : "";
                        if (sel[0]) {
                            snprintf(S.move_path, sizeof S.move_path, "%s", sel);
                            S.move_dest[0] = '\0';
                            S.show_move = true;
                        }
                    }
                    for (int ci = 0; ci < S.custom_command_count; ci++) {
                        if (cui_menu_item(ui, S.custom_commands[ci].name)) {
                            const char *sel = S.browser.selected_path[0] ? S.browser.selected_path : "";
                            if (sel[0]) run_custom_command(ui, &S.custom_commands[ci], sel);
                        }
                    }
                    if (cui_menu_item(ui, "Slideshow here")) {
                        S.slideshow.recursive = false;
                        S.slideshow.shuffle = false;
                        S.slideshow.interval = S.slideshow.interval > 0 ? S.slideshow.interval : 5.0;
                        slideshow_start(ui);
                    }
                    if (cui_menu_item(ui, "Toggle theme")) {
                        S.dark = !S.dark;
                        cui_set_theme(ui, S.dark ? CUI_THEME_DARK : CUI_THEME_LIGHT);
                        save_settings();
                    }
                    if (cui_menu_item(ui, "Update thumbnails (u)")) {
                        /* handled by u key */
                    }
                }
            }
            cui_row(ui, .gap = 8, .align = CUI_ALIGN_CENTER, .width = CUI_FILL) {
                if (cui_button(ui, "Slideshow", .icon = CUI_ICON_PLAY)) {
                    S.slideshow.recursive = false;
                    S.slideshow.shuffle = false;
                    S.slideshow.interval = 5.0;
                    slideshow_start(ui);
                }
                if (cui_button(ui, "Shuffle", .icon = CUI_ICON_SHUFFLE)) {
                    S.slideshow.recursive = false;
                    S.slideshow.shuffle = true;
                    S.slideshow.interval = 5.0;
                    slideshow_start(ui);
                }
                if (cui_button(ui, "Recursive", .icon = CUI_ICON_FOLDER)) {
                    S.slideshow.recursive = true;
                    S.slideshow.shuffle = false;
                    S.slideshow.interval = 5.0;
                    slideshow_start(ui);
                }
            }
            cui_row(ui, .gap = 12, .align = CUI_ALIGN_START, .width = CUI_FILL, .height = CUI_FILL) {
                cui_column(ui, .width = CUI_FILL, .height = CUI_FILL, .gap = 8, .pad_bottom = 12) {
                    cui_file_browser_result r = cui_file_browser(ui, "browser",
                        S.browser.current_dir, sizeof S.browser.current_dir,
                        .filter = "*.png;*.jpg;*.jpeg;*.pdf",
                        .list = cui_filtered_list,
                        .height = CUI_FILL);

                    cui_context_menu(ui, "browser_ctx") {
                        if (cui_menu_item(ui, "Open")) { }
                        if (cui_menu_item(ui, "Open folder in system")) {
                            char target[4096];
                            const char *sel = S.browser.selected_path[0] ? S.browser.selected_path : S.browser.current_dir;
                            struct stat st;
                            if (stat(sel, &st) == 0 && S_ISDIR(st.st_mode)) {
                                snprintf(target, sizeof target, "%s", sel);
                            } else {
                                snprintf(target, sizeof target, "%s", sel);
                                char *slash = strrchr(target, '/');
                                if (slash) *slash = '\0';
                                else snprintf(target, sizeof target, ".");
                            }
                            cui_app_open_url(target);
                        }
                        if (cui_menu_item(ui, msg(T_DELETE))) {
                            const char *sel = S.browser.selected_path[0] ? S.browser.selected_path : "";
                            if (sel[0]) {
                                snprintf(S.delete_path, sizeof S.delete_path, "%s", sel);
                                S.show_delete_confirm = true;
                            }
                        }
                        for (int ci = 0; ci < S.custom_command_count; ci++) {
                            if (cui_menu_item(ui, S.custom_commands[ci].name)) {
                                const char *sel = S.browser.selected_path[0] ? S.browser.selected_path : "";
                                if (sel[0]) run_custom_command(ui, &S.custom_commands[ci], sel);
                            }
                        }
                        if (cui_menu_item(ui, msg(T_RENAME))) {
                            const char *sel = S.browser.selected_path[0] ? S.browser.selected_path : "";
                            if (sel[0]) {
                                snprintf(S.rename_path, sizeof S.rename_path, "%s", sel);
                                const char *base = strrchr(sel, '/');
                                base = base ? base + 1 : sel;
                                snprintf(S.rename_new, sizeof S.rename_new, "%s", base);
                                S.show_rename = true;
                            }
                        }
                        if (cui_menu_item(ui, msg(T_MOVE))) {
                            const char *sel = S.browser.selected_path[0] ? S.browser.selected_path : "";
                            if (sel[0]) {
                                snprintf(S.move_path, sizeof S.move_path, "%s", sel);
                                S.move_dest[0] = '\0';
                                S.show_move = true;
                            }
                        }
                        if (cui_menu_item(ui, "Slideshow here")) {
                            S.slideshow.recursive = false;
                            S.slideshow.shuffle = false;
                            S.slideshow.interval = S.slideshow.interval > 0 ? S.slideshow.interval : 5.0;
                            slideshow_start(ui);
                        }
                        if (cui_menu_item(ui, "Toggle theme")) {
                            S.dark = !S.dark;
                            cui_set_theme(ui, S.dark ? CUI_THEME_DARK : CUI_THEME_LIGHT);
                            save_settings();
                        }
                    }

                    if (r.selected) {
                        snprintf(S.browser.selected_path, sizeof S.browser.selected_path, "%s", r.selected);
                    }
                    if (r.navigated) {
                        S.cli_dir_override = false;
                        save_settings();
                        if (S.browser_preview) {
                            cui_image_destroy(ui, S.browser_preview);
                            S.browser_preview = 0;
                        }
                        S.browser_preview_path[0] = '\0';
                    }
                    if (r.picked) {
                        struct stat st;
                        if (stat(r.picked, &st) == 0 && S_ISDIR(st.st_mode)) {
                            snprintf(S.browser.current_dir, sizeof S.browser.current_dir, "%s", r.picked);
                            S.cli_dir_override = false;
                            save_settings();
                        } else if (is_image_path(r.picked)) {
                            open_image(ui, r.picked);
                        }
                    }
                    if (r.error) {
                        cui_toast(ui, "Could not read directory", .tone = CUI_TONE_DANGER);
                    }
                    if (r.selected && is_image_path(r.selected)) {
                        if (strcmp(S.browser_preview_path, r.selected) != 0) {
                            if (S.browser_preview) {
                                cui_image_destroy(ui, S.browser_preview);
                                S.browser_preview = 0;
                            }
                            char thumb[4096];
                            if (thumbnail_ensure(r.selected, 128,
                                                 S.thumbnails_location, thumb, sizeof thumb)) {
                                int w = 0, h = 0;
                                cui_texture t = cui_image_load(ui, thumb, &w, &h);
                                if (t) {
                                    S.browser_preview = t;
                                    S.browser_preview_w = w;
                                    S.browser_preview_h = h;
                                    snprintf(S.browser_preview_path, sizeof S.browser_preview_path, "%s", r.selected);
                                }
                            }
                        }
                    }
                }
                if (S.preview_enabled && S.browser_preview) {
                    cui_box(ui, .pad_right = 12) {
                        cui_card(ui, .width = CUI_PX(220), .pad = 12) {
                            cui_column(ui, .gap = 6) {
                                cui_text(ui, "Preview:", .size = 12, .color = CUI_COLOR_TEXT_SECONDARY);
                                cui_image(ui, S.browser_preview, .height = CUI_PX(120));
                            }
                        }
                    }
                }
            }
        }
    } else {
        cui_column(ui, .width = CUI_FILL, .height = CUI_FILL, .gap = 8, .pad = 12) {
            cui_row(ui, .gap = 8, .align = CUI_ALIGN_CENTER) {
                if (cui_button(ui, msg(T_BACK), .icon = CUI_ICON_ARROW_LEFT)) {
                    close_image(ui);
                }
                if (S.slideshow.count > 1) {
                    if (cui_button(ui, msg(T_PREV_FILE), .size = CUI_SIZE_SM)) slideshow_advance(ui, -1);
                    if (cui_button(ui, msg(T_NEXT_FILE), .size = CUI_SIZE_SM)) slideshow_advance(ui, 1);
                }
                if (!(S.viewer.pdf && pdf_viewer_is_open(S.viewer.pdf))) {
                    if (S.slideshow.count > 1) {
                        if (cui_button(ui, "Prev", .icon = CUI_ICON_ARROW_LEFT)) slideshow_advance(ui, -1);
                        if (cui_button(ui, "Next", .icon = CUI_ICON_ARROW_RIGHT)) slideshow_advance(ui, 1);
                    }
                    if (!S.slideshow.active) {
                        if (cui_button(ui, "Slideshow", .icon = CUI_ICON_PLAY)) {
                            if (S.slideshow.count == 0) viewer_collect_siblings(S.viewer.path);
                            S.slideshow.active = true;
                            S.slideshow.last_time = now_seconds();
                            save_settings();
                        }
                    } else {
                        if (cui_button(ui, S.slideshow.paused ? "Play" : "Pause", .icon = CUI_ICON_PLAY)) {
                            S.slideshow.paused = !S.slideshow.paused;
                            S.slideshow.last_time = now_seconds();
                        }
                        if (cui_button(ui, "Stop", .icon = CUI_ICON_SQUARE)) {
                            S.slideshow.active = false;
                            slideshow_free();
                            if (S.viewer.path[0]) viewer_collect_siblings(S.viewer.path);
                        }
                    }
                }
                cui_text(ui, S.viewer.path, .size = 12, .color = CUI_COLOR_TEXT_SECONDARY);
                if (S.viewer.pdf && pdf_viewer_is_open(S.viewer.pdf)) {
                    char pbuf[64];
                    snprintf(pbuf, sizeof pbuf, "Page %d / %d", pdf_viewer_page(S.viewer.pdf) + 1, pdf_viewer_page_count(S.viewer.pdf));
                    cui_text(ui, pbuf, .size = 12, .color = CUI_COLOR_TEXT_SECONDARY);
                    if (cui_button(ui, msg(T_FIRST), .size = CUI_SIZE_SM)) pdf_viewer_first(S.viewer.pdf, ui);
                    if (cui_button(ui, msg(T_PREV_PAGE), .size = CUI_SIZE_SM)) pdf_viewer_prev(S.viewer.pdf, ui);
                    if (cui_button(ui, msg(T_NEXT_PAGE), .size = CUI_SIZE_SM)) pdf_viewer_next(S.viewer.pdf, ui);
                    if (cui_button(ui, msg(T_LAST), .size = CUI_SIZE_SM)) pdf_viewer_last(S.viewer.pdf, ui);
                    if (cui_button(ui, msg(T_PRINT), .size = CUI_SIZE_SM)) {
                        pdf_viewer_print_range(S.viewer.pdf, ui, 1, pdf_viewer_page_count(S.viewer.pdf));
                    }
                    if (cui_button(ui, msg(T_PRINT_PAGE), .size = CUI_SIZE_SM)) {
                        int pg = pdf_viewer_page(S.viewer.pdf) + 1;
                        pdf_viewer_print_range(S.viewer.pdf, ui, pg, pg);
                    }
                }
            }
            if (S.slideshow.active && !(S.viewer.pdf && pdf_viewer_is_open(S.viewer.pdf))) {
                cui_row(ui, .gap = 8, .align = CUI_ALIGN_CENTER) {
                    if (cui_button(ui, S.slideshow.paused ? "Play" : "Pause", .icon = CUI_ICON_PLAY)) {
                        S.slideshow.paused = !S.slideshow.paused;
                        S.slideshow.last_time = now_seconds();
                    }
                    if (cui_button(ui, "Prev", .icon = CUI_ICON_ARROW_LEFT)) slideshow_advance(ui, -1);
                    if (cui_button(ui, "Next", .icon = CUI_ICON_ARROW_RIGHT)) slideshow_advance(ui, 1);
                    if (cui_button(ui, "Stop", .icon = CUI_ICON_SQUARE)) {
                        S.slideshow.active = false;
                        slideshow_free();
                    }
                    char buf[64];
                    snprintf(buf, sizeof buf, "%d / %d", S.slideshow.index + 1, S.slideshow.count);
                    cui_text(ui, buf, .size = 12);
                    if (cui_button(ui, "Shuffle", .icon = CUI_ICON_SHUFFLE)) {
                        S.slideshow.shuffle = !S.slideshow.shuffle;
                        if (S.slideshow.shuffle) slideshow_shuffle_list();
                    }
                }
            }
            if (S.viewer.texture) {
                cui_image_viewer(ui, "viewer", S.viewer.texture, S.viewer.image_w, S.viewer.image_h,
                    &S.viewer.view, .height = CUI_FILL, .checkerboard = S.viewer.checkerboard);
            } else {
                cui_text(ui, msg(T_NO_IMAGE));
            }

            cui_context_menu(ui, "viewer_ctx") {
                if (cui_menu_item(ui, msg(T_RENAME))) {
                    if (S.viewer.path[0]) {
                        snprintf(S.rename_path, sizeof S.rename_path, "%s", S.viewer.path);
                        const char *base = strrchr(S.viewer.path, '/');
                        base = base ? base + 1 : S.viewer.path;
                        snprintf(S.rename_new, sizeof S.rename_new, "%s", base);
                        S.show_rename = true;
                    }
                }
                if (cui_menu_item(ui, msg(T_MOVE))) {
                    if (S.viewer.path[0]) {
                        snprintf(S.move_path, sizeof S.move_path, "%s", S.viewer.path);
                        S.move_dest[0] = '\0';
                        S.show_move = true;
                    }
                }
                if (cui_menu_item(ui, msg(T_OPEN_SYSTEM))) {
                    if (S.viewer.path[0]) cui_app_open_url(S.viewer.path);
                }
                if (cui_menu_item(ui, msg(T_DELETE))) {
                    if (S.viewer.path[0]) {
                        snprintf(S.delete_path, sizeof S.delete_path, "%s", S.viewer.path);
                        S.show_delete_confirm = true;
                    }
                }
                for (int ci = 0; ci < S.custom_command_count; ci++) {
                    if (cui_menu_item(ui, S.custom_commands[ci].name)) {
                        run_custom_command(ui, &S.custom_commands[ci], S.viewer.path);
                    }
                }
            }
        }
    }

    /* Keyboard shortcuts overlay, one tab per screen. */
    cui_dialog(ui, msg(T_SHORTCUTS), &S.show_help, .width = 620) {
        const char *tabs[HELP_COUNT];
        for (int i = 0; i < HELP_COUNT; i++) tabs[i] = msg(help_sections[i].title);
        if (S.help_tab < 0 || S.help_tab >= HELP_COUNT) S.help_tab = HELP_BROWSER;
        cui_tabs(ui, "help_tabs", tabs, HELP_COUNT, &S.help_tab);
        cui_separator(ui);
        cui_scroll(ui, .id = "help_rows", .height = CUI_PX(360)) {
            const shortcut_section *sec = &help_sections[S.help_tab];
            for (int i = 0; i < sec->count; i++) {
                cui_row(ui, .width = CUI_FILL, .gap = 12, .align = CUI_ALIGN_CENTER, .pad = 6) {
                    cui_box(ui, .width = CUI_PX(230)) {
                        cui_kbd(ui, sec->rows[i].keys);
                    }
                    cui_text(ui, msg(sec->rows[i].label), .size = 13, .width = CUI_FILL);
                }
                if (i + 1 < sec->count) cui_separator(ui);
            }
        }
        cui_dialog_footer(ui) {
            if (cui_button(ui, msg(T_CLOSE))) S.show_help = false;
        }
    }

    /* Settings dialog. */
    cui_dialog(ui, msg(T_SETTINGS), &S.show_settings, .width = 460) {
        cui_text(ui, "Language", .font = CUI_FONT_MEDIUM, .size = 14);
        cui_row(ui, .gap = 6) {
            const char *names[] = { "English","Deutsch","Español","Français","Italiano","Português" };
            for (int i = 0; i < 6; i++) {
                if (cui_button(ui, names[i], .size = CUI_SIZE_SM, .variant = S.lang == i ? CUI_BUTTON_PRIMARY : CUI_BUTTON_GHOST)) {
                    S.lang = i;
                    i18n_set_language(S.lang);
                    save_settings();
                }
            }
        }
        cui_separator(ui);
        cui_row(ui, .gap = 8, .align = CUI_ALIGN_CENTER) {
            cui_text(ui, msg(T_THEME), .size = 13);
            if (cui_button(ui, S.dark ? "Dark" : "Light", .size = CUI_SIZE_SM)) {
                S.dark = !S.dark;
                cui_set_theme(ui, S.dark ? CUI_THEME_DARK : CUI_THEME_LIGHT);
                save_settings();
            }
        }
        cui_row(ui, .gap = 8, .align = CUI_ALIGN_CENTER) {
            cui_text(ui, "Start maximized", .size = 13);
            if (cui_checkbox(ui, "maximized", &S.window_maximized)) save_settings();
        }
        cui_row(ui, .gap = 8, .align = CUI_ALIGN_CENTER) {
            cui_text(ui, msg(T_CHECKERBOARD), .size = 13);
            if (cui_checkbox(ui, "checkerboard", &S.viewer.checkerboard)) save_settings();
        }
        cui_row(ui, .gap = 8, .align = CUI_ALIGN_CENTER) {
            cui_text(ui, msg(T_SHOW_PREVIEW), .size = 13);
            if (cui_checkbox(ui, "preview", &S.preview_enabled)) save_settings();
        }
        cui_row(ui, .gap = 8, .align = CUI_ALIGN_CENTER) {
            cui_text(ui, "Slideshow interval (s)", .size = 13);
            float iv = (float)S.slideshow.interval;
            if (cui_slider(ui, "interval", &iv, 0.5f, 60.0f)) {
                S.slideshow.interval = iv;
                save_settings();
            }
        }
        cui_dialog_footer(ui) {
            if (cui_button(ui, "Close")) S.show_settings = false;
        }
    }

    /* Delete confirmation dialog. */
    cui_dialog(ui, "Delete file?", &S.show_delete_confirm, .width = 420) {
        cui_text(ui, "Delete this file permanently?", .size = 13);
        cui_text(ui, S.delete_path, .size = 11, .color = CUI_COLOR_TEXT_SECONDARY);
        cui_dialog_footer(ui) {
            if (cui_button(ui, msg(T_CANCEL))) S.show_delete_confirm = false;
            if (cui_button(ui, "Delete", .variant = CUI_BUTTON_DANGER)) {
                if (remove(S.delete_path) == 0) {
                    if (strcmp(S.browser_preview_path, S.delete_path) == 0) {
                        if (S.browser_preview) { cui_image_destroy(ui, S.browser_preview); S.browser_preview = 0; }
                        S.browser_preview_path[0] = '\0';
                    }
                    S.browser.selected_path[0] = '\0';
                    cui_toast(ui, "File deleted", .tone = CUI_TONE_SUCCESS);
                } else {
                    cui_toast(ui, "Could not delete file", .tone = CUI_TONE_DANGER);
                }
                S.show_delete_confirm = false;
                S.delete_path[0] = '\0';
            }
        }
    }

    /* Rename dialog */
    cui_dialog(ui, "Rename", &S.show_rename, .width = 420) {
        cui_text(ui, msg(T_NEW_NAME), .size = 13);
        cui_input(ui, "rename_new", S.rename_new, sizeof S.rename_new, .placeholder = "filename");
        cui_dialog_footer(ui) {
            if (cui_button(ui, msg(T_CANCEL))) S.show_rename = false;
            if (cui_button(ui, msg(T_RENAME))) {
                if (S.rename_path[0] && S.rename_new[0]) {
                    char dir[4096];
                    snprintf(dir, sizeof dir, "%s", S.rename_path);
                    char *slash = strrchr(dir, '/');
                    if (slash) *slash = '\0';
                    else snprintf(dir, sizeof dir, ".");
                    char newpath[4096];
                    snprintf(newpath, sizeof newpath, "%s/%s", dir, S.rename_new);
                    if (rename(S.rename_path, newpath) == 0) {
                        cui_toast(ui, msg(T_RENAMED), .tone = CUI_TONE_SUCCESS);
                        if (strcmp(S.viewer.path, S.rename_path) == 0) snprintf(S.viewer.path, sizeof S.viewer.path, "%s", newpath);
                    } else {
                        cui_toast(ui, msg(T_COULD_NOT_RENAME), .tone = CUI_TONE_DANGER);
                    }
                }
                S.show_rename = false;
            }
        }
    }

    /* Move dialog */
    cui_dialog(ui, "Move", &S.show_move, .width = 460) {
        cui_text(ui, msg(T_DEST_DIR), .size = 13);
        cui_input(ui, "move_dest", S.move_dest, sizeof S.move_dest, .placeholder = "/path/to/destination");
        cui_dialog_footer(ui) {
            if (cui_button(ui, msg(T_CANCEL))) S.show_move = false;
            if (cui_button(ui, msg(T_MOVE))) {
                if (S.move_path[0] && S.move_dest[0]) {
                    const char *base = strrchr(S.move_path, '/');
                    base = base ? base + 1 : S.move_path;
                    char newpath[4096];
                    snprintf(newpath, sizeof newpath, "%s/%s", S.move_dest, base);
                    if (rename(S.move_path, newpath) == 0) {
                        cui_toast(ui, msg(T_MOVED), .tone = CUI_TONE_SUCCESS);
                        if (strcmp(S.viewer.path, S.move_path) == 0) snprintf(S.viewer.path, sizeof S.viewer.path, "%s", newpath);
                    } else {
                        cui_toast(ui, msg(T_COULD_NOT_MOVE), .tone = CUI_TONE_DANGER);
                    }
                }
                S.show_move = false;
            }
        }
    }

}

static void print_usage(void) {
    printf("cuiviewer [PATH...] [OPTIONS]\n");
    printf("PATH may be a directory (absolute or relative, e.g. . or ../images)\n");
    printf("or an image file. A directory overrides the last opened directory.\n");
    printf("  --dir, --directory PATH   Starting directory\n");
    printf("  --slideshow               Start in slideshow mode\n");
    printf("  --interval SECONDS        Slideshow interval (default 5.0)\n");
    printf("  --shuffle, --random       Randomize slideshow order\n");
    printf("  --order MODE              directory or random\n");
    printf("  --recursive, -R           Include subdirectories\n");
    printf("  --theme MODE              light or dark\n");
    printf("  --lang, --language CODE   en de es fr it pt\n");
    printf("  --fullscreen              Start fullscreen\n");
    printf("  --maximized               Start maximized\n");
    printf("  --windowed                Start windowed\n");
    printf("  --thumbnail-location MODE per-directory, global or none\n");
    printf("  --no-thumbnails           Disable thumbnails\n");
    printf("  --help, -h                Show this help\n");
    printf("  --version                 Show version\n");
}

int main(int argc, char **argv) {
    cli_options co;
    char cli_err[512];
    if (cli_parse(argc, argv, &co, cli_err, sizeof cli_err) != 0) {
        fprintf(stderr, "%s\n", cli_err);
        return 1;
    }
    if (co.help) {
        print_usage();
        return 0;
    }
    if (co.version) {
        printf("cuiviewer 0.1.0\n");
        return 0;
    }

    memset(&S, 0, sizeof S);
    S.view = VIEW_BROWSER;
    S.lang = LANG_EN;
    i18n_set_language(S.lang);
    S.dark = false;
    S.first_frame = true;
    S.viewer.checkerboard = true;
    S.window_maximized = true;
    S.slideshow.interval = 5.0;
    S.slideshow.wrap = true;
    snprintf(S.thumbnails_location, sizeof S.thumbnails_location, "per-directory");
    S.preview_enabled = true;

    const char *home = getenv("HOME");
    if (home && home[0]) {
        snprintf(S.browser.current_dir, sizeof S.browser.current_dir, "%s/Pictures", home);
        struct stat st;
        if (stat(S.browser.current_dir, &st) != 0 || !S_ISDIR(st.st_mode)) {
            snprintf(S.browser.current_dir, sizeof S.browser.current_dir, "%s", home);
        }
    } else {
        snprintf(S.browser.current_dir, sizeof S.browser.current_dir, ".");
    }

    char *p = settings_default_path();
    snprintf(S.settings_path, sizeof S.settings_path, "%s", p ? p : "settings.json");
    free(p);

    load_settings_into_state();

    if (co.startup_maximized) S.window_maximized = true;
    if (co.startup_windowed) S.window_maximized = false;

    /* An explicit directory from the command line wins over last_directory.
     * Relative paths are already resolved to absolute paths by cli_parse. */
    if (co.has_startup_dir) {
        snprintf(S.browser.current_dir, sizeof S.browser.current_dir, "%s", co.startup_dir);
        S.cli_dir_override = true;
    }
    if (co.startup_theme[0]) S.dark = strcmp(co.startup_theme, "dark") == 0;
    if (co.startup_lang[0]) {
        S.lang = LANG_EN;
        for (int i = 0; i < LANG_COUNT; i++) {
            if (strcmp(co.startup_lang, LANGS[i].code) == 0) { S.lang = i; break; }
        }
        i18n_set_language(S.lang);
    }
    if (co.startup_thumb_loc[0]) {
        /* stored in settings for now; runtime not fully wired */
    }
    if (co.startup_no_thumbs) {
        /* runtime flag not fully wired */
    }

#ifndef _WIN32
    /* Some desktop sessions (e.g. MATE over SSH or a minimal environment)
       do not export XDG_RUNTIME_DIR, which breaks Wayland/GLFW startup.
       Provide a sane fallback so the application can start. */
    {
        const char *xdg = getenv("XDG_RUNTIME_DIR");
        if (!xdg || !xdg[0] || access(xdg, R_OK | W_OK | X_OK) != 0) {
            char fallback[256];
            snprintf(fallback, sizeof fallback, "/tmp/xdg-runtime-%d", (int)getuid());
            mkdir(fallback, 0700);
            setenv("XDG_RUNTIME_DIR", fallback, 1);
        }
    }
#endif

    cui_app *app = cui_app_create(&(cui_app_desc){
        .title = "cuiviewer",
        .width = 1280,
        .height = 800,
        .accent = CUI_ACCENT_BLUE,
    });
    if (!app) {
        return 1;
    }
    /* Maximize by default (like cui-http), but only when the user has not
       opted out via settings or the command line. */
    if (S.window_maximized || co.startup_fullscreen) {
        cui_app_maximize(app);
    }
    /* If an image was given, open it on the first frame. */
    if (co.startup_image[0]) {
        snprintf(S.viewer.path, sizeof S.viewer.path, "%s", co.startup_image);
        S.viewer.texture = 0;
    }

    /* Slideshow startup flags override persisted settings for this session. */
    if (co.has_interval) S.slideshow.interval = co.startup_interval;
    if (co.has_shuffle) S.slideshow.shuffle = co.startup_shuffle;
    if (co.startup_recursive) S.slideshow.recursive = true;

    while (cui_app_frame(app)) {
        cui_ctx *ui = cui_app_ui(app);
        if (S.first_frame) {
            if (S.viewer.path[0] && !S.viewer.texture && S.view == VIEW_BROWSER) {
                char tmp[4096];
                snprintf(tmp, sizeof tmp, "%s", S.viewer.path);
                S.viewer.path[0] = '\0';
                open_image(ui, tmp);
            }
            if (co.start_slideshow && S.view == VIEW_BROWSER) {
                slideshow_start(ui);
            }
        }
        frame(ui, &S);
    }

    if (S.viewer.pdf && pdf_viewer_is_open(S.viewer.pdf)) {
        pdf_viewer_close(S.viewer.pdf, cui_app_ui(app));
    }
    if (S.viewer.texture) {
        cui_image_destroy(cui_app_ui(app), S.viewer.texture);
        S.viewer.texture = 0;
    }
    if (S.viewer.pdf) {
        pdf_viewer_destroy(S.viewer.pdf, NULL);
        S.viewer.pdf = NULL;
    }
    if (S.browser_preview) {
        cui_image_destroy(cui_app_ui(app), S.browser_preview);
        S.browser_preview = 0;
    }
    slideshow_free();
    save_settings();

    cui_app_destroy(app);
    return 0;
}