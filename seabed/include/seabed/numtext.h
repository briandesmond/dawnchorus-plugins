#pragma once
// Numbers as text, always with a '.' for the decimal point.
//
// Saved state and preset files are text, and printf/atof follow the process's
// C locale. A host that calls setlocale(LC_ALL, "") on a German or French
// system makes printf write "0,5" and atof read "0.5" as 0 -- so a project
// saved on one machine opens with different values on another, and a factory
// preset reads as all zeros. Streams imbued with the classic locale ignore the
// process locale entirely.
//
// Main thread only: both allocate.
#include <cstddef>
#include <cstdio>
#include <locale>
#include <sstream>
#include <string>

namespace seabed {

// The same text "%.10g" gives in the C locale.
inline std::string formatNumber(double v) {
  std::ostringstream os;
  os.imbue(std::locale::classic());
  os.precision(10);
  os << v;
  return os.str();
}

inline void formatNumber(double v, char* out, size_t outSize) {
  if (!out || !outSize) return;
  snprintf(out, outSize, "%s", formatNumber(v).c_str());
}

// Returns false, and leaves `out` alone, when `s` does not start with a number.
inline bool parseNumber(const char* s, double& out) {
  if (!s) return false;
  std::istringstream is(s);
  is.imbue(std::locale::classic());
  double v = 0.0;
  is >> v;
  if (is.fail()) return false;
  out = v;
  return true;
}

}  // namespace seabed
