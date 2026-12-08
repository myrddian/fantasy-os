/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "preproc_internal.h"

#include "diag.h"

/*
 * Values of integer constants (C99 6.4.4.1), character constants (6.4.4.4) and string literals
 * (6.4.5). CONS-32 has no 64-bit integers or floating point, so ll suffixes and floating
 * constants are rejected here. char is signed, so '\xff' is -1.
 */

static int digit_value(char c)
{
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    if (c >= 'a' && c <= 'f') {
        return c - 'a' + 10;
    }
    if (c >= 'A' && c <= 'F') {
        return c - 'A' + 10;
    }
    return -1;
}

static int is_float_tail(const char *p, unsigned base)
{
    if (p[0] == '.') {
        return p[1] != '.';
    }
    if (base == 16u) {
        return p[0] == 'p' || p[0] == 'P';
    }
    return p[0] == 'e' || p[0] == 'E';
}

/* Returns 1 for a valid suffix, 2 for one with ll, and 0 otherwise. */
static int parse_suffix(const char *p, unsigned *flags)
{
    int is_long_long = 0;

    while (*p != '\0') {
        if ((*p == 'u' || *p == 'U') && (*flags & TF_UNSIGNED) == 0) {
            *flags |= TF_UNSIGNED;
            p++;
        } else if ((*p == 'l' || *p == 'L') && (*flags & TF_LONG) == 0) {
            *flags |= TF_LONG;
            if (p[1] == p[0]) {
                is_long_long = 1;
                p++;
            }
            p++;
        } else {
            return 0;
        }
    }
    return is_long_long ? 2 : 1;
}

/* Reads the digits at *pp into *value. Returns 0 on overflow. */
static int read_digits(const char **pp, unsigned base, uint32_t *value, int *bad_octal)
{
    const char *p = *pp;
    int ok = 1;
    int d;

    *value = 0;
    while ((d = digit_value(*p)) >= 0 && (d < 10 || base == 16u)) {
        if (d >= (int)base) {
            *bad_octal = 1;
        }
        if (*value > (0xFFFFFFFFu - (uint32_t)d) / base) {
            ok = 0;
        }
        *value = *value * base + (uint32_t)d;
        p++;
    }
    *pp = p;
    return ok;
}

int literal_int(const Token *t, uint32_t *value, unsigned *flags)
{
    const char *p = t->text;
    const char *digits;
    unsigned base = 10u;
    int bad_octal = 0;
    int fits;
    int suffix;

    *flags = 0;
    if (p[0] == '0' && (p[1] == 'x' || p[1] == 'X')) {
        base = 16u;
        p += 2;
    } else if (p[0] == '0') {
        base = 8u;
    }
    digits = p;
    fits = read_digits(&p, base, value, &bad_octal);
    if (is_float_tail(p, base) || (p == digits && p[0] == '.')) {
        diag_error(t->file, t->line, t->col, "floating point is not supported");
        return 0;
    }
    if (bad_octal || (base == 16u && p == digits)) {
        diag_error(t->file, t->line, t->col, "invalid integer constant '%s'", t->text);
        return 0;
    }
    suffix = parse_suffix(p, flags);
    if (suffix == 0) {
        diag_error(t->file, t->line, t->col, "invalid suffix '%s' on integer constant", p);
        return 0;
    }
    if (suffix == 2) {
        diag_error(t->file, t->line, t->col, "64-bit integers are not supported");
        return 0;
    }
    if (!fits) {
        diag_error(t->file, t->line, t->col, "integer constant '%s' is too large", t->text);
        return 0;
    }
    if (base == 10u) {
        *flags |= TF_DECIMAL;
    }
    return 1;
}

