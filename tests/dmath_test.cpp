// game::dm (src/game/dmath.h): accurate against a long double reference, and the same bits on every platform (golden hash).
// The hash is the contract of lock-step play: run this test on every target (x86-64 Linux, Windows, Android) and it must print the same value.
#include "game/dmath.h"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <initializer_list>

static uint32_t s = 12345;
static uint32_t Next() { s = s * 1664525u + 1013904223u; return s >> 8; }
static double Unit() { return double(Next()) / 16777216.0; }
static uint64_t g_hash = 14695981039346656037ull;
static void Mix(double v) { uint64_t b; std::memcpy(&b, &v, 8); for (int i = 0; i < 8; ++i) { g_hash ^= (b >> (8 * i)) & 0xFF; g_hash *= 1099511628211ull; } }
static int g_failed = 0;
static double UlpError(double got, long double want) {
    if (std::isnan(got) != std::isnan(static_cast<double>(want))) return 1e9;
    const double w = static_cast<double>(want);
    const double ulp = std::nextafter(std::fabs(w), INFINITY) - std::fabs(w);
    return ulp > 0 ? double(std::fabs(static_cast<long double>(got) - want) / ulp) : 0.0;
}
static void Check(const char* name, double worst, double limit) {
    std::printf("%-6s worst error %.3f ulp\n", name, worst);
    if (worst > limit) { std::printf("  FAIL: above %.1f ulp\n", limit); g_failed = 1; }
}

int main() {
    using namespace game;
    double wSin = 0, wCos = 0, wTan = 0, wAtan = 0, wAtan2 = 0, wAcos = 0, wHypot = 0;
    for (int i = 0; i < 300000; ++i) {
        const double a = (Unit() - 0.5) * 60.0, b = (Unit() - 0.5) * 60.0, u = Unit() * 2.0 - 1.0;
        const double sn = dm::sin(a), cs = dm::cos(a), tn = dm::tan(a), at = dm::atan(a), a2 = dm::atan2(a, b), ac = dm::acos(u), hy = dm::hypot(a, b);
        wSin = std::fmax(wSin, UlpError(sn, sinl(a))); wCos = std::fmax(wCos, UlpError(cs, cosl(a)));
        if (std::fabs(std::fmod(a, 3.14159265358979) - 1.5707963) > 1e-3) wTan = std::fmax(wTan, UlpError(tn, tanl(a)));   // not next to the poles
        wAtan = std::fmax(wAtan, UlpError(at, atanl(a))); wAtan2 = std::fmax(wAtan2, UlpError(a2, atan2l(a, b)));
        wAcos = std::fmax(wAcos, UlpError(ac, acosl(u))); wHypot = std::fmax(wHypot, UlpError(hy, hypotl(a, b)));
        for (double v : {sn, cs, tn, at, a2, ac, hy}) Mix(v);
        const float f = static_cast<float>(a), g = static_cast<float>(b);
        for (float v : {dm::sin(f), dm::cos(f), dm::atan2(f, g), dm::atan(f), dm::tan(f)}) Mix(double(v));
    }
    Check("sin", wSin, 1.5); Check("cos", wCos, 1.5); Check("tan", wTan, 2.5); Check("atan", wAtan, 1.5); Check("atan2", wAtan2, 1.5);
    Check("acos", wAcos, 3.0); Check("hypot", wHypot, 1.5);
    std::printf("golden hash %016llx\n", static_cast<unsigned long long>(g_hash));
    return g_failed;
}
