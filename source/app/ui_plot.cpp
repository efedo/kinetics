// The graph on the Results tab (v3.51 View > Graph and PLOT.CPP), drawn with
// ImPlot: the plot list and display options, the plot, and on the normal
// plot a strip of residuals under it that shares its X axis.

#include <imgui.h>
#include <implot.h>
#include <implot_internal.h>  // AddTextVertical

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdio>

#include "app/app.hpp"
#include "app/theme.hpp"
#include "app/ui_common.hpp"
#include "core/figures.hpp"

namespace app {
namespace {

// A one-letter axis name reads badly, and rotated on the Y axis "v" looks
// like ">", so the plain axes get a word; a unit follows it.
std::string axis_label(const std::string& name, const std::string& unit, kin::Family family) {
    std::string word;
    if (name == "v") word = "velocity";
    else if (name == "[S]") word = "substrate";
    else if (name == "[A]") word = family == kin::Family::TwoSubstrates ? "substrate A" : "activator";
    else if (name == "[I]") word = "inhibitor";
    if (word.empty()) return unit.empty() ? name : name + " (" + unit + ")";
    return name + " (" + word + (unit.empty() ? "" : ", " + unit) + ")";
}

// The plot list in three groups: the plots to judge the fit by, the linear
// transforms, and the rest.
struct PlotGroup {
    const char* title;
    std::vector<kin::PlotType> types;
};

const std::vector<PlotGroup>& plot_groups() {
    using P = kin::PlotType;
    static const std::vector<PlotGroup> groups = {
        {"Recommended", {P::Normal, P::Residual}},
        {"Linear transforms (for display only)", {P::LineweaverBurk, P::HanesWoolf, P::EadieHofstee}},
        {"Other plots", {P::Hill, P::LogLog, P::Saturation, P::Job, P::Arrhenius}},
    };
    return groups;
}

// The data point nearest the mouse on the current plot, within a little
// under a font height, or -1. xs and ys are in plot coordinates. Call between
// BeginPlot and EndPlot.
int point_under_mouse(const std::vector<double>& xs, const std::vector<double>& ys) {
    if (!ImPlot::IsPlotHovered()) return -1;
    const ImVec2 mouse = ImGui::GetMousePos();
    const float reach = ImGui::GetFontSize() * 0.7f;
    float bestD = reach * reach;
    int best = -1;
    for (size_t k = 0; k < xs.size() && k < ys.size(); ++k) {
        if (!std::isfinite(xs[k]) || !std::isfinite(ys[k])) continue;
        const ImVec2 q = ImPlot::PlotToPixels(xs[k], ys[k]);
        const float dx = q.x - mouse.x, dy = q.y - mouse.y;
        if (dx * dx + dy * dy <= bestD) {
            bestD = dx * dx + dy * dy;
            best = static_cast<int>(k);
        }
    }
    return best;
}

// The colour of the nth level's points and curve: the colormap's colours in
// turn, with the plot's fade applied to the alpha.
ImVec4 level_colour(size_t n, float fade) {
    ImVec4 c = ImPlot::GetColormapColor(static_cast<int>(n % static_cast<size_t>(ImPlot::GetColormapSize())));
    c.w *= fade;
    return c;
}

// A size on the graph given in pixels at 96 dpi and 100% text, scaled for the
// display and View > Text size, as the text beside it is.
float px(float v) {
    const ImGuiStyle& s = ImGui::GetStyle();
    return v * s.FontScaleDpi * s.FontScaleMain;
}

// A ring around the point at (x, y), in plot coordinates.
void ring(double x, double y) {
    ImPlot::GetPlotDrawList()->AddCircle(ImPlot::PlotToPixels(x, y), ImGui::GetFontSize() * 0.55f,
                                         ImGui::GetColorU32(palette().accent), 0, px(2.0f));
}

constexpr float kMarker = 4.5f;  // the data points' radius, in px() units

// A round point at each (x, y), as the plot item `name`. ImPlot's own markers
// have no soft edges, and look jagged at this size.
void plot_points(const char* name, const std::vector<double>& xs, const std::vector<double>& ys, float radius,
                 const ImVec4& colour) {
    ImPlotSpec spec;
    spec.LineColor = colour;
    spec.MarkerSize = radius;
    if (!ImPlot::BeginItem(name, spec, colour, ImPlotMarker_Circle)) return;  // hidden from the legend
    const size_t n = std::min(xs.size(), ys.size());
    if (ImPlot::FitThisFrame())
        for (size_t i = 0; i < n; ++i) ImPlot::FitPoint(ImPlotPoint(xs[i], ys[i]));
    const float r = ImPlot::GetItemData().Spec.MarkerSize;  // larger while its legend entry is hovered
    const ImVec2 lo = ImPlot::GetPlotPos(), size = ImPlot::GetPlotSize();
    const ImU32 ink = ImGui::ColorConvertFloat4ToU32(colour);
    ImDrawList* dl = ImPlot::GetPlotDrawList();
    for (size_t i = 0; i < n; ++i) {
        if (!std::isfinite(xs[i]) || !std::isfinite(ys[i])) continue;
        const ImVec2 p = ImPlot::PlotToPixels(xs[i], ys[i]);
        if (p.x < lo.x || p.x > lo.x + size.x || p.y < lo.y || p.y > lo.y + size.y) continue;
        dl->AddCircleFilled(p, r, ink, 24);
    }
    ImPlot::EndItem();
}

// Whether the segment ab meets the rectangle [lo, hi] (Liang-Barsky).
bool segment_meets_rect(ImVec2 a, ImVec2 b, ImVec2 lo, ImVec2 hi) {
    const float d[4] = {a.x - b.x, b.x - a.x, a.y - b.y, b.y - a.y};
    const float q[4] = {a.x - lo.x, hi.x - a.x, a.y - lo.y, hi.y - a.y};
    float t0 = 0.0f, t1 = 1.0f;
    for (int k = 0; k < 4; ++k) {
        if (d[k] == 0.0f) {
            if (q[k] < 0.0f) return false;  // parallel to this edge and outside it
            continue;
        }
        const float t = q[k] / d[k];
        if (d[k] < 0.0f) t0 = std::max(t0, t);
        else t1 = std::min(t1, t);
        if (t0 > t1) return false;
    }
    return true;
}

// Whether the circle at c of radius r meets the rectangle [lo, hi].
bool circle_meets_rect(ImVec2 c, float r, ImVec2 lo, ImVec2 hi) {
    const float dx = c.x - std::clamp(c.x, lo.x, hi.x), dy = c.y - std::clamp(c.y, lo.y, hi.y);
    return dx * dx + dy * dy < r * r;
}

// Each point's number beside it, where it can be read: on the side away from
// the curve (across the curve's direction there) if that is clear, else at
// the next clear one of eight places around the point. A number is left out
// where none is clear of the other numbers, the points (and `others`, such as
// the Calculate box's cross), the curves and the plot's edges. Above
// kMaxNumbered points they could not be read, and are not drawn. Call between
// BeginPlot and EndPlot, after the curves and points are plotted.
void number_points(const kin::PlotData& pd, const std::vector<ImVec2>& others, ImU32 colour) {
    constexpr size_t kMaxNumbered = 100;
    const size_t n = std::min(pd.px.size(), pd.labels.size());
    if (n == 0 || n > kMaxNumbered) return;
    const ImVec2 lo = ImPlot::GetPlotPos(), size = ImPlot::GetPlotSize();
    const ImVec2 hi(lo.x + size.x, lo.y + size.y);

    std::vector<ImVec2> pts(n);
    std::vector<bool> finite(n, false), shown(n, false);
    for (size_t i = 0; i < n; ++i) {
        if (!std::isfinite(pd.px[i]) || !std::isfinite(pd.py[i])) continue;
        pts[i] = ImPlot::PlotToPixels(pd.px[i], pd.py[i]);
        finite[i] = true;
        shown[i] = pts[i].x >= lo.x && pts[i].x <= hi.x && pts[i].y >= lo.y && pts[i].y <= hi.y;
    }
    // The curves as pixel segments (NaN breaks a curve).
    std::vector<std::pair<ImVec2, ImVec2>> segs;
    auto add_curve = [&](const std::vector<double>& xs, const std::vector<double>& ys) {
        for (size_t k = 1; k < xs.size() && k < ys.size(); ++k)
            if (std::isfinite(xs[k - 1]) && std::isfinite(ys[k - 1]) && std::isfinite(xs[k]) && std::isfinite(ys[k]))
                segs.emplace_back(ImPlot::PlotToPixels(xs[k - 1], ys[k - 1]), ImPlot::PlotToPixels(xs[k], ys[k]));
    };
    add_curve(pd.cx, pd.cy);
    for (const auto& c : pd.curves) add_curve(c.x, c.y);

    const float marker = px(kMarker), gap = px(2.0f);
    std::vector<std::pair<ImVec2, ImVec2>> placed;  // the numbers drawn, as rectangles
    ImDrawList* dl = ImPlot::GetPlotDrawList();
    ImPlot::PushPlotClipRect();
    for (size_t i = 0; i < n; ++i) {
        if (!shown[i]) continue;
        const ImVec2 p = pts[i];
        // Away from the nearest curve segment: across its direction, on the
        // point's side; up when the point is on the curve; up and to the
        // right with no curve.
        ImVec2 away(0.7071f, -0.7071f);
        float best = FLT_MAX;
        for (const auto& [a, b] : segs) {
            const ImVec2 ab(b.x - a.x, b.y - a.y);
            const float len2 = ab.x * ab.x + ab.y * ab.y;
            if (!(len2 > 0.0f)) continue;
            const float t = std::clamp(((p.x - a.x) * ab.x + (p.y - a.y) * ab.y) / len2, 0.0f, 1.0f);
            const ImVec2 q(a.x + ab.x * t, a.y + ab.y * t);
            const float d2 = (p.x - q.x) * (p.x - q.x) + (p.y - q.y) * (p.y - q.y);
            if (d2 >= best) continue;
            best = d2;
            const float len = std::sqrt(len2);
            ImVec2 nrm(-ab.y / len, ab.x / len);
            const float side = (p.x - q.x) * nrm.x + (p.y - q.y) * nrm.y;
            if (side < -0.5f || (side <= 0.5f && nrm.y > 0.0f)) nrm = ImVec2(-nrm.x, -nrm.y);
            away = nrm;
        }
        char text[16];
        std::snprintf(text, sizeof text, "%d", pd.labels[i]);
        const ImVec2 ts = ImGui::CalcTextSize(text);
        // The eight places, nearest the preferred direction first.
        constexpr float kTurns[] = {0.0f, 45.0f, -45.0f, 90.0f, -90.0f, 135.0f, -135.0f, 180.0f};
        for (float deg : kTurns) {
            const float rad = deg * 3.14159265f / 180.0f, c = std::cos(rad), s = std::sin(rad);
            const ImVec2 u(away.x * c - away.y * s, away.x * s + away.y * c);
            // Far enough along u that the text's box clears the marker.
            const float dist = marker + gap + std::fabs(u.x) * ts.x * 0.5f + std::fabs(u.y) * ts.y * 0.5f;
            const ImVec2 mid(p.x + u.x * dist, p.y + u.y * dist);
            const ImVec2 a(std::round(mid.x - ts.x * 0.5f), std::round(mid.y - ts.y * 0.5f));
            const ImVec2 b(a.x + ts.x, a.y + ts.y);
            if (a.x < lo.x || b.x > hi.x || a.y < lo.y || b.y > hi.y) continue;
            const ImVec2 ga(a.x - gap, a.y - gap), gb(b.x + gap, b.y + gap);  // with a margin
            bool clear = true;
            for (const auto& [pa, pb] : placed)
                if (ga.x < pb.x && gb.x > pa.x && ga.y < pb.y && gb.y > pa.y) clear = false;
            for (size_t k = 0; clear && k < n; ++k)
                if (k != i && finite[k] && circle_meets_rect(pts[k], marker, ga, gb)) clear = false;
            for (size_t k = 0; clear && k < others.size(); ++k)
                if (circle_meets_rect(others[k], marker * 1.6f, ga, gb)) clear = false;
            for (size_t k = 0; clear && k < segs.size(); ++k)
                if (segment_meets_rect(segs[k].first, segs[k].second, ga, gb)) clear = false;
            if (!clear) continue;
            dl->AddText(a, colour, text);
            placed.emplace_back(a, b);
            break;
        }
    }
    ImPlot::PopPlotClipRect();
}

// The SD of the X intercept of a plot (kin::PlotData::xIntercept), from that
// of the constant it gives: to round it, so the constant's share of any
// other is left out.
double intercept_sd(const kin::Analysis& a, kin::PlotType type, double intercept) {
    if (type == kin::PlotType::Normal) return kin::reading_sd(a, intercept, true);
    const auto i = kin::param_index(a.model(), type == kin::PlotType::EadieHofstee ? kin::Role::Vmax : kin::Role::HalfSat);
    if (!i) return NAN;
    const auto j = static_cast<size_t>(*i);
    const double relative = std::fabs(a.fit.sd[j] / a.fit.p[j]);
    // X is log10 of a concentration in these two.
    if (type == kin::PlotType::Hill || type == kin::PlotType::LogLog) return relative / std::log(10.0);
    return relative * std::fabs(intercept);
}

}  // namespace

// Data point i, as entered, and how far the curve misses it: the tooltip over it on the graph.
void App::point_tooltip(const kin::Analysis& a, int i) {
    const auto k = static_cast<size_t>(i);
    if (k >= a.data.size()) return;
    const auto& def = kin::model_def(a.model());
    const bool arrhenius = def.family == kin::Family::Arrhenius;
    const std::string xu = xUnit_.empty() || arrhenius ? std::string() : " " + xUnit_;
    const std::string yu = yUnit_.empty() || arrhenius ? std::string() : " " + yUnit_;
    if (!ImGui::BeginTooltip()) return;
    ImGui::Text("Point %d", i + 1);
    ImGui::Separator();
    ImGui::Text("%s = %s%s", std::string(def.xName).c_str(), kin::fmt_g(a.data[k].x, 10).c_str(), xu.c_str());
    ImGui::Text("%s = %s%s", std::string(def.yName).c_str(), kin::fmt_g(a.data[k].y, 10).c_str(), yu.c_str());
    if (k < a.z.size()) ImGui::Text("%s = %s", std::string(def.zName).c_str(), kin::fmt_g(a.z[k], 10).c_str());
    if (k < a.yhat.size() && k < a.resid.size()) {
        const double sd = a.fit.stdDev;
        ImGui::TextDisabled("Fitted %s = %s, residual %s%s", std::string(def.yName).c_str(),
                            kin::format_value_sd(a.yhat[k], sd, kin::data_digits(a)).value.c_str(),
                            a.resid[k] >= 0.0 ? "+" : "", kin::format_value_sd(a.resid[k], sd, 2).value.c_str());
        if (!a.weights.empty())
            ImGui::Text("Weighted residual %s (2 SD = %s)",
                        kin::format_value_sd(a.weighted_residual(k), sd, 2).value.c_str(), kin::to_digits(2 * sd).c_str());
        if (k < a.largeResidual.size() && a.largeResidual[k])
            ImGui::TextColored(palette().warning, "%s", a.weights.empty() ? "2 residual SDs or more from the curve"
                                                                         : "Absolute weighted residual at least 2 SD");
    }
    ImGui::EndTooltip();
}

float App::plot_min_height(float width) const {
    const float fs = ImGui::GetFontSize();
    const float graph = std::max(width / 3.0f, fs * 10.0f);
    const bool strip = residualStrip_ && plotType_ == kin::PlotType::Normal && analysis_ && !analysis_->data.empty();
    return strip ? graph + std::max(width / 5.0f, fs * 6.0f) : graph;
}

void App::draw_plot_controls() {
    if (!analysis_) return;
    const auto m = analysis_->model();
    const auto plots = kin::available_plots(m);
    const bool residual = plotType_ == kin::PlotType::Residual;
    // The X intercept says something only on the straight-line plots.
    const bool interceptMeaningful = !residual && (plotType_ != kin::PlotType::Normal || m == kin::ModelId::Linear);

    field_label("Plot");
    ImGui::SetNextItemWidth(std::min(ImGui::GetFontSize() * 18.0f, ImGui::GetContentRegionAvail().x * 0.45f));
    if (begin_combo("##plottype", kin::plot_name(plotType_, m).c_str(), ImGuiComboFlags_HeightLarge)) {
        for (const auto& g : plot_groups()) {
            std::vector<kin::PlotType> here;
            for (auto t : g.types)
                if (std::find(plots.begin(), plots.end(), t) != plots.end()) here.push_back(t);
            if (here.empty()) continue;
            group_label(g.title);
            const bool transform = g.types.front() == kin::PlotType::LineweaverBurk;
            for (auto t : here) {
                if (ImGui::Selectable(kin::plot_name(t, m).c_str(), t == plotType_) && t != plotType_) set_plot_type(t);
                if (transform)
                    ImGui::SetItemTooltip("These plots distort the experimental errors. Read the constants from the fit "
                                          "(above), not from the line.");
            }
        }
        ImGui::EndCombo();
    }

    // Display options, showing only those that apply to this plot. In a
    // narrow panel the buttons go onto the next line.
    const float helpW = help_icon_size() + ImGui::GetStyle().ItemSpacing.x * 2.0f;
    const float displayW = ImGui::CalcTextSize("Display").x + ImGui::GetFrameHeight() + ImGui::GetStyle().FramePadding.x * 2.0f;
    same_line_if_fits(displayW + helpW);
    bool changed = false;
    ImGui::SetNextItemWidth(displayW);
    if (begin_combo("##display", "Display", ImGuiComboFlags_HeightLarge)) {
        changed |= check_box("Include the origin", &plotOptions_.includeOrigin);
        if (!residual) changed |= check_box("Extend the curve to the Y axis", &plotOptions_.extendToYAxis);
        if (interceptMeaningful) {
            changed |= check_box("Extend the line to the X intercept", &plotOptions_.extendToXIntercept);
            ImGui::SetItemTooltip("Draws the line to where it crosses Y = 0 and labels that X value");
        }
        // Of these options only the point numbers and the strip are kept in the settings.
        bool save = check_box("Number the points", &numberPoints_);
        if (plotType_ == kin::PlotType::Normal) {
            if (check_box("Show the residuals under the graph", &residualStrip_)) {
                save = true;
                changed = true;
            }
            ImGui::SetItemTooltip("Each point's distance from the curve, against the same X axis. They should "
                                  "scatter on both sides of zero with no pattern.");
        }
        if (save) save_settings();
        ImGui::EndCombo();
    }
    same_line_if_fits(button_width("Reset view") + helpW);
    if (push_button("Reset view")) refitPlot_ = true;
    ImGui::SetItemTooltip("Fit the axes to the data again after zooming or panning");
    if (changed) refitPlot_ = true;
    help_link(HelpId::Plotting);
}

void App::draw_plot(const ImVec2& room) {
    if (!analysis_) return;
    const ImVec2 size(std::floor(room.x), std::floor(room.y));  // a frame on whole pixels is sharp
    const auto& a = *analysis_;
    const auto m = a.model();
    const auto& def = kin::model_def(m);
    const bool residual = plotType_ == kin::PlotType::Residual;
    const bool interceptMeaningful = !residual && (plotType_ != kin::PlotType::Normal || m == kin::ModelId::Linear);
    // The residual strip is a fifth of the plot's width high, and the graph
    // above it gets the rest (the caller leaves it at least a third of the
    // width; see plot_min_height).
    const float fs = ImGui::GetFontSize();
    const float stripH = std::max(size.x / 5.0f, fs * 6.0f);
    const bool strip = residualStrip_ && plotType_ == kin::PlotType::Normal && !a.data.empty();
    const auto pd = kin::make_plot(a, plotType_, plotOptions_);
    const auto calculated = calculated_point(a);

    // Units for the axes of the normal plot, whose axes are the data's.
    const bool normal = plotType_ == kin::PlotType::Normal;
    const bool arrhenius = def.family == kin::Family::Arrhenius;
    const std::string xUnit = normal && !arrhenius ? xUnit_ : std::string();
    const std::string yUnit = normal && !arrhenius ? yUnit_ : std::string();
    const std::string xLabel = axis_label(pd.xLabel, xUnit, def.family),
                      yLabel = axis_label(pd.yLabel, yUnit, def.family);

    // The Default style's graph lies on its page, without a frame of its own.
    struct NoFrame {
        const bool on = style_native();
        NoFrame() {
            if (on) ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 0.0f);
        }
        ~NoFrame() {
            if (on) ImGui::PopStyleVar();
        }
    } noFrame;
    // The titles of the graph's and the strip's Y axes stand in one column at
    // the left. ImPlot puts each beside its own numbers, whose widths differ.
    // (Not in the framed styles, where they would be outside the frame.)
    const bool ownTitles = strip && style_native();
    const float titleW = ownTitles ? ImGui::GetTextLineHeight() + px(4.0f) : 0.0f;
    const float titleX = ImGui::GetCursorScreenPos().x;
    // ImPlot ignores ImGui's global alpha, so out-of-date results are greyed
    // out here by fading the plot's own colours. The theme sets these style
    // colours explicitly (theme.cpp); an IMPLOT_AUTO_COL could not be faded.
    const float fade = results_stale() ? kStaleAlpha : 1.0f;
    auto faded = [fade](ImVec4 c) { return ImVec4(c.x, c.y, c.z, c.w * fade); };
    int pushed = 0;
    if (fade < 1.0f) {
        for (ImPlotCol col : {ImPlotCol_AxisText, ImPlotCol_AxisGrid, ImPlotCol_AxisTick, ImPlotCol_LegendText,
                              ImPlotCol_PlotBorder, ImPlotCol_InlayText}) {
            ImPlot::PushStyleColor(col, faded(ImPlot::GetStyle().Colors[col]));
            ++pushed;
        }
    }
    // The Y axis's title, in the middle of the plot begun last.
    auto y_title = [&](const std::string& title) {
        if (!ownTitles) return;
        const ImVec2 at = ImPlot::GetPlotPos(), area = ImPlot::GetPlotSize();
        const float length = ImGui::CalcTextSize(title.c_str()).x;
        ImPlot::AddTextVertical(ImGui::GetWindowDrawList(),
                                ImVec2(titleX, std::round(at.y + (area.y + length) * 0.5f)),
                                ImGui::ColorConvertFloat4ToU32(ImPlot::GetStyle().Colors[ImPlotCol_AxisText]), title.c_str());
    };
    // Taken once for the frame: the graph and the strip both use it.
    const bool refit = std::exchange(refitPlot_, false);

