#include "execution.h"
#include "module.h"
#include "hash.h"
#include "structures.h"
#include "fixed.h"
#include "condition.h"
#include "output.h"

#define BUILTIN_SHIFT 16u
#define BUILTIN_MISS 0xffffu

typedef LispValue (*Builtin)(LispWorld *, const char *, LispValue);

static LispValue missing_argument(LispWorld *world, const char *name, LispValue args)
{
    (void)name;
    LispValue value;
    if (!lisp_take(world, &args, &value) || args != LISP_NIL) {
        return lisp_error(world, "program-error: expected one argument slot");
    }
    return value == LISP_UNBOUND ? LISP_TRUE : LISP_NIL;
}

static LispValue proclaimed_special(LispWorld *world, const char *name, LispValue args)
{
    (void)name;
    LispValue symbol, declarations;
    if (!lisp_take(world, &args, &symbol) || !lisp_take(world, &args, &declarations) ||
        args != LISP_NIL) {
        return lisp_error(world, "program-error: expected a variable name and declarations");
    }
    return lisp_proclaimed_special(world, symbol) ||
           lisp_declared_special(world, declarations, symbol) ? LISP_TRUE : LISP_NIL;
}

static LispValue stringp(LispWorld *world, const char *name, LispValue args)
{
    (void)name;
    LispValue item;
    if (!lisp_take(world, &args, &item) || args != LISP_NIL) {
        return lisp_error(world, "program-error: STRINGP takes one argument");
    }
    return lisp_object(world, item, LISP_STRING) == NULL ? LISP_NIL : LISP_TRUE;
}

static LispValue compare_eq(LispWorld *world, const char *name, LispValue arguments)
{
    LispValue left, right;
    if (!lisp_take(world, &arguments, &left) || !lisp_take(world, &arguments, &right) ||
        arguments != LISP_NIL) {
        return lisp_error(world, "program-error: equality takes two arguments");
    }
    return (name[2] != 0 ? lisp_eql(world, left, right) : left == right) ? LISP_TRUE : LISP_NIL;
}

static LispValue arithmetic(LispWorld *world, const char *name, LispValue arguments)
{
    return lisp_arithmetic(world, name[0], arguments);
}

/* Entries without a C handler have a dedicated path in the apply frame. */
typedef struct BuiltinEntry {
    const char *name;
    Builtin call;
} BuiltinEntry;

