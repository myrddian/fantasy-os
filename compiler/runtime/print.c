#include "cons32.h"

/* Print: the HolyC print helper. Supports %d %u %x %c %s %% with an optional '-' (left align)
 * or '0' (zero fill) flag and a field width. A '%' followed by anything else is printed as
 * written, together with the character. */

typedef struct Spec {
    int left;
    int zero;
    int width;
} Spec;

/* Prints text[0..len) padded to the field width. A zero fill goes after the sign. */
static int put_field(const Spec *spec, const char *text, int len, int sign_len)
{
    int pad = spec->width > len ? spec->width - len : 0;
    int i;

    if (spec->zero && !spec->left) {
        for (i = 0; i < sign_len; i++) {
            cons32_putc(text[i]);
        }
        for (i = 0; i < pad; i++) {
            cons32_putc('0');
        }
        for (i = sign_len; i < len; i++) {
            cons32_putc(text[i]);
        }
        return len + pad;
    }
    for (i = 0; !spec->left && i < pad; i++) {
        cons32_putc(' ');
    }
    for (i = 0; i < len; i++) {
        cons32_putc(text[i]);
    }
    for (i = 0; spec->left && i < pad; i++) {
        cons32_putc(' ');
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

static int print_number(const Spec *spec, unsigned value, unsigned base, int negative)
{
    char text[12];
    int len = format_number(text, value, base, negative);

    return put_field(spec, text, len, negative ? 1 : 0);
}

static int print_string(const Spec *spec, const char *s)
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
    return put_field(&text_spec, s, len, 0);
}

/* Handles one conversion after '%', advancing *fmt past it. Returns the characters printed. */
static int print_conversion(const char **fmt, va_list *ap)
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

        return print_number(&spec, v < 0 ? 0u - (unsigned)v : (unsigned)v, 10u, v < 0);
    } else if (conv == 'u' || conv == 'x') {
        return print_number(&spec, va_arg(*ap, unsigned), conv == 'u' ? 10u : 16u, 0);
    } else if (conv == 'c' || conv == '%') {
        one[0] = conv == 'c' ? (char)va_arg(*ap, int) : '%';
        spec.zero = 0;
        return put_field(&spec, one, 1, 0);
    } else if (conv == 's') {
        return print_string(&spec, va_arg(*ap, const char *));
    }
    *fmt = p; /* unknown: print the '%', and the character after it as ordinary text */
    cons32_putc('%');
    return 1;
}

int cons32_vprint(const char *fmt, va_list ap)
{
    int count = 0;

    while (*fmt != '\0') {
        if (*fmt != '%') {
            cons32_putc(*fmt++);
            count++;
        } else {
            fmt++;
            count += print_conversion(&fmt, &ap);
        }
    }
    return count;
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