    // Axes through the origin, as in v3.51's plots.
    // On whole pixels, like the grid: between two, a line this thin is a blur.
    auto origin_axes = [&](bool vertical) {
        const ImVec4 dim = palette().textDim;
        const ImU32 ink = ImGui::ColorConvertFloat4ToU32(ImVec4(dim.x, dim.y, dim.z, 0.6f * fade));
        const ImVec2 lo = ImPlot::GetPlotPos(), area = ImPlot::GetPlotSize(), zero = ImPlot::PlotToPixels(0.0, 0.0);
        const float x = std::round(zero.x), y = std::round(zero.y), w = std::max(1.0f, std::round(px(1.0f)));
        ImDrawList* dl = ImPlot::GetPlotDrawList();
        ImPlot::PushPlotClipRect();
        if (vertical && x >= lo.x && x <= lo.x + area.x)
            dl->AddRectFilled(ImVec2(x, lo.y), ImVec2(x + w, lo.y + area.y), ink);
        if (y >= lo.y && y <= lo.y + area.y) dl->AddRectFilled(ImVec2(lo.x, y), ImVec2(lo.x + area.x, y + w), ink);
        ImPlot::PopPlotClipRect();
    };

    auto main_plot = [&](const ImVec2& plotSize) {
        // No legend, as the parameters are just above the graph; but one for
        // the levels of runs fitted together.
        const bool levels = !pd.curves.empty() || !pd.pz.empty();
        if (!ImPlot::BeginPlot("##graph", plotSize, ImPlotFlags_NoTitle | (levels ? 0 : ImPlotFlags_NoLegend))) return;
        if (levels)
            ImPlot::SetupLegend(def.family == kin::Family::Inactivation && plotType_ == kin::PlotType::Normal
                                    ? ImPlotLocation_SouthWest
                                    : ImPlotLocation_NorthWest);
        // With the residual strip below, the X axis's title goes under the
        // strip, and its numbers under both.
        ImPlot::SetupAxes(strip ? nullptr : xLabel.c_str(), ownTitles ? nullptr : yLabel.c_str());
        if (refit) ImPlot::SetupAxesLimits(pd.xmin, pd.xmax, pd.ymin, pd.ymax, ImPlotCond_Always);
        y_title(yLabel);
        origin_axes(true);

        if (!pd.cx.empty()) {
            ImPlotSpec curve;
            curve.LineColor = faded(palette().accent);
            curve.LineWeight = px(2.0f);
            ImPlot::PlotLine("Fitted curve", pd.cx.data(), pd.cy.data(), static_cast<int>(pd.cx.size()), curve);
        }

        if (!levels) {
            plot_points("Data", pd.px, pd.py, px(kMarker), faded(palette().text));
        } else {
            // Each level's points and curve in its colour, under one name in
            // the legend ("[I] = 5"). kin::analyse sorts the points by level,
            // so unique leaves each level once, in the order of pd.curves.
            const std::string zName(def.zName);
            std::vector<double> zs(pd.pz);
            zs.erase(std::unique(zs.begin(), zs.end()), zs.end());
            for (size_t n = 0; n < zs.size(); ++n) {
                const std::string name = zName + " = " + kin::fmt_g(zs[n], 4);
                const ImVec4 col = level_colour(n, fade);
                std::vector<double> xs, ys;
                for (size_t i = 0; i < pd.px.size() && i < pd.pz.size(); ++i)
                    if (pd.pz[i] == zs[n]) {
                        xs.push_back(pd.px[i]);
                        ys.push_back(pd.py[i]);
                    }
                for (const auto& c : pd.curves)
                    if (c.z == zs[n]) {
                        ImPlotSpec line;
                        line.LineColor = col;
                        line.LineWeight = px(2.0f);
                        ImPlot::PlotLine(name.c_str(), c.x.data(), c.y.data(), static_cast<int>(c.x.size()), line);
                    }
                plot_points(name.c_str(), xs, ys, px(kMarker), col);
            }
        }

        if (interceptMeaningful && plotOptions_.extendToXIntercept && pd.xIntercept) {
            const auto x = kin::format_value_sd(*pd.xIntercept, intercept_sd(a, plotType_, *pd.xIntercept),
                                                kin::data_digits(a)).value;
            ImPlot::Annotation(*pd.xIntercept, 0.0, faded(palette().accent), ImVec2(0, px(18.0f)), true, "X = %s",
                               x.c_str());
        }

        // The Calculate box's point: a bright cross on the curve.
        std::vector<ImVec2> crossAt;  // in pixels, for the point numbers to keep clear of
        if (calculated) {
            const auto [X, Y] = kin::plot_coordinates(a, plotType_, calculated->first, calculated->second);
            if (std::isfinite(X) && std::isfinite(Y)) {
                ImPlotSpec cross;
                cross.Marker = ImPlotMarker_Cross;
                cross.MarkerSize = px(7.0f);
                cross.LineWeight = px(2.5f);
                cross.LineColor = faded(prediction_marker_colour());
                cross.Flags = ImPlotItemFlags_NoFit;
                const double xs[1] = {X}, ys[1] = {Y};
                ImPlot::PlotScatter("##calculated", xs, ys, 1, cross);
                crossAt.push_back(ImPlot::PlotToPixels(X, Y));
            }
        }

        if (numberPoints_) {
            push_text(TextStyle::Small);
            number_points(pd, crossAt, ImGui::GetColorU32(faded(palette().textDim)));
            ImGui::PopFont();
        }

        if (markedPoint_ >= 0) {
            const auto it = std::find(pd.labels.begin(), pd.labels.end(), markedPoint_ + 1);
            if (it != pd.labels.end()) {
                const auto i = static_cast<size_t>(it - pd.labels.begin());
                ring(pd.px[i], pd.py[i]);
                ImPlot::Annotation(pd.px[i], pd.py[i], faded(palette().accent), ImVec2(0, -px(24.0f)), true,
                                   "Point %d", *it);
            }
        }

        // The point under the mouse: its exact values, and its row in the
        // data table highlighted.
        if (const int k = point_under_mouse(pd.px, pd.py); k >= 0) {
            ring(pd.px[static_cast<size_t>(k)], pd.py[static_cast<size_t>(k)]);
            // Labels are 1-based indices into a.data: this is the results' point index.
            hoverNext_ = pd.labels[static_cast<size_t>(k)] - 1;
            point_tooltip(a, hoverNext_);
        }
        ImPlot::EndPlot();
    };

