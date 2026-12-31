#include "core/figures.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "core/analysis.hpp"

namespace kin {
namespace {

// The decimal exponent of v once rounded: of 9.96 to two digits, 1.
int exponent_of(double v, int digits) {
    char buf[48];
    std::snprintf(buf, sizeof buf, "%.*e", digits - 1, v);
    return std::atoi(std::strchr(buf, 'e') + 1);
}

// v with this many decimals; negative ones round to tens, hundreds and so on.
std::string with_decimals(double v, int decimals) {
    char buf[400];  // room for any double
    if (decimals < 0) {
        const double unit = std::pow(10.0, -decimals);
        v = std::round(v / unit) * unit;
    }
    std::snprintf(buf, sizeof buf, "%.*f", std::max(decimals, 0), v);
    return buf;
}

std::string scientific(double v, int digits) {
    char buf[48];
    std::snprintf(buf, sizeof buf, "%.*e", digits - 1, v);
    return buf;
}

// The fewest digits that read back as v, counting the zeros that end a whole
// number: 3 for 100, 2.25 and 0.0125.
int digits_of(double v) {
    if (v == 0.0 || !std::isfinite(v)) return 1;
    int n = 1;
    while (n < 17 && std::strtod(scientific(v, n).c_str(), nullptr) != v) ++n;
    return std::max(n, std::min(exponent_of(v, n) + 1, 6));
}

// v to the data's digits, for want of a usable SD. Numbers of more than ten
// digits were calculated, not measured: six are enough, or a whole number's.
std::string to_data_digits(double v, int digits) {
    if (digits > 10 && v != 0.0) digits = std::min(digits, std::max(6, exponent_of(v, 6) + 1));
    return to_digits(v, digits);
}

}  // namespace

std::string to_digits(double v, int digits) {
    if (!std::isfinite(v)) return fmt_g(v);
    if (v == 0.0) return "0";
    digits = std::clamp(digits, 2, 17);
    const int exponent = exponent_of(v, digits);
    const int decimals = digits - 1 - exponent;
    if (exponent < -4 || (exponent > 5 && decimals < 0)) return scientific(v, digits);
    return with_decimals(v, decimals);
}

std::string to_digits_beside(double v, double limit, int digits) {
    auto text = to_digits(v, digits);
    while (digits < 17 && (std::strtod(text.c_str(), nullptr) < limit) != (v < limit)) text = to_digits(v, ++digits);
    return text;
}

int data_digits(const std::vector<Point>& data) {
    int most = 2;
    for (const auto& p : data) most = std::max({most, digits_of(p.x), digits_of(p.y)});
    return most;
}

int data_digits(const Analysis& a) {
    int most = data_digits(a.data);
    for (double z : a.z) most = std::max(most, digits_of(z));
    return most;
}

std::string entered_text(double v, int digits) {
    return digits_of(v) <= 6 ? fmt_g(v, 6) : to_data_digits(v, digits);
}

ValueText format_value_sd(double v, double sd, int digits) {
    if (!std::isfinite(v)) return {"n/a", ""};
    digits = std::max(digits, 2);
    if (!std::isfinite(sd) || sd < 0.0) return {to_data_digits(v, digits), ""};
    // An exact fit, but perhaps for rounding errors.
    if (sd <= 1e-9 * std::fabs(v)) return {to_data_digits(v, digits), to_digits(sd)};
    if (std::fabs(v) < 1e-9 * sd) v = 0.0;  // rounding error, for a value of zero
    const int sdDecimals = 1 - exponent_of(sd, 2);
    const int exponent = v != 0.0 ? exponent_of(v, 2) : -sdDecimals;
    const int figures = exponent + sdDecimals + 1;  // of the value, down to the SD's second
    if (figures > digits + 2) return {to_digits(v, digits + 2), to_digits(sd)};
    if (sdDecimals <= 6 && (sdDecimals >= 0 || std::max(std::fabs(v), sd) < 1e6))
        return {figures < 2 && v != 0.0 ? to_digits(v) : with_decimals(v, sdDecimals), with_decimals(sd, sdDecimals)};
    return {v == 0.0 ? "0" : scientific(v, std::max(figures, 2)), scientific(sd, 2)};
}

std::string value_text(const ParamRow& r, int digits) {
    if (r.fixed) return entered_text(r.value, digits);
    const auto t = format_value_sd(r.value, r.sd, digits);
    return t.sd.empty() ? t.value : t.value + " \xC2\xB1 " + t.sd;
}

std::string format_percent(double pct) {
    if (!std::isfinite(pct)) return {};
    return pct >= 1000.0 ? ">1000%" : to_digits(pct) + "%";
}

std::string format_r2(double r2) {
    const double missing = 1.0 - r2;
    if (!std::isfinite(r2) || missing < 1e-9 || r2 < 0.1) return to_digits(r2);
    return with_decimals(r2, std::max(2, -exponent_of(missing, 1)));
}

double reading_sd(const Analysis& a, double x, bool ofX) {
    if (!ofX) return a.fit.stdDev;
    const double h = 1e-4 * std::max({std::fabs(x), a.xMax - a.xMin, 1e-12});
    const double below = x >= 0.0 ? std::max(x - h, 0.0) : x - h;  // no curve below a concentration of 0
    const double slope = (a.predict(x + h) - a.predict(below)) / (x + h - below);
    return slope != 0.0 ? a.fit.stdDev / std::fabs(slope) : INFINITY;
}

}  // namespace kin
