/*
 *  PS2 port: debug wrappers (linked with -Wl,--wrap=memcpy). A memcpy with a source or
 *  destination in the first page is reported with its caller before it faults.
 */
#include <stddef.h>

int psx_printf(const char *fmt, ...);
void *__real_memcpy(void *d, const void *s, size_t n);

void *__wrap_memcpy(void *d, const void *s, size_t n)
{
    if (n && ((unsigned int)d < 0x1000 || (unsigned int)s < 0x1000))
        psx_printf("[dbg] bad memcpy(%p, %p, %u) from %p\n", d, s, (unsigned int)n,
                   __builtin_return_address(0));
    return __real_memcpy(d, s, n);
}
