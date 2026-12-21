// The portable raw Fq arithmetic: see fq_portable.cpp.
#include "portable_prelude.hpp"
#define FIELD_IS_Fq 1
#include "portable_names.hpp"

extern "C" {
#include "../../build/fq_raw_generic.cpp"
}
