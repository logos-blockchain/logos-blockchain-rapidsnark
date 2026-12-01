// The portable Fr arithmetic, built beside the x86_64 assembly under renamed,
// C-linkage symbols; field_dispatch.h binds each public name to one or the
// other. See field_dispatch.h for why.
#include "portable_prelude.hpp"
#define FIELD_IS_Fr 1
#include "portable_names.hpp"

extern "C" {
#include "../../build/fr_generic.cpp"
}

// fr.cpp defines Fr_longErr with C++ linkage; the portable code above calls
// it by its C name.
#undef Fr_longErr
void Fr_longErr();
extern "C" void Fr_longErr_portable() { Fr_longErr(); }
