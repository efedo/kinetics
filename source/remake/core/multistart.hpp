#pragma once

#include <algorithm>
#include <utility>

#include "core/fit.hpp"

namespace kin::detail {

// Start at the automatic estimate, then extend the grid one free constant
// at a time. Clamping can collapse a low or high value onto the centre.
template<class Solve>
FitResult fit_from_starts(const ModelDef& def, const std::vector<ParamSetting>& params,
                          const std::vector<double>& centre, Solve solve) {
    std::vector<std::vector<double>> starts{centre};
    for (size_t j = 0; j < params.size(); ++j) {
        const auto& p = params[j];
        if (p.fixed) continue;
        const size_t count = starts.size();
        for (int step : {-1, 1}) {
            const double x = def.params[j].role == Role::Pka ? centre[j] + step
                                                            : centre[j] * (step < 0 ? 0.25 : 4.0);
            const double value = std::clamp(x, p.min, p.max);
            if (value == centre[j]) continue;
            for (size_t k = 0; k < count; ++k) {
                auto s = starts[k];
                s[j] = value;
                starts.push_back(std::move(s));
            }
        }
    }

    auto best = solve(starts.front());
    for (size_t i = 1; i < starts.size(); ++i) {
        auto trial = solve(starts[i]);
        if (!trial.usable()) continue;
        const bool converged = trial.status == FitStatus::Converged;
        const bool bestConverged = best.status == FitStatus::Converged;
        // Keep the earlier start on numerical ties within a status class.
        if (!best.usable() || (converged != bestConverged ? converged : trial.sse < best.sse * (1.0 - 1e-9)))
            best = std::move(trial);
    }
    return best;
}

}  // namespace kin::detail
