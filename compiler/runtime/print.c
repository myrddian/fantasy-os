/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "cons32.h"

/* Print: the HolyC print helper. Supports %d %u %x %c %s %% with an optional '-' (left align)
 * or '0' (zero fill) flag and a field width. A '%' followed by anything else is printed as
 * written, together with the character. cons32_vformat formats into a buffer of up to
 * CONS32_FORMAT_BUFFER characters and hands each full buffer, and the rest at the end, to its
 * write: the kernel's Print writes a buffer at once, and cons32_vprint, with a buffer of one,
 * writes each character with cons32_putc as it is formatted. */

typedef struct Spec {
    int left;
    int zero;
    int width;
} Spec;

typedef struct Out {
    Cons32FormatWrite write;
    int size;
    int len;
    char buf[CONS32_FORMAT_BUFFER];
} Out;

static void emit(Out *out, char c)
{
    out->buf[out->len++] = c;
    if (out->len == out->size) {
        out->write(out->buf, out->len);
        out->len = 0;
    }
}

/* Prints text[0..len) padded to the field width. A zero fill goes after the sign. */
static int put_field(Out *out, const Spec *spec, const char *text, int len, int sign_len)
{
    int pad = spec->width > len ? spec->width - len : 0;
    int i;

    if (spec->zero && !spec->left) {
        for (i = 0; i < sign_len; i++) {
            emit(out, text[i]);
        }
        for (i = 0; i < pad; i++) {
            emit(out, '0');
        }
        for (i = sign_len; i < len; i++) {
            emit(out, text[i]);
        }
        return len + pad;
    }
    for (i = 0; !spec->left && i < pad; i++) {
        emit(out, ' ');
    }
    for (i = 0; i < len; i++) {
        emit(out, text[i]);
    }
    for (i = 0; spec->left && i < pad; i++) {
        emit(out, ' ');
    }
    return len + pad;
}

/* Formats value in base 10 or 16, with a leading '-' when negative, into text (12 bytes). */
static int format_number(char *text, unsigned value, unsigned base, int negative)
{
    char digits[12];
    int count = 0;
    int len = 0;

    do {
        digits[count++] = "0123456789abcdef"[value % base];
        value /= base;
    } while (value != 0);
    if (negative) {
        text[len++] = '-';
    }
    while (count > 0) {
        text[len++] = digits[--count];
    }
    return len;
}

static int print_number(Out *out, const Spec *spec, unsigned value, unsigned base, int negative)
{
    char text[12];
    int len = format_number(text, value, base, negative);

    return put_field(out, spec, text, len, negative ? 1 : 0);
}

static int print_string(Out *out, const Spec *spec, const char *s)
{
    Spec text_spec = *spec;
    int len = 0;

    text_spec.zero = 0;
    if (s == NULL) {
        s = "(null)";
    }
    while (s[len] != '\0') {
        len++;
    }
    return put_field(out, &text_spec, s, len, 0);
}

/* Handles one conversion after '%', advancing *fmt past it. Returns the characters printed. */
static int print_conversion(Out *out, const char **fmt, va_list *ap)
{
    Spec spec = { 0, 0, 0 };
    const char *p = *fmt;
    char conv;
    char one[2];

    for (;; p++) {
        if (*p == '-') {
            spec.left = 1;
        } else if (*p == '0') {
            spec.zero = 1;
        } else {
            break;
        }
    }
    while (*p >= '0' && *p <= '9') {
        spec.width = spec.width * 10 + (*p - '0');
        p++;
    }
    conv = *p;
    *fmt = p + 1;
    if (conv == 'd') {
        int v = va_arg(*ap, int);

        return print_number(out, &spec, v < 0 ? 0u - (unsigned)v : (unsigned)v, 10u, v < 0);
    } else if (conv == 'u' || conv == 'x') {
        return print_number(out, &spec, va_arg(*ap, unsigned), conv == 'u' ? 10u : 16u, 0);
    } else if (conv == 'c' || conv == '%') {
        one[0] = conv == 'c' ? (char)va_arg(*ap, int) : '%';
        spec.zero = 0;
        return put_field(out, &spec, one, 1, 0);
    } else if (conv == 's') {
        return print_string(out, &spec, va_arg(*ap, const char *));
    }
    *fmt = p; /* unknown: print the '%', and the character after it as ordinary text */
    emit(out, '%');
    return 1;
}

int cons32_vformat(Cons32FormatWrite write, int size, const char *fmt, va_list ap)
{
    Out out;
    int count = 0;

    out.write = write;
    out.size = size < 1 || size > CONS32_FORMAT_BUFFER ? CONS32_FORMAT_BUFFER : size;
    out.len = 0;
    while (*fmt != '\0') {
        if (*fmt != '%') {
            emit(&out, *fmt++);
            count++;
        } else {
            fmt++;
            count += print_conversion(&out, &fmt, &ap);
        }
    }
    if (out.len > 0) {
        write(out.buf, out.len);
    }
    return count;
}

static void put_each(const char *text, int len)
{
    int i;

    for (i = 0; i < len; i++) {
        cons32_putc(text[i]);
    }
}

int cons32_vprint(const char *fmt, va_list ap)
{
    return cons32_vformat(&put_each, 1, fmt, ap);
}

int cons32_print(const char *fmt, ...)
{
    va_list ap;
    int count;

    va_start(ap, fmt);
    count = cons32_vprint(fmt, ap);
    va_end(ap);
    return count;
}

int Print(const char *fmt, ...)
{
    va_list ap;
    int count;

    va_start(ap, fmt);
    count = cons32_vprint(fmt, ap);
    va_end(ap);
    return count;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
