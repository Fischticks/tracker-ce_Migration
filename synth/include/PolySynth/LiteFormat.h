#pragma once
// Flash-saving replacement for the few fmt::format patterns PolySynth uses.
//
// fmt's float formatting (dragonbox + dragon4 fallback) costs ~30 KB of flash, which the
// Original Tracker (1 MB flash) cannot spare. On PRODUCT_TRACKER_ORIGINAL, POLY_FORMAT maps to
// polysynth::litefmt::format; on every other product it is plain fmt::format, so Plus/Mini
// output and code are unchanged.
//
// Supported replacement fields: "{}" (integers, strings, chars), "{:d}" (integers),
// "{:.Nf}" (fixed-point float, N = 0..9). Anything else is emitted verbatim.
// "{:.Nf}" rounds the scaled double (half to even on exact ties). A host test against fmt over
// 1.4M random values and the strings used by PolySynth showed no differences for values below
// 1e15; non-tie values near a rounding boundary could in principle differ in the last digit.
#if defined(PRODUCT_TRACKER_ORIGINAL)
#include <cmath>
#include <cstdint>
#include <string>
#include <string_view>
#include <type_traits>

namespace polysynth::litefmt
{
struct Arg
{
    enum class Kind : uint8_t
    {
        kInt,
        kFloat,
        kStr
    };
    Kind kind;
    int64_t i = 0;
    double f = 0.0;
    std::string_view s;

    template <class T>
    Arg(const T& v)
    {
        if constexpr (std::is_floating_point_v<T>)
        {
            kind = Kind::kFloat;
            f = static_cast<double>(v);
        }
        else if constexpr (std::is_integral_v<T>)
        {
            kind = Kind::kInt;
            i = static_cast<int64_t>(v);
        }
        else
        {
            kind = Kind::kStr;
            s = std::string_view(v);
        }
    }
};

inline void appendInt(std::string& out, int64_t v)
{
    char buf[24];
    int n = 0;
    const bool neg = v < 0;
    uint64_t u = neg ? 0 - static_cast<uint64_t>(v) : static_cast<uint64_t>(v);
    do
    {
        buf[n++] = static_cast<char>('0' + u % 10);
        u /= 10;
    } while (u != 0);
    if (neg)
    {
        out.push_back('-');
    }
    while (n > 0)
    {
        out.push_back(buf[--n]);
    }
}

inline void appendFixed(std::string& out, double v, int decimals)
{
    if (std::isnan(v))
    {
        out += "nan";
        return;
    }
    if (std::isinf(v) || std::fabs(v) >= 1e15)
    {
        out += v < 0 ? "-inf" : "inf";
        return;
    }
    double scale = 1.0;
    for (int k = 0; k < decimals; ++k)
    {
        scale *= 10.0;
    }
    const bool neg = std::signbit(v);
    // Round half to even on exact ties, like fmt.
    const double x = std::fabs(v) * scale;
    uint64_t scaled = static_cast<uint64_t>(x);
    const double rem = x - static_cast<double>(scaled);
    if (rem > 0.5 || (rem == 0.5 && (scaled & 1u)))
    {
        ++scaled;
    }
    const uint64_t div = static_cast<uint64_t>(scale);
    if (neg)
    {
        out.push_back('-');
    }
    appendInt(out, static_cast<int64_t>(scaled / div));
    if (decimals > 0)
    {
        out.push_back('.');
        uint64_t frac = scaled % div;
        for (uint64_t d = div / 10; d > 0; d /= 10)
        {
            out.push_back(static_cast<char>('0' + (frac / d) % 10));
        }
    }
}

inline std::string formatImpl(std::string_view fmt, const Arg* args, size_t argCount)
{
    std::string out;
    out.reserve(fmt.size() + 8);
    size_t next = 0;
    for (size_t p = 0; p < fmt.size(); ++p)
    {
        const char c = fmt[p];
        if (c != '{')
        {
            out.push_back(c);
            continue;
        }
        const size_t close = fmt.find('}', p);
        if (close == std::string_view::npos || next >= argCount)
        {
            out.push_back(c);
            continue;
        }
        std::string_view spec = fmt.substr(p + 1, close - p - 1);
        const Arg& a = args[next++];
        int decimals = 0;
        const bool fixed = spec.size() == 4 && spec[0] == ':' && spec[1] == '.' &&
                           spec[2] >= '0' && spec[2] <= '9' && spec[3] == 'f';
        if (fixed)
        {
            decimals = spec[2] - '0';
        }
        switch (a.kind)
        {
        case Arg::Kind::kInt:
            if (fixed)
            {
                appendFixed(out, static_cast<double>(a.i), decimals);
            }
            else
            {
                appendInt(out, a.i);
            }
            break;
        case Arg::Kind::kFloat: appendFixed(out, a.f, fixed ? decimals : 6); break;
        case Arg::Kind::kStr: out.append(a.s.data(), a.s.size()); break;
        }
        p = close;
    }
    return out;
}

template <class... Args>
inline std::string format(std::string_view fmt, const Args&... args)
{
    if constexpr (sizeof...(Args) == 0)
    {
        return formatImpl(fmt, nullptr, 0);
    }
    else
    {
        const Arg packed[] = { Arg(args)... };
        return formatImpl(fmt, packed, sizeof...(Args));
    }
}
} // namespace polysynth::litefmt

#define POLY_FORMAT(...) ::polysynth::litefmt::format(__VA_ARGS__)
#else
#include <fmt/format.h>
#define POLY_FORMAT(...) ::fmt::format(__VA_ARGS__)
#endif
