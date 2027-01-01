#include "glot.h"
#include <tam.h>

#include <errno.h>
#include <fcntl.h>
#include <getopt.h>
#include <signal.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

static volatile sig_atomic_t interrupted;

static void on_signal(int signo)
{
    interrupted = signo;
}

static const char *names[] = {"docx", "pdf", "ppt", "pptx", "txt", "md", "html", "css"};

static Format format(const char *name)
{
    if (!name)
        return UNKNOWN;
    if (!strcasecmp(name, "text") || !strcasecmp(name, "plain"))
        return TEXT;
    if (!strcasecmp(name, "markdown"))
        return MARKDOWN;
    if (!strcasecmp(name, "htm"))
        return HTML;
    for (size_t i = 0; i < sizeof(names) / sizeof(*names); ++i)
        if (!strcasecmp(name, names[i]))
            return (Format)i;
    return UNKNOWN;
}

static Format detect(const Buffer *in)
{
    static const unsigned char cfb[] = {0xd0,0xcf,0x11,0xe0,0xa1,0xb1,0x1a,0xe1};
    if (in->len >= sizeof cfb && !memcmp(in->data, cfb, sizeof cfb))
        return PPT;
    if (in->len >= 4 && !memcmp(in->data, "PK\003\004", 4))
        return DOCX;
    for (size_t i = 0; i < 1024 && i + 5 <= in->len; ++i)
        if (!memcmp(in->data + i, "%PDF-", 5))
            return PDF;
    return UNKNOWN;
}

static void help(FILE *out)
{
    fputs("Usage: tam-glot [-f FORMAT] [-t FORMAT] [-o PATH] [OPTIONS] [INPUT]\n"
          "Read DOCX, PDF, legacy PowerPoint (.ppt), or PowerPoint Open XML (.pptx).\n"
          "Write txt, md, html, css, or pdf. Use - for stdin or stdout.\n"
          "Detect input by content and infer output from -o. Default to txt.\n"
          "Run without arguments at a terminal for the interactive prompt.\n"
          "  -f, --from FORMAT      Require a specific input format\n"
          "  -t, --to FORMAT        Set the output format\n"
          "  -o, --output PATH      Set the destination\n"
          "      --stylesheet NAME Link to a sibling CSS file in HTML\n"
          "      --strict           Fail when conversion reports loss\n"
          "      --force            Replace an existing destination\n"
          "      --list-formats     List input and output formats\n"
          "      --version          Print the program version\n"
          "  -h, --help             Show this help\n", out);
}

enum answer { ANSWER_OK, ANSWER_EOF, ANSWER_INTERRUPT, ANSWER_ERROR };

static enum answer ask_line(const char *label, char **line)
{
    if (interrupted)
        return ANSWER_INTERRUPT;
    fprintf(stderr, "%s", label);
    fflush(stderr);
    *line = NULL;
    size_t cap = 0;
    errno = 0;
    ssize_t count = getline(line, &cap, stdin);
    if (count < 0) {
        int saved = errno;
        free(*line);
        *line = NULL;
        if (interrupted || saved == EINTR)
            return ANSWER_INTERRUPT;
        if (ferror(stdin)) {
            fprintf(stderr, "tam-glot: cannot read terminal input: %s\n",
                    strerror(saved ? saved : EIO));
            return ANSWER_ERROR;
        }
        return ANSWER_EOF;
    }
    while (count > 0 &&
           ((*line)[count - 1] == '\n' || (*line)[count - 1] == '\r'))
        (*line)[--count] = 0;
    /* Ctrl+G then Enter, or ? alone, explains the questions. */
    if (strchr(*line, '\a') || strcmp(*line, "?") == 0) {
        free(*line);
        fputs("Guide: answer each question and press Enter.\n"
              "  Ctrl+D or Ctrl+C  stop without converting\n"
              "  ?                 show this again\n"
              "  tam-glot --help   formats and options\n", stderr);
        return ask_line(label, line);
    }
    return ANSWER_OK;
}

static int stop_answer(enum answer answer)
{
    if (answer == ANSWER_EOF || answer == ANSWER_INTERRUPT)
        fputc('\n', stderr);
    if (answer == ANSWER_INTERRUPT)
        return 128 + (interrupted ? interrupted : SIGINT);
    return answer == ANSWER_ERROR ? 2 : 0;
}

static bool same_file(const char *path, const struct stat *input)
{
    struct stat dest;
    return stat(path, &dest) == 0 && input->st_ino == dest.st_ino &&
           input->st_dev == dest.st_dev;
}

static bool readable_file(const char *path, struct stat *st)
{
    if (stat(path, st) < 0)
        return false;
    if (S_ISDIR(st->st_mode)) {
        errno = EISDIR;
        return false;
    }
    return access(path, R_OK) == 0;
}

