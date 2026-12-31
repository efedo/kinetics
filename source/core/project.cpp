#include "core/project.hpp"
#include <set>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <utility>

namespace kin {
namespace {

constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();
constexpr const char* kTitle = "Kinetics analysis";

// Every digit, so that the values read back are the values saved. NaN is an
// empty cell. Write infinities explicitly so validation can flag them.
std::string number(double v) {
    if (std::isnan(v)) return {};
    if (std::isinf(v)) return v > 0 ? "inf" : "-inf";
    char buf[40];
    std::snprintf(buf, sizeof buf, "%.17g", v);
    return buf;
}

std::string_view trim(std::string_view s) {
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.front()))) s.remove_prefix(1);
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back()))) s.remove_suffix(1);
    return s;
}

// A name or unit on one line, as the format needs.
std::string one_line(const std::string& s) {
    std::string out;
    for (char c : s) out += (c == '\n' || c == '\r') ? ' ' : c;
    return out;
}

// The whole (trimmed) text as a number; strtod also accepts "inf" and "nan".
std::optional<double> to_number(std::string_view s) {
    s = trim(s);
    if (s.empty()) return std::nullopt;
    const std::string tmp(s);
    char* end = nullptr;
    const double v = std::strtod(tmp.c_str(), &end);
    if (end != tmp.c_str() + tmp.size()) return std::nullopt;
    return v;
}

// A recognised setting must parse completely. Missing settings keep defaults.
std::optional<int> to_int(std::string_view s) {
    const auto v = to_number(s);
    if (!v || !(std::fabs(*v) < 1e9) || std::trunc(*v) != *v) return std::nullopt;
    return static_cast<int>(*v);
}

std::optional<bool> to_flag(std::string_view s) {
    const auto v = to_int(s);
    if (!v || (*v != 0 && *v != 1)) return std::nullopt;
    return *v == 1;
}

// "key = value", or nothing for a line without '='. The key is lower-cased
// and split at the first '=', so a value (a run's name) may hold '='.
bool split_key(std::string_view line, std::string& key, std::string_view& value) {
    const size_t eq = line.find('=');
    if (eq == std::string_view::npos) return false;
    key.clear();
    for (char c : trim(line.substr(0, eq))) key += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    value = trim(line.substr(eq + 1));
    return true;
}

}  // namespace

// The settings first, then the runs: parse_project reads settings only
// before the first "run =" line.
std::string format_project(const Project& p) {
    const auto& def = model_def(p.model);
    // Format 2 when an older version would fit the file differently (see project.hpp).
    const bool v4 = !in_v351(p.model) || p.weighting != Weighting::None;
    std::string s = std::string(kTitle) + (v4 ? "\nformat = 2\n" : "\nformat = 1\n");
    s += "equation = " + std::string(1, def.letter) + "\n";
    s += "method = " + std::to_string(static_cast<int>(p.method)) + "\n";
    s += "estimates = " + std::to_string(static_cast<int>(p.guess)) + "\n";
    s += "iteration limit = " + std::to_string(p.maxIterations) + "\n";
    if (p.weighting != Weighting::None) s += std::string("weights = ") + weighting_name(p.weighting) + "\n";
    if (p.enzyme > 0.0) s += "enzyme = " + number(p.enzyme) + "\n";
    if (p.enzyme > 0.0 || p.rateTime != TimeUnit::Minute)
        s += std::string("rate time = ") + time_unit_name(p.rateTime) + "\n";
    if (p.assaySubstrate > 0.0) s += "assay substrate = " + number(p.assaySubstrate) + "\n";
    if (p.assayKm > 0.0) s += "assay km = " + number(p.assayKm) + "\n";
    if (!p.levelName.empty()) s += "level name = " + one_line(p.levelName) + "\n";
    s += "x unit = " + one_line(p.xUnit) + "\n";
    s += "y unit = " + one_line(p.yUnit) + "\n";
    for (size_t j = 0; j < p.params.size() && j < def.params.size(); ++j) {
        const auto& q = p.params[j];
        s += "parameter = " + std::string(def.params[j].name) + "; fixed = " + (q.fixed ? "1" : "0") +
             "; value = " + number(q.value) + "; min = " + number(q.min) + "; max = " + number(q.max);
        if (def.params[j].role == Role::V0 && q.fixed)
            s += std::string("; mean at zero = ") + (q.meanAtZero ? "1" : "0");
        s += "\n";
    }
    for (const auto& r : p.runs) {
        s += "\nrun = " + one_line(r.name) + "\n";
        s += std::string("fitted = ") + (r.fitted ? "1" : "0") + "\n";
        if (r.sourceNumber) s += "source number = " + std::to_string(*r.sourceNumber) + "\n";
        if (!r.citation.empty()) s += "citation = " + one_line(r.citation) + "\n";
        if (!r.fitError.empty()) s += "fit error = " + one_line(r.fitError) + "\n";
        if (r.level) s += "level = " + number(*r.level) + "\n";
        for (const auto& pt : r.points) s += number(pt.x) + ", " + number(pt.y) + "\n";
    }
    return s;
}

