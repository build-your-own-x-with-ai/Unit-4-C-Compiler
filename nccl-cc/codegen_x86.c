/*
 * codegen_x86.c - x86-64 code generator for nccl-cc
 *
 * Third backend: generates x86-64 assembly (AT&T syntax, System V ABI).
 * Cross-platform: works on both Linux and macOS (Intel).
 * Link with: cc output.s -o output (uses libc, no -nostdlib needed).
 *
 * Key differences from RISC-V:
 *   a0       →  %rax (return value / accumulator)
 *   push/pop →  native push/pop instructions
 *   s0(fp)   →  %rbp (frame pointer)
 *   sp       →  %rsp (stack pointer)
 *   call     →  call (same!)
 *   ret      →  ret (same!)
 *   params   →  %rdi, %rsi, %rdx, %rcx, %r8, %r9
 */
#include "nccl_cc.h"

/* Platform-specific assembly directives:
 * macOS: C symbols have '_' prefix, uses .const and .asciz
 * Linux: no prefix, uses .section .rodata and .string */
#ifdef __APPLE__
#define SYM_PREFIX "_"
#define RODATA_DIRECTIVE ".const"
#define STR_DIRECTIVE ".asciz"
#else
#define SYM_PREFIX ""
#define RODATA_DIRECTIVE ".section .rodata"
#define STR_DIRECTIVE ".string"
#endif

static int label_count = 0;
static const char *cur_fn_name;
static int cur_fn_stack;

/* break/continue loop context stack */
#define MAX_LOOP_DEPTH 32
static int loop_break_labels[MAX_LOOP_DEPTH];
static int loop_cont_labels[MAX_LOOP_DEPTH];
static int loop_depth = 0;

/* string literal storage */
#define MAX_STRINGS 256
static struct { int id; char *val; } x86_strings[MAX_STRINGS];
static int x86_nstrings = 0;

static void push(void)
{
    printf("    pushq %%rax\n");
}

static void pop(const char *reg)
{
    printf("    popq %s\n", reg);
}

/* forward declarations */
static void gen_expr_x86(Node *node);
static void gen_stmt_x86(Node *node);

/* generate address of lvalue into %rax */
static void gen_addr_x86(Node *node)
{
    if (node->kind == ND_VAR) {
        if (node->var->is_global)
            printf("    leaq %s(%%rip), %%rax\n", node->var->name);
        else
            printf("    leaq -%d(%%rbp), %%rax\n", node->var->offset);
        return;
    }
    if (node->kind == ND_DEREF) {
        gen_expr_x86(node->lhs);
        return;
    }
    fprintf(stderr, "x86 codegen: not an lvalue (kind=%d)\n", node->kind);
    exit(1);
}

