// #if arithmetic. intmax_t is 32 bits on CONS-32, so unsigned values wrap modulo 2^32.
#define ONE 1
#define TWO (ONE + ONE)
#define EMPTY
#if defined ONE && defined(TWO) && !defined THREE && !defined(EMPTY) == 0
defined_ok
#endif
#if TWO * 3 - 1 == 5 && 17 / 5 == 3 && 17 % 5 == 2 && -7 / 2 == -3 && -7 % 2 == -1
arith_ok
#endif
#if (1 << 4) == 16 && (-16 >> 2) == -4 && (0x80000000 >> 31) == 1 && (6 & 3) == 2 && (6 | 3) == 7 && (6 ^ 3) == 5
bits_ok
#endif
#if 0u - 1 == 4294967295 && 0xFFFFFFFF + 1 == 0 && -1 > 0u && 4294967295 == -1
unsigned_wrap_ok
#endif
#if 2147483647 + 0u + 1 == 0x80000000 && (0 - 2147483647 - 1) < 0 && ~0u == 0xFFFFFFFFu
limits_ok
#endif
#if ONE ? TWO == 2 : 1 / 0
ternary_ok
#endif
#if (0 ? 1 : 0u - 1) > 0 && (1 ? -1 : 0u) > 0
ternary_unsigned_ok
#endif
#if 0 && 1 / 0 || 1 || 1 % 0
short_circuit_ok
#endif
#if undefined_name == 0 && undefined_fn
#else
ident_zero_ok
#endif
#if 1 < 2 && 2 <= 2 && 3 > 2 && 3 >= 3 && 1 != 2 && !0 && ~0 == -1 && +1 == 1
compare_ok
#endif
#if 010 == 8 && 0x1f == 31 && 10u == 10 && 10l == 10 && 10UL == 10 && 7Lu == 7
literals_ok
#endif
#if '\n' == 10 && '\x41' == 65 && '\0' == 0 && '\\' == 92 && 'A' == 65 && '\xff' == -1 && '\377' < 0
chars_ok
#endif
