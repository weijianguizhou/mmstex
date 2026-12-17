#pragma once

// Qt 5.15.2 still calls the non-standard stdext checked-iterator helpers.
// MSVC 14.52 (VS 2026) removed them. These pointer-returning fallbacks keep
// Qt 5.15.2 compilable without modifying the installed Qt headers.
//
// Trade-off: Qt's internal std::copy/std::equal calls that use these macros
// no longer get the old debug bounds checks. Ordinary language and library
// bounds remain unchanged.
#if defined(_MSC_VER) && _MSC_VER >= 1950
#include <cstddef>

namespace stdext {
template <typename T>
constexpr T *make_checked_array_iterator(T *first, std::size_t) noexcept
{
    return first;
}

template <typename T>
constexpr T *make_unchecked_array_iterator(T *first) noexcept
{
    return first;
}
} // namespace stdext
#endif

