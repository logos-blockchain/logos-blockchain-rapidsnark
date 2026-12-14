#include "fq_element.hpp"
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
// fq.asm at link time.
#include "../build/fq_raw_generic.cpp"
} // namespace generic_impl
} // namespace

#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic pop
#endif

extern "C" {

int Fq_x86_64_use_adx_bmi2()
{
    static int dispatch_state = 0;
    return rapidsnark_dispatch::use_adx_bmi2_once(dispatch_state);
}

void Fq_rawMMul_generic(FqRawElement pRawResult, const FqRawElement pRawA, const FqRawElement pRawB)
{
    generic_impl::Fq_rawMMul(pRawResult, pRawA, pRawB);
}

void Fq_rawMSquare_generic(FqRawElement pRawResult, const FqRawElement pRawA)
{
    generic_impl::Fq_rawMMul(pRawResult, pRawA, pRawA);
}

void Fq_rawMMul1_generic(FqRawElement pRawResult, const FqRawElement pRawA, uint64_t pRawB)
{
    generic_impl::Fq_rawMMul1(pRawResult, pRawA, pRawB);
}

void Fq_rawFromMontgomery_generic(FqRawElement pRawResult, const FqRawElement &pRawA)
{
    generic_impl::Fq_rawFromMontgomery(pRawResult, pRawA);
}

} // extern "C"
