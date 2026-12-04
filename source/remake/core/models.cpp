#include "core/models.hpp"

#include <array>
#include <cmath>
#include <limits>
#include <stdexcept>

#include "core/autodiff.hpp"

namespace kin {
namespace {

constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();

// Bounds used by the original program (KIN_EDIT.CPP select_parameters).
constexpr double kLo = 1e-6;
constexpr double kHi = 1e6;

const std::vector<ModelDef>& models() {
    static const std::vector<ModelDef> defs = {
        {ModelId::MichaelisMenten, 'a', "Michaelis-Menten equation", "Michaelis-Menten",
         "v = Vmax·[S] / (Km + [S])", Family::MichaelisMenten, "[S]", "v", "",
         {{"Km", Role::HalfSat, kLo, kHi, true}, {"Vmax", Role::Vmax, kLo, kHi, true}}},

        {ModelId::HillGt0, 'b', "Hill equation with h > 0", "Hill eqn (>0)",
         "v = Vmax·[S]^h / (Km^h + [S]^h)", Family::Hill, "[S]", "v", "",
         {{"Km", Role::HalfSat, kLo, kHi, true},
          {"h", Role::HillCoeff, 0.01, 20.0, true},
          {"Vmax", Role::Vmax, kLo, kHi, true}}},

        {ModelId::HillGe1, 'c', "Hill equation with h ≥ 1", "Hill eqn (≥1)",
         "v = Vmax·[S]^h / (Km^h + [S]^h),  h ≥ 1", Family::Hill, "[S]", "v", "",
         {{"Km", Role::HalfSat, kLo, kHi, true},
          {"h", Role::HillCoeff, 1.0, 20.0, true},
          {"Vmax", Role::Vmax, kLo, kHi, true}}},

        {ModelId::ActivatorGt0, 'd', "Activator equation with h > 0", "Activation eqn (>0)",
         "v = v0 + (Vmax − v0)·[A]^h / (Ka^h + [A]^h)", Family::Activation, "[A]", "v", "",
         {{"Ka", Role::HalfSat, kLo, kHi, true},
          {"h", Role::HillCoeff, 0.01, 20.0, true},
          {"Vmax", Role::Vmax, kLo, kHi, true},
          {"v0", Role::V0, kLo, kHi, true}}},

        {ModelId::ActivatorGe1, 'e', "Activator equation with h ≥ 1", "Activation eqn (≥1)",
         "v = v0 + (Vmax − v0)·[A]^h / (Ka^h + [A]^h),  h ≥ 1", Family::Activation, "[A]", "v", "",
         {{"Ka", Role::HalfSat, kLo, kHi, true},
          {"h", Role::HillCoeff, 1.0, 20.0, true},
          {"Vmax", Role::Vmax, kLo, kHi, true},
          {"v0", Role::V0, kLo, kHi, true}}},

        {ModelId::ActivatorEq1, 'f', "Activator equation with h = 1", "Activation eqn (=1)",
         "v = v0 + (Vmax − v0)·[A] / (Ka + [A])", Family::Activation, "[A]", "v", "",
         {{"Ka", Role::HalfSat, kLo, kHi, true},
          {"Vmax", Role::Vmax, kLo, kHi, true},
          {"v0", Role::V0, kLo, kHi, true}}},

        {ModelId::InhibitionLinear, 'g', "Linear inhibition equation", "Linear inhibition",
         "v = v0·I50 / (I50 + [I])", Family::Inhibition, "[I]", "v", "",
         {{"I50", Role::HalfSat, kLo, kHi, true}, {"v0", Role::V0, kLo, kHi, true}}},

        {ModelId::InhibitionI50, 'h', "Non-linear inhibition equation: gives I50",
         "Non-linear inhibition (I50)",
         "v = v0 − (v0 − vmin)·[I]^h / ([I]^h + I50^h·(1 − 2·vmin/v0))", Family::Inhibition,
         "[I]", "v", "",
         {{"I50", Role::HalfSat, kLo, kHi, true},
          {"h", Role::HillCoeff, 0.01, 20.0, true},
          {"vmin", Role::Vmin, kLo, kHi, true},
          {"v0", Role::V0, kLo, kHi, true}}},

        {ModelId::InhibitionK50, 'i', "Non-linear inhibition equation: gives K50",
         "Non-linear inhibition (K50)",
         "v = v0 − (v0 − vmin)·[I]^h / (K50^h + [I]^h)", Family::Inhibition, "[I]", "v", "",
         {{"K50", Role::HalfSat, kLo, kHi, true},
          {"h", Role::HillCoeff, 0.01, 20.0, true},
          {"vmin", Role::Vmin, kLo, kHi, true},
          {"v0", Role::V0, kLo, kHi, true}}},

        // The original lower bound of 1e-6 on log10(A) rejected valid fits
        // whenever velocities were measured in large units; widened here.
        {ModelId::Arrhenius, 'j', "Arrhenius equation (temperature curve)", "Arrhenius eqn",
         "log10(v) = log10(A) − Ea / (2.303·R·(T + 273.15))", Family::Arrhenius, "T (°C)",
         "log10(v)", "",
         {{"log10(A)", Role::LogA, -100.0, 100.0, false},
          {"Ea (kcal/mol)", Role::Ea, kLo, 200.0, false}}},

        {ModelId::Linear, 'k', "Linear regression (Y vs. X)", "Linear regression",
         "Y = Intercept + Slope·X", Family::Linear, "X", "Y", "",
         {{"Intercept", Role::Intercept, -kHi, kHi, true},
          {"Slope", Role::Slope, -kHi, kHi, false}}},

        // Version 4. Haldane's equation: a second substrate molecule binds
        // the enzyme-substrate complex and stops it, with dissociation
        // constant Ksi. Large Ksi gives the Michaelis-Menten equation.
        {ModelId::SubstrateInhibition, 'l', "Substrate inhibition equation", "Substrate inhibition",
         "v = Vmax·[S] / (Km + [S]·(1 + [S]/Ksi))", Family::MichaelisMenten, "[S]", "v", "",
         {{"Km", Role::HalfSat, kLo, kHi, true},
          {"Ksi", Role::SubstrateKi, kLo, kHi, true},
          {"Vmax", Role::Vmax, kLo, kHi, true}}},

        // Version 4: the kinds of inhibition, fitted to runs over [S] at
        // several [I] (each run's level).
        {ModelId::Competitive, 'm', "Competitive inhibition (runs at several [I])", "Competitive inhibition",
         "v = Vmax·[S] / (Km·(1 + [I]/Kic) + [S])", Family::InhibitionMechanism, "[S]", "v", "[I]",
         {{"Km", Role::HalfSat, kLo, kHi, true},
          {"Kic", Role::InhibitorConst, kLo, kHi, true},
          {"Vmax", Role::Vmax, kLo, kHi, true}}},
        {ModelId::Uncompetitive, 'n', "Uncompetitive inhibition (runs at several [I])", "Uncompetitive inhibition",
         "v = Vmax·[S] / (Km + [S]·(1 + [I]/Kiu))", Family::InhibitionMechanism, "[S]", "v", "[I]",
         {{"Km", Role::HalfSat, kLo, kHi, true},
          {"Kiu", Role::InhibitorConst, kLo, kHi, true},
          {"Vmax", Role::Vmax, kLo, kHi, true}}},
        {ModelId::Noncompetitive, 'o', "Noncompetitive inhibition (runs at several [I])", "Noncompetitive inhibition",
         "v = Vmax·[S] / ((Km + [S])·(1 + [I]/Ki))", Family::InhibitionMechanism, "[S]", "v", "[I]",
         {{"Km", Role::HalfSat, kLo, kHi, true},
          {"Ki", Role::InhibitorConst, kLo, kHi, true},
          {"Vmax", Role::Vmax, kLo, kHi, true}}},
        {ModelId::MixedInhibition, 'p', "Mixed inhibition (runs at several [I])", "Mixed inhibition",
         "v = Vmax·[S] / (Km·(1 + [I]/Kic) + [S]·(1 + [I]/Kiu))", Family::InhibitionMechanism, "[S]", "v", "[I]",
         {{"Km", Role::HalfSat, kLo, kHi, true},
          {"Kic", Role::InhibitorConst, kLo, kHi, true},
          {"Kiu", Role::InhibitorConst, kLo, kHi, true},
          {"Vmax", Role::Vmax, kLo, kHi, true}}},

        // Two substrates: runs over [A] at several [B].
        {ModelId::PingPong, 'q', "Ping-pong, two substrates (runs at several [B])", "Ping-pong",
         "v = Vmax·[A]·[B] / (KmB·[A] + KmA·[B] + [A]·[B])", Family::TwoSubstrates, "[A]", "v", "[B]",
         {{"KmA", Role::HalfSat, kLo, kHi, true},
          {"KmB", Role::SecondHalfSat, kLo, kHi, true},
          {"Vmax", Role::Vmax, kLo, kHi, true}}},
        {ModelId::Sequential, 'r', "Sequential, two substrates (runs at several [B])", "Sequential",
         "v = Vmax·[A]·[B] / (KiA·KmB + KmB·[A] + KmA·[B] + [A]·[B])", Family::TwoSubstrates, "[A]", "v", "[B]",
         {{"KiA", Role::Dissociation, kLo, kHi, true},
          {"KmA", Role::HalfSat, kLo, kHi, true},
          {"KmB", Role::SecondHalfSat, kLo, kHi, true},
          {"Vmax", Role::Vmax, kLo, kHi, true}}},

        // An inhibitor that binds so tightly that it depletes: Morrison's
        // equation, with the enzyme's concentration (held fixed by default).
        {ModelId::TightBinding, 's', "Tight-binding inhibition (Morrison)", "Tight-binding inhibition",
         "v = v0·(1 − ((E + [I] + K) − √((E + [I] + K)² − 4·E·[I])) / (2·E)),  K = Ki,app, E = [E]t",
         Family::Inhibition, "[I]", "v", "",
         {{"Ki,app", Role::HalfSat, kLo, kHi, true},
          {"v0", Role::V0, kLo, kHi, true},
          {"[E]t", Role::EnzymeConc, 0.0, kHi, true}}},

        // Rate over pH: one or two ionisations that stop the enzyme.
        {ModelId::PhBell, 't', "pH profile (bell)", "pH profile",
         "v = Vmax / (1 + 10^(pKa1 − pH) + 10^(pH − pKa2))", Family::PhProfile, "pH", "v", "",
         {{"pKa1", Role::Pka, -2.0, 16.0, true},
          {"pKa2", Role::Pka, -2.0, 16.0, true},
          {"Vmax", Role::Vmax, kLo, kHi, true}}},
        {ModelId::PhAcidLimb, 'u', "pH profile, acid limb only", "pH profile (acid limb)",
         "v = Vmax / (1 + 10^(pKa1 − pH))", Family::PhProfile, "pH", "v", "",
         {{"pKa1", Role::Pka, -2.0, 16.0, true},
          {"Vmax", Role::Vmax, kLo, kHi, true}}},
        {ModelId::PhAlkalineLimb, 'v', "pH profile, alkaline limb only", "pH profile (alkaline limb)",
         "v = Vmax / (1 + 10^(pH − pKa2))", Family::PhProfile, "pH", "v", "",
         {{"pKa2", Role::Pka, -2.0, 16.0, true},
          {"Vmax", Role::Vmax, kLo, kHi, true}}},

        // Activity left after time t with an inactivator: runs over time at
        // several [I].
        {ModelId::Inactivation, 'w', "Time-dependent inactivation (runs at several [I])", "Inactivation",
         "A = A0·exp(−kinact·[I]·t / (KI + [I]))", Family::Inactivation, "t", "A", "[I]",
         {{"kinact", Role::RateConst, kLo, kHi, true},
          {"KI", Role::InhibitorConst, kLo, kHi, true},
          {"A0", Role::V0, kLo, kHi, true}}},

        // Product over time: the integrated Michaelis-Menten equation, runs
        // at several starting [S].
        {ModelId::ProgressCurve, 'x', "Progress curves (runs at several [S]0)", "Progress curve",
         "P = [S]0 − Km·W(([S]0/Km)·exp(([S]0 − Vmax·t)/Km)),  W: Lambert's", Family::Progress, "t", "P", "[S]0",
         {{"Km", Role::HalfSat, kLo, kHi, true},
          {"Vmax", Role::Vmax, kLo, kHi, true}}},
    };
    return defs;
}

double sq(double v) { return v * v; }

// Shared pieces of the Hill-type equations: x^h, K^h and the logarithms that
// appear in d/dh. At x == 0 the limits x^h -> 0 and x^h*ln(x) -> 0 are used,
// so derivatives stay finite where the original substituted a tiny x.
struct HillTerms {
    double z1;    // x^h (sign preserved)
    double z2;    // K^h
    double lnx;   // ln|x|, 0 when x == 0
    double lnK;   // ln K
    double dz2;   // d(K^h)/dK = h K^(h-1)
};

HillTerms hill_terms(double x, double K, double h) {
    HillTerms t{};
    t.z1 = signed_pow(x, h);
    t.z2 = std::pow(K, h);
    t.lnx = (x == 0.0) ? 0.0 : std::log(std::fabs(x));
    t.lnK = std::log(K);
    t.dz2 = h * std::pow(K, h - 1.0);
    return t;
}

// Version 4's equations, once, for values (T = double) and for values with
// their derivatives (T = Dual).
template <class T>
T pow10(const T& a) {
    using std::exp;
    return exp(a * kLn10);
}

template <class T>
T version4(ModelId id, double x, double z, const T* p) {
    using std::exp;
    using std::log;
    using std::sqrt;
    switch (id) {
    case ModelId::Competitive: return p[2] * x / (p[0] * (1.0 + z / p[1]) + x);
    case ModelId::Uncompetitive: return p[2] * x / (p[0] + x * (1.0 + z / p[1]));
    case ModelId::Noncompetitive: return p[2] * x / ((p[0] + x) * (1.0 + z / p[1]));
    case ModelId::MixedInhibition: return p[3] * x / (p[0] * (1.0 + z / p[1]) + x * (1.0 + z / p[2]));
    case ModelId::PingPong: return p[2] * (x * z) / (p[1] * x + p[0] * z + x * z);
    case ModelId::Sequential: return p[3] * (x * z) / (p[0] * p[2] + p[2] * x + p[1] * z + x * z);
    case ModelId::TightBinding: {
        // The fraction of enzyme bound, 2[I] / (s + sqrt(s^2 - 4 E [I])), is
        // ((s - sqrt(...)) / 2E) without the loss of digits when K is large.
        const T s = p[2] + x + p[0];
        return p[1] * (1.0 - 2.0 * x / (s + sqrt(s * s - 4.0 * p[2] * x)));
    }
    case ModelId::PhBell: return p[2] / (1.0 + pow10(p[0] - x) + pow10(x - p[1]));
    case ModelId::PhAcidLimb: return p[1] / (1.0 + pow10(p[0] - x));
    case ModelId::PhAlkalineLimb: return p[1] / (1.0 + pow10(x - p[0]));
    case ModelId::Inactivation: return p[2] * exp(-(p[0] * (z * x) / (p[1] + z)));
    case ModelId::ProgressCurve: {
        // S = Km W(u), u = ln([S]0/Km) + ([S]0 - Vmax t)/Km, with W(e^u)
        // found without forming e^u, which overflows far above Km.
        const T u = std::log(z) - log(p[0]) + (z - p[1] * x) / p[0];
        return z - p[0] * wright_omega(u);
    }
    default: break;
    }
    return T(kNaN);
}

bool is_version4_curve(ModelId id) { return static_cast<int>(id) > static_cast<int>(ModelId::SubstrateInhibition); }

double arrhenius_factor(double tCelsius) {
    // d(log10 v)/dEa = -1 / (ln10 R T)
    const double tK = tCelsius + kKelvinOffset;
    return 1.0 / (kLn10 * kGasConstantKcal * tK);
}

}  // namespace

std::span<const ModelDef> all_models() { return models(); }

const ModelDef& model_def(ModelId id) {
    const int i = static_cast<int>(id) - 1;
    if (i < 0 || i >= kModelCount) throw std::out_of_range("unknown model");
    return models()[static_cast<size_t>(i)];
}

std::optional<ModelId> model_from_letter(char letter) {
    for (const auto& m : models())
        if (m.letter == letter) return m.id;
    return std::nullopt;
}

std::optional<int> param_index(ModelId id, Role role) {
    const auto& ps = model_def(id).params;
    for (size_t i = 0; i < ps.size(); ++i)
        if (ps[i].role == role) return static_cast<int>(i);
    return std::nullopt;
}

bool has_hill_coefficient(ModelId id) { return param_index(id, Role::HillCoeff).has_value(); }

double signed_pow(double base, double exponent) {
    if (base == 0.0) return 0.0;
    if (base > 0.0) return std::pow(base, exponent);
    return -std::pow(-base, exponent);
}

double evaluate(ModelId id, double x, std::span<const double> p) {
    if (is_version4_curve(id)) return evaluate(id, x, 0.0, p);
    switch (id) {
        case ModelId::MichaelisMenten: {
            const double den = x + p[0];
            return den != 0.0 ? x * p[1] / den : kNaN;
        }
        case ModelId::ActivatorEq1: {
            const double den = x + p[0];
            return den != 0.0 ? p[2] + (p[1] - p[2]) * x / den : kNaN;
        }
        case ModelId::InhibitionLinear: {
            const double den = x + p[0];
            return den != 0.0 ? p[1] * p[0] / den : kNaN;
        }
        case ModelId::HillGt0:
        case ModelId::HillGe1: {
            const double z1 = signed_pow(x, p[1]);
            const double den = z1 + std::pow(p[0], p[1]);
            return den != 0.0 ? p[2] * z1 / den : kNaN;
        }
        case ModelId::ActivatorGt0:
        case ModelId::ActivatorGe1: {
            const double z1 = signed_pow(x, p[1]);
            const double den = z1 + std::pow(p[0], p[1]);
            return den != 0.0 ? p[3] + (p[2] - p[3]) * z1 / den : kNaN;
        }
        case ModelId::InhibitionK50: {
            const double z1 = signed_pow(x, p[1]);
            const double den = z1 + std::pow(p[0], p[1]);
            return den != 0.0 ? p[3] - (p[3] - p[2]) * z1 / den : kNaN;
        }
        case ModelId::InhibitionI50: {
            if (p[3] == 0.0) return kNaN;
            const double z1 = signed_pow(x, p[1]);
            const double den = z1 + std::pow(p[0], p[1]) * (1.0 - 2.0 * p[2] / p[3]);
            return den != 0.0 ? p[3] - (p[3] - p[2]) * z1 / den : kNaN;
        }
        case ModelId::Arrhenius: {
            if (x + kKelvinOffset <= 0.0) return kNaN;
            return p[0] - p[1] * arrhenius_factor(x);
        }
        case ModelId::Linear:
            return p[0] + p[1] * x;
        case ModelId::SubstrateInhibition: {
            if (p[1] == 0.0) return kNaN;
            const double den = p[0] + x * (1.0 + x / p[1]);
            return den != 0.0 ? p[2] * x / den : kNaN;
        }
        default: break;  // version 4's others, above
    }
    return kNaN;
}

double evaluate(ModelId id, double x, double z, std::span<const double> p) {
    if (!is_version4_curve(id)) return evaluate(id, x, p);
    const double v = version4<double>(id, x, z, p.data());
    return std::isfinite(v) ? v : kNaN;
}

bool gradient(ModelId id, double x, double z, std::span<const double> p, std::span<double> d) {
    if (!is_version4_curve(id)) return gradient(id, x, p, d);
    std::array<Dual, kMaxDualParams> q;
    for (size_t j = 0; j < p.size() && j < q.size(); ++j) q[j] = Dual::parameter(p[j], static_cast<int>(j));
    const Dual r = version4<Dual>(id, x, z, q.data());
    for (size_t j = 0; j < d.size(); ++j) {
        d[j] = r.d[j];
        if (!std::isfinite(d[j])) return false;
    }
    return std::isfinite(r.v);
}

bool gradient(ModelId id, double x, std::span<const double> p, std::span<double> d) {
    if (is_version4_curve(id)) return gradient(id, x, 0.0, p, d);
    switch (id) {
        case ModelId::MichaelisMenten: {
            const double den = x + p[0];
            d[0] = -p[1] * x / sq(den);
            d[1] = x / den;
            break;
        }
        case ModelId::ActivatorEq1: {
            const double den = x + p[0];
            d[0] = (p[2] - p[1]) * x / sq(den);
            d[1] = x / den;
            d[2] = 1.0 - d[1];
            break;
        }
        case ModelId::InhibitionLinear: {
            const double den = x + p[0];
            d[0] = p[1] * x / sq(den);
            d[1] = p[0] / den;
            break;
        }
        case ModelId::HillGt0:
        case ModelId::HillGe1: {
            const auto t = hill_terms(x, p[0], p[1]);
            const double den = t.z1 + t.z2;
            d[0] = -p[2] * t.z1 * t.dz2 / sq(den);
            d[1] = p[2] * t.z1 * t.z2 * (t.lnx - t.lnK) / sq(den);
            d[2] = t.z1 / den;
            break;
        }
        case ModelId::ActivatorGt0:
        case ModelId::ActivatorGe1: {
            const auto t = hill_terms(x, p[0], p[1]);
            const double den = t.z1 + t.z2;
            const double span = p[2] - p[3];
            d[0] = -span * t.z1 * t.dz2 / sq(den);
            d[1] = span * t.z1 * t.z2 * (t.lnx - t.lnK) / sq(den);
            d[2] = t.z1 / den;
            d[3] = 1.0 - d[2];
            break;
        }
        case ModelId::InhibitionK50: {
            const auto t = hill_terms(x, p[0], p[1]);
            const double den = t.z1 + t.z2;
            const double span = p[3] - p[2];
            d[0] = span * t.z1 * t.dz2 / sq(den);
            d[1] = -span * t.z1 * t.z2 * (t.lnx - t.lnK) / sq(den);
            d[2] = t.z1 / den;
            d[3] = 1.0 - d[2];
            break;
        }
        case ModelId::InhibitionI50: {
            const auto t = hill_terms(x, p[0], p[1]);
            const double v0 = p[3], vmin = p[2];
            const double z5 = 1.0 - 2.0 * vmin / v0;
            const double den = t.z2 * z5 + t.z1;
            const double span = v0 - vmin;
            d[0] = span * t.z1 * z5 * t.dz2 / sq(den);
            d[1] = -span * t.z1 * z5 * t.z2 * (t.lnx - t.lnK) / sq(den);
            d[2] = t.z1 / den - 2.0 * span * t.z1 * t.z2 / (v0 * sq(den));
            d[3] = 1.0 - t.z1 / den + 2.0 * vmin * span * t.z1 * t.z2 / (sq(v0) * sq(den));
            break;
        }
        case ModelId::Arrhenius:
            d[0] = 1.0;
            d[1] = -arrhenius_factor(x);
            break;
        case ModelId::Linear:
            d[0] = 1.0;
            d[1] = x;
            break;
        case ModelId::SubstrateInhibition: {
            const double den = p[0] + x * (1.0 + x / p[1]);
            d[0] = -p[2] * x / sq(den);
            d[1] = p[2] * x * sq(x / p[1]) / sq(den);
            d[2] = x / den;
            break;
        }
        default: break;  // GCOV_EXCL_LINE: version 4's others return above
    }
    for (double v : d)
        if (!std::isfinite(v)) return false;
    return true;
}

std::optional<double> inverse(ModelId id, double y, std::span<const double> p) {
    std::optional<double> r;
    switch (id) {
        case ModelId::MichaelisMenten:
            if (p[1] != y) r = y * p[0] / (p[1] - y);
            break;
        case ModelId::HillGt0:
        case ModelId::HillGe1:
            if (p[2] != y) r = signed_pow(y * std::pow(p[0], p[1]) / (p[2] - y), 1.0 / p[1]);
            break;
        case ModelId::ActivatorGt0:
        case ModelId::ActivatorGe1:
            if (p[2] != y)
                r = signed_pow((y - p[3]) * std::pow(p[0], p[1]) / (p[2] - y), 1.0 / p[1]);
            break;
        case ModelId::ActivatorEq1:
            if (p[1] != y) r = (y - p[2]) * p[0] / (p[1] - y);
            break;
        case ModelId::InhibitionLinear:
            if (y > 0.0) r = p[0] * (p[1] / y - 1.0);
            break;
        case ModelId::InhibitionI50:
            if (p[3] != 0.0 && y > p[2]) {
                const double v = std::pow(p[0], p[1]) * (p[3] - y) * (1.0 - 2.0 * p[2] / p[3]);
                r = signed_pow(v / (y - p[2]), 1.0 / p[1]);
            }
            break;
        case ModelId::InhibitionK50:
            if (y > p[2]) r = signed_pow(std::pow(p[0], p[1]) * (p[3] - y) / (y - p[2]), 1.0 / p[1]);
            break;
        case ModelId::Arrhenius:
            // Only rates on the curve have a temperature: T must be above
            // absolute zero, so for Ea > 0 the rate must be below log10(A).
            if (y != p[0]) {
                const double tK = -p[1] / (kLn10 * kGasConstantKcal * (y - p[0]));
                if (tK > 0.0) r = tK - kKelvinOffset;
            }
            break;
        case ModelId::Linear:
            if (p[1] != 0.0) r = (y - p[0]) / p[1];
            break;
        case ModelId::SubstrateInhibition: {
            // (y/Ksi) S^2 - (Vmax - y) S + y Km = 0. Rates below the peak
            // are reached twice; this gives the lower [S], on the rising
            // limb, in a form that keeps its digits when y is small.
            const double b = p[2] - y, disc = b * b - 4.0 * y * y * p[0] / p[1];
            if (y == 0.0) r = 0.0;
            else if (b > 0.0 && disc >= 0.0) r = 2.0 * y * p[0] / (b + std::sqrt(disc));
            break;
        }
        case ModelId::TightBinding: {
            // From the enzyme bound, B = E (1 - v/v0): I = B (E + K - B) / (E - B).
            const double e = p[2], b = e * (1.0 - y / p[1]);
            if (y > 0.0 && y <= p[1] && b < e) r = b * (e + p[0] - b) / (e - b);
            break;
        }
        case ModelId::PhAcidLimb:
            if (y > 0.0 && y < p[1]) r = p[0] - std::log10(p[1] / y - 1.0);
            break;
        case ModelId::PhAlkalineLimb:
            if (y > 0.0 && y < p[1]) r = p[0] + std::log10(p[1] / y - 1.0);
            break;
        case ModelId::PhBell: {
            // 10^pKa1/u + u/10^pKa2 = Vmax/y - 1 with u = 10^pH: of the two pH
            // that give a rate below the top, the acid one.
            const double rr = p[2] / y - 1.0, a1 = std::pow(10.0, p[0]), b2 = std::pow(10.0, p[1]);
            const double disc = rr * rr * b2 * b2 - 4.0 * a1 * b2;
            if (y > 0.0 && rr > 0.0 && disc >= 0.0) r = std::log10(2.0 * a1 * b2 / (rr * b2 + std::sqrt(disc)));
            break;
        }
        default: break;  // the equations with a second variable
    }
    if (r && !std::isfinite(*r)) r.reset();
    return r;
}

}  // namespace kin
