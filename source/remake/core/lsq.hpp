#pragma once
// General weighted non-linear least squares (Marquardt-Levenberg), for
// equations of any number of variables, with bounds and the full covariance
// matrix of the parameters. fit.hpp keeps v3.51's equations and stopping
// rules; this is used by mechanisms.hpp.

#include <functional>
#include <span>
#include <string>
#include <vector>

#include "core/linalg.hpp"

namespace kin {

struct LsqProblem {
    int points = 0;
    // Value of point i's prediction, and its derivatives by each parameter.
    // Returns false where the equation can't be evaluated.
    std::function<bool(int i, std::span<const double> p, double& value, std::span<double> grad)> predict;
    std::vector<double> y;
    std::vector<double> weight;  // empty: all 1
    std::vector<double> lower, upper;
};

struct LsqResult {
    bool converged = false;
    std::string message;
    int iterations = 0;
    std::vector<double> p;
    std::vector<double> sd;       // NaN if it can't be estimated
    std::vector<bool> atBound;    // the data did not determine it
    Matrix cov;                   // of the parameters not at a bound (0 elsewhere)
    double wsse = 0.0;            // weighted sum of squared residuals
    int n = 0, nFree = 0, dof = 0;
};

LsqResult lsq_fit(const LsqProblem& problem, std::vector<double> start);

// Linear least squares for y = X b (rows of X in `rows`), used for starting
// estimates. Returns false if the columns are dependent.
bool linear_lsq(const std::vector<std::vector<double>>& rows, const std::vector<double>& y,
                const std::vector<double>& weight, std::vector<double>& b);

}  // namespace kin
