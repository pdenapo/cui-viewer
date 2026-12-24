#include "cli.h"

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#ifdef _WIN32
#include <direct.h>
#define TEST_MKDIR(d) _mkdir(d)
#define TEST_GETCWD _getcwd
#define TEST_SEP '\\'
#else
#include <unistd.h>
#define TEST_MKDIR(d) mkdir((d), 0755)
#define TEST_GETCWD getcwd
#define TEST_SEP '/'
#endif

static void join_path(char *dst, size_t cap, const char *a, const char *b) {
    int n = snprintf(dst, cap, "%s%c%s", a, TEST_SEP, b);
    assert(n >= 0 && (size_t)n < cap);
}

static void to_native(char *s) {
#ifdef _WIN32
    for (; *s; s++) if (*s == '/') *s = TEST_SEP;
#else
    (void)s;
#endif
}

static void expect_resolved(const char *input, const char *base, const char *expected) {
    char out[CLI_PATH_MAX];
    char want[CLI_PATH_MAX];
    snprintf(want, sizeof want, "%s", expected);
    to_native(want);
    assert(cli_resolve_path(input, base, out, sizeof out));
    if (strcmp(out, want) != 0) {
        fprintf(stderr, "resolve('%s', '%s'): got '%s', expected '%s'\n",
                input, base ? base : "(cwd)", out, want);
        assert(0);
    }
}

static void test_resolve_path(void) {
    expect_resolved(".", "/home/user/proy", "/home/user/proy");
    expect_resolved("../images", "/home/user/proy", "/home/user/images");
    expect_resolved("Imagenes", "/home/user/proy", "/home/user/proy/Imagenes");
    expect_resolved("./Imagenes/../images/", "/home/user/proy", "/home/user/proy/images");
    expect_resolved("a/b/../../..", "/home/user/proy", "/");
    expect_resolved("/abs/dir/./sub/..", "/home/user/proy", "/abs/dir");
    expect_resolved("/../abs", "/home/user/proy", "/abs");
    expect_resolved("///", "/home/user/proy", "/");
#ifdef _WIN32
    expect_resolved("..\\images", "C:/home/user/proy", "C:/home/user/images");
    expect_resolved("C:/a/b/../c", "C:/home", "C:/a/c");
#endif

    char out[CLI_PATH_MAX];
    assert(!cli_resolve_path("", "/home/user", out, sizeof out));
    assert(!cli_resolve_path(NULL, "/home/user", out, sizeof out));
    assert(!cli_resolve_path(".", "/home/user", out, 2));
}

static void assert_dir_eq(const cli_options *o, const char *expected) {
    char want[CLI_PATH_MAX];
    snprintf(want, sizeof want, "%s", expected);
    to_native(want);
    if (!o->has_startup_dir || strcmp(o->startup_dir, want) != 0) {
        fprintf(stderr, "startup_dir: has=%d got='%s', expected='%s'\n",
                (int)o->has_startup_dir, o->startup_dir, want);
        assert(0);
    }
}

static void test_parse(int argc, char **argv, const char *base, cli_options *o) {
    char err[512];
    int rc = cli_parse_from(argc, argv, base, o, err, sizeof err);
    if (rc != 0) {
        fprintf(stderr, "unexpected parse error: %s\n", err);
        assert(0);
    }
}

static void test_error(int argc, char **argv, const char *base) {
    cli_options o;
    char err[512];
    assert(cli_parse_from(argc, argv, base, &o, err, sizeof err) != 0);
    assert(err[0] != '\0');
}

