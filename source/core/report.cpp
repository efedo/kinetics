#include "core/report.hpp"

#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <ctime>
#include <limits>
#include <sstream>
#include <string_view>
#include <vector>

#include "core/figures.hpp"

namespace kin {
namespace {

// printf into a string; anything past 511 bytes is cut off.
std::string printf_str(const char* fmt, ...) {
    char buf[512];
    va_list args;
    va_start(args, fmt);
    std::vsnprintf(buf, sizeof buf, fmt, args);
    va_end(args);
    return buf;
}

// A CSV cell in double quotes, its own quotes doubled.
std::string csv_quote(std::string_view s) {
    std::string out = "\"";
    for (char c : s) {
        if (c == '"') out += '"';
        out += c;
    }
    return out + "\"";
}

// Eight significant digits; an empty cell for NaN or infinity.
std::string csv_num(double v) {
    if (!std::isfinite(v)) return "";
    return fmt_g(v, 8);
}

std::string number_text(std::optional<int> n) { return n ? std::to_string(*n) : std::string(); }

// The rows a report gives: v3.51's, then version 4's derived quantities,
// each with its unit in its name. With v3.51's equations they are given once
// the enzyme's concentration (or an assay's [S] and Km) is: without them
// (and without units) the columns follow v3.51.
std::vector<ParamRow> report_rows(const Analysis& a, const std::string& xUnit) {
    auto rows = a.parameter_rows();
    const bool asked = a.request.enzyme > 0.0 || (a.request.assaySubstrate > 0.0 && a.request.assayKm > 0.0);
    if (in_v351(a.model()) && !asked) return rows;
    const auto& def = model_def(a.model());
    for (auto r : a.derived_quantities()) {
        const std::string unit = fill_x_unit(r.unit, xUnit, def.xName);
        if (!unit.empty()) r.name += " (" + unit + ")";
        rows.push_back(std::move(r));
    }
    return rows;
}

// Units, given only when the user set some.
struct Units {
    bool any = false;
    std::string x, y;                 // of the data columns
    std::vector<std::string> params;  // one per parameter row ("" for none)
};

Units units_of(const Analysis& a, const ReportContext& ctx) {
    Units u;
    const auto& def = model_def(a.model());
    if (def.family == Family::Arrhenius) return u;  // T in degrees C and log10(v): fixed
    u.x = ctx.xUnit;
    u.y = ctx.yUnit;
    u.any = !u.x.empty() || !u.y.empty();
    // The rows after the equation's parameters (derived quantities) have
    // their unit in their name already.
    const size_t n = report_rows(a, u.x).size();
    for (size_t i = 0; i < n; ++i)
        u.params.push_back(i < def.params.size() ? parameter_unit(a.model(), def.params[i].role, u.x, u.y) : "");
    return u;
}

std::string with_unit(std::string_view name, const std::string& unit) {
    return unit.empty() ? std::string(name) : std::string(name) + " (" + unit + ")";
}

// NaN as printf prints it everywhere ("nan"): MSVC prints a negative NaN, as
// 0/0 gives, as "-nan(ind)".
double nan_plain(double v) { return std::isnan(v) ? std::numeric_limits<double>::quiet_NaN() : v; }

// A parameter row's value and SD for the text layouts.
ValueText row_figures(const ParamRow& r, bool rounded, int digits) {
    if (!rounded) return {printf_str("%.5g", nan_plain(r.value)), printf_str("%.5g", nan_plain(r.sd))};
    if (r.fixed) return {entered_text(r.value, digits), "0"};
    auto t = format_value_sd(r.value, r.sd, digits);
    if (t.sd.empty()) t.sd = "n/a";
    return t;
}

// A column wide enough for s, and at least `least`. Widths count bytes, as
// printf pads, so a column with a multibyte character (µ, °) looks narrower.
int width_for(const std::string& s, int least) { return std::max(least, static_cast<int>(s.size())); }

// SHORT: one line per run, each parameter's value and SD; headings only at
// the top of a file. Without units, the text layout cuts names to 12 bytes.
std::string format_short(const Analysis& a, const ReportOptions& opt, const ReportContext& ctx) {
    const auto u = units_of(a, ctx);
    const auto rows = report_rows(a, ctx.xUnit);
    std::ostringstream os;
    const auto num = report_number(opt, ctx);
    const int digits = data_digits(a);
    if (opt.layout == ReportLayout::Csv) {
        if (ctx.firstInFile) {
            os << csv_quote("#");
            for (size_t i = 0; i < rows.size(); ++i)
                os << ',' << csv_quote(u.any ? with_unit(rows[i].name, u.params[i]) : rows[i].name) << ','
                   << csv_quote("sd");
            os << '\n';
        }
        os << number_text(num);
        for (const auto& r : rows) os << ',' << csv_num(r.value) << ',' << csv_num(r.sd);
        os << '\n';
    } else if (!u.any) {
        if (ctx.firstInFile) {
            std::string head = printf_str("%5s", "#");
            for (const auto& r : rows) head += printf_str("  %12.12s  %12s", r.name.c_str(), "sd");
            os << head << '\n' << std::string(head.size(), '-') << '\n';
        }
        os << printf_str("%5s", number_text(num).c_str());
        for (const auto& r : rows) {
            const auto t = row_figures(r, ctx.rounded, digits);
            os << printf_str("  %12s  %12s", t.value.c_str(), t.sd.c_str());
        }
        os << '\n';
    } else {
        // With units the headings are not cut: each column fits its heading.
        std::vector<std::string> labels;
        for (size_t i = 0; i < rows.size(); ++i) labels.push_back(with_unit(rows[i].name, u.params[i]));
        if (ctx.firstInFile) {
            std::string head = printf_str("%5s", "#");
            for (const auto& l : labels) head += printf_str("  %*s  %12s", width_for(l, 12), l.c_str(), "sd");
            os << head << '\n' << std::string(head.size(), '-') << '\n';
        }
        os << printf_str("%5s", number_text(num).c_str());
        for (size_t i = 0; i < rows.size(); ++i) {
            const auto t = row_figures(rows[i], ctx.rounded, digits);
            os << printf_str("  %*s  %12s", width_for(labels[i], 12), t.value.c_str(), t.sd.c_str());
        }
        os << '\n';
    }
    return os.str();
}

// MEDIUM: the data (x, the run's level if any, y) beside the parameter rows,
// for as many lines as the longer of the two, then a blank line.
std::string format_medium(const Analysis& a, const ReportOptions& opt, const ReportContext& ctx) {
    const auto& def = model_def(a.model());
    const auto rows = report_rows(a, ctx.xUnit);
    const auto num = report_number(opt, ctx);
    const size_t lines = std::max(a.data.size(), rows.size());
    const auto u = units_of(a, ctx);
    const std::string xh = with_unit(def.xName, u.x), yh = with_unit(def.yName, u.y);
    const bool levels = !a.z.empty();
    const std::string zh(def.zName);
    std::vector<std::string> names;
    for (size_t i = 0; i < rows.size(); ++i) names.push_back(u.any ? with_unit(rows[i].name, u.params[i]) : rows[i].name);
    std::ostringstream os;
    if (opt.layout == ReportLayout::Csv) {
        if (ctx.firstInFile)
            os << csv_quote("#") << ',' << csv_quote(xh) << ',' << (levels ? csv_quote(zh) + "," : "")
               << csv_quote(yh) << ',' << csv_quote("PARM") << ',' << csv_quote("VALUE") << ',' << csv_quote("SD")
               << '\n';
        for (size_t i = 0; i < lines; ++i) {
            // v3.51 marks the lines after the first with a quoted blank.
            os << (i == 0 ? number_text(num) : std::string("\" \""));
            if (i < a.data.size())
                os << ',' << csv_num(a.data[i].x) << ',' << (levels ? csv_num(a.z[i]) + "," : "")
                   << csv_num(a.data[i].y);
            else os << (levels ? ",,," : ",,");
            if (i < rows.size())
                os << ',' << csv_quote(names[i]) << ',' << csv_num(rows[i].value) << ',' << csv_num(rows[i].sd);
            os << '\n';
        }
        os << '\n';
    } else {
        const int digits = data_digits(a);
        // v3.51's widths; with units, wide enough for the headings.
        const int xw = u.any ? width_for(xh, 10) : 10, yw = u.any ? width_for(yh, 10) : 10;
        const int zw = levels ? width_for(zh, 10) : 0;
        int pw = 14;
        if (u.any || levels)
            for (const auto& n : names) pw = width_for(n, pw);
        if (ctx.firstInFile) {
            const std::string zcol = levels ? printf_str("  %*s", zw, zh.c_str()) : std::string();
            const std::string head = printf_str("%5s  %*s%s  %*s  %*s  %12s  %12s", "#", xw, xh.c_str(), zcol.c_str(),
                                                yw, yh.c_str(), pw, "PARM", "VALUE", "SD");
            os << head << '\n' << std::string(head.size(), '-') << '\n';
        }
        for (size_t i = 0; i < lines; ++i) {
            std::string line = printf_str("%5s", i == 0 ? number_text(num).c_str() : "");
            if (i < a.data.size()) {
                const std::string zcol = levels ? printf_str("  %*.5g", zw, a.z[i]) : std::string();
                line += printf_str("  %*.5g%s  %*.5g", xw, a.data[i].x, zcol.c_str(), yw, a.data[i].y);
            } else {
                // Blank data columns: the same width as the printf above.
                line += std::string(static_cast<size_t>(4 + xw + yw + (levels ? 2 + zw : 0)), ' ');
            }
            if (i < rows.size()) {
                const auto t = row_figures(rows[i], ctx.rounded, digits);
                line += printf_str("  %*.*s  %12s  %12s", pw, pw, names[i].c_str(), t.value.c_str(), t.sd.c_str());
            }
            while (!line.empty() && line.back() == ' ') line.pop_back();
            os << line << '\n';
        }
        os << '\n';
    }
    return os.str();
}

// An empty field is a line to fill in by hand.
std::string blank_or(const std::string& s) { return s.empty() ? std::string(40, '_') : s; }

// Keep six significant digits across the observed range of a straight line.
// A large common offset can otherwise use up all six before X or Y changes.
int line_digits(double lo, double hi) {
    const double span = hi - lo;
    if (!(span > 0.0) || !std::isfinite(span)) return 6;
    const double magnitude = std::max(std::fabs(lo), std::fabs(hi));
    const int offset = static_cast<int>(std::floor(std::log10(magnitude)) - std::floor(std::log10(span)));
    return std::clamp(6 + offset, 6, std::numeric_limits<double>::max_digits10);
}

// LONG: the header, the results, the interpretation and notes, the table of
// residuals and the residual tests, ending with a rule of '='.
std::string format_long(const Analysis& a, const ReportOptions& opt, const ReportContext& ctx) {
    const auto& def = model_def(a.model());
    const std::string in = "    ";
    const int xd = a.linear ? line_digits(a.xMin, a.xMax) : 6;
    const int yd = a.linear ? line_digits(a.yMin, a.yMax) : 6;
    const int digits = data_digits(a);
    const double sd = a.fit.stdDev;
    auto sd_text = [&](double v) { return ctx.rounded ? to_digits(v) : fmt_g(v); };
    auto fitted = [&](size_t i) {
        return ctx.rounded ? format_value_sd(a.yhat[i], sd, digits).value : fmt_g(a.yhat[i], yd);
    };
    auto residual = [&](double v) {
        if (!ctx.rounded) return printf_str("%+.5e", v);
        return (v > 0.0 ? "+" : "") + format_value_sd(v, sd, 2).value;
    };
    std::ostringstream os;
    const auto num = report_number(opt, ctx);

    os << in << "Experiment type: " << blank_or(opt.header);
    if (num) os << ", #" << *num;
    os << "\n\n";
    os << in << "Date of experiment: " << blank_or(opt.experimentDate) << "\n";
    os << in << "Today's date: " << ctx.today << "\n\n";
    os << in << a.description << "\n";
    const auto u = units_of(a, ctx);
    if (u.any) {
        std::string parts;
        if (!u.x.empty()) parts += std::string(def.xName) + " in " + u.x;
        if (!u.y.empty()) parts += (parts.empty() ? "" : "; ") + std::string(def.yName) + " in " + u.y;
        os << in << "Units: " << parts << "\n";
    }
    if (ctx.runNumber) os << in << "Data: run #" << *ctx.runNumber << " of the imported file\n";
    os << "\n";

    const std::string title = "RESULTS of " + a.method_title() + ":";
    os << in << title << "\n" << in << std::string(title.size(), '-') << "\n";
    if (!a.linear) {
        os << in << a.fit.message << "  # of iterations = " << a.fit.iterations << "\n";
        os << in << "1 Standard deviation = " << sd_text(sd) << (u.y.empty() ? "" : " " + u.y) << "\n";
    }
    os << "\n";
    const auto rows = report_rows(a, ctx.xUnit);
    for (size_t i = 0; i < rows.size(); ++i) {
        const auto& r = rows[i];
        if (ctx.rounded) {
            const auto t = row_figures(r, true, digits);
            os << in << r.name << ": " << t.value << (r.fixed ? "" : " +/- " + t.sd);
        } else {
            os << in << r.name << ": " << fmt_g(r.value, std::max(xd, yd)) << " +/- " << fmt_g(r.sd);
        }
        if (u.any && !u.params[i].empty()) os << " " << u.params[i];
        if (r.value != 0.0 && std::isfinite(r.value) && std::isfinite(r.sd)) {
            const double percent = std::fabs(r.sd * 100.0 / r.value);
            if (!ctx.rounded) os << printf_str("  (%.2f%%)", percent);
            else if (!r.fixed) os << "  (" << format_percent(percent) << ")";
        }
        if (r.fixed) os << "  (fixed)";
        if (r.derived) os << "  (derived)";
        if (r.atBound) os << (r.derived ? "  (input at limit)" : "  (at limit)");
        os << "\n";
    }
    if (a.linear && a.fit.stdDev == 0.0)
        os << "\n" << in << "The line fits exactly. The fitted coefficients have zero standard deviation.\n";
    else if (a.fit.nFree == 0)
        os << "\n" << in << "Fixed curve evaluated. All parameters were supplied.\n";
    else if (a.fit.stdDev == 0.0)
        os << "\n" << in << "The curve fits exactly. The estimated residual variance is zero.\n";

    const auto interp = a.interpretation(ctx.rounded);
    if (!interp.empty()) os << "\n";
    for (const auto& line : interp) os << in << line << "\n";
    if (!a.notes.empty()) os << "\n";
    for (const auto& note : a.notes) os << in << "Note: " << note << "\n";

    // The table of residuals; columns padded in bytes, as v3.51's printf did.
    const std::string x(def.xName), y(def.yName);
    const bool arrhenius = a.model() == ModelId::Arrhenius;
    const std::string yhat = arrhenius ? "log10(vhat)" : y + "hat";
    const std::string residName = arrhenius ? "v-vhat" : y + "-" + yhat;  // v3.51's heading
    const std::string xh = with_unit(x, u.x), yh = with_unit(y, u.y);
    int xw = u.any ? width_for(xh, 10) + 2 : 12, yw = u.any ? width_for(yh, 10) + 2 : 12;
    int fitWidth = 14;
    if (xd > 6 || yd > 6) {
        for (size_t i = 0; i < a.data.size(); ++i) {
            xw = std::max(xw, static_cast<int>(fmt_g(a.data[i].x, xd).size()) + 2);
            yw = std::max(yw, static_cast<int>(fmt_g(a.data[i].y, yd).size()) + 2);
            fitWidth = std::max(fitWidth, static_cast<int>(fitted(i).size()) + 2);
        }
    }
    // With levels, a column for each point's, after x.
    const bool levels = !a.z.empty();
    const std::string zh(def.zName);
    const int zw = levels ? width_for(zh, 10) + 2 : 0;
    const bool weighted = !a.weights.empty();
    if (weighted)
        os << "\n" << in << "Weighted residual = residual x sqrt(weight). A star marks an absolute weighted residual"
           << " of at least 2 SD (" << sd_text(2.0 * sd) << ").\n";
    const std::string head = printf_str("%-10s%-*s%-*s%-*s%-*s%-14s%s", "Pair #", xw, xh.c_str(), zw,
                                        levels ? zh.c_str() : "", yw, yh.c_str(), fitWidth, yhat.c_str(), residName.c_str(),
                                        weighted ? "Weighted residual  >= 2 SD?" : "> 2 S.D. ?");
    os << "\n" << in << head << "\n";
    os << in << std::string(std::max<size_t>(72, head.size()), '-') << "\n";
    for (size_t i = 0; i < a.data.size(); ++i) {
        std::string line = printf_str(" %-9zu%-*s%-*s%-*s%-*s%-14s", i + 1, xw, fmt_g(a.data[i].x, xd).c_str(), zw,
                                      levels ? fmt_g(a.z[i]).c_str() : "", yw, fmt_g(a.data[i].y, yd).c_str(),
                                      fitWidth, fitted(i).c_str(), residual(a.resid[i]).c_str());
        if (weighted) line += printf_str("%-19s", residual(a.weighted_residual(i)).c_str());
        if (a.largeResidual[i]) line += "   *";
        while (!line.empty() && line.back() == ' ') line.pop_back();
        os << in << line << "\n";
    }
    os << "\n";
    for (const auto& line : a.residual_test_lines(ctx.rounded)) os << in << line << "\n";
    os << "\n" << std::string(76, '=') << "\n\n";
    return os.str();
}

}  // namespace

std::optional<int> report_number(const ReportOptions& opt, const ReportContext& ctx) {
    switch (opt.numbering) {
        case Numbering::Off: return std::nullopt;
        case Numbering::Sequential: return ctx.sequenceNumber;
        case Numbering::RunNumber: return ctx.runNumber;
    }
    return std::nullopt;
}

std::string parameter_unit(ModelId model, Role role, const std::string& xUnit, const std::string& yUnit) {
    const auto family = model_def(model).family;
    if (family == Family::Arrhenius) return {};
    // A progress curve's X is time and its Y the product formed: Km is a
    // concentration, in Y's unit, and Vmax a rate, Y per X.
    if (family == Family::Progress) {
        if (role == Role::HalfSat) return yUnit;
        if (role == Role::Vmax) return xUnit.empty() || yUnit.empty() ? std::string() : yUnit + " per " + xUnit;
        return {};
    }
    switch (role) {
        case Role::HalfSat:
        case Role::SubstrateKi:
        case Role::Dissociation:  // KiA, in [A]'s unit
        case Role::EnzymeConc: return xUnit;  // [E]t, in [I]'s unit (tight binding)
        case Role::RateConst: return xUnit.empty() ? std::string() : "1/" + xUnit;  // kinact; X is time
        case Role::Vmax:
        case Role::V0:
        case Role::Vmin:
        case Role::Intercept: return yUnit;
        case Role::Slope: return xUnit.empty() || yUnit.empty() ? std::string() : yUnit + " per " + xUnit;
        default: return {};
    }
}

std::string format_report(const Analysis& a, const ReportOptions& opt, const ReportContext& ctx) {
    switch (opt.format) {
        case ReportFormat::Short: return format_short(a, opt, ctx);
        case ReportFormat::Medium: return format_medium(a, opt, ctx);
        case ReportFormat::Long: return format_long(a, opt, ctx);
    }
    return {};
}

bool compatible_report(std::istream& file, const Analysis& a, const ReportOptions& opt, ReportContext ctx) {
    // Never join the next report to an unfinished row. Only the first line
    // and last byte are needed, even for a large series of runs.
    file.seekg(-1, std::ios::end);
    if (file.get() != '\n') return false;
    file.seekg(0);
    std::string heading;
    std::getline(file, heading);
    if (heading.starts_with("\xEF\xBB\xBF")) heading.erase(0, 3);
    if (heading.ends_with('\r')) heading.pop_back();
    if (opt.format == ReportFormat::Long) return heading.starts_with("    Experiment type: ");
    ctx.firstInFile = true;
    const auto expected = format_report(a, opt, ctx);
    return heading == expected.substr(0, expected.find('\n'));
}

// Today's local date in English, e.g. "Friday, November 13, 2026".
std::string today_string() {
    static const char* const days[] = {"Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday"};
    static const char* const months[] = {"January", "February", "March",     "April",   "May",      "June",
                                         "July",    "August",   "September", "October", "November", "December"};
    const std::time_t now = std::time(nullptr);
    std::tm tm{};
#ifdef _WIN32
    localtime_s(&tm, &now);
#else
    localtime_r(&now, &tm);
#endif
    return printf_str("%s, %s %d, %d", days[tm.tm_wday], months[tm.tm_mon], tm.tm_mday, tm.tm_year + 1900);
}

std::string report_format_name(ReportFormat f) {
    switch (f) {
        case ReportFormat::Short: return "Short (one line per run)";
        case ReportFormat::Medium: return "Medium (data and parameters)";
        case ReportFormat::Long: return "Long (full report with residuals)";
    }
    return {};
}

std::string numbering_name(Numbering n) {
    switch (n) {
        case Numbering::Off: return "Off";
        case Numbering::Sequential: return "Sequential";
        case Numbering::RunNumber: return "Use file run #";
    }
    return {};
}

}  // namespace kin
