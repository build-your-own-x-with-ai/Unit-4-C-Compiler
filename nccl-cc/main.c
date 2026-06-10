/*
 * main.c - nccl-cc compiler driver
 *
 * Usage: ./nccl-cc <source.c> > output.s
 */
#include "nccl_cc.h"

char *read_file(const char *path)
{
    FILE *fp = fopen(path, "r");
    if (!fp) {
        fprintf(stderr, "nccl-cc: cannot open '%s'\n", path);
        exit(1);
    }
    fseek(fp, 0, SEEK_END);
    long size = ftell(fp);
    fseek(fp, 0, SEEK_SET);
    char *buf = malloc(size + 1);
    fread(buf, 1, size, fp);
    buf[size] = '\0';
    fclose(fp);
    return buf;
}

int main(int argc, char *argv[])
{
    if (argc < 2) {
        fprintf(stderr, "Usage: nccl-cc [options] <source.c>\n");
        fprintf(stderr, "Options:\n");
        fprintf(stderr, "  -target=arm    Generate ARM assembly (default: RISC-V)\n");
        fprintf(stderr, "  -o FILE        Write output to FILE (default: stdout)\n");
        fprintf(stderr, "  -S             Compile only, do not assemble/link\n");
        fprintf(stderr, "  -E             Preprocess only, output to stdout\n");
        fprintf(stderr, "  -D NAME=VALUE  Define macro NAME as VALUE\n");
        fprintf(stderr, "  -D NAME        Define macro NAME as 1\n");
        return 1;
    }

    /* Parse command-line options */
    int use_arm = 0;
    int use_x86 = 0;
    int preprocess_only = 0;
    const char *source = NULL;
    const char *outfile = NULL;
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-target=arm") == 0) {
            use_arm = 1;
        } else if (strcmp(argv[i], "-target=x86") == 0) {
            use_x86 = 1;
        } else if (strcmp(argv[i], "-S") == 0) {
            ; /* compile-only mode (default behavior) */
        } else if (strcmp(argv[i], "-E") == 0) {
            preprocess_only = 1;
        } else if (strncmp(argv[i], "-D", 2) == 0) {
            /* -D NAME=VALUE or -DNAME=VALUE or -D NAME */
            char *def = argv[i] + 2;
            if (*def == '\0' && i + 1 < argc)
                def = argv[++i]; /* -D NAME form */
            /* split at '=' */
            char name[64] = {0};
            const char *value = NULL;
            char *eq = strchr(def, '=');
            if (eq) {
                int nlen = eq - def;
                if (nlen > 63) nlen = 63;
                strncpy(name, def, nlen);
                value = eq + 1;
            } else {
                strncpy(name, def, 63);
                value = "1";
            }
            preprocess_add_define(name, value);
        } else if (strcmp(argv[i], "-o") == 0 && i + 1 < argc) {
            outfile = argv[++i];
        } else {
            source = argv[i];
        }
    }

    if (!source) {
        fprintf(stderr, "nccl-cc: no input file\n");
        return 1;
    }

    /* Redirect stdout to output file if specified */
    if (outfile) {
        if (!freopen(outfile, "w", stdout)) {
            fprintf(stderr, "nccl-cc: cannot open '%s' for writing\n", outfile);
            return 1;
        }
    }

    /* Read source file */
    char *input = read_file(source);

    /* Stage 0: Preprocess (L92) */
    char *preprocessed = preprocess(input);

    /* -E: preprocess-only mode — output preprocessed text and exit */
    if (preprocess_only) {
        printf("%s", preprocessed);
        return 0;
    }

    /* Stage 1: Tokenize */
    Token *tokens = tokenize(preprocessed);

    /* Stage 2: Parse */
    Node *prog = parse(tokens);

    /* Stage 3: Code generation */
    if (use_x86)
        codegen_x86(prog);
    else if (use_arm)
        codegen_arm(prog);
    else
        codegen_rv(prog);

    return 0;
}
