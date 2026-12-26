#pragma once

#include <cstdint>

namespace bummble::ui {
constexpr std::uint32_t accent = 0xffffd400;   // signal yellow
constexpr std::uint32_t accentDark = 0xfff2b400;
constexpr std::uint32_t ink = 0xff0b0b0c;
constexpr std::uint32_t steel = 0xff2b2c2f;
// Pairs checked for readability by the tests.
constexpr std::uint32_t panel = accentDark;    // darkest yellow a label sits on
constexpr std::uint32_t controlLabel = ink;
}
