#include "fr_element.hpp"
#include "x86_64_cpu_dispatch.hpp"

#include <cstring>
#include <gmp.h>

#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#endif

namespace {
namespace generic_impl {
// Include the ffiasm-generated generic raw field implementation inside an
// anonymous namespace so none of its symbols are exported or collide with
// fr.asm at link time.
#include "../build/fr_raw_generic.cpp"
} // namespace generic_impl
} // namespace

#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic pop
#endif

extern "C" {

int Fr_x86_64_use_adx_bmi2()
{
    static int dispatch_state = 0;
    return rapidsnark_dispatch::use_adx_bmi2_once(dispatch_state);
}

void Fr_rawMMul_generic(FrRawElement pRawResult, const FrRawElement pRawA, const FrRawElement pRawB)
{
    generic_impl::Fr_rawMMul(pRawResult, pRawA, pRawB);
}

void Fr_rawMSquare_generic(FrRawElement pRawResult, const FrRawElement pRawA)
{
    generic_impl::Fr_rawMMul(pRawResult, pRawA, pRawA);
}

void Fr_rawMMul1_generic(FrRawElement pRawResult, const FrRawElement pRawA, uint64_t pRawB)
{
    generic_impl::Fr_rawMMul1(pRawResult, pRawA, pRawB);
}

void Fr_rawFromMontgomery_generic(FrRawElement pRawResult, const FrRawElement &pRawA)
{
    generic_impl::Fr_rawFromMontgomery(pRawResult, pRawA);
}

} // extern "C"