static bool parent_writable(const char *path, struct stat *st)
{
    const char *slash = strrchr(path, '/');
    if (!slash)
        return stat(".", st) == 0 && S_ISDIR(st->st_mode) &&
               access(".", W_OK | X_OK) == 0;
    size_t len = (size_t)(slash - path);
    if (!len)
        return stat("/", st) == 0 && S_ISDIR(st->st_mode) &&
               access("/", W_OK | X_OK) == 0;
    char *parent = malloc(len + 1);
    if (!parent) {
        errno = ENOMEM;
        return false;
    }
    memcpy(parent, path, len);
    parent[len] = 0;
    bool ok = stat(parent, st) == 0 && S_ISDIR(st->st_mode) &&
              access(parent, W_OK | X_OK) == 0;
    int saved = errno;
    free(parent);
    errno = saved;
    return ok;
}

static bool output_format(Format type)
{
    return type == TEXT || type == MARKDOWN || type == HTML ||
           type == CSS || type == PDF;
}

static char *suggest_name(const char *input, Format type)
{
    const char *base = strrchr(input, '/');
    base = base ? base + 1 : input;
    const char *dot = strrchr(base, '.');
    size_t stem = dot && dot != base ? (size_t)(dot - input) : strlen(input);
    const char *suffix = dot && dot != base &&
                         !strcasecmp(dot + 1, names[type]) ? "-out" : "";
    size_t ext = strlen(names[type]);
    char *name = malloc(stem + strlen(suffix) + ext + 2);
    if (!name)
        return NULL;
    memcpy(name, input, stem);
    size_t at = stem;
    if (*suffix) {
        memcpy(name + at, suffix, strlen(suffix));
        at += strlen(suffix);
    }
    name[at++] = '.';
    memcpy(name + at, names[type], ext + 1);
    return name;
}

static int wizard(char **in, char **out, Format *to, bool *force, bool *ready)
{
    struct stat input;
    *ready = false;
    for (;;) {
        enum answer answer = ask_line("Input file: ", in);
        if (answer != ANSWER_OK)
            return stop_answer(answer);
        if (!**in) {
            fputs("Enter a file path.\n", stderr);
            continue;
        }
        if (!strcmp(*in, "-")) {
            fputs("Enter a file path, not '-'.\n", stderr);
            continue;
        }
        if (!readable_file(*in, &input)) {
            fprintf(stderr, "tam-glot: cannot read '%s': %s\n",
                    *in, strerror(errno));
            free(*in);
            *in = NULL;
            continue;
        }
        break;
    }
    for (;;) {
        fputs("1 Text  2 Markdown  3 HTML  4 CSS  5 PDF\n", stderr);
        char *choice = NULL;
        enum answer answer = ask_line("Output format [1]: ", &choice);
        if (answer != ANSWER_OK)
            return stop_answer(answer);
        static const Format menu[] = {TEXT, MARKDOWN, HTML, CSS, PDF};
        *to = !*choice ? TEXT :
              (choice[0] >= '1' && choice[0] <= '5' && !choice[1]) ?
              menu[choice[0] - '1'] : format(choice);
        free(choice);
        if (output_format(*to))
            break;
        fputs("Choose 1-5 or txt, md, html, css, pdf.\n", stderr);
    }
    char *suggestion = suggest_name(*in, *to);
    if (!suggestion) {
        fputs("tam-glot: out of memory\n", stderr);
        return 1;
    }
    for (;;) {
        fprintf(stderr, "Output file [%s]: ", suggestion);
        enum answer answer = ask_line("", out);
        if (answer != ANSWER_OK) {
            free(suggestion);
            return stop_answer(answer);
        }
        if (!**out) {
            free(*out);
            *out = strdup(suggestion);
            if (!*out) {
                free(suggestion);
                fputs("tam-glot: out of memory\n", stderr);
                return 1;
            }
        }
        if (!strcmp(*out, "-")) {
            if (*to == PDF && isatty(STDOUT_FILENO)) {
                fputs("Choose a file for binary PDF output.\n", stderr);
                free(*out);
                *out = NULL;
                continue;
            }
            break;
        }
        if (same_file(*out, &input)) {
            fputs("Output must differ from the input.\n", stderr);
            free(*out);
            *out = NULL;
            continue;
        }
        struct stat entry, dest;
        bool exists = lstat(*out, &entry) == 0;
        if (exists && stat(*out, &dest) == 0 && S_ISDIR(dest.st_mode)) {
            fputs("Output is a directory.\n", stderr);
            free(*out);
            *out = NULL;
            continue;
        }
        struct stat parent;
        if (!parent_writable(*out, &parent)) {
            fprintf(stderr, "tam-glot: cannot write '%s': %s\n",
                    *out, strerror(errno));
            free(*out);
            *out = NULL;
            continue;
        }
        bool replace = false;
        if (exists) {
            for (;;) {
                char *reply = NULL;
                enum answer confirm =
                    ask_line("Output file exists. Overwrite? [y/N]: ", &reply);
                if (confirm != ANSWER_OK) {
                    free(reply);
                    free(suggestion);
                    return stop_answer(confirm);
                }
                if (!*reply || !strcasecmp(reply, "n") ||
                    !strcasecmp(reply, "no")) {
                    free(reply);
                    break;
                }
                if (!strcasecmp(reply, "y") || !strcasecmp(reply, "yes")) {
                    free(reply);
                    replace = true;
                    break;
                }
                free(reply);
                fputs("Answer y or n.\n", stderr);
            }
            if (!replace) {
                free(*out);
                *out = NULL;
                continue;
            }
        }
        *force = replace;
        break;
    }
    free(suggestion);
    *ready = true;
    return 0;
}

