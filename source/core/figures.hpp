#pragma once
// Figures as people read them: no more significant digits than the data
// support, and always at least two. What is exported for further calculation
// (Copy results, CSV) keeps every digit instead.

#include <string>
#include <vector>

namespace kin {

struct Analysis;
struct ParamRow;
struct Point;

// v to this many significant digits, at least two, in plain notation unless
// that is long: "2.0", "0.0043", "1200", "1.2e-07". Zero is "0".
std::string to_digits(double v, int digits = 2);

// The same, with more digits where rounding would take v across `limit`:
// 0.0496 against 0.05 is "0.0496", not "0.050".
std::string to_digits_beside(double v, double limit, int digits = 2);

// How many significant digits the data were entered with: the most that any
// X, Y or level has.
int data_digits(const std::vector<Point>& data);
int data_digits(const Analysis& a);

// A number someone typed, as typed; one with more than six digits must have
// been calculated, and is rounded to `digits`.
std::string entered_text(double v, int digits);

// A value and its standard deviation, both rounded to the precision the SD
// supports (two significant figures of the SD): {"2.71", "0.14"}. A value the
// SD says little about keeps two figures of its own: {"0.031", "0.22"}. The
// value has at most two digits more than the data's `digits`, however small
// the SD, and only the data's without a usable SD or with an exact fit.
struct ValueText {
    std::string value;
    std::string sd;  // empty without a usable one
};
ValueText format_value_sd(double v, double sd, int digits);

// A constant as "2.71 ± 0.14"; the value alone when it was fixed or has no SD.
std::string value_text(const ParamRow& r, int digits);

// The SD as a percentage of the value: "0.86%", "5.1%", "22%", ">1000%".
std::string format_percent(double pct);

// R squared, to the first digit in which it differs from 1: "0.97", "0.9992".
std::string format_r2(double r2);

// The SD of a value read off the fitted curve at x: of Y, the residual SD; of
// X, that divided by the curve's slope there.
double reading_sd(const Analysis& a, double x, bool ofX);

}  // namespace kin
