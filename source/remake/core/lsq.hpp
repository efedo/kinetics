#pragma once
// Linear least squares, for starting estimates (guess.cpp). The omega
// function, for progress curves, is declared in autodiff.hpp and defined in
// lsq.cpp.

#include <vector>

#include "core/linalg.hpp"

namespace kin {

// Linear least squares for y = X b (rows of X in `rows`, all the same length),
// minimising sum weight_i (y_i - X_i b)^2; y and weight have one entry per row.
// Returns false if the columns are dependent, or there are no rows.
bool linear_lsq(const std::vector<std::vector<double>>& rows, const std::vector<double>& y,
                const std::vector<double>& weight, std::vector<double>& b);

}  // namespace kin
