#ifndef PUBLIC_INPUT_HPP
#define PUBLIC_INPUT_HPP

#include <stdexcept>
#include <string>

#include <alt_bn128.hpp>

// Parses a public input. Only the canonical decimal form of a value below the
// scalar field's order r is accepted: fromString reduces modulo r, so without
// this check x and x + r would be the same input.
inline AltBn128::FrElement
parsePublicInput(const std::string &str)
{
    AltBn128::FrElement value;

    AltBn128::Fr.fromString(value, str);

    if (AltBn128::Fr.toString(value) != str) {
        throw std::invalid_argument("public input is not a canonical field element");
    }

    return value;
}

#endif // PUBLIC_INPUT_HPP