static void gen_expr_x86(Node *node)
{
    if (!node) return;

    if (node->kind == ND_NUM) {
        printf("    movl $%d, %%eax\n", node->val);
        return;
    }

    /* variable load */
    if (node->kind == ND_VAR) {
        gen_addr_x86(node);
        if (node->var && node->var->ty && node->var->ty->kind == TY_ARRAY)
            return;
        if (node->var && node->var->ty && node->var->ty->kind == TY_CHAR)
            printf("    movsbl (%%rax), %%eax\n");
        else
            printf("    movl (%%rax), %%eax\n");
        return;
    }

    /* string literal */
    if (node->kind == ND_STR) {
        printf("    leaq .L_str_%d(%%rip), %%rax\n", node->str_id);
        if (x86_nstrings < MAX_STRINGS) {
            x86_strings[x86_nstrings].id = node->str_id;
            x86_strings[x86_nstrings].val = node->str_val;
            x86_nstrings++;
        }
        return;
    }

    /* ternary ? : */
    if (node->kind == ND_COND) {
        int lbl = label_count++;
        gen_expr_x86(node->cond);
        printf("    testl %%eax, %%eax\n");
        printf("    je .LX_tern_f_%d\n", lbl);
        gen_expr_x86(node->cond_true);
        printf("    jmp .LX_tern_end_%d\n", lbl);
        printf(".LX_tern_f_%d:\n", lbl);
        gen_expr_x86(node->cond_false);
        printf(".LX_tern_end_%d:\n", lbl);
        return;
    }

    /* comma operator */
    if (node->kind == ND_COMMA) {
        gen_expr_x86(node->lhs);
        gen_expr_x86(node->rhs);
        return;
    }

    /* struct member access */
    if (node->kind == ND_MEMBER) {
        gen_addr_x86(node->lhs);
        if (node->lhs->var && node->lhs->var->ty &&
            node->lhs->var->ty->kind == TY_STRUCT) {
            for (Member *m = node->lhs->var->ty->members; m; m = m->next) {
                if (strcmp(m->name, node->name) == 0) {
                    if (m->offset)
                        printf("    addq $%d, %%rax\n", m->offset);
                    break;
                }
            }
        }
        printf("    movl (%%rax), %%eax\n");
        return;
    }

    /* assignment */
    if (node->kind == ND_ASSIGN) {
        gen_addr_x86(node->lhs);
        push();
        gen_expr_x86(node->rhs);
        pop("%rcx");
        if (node->lhs->var && node->lhs->var->ty &&
            node->lhs->var->ty->kind == TY_CHAR)
            printf("    movb %%al, (%%rcx)\n");
        else
            printf("    movl %%eax, (%%rcx)\n");
        return;
    }

    /* variable declaration with initializer */
    if (node->kind == ND_VAR_DECL) {
        if (node->lhs) {
            gen_expr_x86(node->lhs);
            printf("    movl %%eax, -%d(%%rbp)\n", node->var->offset);
        }
        return;
    }

    /* address-of */
    if (node->kind == ND_ADDR) {
        gen_addr_x86(node->lhs);
        return;
    }

    /* dereference */
    if (node->kind == ND_DEREF) {
        gen_expr_x86(node->lhs);
        printf("    movl (%%rax), %%eax\n");
        return;
    }

    /* type cast */
    if (node->kind == ND_CAST) {
        gen_expr_x86(node->lhs);
        if (node->var && node->var->ty && node->var->ty->kind == TY_CHAR)
            printf("    movsbl %%al, %%eax\n");
        return;
    }

    /* function call */
    if (node->kind == ND_CALL) {
        int nargs = 0;
        for (Node *arg = node->args; arg; arg = arg->next) {
            gen_expr_x86(arg);
            push();
            nargs++;
        }
        /* pop args into parameter registers (reverse order) */
        static const char *areg[] = {"%rdi","%rsi","%rdx","%rcx","%r8","%r9"};
        for (int i = nargs - 1; i >= 0; i--) {
            if (i < 6) pop(areg[i]);
            else pop("%r10");
        }
        /* align stack to 16 bytes before call */
        printf("    movq %%rsp, %%r10\n");
        printf("    andq $-16, %%rsp\n");
        printf("    pushq %%r10\n");
        printf("    call %s%s\n", SYM_PREFIX, node->name);
        printf("    popq %%rsp\n");
        return;
    }

    /* unary operators */
    if (node->kind == ND_NEG) {
        gen_expr_x86(node->lhs);
        printf("    negl %%eax\n");
        return;
    }
    if (node->kind == ND_NOT) {
        gen_expr_x86(node->lhs);
        printf("    testl %%eax, %%eax\n");
        printf("    sete %%al\n");
        printf("    movzbl %%al, %%eax\n");
        return;
    }
    if (node->kind == ND_BITNOT) {
        gen_expr_x86(node->lhs);
        printf("    notl %%eax\n");
        return;
    }

    /* short-circuit && */
    if (node->kind == ND_AND) {
        int lbl = label_count++;
        gen_expr_x86(node->lhs);
        printf("    testl %%eax, %%eax\n");
        printf("    je .LX_false_%d\n", lbl);
        gen_expr_x86(node->rhs);
        printf("    testl %%eax, %%eax\n");
        printf("    setne %%al\n");
        printf("    movzbl %%al, %%eax\n");
        printf("    jmp .LX_end_%d\n", lbl);
        printf(".LX_false_%d:\n", lbl);
        printf("    movl $0, %%eax\n");
        printf(".LX_end_%d:\n", lbl);
        return;
    }

    /* short-circuit || */
    if (node->kind == ND_OR) {
        int lbl = label_count++;
        gen_expr_x86(node->lhs);
        printf("    testl %%eax, %%eax\n");
        printf("    jne .LX_true_%d\n", lbl);
        gen_expr_x86(node->rhs);
        printf("    testl %%eax, %%eax\n");
        printf("    setne %%al\n");
        printf("    movzbl %%al, %%eax\n");
        printf("    jmp .LX_end_%d\n", lbl);
        printf(".LX_true_%d:\n", lbl);
        printf("    movl $1, %%eax\n");
        printf(".LX_end_%d:\n", lbl);
        return;
    }

    /* binary operators: push rhs, compute lhs, pop rcx */
    gen_expr_x86(node->rhs);
    push();
    gen_expr_x86(node->lhs);
    pop("%rcx");

    switch (node->kind) {
    case ND_ADD:
        printf("    movslq %%ecx, %%rcx\n");
        printf("    addq %%rcx, %%rax\n");
        break;
    case ND_SUB:
        printf("    movslq %%ecx, %%rcx\n");
        printf("    subq %%rcx, %%rax\n");
        break;
    case ND_MUL: printf("    imull %%ecx, %%eax\n"); break;
    case ND_DIV:
        printf("    cltd\n");
        printf("    idivl %%ecx\n");
        break;
    case ND_MOD:
        printf("    cltd\n");
        printf("    idivl %%ecx\n");
        printf("    movl %%edx, %%eax\n");
        break;
    case ND_BITAND: printf("    andl %%ecx, %%eax\n"); break;
    case ND_BITOR:  printf("    orl %%ecx, %%eax\n"); break;
    case ND_BITXOR: printf("    xorl %%ecx, %%eax\n"); break;
    case ND_SHL:
        printf("    movl %%ecx, %%ecx\n"); /* ensure ecx is count */
        printf("    shll %%cl, %%eax\n");
        break;
    case ND_SHR:
        printf("    movl %%ecx, %%ecx\n");
        printf("    sarl %%cl, %%eax\n");
        break;
    case ND_EQ:
        printf("    cmpl %%ecx, %%eax\n");
        printf("    sete %%al\n");
        printf("    movzbl %%al, %%eax\n");
        break;
    case ND_NE:
        printf("    cmpl %%ecx, %%eax\n");
        printf("    setne %%al\n");
        printf("    movzbl %%al, %%eax\n");
        break;
    case ND_LT:
        printf("    cmpl %%ecx, %%eax\n");
        printf("    setl %%al\n");
        printf("    movzbl %%al, %%eax\n");
        break;
    case ND_LE:
        printf("    cmpl %%ecx, %%eax\n");
        printf("    setle %%al\n");
        printf("    movzbl %%al, %%eax\n");
        break;
    case ND_GT:
        printf("    cmpl %%ecx, %%eax\n");
        printf("    setg %%al\n");
        printf("    movzbl %%al, %%eax\n");
        break;
    case ND_GE:
        printf("    cmpl %%ecx, %%eax\n");
        printf("    setge %%al\n");
        printf("    movzbl %%al, %%eax\n");
        break;
    default:
        fprintf(stderr, "x86 codegen: unexpected binary op %d\n", node->kind);
        exit(1);
    }
}

