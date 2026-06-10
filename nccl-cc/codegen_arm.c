/*
 * codegen_arm.c - ARM (ARMv7) code generator for nccl-cc
 *
 * Lesson 94: ARM backend — same AST, different target.
 * Generates ARMv7 assembly (compatible with qemu-arm).
 *
 * RISC-V vs ARM mapping:
 *   a0-a7  →  r0-r7 (arguments)
 *   sp     →  sp (r13)
 *   ra     →  lr (r14)
 *   s0     →  fp (r11, frame pointer)
 *   ret    →  bx lr
 *   call   →  bl
 *   li     →  mov / ldr =imm
 *   lw/sw  →  ldr/str
 *   lb/sb  →  ldrb/strb
 *   beqz   →  cmp + beq
 */
#include "nccl_cc.h"

static int label_count = 0;
static const char *cur_fn_name;
static int cur_fn_stack;

/* break/continue loop context stack (mirrors codegen_rv.c) */
#define MAX_LOOP_DEPTH 32
static int loop_break_labels[MAX_LOOP_DEPTH];
static int loop_cont_labels[MAX_LOOP_DEPTH];
static int loop_depth = 0;

/* string literal storage for .rodata emission */
#define MAX_STRINGS 256
static struct { int id; char *val; } arm_strings[MAX_STRINGS];
static int arm_nstrings = 0;

static void push_arm(void)
{
    printf("    sub sp, sp, #4\n");
    printf("    str r0, [sp]\n");
}

static void pop_arm(const char *reg)
{
    printf("    ldr %s, [sp]\n", reg);
    printf("    add sp, sp, #4\n");
}

static void gen_expr_arm(Node *node);
static void gen_stmt_arm(Node *node);

static void gen_addr_arm(Node *node)
{
    if (node->kind == ND_VAR) {
        if (node->var->is_global)
            printf("    ldr r0, =%s\n", node->var->name);
        else
            printf("    sub r0, fp, #%d\n", node->var->offset);
        return;
    }
    if (node->kind == ND_DEREF) {
        gen_expr_arm(node->lhs);
        return;
    }
    fprintf(stderr, "arm codegen: not an lvalue\n");
    exit(1);
}

