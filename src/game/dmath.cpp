#include "game/dmath.h"
#include "game/fdlibm/fdlibm_api.h"

#include <cmath>
#include <limits>

namespace game::dm {
double sin(double x) { return tod_fdlibm_sin(x); }
double cos(double x) { return tod_fdlibm_cos(x); }
double tan(double x) { return tod_fdlibm_tan(x); }
double atan(double x) { return tod_fdlibm_atan(x); }
double atan2(double y, double x) { return tod_fdlibm_atan2(y, x); }
// acos(x) = atan2(sqrt((1 - x)(1 + x)), x): both factors are exact for the |x| <= 1 the game passes
double acos(double x) {
    if (!(x >= -1.0 && x <= 1.0)) return std::numeric_limits<double>::quiet_NaN();
    return tod_fdlibm_atan2(std::sqrt((1.0 - x) * (1.0 + x)), x);
}
double hypot(double x, double y) { return std::sqrt(x * x + y * y); }
}  // namespace game::dm
