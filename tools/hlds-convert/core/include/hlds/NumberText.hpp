#pragma once

// Numbers in text, read and written with '.' as the decimal point whatever
// locale the program runs under.
//
// The C library's atof, strtod, sscanf("%f") and printf("%f") follow the C
// locale's decimal point, and Qt sets the C locale from the system's when it
// starts (on Linux and macOS): on a French or German system, atof(".2") is 0
// and atof("1.5") is 1. A map's entities, the game's text files and the
// converter's own reports all write numbers the C way, so they are read and
// written here instead: by C's rules, the value correctly rounded, the same
// on every system and in every program the converter's core is built into.

#include <cstddef>
#include <string>
#include <string_view>

namespace hlds
{
    /// The number `text` begins with, by atof's rules in the C locale: blanks
    /// first are skipped, then a sign, then decimal digits with at most one
    /// '.' and an exponent, or a hexadecimal number ("0x1.8p3"), or "inf",
    /// "infinity" or "nan". 0 if it begins with none. `used`, if given: how
    /// many characters of `text` it took (0 for none).
    double readNumber(std::string_view text, std::size_t *used = nullptr);

    /// `value` with `places` digits after the point, as printf's "%.*f" in
    /// the C locale writes it.
    std::string fixedText(double value, int places);
} // namespace hlds