static void test_cli_parse(void) {
    char root[CLI_PATH_MAX];
    assert(TEST_GETCWD(root, sizeof root) != NULL);
    char dir[CLI_PATH_MAX], work[CLI_PATH_MAX], images[CLI_PATH_MAX], sub[CLI_PATH_MAX];
    char pic[CLI_PATH_MAX];
    join_path(dir, sizeof dir, root, "cuiviewer_cli_test");
    join_path(work, sizeof work, dir, "work");
    join_path(images, sizeof images, dir, "images");
    join_path(sub, sizeof sub, work, "sub");
    join_path(pic, sizeof pic, work, "pic.png");

    TEST_MKDIR(dir);
    TEST_MKDIR(work);
    TEST_MKDIR(images);
    TEST_MKDIR(sub);
    FILE *f = fopen(pic, "wb");
    if (f) fclose(f);
    assert(f != NULL);

    cli_options o;

    /* A relative directory passed as PATH overrides the last opened directory. */
    {
        char *argv[] = { "cuiviewer", "." };
        test_parse(2, argv, work, &o);
        assert_dir_eq(&o, work);
        assert(o.startup_image[0] == '\0');
    }
    {
        char *argv[] = { "cuiviewer", "../images" };
        test_parse(2, argv, work, &o);
        assert_dir_eq(&o, images);
    }
    {
        char *argv[] = { "cuiviewer", "sub" };
        test_parse(2, argv, work, &o);
        assert_dir_eq(&o, sub);
    }
    {
        char *argv[] = { "cuiviewer", work };
        test_parse(2, argv, images, &o);
        assert_dir_eq(&o, work);
    }

    /* Options may be given in any order around the directory. */
    {
        char *argv[] = { "cuiviewer", "--theme", "dark", "../images",
                         "--lang", "es", "--windowed", "--slideshow", "--interval", "2.5" };
        test_parse(10, argv, work, &o);
        assert_dir_eq(&o, images);
        assert(strcmp(o.startup_theme, "dark") == 0);
        assert(strcmp(o.startup_lang, "es") == 0);
        assert(o.startup_windowed);
        assert(o.start_slideshow);
        assert(o.has_interval && o.startup_interval == 2.5);
    }

    /* --dir / --directory also resolve relative paths. */
    {
        char *argv[] = { "cuiviewer", "--dir", "../images", "--slideshow" };
        test_parse(4, argv, work, &o);
        assert_dir_eq(&o, images);
        assert(o.start_slideshow);
    }
    {
        char *argv[] = { "cuiviewer", "--directory", "." };
        test_parse(3, argv, work, &o);
        assert_dir_eq(&o, work);
    }

    /* The last directory option wins, regardless of order. */
    {
        char *argv[] = { "cuiviewer", "../images", "--directory", "." };
        test_parse(4, argv, work, &o);
        assert_dir_eq(&o, work);
    }
    {
        char *argv[] = { "cuiviewer", "--dir", ".", "../images" };
        test_parse(4, argv, work, &o);
        assert_dir_eq(&o, images);
    }

    /* Image arguments are resolved but do not set a startup directory. */
    {
        char *argv[] = { "cuiviewer", "pic.png" };
        test_parse(2, argv, work, &o);
        assert(!o.has_startup_dir);
        char want[CLI_PATH_MAX];
        snprintf(want, sizeof want, "%s", pic);
        to_native(want);
        assert(strcmp(o.startup_image, want) == 0);
    }

    /* -- ends option parsing. */
    {
        char *argv[] = { "cuiviewer", "--", "../images" };
        test_parse(3, argv, work, &o);
        assert_dir_eq(&o, images);
    }

    /* Help and version. */
    {
        char *argv[] = { "cuiviewer", "--help" };
        test_parse(2, argv, work, &o);
        assert(o.help);
    }
    {
        char *argv[] = { "cuiviewer", "-h" };
        test_parse(2, argv, work, &o);
        assert(o.help);
    }
    {
        char *argv[] = { "cuiviewer", "--version" };
        test_parse(2, argv, work, &o);
        assert(o.version);
    }

    /* Order / shuffle and interval clamping. */
    {
        char *argv[] = { "cuiviewer", "--order", "random", ".", "--interval", "0.1" };
        test_parse(6, argv, work, &o);
        assert_dir_eq(&o, work);
        assert(o.has_shuffle && o.startup_shuffle);
        assert(o.has_interval && o.startup_interval == 0.5);
    }
    {
        char *argv[] = { "cuiviewer", "--shuffle", "--order", "directory", "." };
        test_parse(5, argv, work, &o);
        assert(o.has_shuffle && !o.startup_shuffle);
    }

    /* Invalid arguments are reported on stderr by the caller. */
    {
        char *argv[] = { "cuiviewer", "--unknown" };
        test_error(2, argv, work);
    }
    {
        char *argv[] = { "cuiviewer", "--dir" };
        test_error(2, argv, work);
    }
    {
        char *argv[] = { "cuiviewer", "--dir", "no_such_dir" };
        test_error(3, argv, work);
    }
    {
        char *argv[] = { "cuiviewer", "--dir", "pic.png" };
        test_error(3, argv, work);
    }
    {
        char *argv[] = { "cuiviewer", "no_such_path" };
        test_error(2, argv, work);
    }
    {
        char *argv[] = { "cuiviewer", "--theme", "purple" };
        test_error(3, argv, work);
    }
    {
        char *argv[] = { "cuiviewer", "--lang", "xx" };
        test_error(3, argv, work);
    }
    {
        char *argv[] = { "cuiviewer", "--order", "nope" };
        test_error(3, argv, work);
    }
    {
        char *argv[] = { "cuiviewer", "--interval", "abc" };
        test_error(3, argv, work);
    }
    {
        char *argv[] = { "cuiviewer", "--thumbnail-location", "somewhere" };
        test_error(3, argv, work);
    }

    remove(pic);
    rmdir(sub);
    rmdir(work);
    rmdir(images);
    rmdir(dir);
}

static void expect_parent(const char *input, const char *expected) {
    char out[CLI_PATH_MAX];
    if (!cli_parent_path(input, out, sizeof out)) {
        fprintf(stderr, "parent('%s'): expected '%s', got no parent\n", input, expected);
        assert(0);
    }
    char want[CLI_PATH_MAX];
    snprintf(want, sizeof want, "%s", expected);
    to_native(want);
    if (strcmp(out, want) != 0) {
        fprintf(stderr, "parent('%s'): got '%s', expected '%s'\n", input, out, want);
        assert(0);
    }
}

static void test_parent_path(void) {
    expect_parent("/home/user/pics", "/home/user");
    expect_parent("/home/user/pics/", "/home/user");
    expect_parent("/home/user/pics///", "/home/user");
    expect_parent("/home/user", "/home");
    expect_parent("/home", "/");
    expect_parent("//server/share/dir", "//server/share");

    char out[CLI_PATH_MAX];
#ifdef _WIN32
    expect_parent("C:\\home\\user", "C:\\home");
    expect_parent("C:\\home", "C:\\");
    expect_parent("C:\\home\\user\\", "C:\\home");
    assert(!cli_parent_path("C:\\", out, sizeof out));
#endif

    assert(!cli_parent_path("/", out, sizeof out));
    assert(!cli_parent_path("", out, sizeof out));
    assert(!cli_parent_path(NULL, out, sizeof out));
    assert(!cli_parent_path(".", out, sizeof out));
    assert(!cli_parent_path("/home/user", out, 4));
}

int main(void) {
    test_resolve_path();
    test_parent_path();
    test_cli_parse();
    printf("cli tests passed\n");
    return 0;
}
