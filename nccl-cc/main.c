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

static void usage(void)
{
    fprintf(stderr, "Usage: nccl-cc [options] <source.c>\n");
    fprintf(stderr, "Targets:\n");
    fprintf(stderr, "  -target=rv32       RISC-V 32-bit assembly (default)\n");
    fprintf(stderr, "  -target=arm        ARM (ARMv7) assembly\n");
    fprintf(stderr, "  -target=a64        AArch64 (ARM64) assembly, ELF/Linux\n");
    fprintf(stderr, "  -target=x64        x86-64 assembly for the host OS\n");
    fprintf(stderr, "  -target=x86        alias of -target=x64 (legacy name)\n");
    fprintf(stderr, "  -target=x86-mac    x86-64, force Mach-O (macOS) syntax\n");
    fprintf(stderr, "  -target=x86-linux  x86-64, force ELF (Linux) syntax\n");
    fprintf(stderr, "Options:\n");
    fprintf(stderr, "  -o FILE            Write output to FILE (default: stdout)\n");
    fprintf(stderr, "  -E                 Preprocess only\n");
    fprintf(stderr, "  -D NAME[=VALUE]    Define macro (default value 1)\n");
    fprintf(stderr, "Developer tools:\n");
    fprintf(stderr, "  -dump-tokens       Print the token stream and exit\n");
    fprintf(stderr, "  -dump-ast          Print the typed AST and exit\n");
}

enum Target { TGT_RV32, TGT_ARM32, TGT_A64, TGT_X64 };

int main(int argc, char *argv[])
{
    if (argc < 2) {
        usage();
        return 1;
    }

    /* Parse command-line options */
    enum Target target = TGT_RV32;
    int preprocess_only = 0;
    int want_tokens = 0;
    int want_ast = 0;
    const char *source = NULL;
    const char *outfile = NULL;
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-target=rv32") == 0) {
            target = TGT_RV32;
        } else if (strcmp(argv[i], "-target=arm") == 0) {
            target = TGT_ARM32;
        } else if (strcmp(argv[i], "-target=a64") == 0 ||
                   strcmp(argv[i], "-target=aarch64") == 0) {
            target = TGT_A64;
        } else if (strcmp(argv[i], "-target=x86") == 0 ||
                   strcmp(argv[i], "-target=x64") == 0) {
            target = TGT_X64;
        } else if (strcmp(argv[i], "-target=x86-mac") == 0) {
            target = TGT_X64;
            x86_macos = 1;
        } else if (strcmp(argv[i], "-target=x86-linux") == 0) {
            target = TGT_X64;
            x86_macos = 0;
        } else if (strcmp(argv[i], "-dump-tokens") == 0) {
            want_tokens = 1;
        } else if (strcmp(argv[i], "-dump-ast") == 0) {
            want_ast = 1;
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
        } else if (argv[i][0] == '-') {
            fprintf(stderr, "nccl-cc: unknown option '%s'\n\n", argv[i]);
            usage();
            return 1;
        } else {
            source = argv[i];
        }
    }

    if (!source) {
        fprintf(stderr, "nccl-cc: no input file\n");
        return 1;
    }

    /* L95: pick the target data model BEFORE parsing.
     * sizeof, struct layout and stack offsets are computed at parse
     * time, so the pointer size must be known up front — this is why
     * a cross compiler selects its target first. */
    if (target == TGT_X64 || target == TGT_A64)
        target_ptr_size = 8; /* LP64 (x86-64 / AArch64) */
    else
        target_ptr_size = 4; /* ILP32 (RV32 / ARM32) */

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

    if (want_tokens) {
        dump_tokens(tokens);
        return 0;
    }

    /* Stage 2: Parse */
    Node *prog = parse(tokens);

    /* Stage 2.5: annotate AST with types (L95) */
    add_type(prog);

    if (want_ast) {
        dump_ast(prog);
        return 0;
    }

    /* Stage 3: Code generation */
    switch (target) {
    case TGT_X64:   codegen_x86(prog); break;
    case TGT_A64:   codegen_a64(prog); break;
    case TGT_ARM32: codegen_arm(prog); break;
    default:        codegen_rv(prog);  break;
    }

    return 0;
}
