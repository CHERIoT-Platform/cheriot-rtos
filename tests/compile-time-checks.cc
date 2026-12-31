#include <limits.h>
#include <limits>

// Do some compile-time checks of the limit macros
static_assert(CHAR_MAX == 255);
static_assert(std::is_same_v<decltype(UCHAR_MAX), int>);
static_assert(std::is_same_v<decltype(USHRT_MAX), int>);
static_assert(std::is_same_v<decltype(ULONG_MAX), unsigned int>);
static_assert(std::is_same_v<decltype(ULLONG_MAX), unsigned long long>);
static_assert(std::numeric_limits<char>::max() == CHAR_MAX);
static_assert(std::numeric_limits<char>::min() == CHAR_MIN);
static_assert(std::numeric_limits<short>::max() == SHRT_MAX);
static_assert(std::numeric_limits<short>::min() == SHRT_MIN);
static_assert(std::numeric_limits<unsigned short>::max() == USHRT_MAX);
static_assert(std::numeric_limits<unsigned int>::max() == UINT_MAX);
static_assert(std::numeric_limits<unsigned long>::max() == ULONG_MAX);
static_assert(std::numeric_limits<unsigned long long>::max() == ULLONG_MAX);
