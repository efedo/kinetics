// The figures shown to people: core/figures.hpp.
#include <cmath>
#include <string>

#include "check.hpp"
#include "core/analysis.hpp"
#include "core/figures.hpp"
#include "helpers.hpp"

using namespace kin;

namespace {

std::string pair_text(double v, double sd, int digits = 4) {
    const auto t = format_value_sd(v, sd, digits);
    return t.value + "|" + t.sd;
}

Analysis with_data(std::vector<Point> data) {
    Analysis a;
    a.data = std::move(data);
    return a;
}

}  // namespace

TEST_CASE(figures_digits, "figures: at least two significant digits, in plain notation") {
    CHECK(to_digits(2.0) == "2.0");
    CHECK(to_digits(0.19) == "0.19" && to_digits(0.1931) == "0.19");
    CHECK(to_digits(0.004321) == "0.0043");
    CHECK(to_digits(0.3) == "0.30");
    CHECK(to_digits(1234.0) == "1200" && to_digits(-1267.0) == "-1300");
    CHECK(to_digits(9.96) == "10" && to_digits(99.6) == "100" && to_digits(0.0996) == "0.10");
    CHECK(to_digits(3.14159, 4) == "3.142" && to_digits(3.14159, 1) == "3.1");
    CHECK(to_digits(0.00001234) == "1.2e-05" && to_digits(12345678.0) == "1.2e+07");
    CHECK(to_digits(12345678.0, 8) == "12345678");  // every digit counts: no exponent
    CHECK(to_digits(0.0) == "0" && to_digits(NAN) == "n/a" && to_digits(-INFINITY) == "-inf");
    CHECK(to_digits(1.7976931348623157e308) == "1.8e+308");
}

TEST_CASE(figures_beside, "figures: rounding never takes a figure across its limit") {
    CHECK(to_digits_beside(0.0312, 0.05) == "0.031");
    CHECK(to_digits_beside(0.0496, 0.05) == "0.0496");
    CHECK(to_digits_beside(0.04996, 0.05) == "0.04996");
    CHECK(to_digits_beside(0.0504, 0.05) == "0.050");
    CHECK(to_digits_beside(1.96, 2.0) == "1.96" && to_digits_beside(2.04, 2.0) == "2.0");
    CHECK(to_digits_beside(std::nextafter(0.05, 0.0), 0.05) != "0.050");
}

TEST_CASE(figures_value_sd, "figures: a value is rounded to its SD's second digit") {
    CHECK(pair_text(2.71376, 0.137765) == "2.71|0.14");
    CHECK(pair_text(5.779995012699874, 0.01633291806152413) == "5.780|0.016");
    CHECK(pair_text(7.1997441793638774, 0.008892816517268282) == "7.1997|0.0089");
    CHECK(pair_text(1234.5, 123.0) == "1230|120");
    // The SD's rounding can move its first digit.
    CHECK(pair_text(2.71376, 0.0996) == "2.71|0.10");
    // Less certain than its size: still two digits of the value.
    CHECK(pair_text(0.0312, 0.22) == "0.031|0.22");
    CHECK(pair_text(45.0, 120.0) == "45|120");
    CHECK(pair_text(0.0, 0.22) == "0.00|0.22" && pair_text(1e-17, 0.22) == "0.00|0.22");
    // Small and large numbers.
    CHECK(pair_text(1.234e-5, 1.1e-6) == "1.23e-05|1.1e-06");
    CHECK(pair_text(1.234e8, 1.1e6, 3) == "1.234e+08|1.1e+06");
    CHECK(pair_text(1000001.234, 0.12, 10) == "1000001.23|0.12");
    CHECK(pair_text(NAN, 0.1) == "n/a|");
}