static int decode_hex(const Token *t, const char **pp)
{
    const char *p = *pp;
    int value = 0;
    int range_ok = 1;
    int d;

    if (digit_value(*p) < 0) {
        diag_error(t->file, t->line, t->col, "\\x used with no following hex digits");
        return -1;
    }
    while ((d = digit_value(*p)) >= 0) {
        value = value * 16 + d;
        if (value > 255) {
            range_ok = 0;
            value = 256;
        }
        p++;
    }
    *pp = p;
    if (!range_ok) {
        diag_error(t->file, t->line, t->col, "hex escape sequence out of range");
        return -1;
    }
    return value;
}

static int decode_octal(const Token *t, const char **pp)
{
    const char *p = *pp;
    int value = 0;
    int n;

    for (n = 0; n < 3 && *p >= '0' && *p <= '7'; n++) {
        value = value * 8 + (*p - '0');
        p++;
    }
    *pp = p;
    if (value > 255) {
        diag_error(t->file, t->line, t->col, "octal escape sequence out of range");
        return -1;
    }
    return value;
}

/* Decodes one character at *pp, advancing past it. Returns the byte, or -1 after an error. */
static int decode_char(const Token *t, const char **pp)
{
    const char *p = *pp;
    char c = *p;

    if (c != '\\') {
        *pp = p + 1;
        return (unsigned char)c;
    }
    c = p[1];
    *pp = p + 2;
    switch (c) {
    case 'n': return 10;
    case 't': return 9;
    case 'r': return 13;
    case 'a': return 7;
    case 'b': return 8;
    case 'f': return 12;
    case 'v': return 11;
    case '\\':
    case '\'':
    case '"':
    case '?': return (unsigned char)c;
    case 'x':
        *pp = p + 2;
        return decode_hex(t, pp);
    default: break;
    }
    if (c >= '0' && c <= '7') {
        *pp = p + 1;
        return decode_octal(t, pp);
    }
    diag_error(t->file, t->line, t->col, "unknown escape sequence '\\%c'", c);
    return -1;
}

static int reject_wide(const Token *t)
{
    if ((t->flags & TF_WIDE) != 0) {
        diag_error(t->file, t->line, t->col,
                   "wide character and string literals are not supported");
        return 1;
    }
    return 0;
}

int literal_char(const Token *t, uint32_t *value)
{
    const char *p = t->text + 1;
    const char *end = t->text + t->len - 1;
    int c;

    if (reject_wide(t)) {
        return 0;
    }
    if (p == end) {
        diag_error(t->file, t->line, t->col, "empty character constant");
        return 0;
    }
    c = decode_char(t, &p);
    if (c < 0) {
        return 0;
    }
    if (p != end) {
        diag_error(t->file, t->line, t->col,
                   "multi-character character constants are not supported");
        return 0;
    }
    *value = c >= 128 ? (uint32_t)c | 0xFFFFFF00u : (uint32_t)c;
    return 1;
}

int literal_string(const Token *t, Buffer *bytes)
{
    const char *p = t->text + 1;
    const char *end = t->text + t->len - 1;

    if (reject_wide(t)) {
        return 0;
    }
    while (p < end) {
        int c = decode_char(t, &p);

        if (c < 0) {
            return 0;
        }
        buf_putc(bytes, (char)c);
    }
    return 1;
}

void literal_quote(Buffer *out, const char *bytes, int len)
{
    int i;

    buf_putc(out, '"');
    for (i = 0; i < len; i++) {
        unsigned char c = (unsigned char)bytes[i];

        if (c == '"' || c == '\\') {
            buf_putc(out, '\\');
            buf_putc(out, (char)c);
        } else if (c == '\n') {
            buf_puts(out, "\\n");
        } else if (c == '\t') {
            buf_puts(out, "\\t");
        } else if (c >= 0x20u && c < 0x7Fu) {
            buf_putc(out, (char)c);
        } else {
            buf_putc(out, '\\');
            buf_putc(out, (char)('0' + (c >> 6)));
            buf_putc(out, (char)('0' + ((c >> 3) & 7u)));
            buf_putc(out, (char)('0' + (c & 7u)));
        }
    }
    buf_putc(out, '"');
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
