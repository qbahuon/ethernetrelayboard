// Formats utilisés par le firmware, sans allocation dynamique.
static int render(char *out, unsigned cap, const char *fmt, va_list ap) {
    unsigned pos = 0;
    while (*fmt) {
        if (*fmt != '%') {
            if (pos + 1 < cap)
                out[pos] = *fmt;
            pos++;
            fmt++;
            continue;
        }
        fmt++;
        unsigned width = 0;
        while (*fmt >= '0' && *fmt <= '9')
            width = 10 * width + *fmt++ - '0';
        bool wide = *fmt == 'l';
        if (wide)
            fmt++;
        char tmp[14], *s = tmp + 13;
        *s = 0;
        if (*fmt == 's')
            s = va_arg(ap, char *);
        else {
            unsigned base = *fmt == 'x' ? 16 : 10;
            u32 n = wide ? va_arg(ap, unsigned long) : va_arg(ap, unsigned);
            bool neg = *fmt == 'd' && (int32_t)n < 0;
            if (neg)
                n = 0 - n;
            do {
                *--s = "0123456789abcdef"[n % base];
                n /= base;
            } while (n);
            while ((unsigned)(tmp + 13 - s) < width)
                *--s = '0';
            if (neg)
                *--s = '-';
        }
        fmt++;
        while (*s) {
            if (pos + 1 < cap)
                out[pos] = *s;
            pos++;
            s++;
        }
    }
    if (cap)
        out[pos < cap ? pos : cap - 1] = 0;
    return pos;
}
static int format(char *out, unsigned cap, const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    int n = render(out, cap, fmt, ap);
    va_end(ap);
    return n;
}
#define sprintf(out, ...) format(out, __builtin_object_size(out, 1), __VA_ARGS__)
#define snprintf format
#define vsnprintf render