static void gen_expr_arm(Node *node)
{
    if (!node) return;

    if (node->kind == ND_NUM) {
        printf("    ldr r0, =%d\n", node->val);
        return;
    }

    /* variable load: char uses ldrb, array returns address */
    if (node->kind == ND_VAR) {
        gen_addr_arm(node);
        if (node->var && node->var->ty && node->var->ty->kind == TY_ARRAY)
            return;
        if (node->var && node->var->ty && node->var->ty->kind == TY_CHAR)
            printf("    ldrb r0, [r0]\n");
        else
            printf("    ldr r0, [r0]\n");
        return;
    }

    /* string literal: load address from .rodata label */
    if (node->kind == ND_STR) {
        printf("    ldr r0, =.LA_str_%d\n", node->str_id);
        if (arm_nstrings < MAX_STRINGS) {
            arm_strings[arm_nstrings].id = node->str_id;
            arm_strings[arm_nstrings].val = node->str_val;
            arm_nstrings++;
        }
        return;
    }

    /* ternary ? : operator */
    if (node->kind == ND_COND) {
        int lbl = label_count++;
        gen_expr_arm(node->cond);
        printf("    cmp r0, #0\n");
        printf("    beq .LA_tern_f_%d\n", lbl);
        gen_expr_arm(node->cond_true);
        printf("    b .LA_tern_end_%d\n", lbl);
        printf(".LA_tern_f_%d:\n", lbl);
        gen_expr_arm(node->cond_false);
        printf(".LA_tern_end_%d:\n", lbl);
        return;
    }

    /* comma operator: evaluate both, return right */
    if (node->kind == ND_COMMA) {
        gen_expr_arm(node->lhs);
        gen_expr_arm(node->rhs);
        return;
    }

    /* struct member access */
    if (node->kind == ND_MEMBER) {
        gen_addr_arm(node->lhs);
        if (node->lhs->var && node->lhs->var->ty &&
            node->lhs->var->ty->kind == TY_STRUCT) {
            for (Member *m = node->lhs->var->ty->members; m; m = m->next) {
                if (strcmp(m->name, node->name) == 0) {
                    if (m->offset)
                        printf("    add r0, r0, #%d\n", m->offset);
                    break;
                }
            }
        }
        printf("    ldr r0, [r0]\n");
        return;
    }

    /* assignment: char uses strb */
    if (node->kind == ND_ASSIGN) {
        gen_addr_arm(node->lhs);
        push_arm();
        gen_expr_arm(node->rhs);
        pop_arm("r1");
        if (node->lhs->var && node->lhs->var->ty &&
            node->lhs->var->ty->kind == TY_CHAR)
            printf("    strb r0, [r1]\n");
        else
            printf("    str r0, [r1]\n");
        return;
    }

    /* variable declaration with initializer */
    if (node->kind == ND_VAR_DECL) {
        if (node->lhs) {
            gen_expr_arm(node->lhs);
            printf("    str r0, [fp, #-%d]\n", node->var->offset);
        }
        return;
    }

    /* address-of */
    if (node->kind == ND_ADDR) {
        gen_addr_arm(node->lhs);
        return;
    }

    /* dereference */
    if (node->kind == ND_DEREF) {
        gen_expr_arm(node->lhs);
        printf("    ldr r0, [r0]\n");
        return;
    }

    /* type cast (ND_CAST): evaluate inner expression, truncate if needed */
    if (node->kind == ND_CAST) {
        gen_expr_arm(node->lhs);
        /* if casting to char, mask to 8 bits */
        if (node->var && node->var->ty && node->var->ty->kind == TY_CHAR)
            printf("    and r0, r0, #0xff\n");
        return;
    }

    /* function call */
    if (node->kind == ND_CALL) {
        int nargs = 0;
        for (Node *arg = node->args; arg; arg = arg->next) {
            gen_expr_arm(arg);
            push_arm();
            nargs++;
        }
        static const char *areg[] = {"r0","r1","r2","r3"};
        for (int i = nargs - 1; i >= 0; i--) {
            if (i < 4) pop_arm(areg[i]);
            else pop_arm("r4");
        }
        printf("    bl %s\n", node->name);
        return;
    }

    /* unary operators */
    if (node->kind == ND_NEG) {
        gen_expr_arm(node->lhs);
        printf("    rsb r0, r0, #0\n");
        return;
    }
    if (node->kind == ND_NOT) {
        gen_expr_arm(node->lhs);
        printf("    cmp r0, #0\n");
        printf("    moveq r0, #1\n");
        printf("    movne r0, #0\n");
        return;
    }
    if (node->kind == ND_BITNOT) {
        gen_expr_arm(node->lhs);
        printf("    mvn r0, r0\n");
        return;
    }

    /* short-circuit && */
    if (node->kind == ND_AND) {
        int lbl = label_count++;
        gen_expr_arm(node->lhs);
        printf("    cmp r0, #0\n");
        printf("    beq .LA_false_%d\n", lbl);
        gen_expr_arm(node->rhs);
        printf("    cmp r0, #0\n");
        printf("    movne r0, #1\n");
        printf("    b .LA_end_%d\n", lbl);
        printf(".LA_false_%d:\n", lbl);
        printf("    mov r0, #0\n");
        printf(".LA_end_%d:\n", lbl);
        return;
    }

    /* short-circuit || */
    if (node->kind == ND_OR) {
        int lbl = label_count++;
        gen_expr_arm(node->lhs);
        printf("    cmp r0, #0\n");
        printf("    bne .LA_true_%d\n", lbl);
        gen_expr_arm(node->rhs);
        printf("    cmp r0, #0\n");
        printf("    movne r0, #1\n");
        printf("    b .LA_end_%d\n", lbl);
        printf(".LA_true_%d:\n", lbl);
        printf("    mov r0, #1\n");
        printf(".LA_end_%d:\n", lbl);
        return;
    }

    /* binary ops: evaluate rhs first, push, then lhs */
    gen_expr_arm(node->rhs);
    push_arm();
    gen_expr_arm(node->lhs);
    pop_arm("r1");

    switch (node->kind) {
    case ND_ADD: printf("    add r0, r0, r1\n"); break;
    case ND_SUB: printf("    sub r0, r0, r1\n"); break;
    case ND_MUL: printf("    mul r0, r0, r1\n"); break;
    case ND_DIV: printf("    sdiv r0, r0, r1\n"); break;
    case ND_MOD:
        printf("    sdiv r2, r0, r1\n");
        printf("    mls r0, r2, r1, r0\n");
        break;
    case ND_BITAND: printf("    and r0, r0, r1\n"); break;
    case ND_BITOR:  printf("    orr r0, r0, r1\n"); break;
    case ND_BITXOR: printf("    eor r0, r0, r1\n"); break;
    case ND_SHL: printf("    lsl r0, r0, r1\n"); break;
    case ND_SHR: printf("    asr r0, r0, r1\n"); break;
    case ND_EQ:
        printf("    cmp r0, r1\n");
        printf("    moveq r0, #1\n");
        printf("    movne r0, #0\n");
        break;
    case ND_NE:
        printf("    cmp r0, r1\n");
        printf("    movne r0, #1\n");
        printf("    moveq r0, #0\n");
        break;
    case ND_LT:
        printf("    cmp r0, r1\n");
        printf("    movlt r0, #1\n");
        printf("    movge r0, #0\n");
        break;
    case ND_LE:
        printf("    cmp r0, r1\n");
        printf("    movle r0, #1\n");
        printf("    movgt r0, #0\n");
        break;
    case ND_GT:
        printf("    cmp r0, r1\n");
        printf("    movgt r0, #1\n");
        printf("    movle r0, #0\n");
        break;
    case ND_GE:
        printf("    cmp r0, r1\n");
        printf("    movge r0, #1\n");
        printf("    movlt r0, #0\n");
        break;
    default:
        fprintf(stderr, "arm codegen: unexpected binary op %d\n", node->kind);
        exit(1);
    }
}

