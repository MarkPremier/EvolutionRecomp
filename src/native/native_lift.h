/* Support for functions lifted by tools/x86_lift.py (src/native/*.c).
 *
 * Guest memory goes through memcpy rather than the generated code's volatile
 * pointers, so a lifted function's own stack slots can stay in registers
 * between a store and a reload; the base is read through the same const alias
 * the generated code uses (recomp_types.h). The x87 rules are the generated
 * code's: RECOMP_FP_PC's rounding by the control word's precision (pc24 is
 * read at the function's start and after each call, the only places it can
 * change), RECOMP_FCMP_CC's condition codes. */
#ifndef NATIVE_LIFT_H
#define NATIVE_LIFT_H
#include <stdint.h>
#include <string.h>
#include "recomp/gen/recomp_types.h"

#if defined(_MSC_VER)
extern const ptrdiff_t g_xbox_mem_offset_fixed;
#pragma comment(linker, "/alternatename:g_xbox_mem_offset_fixed=g_xbox_mem_offset")
#define NL_BASE g_xbox_mem_offset_fixed
#define NL_INLINE static __forceinline
#else
#define NL_BASE g_xbox_mem_offset
#define NL_INLINE static inline __attribute__((always_inline))
#endif

#define NL_P(a) ((uint8_t *)((uintptr_t)(uint32_t)(a) + NL_BASE))
/* The function's own stack (--shared: S32_ and the like), which no other thread
 * reads and the compiler may keep in registers. */
NL_INLINE uint32_t L32_(uint32_t a) { uint32_t v; memcpy(&v, NL_P(a), 4); return v; }
NL_INLINE uint32_t L16_(uint32_t a) { uint16_t v; memcpy(&v, NL_P(a), 2); return v; }
NL_INLINE uint32_t L8_(uint32_t a) { return *NL_P(a); }
NL_INLINE float LF_(uint32_t a) { float v; memcpy(&v, NL_P(a), 4); return v; }
NL_INLINE double LD_(uint32_t a) { double v; memcpy(&v, NL_P(a), 8); return v; }
NL_INLINE int64_t LI64_(uint32_t a) { int64_t v; memcpy(&v, NL_P(a), 8); return v; }
NL_INLINE void SI64_(uint32_t a, int64_t v) { memcpy(NL_P(a), &v, 8); }
NL_INLINE void S32_(uint32_t a, uint32_t v) { memcpy(NL_P(a), &v, 4); }
NL_INLINE void S16_(uint32_t a, uint32_t v) { uint16_t w = (uint16_t)v; memcpy(NL_P(a), &w, 2); }
NL_INLINE void S8_(uint32_t a, uint32_t v) { *NL_P(a) = (uint8_t)v; }
NL_INLINE void SF_(uint32_t a, float v) { memcpy(NL_P(a), &v, 4); }
NL_INLINE void SD_(uint32_t a, double v) { memcpy(NL_P(a), &v, 8); }

#if defined(NL_ORDERED) || defined(NL_SHARED)
/* x86_lift.py --ordered (the D3D library's push-buffer writers): every guest
 * access is volatile, as in the generated code, so the GPU thread sees the
 * commands and the put pointer stored in program order and a poll of the
 * GPU's progress is read each time. The registers and x87 slots stay in
 * locals, which is where a lift's speed comes from. --shared: the same, but
 * for the function's own stack, above. */
#define NL_V(type, a) (*(volatile type *)NL_P(a))
NL_INLINE uint32_t L32(uint32_t a) { return NL_V(uint32_t, a); }
NL_INLINE uint32_t L16(uint32_t a) { return NL_V(uint16_t, a); }
NL_INLINE uint32_t L8(uint32_t a) { return NL_V(uint8_t, a); }
NL_INLINE float LF(uint32_t a) { return NL_V(float, a); }
NL_INLINE double LD(uint32_t a) { return NL_V(double, a); }
NL_INLINE int64_t LI64(uint32_t a) { return NL_V(int64_t, a); }
NL_INLINE void SI64(uint32_t a, int64_t v) { NL_V(int64_t, a) = v; }
NL_INLINE void S32(uint32_t a, uint32_t v) { NL_V(uint32_t, a) = v; }
NL_INLINE void S16(uint32_t a, uint32_t v) { NL_V(uint16_t, a) = (uint16_t)v; }
NL_INLINE void S8(uint32_t a, uint32_t v) { NL_V(uint8_t, a) = (uint8_t)v; }
NL_INLINE void SF(uint32_t a, float v) { NL_V(float, a) = v; }
NL_INLINE void SD(uint32_t a, double v) { NL_V(double, a) = v; }
NL_INLINE void S16N(uint32_t a, uint32_t v) { NL_V(uint16_t, a) = (uint16_t)v; }
NL_INLINE void S32N(uint32_t a, uint32_t v) { NL_V(uint32_t, a) = v; }
NL_INLINE void S8N(uint32_t a, uint32_t v) { NL_V(uint8_t, a) = (uint8_t)v; }
#else
NL_INLINE uint32_t L32(uint32_t a) { uint32_t v; memcpy(&v, NL_P(a), 4); return v; }
NL_INLINE uint32_t L16(uint32_t a) { uint16_t v; memcpy(&v, NL_P(a), 2); return v; }
NL_INLINE uint32_t L8(uint32_t a) { return *NL_P(a); }
NL_INLINE float LF(uint32_t a) { float v; memcpy(&v, NL_P(a), 4); return v; }
NL_INLINE double LD(uint32_t a) { double v; memcpy(&v, NL_P(a), 8); return v; }
NL_INLINE int64_t LI64(uint32_t a) { int64_t v; memcpy(&v, NL_P(a), 8); return v; }
NL_INLINE void SI64(uint32_t a, int64_t v) { memcpy(NL_P(a), &v, 8); }
NL_INLINE void S32(uint32_t a, uint32_t v) { memcpy(NL_P(a), &v, 4); }
NL_INLINE void S16(uint32_t a, uint32_t v) { uint16_t w = (uint16_t)v; memcpy(NL_P(a), &w, 2); }
NL_INLINE void S8(uint32_t a, uint32_t v) { *NL_P(a) = (uint8_t)v; }
NL_INLINE void SF(uint32_t a, float v) { memcpy(NL_P(a), &v, 4); }
NL_INLINE void SD(uint32_t a, double v) { memcpy(NL_P(a), &v, 8); }
/* the same, never traced (rep stos) */
NL_INLINE void S16N(uint32_t a, uint32_t v) { uint16_t w = (uint16_t)v; memcpy(NL_P(a), &w, 2); }
NL_INLINE void S32N(uint32_t a, uint32_t v) { memcpy(NL_P(a), &v, 4); }
NL_INLINE void S8N(uint32_t a, uint32_t v) { *NL_P(a) = (uint8_t)v; }
#endif

/* An indirect call, as the generated code makes it (RECOMP_ICALL_SAFE_AT),
 * with the registers already in the globals. */
static __inline void nl_icall(uint32_t va, uint32_t saved_esp, uint32_t site)
{
#define eax g_eax
    RECOMP_ICALL_SAFE_AT(va, saved_esp, site);
#undef eax
}

/* An indirect tail jump (RECOMP_ITAIL). */
static __inline void nl_itail(uint32_t va) { RECOMP_ITAIL(va); }

#define PC(x) (pc24 ? recomp_fp_round24(x) : (double)(x))
#define FCMP_CC(a, b) RECOMP_FCMP_CC(RECOMP_FCMP((a), (b)))
#define PARITY8(x) recomp_parity8((uint32_t)(x))

#endif