static void gen_stmt_x86(Node *node)
{
    if (!node) return;

    switch (node->kind) {
    case ND_RETURN:
        if (node->lhs) gen_expr_x86(node->lhs);
        printf("    jmp .LX_return_%s\n", cur_fn_name);
        return;

    case ND_IF: {
        int lbl = label_count++;
        gen_expr_x86(node->cond);
        printf("    testl %%eax, %%eax\n");
        printf("    je .LX_else_%d\n", lbl);
        gen_stmt_x86(node->then);
        printf("    jmp .LX_endif_%d\n", lbl);
        printf(".LX_else_%d:\n", lbl);
        if (node->els) gen_stmt_x86(node->els);
        printf(".LX_endif_%d:\n", lbl);
        return;
    }

    case ND_WHILE: {
        int lbl = label_count++;
        loop_break_labels[loop_depth] = lbl;
        loop_cont_labels[loop_depth] = lbl;
        loop_depth++;
        printf(".LX_while_%d:\n", lbl);
        printf(".LX_cont_%d:\n", lbl);
        gen_expr_x86(node->cond);
        printf("    testl %%eax, %%eax\n");
        printf("    je .LX_wend_%d\n", lbl);
        gen_stmt_x86(node->body);
        printf("    jmp .LX_while_%d\n", lbl);
        printf(".LX_wend_%d:\n", lbl);
        printf(".LX_brk_%d:\n", lbl);
        loop_depth--;
        return;
    }

    case ND_FOR: {
        int lbl = label_count++;
        int cont_lbl = label_count++;
        loop_break_labels[loop_depth] = lbl;
        loop_cont_labels[loop_depth] = cont_lbl;
        loop_depth++;
        if (node->init) gen_stmt_x86(node->init);
        printf(".LX_for_%d:\n", lbl);
        if (node->cond) {
            gen_expr_x86(node->cond);
            printf("    testl %%eax, %%eax\n");
            printf("    je .LX_fend_%d\n", lbl);
        }
        gen_stmt_x86(node->body);
        printf(".LX_cont_%d:\n", cont_lbl);
        if (node->inc) gen_expr_x86(node->inc);
        printf("    jmp .LX_for_%d\n", lbl);
        printf(".LX_fend_%d:\n", lbl);
        printf(".LX_brk_%d:\n", lbl);
        loop_depth--;
        return;
    }

    case ND_DOWHILE: {
        int lbl = label_count++;
        loop_break_labels[loop_depth] = lbl;
        loop_cont_labels[loop_depth] = lbl;
        loop_depth++;
        printf(".LX_do_%d:\n", lbl);
        printf(".LX_cont_%d:\n", lbl);
        gen_stmt_x86(node->body);
        gen_expr_x86(node->cond);
        printf("    testl %%eax, %%eax\n");
        printf("    jne .LX_do_%d\n", lbl);
        printf(".LX_brk_%d:\n", lbl);
        loop_depth--;
        return;
    }

    case ND_SWITCH: {
        int lbl = label_count++;
        loop_break_labels[loop_depth] = lbl;
        loop_depth++;
        gen_expr_x86(node->cond);
        int case_num = 0;
        for (Node *c = node->cases; c; c = c->next, case_num++) {
            if (c->kind == ND_CASE) {
                printf("    cmpl $%d, %%eax\n", c->case_val);
                printf("    je .LX_case_%d_%d\n", lbl, case_num);
            }
        }
        int def_num = -1;
        case_num = 0;
        for (Node *c = node->cases; c; c = c->next, case_num++)
            if (c->kind == ND_DEFAULT) def_num = case_num;
        if (def_num >= 0)
            printf("    jmp .LX_case_%d_%d\n", lbl, def_num);
        else
            printf("    jmp .LX_brk_%d\n", lbl);
        case_num = 0;
        for (Node *c = node->cases; c; c = c->next, case_num++) {
            printf(".LX_case_%d_%d:\n", lbl, case_num);
            gen_stmt_x86(c->body);
        }
        printf(".LX_brk_%d:\n", lbl);
        loop_depth--;
        return;
    }

    case ND_BREAK:
        if (loop_depth > 0)
            printf("    jmp .LX_brk_%d\n", loop_break_labels[loop_depth - 1]);
        return;

    case ND_CONTINUE:
        if (loop_depth > 0)
            printf("    jmp .LX_cont_%d\n", loop_cont_labels[loop_depth - 1]);
        return;

    case ND_BLOCK:
        for (Node *s = node->body; s; s = s->next)
            gen_stmt_x86(s);
        return;

    case ND_EXPR_STMT:
        gen_expr_x86(node->lhs);
        return;

    case ND_VAR_DECL:
        gen_expr_x86(node);
        return;

    default:
        fprintf(stderr, "x86 codegen: unexpected stmt %d\n", node->kind);
        exit(1);
    }
}