static bool read_input(int fd, Buffer *b)
{
    unsigned char chunk[65536];
    while (!interrupted) {
        ssize_t n = read(fd, chunk, sizeof chunk);
        if (n == 0)
            return true;
        if (n < 0) {
            if (errno == EINTR)
                continue;
            return false;
        }
        if ((size_t)n > GLOT_LIMIT - b->len) {
            errno = EFBIG;
            return false;
        }
        if (!append(b, chunk, (size_t)n)) {
            errno = ENOMEM;
            return false;
        }
    }
    errno = EINTR;
    return false;
}

static bool output_file(FILE *stage, const char *path, bool force,
                        const struct stat *input)
{
    bool pipe = !strcmp(path, "-");
    int fd = STDOUT_FILENO;
    char *tmp = NULL;
    int saved = 0;
    if (!pipe) {
        if (same_file(path, input)) {
            errno = EINVAL;
            return false;
        }
        const char *slash = strrchr(path, '/');
        size_t parent = slash ? (size_t)(slash - path + 1) : 0;
        tmp = malloc(parent + sizeof ".tam-glot-XXXXXX");
        if (!tmp)
            return false;
        memcpy(tmp, path, parent);
        strcpy(tmp + parent, ".tam-glot-XXXXXX");
        fd = mkstemp(tmp);
        if (fd < 0) {
            free(tmp);
            return false;
        }
        mode_t mask = umask(0);
        umask(mask);
        if (fchmod(fd, (mode_t)(0666 & ~mask)) < 0) {
            saved = errno;
            close(fd);
            unlink(tmp);
            free(tmp);
            errno = saved;
            return false;
        }
    }
    rewind(stage);
    unsigned char buf[65536];
    bool ok = true;
    while (!interrupted) {
        size_t n = fread(buf, 1, sizeof buf, stage);
        if (!n)
            break;
        if (tam_write_all(fd, buf, n) < 0) {
            saved = errno;
            ok = false;
            break;
        }
    }
    if (ferror(stage)) {
        if (!saved)
            saved = EIO;
        ok = false;
    }
    if (interrupted) {
        if (!saved)
            saved = EINTR;
        ok = false;
    }
    if (!pipe) {
        if (close(fd) < 0) {
            if (!saved)
                saved = errno;
            ok = false;
        }
        if (ok && same_file(path, input)) {
            saved = EINVAL;
            ok = false;
        }
        if (ok) {
            int published = force ? rename(tmp, path) : link(tmp, path);
            if (published != 0) {
                saved = errno;
                ok = false;
            }
        }
        unlink(tmp);
        free(tmp);
        errno = saved ? saved : (ok ? 0 : EIO);
    } else if (!ok) {
        errno = saved ? saved : EIO;
    }
    return ok;
}

