// Included first by the portable wrappers. The directory-wide USE_ASM would
// select the assembly's declarations in fr.hpp/fq.hpp; the portable code needs
// its own. The standard headers come in here, outside the wrappers' extern "C"
// blocks, so that their include guards keep them out of those blocks.
#undef USE_ASM
#undef ARCH_X86_64
#include <cstdint>
#include <cstring>
#include <string>
#include <sys/types.h>
#include <gmp.h>
