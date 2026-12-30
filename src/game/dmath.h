#pragma once
// Math whose results are the same bits on every platform (docs/NETWORK-DETERMINISM.md). The system libm is not: on the same inputs bionic,
// glibc and the MSVC runtime disagree in 3 to 35 % of the results of atan2 / atan / acos / tan / hypot, and sin / cos in the last bit, which
// moved the task list of a two-player game apart after 3470 frames. These are Sun's fdlibm (via SDL's copy, src/game/fdlibm) in plain IEEE
// double arithmetic; the float overloads compute in double and round once. sqrt, floor, fabs are exact by definition and stay the system's.
// The game's simulation uses these and nothing else for sin, cos, tan, atan, atan2, acos and hypot.
namespace game::dm {
double sin(double x);
double cos(double x);
double tan(double x);
double atan(double x);
double atan2(double y, double x);
double acos(double x);
double hypot(double x, double y);
inline float sin(float x) { return static_cast<float>(sin(static_cast<double>(x))); }
inline float cos(float x) { return static_cast<float>(cos(static_cast<double>(x))); }
inline float tan(float x) { return static_cast<float>(tan(static_cast<double>(x))); }
inline float atan(float x) { return static_cast<float>(atan(static_cast<double>(x))); }
inline float atan2(float y, float x) { return static_cast<float>(atan2(static_cast<double>(y), static_cast<double>(x))); }
inline float acos(float x) { return static_cast<float>(acos(static_cast<double>(x))); }
inline float hypot(float x, float y) { return static_cast<float>(hypot(static_cast<double>(x), static_cast<double>(y))); }
}  // namespace game::dm
