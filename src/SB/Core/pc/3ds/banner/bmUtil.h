// The 3DS banner maker's shared helpers: byte order, a few Python-compatible numerics, the report.
// Plain C++17, standard library only. Nothing here knows the game.
#pragma once

#include <cmath>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <stdexcept>
#include <string>
#include <vector>

namespace bm
{
using Bytes = std::vector<uint8_t>;

// Explicit byte order: nothing casts a byte pointer to a wider type, so the code is the same on
// a little- or big-endian host and where unaligned access traps (the 3DS's ARM11).
inline uint16_t rd16(const uint8_t* p)
{
    return (uint16_t)(p[0] | (p[1] << 8));
}
inline uint32_t rd32(const uint8_t* p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}
inline int32_t rdi32(const uint8_t* p)
{
    return (int32_t)rd32(p);
}
inline int16_t rdi16(const uint8_t* p)
{
    return (int16_t)rd16(p);
}
inline uint32_t rdbe32(const uint8_t* p)
{
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | (uint32_t)p[3];
}
inline uint16_t rdbe16(const uint8_t* p)
{
    return (uint16_t)((p[0] << 8) | p[1]);
}
inline float rdbef32(const uint8_t* p)
{
    uint32_t u = rdbe32(p);
    float f;
    std::memcpy(&f, &u, 4);
    return f;
}
inline float rdf32(const uint8_t* p)
{
    uint32_t u = rd32(p);
    float f;
    std::memcpy(&f, &u, 4);
    return f;
}
// The releases the maker reads: the Xbox's and the PS2's files are little-endian, the GameCube's
// big-endian (the RenderWare streams excepted, which are little-endian on all). The PS2's car
// model and animation are the Xbox's; its textures and sound are its own.
enum class Release
{
    Xbox,
    GameCube,
    PS2
};
struct Endian
{
    bool big = false;
    uint16_t u16(const uint8_t* p) const { return big ? rdbe16(p) : rd16(p); }
    uint32_t u32(const uint8_t* p) const { return big ? rdbe32(p) : rd32(p); }
    float f32(const uint8_t* p) const { return big ? rdbef32(p) : rdf32(p); }
};
inline Endian endianOf(Release r)
{
    Endian e;
    e.big = r == Release::GameCube;
    return e;
}
inline void wr8(uint8_t* p, uint32_t v)
{
    p[0] = (uint8_t)v;
}
inline void wr16(uint8_t* p, uint32_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
}
inline void wr32(uint8_t* p, uint32_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16);
    p[3] = (uint8_t)(v >> 24);
}
inline void wrf32(uint8_t* p, float f)
{
    uint32_t u;
    std::memcpy(&u, &f, 4);
    wr32(p, u);
}
inline void put16(Bytes& b, uint32_t v)
{
    b.push_back((uint8_t)v);
    b.push_back((uint8_t)(v >> 8));
}
inline void put32(Bytes& b, uint32_t v)
{
    for (int i = 0; i < 4; ++i)
        b.push_back((uint8_t)(v >> (8 * i)));
}

[[noreturn]] inline void fail(const char* fmt, ...)
{
    char buf[1024];
    va_list ap;
    va_start(ap, fmt);
    std::vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    throw std::runtime_error(buf);
}

// What the maker says as it works; the same lines go into the report file.
struct Report
{
    std::vector<std::string> lines;
    bool echo = true;
    // Called with each line as it is logged (the 3DS maker shows them on the screen).
    void (*hook)(void* ctx, const char* line) = nullptr;
    void* hookCtx = nullptr;
    void log(const char* fmt, ...)
    {
        char buf[4096];
        va_list ap;
        va_start(ap, fmt);
        std::vsnprintf(buf, sizeof buf, fmt, ap);
        va_end(ap);
        if (echo)
            std::printf("%s\n", buf);
        lines.push_back(buf);
        if (hook)
            hook(hookCtx, buf);
    }
};

// Python's sum() of floats (3.12 and later) adds with Neumaier's compensation. The model steps
// use it where the script does, so the same numbers come out to the last bit.
struct PSum
{
    double f = 0.0, c = 0.0;
    void add(double x)
    {
        double t = f + x;
        if (std::fabs(f) >= std::fabs(x))
            c += (f - t) + x;
        else
            c += (x - t) + f;
        f = t;
    }
    double result() const
    {
        if (c != 0.0 && std::isfinite(c))
            return f + c;
        return f;
    }
};

// math.dist / math.hypot of 3 coordinates, with the care CPython takes (the result is the
// correctly rounded one in all but extreme cases): scale, then the squares' sum with its
// rounding error carried along.
inline double hypot3(double a, double b, double c)
{
    double v[3] = {std::fabs(a), std::fabs(b), std::fabs(c)};
    double mx = v[0] > v[1] ? v[0] : v[1];
    if (v[2] > mx)
        mx = v[2];
    if (mx == 0.0 || !std::isfinite(mx))
        return mx;
    int e;
    std::frexp(mx, &e);
    double hi = 0.0, lo = 0.0;
    for (int i = 0; i < 3; ++i)
    {
        double x = std::ldexp(v[i], -e);
        double p = x * x;
        double pe = std::fma(x, x, -p);
        double t = hi + p;
        double z = t - hi;
        double err = (hi - (t - z)) + (p - z);
        hi = t;
        lo += err + pe;
    }
    double s = hi + lo;
    double r = std::sqrt(s);
    // one Newton correction on the residual of the exact sum
    double resid = std::fma(-r, r, hi) + lo;
    r += resid / (2.0 * r);
    return std::ldexp(r, e);
}

// Python's round(x, 5) as a number (correctly rounded, ties to even on the exact value).
inline double round_digits(double x, int digits)
{
    char buf[512];
    std::snprintf(buf, sizeof buf, "%.*f", digits, x);
    return std::strtod(buf, nullptr);
}
}  // namespace bm
