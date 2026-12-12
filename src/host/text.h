// Text that must come out the same in C++ and Java (java/.../Text.java): number formatting
// with C printf semantics, strict number parsing, and civil dates from an epoch.
#pragma once

#include <cstdint>
#include <string>

namespace taphost::text {

// printf("%.*f", prec, v): exact binary value, rounded half to even; "-0" keeps its sign.
std::string fixed(double v, int prec);
// printf("%.*g", prec, v).
std::string g(double v, int prec);

// [space*][+|-]digit+ ; the value saturates to int32. Trailing text is ignored. False if
// there are no digits.
bool parseInt(const std::string& s, int32_t& out);
// [space*][+|-](digit+[.digit*] | .digit+)([e|E][+|-]digit+)? ; the longest such prefix,
// converted exactly (correctly rounded to double). False if there are no mantissa digits.
bool parseFloat(const std::string& s, double& out);

struct Civil { int year, month, day, hour, minute, second, weekday; };   // weekday 0 = Sunday
Civil civil(int64_t seconds);   // seconds since 1970-01-01T00:00 in the wanted zone

}  // namespace taphost::text
