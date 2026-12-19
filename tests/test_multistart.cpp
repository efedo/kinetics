#include <set>

#include "check.hpp"
#include "core/multistart.hpp"

namespace {
using namespace kin;
using Vector = std::vector<double>;

TEST_CASE(search_grid, "search: all combinations once, including the low corner, with fixed parameters unchanged") {
    const auto model = ModelId::MixedInhibition;
    for (int free = 1; free <= 4; ++free) {
        auto settings = default_param_settings(model);
        for (int j = free; j < 4; ++j) settings[j].fixed = true;
        std::set<Vector> actual;
        const Vector centre(4, 4.0);
        detail::fit_from_starts(model_def(model), settings, centre, [&](const Vector& v) {
            if (actual.empty()) CHECK(v == centre);
            CHECK(actual.insert(v).second);
            return FitResult{};
        });
        std::set<Vector> expected;
        for (double a : {1., 4., 16.})
            for (double b : {1., 4., 16.})
                for (double c : {1., 4., 16.})
                    for (double d : {1., 4., 16.})
                        expected.insert({a, free >= 2 ? b : 4., free >= 3 ? c : 4., free >= 4 ? d : 4.});
        CHECK(actual == expected);
    }
}

TEST_CASE(search_ph, "search: additive pKa steps, clamped duplicates, convergence before error") {
    const auto model = ModelId::PhAcidLimb;
    auto settings = default_param_settings(model);
    settings[1].min = 4;
    std::set<Vector> seen;
    const auto best = detail::fit_from_starts(model_def(model), settings, {6, 4}, [&](const Vector& v) {
        CHECK(seen.insert(v).second);
        FitResult f;
        f.p = v;
        f.status = v[0] == 5 ? FitStatus::Converged : FitStatus::MaxIterations;
        f.sse = v[0] == 5 ? v[1] : 1;
        return f;
    });
    const std::set<Vector> expected{{5,4},{5,16},{6,4},{6,16},{7,4},{7,16}};
    CHECK(seen == expected);
    CHECK(best.status == FitStatus::Converged && best.p == Vector({5, 4}));

    settings[0].fixed = true;
    const auto better = detail::fit_from_starts(model_def(model), settings, {6, 4}, [](const Vector& v) {
        FitResult f;
        f.status = FitStatus::Converged;
        f.sse = 1 / v[1];
        return f;
    });
    CHECK(better.sse == 1.0 / 16);
}
}  // namespace
