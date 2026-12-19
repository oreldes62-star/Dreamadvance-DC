/* Legacy fixed-size type names used throughout Snes9x 1.42 and the
   Super Famicast frontend. KOS 2.x dropped its own uint8/uint32/...
   typedefs, so they are defined here once, from <stdint.h>. */
#ifndef DC_TYPES_H
#define DC_TYPES_H

#include <stdint.h>

typedef uint8_t  uint8;
typedef uint16_t uint16;
typedef uint32_t uint32;
typedef uint64_t uint64;
typedef int8_t   int8;
typedef int16_t  int16;
typedef int32_t  int32;
typedef int64_t  int64;

typedef volatile uint8_t  vuint8;
typedef volatile uint16_t vuint16;
typedef volatile uint32_t vuint32;

#endif
