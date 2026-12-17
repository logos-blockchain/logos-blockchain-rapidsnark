#ifndef PUBLIC_INPUT_HPP
#define PUBLIC_INPUT_HPP

#include <stdexcept>
#include <string>

#include <alt_bn128.hpp>

// Throws std::invalid_argument unless str is the canonical decimal form of a
// scalar field element.
inline AltBn128::FrElement
parsePublicInput(const std::string &str)
{
    AltBn128::FrElement value;

    AltBn128::Fr.fromString(value, str);

    // fromString wraps values >= r instead of rejecting them.
    if (AltBn128::Fr.toString(value) != str) {
        throw std::invalid_argument("public input is not a canonical field element");
    }

    return value;
}

#endif // PUBLIC_INPUT_HPP
