#include "core/plots.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

namespace kin {
namespace {

constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();
constexpr int kCurveSamples = 400;  // per curve, evenly spaced in plot X

// "log10[S]" for a bracketed name, "log10(v)" otherwise.
std::string log_label(std::string_view name) {
    if (!name.empty() && name.front() == '[') return "log10" + std::string(name);
    return "log10(" + std::string(name) + ")";
}

std::string half_sat_name(ModelId m) {
    const auto i = param_index(m, Role::HalfSat);
    return i ? std::string(model_def(m).params[static_cast<size_t>(*i)].name) : "Km";
}

bool is_inhibition(ModelId m) { return model_def(m).family == Family::Inhibition; }

// What the transforms need from the fit; `p` refers into the Analysis.
struct Ctx {
    ModelId m;
    const std::vector<double>& p;
    double K;  // half-saturation constant (1 without one)
    double V;  // Vmax, or v0 for the equations without a Vmax (v3.51 get_yplot); 1 without either
};

Ctx make_ctx(const Analysis& a) {
    const ModelId m = a.model();
    const auto& p = a.fit.p;
    const auto iK = param_index(m, Role::HalfSat);
    auto iV = param_index(m, Role::Vmax);
    if (!iV) iV = param_index(m, Role::V0);
    return {m, p, iK ? p[static_cast<size_t>(*iK)] : 1.0, iV ? p[static_cast<size_t>(*iV)] : 1.0};
}

// Plot X (tx) and Y (ty) of a point (x, y) in the data's units: NaN where the
// transform is undefined (a reciprocal of 0, a log of a value <= 0, T at or
// below absolute zero). Negative values are transformed where defined.
double tx(PlotType t, const Ctx& c, double x, double y) {
    switch (t) {
        case PlotType::Normal:
        case PlotType::HanesWoolf:
        case PlotType::Job: return x;
        case PlotType::LineweaverBurk: return x != 0.0 ? 1.0 / x : kNaN;
        case PlotType::EadieHofstee: return y;
        case PlotType::Hill:
        case PlotType::LogLog: return x > 0.0 ? std::log10(x) : kNaN;
        case PlotType::Saturation: return (x > 0.0 && c.K > 0.0) ? std::log10(x / c.K) : kNaN;
        case PlotType::Arrhenius: return x > -kKelvinOffset ? 1.0 / (x + kKelvinOffset) : kNaN;
        case PlotType::Residual: return kNaN;  // GCOV_EXCL_LINE: make_plot draws residuals itself
    }
    return kNaN;
}

double ty(PlotType t, const Ctx& c, double x, double y) {
    switch (t) {
        case PlotType::Normal:
        case PlotType::Arrhenius: return y;
        case PlotType::LineweaverBurk: return y != 0.0 ? 1.0 / y : kNaN;
        case PlotType::HanesWoolf: return y != 0.0 ? x / y : kNaN;
        case PlotType::EadieHofstee: return x != 0.0 ? y / x : kNaN;
        case PlotType::Hill: return (y > 0.0 && y < c.V) ? std::log10((c.V - y) / y) : kNaN;
        case PlotType::LogLog: return y > 0.0 ? std::log10(y) : kNaN;
        case PlotType::Saturation: return c.V > 0.0 ? y / c.V : kNaN;
        case PlotType::Job: return y > 0.0 ? c.V / y : kNaN;
        case PlotType::Residual: return kNaN;  // GCOV_EXCL_LINE: make_plot draws residuals itself
    }
    return kNaN;
}

// Raw x for a plot X coordinate (not used for Eadie-Hofstee, whose X is v).
double inverse_x(PlotType t, const Ctx& c, double X) {
    switch (t) {
        case PlotType::Normal:
        case PlotType::HanesWoolf:
        case PlotType::Job: return X;
        case PlotType::LineweaverBurk: return X != 0.0 ? 1.0 / X : kNaN;
        case PlotType::Hill:
        case PlotType::LogLog: return std::pow(10.0, X);
        case PlotType::Saturation: return c.K * std::pow(10.0, X);
        case PlotType::Arrhenius: return X != 0.0 ? 1.0 / X - kKelvinOffset : kNaN;
        default: return kNaN;  // GCOV_EXCL_LINE: not used for Eadie-Hofstee or residual plots
    }
}

// Where the fitted curve meets Y = 0, in plot units (v3.51 return_x_at_y0,
// which transformed some of these values twice). The linearised plots'
// intercepts (-1/K, -K, V) are those of the Michaelis-Menten and Hill forms;
// Hill and LogLog read the curve where v = V/2 and v = 1.
std::optional<double> x_intercept(PlotType t, const Ctx& c) {
    if (is_inhibition(c.m) || c.m == ModelId::Arrhenius) return std::nullopt;
    // Substrate inhibition's linearised curves bend back, so -1/Km, -Km and
    // Vmax are not where they meet Y = 0.
    if (c.m == ModelId::SubstrateInhibition &&
        (t == PlotType::LineweaverBurk || t == PlotType::HanesWoolf || t == PlotType::EadieHofstee))
        return std::nullopt;
    std::optional<double> raw;
    switch (t) {
        case PlotType::Normal:
            raw = inverse(c.m, 0.0, c.p);
            return raw;
        case PlotType::LineweaverBurk:
            if (c.K != 0.0) return -1.0 / c.K;
            return std::nullopt;
        case PlotType::HanesWoolf: return -c.K;
        case PlotType::EadieHofstee: return c.V;
        case PlotType::Hill:
            raw = inverse(c.m, 0.5 * c.V, c.p);
            break;
        case PlotType::LogLog:
            raw = inverse(c.m, 1.0, c.p);
            break;
        default: return std::nullopt;
    }
    if (raw && *raw > 0.0) return std::log10(*raw);
    return std::nullopt;
}

// Widens [lo, hi] to take in v; non-finite values are ignored.
void include(double v, double& lo, double& hi) {
    if (!std::isfinite(v)) return;
    lo = std::min(lo, v);
    hi = std::max(hi, v);
}

// A 5% margin each side. An empty range becomes 0..1; a single value gets a
// span of 20% of itself (1 at zero).
void pad(double& lo, double& hi) {
    if (!(lo <= hi)) {
        lo = 0.0;
        hi = 1.0;
        return;
    }
    double span = hi - lo;
    if (span == 0.0) span = (lo != 0.0) ? std::fabs(lo) * 0.2 : 1.0;
    lo -= 0.05 * span;
    hi += 0.05 * span;
}

}  // namespace

std::vector<PlotType> available_plots(ModelId model) {
    using P = PlotType;
    switch (model_def(model).family) {
        case Family::MichaelisMenten:
        case Family::Hill:
        case Family::Activation:
            return {P::Normal, P::LineweaverBurk, P::HanesWoolf, P::EadieHofstee, P::Hill,
                    P::LogLog, P::Saturation, P::Residual};
        case Family::Inhibition: return {P::Normal, P::Saturation, P::Job, P::Residual};
        case Family::Arrhenius: return {P::Normal, P::Arrhenius, P::Residual};
        case Family::Linear: return {P::Normal, P::LogLog, P::Residual};
        // Each run's straight line on the double-reciprocal plot shows the
        // kind of inhibition (or of two-substrate mechanism) by where the
        // lines meet.
        case Family::InhibitionMechanism:
        case Family::TwoSubstrates: return {P::Normal, P::LineweaverBurk, P::Residual};
        case Family::PhProfile:
        case Family::Inactivation:
        case Family::Progress: return {P::Normal, P::Residual};
    }
    return {P::Normal};  // GCOV_EXCL_LINE: every family is handled above
}

std::string plot_x_label(PlotType t, ModelId m) {
    const auto& def = model_def(m);
    const std::string x(def.xName), y(def.yName);
    switch (t) {
        case PlotType::Normal:
        case PlotType::HanesWoolf:
        case PlotType::Job: return x;
        case PlotType::LineweaverBurk: return "1/" + x;
        case PlotType::EadieHofstee: return y;
        case PlotType::Hill:
        case PlotType::LogLog: return log_label(x);
        case PlotType::Saturation: return "log10(" + x + "/" + half_sat_name(m) + ")";
        case PlotType::Arrhenius: return "1/T (1/K)";
        case PlotType::Residual: return "Fitted " + y;
    }
    return x;
}

std::string plot_y_label(PlotType t, ModelId m) {
    const auto& def = model_def(m);
    const std::string x(def.xName), y(def.yName);
    switch (t) {
        case PlotType::Normal:
        case PlotType::Arrhenius: return y;
        case PlotType::LineweaverBurk: return "1/" + y;
        case PlotType::HanesWoolf: return x + "/" + y;
        case PlotType::EadieHofstee: return y + "/" + x;
        case PlotType::Hill: return "log10((Vmax - v)/v)";
        case PlotType::LogLog: return log_label(y);
        case PlotType::Saturation: return is_inhibition(m) ? "v/v0" : "v/Vmax";
        case PlotType::Job: return "v0/v";
        case PlotType::Residual: return "Residual (" + y + " - fitted)";
    }
    return y;
}

std::string plot_name(PlotType t, ModelId m) {
    const std::string axes = " (" + plot_y_label(t, m) + " vs. " + plot_x_label(t, m) + ")";
    switch (t) {
        case PlotType::Normal: return "Normal" + axes;
        case PlotType::LineweaverBurk: return "Double-reciprocal" + axes;
        case PlotType::HanesWoolf: return "Hanes-Woolf" + axes;
        case PlotType::EadieHofstee: return "Eadie-Hofstee" + axes;
        case PlotType::Hill: return "Hill" + axes;
        case PlotType::LogLog: return "Log-log" + axes;
        case PlotType::Saturation: return "Saturation" + axes;
        case PlotType::Job: return "Job plot for inhibition" + axes;
        case PlotType::Arrhenius: return "Arrhenius" + axes;
        case PlotType::Residual: return "Residuals" + axes;
    }
    return "Plot";
}

PlotOptions default_plot_options(PlotType t, ModelId m) {
    PlotOptions o;  // v3.51: origin on, line extended to both axes
    const Family f = model_def(m).family;
    if (f == Family::Hill || f == Family::Activation) {
        if (t == PlotType::HanesWoolf) o.extendToXIntercept = false;
        if (t == PlotType::EadieHofstee) o.extendToXIntercept = o.extendToYAxis = false;
    } else if (f == Family::Inhibition) {
        if (t == PlotType::Job) o.extendToXIntercept = false;
    } else if (f == Family::Arrhenius || f == Family::PhProfile) {
        o.extendToXIntercept = o.extendToYAxis = false;
        o.includeOrigin = false;  // the origin is far from 1/T, or pH, data
    } else if (f == Family::Inactivation || f == Family::Progress) {
        o.extendToXIntercept = false;
    }
    if (t == PlotType::Saturation) o.extendToXIntercept = false;
    if (t == PlotType::Residual) o.extendToXIntercept = o.extendToYAxis = false;
    return o;
}

PlotData make_plot(const Analysis& a, PlotType t, const PlotOptions& opt) {
    PlotData pd;
    const ModelId m = a.model();
    pd.xLabel = plot_x_label(t, m);
    pd.yLabel = plot_y_label(t, m);
    const Ctx c = make_ctx(a);
    const bool levels = !a.z.empty();

    for (size_t i = 0; i < a.data.size(); ++i) {
        const auto& pt = a.data[i];
        if (levels) pd.pz.push_back(a.z[i]);
        if (t == PlotType::Residual) {
            pd.px.push_back(a.yhat[i]);
            pd.py.push_back(a.resid[i]);
        } else {
            pd.px.push_back(tx(t, c, pt.x, pt.y));
            pd.py.push_back(ty(t, c, pt.x, pt.y));
        }
        pd.labels.push_back(static_cast<int>(i) + 1);
    }

    // The data's extent, from the points that have both coordinates.
    double xlo = INFINITY, xhi = -INFINITY, ylo = INFINITY, yhi = -INFINITY;
    for (size_t i = 0; i < pd.px.size(); ++i) {
        if (!std::isfinite(pd.px[i]) || !std::isfinite(pd.py[i])) continue;
        include(pd.px[i], xlo, xhi);
        include(pd.py[i], ylo, yhi);
    }

    if (t == PlotType::Residual) {
        pd.zeroLine = true;
    } else if (xlo <= xhi) {
        // The curve's X range, [xs, xe]: the data's, widened as the options ask.
        double xs = xlo, xe = xhi;
        if (opt.extendToYAxis) {
            xs = std::min(xs, 0.0);
            xe = std::max(xe, 0.0);
        }
        // The levels, each once (analyse() sorts a.z, which std::unique needs).
        std::vector<double> zs(a.z);
        zs.erase(std::unique(zs.begin(), zs.end()), zs.end());
        if (!levels) {
            pd.xIntercept = x_intercept(t, c);
            if (opt.extendToXIntercept && pd.xIntercept && std::isfinite(*pd.xIntercept)) {
                xs = std::min(xs, *pd.xIntercept);
                xe = std::max(xe, *pd.xIntercept);
            }
        } else if (t == PlotType::LineweaverBurk && opt.extendToXIntercept && xlo < xhi) {
            // Each level's line, which is straight, out to where it meets
            // Y = 0, so that one sees where the lines cross; not when that
            // is far beyond the data (lines all but parallel).
            for (double z : zs) {
                // The line through its values at the data's extreme 1/[S], and where it meets Y = 0.
                const double y1 = ty(t, c, 1.0 / xlo, evaluate(m, 1.0 / xlo, z, c.p));
                const double y2 = ty(t, c, 1.0 / xhi, evaluate(m, 1.0 / xhi, z, c.p));
                const double slope = (y2 - y1) / (xhi - xlo);
                const double x0 = xlo - y1 / slope;
                if (std::isfinite(x0) && slope > 0.0 && x0 > xlo - 20.0 * (xhi - xlo)) xs = std::min(xs, x0);
            }
        }
        const double dataYSpan = std::max(yhi - ylo, std::fabs(yhi) * 1e-3 + 1e-300);
        double cylo = INFINITY, cyhi = -INFINITY, cxlo = INFINITY, cxhi = -INFINITY;
        // Samples the curve at level z evenly in plot X: X back to x, then the
        // equation, then both transforms (Eadie-Hofstee, whose X is v, finds x
        // from v by the inverse). A sample without both coordinates is a gap.
        auto sample = [&](double z, std::vector<double>& outX, std::vector<double>& outY) {
            for (int k = 0; k < kCurveSamples; ++k) {
                const double X = xs + (xe - xs) * k / (kCurveSamples - 1);
                double x, y;
                if (t == PlotType::EadieHofstee) {
                    y = X;
                    const auto inv = inverse(m, y, c.p);
                    x = inv ? *inv : kNaN;
                } else {
                    x = inverse_x(t, c, X);
                    y = std::isfinite(x) ? evaluate(m, x, z, c.p) : kNaN;
                }
                double cx = std::isfinite(x) && std::isfinite(y) ? tx(t, c, x, y) : kNaN;
                double cy = std::isfinite(cx) ? ty(t, c, x, y) : kNaN;
                if (!std::isfinite(cy)) cx = cy = kNaN;
                outX.push_back(cx);
                outY.push_back(cy);
                // Let the curve widen the axes, but not without limit where
                // it runs off towards an asymptote.
                if (std::isfinite(cy) && cy > ylo - 2.0 * dataYSpan && cy < yhi + 2.0 * dataYSpan) {
                    include(cy, cylo, cyhi);
                    include(cx, cxlo, cxhi);
                }
            }
        };
        if (levels) {
            for (double z : zs) {
                PlotData::Curve curve;
                curve.z = z;
                sample(z, curve.x, curve.y);
                pd.curves.push_back(std::move(curve));
            }
        } else {
            sample(0.0, pd.cx, pd.cy);
        }
        include(cylo, ylo, yhi);
        include(cyhi, ylo, yhi);
        include(cxlo, xlo, xhi);
        include(cxhi, xlo, xhi);
    }

    if (opt.includeOrigin) {
        include(0.0, xlo, xhi);
        include(0.0, ylo, yhi);
    }
    pad(xlo, xhi);
    pad(ylo, yhi);
    pd.xmin = xlo;
    pd.xmax = xhi;
    pd.ymin = ylo;
    pd.ymax = yhi;
    return pd;
}

std::pair<double, double> plot_coordinates(const Analysis& a, PlotType t, double x, double y) {
    if (t == PlotType::Residual) return {kNaN, kNaN};
    const Ctx c = make_ctx(a);
    return {tx(t, c, x, y), ty(t, c, x, y)};
}

}  // namespace kin
