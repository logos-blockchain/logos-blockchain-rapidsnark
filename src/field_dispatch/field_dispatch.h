// Runtime choice between the x86_64 field assembly and the portable code.
//
// build/fr.asm and build/fq.asm use MULX (BMI2) and ADCX/ADOX (ADX) with no
// CPU check, and RawFr::field and RawFq::field run them from static
// constructors. So anything that links rapidsnark died with SIGILL as it was
// loaded on an x86_64 CPU older than Broadwell (Intel) or Zen (AMD), whether
// it ever proved or not: logos-execution-zone's libcore_ffi.so, for one, on a
// Haswell and a Sandy Bridge machine.
//
// Here every public name the assembly defines is a GNU indirect function: the
// dynamic loader runs its resolver once, before any constructor, and binds the
// name to the assembly (renamed *_adx by the build) when the CPU has BMI2 and
// ADX, and to the portable code (fr_generic.cpp and fr_raw_generic.cpp, renamed
// *_portable) otherwise. A CPU with both runs exactly what it ran before.
//
// Linux only: the indirect functions are an ELF feature of glibc's loader.
//
// fr_dispatch.c and fq_dispatch.c include this with DISPATCH_ONE set, so that
// libfr and libfq each resolve only their own names.

#include <cpuid.h>

#include "dispatched.h"

static int has_bmi2_adx(void)
{
    unsigned int eax, ebx, ecx, edx;
    if (!__get_cpuid_count(7, 0, &eax, &ebx, &ecx, &edx)) {
        return 0;
    }
    return (ebx & bit_BMI2) && (ebx & bit_ADX);
}

typedef void (*field_fn)(void);

// The resolvers only take addresses, so every target is declared with one
// placeholder type; the dispatched name keeps its real prototype in fr.hpp.
#define DISPATCH(FIELD, NAME)                                                  \
    extern void FIELD##_##NAME##_adx(void);                                    \
    extern void FIELD##_##NAME##_portable(void);                               \
    static field_fn resolve_##FIELD##_##NAME(void)                             \
    {                                                                          \
        return has_bmi2_adx() ? FIELD##_##NAME##_adx : FIELD##_##NAME##_portable; \
    }                                                                          \
    void FIELD##_##NAME(void) __attribute__((ifunc("resolve_" #FIELD "_" #NAME)));

FIELD_DISPATCHED(DISPATCH_ONE)