TEST_CASE(figures_no_sd, "figures: without a usable SD a value has the data's digits") {
    CHECK(pair_text(2.7137610659740701, NAN, 3) == "2.71|");
    CHECK(pair_text(2.7137610659740701, INFINITY, 3) == "2.71|" && pair_text(2.0, -1.0, 2) == "2.0|");
    // A curve through every point, exactly or but for rounding errors.
    CHECK(pair_text(2.0000000000000004, 0.0, 2) == "2.0|0");
    CHECK(pair_text(2.0000000000000004, 3.1e-16, 2) == "2.0|3.1e-16");
    // Points that happen to lie close to the curve do not make two-digit data that good.
    CHECK(pair_text(2.5001234, 0.0000051, 2) == "2.500|5.1e-06" && pair_text(10.2433, 0.0179, 2) == "10.24|0.018");
    // Calculated data have more digits than anyone measured; whole numbers keep theirs.
    CHECK(pair_text(2.5000000000000004, 0.0, 17) == "2.50000|0");
    CHECK(pair_text(1000000000001.0, 0.0, 13) == "1000000000001|0");
    CHECK(pair_text(0.0, 0.0) == "0|0");
}

TEST_CASE(figures_data_digits, "figures: the digits the data were entered with") {
    CHECK(data_digits(with_data({{1, 2}, {2, 4}})) == 2);
    CHECK(data_digits(with_data({{0.5, 1.4045}, {10, 2.1}})) == 5);
    CHECK(data_digits(with_data({{100, 2}, {200, 4}})) == 3);  // zeros of a whole number count
    CHECK(data_digits(with_data({{0.0125, 0}, {-2, 4}})) == 3);
    CHECK(data_digits(with_data({{1, 1.0 / 3.0}})) >= 16);
    auto levels = with_data({{1, 2}});
    levels.z = {12.345};
    CHECK(data_digits(levels) == 5);
    CHECK(entered_text(2.0, 4) == "2" && entered_text(0.00125, 2) == "0.00125");
    CHECK(entered_text(5.1666666666666667, 2) == "5.2");
}

TEST_CASE(figures_percent, "figures: relative SDs and R squared") {
    CHECK(format_percent(0.1897) == "0.19%" && format_percent(0.858) == "0.86%");
    CHECK(format_percent(5.08) == "5.1%" && format_percent(22.4) == "22%" && format_percent(123.0) == "120%");
    CHECK(format_percent(1000.0) == ">1000%" && format_percent(NAN).empty() && format_percent(0.0) == "0%");
    CHECK(format_r2(0.99916) == "0.9992" && format_r2(0.9613) == "0.96" && format_r2(0.853) == "0.85");
    CHECK(format_r2(0.999993745883712) == "0.999994");
    CHECK(format_r2(0.9996) == "0.9996" && format_r2(0.99904) == "0.999");
    CHECK(format_r2(1.0) == "1.0" && format_r2(0.0123) == "0.012" && format_r2(-0.4567) == "-0.46");
    ParamRow r;
    r.value = 2.71376, r.sd = 0.137765;
    CHECK(value_text(r, 4) == "2.71 \xC2\xB1 0.14");
    r.sd = NAN;
    CHECK(value_text(r, 3) == "2.71");
    r.fixed = true, r.value = 2.0, r.sd = 0.0;
    CHECK(value_text(r, 3) == "2");  // as typed
}

TEST_CASE(figures_reading, "figures: a value read off the curve is as uncertain as the points") {
    AnalysisRequest q;
    q.model = ModelId::Linear;
    q.params = default_param_settings(q.model);
    q.data = {{0, 1.1}, {1, 2.9}, {2, 5.2}, {3, 6.8}, {4, 9.1}};
    const auto a = test::must_analyse(q);
    CHECK_NEAR(reading_sd(a, 2.0, false), a.fit.stdDev, 1e-15);
    CHECK_NEAR(reading_sd(a, 2.0, true), a.fit.stdDev / a.linear->slope, 1e-9);
    CHECK_NEAR(reading_sd(a, 0.0, true), a.fit.stdDev / a.linear->slope, 1e-9);
}
