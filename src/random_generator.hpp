#ifndef RANDOM_GENERATOR_H
#define RANDOM_GENERATOR_H

#ifdef USE_SODIUM

#include <sodium.h>

#else

// Without libsodium, the random bytes come straight from the operating system's
// cryptographically secure generator. The prover's blinding factors come from
// here, and predictable ones would leak the witness. std::random_device isn't
// used: the standard doesn't require it to be secure, and on some toolchains it
// has been a generator with a fixed seed.

#include <cstddef>
#include <cstdint>
#include <stdexcept>

#if defined(_WIN32)

// rand_s is the C runtime's interface to RtlGenRandom. <stdlib.h> only declares
// it if _CRT_RAND_S is defined before the first time it is included, which
// mingw_compat.h does for MinGW builds.
#ifndef _CRT_RAND_S
#error "rapidsnark needs rand_s: define _CRT_RAND_S before the first #include <stdlib.h>"
#endif
#include <stdlib.h>

inline void
randombytes_buf(void * const buf, const size_t size)
{
    uint8_t *buffer = static_cast<uint8_t*>(buf);

    for (size_t i = 0; i < size; ) {
        unsigned int value;

        if (rand_s(&value) != 0) {
            throw std::runtime_error("rand_s failed");
        }

        for (size_t j = 0; j < sizeof(value) && i < size; j++, i++) {
            buffer[i] = static_cast<uint8_t>(value >> (8 * j));
        }
    }
}

#elif defined(__APPLE__) || defined(__ANDROID__) || defined(__FreeBSD__) || defined(__NetBSD__) || defined(__OpenBSD__)

#include <stdlib.h>

inline void
randombytes_buf(void * const buf, const size_t size)
{
    arc4random_buf(buf, size); // Seeded by the kernel, and can't fail.
}

#elif defined(__linux__)

#include <cerrno>
#include <sys/random.h>

inline void
randombytes_buf(void * const buf, const size_t size)
{
    uint8_t *buffer = static_cast<uint8_t*>(buf);
    size_t done = 0;

    while (done < size) {
        const ssize_t n = getrandom(buffer + done, size - done, 0);

        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            throw std::runtime_error("getrandom failed");
        }

        done += static_cast<size_t>(n);
    }
}

#else
#error "No secure random number generator is known for this platform; build with USE_SODIUM"
#endif

#endif // USE_SODIUM

#endif // RANDOM_GENERATOR_H