    // The residuals against the same X: a good fit scatters them about zero.
    auto residual_strip = [&]() {
        if (!ImPlot::BeginPlot("##residstrip", ImVec2(0, 0), ImPlotFlags_NoTitle | ImPlotFlags_NoLegend)) return;
        std::string residualLabel = a.weights.empty() ? "Residual" : "Raw residual";
        if (!yUnit.empty()) residualLabel += " (" + yUnit + ")";
        ImPlot::SetupAxes(xLabel.c_str(), ownTitles ? nullptr : residualLabel.c_str());
        if (refit) {
            // Symmetric about zero: 2.5 residual SDs, or a quarter more than the
            // largest residual. (With weights the SD is of the weighted residuals;
            // a.resid are not weighted.)
            double r = 2.5 * (std::isfinite(a.fit.stdDev) ? a.fit.stdDev : 0.0);
            for (double e : a.resid)
                if (std::isfinite(e)) r = std::max(r, std::fabs(e) * 1.25);
            if (!(r > 0.0)) r = 1.0;
            ImPlot::SetupAxesLimits(pd.xmin, pd.xmax, -r, r, ImPlotCond_Always);
        }
        y_title(residualLabel);
        origin_axes(false);
        std::vector<double> xs, ys, bx, by;
        for (size_t i = 0; i < a.data.size() && i < a.resid.size(); ++i) {
            const bool big = i < a.largeResidual.size() && a.largeResidual[i];
            (big ? bx : xs).push_back(a.data[i].x);
            (big ? by : ys).push_back(a.resid[i]);
        }
        const float radius = px(4.0f);
        if (a.z.empty()) {
            plot_points("Residual", xs, ys, radius, faded(palette().text));
        } else {
            // In each level's colour, as on the graph.
            std::vector<double> zs(a.z);
            zs.erase(std::unique(zs.begin(), zs.end()), zs.end());
            for (size_t n = 0; n < zs.size(); ++n) {
                std::vector<double> lx, ly;
                for (size_t i = 0; i < a.data.size() && i < a.resid.size(); ++i)
                    if (a.z[i] == zs[n] && !(i < a.largeResidual.size() && a.largeResidual[i])) {
                        lx.push_back(a.data[i].x);
                        ly.push_back(a.resid[i]);
                    }
                plot_points(("##level" + std::to_string(n)).c_str(), lx, ly, radius, level_colour(n, fade));
            }
        }
        // Residuals of 2 SDs or more, in amber.
        plot_points("Large residual", bx, by, radius, faded(palette().warning));
        // As on the graph: the values of the point under the mouse.
        std::vector<double> ax, ay;
        for (size_t i = 0; i < a.data.size() && i < a.resid.size(); ++i) {
            ax.push_back(a.data[i].x);
            ay.push_back(a.resid[i]);
        }
        if (const int k = point_under_mouse(ax, ay); k >= 0) {
            ring(ax[static_cast<size_t>(k)], ay[static_cast<size_t>(k)]);
            hoverNext_ = k;
            point_tooltip(a, k);
        }
        ImPlot::EndPlot();
    };

    if (strip) {
        // Row heights. The caller gives size.y >= plot_min_height(size.x), so the first is positive.
        float ratios[2] = {size.y - stripH, stripH};
        ImGui::SetCursorScreenPos(ImVec2(titleX + titleW, ImGui::GetCursorScreenPos().y));
        if (ImPlot::BeginSubplots("##plots", 2, 1, ImVec2(size.x - titleW, size.y),
                                  ImPlotSubplotFlags_NoTitle | ImPlotSubplotFlags_LinkCols | ImPlotSubplotFlags_NoResize,
                                  ratios)) {
            main_plot(ImVec2(0, 0));
            residual_strip();
            ImPlot::EndSubplots();
        }
    } else {
        main_plot(size);
    }
    ImPlot::PopStyleColor(pushed);
}

}  // namespace app
