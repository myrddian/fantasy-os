// #ifdef, #ifndef, #elif, #else and #endif nesting. Skipped groups may hold unknown directives.
#define A
#define LEVEL 2
#ifdef A
a_defined
#ifndef B
b_undefined
#if LEVEL == 1
level_one
#elif LEVEL == 2
level_two
#ifdef B
#bogus directive inside a skipped group
#else
nested_else
#endif
#elif LEVEL == 2
second_true_elif_skipped
#else
level_else_skipped
#endif
#else
b_else_skipped
#endif
#else
a_else_skipped
#endif
#ifndef A
#elif 0
#elif 1
elif_after_ifndef
#endif
#if 0
#if 1
inner_of_skipped
#else
inner_else_of_skipped
#endif
#elif 1
outer_elif
#endif
# /* the null directive */
#
end
