#ifndef __MAGIC_H__
#define __MAGIC_H__

#include <stdint.h>

#ifdef __cplusplus
// Trick: put static assert in lambda
#define ASSERT_MAGIC_LITERAL(m)                                                \
    (                                                                          \
        [] {                                                                   \
            static_assert(sizeof("" m "") == 5, "MAGIC_4CC needs exactly 4 "   \
                                                "chars!");                     \
        },                                                                     \
        0)
#else
// Trick: put static assert in anonymous struct
#define ASSERT_MAGIC_LITERAL(m)                                                \
    (uint32_t) (0 * sizeof(struct {                                            \
                    _Static_assert(sizeof("" m "") == 5, "MAGIC_4CC needs "    \
                                                         "exactly 4 chars!");  \
                    int x;                                                     \
                }))
#endif // __cplusplus

#define MAGIC_4CC(magic)                                                       \
    ((ASSERT_MAGIC_LITERAL(magic))                                             \
     + ((uint32_t) (uint8_t) (magic)[0] << 24                                  \
        | (uint32_t) (uint8_t) (magic)[1] << 16                                \
        | (uint32_t) (uint8_t) (magic)[2] << 8                                 \
        | (uint32_t) (uint8_t) (magic)[3]))

#endif //__MAGIC_H__
