// The portable Fq arithmetic, built beside the x86_64 assembly under renamed,
// C-linkage symbols; field_dispatch.h binds each public name to one or the
// other. See field_dispatch.h for why.
#include "portable_prelude.hpp"
#define FIELD_IS_Fq 1
#include "portable_names.hpp"

extern "C" {
#include "../../build/fq_generic.cpp"
}

// fq.cpp defines Fq_longErr with C++ linkage; the portable code above calls
// it by its C name.
#undef Fq_longErr
void Fq_longErr();
extern "C" void Fq_longErr_portable() { Fq_longErr(); }