std::string_view citation_link(std::string_view citation) {
    constexpr std::string_view kScheme = "https://";
    const auto space = citation.find_last_of(" \t");
    const auto link = space == std::string_view::npos ? citation : citation.substr(space + 1);
    if (!link.starts_with(kScheme)) return {};
    const auto host = link.substr(kScheme.size(), link.find_first_of("/?#", kScheme.size()) - kScheme.size());
    auto alnum = [](char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9'); };
    // A name that ends in letters, as every public one does: browsers read one
    // that ends in a number (0x1 too) as an address, or refuse it.
    const auto dot = host.rfind('.');
    if (dot == std::string_view::npos || host.size() - dot < 3 || !alnum(host.front()) ||
        host.find("..") != std::string_view::npos ||
        !std::all_of(host.begin(), host.end(), [&](char c) { return alnum(c) || c == '.' || c == '-'; }) ||
        !std::all_of(host.begin() + static_cast<std::ptrdiff_t>(dot) + 1, host.end(),
                     [&](char c) { return alnum(c) && !(c >= '0' && c <= '9'); }))
        return {};
    if (!std::all_of(link.begin(), link.end(), [](char c) { return c > 0x20 && c < 0x7F; }) ||
        link.find_first_of("\"<>\\^`{|}") != std::string_view::npos)
        return {};
    return link;
}

bool has_project_signature(std::string_view text) {
    if (text.starts_with("\xEF\xBB\xBF")) text.remove_prefix(3);
    text = trim(text);
    return trim(text.substr(0, text.find('\n'))) == kTitle;
}

ProjectParse parse_project(std::string_view text) {
    ProjectParse out;
    // The lines, without a byte-order mark or carriage returns.
    if (text.substr(0, 3) == "\xEF\xBB\xBF") text.remove_prefix(3);
    std::vector<std::string_view> lines;
    for (size_t start = 0; start < text.size();) {
        size_t end = text.find('\n', start);
        if (end == std::string_view::npos) end = text.size();
        std::string_view line = text.substr(start, end - start);
        if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
        lines.push_back(line);
        start = end + 1;
    }
    size_t i = 0;
    while (i < lines.size() && trim(lines[i]).empty()) ++i;
    if (i >= lines.size() || trim(lines[i]) != kTitle) {
        out.error = "Not a Kinetics analysis file: it should start with the line 'Kinetics analysis'.";
        return out;
    }
    ++i;

    Project p;
    // The parameters as named in the file; matched to the equation after the
    // loop, since the equation line may come after them.
    // A parameter line's fields; one left out keeps the equation's default.
    struct ParamLine {
        size_t line = 0;
        std::optional<bool> fixed, meanAtZero;
        std::optional<double> value, min, max;
    };
    std::vector<std::pair<std::string, ParamLine>> params;
    ProjectRun* run = nullptr;
    std::set<std::string> keys;
    auto invalid = [](size_t line, const std::string& reason) {
        return ProjectParse{std::nullopt, "Line " + std::to_string(line) + ": " + reason + "."};
    };
    for (; i < lines.size(); ++i) {
        const auto line = trim(lines[i]);
        if (line.empty() || line.front() == '#') continue;
        std::string key;
        std::string_view value;
        if (split_key(line, key, value)) {
            auto badValue = [&] { return invalid(i + 1, "invalid " + key + " '" + std::string(value) + "'"); };
            if (key.empty() || !std::isalpha(static_cast<unsigned char>(key.front())) ||
                key.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789 _-") != std::string::npos)
                return invalid(i + 1, "expected a setting name or a point (x, y)");
            if (key != "run" && key != "parameter" && !keys.insert(key).second)
                return invalid(i + 1, "duplicate " + key);
            if (key == "run") {
                keys.clear();
                p.runs.push_back(ProjectRun{std::string(value), {}, false, std::nullopt});
                run = &p.runs.back();
                continue;
            } else if (key == "source number") {
                if (!run || !to_int(value)) return badValue();
                run->sourceNumber = to_int(value);
                continue;
            } else if (key == "citation") {
                // It is shown to the user and may end in a link, so nothing in it may be hidden.
                const bool plain = std::none_of(value.begin(), value.end(), [](char c) {
                    return static_cast<unsigned char>(c) < 0x20 || c == 0x7F;
                });
                if (!run || !plain) return invalid(i + 1, "invalid citation");
                run->citation = std::string(value);
                continue;
            } else if (key == "fit error") {
                if (!run || value.empty()) return badValue();
                run->fitError = std::string(value);
                continue;
            } else if (key == "fitted") {
                const auto flag = to_flag(value);
                if (!run || !flag) return badValue();
                run->fitted = *flag;
                continue;
            } else if (key == "level") {
                const auto level = to_number(value);
                if (!run || !level || !std::isfinite(*level)) return badValue();
                run->level = *level;
                continue;
            }
            if (key == "format") {
                const auto format = to_int(value);
                if (!format || *format < 1) return badValue();
                if (*format > 2)
                    return invalid(i + 1, "this analysis was saved by a newer version of Kinetics (format " +
                                              std::string(value) + ")");
            } else if (key == "equation") {
                if (value.size() != 1 || !model_from_letter(value[0]))
                    return invalid(i + 1, "unknown equation '" + std::string(value) + "'");
                p.model = *model_from_letter(value[0]);
            } else if (key == "method" || key == "estimates") {
                const auto mode = to_int(value);
                if (!mode || (*mode != 1 && *mode != 2)) return badValue();
                if (key == "method") p.method = static_cast<Method>(*mode);
                else p.guess = static_cast<GuessMode>(*mode);
            } else if (key == "iteration limit") {
                const auto limit = to_int(value);
                if (!limit || *limit < 0) return badValue();
                p.maxIterations = *limit;
            } else if (key == "weights") {
                std::optional<Weighting> parsed;
                for (auto w : {Weighting::None, Weighting::InverseY, Weighting::InverseY2, Weighting::ReplicateSd})
                    if (value == weighting_name(w)) parsed = w;
                if (!parsed) return badValue();
                p.weighting = *parsed;
            } else if (key == "enzyme" || key == "assay substrate" || key == "assay km") {
                const auto concentration = to_number(value);
                if (!concentration || !std::isfinite(*concentration) || *concentration < 0) return badValue();
                if (key == "enzyme") p.enzyme = *concentration;
                else if (key == "assay substrate") p.assaySubstrate = *concentration;
                else p.assayKm = *concentration;
            } else if (key == "rate time") {
                std::optional<TimeUnit> parsed;
                for (auto u : {TimeUnit::Second, TimeUnit::Minute, TimeUnit::Hour})
                    if (value == time_unit_name(u)) parsed = u;
                if (!parsed) return badValue();
                p.rateTime = *parsed;
            } else if (key == "level name") {
                p.levelName = std::string(value);
            } else if (key == "x unit") {
                p.xUnit = std::string(value);
            } else if (key == "y unit") {
                p.yUnit = std::string(value);
            } else if (key == "parameter") {
                // "Km; fixed = 0; value = 0; min = 0; max = 1e+30". A field left
                // out keeps the equation's default (applied below).
                std::string name;
                ParamLine q;
                q.line = i + 1;
                size_t start = 0;
                bool first = true;
                while (start <= value.size()) {
                    size_t semi = value.find(';', start);
                    if (semi == std::string_view::npos) semi = value.size();
                    const auto field = trim(value.substr(start, semi - start));
                    if (first) {
                        name = std::string(field);
                        first = false;
                    } else {
                        std::string k;
                        std::string_view v;
                        if (!split_key(field, k, v)) return badValue();
                        if (k == "fixed" || k == "mean at zero") {
                            auto& dest = k == "fixed" ? q.fixed : q.meanAtZero;
                            if (dest) return badValue();
                            dest = to_flag(v);
                            if (!dest) return badValue();
                        } else if (k == "value" || k == "min" || k == "max") {
                            auto& dest = k == "value" ? q.value : k == "min" ? q.min : q.max;
                            if (dest) return badValue();
                            dest = to_number(v);
                            if (!dest || !std::isfinite(*dest)) return badValue();
                        } else return badValue();
                    }
                    start = semi + 1;
                }
                params.emplace_back(name, q);
            } else {
                continue;  // unknown settings are reserved for later versions
            }
            if (run) return invalid(i + 1, key + " must precede the first run");
            continue;
        }
        if (!run) return invalid(i + 1, "expected a run before the first point");
        // A point: "x, y", either of which may be empty.
        const size_t comma = line.find(',');
        const auto xs = comma == std::string_view::npos ? line : line.substr(0, comma);
        const auto ys = comma == std::string_view::npos ? std::string_view() : line.substr(comma + 1);
        const auto x = to_number(xs), y = to_number(ys);
        if ((!trim(xs).empty() && (!x || !std::isfinite(*x))) ||
            (!trim(ys).empty() && (!y || !std::isfinite(*y)))) {
            out.error = "Line " + std::to_string(i + 1) + " is not a point (x, y): '" + std::string(line) + "'.";
            return out;
        }
        run->points.push_back({x.value_or(kNaN), y.value_or(kNaN)});
    }

    // The parameters as saved, when they are the equation's.
    const auto& def = model_def(p.model);
    p.params = default_param_settings(p.model);
    // An absent parameter list is allowed. A supplied list must match in full.
    for (size_t j = 0; j < params.size(); ++j) {
        const auto& [name, q] = params[j];
        if (j >= def.params.size() || name != def.params[j].name)
            return invalid(q.line, "unexpected parameter '" + name + "' for " + std::string(def.shortName));
        const auto& pd = def.params[j];
        auto& d = p.params[j];
        if (q.fixed) d.fixed = *q.fixed;
        if (q.value) d.value = *q.value;
        if (q.min) d.min = *q.min;
        if (q.max) d.max = *q.max;
        if (def.family == Family::Linear && (d.min != pd.min || d.max != pd.max))
            return invalid(q.line, "linear regression does not support bounds on " + name);
        if (d.min > d.max) return invalid(q.line, "lower bound exceeds upper bound for " + name);
        if (d.fixed && !pd.fixable) return invalid(q.line, name + " cannot be fixed");
        if (q.meanAtZero && (!d.fixed || pd.role != Role::V0))
            return invalid(q.line, "unexpected mean at zero for " + name);
        // Old files took v0 from zero-concentration observations. A0 is a
        // starting activity, so an existing explicit value must be honoured.
        if (d.fixed && pd.role == Role::V0)
            d.meanAtZero = q.meanAtZero.value_or(p.model != ModelId::Inactivation);
    }
    if (!params.empty() && params.size() < def.params.size())
        return invalid(params.back().second.line, "incomplete parameter list, expected " +
                                                   std::string(def.params[params.size()].name) + " next");
    if (p.runs.empty()) p.runs.push_back(ProjectRun{"Run 1", {}, false, std::nullopt});
    out.project = std::move(p);
    return out;
}

}  // namespace kin