static int convert(const char *source, const char *dest, Format from, Format to,
                   bool strict, bool force, const char *stylesheet)
{
    bool input_pipe = !strcmp(source, "-");
    int in = input_pipe ? STDIN_FILENO : open(source, O_RDONLY | O_CLOEXEC);
    struct stat info;
    Buffer bytes = {0};
    Document doc = {0};
    FILE *stage = NULL;
    int status = 1;
    if (in < 0 || fstat(in, &info) < 0 || !read_input(in, &bytes)) {
        if (!interrupted)
            fprintf(stderr, "tam-glot: cannot read input: %s\n",
                    strerror(errno));
        goto done;
    }
    Format actual = detect(&bytes);
    if (actual != DOCX && from != UNKNOWN && from != actual) {
        failure(&doc, "input does not match the selected format");
        goto done;
    }
    bool copy = actual == PDF && to == PDF;
    bool ok;
    switch (actual) {
    case DOCX: ok = read_office(&doc, &bytes, from); break;
    case PPT: ok = read_ppt(&doc, &bytes); break;
    case PDF: ok = read_pdf(&doc, &bytes, copy); break;
    default: ok = failure(&doc, "unrecognized input format"); break;
    }
    if (!ok)
        goto done;
    stage = tmpfile();
    if (!stage) {
        failure(&doc, "cannot create temporary output");
        goto done;
    }
    ok = copy ? fwrite(bytes.data, 1, bytes.len, stage) == bytes.len :
                render(&doc, to, stage, stylesheet);
    if (!ok || fflush(stage) || ferror(stage)) {
        if (!interrupted)
            failure(&doc, "cannot render output");
        goto done;
    }
    if (strict && doc.warnings) {
        status = 3;
        failure(&doc, "conversion rejected by --strict");
        goto done;
    }
    if (!output_file(stage, dest, force, &info)) {
        if (!interrupted) {
            int saved = errno;
            if (saved == EEXIST)
                fputs("tam-glot: destination exists; use --force\n", stderr);
            else if (saved == EINVAL)
                fputs("tam-glot: output must differ from the input\n", stderr);
            else
                fprintf(stderr, "tam-glot: cannot publish output: %s\n",
                        strerror(saved));
        }
        goto done;
    }
    status = 0;
done:
    if (doc.fatal && !interrupted)
        fprintf(stderr, "tam-glot: %s\n", doc.error);
    if (in >= 0 && !input_pipe)
        close(in);
    if (stage)
        fclose(stage);
    doc_free(&doc);
    free(bytes.data);
    return interrupted ? 128 + interrupted : status;
}

int main(int argc, char **argv)
{
    static const struct option opts[] = {
        {"from", required_argument, NULL, 'f'},
        {"to", required_argument, NULL, 't'},
        {"output", required_argument, NULL, 'o'},
        {"strict", no_argument, NULL, 's'},
        {"force", no_argument, NULL, 'F'},
        {"stylesheet", required_argument, NULL, 'S'},
        {"list-formats", no_argument, NULL, 'l'},
        {"version", no_argument, NULL, 'v'},
        {"help", no_argument, NULL, 'h'}, {0}
    };
    struct sigaction action = {.sa_handler = on_signal};
    sigemptyset(&action.sa_mask);
    sigaction(SIGINT, &action, NULL);
    sigaction(SIGTERM, &action, NULL);
    sigaction(SIGHUP, &action, NULL);
    signal(SIGPIPE, SIG_IGN);

    Format from = UNKNOWN, to = UNKNOWN;
    const char *dest = "-", *stylesheet = NULL;
    bool force = false, strict = false;
    int option;
    while ((option = getopt_long(argc, argv, "f:t:o:h", opts, NULL)) != -1) {
        switch (option) {
        case 'f': from = format(optarg); if (from > PPTX) goto usage; break;
        case 't': to = format(optarg); if (to == DOCX || to == PPT || to == PPTX || to == UNKNOWN) goto usage; break;
        case 'o': dest = optarg; break;
        case 's': strict = true; break;
        case 'F': force = true; break;
        case 'S': stylesheet = optarg; break;
        case 'l': puts("Input: docx pdf ppt pptx\nOutput: txt md html css pdf"); return 0;
        case 'v': puts("tam-glot " GLOT_VERSION); return 0;
        case 'h': help(stdout); return 0;
        default: goto usage;
        }
    }
    if (argc - optind > 1)
        goto usage;
    if (argc == 1 && isatty(0) && isatty(1) && isatty(2)) {
        char *input = NULL, *output = NULL;
        bool ready = false;
        int status = wizard(&input, &output, &to, &force, &ready);
        if (!status && ready)
            status = convert(input, output, from, to, strict, force, NULL);
        free(input);
        free(output);
        return interrupted ? 128 + interrupted : status;
    }
    const char *input = optind < argc ? argv[optind] : "-";
    if (!strcmp(input, "-") && isatty(0))
        goto usage;
    if (to == UNKNOWN && strcmp(dest, "-")) {
        const char *suffix = strrchr(dest, '.');
        if (!suffix || (to = format(suffix + 1)) == UNKNOWN || to == DOCX || to == PPT || to == PPTX)
            goto usage;
    }
    if (to == UNKNOWN)
        to = TEXT;
    if (stylesheet && (to != HTML || !*stylesheet ||
        strspn(stylesheet, "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_.") != strlen(stylesheet) ||
        format(strrchr(stylesheet, '.') ? strrchr(stylesheet, '.') + 1 : NULL) != CSS))
        goto usage;
    if (to == PDF && !strcmp(dest, "-") && isatty(1))
        goto usage;
    return convert(input, dest, from, to, strict, force, stylesheet);
usage:
    help(stderr);
    return 2;
}
