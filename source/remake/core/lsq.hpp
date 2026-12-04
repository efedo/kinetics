#pragma once
// Linear least squares, for starting estimates (guess.cpp). The omega
// function, for progress curves, is in autodiff.hpp.

#include <vector>

#include "core/linalg.hpp"

namespace kin {

// Linear least squares for y = X b (rows of X in `rows`), weighted. Returns
// false if the columns are dependent, or there are no rows.
bool linear_lsq(const std::vector<std::vector<double>>& rows, const std::vector<double>& y,
                const std::vector<double>& weight, std::vector<double>& b);

}  // namespace kin