static void gen_function_x86(Node *fn)
{
    if (fn->kind != ND_FUNC) return;

    cur_fn_name = fn->name;
    cur_fn_stack = (fn->stack_size + 15) & ~15; /* align to 16 */

    printf("\n.globl %s%s\n", SYM_PREFIX, fn->name);
    printf("%s%s:\n", SYM_PREFIX, fn->name);

    /* prologue */
    printf("    pushq %%rbp\n");
    printf("    movq %%rsp, %%rbp\n");
    printf("    subq $%d, %%rsp\n", cur_fn_stack);

    /* store parameters to stack */
    static const char *preg[] = {"%edi","%esi","%edx","%ecx","%r8d","%r9d"};
    int i = 0;
    for (Node *p = fn->params; p && i < 6; p = p->next, i++) {
        if (p->var)
            printf("    movl %s, -%d(%%rbp)\n", preg[i], p->var->offset);
    }

    /* generate body */
    gen_stmt_x86(fn->body);

    /* epilogue */
    printf(".LX_return_%s:\n", fn->name);
    printf("    leave\n");
    printf("    ret\n");
}

void codegen_x86(Node *prog)
{
    x86_nstrings = 0;

    /* .data section for global variables */
    int has_data = 0;
    for (Var *v = globals; v; v = v->next) {
        if (!has_data) { printf(".data\n"); has_data = 1; }
        printf(".globl %s%s\n", SYM_PREFIX, v->name);
        printf("%s%s:\n", SYM_PREFIX, v->name);
        if (v->ty && v->ty->kind == TY_ARRAY)
            printf("    .zero %d\n", v->ty->size);
        else
            printf("    .long %d\n", v->init_val);
    }

    /* .text section */
    printf("\n.text\n");
    for (Node *fn = prog->body; fn; fn = fn->next)
        gen_function_x86(fn);

    /* .rodata section for string literals */
    if (x86_nstrings > 0) {
        printf("\n%s\n", RODATA_DIRECTIVE);
        for (int i = 0; i < x86_nstrings; i++) {
            printf(".L_str_%d:\n", x86_strings[i].id);
            printf("    %s \"%s\"\n", STR_DIRECTIVE, x86_strings[i].val);
        }
    }
}