static void gen_stmt_arm(Node *node)
{
    if (!node) return;

    switch (node->kind) {
    case ND_RETURN:
        if (node->lhs) gen_expr_arm(node->lhs);
        printf("    b .LA_return_%s\n", cur_fn_name);
        return;

    case ND_IF: {
        int lbl = label_count++;
        gen_expr_arm(node->cond);
        printf("    cmp r0, #0\n");
        printf("    beq .LA_else_%d\n", lbl);
        gen_stmt_arm(node->then);
        printf("    b .LA_endif_%d\n", lbl);
        printf(".LA_else_%d:\n", lbl);
        if (node->els) gen_stmt_arm(node->els);
        printf(".LA_endif_%d:\n", lbl);
        return;
    }

    /* while — with break/continue support */
    case ND_WHILE: {
        int lbl = label_count++;
        loop_break_labels[loop_depth] = lbl;
        loop_cont_labels[loop_depth] = lbl;
        loop_depth++;
        printf(".LA_while_%d:\n", lbl);
        printf(".LA_cont_%d:\n", lbl);
        gen_expr_arm(node->cond);
        printf("    cmp r0, #0\n");
        printf("    beq .LA_wend_%d\n", lbl);
        gen_stmt_arm(node->body);
        printf("    b .LA_while_%d\n", lbl);
        printf(".LA_wend_%d:\n", lbl);
        printf(".LA_brk_%d:\n", lbl);
        loop_depth--;
        return;
    }

    /* for — with break/continue support */
    case ND_FOR: {
        int lbl = label_count++;
        int cont_lbl = label_count++;
        loop_break_labels[loop_depth] = lbl;
        loop_cont_labels[loop_depth] = cont_lbl;
        loop_depth++;
        if (node->init) gen_stmt_arm(node->init);
        printf(".LA_for_%d:\n", lbl);
        if (node->cond) {
            gen_expr_arm(node->cond);
            printf("    cmp r0, #0\n");
            printf("    beq .LA_fend_%d\n", lbl);
        }
        gen_stmt_arm(node->body);
        printf(".LA_cont_%d:\n", cont_lbl);
        if (node->inc) gen_expr_arm(node->inc);
        printf("    b .LA_for_%d\n", lbl);
        printf(".LA_fend_%d:\n", lbl);
        printf(".LA_brk_%d:\n", lbl);
        loop_depth--;
        return;
    }

    /* do-while — with break/continue support */
    case ND_DOWHILE: {
        int lbl = label_count++;
        loop_break_labels[loop_depth] = lbl;
        loop_cont_labels[loop_depth] = lbl;
        loop_depth++;
        printf(".LA_do_%d:\n", lbl);
        printf(".LA_cont_%d:\n", lbl);
        gen_stmt_arm(node->body);
        gen_expr_arm(node->cond);
        printf("    cmp r0, #0\n");
        printf("    bne .LA_do_%d\n", lbl);
        printf(".LA_brk_%d:\n", lbl);
        loop_depth--;
        return;
    }

    /* switch/case: compare-and-branch for each case */
    case ND_SWITCH: {
        int lbl = label_count++;
        loop_break_labels[loop_depth] = lbl;
        loop_depth++;
        gen_expr_arm(node->cond);
        /* generate comparison jumps for each case */
        int case_num = 0;
        for (Node *c = node->cases; c; c = c->next, case_num++) {
            if (c->kind == ND_CASE) {
                printf("    ldr r1, =%d\n", c->case_val);
                printf("    cmp r0, r1\n");
                printf("    beq .LA_case_%d_%d\n", lbl, case_num);
            }
        }
        /* jump to default or end */
        int def_num = -1;
        case_num = 0;
        for (Node *c = node->cases; c; c = c->next, case_num++)
            if (c->kind == ND_DEFAULT) def_num = case_num;
        if (def_num >= 0)
            printf("    b .LA_case_%d_%d\n", lbl, def_num);
        else
            printf("    b .LA_brk_%d\n", lbl);
        /* generate case bodies */
        case_num = 0;
        for (Node *c = node->cases; c; c = c->next, case_num++) {
            printf(".LA_case_%d_%d:\n", lbl, case_num);
            gen_stmt_arm(c->body);
        }
        printf(".LA_brk_%d:\n", lbl);
        loop_depth--;
        return;
    }

    case ND_BREAK:
        if (loop_depth > 0)
            printf("    b .LA_brk_%d\n", loop_break_labels[loop_depth - 1]);
        return;

    case ND_CONTINUE:
        if (loop_depth > 0)
            printf("    b .LA_cont_%d\n", loop_cont_labels[loop_depth - 1]);
        return;

    case ND_BLOCK:
        for (Node *s = node->body; s; s = s->next)
            gen_stmt_arm(s);
        return;

    case ND_EXPR_STMT:
        gen_expr_arm(node->lhs);
        return;

    case ND_VAR_DECL:
        gen_expr_arm(node);
        return;

    default:
        fprintf(stderr, "arm codegen: unexpected stmt %d\n", node->kind);
        exit(1);
    }
}

