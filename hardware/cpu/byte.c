#include "components.h"

DatapathResult cons32_byte(enum byte_operation operation, uint32_t a, uint32_t m,
                           uint32_t position, uint32_t width)
{
    uint32_t mask = UINT32_MAX >> (32 - width);
    uint32_t value;
    if (operation == BYTE_EXTRACT) {
        value = (m >> position) & mask;
    } else {
        value = (a & ~(mask << position)) | ((m & mask) << position);
    }

    uint32_t flags = 0;
    if (value == 0) flags |= CONS32_ZERO;
    if (value >> 31) flags |= CONS32_NEGATIVE;
    return (DatapathResult){value, flags};
}