static const BuiltinEntry builtins[] = {
    {"+", arithmetic}, {"-", arithmetic}, {"*", arithmetic}, {"/", arithmetic},
    {"%JOIN-NAME", lisp_join_name}, {"STRINGP", stringp},
    {"%PUBLISH-FUNCTION", lisp_publish_native}, {"%PUBLISH-MACRO", lisp_publish_native},
    {"%DEFINE-STRUCT", lisp_struct_op}, {"%STRUCT-MAKE", lisp_struct_op},
    {"%STRUCT-IS", lisp_struct_op}, {"%STRUCT-COPY", lisp_struct_op},
    {"%STRUCT-SLOT", lisp_struct_op}, {"%STRUCT-ACCESSOR", lisp_struct_op},
    {"%STRUCT-ACCESSOR-SET", lisp_struct_op}, {"%METHOD-PUBLISH", lisp_method_publish},
    {"MAKE-HASH-TABLE", lisp_hash_op}, {"GETHASH", lisp_hash_op}, {"%HASH-SET", lisp_hash_op},
    {"REMHASH", lisp_hash_op}, {"CLRHASH", lisp_hash_op}, {"HASH-TABLE-COUNT", lisp_hash_op},
    {"%MISSING-ARGUMENT-P", missing_argument}, {"%PROCLAIMED-SPECIAL-P", proclaimed_special},
    {"FX", lisp_fixed_op}, {"FX-TRUNCATE", lisp_fixed_op},
    {"FX+", lisp_fixed_op}, {"FX-", lisp_fixed_op}, {"FX*", lisp_fixed_op}, {"FX/", lisp_fixed_op},
    {"FX-SIN", lisp_fixed_op}, {"FX-COS", lisp_fixed_op},
    {"READ", NULL}, {"PRINT", lisp_console_op}, {"PRIN1", lisp_console_op},
    {"PRINC", lisp_console_op}, {"FORMAT", lisp_console_op},
    {"MAKE-CONDITION", lisp_condition_op}, {"CONDITION-KIND", lisp_condition_op},
    {"CONDITION-REPORT", lisp_condition_op}, {"CONDITION-FIELDS", lisp_condition_op},
    {"VALUES", lisp_values_op}, {"VALUES-LIST", lisp_values_op},
    {"EQ", compare_eq}, {"EQL", compare_eq}, {"EQUAL", lisp_list_op},
    {"CONS", lisp_list_op}, {"CAR", lisp_list_op}, {"CDR", lisp_list_op},
    {"LIST", lisp_list_op}, {"LIST*", lisp_list_op}, {"APPEND", lisp_list_op},
    {"REVERSE", lisp_list_op}, {"LENGTH", lisp_list_op}, {"NTH", lisp_list_op},
    {"NULL", lisp_list_op}, {"NOT", lisp_list_op}, {"ATOM", lisp_list_op},
    {"CONSP", lisp_list_op}, {"SYMBOLP", lisp_list_op}, {"NUMBERP", lisp_list_op},
    {"RPLACA", lisp_list_op}, {"RPLACD", lisp_list_op},
    {"AREF", lisp_sequence_op}, {"CHAR", lisp_sequence_op}, {"VECTOR", lisp_sequence_op},
    {"MAKE-ARRAY", lisp_sequence_op}, {"MAKE-BYTE-VECTOR", lisp_sequence_op},
    {"BYTE-REF", lisp_sequence_op}, {"SYMBOL-NAME", lisp_sequence_op},
    {"CHAR-CODE", lisp_sequence_op}, {"CODE-CHAR", lisp_sequence_op},
    {"%VECTOR-SET", lisp_sequence_op}, {"%BYTE-SET", lisp_sequence_op},
    {"%CHAR-SET", lisp_sequence_op},
    {"%CC-PACK-BLOCK", lisp_pack_block}, {"%CC-ERROR", lisp_compiler_error},
    {"%CC-ARITY", lisp_compiler_arity}, {"%CC-BINDING-NAME", lisp_compiler_binding_name},
    {"INTERN", lisp_sequence_op}, {"GENSYM", lisp_sequence_op},
    {"1+", lisp_integer_op}, {"1-", lisp_integer_op}, {"=", lisp_integer_op},
    {"<", lisp_integer_op}, {">", lisp_integer_op}, {"<=", lisp_integer_op},
    {">=", lisp_integer_op}, {"/=", lisp_integer_op}, {"TRUNCATE", lisp_integer_op},
    {"MOD", lisp_integer_op}, {"ASH", lisp_integer_op}, {"LOGAND", lisp_integer_op},
    {"LOGIOR", lisp_integer_op}, {"LOGXOR", lisp_integer_op}, {"LOGNOT", lisp_integer_op},
    {"FUNCALL", NULL}, {"APPLY", NULL}, {"MACROEXPAND", NULL}, {"MACROEXPAND-1", NULL},
    {"COPY-BYTE-VECTOR-RANGE", lisp_sequence_range}, {"FILL-BYTE-VECTOR-RANGE", lisp_sequence_range},
    {"COPY-STRING-RANGE", lisp_sequence_range}, {"FILL-STRING-RANGE", lisp_sequence_range},
    {"COPY-VECTOR-RANGE", lisp_sequence_range}, {"FILL-VECTOR-RANGE", lisp_sequence_range},
    {"EVAL", NULL}, {"MAKE-STRING", lisp_sequence_op}, {"STRING-SEARCH", lisp_string_search},
    {"READ-TEXT-FILE", lisp_text_file}, {"WRITE-TEXT-FILE", lisp_text_file},
    {"CONSOLE-ROW", lisp_text_console}, {"CONSOLE-SIZE", lisp_text_console},
    {"CONSOLE-PENDING-P", lisp_text_console},
    {"CONSOLE-CURSOR", lisp_text_console}, {"CONSOLE-CLEAR", lisp_text_console},
    {"COPY-BYTE-RECT", lisp_byte_rect}, {"FILL-BYTE-RECT", lisp_byte_rect},
};

static const BuiltinEntry *find_builtin(LispWorld *world, LispValue name)
{
    LispValue *symbol = lisp_object(world, name, LISP_SYMBOL);
    if (symbol == NULL || symbol[LISP_SYM_PACKAGE] != LISP_USER_PACKAGE) {
        return NULL;
    }
    uint32_t cached = symbol[LISP_SYM_FLAGS] >> BUILTIN_SHIFT;
    if (cached == BUILTIN_MISS) {
        return NULL;
    }
    if (cached != 0) {
        return &builtins[cached - 1u];
    }
    for (uint32_t i = 0; i < sizeof(builtins) / sizeof(builtins[0]); i++) {
        if (lisp_named(world, name, builtins[i].name)) {
            symbol[LISP_SYM_FLAGS] |= (i + 1u) << BUILTIN_SHIFT;
            return &builtins[i];
        }
    }
    symbol[LISP_SYM_FLAGS] |= BUILTIN_MISS << BUILTIN_SHIFT;
    return NULL;
}

bool lisp_builtin_named(LispWorld *world, LispValue name)
{
#ifdef LISP_DEVICE_BRIDGE
    if (lisp_named(world, name, "DEVICE-CALL")) {
        return true;
    }
#endif
    return find_builtin(world, name) != NULL || lisp_is_process_call(world, name) ||
           lisp_condition_named(world, name);
}

bool lisp_apply_builtin(LispWorld *world, LispProcess *process, LispFrame *frame)
{
    const BuiltinEntry *entry = find_builtin(world, frame->slots[0]);
    if (entry == NULL || entry->call == NULL) {
        return false;
    }
    frame->values = LISP_UNBOUND;
    LispValue result = entry->call(world, entry->name, frame->slots[1]);
    lisp_return_values(world, process, result, frame->values);
    return true;
}
