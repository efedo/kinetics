#pragma once
// Non-linear least squares: Marquardt-Levenberg and Gauss-Newton, with
// parameter bounds and fixed parameters (ports of MATHF.CPP solve_mrq /
// solve_gn, in double precision and with the original's defects fixed).

#include <span>
#include <string>
#include <vector>

#include "core/linalg.hpp"
#include "core/models.hpp"

namespace kin {

enum class Method { Marquardt = 1, GaussNewton = 2 };

struct ParamSetting {
    bool fixed = false;
    double value = 0.0;  // fixed value, or the manual initial estimate
    double min = 0.0;    // bounds on a free parameter (std::clamp: min must not exceed max);
    double max = 0.0;    // a fixed value is not clamped
    bool meanAtZero = false;  // fixed v0 or A0: use the mean response at X = 0 when available
    bool operator==(const ParamSetting&) const = default;
};

// The model's default bounds, all free except tight binding's [E]t; h starts
// at 1, the rest at 0.
std::vector<ParamSetting> default_param_settings(ModelId id);

// Weights for the points (version 4; v3.51 had none). Each point's squared
// residual counts in proportion to its weight.
enum class Weighting {
    None = 0,         // constant error
    InverseY = 1,     // variance in proportion to y (counts)
    InverseY2 = 2,    // constant percentage error
    ReplicateSd = 3,  // 1/SD^2 of the replicates at each x
};
const char* weighting_name(Weighting w);  // "1/Y^2" (reports, files)
// One weight per point, scaled to average 1 so that the residual SD stays
// in the data's units. Empty, with `error` set, when they can't be made: a
// value of 0 for 1/Y, or an x without two different replicates for 1/SD^2.
// With z (one per point), replicates are the points at the same x and z.
std::vector<double> point_weights(std::span<const Point> data, Weighting w, std::string* error = nullptr,
                                  std::span<const double> z = {});

struct SolverOptions {
    Method method = Method::Marquardt;
    int maxIterations = 0;  // 0: 200 for Marquardt (v3.51 had no limit), 30 for Gauss-Newton (as in v3.51)
    std::vector<double> weights;  // one per point; empty for none
    std::vector<double> z;        // each point's second variable, for the equations with one
};

enum class FitStatus {
    Converged,      // convergence criteria met
    NoImprovement,  // no step reduces the sum of squares any further
    MaxIterations,  // iteration limit reached
    Failed,         // model or normal equations could not be evaluated
};

// One per iteration, from iteration 0 (the start); rejected trials keep the
// previous p and SSE.
struct IterationRecord {
    int iteration = 0;
    double sse = 0.0;
    double lambdaOrStep = 0.0;  // Marquardt lambda, or Gauss-Newton step fraction
    bool accepted = true;
    std::vector<double> p;
};

struct FitResult {
    FitStatus status = FitStatus::Failed;
    std::string message;
    Method method = Method::Marquardt;
    int iterations = 0;
    std::vector<double> initial;  // the start as given, before clamping to the bounds
    std::vector<double> p;
    std::vector<double> sd;   // 0 for fixed parameters, NaN if not estimable
    std::vector<bool> fixed;
    double sse = 0.0;         // residual sum of squares (weighted, with weights); +inf if not evaluable
    double stdDev = 0.0;      // sqrt(sse / dof); NaN when dof <= 0
    Matrix cov;               // of the parameters: 0 for fixed ones, NaN if not estimable
    int n = 0;                // points
    bool identifiable = true;  // free-parameter sensitivity matrix has full column rank
    int nFree = 0;            // parameters fitted
    int dof = 0;              // n - nFree
    std::vector<IterationRecord> history;

    bool usable() const { return status != FitStatus::Failed; }
};

// Fits `model` to `data` starting from `start` (full parameter vector; fixed
// entries are kept at their start value). Bounds come from `settings`.
// Sizes are not checked: start and settings need one entry per parameter,
// options.weights and options.z (when not empty) one per point.
FitResult fit_nonlinear(ModelId model, const std::vector<Point>& data,
                        const std::vector<double>& start,
                        const std::vector<ParamSetting>& settings, const SolverOptions& options);

// The statistics fit_nonlinear gives at its solution (sse, sd, stdDev, cov,
// n, nFree and dof), at p instead: for an intermediate estimate, such as one
// in a fit's history. `fixed` marks the fixed parameters (missing entries
// are free); options give the weights and z.
FitResult fit_statistics(ModelId model, const std::vector<Point>& data, const std::vector<double>& p,
                         const std::vector<bool>& fixed, const SolverOptions& options);

}  // namespace kin
