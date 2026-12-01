// The portable raw Fr arithmetic: see fr_portable.cpp.
#include "portable_prelude.hpp"
#define FIELD_IS_Fr 1
#include "portable_names.hpp"

extern "C" {
#include "../../build/fr_raw_generic.cpp"
}