static void gen_function_arm(Node *fn)
{
    if (fn->kind != ND_FUNC) return;

    cur_fn_name = fn->name;
    cur_fn_stack = fn->stack_size + 16;

    printf("\n.globl %s\n", fn->name);
    printf("%s:\n", fn->name);

    /* prologue */
    printf("    push {fp, lr}\n");
    printf("    mov fp, sp\n");
    printf("    sub sp, sp, #%d\n", fn->stack_size);

    /* store params r0-r3 */
    int i = 0;
    for (Node *p = fn->params; p && i < 4; p = p->next, i++) {
        if (p->var)
            printf("    str r%d, [fp, #-%d]\n", i, p->var->offset);
    }

    gen_stmt_arm(fn->body);

    /* epilogue */
    printf(".LA_return_%s:\n", fn->name);
    printf("    mov sp, fp\n");
    printf("    pop {fp, pc}\n");
}

void codegen_arm(Node *prog)
{
    arm_nstrings = 0;

    /* .data section for global variables */
    int has_data = 0;
    for (Var *v = globals; v; v = v->next) {
        if (!has_data) { printf(".data\n"); has_data = 1; }
        printf(".globl %s\n", v->name);
        printf("%s:\n", v->name);
        if (v->ty && v->ty->kind == TY_ARRAY)
            printf("    .zero %d\n", v->ty->size);
        else
            printf("    .word %d\n", v->init_val);
    }

    /* .text section for functions */
    printf("\n.text\n");
    printf(".syntax unified\n");
    printf(".arch armv7-a\n");
    for (Node *fn = prog->body; fn; fn = fn->next)
        gen_function_arm(fn);

    /* .rodata section for string literals */
    if (arm_nstrings > 0) {
        printf("\n.section .rodata\n");
        for (int i = 0; i < arm_nstrings; i++) {
            printf(".LA_str_%d:\n", arm_strings[i].id);
            printf("    .string \"%s\"\n", arm_strings[i].val);
        }
    }
}
