#pragma once
// Forward-mode automatic differentiation: a value with its derivatives by
// up to kMaxDualParams parameters. Version 4's equations are written once,
// as ordinary arithmetic on Dual, and their exact derivatives come with the
// value.

#include <array>
#include <cmath>

namespace kin {

// The most parameters of any equation (mixed inhibition, sequential).
inline constexpr int kMaxDualParams = 4;

struct Dual {
    double v = 0.0;                          // value
    std::array<double, kMaxDualParams> d{};  // d[k] = dv/dp_k

    Dual() = default;
    Dual(double value) : v(value) {}  // a constant (implicit, so 1.0 + x reads naturally)
    // Parameter number `index` of the fit.
    static Dual parameter(double value, int index) {
        Dual x(value);
        x.d[static_cast<size_t>(index)] = 1.0;
        return x;
    }
};

// f(a) with its derivative df/da at a.v.
inline Dual chain(const Dual& a, double f, double dfda) {
    Dual r(f);
    for (size_t k = 0; k < r.d.size(); ++k) r.d[k] = dfda * a.d[k];
    return r;
}

inline Dual operator+(const Dual& a, const Dual& b) {
    Dual r(a.v + b.v);
    for (size_t k = 0; k < r.d.size(); ++k) r.d[k] = a.d[k] + b.d[k];
    return r;
}
inline Dual operator-(const Dual& a, const Dual& b) {
    Dual r(a.v - b.v);
    for (size_t k = 0; k < r.d.size(); ++k) r.d[k] = a.d[k] - b.d[k];
    return r;
}
inline Dual operator-(const Dual& a) { return chain(a, -a.v, -1.0); }
inline Dual operator*(const Dual& a, const Dual& b) {
    Dual r(a.v * b.v);
    for (size_t k = 0; k < r.d.size(); ++k) r.d[k] = a.d[k] * b.v + a.v * b.d[k];
    return r;
}
// (a/b)' = (a' - (a/b) b') / b.
inline Dual operator/(const Dual& a, const Dual& b) {
    Dual r(a.v / b.v);
    for (size_t k = 0; k < r.d.size(); ++k) r.d[k] = (a.d[k] - r.v * b.d[k]) / b.v;
    return r;
}

inline Dual exp(const Dual& a) {
    const double e = std::exp(a.v);
    return chain(a, e, e);
}
inline Dual log(const Dual& a) { return chain(a, std::log(a.v), 1.0 / a.v); }
inline Dual sqrt(const Dual& a) {
    const double s = std::sqrt(a.v);
    return chain(a, s, 0.5 / s);
}

// The solution w of w + ln w = u (the Wright omega function: Lambert's W of
// e^u, without forming e^u, which overflows for a progress curve that
// starts far above Km). Defined in lsq.cpp.
double wright_omega(double u);
// dw/du = w / (1 + w), from differentiating w + ln w = u.
inline Dual wright_omega(const Dual& a) {
    const double w = wright_omega(a.v);
    return chain(a, w, w / (1.0 + w));
}

}  // namespace kin
