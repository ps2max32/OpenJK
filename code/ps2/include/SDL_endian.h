/* SDL_endian.h for the PS2 port (idlib/Lib.cpp): little endian */
#ifndef PS2_SDL_ENDIAN_H
#define PS2_SDL_ENDIAN_H
#include <stdint.h>
#define SDL_LIL_ENDIAN 1234
#define SDL_BIG_ENDIAN 4321
#define SDL_BYTEORDER SDL_LIL_ENDIAN
#define SDL_Swap16(x) ((uint16_t)__builtin_bswap16(x))
#define SDL_Swap32(x) ((uint32_t)__builtin_bswap32(x))
#define SDL_SwapLE16(x) ((uint16_t)(x))
#define SDL_SwapLE32(x) ((uint32_t)(x))
#define SDL_SwapBE16(x) SDL_Swap16(x)
#define SDL_SwapBE32(x) SDL_Swap32(x)
#endif
