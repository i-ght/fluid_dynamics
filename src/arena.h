#ifndef ARENA_H
#define ARENA_H

/* A bump allocator over memory the caller owns. Nothing is freed singly: set
 * `used` back to an earlier value (0 for everything) to release what followed. */

#include <stddef.h>
#include <stdint.h>
#include <string.h>

struct arena {
    unsigned char *base;
    size_t size, used;
};

/* Returns `count` zeroed elements of `elem` bytes, aligned to 64 bytes, or
 * NULL if they do not fit. */
static inline void *arena_alloc(struct arena *const a, const size_t count,
                                const size_t elem)
{
    const size_t pad = (size_t)(-(uintptr_t)(a->base + a->used) & 63);
    const size_t room = a->size - a->used;

    if (pad > room || (elem != 0 && count > (room - pad) / elem))
        return NULL;

    void *const p = a->base + a->used + pad;
    a->used += pad + count * elem;
    return memset(p, 0, count * elem);
}

#endif
