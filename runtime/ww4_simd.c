/* All SIMD helpers are static inline in ww4_simd.h (with ARM64 NEON fast paths).
 * Keep a non-empty translation unit so CMake/ar archives stay clean across toolchains.
 */
#include "ww4_simd.h"

int ww4_simd_neon_enabled(void) {
    return WW4_HAVE_NEON;
}
