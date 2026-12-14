#ifndef RAPIDSNARK_X86_64_CPU_DISPATCH_HPP
#define RAPIDSNARK_X86_64_CPU_DISPATCH_HPP

#include <cstdint>
#include <cstdlib>
#include <cstring>

namespace rapidsnark_dispatch {

// Returns true iff the ADX/BMI2 assembly fast path should be used.
//
// Checked once per field library on first call (safe during C++ static
// initialization, before any constructors in this TU have run).
//
// Setting RAPIDSNARK_FORCE_GENERIC=1 forces the generic C++ fallback even on
// CPUs that support ADX and BMI2.
static inline bool detect_adx_bmi2()
{
    const char *force_generic = std::getenv("RAPIDSNARK_FORCE_GENERIC");
    if (force_generic != nullptr && std::strcmp(force_generic, "1") == 0) {
        return false;
    }

#if defined(__x86_64__)
    uint32_t eax = 0, ebx = 0, ecx = 0, edx = 0;

    // CPUID leaf 0: query maximum supported standard leaf.
    __asm__ __volatile__(
        "cpuid"
        : "=a"(eax), "=b"(ebx), "=c"(ecx), "=d"(edx)
        : "a"(0u), "c"(0u)
    );
    if (eax < 7u) {
        return false;
    }

    // CPUID leaf 7, subleaf 0: Extended Feature Flags in EBX.
    //   bit 8  (0x00000100): BMI2 (mulx)
    //   bit 19 (0x00080000): ADX  (adcx, adox)
    // Neither BMI2 nor ADX introduces new architectural register state,
    // so no OS XCR0/XSAVE check is required.
    __asm__ __volatile__(
        "cpuid"
        : "=a"(eax), "=b"(ebx), "=c"(ecx), "=d"(edx)
        : "a"(7u), "c"(0u)
    );
    (void)ecx;
    (void)edx;

    constexpr uint32_t kBMI2Bit = 1u << 8;
    constexpr uint32_t kADXBit  = 1u << 19;
    return (ebx & (kBMI2Bit | kADXBit)) == (kBMI2Bit | kADXBit);
#else
    return false;
#endif
}

// Thread-safe, static-init-safe one-time decision without pthread/libstdc++
// dependencies (safe under -static linking and before dynamic constructors).
//
// `state` must be zero-initialized in .bss:
//   0 = uninitialized, 1 = initializing, 2 = generic, 3 = adx+bmi2
// Returns 1 to use the ADX/BMI2 asm fast path, 0 to use the generic C++ path.
static inline int use_adx_bmi2_once(int &state)
{
    int s = __atomic_load_n(&state, __ATOMIC_ACQUIRE);
    if (s >= 2) {
        return s == 3 ? 1 : 0;
    }

    int expected = 0;
    if (__atomic_compare_exchange_n(&state, &expected, 1, false,
                                    __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
        const bool ok = detect_adx_bmi2();
        __atomic_store_n(&state, ok ? 3 : 2, __ATOMIC_RELEASE);
        return ok ? 1 : 0;
    }

    while ((s = __atomic_load_n(&state, __ATOMIC_ACQUIRE)) < 2) {
#if defined(__x86_64__)
        __asm__ __volatile__("pause" ::: "memory");
#endif
    }
    return s == 3 ? 1 : 0;
}

} // namespace rapidsnark_dispatch

#endif // RAPIDSNARK_X86_64_CPU_DISPATCH_HPP
