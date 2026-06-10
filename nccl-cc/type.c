/*
 * type.c - Type system for nccl-cc
 *
 * Lesson 87+: int, char, pointer, array, struct types
 * Type compatibility, size calculation, pointer arithmetic helpers
 */
#include "nccl_cc.h"

static Type int_type_inst = { TY_INT, 4, NULL, 0, NULL };
static Type char_type_inst = { TY_CHAR, 1, NULL, 0, NULL };

Type *ty_int(void) { return &int_type_inst; }
Type *ty_char(void) { return &char_type_inst; }

Type *ptr_to(Type *base)
{
    Type *ty = calloc(1, sizeof(Type));
    ty->kind = TY_PTR;
    ty->size = 4;  /* 32-bit pointer */
    ty->base = base;
    return ty;
}

Type *array_of(Type *base, int len)
{
    Type *ty = calloc(1, sizeof(Type));
    ty->kind = TY_ARRAY;
    ty->size = base->size * len;
    ty->base = base;
    ty->array_len = len;
    return ty;
}

/* Get the element size for pointer arithmetic:
 * ptr + 1 should advance by sizeof(*ptr) bytes */
int ptr_elem_size(Type *ty)
{
    if (!ty) return 4;
    if (ty->kind == TY_PTR && ty->base)
        return ty->base->size;
    if (ty->kind == TY_ARRAY && ty->base)
        return ty->base->size;
    return 4;
}

/* Check if type is a pointer or array (decays to pointer) */
int is_pointer_like(Type *ty)
{
    if (!ty) return 0;
    return ty->kind == TY_PTR || ty->kind == TY_ARRAY;
}

/* Check if two types are compatible for assignment */
int types_compatible(Type *a, Type *b)
{
    if (!a || !b) return 1; /* lenient: unknown types are compatible */
    if (a->kind == b->kind) return 1;
    /* int and char are compatible */
    if ((a->kind == TY_INT || a->kind == TY_CHAR) &&
        (b->kind == TY_INT || b->kind == TY_CHAR))
        return 1;
    /* pointer types: any pointer assigns to any pointer */
    if (is_pointer_like(a) && is_pointer_like(b))
        return 1;
    /* int to pointer (e.g. NULL) */
    if ((a->kind == TY_INT && is_pointer_like(b)) ||
        (is_pointer_like(a) && b->kind == TY_INT))
        return 1;
    return 0;
}

/* Get human-readable type name for error messages */
const char *type_name(Type *ty)
{
    if (!ty) return "unknown";
    switch (ty->kind) {
    case TY_INT:    return "int";
    case TY_CHAR:   return "char";
    case TY_PTR:    return "pointer";
    case TY_ARRAY:  return "array";
    case TY_STRUCT: return "struct";
    default:        return "unknown";
    }
}

/* Find a member by name in a struct type */
Member *find_member(Type *ty, const char *name)
{
    if (!ty || ty->kind != TY_STRUCT) return NULL;
    for (Member *m = ty->members; m; m = m->next)
        if (strcmp(m->name, name) == 0)
            return m;
    return NULL;
}

/* Array-to-pointer decay: array of T → pointer to T
 * Returns the decayed type, or the original type if not an array. */
Type *decay_array(Type *ty)
{
    if (!ty) return ty;
    if (ty->kind == TY_ARRAY)
        return ptr_to(ty->base);
    return ty;
}

/* Get sizeof for a type (handles all type kinds) */
int type_sizeof(Type *ty)
{
    if (!ty) return 4;
    return ty->size;
}

/* Infer the result type of a binary addition involving pointers.
 * ptr + int → ptr, int + ptr → ptr, int + int → int */
Type *add_type(Type *lhs, Type *rhs)
{
    /* decay arrays first */
    lhs = decay_array(lhs);
    rhs = decay_array(rhs);

    if (!lhs || !rhs) return ty_int();

    /* ptr + int or array + int → ptr */
    if (is_pointer_like(lhs) && (rhs->kind == TY_INT || rhs->kind == TY_CHAR))
        return lhs;
    /* int + ptr → ptr */
    if ((lhs->kind == TY_INT || lhs->kind == TY_CHAR) && is_pointer_like(rhs))
        return rhs;
    /* int + int → int */
    return ty_int();
}

/* Infer the result type of a binary subtraction involving pointers.
 * ptr - int → ptr, ptr - ptr → int (distance), int - int → int */
Type *sub_type(Type *lhs, Type *rhs)
{
    lhs = decay_array(lhs);
    rhs = decay_array(rhs);

    if (!lhs || !rhs) return ty_int();

    /* ptr - int → ptr */
    if (is_pointer_like(lhs) && (rhs->kind == TY_INT || rhs->kind == TY_CHAR))
        return lhs;
    /* ptr - ptr → int (number of elements) */
    if (is_pointer_like(lhs) && is_pointer_like(rhs))
        return ty_int();
    return ty_int();
}

/* Check if a type is an integer type (int or char) */
int is_integer_type(Type *ty)
{
    if (!ty) return 1; /* lenient */
    return ty->kind == TY_INT || ty->kind == TY_CHAR;
}

/* Promote char to int for arithmetic operations */
Type *promote_type(Type *ty)
{
    if (!ty) return ty_int();
    if (ty->kind == TY_CHAR)
        return ty_int();
    return ty;
}

/* Get the common type for binary operations between two types */
Type *common_type(Type *a, Type *b)
{
    a = promote_type(a);
    b = promote_type(b);
    if (!a) return b;
    if (!b) return a;
    /* if either is a pointer, prefer pointer */
    if (is_pointer_like(a)) return a;
    if (is_pointer_like(b)) return b;
    return ty_int();
}
