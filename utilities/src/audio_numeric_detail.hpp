#pragma once
#include <cstdint>
#include <limits>
#include <optional>

// Local exact arithmetic for bounded control-side timeline calculations.
// No compiler-specific extended integer or floating-point format is required.
namespace vanta::audio::production::numeric_detail {
struct Wide { std::uint64_t hi{}, lo{}; };
inline bool less(Wide a, Wide b) noexcept { return a.hi < b.hi || (a.hi == b.hi && a.lo < b.lo); }
inline Wide sub(Wide a, Wide b) noexcept { return {a.hi-b.hi-(a.lo<b.lo), a.lo-b.lo}; }
inline Wide add(Wide a, Wide b) noexcept { const auto lo=a.lo+b.lo; return {a.hi+b.hi+(lo<a.lo),lo}; }
inline Wide mul(std::uint64_t a, std::uint64_t b) noexcept {
    const std::uint64_t a0=a & 0xffffffffULL, a1=a>>32, b0=b & 0xffffffffULL, b1=b>>32;
    const std::uint64_t p=a0*b0, t=a1*b0+(p>>32), u=a0*b1+(t & 0xffffffffULL);
    return {a1*b1+(t>>32)+(u>>32), (u<<32)|(p & 0xffffffffULL)};
}
// Callers bound products below 2^128.
inline Wide mul_small(Wide a, std::uint32_t b) noexcept {
    const auto low=mul(a.lo,b); return {low.hi+a.hi*b,low.lo};
}
struct Division { std::optional<std::uint64_t> quotient; Wide remainder; };
inline Division divide(Wide n, Wide d) noexcept {
    if (d.hi==0 && d.lo==0) return {};
    Wide r{}; std::uint64_t q=0; bool overflow=false;
    for (int i=127;i>=0;--i) {
        const bool carry=(r.hi>>63)!=0;
        r={ (r.hi<<1)|(r.lo>>63), (r.lo<<1)|((i>=64 ? n.hi>>(i-64) : n.lo>>i)&1U) };
        if (carry || !less(r,d)) { r=sub(r,d); if(i>=64) overflow=true; else q|=std::uint64_t{1}<<i; }
    }
    return {overflow ? std::nullopt : std::optional<std::uint64_t>{q},r};
}
} // namespace vanta::audio::production::numeric_detail
