#ifndef PARAMREG_ERROR_HPP
#define PARAMREG_ERROR_HPP

#include <stdexcept>
#include <string>

namespace paramreg {

// Thrown by Converter<T>::from_string when a raw string cannot be parsed into T.
struct ConversionError : std::runtime_error {
    explicit ConversionError(const std::string& what_arg) : std::runtime_error(what_arg) {}
    explicit ConversionError(const char* what_arg) : std::runtime_error(what_arg) {}
};

} // namespace paramreg

#endif // PARAMREG_ERROR_HPP
