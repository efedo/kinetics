// Left panel: the Data, Equation and Fitting options sections (v3.51 Edit
// menu: "enter/edit Data" and "edit equation Type").
//
// Top to bottom in the order of the steps in the strip above: enter the
// data, choose the equation, fit. Each section folds. The Fitting options
// hold the parameter and minimisation settings, which most fits never need
// and so start folded, with the Fit button below them. Every run is edited
// in the same table; the top of the Data section says which run it is.

#include <imgui.h>
#include <imgui_internal.h>  // BeginMenuEx, for the dot beside the current equation's group
#include <imgui_stdlib.h>

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <tuple>
#include <utility>

#include "app/app.hpp"
#include "app/theme.hpp"
#include "app/ui_common.hpp"
#include "core/figures.hpp"
#include "core/guess.hpp"
#include "core/project.hpp"

namespace app {
namespace {

// The equation list, grouped by what the data are, with a line on when to
// use each equation. The first of a group to try is marked.
struct EquationInfo {
    kin::ModelId id;
    const char* name;
    const char* useWhen;
    bool startHere;
};

constexpr EquationInfo kEquations[] = {
    {kin::ModelId::MichaelisMenten, "Michaelis-Menten", "v against [S], rising to a plateau. Suits most enzymes.", true},
    {kin::ModelId::SubstrateInhibition, "Substrate inhibition", "v rising, then falling at high [S]. Gives Km and Ksi.",
     false},
    {kin::ModelId::HillGt0, "Hill (h > 0)", "An S-shaped curve: cooperative binding, h estimated.", false},
    {kin::ModelId::HillGe1, "Hill (h \xE2\x89\xA5 1)", "Only for an enzyme known to be positively cooperative.", false},
    {kin::ModelId::ActivatorGt0, "Activator (h > 0)", "v against [A], with some activity without activator.", true},
    {kin::ModelId::ActivatorGe1, "Activator (h \xE2\x89\xA5 1)", "As above, for an activator known to act cooperatively.",
     false},
    {kin::ModelId::ActivatorEq1, "Activator (h = 1)", "As above, when h does not differ from 1.", false},
    {kin::ModelId::InhibitionLinear, "Linear inhibition", "v falling towards zero as [I] rises. Gives I50.", true},
    {kin::ModelId::InhibitionI50, "Non-linear inhibition (I50)", "Curves the linear equation misses. Gives I50 and h.",
     false},
    {kin::ModelId::InhibitionK50, "Non-linear inhibition (K50)", "v falling to a floor (vmin). Gives the mid-point K50.",
     false},
    {kin::ModelId::TightBinding, "Tight-binding inhibition",
     "Linear inhibition when [I] is near [E]t (Morrison). Needs [E]t.", false},
    {kin::ModelId::MixedInhibition, "Mixed inhibition", "v against [S], a run at each [I]. Gives Kic and Kiu.", true},
    {kin::ModelId::Competitive, "Competitive inhibition", "[I] raises the apparent Km only. Gives Kic.", false},
    {kin::ModelId::Uncompetitive, "Uncompetitive inhibition", "[I] lowers Vmax and Km alike. Gives Kiu.", false},
    {kin::ModelId::Noncompetitive, "Noncompetitive inhibition", "[I] lowers Vmax only (Kic = Kiu). Gives Ki.", false},
    {kin::ModelId::Sequential, "Sequential", "v against [A], a run at each [B]: via a ternary complex.", true},
    {kin::ModelId::PingPong, "Ping-pong", "As above, with no ternary complex: parallel reciprocal lines.", false},
    {kin::ModelId::PhBell, "pH profile (bell)", "v against pH, rising then falling. Gives pKa1 and pKa2.", true},
    {kin::ModelId::PhAcidLimb, "pH profile (acid limb)", "v against pH, rising to a plateau. Gives pKa1.", false},
    {kin::ModelId::PhAlkalineLimb, "pH profile (alkaline limb)", "v against pH, falling from a plateau. Gives pKa2.",
     false},
    {kin::ModelId::Inactivation, "Time-dependent inactivation",
     "Activity against time, a run at each [I]. Gives kinact and KI.", false},
    {kin::ModelId::ProgressCurve, "Progress curves", "Product against time, a run at each [S]0. Gives Km and Vmax.",
     false},
    {kin::ModelId::Arrhenius, "Arrhenius", "log10(v) against temperature in \xC2\xB0" "C. Gives Ea.", false},
    {kin::ModelId::Linear, "Linear regression", "A straight line, Y against X.", false},
};

// The first entry stands in for an equation missing from the list.
const EquationInfo& equation_info(kin::ModelId id) {
    for (const auto& e : kEquations)
        if (e.id == id) return e;
    return kEquations[0];
}

struct EquationGroup {
    const char* title;
    kin::Family a, b;  // the families in the group (b may repeat a)
};

// Every family is in exactly one group, so each equation is listed once.
constexpr EquationGroup kGroups[] = {
    {"Substrate saturation", kin::Family::MichaelisMenten, kin::Family::Hill},
    {"Activators", kin::Family::Activation, kin::Family::Activation},
    {"Inhibitors", kin::Family::Inhibition, kin::Family::Inhibition},
    {"Kinds of inhibition: runs at several [I], fitted together", kin::Family::InhibitionMechanism,
     kin::Family::InhibitionMechanism},
    {"Two substrates: runs at several [B], fitted together", kin::Family::TwoSubstrates, kin::Family::TwoSubstrates},
    {"pH", kin::Family::PhProfile, kin::Family::PhProfile},
    {"Time courses: runs fitted together", kin::Family::Inactivation, kin::Family::Progress},
    {"Other", kin::Family::Arrhenius, kin::Family::Linear},
};

// The curve's shape, for a thumbnail beside its name: x from 0 to 4,
// y from 0 to 1.
double thumbnail_y(kin::ModelId id, double x) {
    using M = kin::ModelId;
    const double h2 = x * x / (1.0 + x * x);
    switch (id) {
    case M::MichaelisMenten: return x / (0.6 + x);
    case M::SubstrateInhibition: return 1.6 * x / (0.6 + x * (1.0 + x / 1.2));
    case M::HillGt0:
    case M::HillGe1: return std::pow(x, 2.5) / (std::pow(1.2, 2.5) + std::pow(x, 2.5));
    case M::ActivatorGt0:
    case M::ActivatorGe1: return 0.3 + 0.65 * h2;
    case M::ActivatorEq1: return 0.3 + 0.65 * x / (0.6 + x);
    case M::InhibitionLinear: return 0.95 / (1.0 + 1.6 * x);
    case M::InhibitionI50: return 0.95 * (1.0 - h2);
    case M::InhibitionK50: return 0.95 - 0.7 * h2;
    case M::Arrhenius: return 0.1 + 0.8 * std::pow(x / 4.0, 1.4);
    case M::Linear: return 0.1 + 0.8 * x / 4.0;
    case M::TightBinding: {
        // Morrison's curve: nearly straight down to [I] = [E]t, then a tail.
        const double e = 1.6, k = 0.05, b = e + x + k;
        return 0.95 * (1.0 - (b - std::sqrt(b * b - 4.0 * e * x)) / (2.0 * e));
    }
    case M::Competitive: return 0.95 * x / (1.4 + x);
    case M::Uncompetitive: return 0.6 * x / (0.3 + x);
    case M::Noncompetitive: return 0.6 * x / (0.6 + x);
    case M::MixedInhibition: return 0.75 * x / (1.0 + x);
    case M::PingPong:
    case M::Sequential: return 0.9 * x / (0.8 + x);
    case M::PhBell: return 1.0 / (1.0 + std::pow(10.0, 1.0 - 1.6 * x) + std::pow(10.0, 1.6 * x - 5.4));
    case M::PhAcidLimb: return 0.95 / (1.0 + std::pow(10.0, 2.5 - 1.6 * x));
    case M::PhAlkalineLimb: return 0.95 / (1.0 + std::pow(10.0, 1.6 * x - 4.0));
    case M::Inactivation: return 0.95 * std::exp(-0.7 * x);
    case M::ProgressCurve: return 0.9 * (1.0 - std::exp(-0.9 * x));
    }
    return 0.0;
}

// The thumbnail at p (its top left): the left and bottom axes, and the curve
// through 24 points.
void draw_thumbnail(kin::ModelId id, ImVec2 p, ImVec2 size, ImU32 col, ImU32 axes) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddLine(ImVec2(p.x, p.y), ImVec2(p.x, p.y + size.y), axes);
    dl->AddLine(ImVec2(p.x, p.y + size.y), ImVec2(p.x + size.x, p.y + size.y), axes);
    ImVec2 pts[24];
    for (int i = 0; i < 24; ++i) {
        const double x = 4.0 * i / 23.0;
        const double y = std::clamp(thumbnail_y(id, x), 0.0, 1.0);
        pts[i] = ImVec2(p.x + static_cast<float>(x / 4.0) * size.x, p.y + size.y - static_cast<float>(y) * size.y);
    }
    dl->AddPolyline(pts, 24, col, ImDrawFlags_None, 1.5f);
}

}  // namespace

const char* equation_name(kin::ModelId id) { return equation_info(id).name; }

void App::draw_left_panel() {
    // Alt+D and Alt+T put the cursor in a section, which must be open.
    if (focusTable_) dataOpen_ = true;
    if (focusModel_) equationOpen_ = true;
    // Everything here, the Fit button too, has the panel's left and right
    // edges. As a tab of a single panel it is no wider than the panel can be.
    const float width = std::min(ImGui::GetContentRegionAvail().x, ImGui::GetFontSize() * 34.0f);
    // Keep Fit in reach even with expanded settings or large text.
    const float buttonH = std::round(ImGui::GetFrameHeight() * 1.25f);
    const float reserve = buttonH + ImGui::GetStyle().ItemSpacing.y;
    if (ImGui::BeginChild("##inputs", ImVec2(width, -reserve))) {
        draw_data_table();
        const float footerTop = ImGui::GetCursorPosY();
        draw_model_section();
        draw_fit_section();
        leftFooterHeight_ = ImGui::GetCursorPosY() - footerTop;
    }
    ImGui::EndChild();
    if (ImGui::BeginChild("##fitFooter", ImVec2(width, buttonH), 0, ImGuiWindowFlags_NoScrollbar))
        draw_fit_button();
    ImGui::EndChild();
}

// The run the table shows, at the top of the Data section: a list of the
// runs to choose from, buttons to step through them (when there are several),
// and one to add a run. Leaves `tools` free at the end of the row, or returns
// false when there is no room for it.
bool App::draw_run_row(float tools) {
    const int n = static_cast<int>(runs_.size());
    const float fs = ImGui::GetFontSize();
    const float gap = tool_gap();
    field_label("Run");
    const std::string own = run_own_name(current_);
    const std::string preview = std::to_string(current_ + 1) + (n > 1 ? " of " + std::to_string(n) : "") +
                                (own.empty() ? "" : ": " + own);
    const float buttons = (ImGui::GetFrameHeight() + gap) * (n > 1 ? 3.0f : 1.0f);
    const float room = ImGui::GetContentRegionAvail().x - buttons;
    const bool fits = room - tools >= fs * 6.0f;
    ImGui::SetNextItemWidth(std::max(fits ? room - tools : room, fs * 6.0f));
    if (begin_combo("##run", preview.c_str())) {
        // select_run() keeps the number of runs, so the loop can go on after it.
        for (int k = 0; k < n; ++k) {
            ImGui::PushID(k);
            if (ImGui::Selectable(run_label(k).c_str(), k == current_) && k != current_) select_run(k);
            if (k == current_) ImGui::SetItemDefaultFocus();
            ImGui::PopID();
        }
        ImGui::EndCombo();
    }
    item_tooltip(n > 1 ? "The run this table shows. The Runs tab lists every run with its results (Alt+W)."
                       : "Add runs, with the + here or on the Runs tab, to fit several with the same equation.");
    if (n > 1) {
        ImGui::SameLine(0.0f, gap);
        ImGui::BeginDisabled(current_ <= 0);
        if (arrow_button("##prevrun", ImGuiDir_Left)) select_run(current_ - 1);
        ImGui::SetItemTooltip("Previous run");
        ImGui::EndDisabled();
        ImGui::SameLine(0.0f, gap);
        ImGui::BeginDisabled(current_ >= n - 1);
        if (arrow_button("##nextrun", ImGuiDir_Right)) select_run(current_ + 1);
        ImGui::SetItemTooltip("Next run");
        ImGui::EndDisabled();
    }
    ImGui::SameLine(0.0f, gap);
    const char* addTip = "Add a run, with an empty table";
    if (style_native()) {
        if (icon_button("##addrun", Icon::Plus, addTip, true)) add_run();
    } else {
        if (ImGui::Button("+##addrun", ImVec2(ImGui::GetFrameHeight(), 0.0f))) add_run();
        ImGui::SetItemTooltip("%s", addTip);
    }
    return fits;
}

bool App::levels_shown() const {
    if (!levelName_.empty() || kin::uses_level(model_)) return true;
    for (const auto& r : runs_)
        if (!r.level.empty()) return true;
    return false;
}

std::string App::level_heading() const {
    if (!levelName_.empty()) return levelName_;
    // The equation's name for it, when it has one.
    return kin::uses_level(model_) ? std::string(kin::model_def(model_).zName) : "Level";
}

// The run's second concentration, when the runs differ in one.
void App::draw_level_row() {
    if (!levels_shown()) return;
    const float fs = ImGui::GetFontSize();
    field_label(level_heading() + " in this run");
    ImGui::SetNextItemWidth(fs * 5.5f);
    // Edited in runs_ itself: the level is not among the members commit_run() and load_run() copy.
    if (ImGui::InputTextWithHint("##runlevel", "none", &runs_[static_cast<size_t>(current_)].level,
                                 ImGuiInputTextFlags_CharsScientific))
        level_changed();
    item_tooltip(kin::uses_level(model_)
                     ? "The " + level_heading() + " at which this run was measured. The equation fits all the runs "
                                                  "together, each at its own value. Saved with the analysis."
                     : std::string("The concentration of what changes from run to run (named on the Runs tab), at "
                                   "which this run was measured: for example its inhibitor concentration. Saved "
                                   "with the analysis."));
}

void App::section_fold_heading(Section s, const char* title, bool& open, bool first) {
    const bool asked = gotoSection_ && *gotoSection_ == s;
    if (asked) {
        open = true;
        gotoSection_.reset();
    }
    const bool clicked = foldable_heading(title, open, first);
    // Bring the section into view; the panel scrolls when the window is too
    // short for everything.
    if (asked || (clicked && open)) ImGui::SetScrollHereY(0.0f);
}

void App::draw_equation_menu() {
    // A submenu for each group of the Equation section's list (all 32 lines
    // at once ran past the bottom of the window), named by the group's title
    // up to any ':', with v3.51's menu letters (and version 4's after them)
    // as the shortcuts. The current equation's group is marked with a dot.
    const auto& current = kin::model_def(model_);
    for (const auto& g : kGroups) {
        std::string title = g.title;
        if (const auto colon = title.find(':'); colon != std::string::npos) title.resize(colon);
        const bool here = current.family == g.a || current.family == g.b;
        if (!begin_submenu(title.c_str(), here ? "\xE2\x80\xA2" : nullptr)) continue;
        for (const auto& info : kEquations) {
            const auto& m = kin::model_def(info.id);
            if (m.family != g.a && m.family != g.b) continue;
            const char shortcut[2] = {m.letter, '\0'};
            if (ImGui::MenuItem(info.name, shortcut, m.id == model_) && m.id != model_) set_model(m.id);
            item_tooltip(info.useWhen);
        }
        ImGui::EndMenu();
    }
}

void App::draw_model_section() {
    section_fold_heading(Section::Equation, "Equation", equationOpen_);
    help_link(HelpId::Equation);
    heading_gap();
    if (!equationOpen_) return;
    // The equation at the start of the frame: one chosen from the list shows its formula from the next.
    const auto& def = kin::model_def(model_);
    const float fs = ImGui::GetFontSize();
    // In a short window the formula goes into the list's tooltip.
    const bool shortWindow = ImGui::GetMainViewport()->WorkSize.y < fs * 41.0f;
    if (focusModel_) {
        ImGui::SetKeyboardFocusHere();
        focusModel_ = false;
    }
    ImGui::SetNextItemWidth(-FLT_MIN);
    // The list is wider than the panel, to fit the "use when" lines.
    const auto viewport = ImGui::GetMainViewport()->WorkSize;
    const float maxWidth = viewport.x - 2 * ImGui::GetStyle().DisplaySafeAreaPadding.x;
    ImGui::SetNextWindowSizeConstraints(ImVec2(std::min(fs * 30.0f, maxWidth), 0.0f),
                                        ImVec2(maxWidth, viewport.y * 0.85f));
    if (begin_combo("##model", equation_name(model_), ImGuiComboFlags_HeightLargest)) {
        const ImGuiStyle& st = ImGui::GetStyle();
        const float lineH = ImGui::GetTextLineHeight();
        const ImVec2 thumb(fs * 2.2f, lineH * 1.5f);
        for (const auto& g : kGroups) {
            group_label(g.title);
            for (const auto& info : kEquations) {
                const auto& m = kin::model_def(info.id);
                if (m.family != g.a && m.family != g.b) continue;
                const bool selected = m.id == model_;
                ImGui::PushID(static_cast<int>(m.id));
                // Two lines: the name (and "start here"), then when to use it.
                const ImVec2 p = ImGui::GetCursorScreenPos();
                const float h = lineH * 2.0f + st.ItemSpacing.y * 0.5f;
                if (ImGui::Selectable("##eq", selected, 0, ImVec2(0.0f, h)) && !selected) set_model(m.id);
                if (selected) ImGui::SetItemDefaultFocus();
                ImGui::SetItemTooltip("%s", std::string(m.equation).c_str());
                const float x = p.x + thumb.x + fs * 0.6f;
                const float right = ImGui::GetItemRectMax().x - st.FramePadding.x;
                draw_thumbnail(m.id, ImVec2(p.x + fs * 0.1f, p.y + (h - thumb.y) * 0.5f), thumb,
                               ImGui::GetColorU32(palette().accent),
                               ImGui::GetColorU32(ImVec4(palette().textDim.x, palette().textDim.y, palette().textDim.z, 0.5f)));
                ImDrawList* dl = ImGui::GetWindowDrawList();
                dl->AddText(ImVec2(x, p.y), ImGui::GetColorU32(ImGuiCol_Text), info.name);
                if (info.startHere && ImGui::CalcTextSize(info.name).x + ImGui::CalcTextSize("  start here").x < right - x) {
                    const char* tag = "start here";
                    const float tw = ImGui::CalcTextSize(tag).x;
                    dl->AddText(ImVec2(right - tw, p.y), ImGui::GetColorU32(palette().accent), tag);
                }
                const std::string use = fit_text(info.useWhen, right - x);
                dl->AddText(ImVec2(x, p.y + lineH + st.ItemSpacing.y * 0.25f), ImGui::GetColorU32(palette().textDim),
                            use.c_str());
                // v3.51's menu letters still choose an equation while the list is open
                // (ImGuiKey_A to ImGuiKey_Z are consecutive; the letters run from a to x).
                if (ImGui::IsKeyPressed(static_cast<ImGuiKey>(ImGuiKey_A + (m.letter - 'a')), false) &&
                    !ImGui::GetIO().KeyCtrl && !ImGui::GetIO().KeyAlt) {
                    if (!selected) set_model(m.id);
                    ImGui::CloseCurrentPopup();
                }
                ImGui::PopID();
            }
        }
        ImGui::EndCombo();
    }
    const char* letters = "Alt+T. Letters a to x choose an equation while the list is open (a to k are v3.51's menu).";
    item_tooltip(shortWindow ? std::string(def.equation) + "\n\n" + letters : std::string(letters));
    if (!shortWindow) {
        ImGui::PushStyleColor(ImGuiCol_Text, palette().textDim);
        ImGui::TextWrapped("%s", std::string(def.equation).c_str());
        ImGui::PopStyleColor();
    }
    draw_enzyme_row();
    draw_assay_row();
}

void App::draw_enzyme_row() {
    const bool arrhenius = model_ == kin::ModelId::Arrhenius;
    const auto enzymeIndex = kin::param_index(model_, kin::Role::EnzymeConc);
    const bool tight = enzymeIndex.has_value();
    if (!arrhenius && !tight && !kin::param_index(model_, kin::Role::Vmax)) return;
    const float fs = ImGui::GetFontSize();
    field_label("[E]t");
    ImGui::SetNextItemWidth(fs * 5.5f);
    if (ImGui::InputTextWithHint("##enzyme", tight ? "needed" : "optional", &enzymeText_,
                                 ImGuiInputTextFlags_CharsScientific))
        enzyme_changed();
    item_tooltip(tight       ? "The enzyme's total concentration in the assays, in the units of [I]. Tight-binding "
                               "inhibition is fitted with it (or with [E]t fixed under Fitting options)."
                 : arrhenius ? "The enzyme's total concentration, in the concentration unit of the rates, for the "
                               "activation entropy and free energy (the enthalpy and Q10 need none). Blank for none."
                             : "The enzyme's total concentration, in the concentration unit of v, for kcat and "
                               "kcat/Km. Blank for none.");
    if (tight) {
        const auto& e = params_[static_cast<size_t>(*enzymeIndex)];
        if (e.fixed && e.value > 0.0)
            ImGui::TextWrapped("Fitting options override this field with [E]t = %s.", number_text(e.value).c_str());
        return;
    }
    const char* per = "rates per";
    same_line_if_fits(ImGui::CalcTextSize(per).x + fs * 6.5f);
    field_label(per);
    ImGui::SetNextItemWidth(fs * 6.0f);
    if (begin_combo("##ratetime", kin::time_unit_name(rateTime_))) {
        for (auto u : {kin::TimeUnit::Second, kin::TimeUnit::Minute, kin::TimeUnit::Hour})
            if (ImGui::Selectable(kin::time_unit_name(u), u == rateTime_) && u != rateTime_) {
                rateTime_ = u;
                enzyme_changed();
                save_settings();
            }
        ImGui::EndCombo();
    }
    item_tooltip("The time unit of the rates: kcat is given per second.");
}

void App::draw_assay_row() {
    const bool i50 = model_ == kin::ModelId::InhibitionLinear || model_ == kin::ModelId::InhibitionI50 ||
                     model_ == kin::ModelId::TightBinding;
    if (!i50) return;
    const float fs = ImGui::GetFontSize();
    const char* tip = "For Ki from the inhibitor's I50 (Cheng-Prusoff): the substrate's concentration in these assays "
                      "and its Km, in the units of [I]. Blank for none.";
    field_label("Assay [S]");
    ImGui::SetNextItemWidth(fs * 5.0f);
    if (ImGui::InputTextWithHint("##assays", "optional", &assaySubstrateText_, ImGuiInputTextFlags_CharsScientific))
        enzyme_changed();
    item_tooltip(tip);
    same_line_if_fits(ImGui::CalcTextSize("Km").x + fs * 6.0f);
    field_label("Km");
    ImGui::SetNextItemWidth(fs * 5.0f);
    if (ImGui::InputTextWithHint("##assaykm", "optional", &assayKmText_, ImGuiInputTextFlags_CharsScientific))
        enzyme_changed();
    item_tooltip(tip);
}

void App::draw_parameter_table() {
    const auto& def = kin::model_def(model_);
    const bool linear = def.family == kin::Family::Linear;
    const bool manual = guess_ == kin::GuessMode::Manual && !linear;
    const bool bounds = showBounds_ && !linear;
    const int cols = bounds ? 5 : 3;
    const float numWidth = ImGui::GetFontSize() * 6.5f;

    const auto iv0 = kin::param_index(model_, kin::Role::V0);
    std::optional<double> measured;
    int measuredDigits = 2;
    if (iv0 && params_[static_cast<size_t>(*iv0)].fixed) {
        const auto points = kin::uses_level(model_) ? joint_request().data : table_points();
        measured = kin::mean_at_zero(points);
        measuredDigits = kin::data_digits(points);
    }

    if (ImGui::BeginTable("##params", cols, ImGuiTableFlags_SizingFixedFit)) {
        ImGui::TableSetupColumn("Parameter", ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableSetupColumn("Fixed");
        ImGui::TableSetupColumn(manual ? "Fixed value / estimate" : "Fixed value", ImGuiTableColumnFlags_WidthFixed, numWidth);
        if (bounds) {
            ImGui::TableSetupColumn("Min", ImGuiTableColumnFlags_WidthFixed, numWidth);
            ImGui::TableSetupColumn("Max", ImGuiTableColumnFlags_WidthFixed, numWidth);
        }
        table_headings(true);
        // params_ holds one setting per parameter of model_ (set_model, open_analysis_file).
        for (size_t j = 0; j < def.params.size(); ++j) {
            auto& s = params_[j];
            const auto& pd = def.params[j];
            ImGui::PushID(static_cast<int>(j));
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::AlignTextToFramePadding();
            ImGui::TextUnformatted(std::string(pd.name).c_str());

            ImGui::TableNextColumn();
            ImGui::BeginDisabled(!pd.fixable);
            if (check_box("##fixed", &s.fixed)) {
                if (!s.fixed) s.meanAtZero = false;
                mark_stale();
            }
            ImGui::EndDisabled();
            if (!pd.fixable) ImGui::SetItemTooltip("This parameter is always fitted.");

            ImGui::TableNextColumn();
            const bool editable = s.fixed || manual;
            // Tight binding's [E]t fixed without a value of its own takes the one typed under the equation.
            if (pd.role == kin::Role::EnzymeConc && s.fixed && !(s.value > 0.0)) {
                ImGui::AlignTextToFramePadding();
                ImGui::TextDisabled("as above");
                ImGui::SetItemTooltip("The [E]t given under the equation");
            } else if (pd.role == kin::Role::V0 && s.fixed && s.meanAtZero && measured) {
                ImGui::AlignTextToFramePadding();
                ImGui::TextUnformatted(kin::entered_text(*measured, measuredDigits).c_str());
            } else if (editable) {
                ImGui::SetNextItemWidth(-FLT_MIN);
                if (ImGui::InputDouble("##value", &s.value, 0.0, 0.0, "%.6g")) mark_stale();
                ImGui::SetItemTooltip(s.fixed ? "Value the parameter is fixed at" : "Initial estimate for the fit");
            } else {
                ImGui::AlignTextToFramePadding();
                ImGui::TextDisabled("automatic");
            }
            if (bounds) {
                ImGui::TableNextColumn();
                ImGui::SetNextItemWidth(-FLT_MIN);
                if (ImGui::InputDouble("##min", &s.min, 0.0, 0.0, "%.4g")) mark_stale();
                ImGui::TableNextColumn();
                ImGui::SetNextItemWidth(-FLT_MIN);
                if (ImGui::InputDouble("##max", &s.max, 0.0, 0.0, "%.4g")) mark_stale();
            }
            ImGui::PopID();
        }
        ImGui::EndTable();
    }

    if (iv0 && params_[static_cast<size_t>(*iv0)].fixed) {
        const auto j = static_cast<size_t>(*iv0);
        auto& s = params_[j];
        const auto label = "Use mean at " + std::string(def.xName) + " = 0 for " + std::string(def.params[j].name);
        if (check_box(label.c_str(), &s.meanAtZero)) mark_stale();
        if (s.meanAtZero && !measured)
            ImGui::TextWrapped("No usable point at zero. The entered fixed value will be used.");
    }
    if (!linear) {
        check_box("Show bounds", &showBounds_);
        next_choice();
    }
    if (minor_button("Reset parameters")) {
        params_ = kin::default_param_settings(model_);
        mark_stale();
    }
    if (manual) {
        ImGui::SameLine();
        if (minor_button("Use automatic estimates")) {
            // From the data Fit uses: the run shown's, sorted by x (clean_data) as automatic_guess needs, or,
            // for an equation fitted to the runs together, every run's with its level. The fixed parameters
            // keep their values.
            std::vector<double> g;
            if (kin::uses_level(model_)) {
                const auto request = joint_request();
                if (!request.data.empty()) g = kin::automatic_guess(model_, request.data, request.z, params_);
            } else {
                const auto pts = kin::clean_data(table_points());
                if (!pts.empty()) g = kin::automatic_guess(model_, pts, params_);
            }
            if (g.empty()) {
                error("Enter data first: the estimates are calculated from the data.");
            } else {
                // Rough values, to be read and edited: three digits are enough to start from.
                for (size_t j = 0; j < params_.size() && j < g.size(); ++j)
                    if (!params_[j].fixed) params_[j].value = std::strtod(kin::to_digits(g[j], 3).c_str(), nullptr);
                mark_stale();
            }
        }
    }
}

namespace {

// The Fit button: a "play" triangle and the label, on a button across the
// panel. Returns true when pressed.
bool play_button(const char* label) {
    const float fs = ImGui::GetFontSize();
    const ImVec2 ts = ImGui::CalcTextSize(label);
    const float th = std::round(fs * 0.7f);  // the triangle's height
    const float tw = std::round(th * 0.87f);  // and width
    const float gap = std::round(fs * 0.45f);
    const bool pressed = primary_button("##fit", ImGui::GetContentRegionAvail());
    const ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
    const float x = std::floor((a.x + b.x - (tw + gap + ts.x)) * 0.5f);
    const float cy = std::floor((a.y + b.y) * 0.5f);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImU32 ink = ImGui::GetColorU32(primary_text_colour());  // dimmed when disabled
    dl->AddTriangleFilled(ImVec2(x, cy - th * 0.5f), ImVec2(x + tw, cy), ImVec2(x, cy + th * 0.5f), ink);
    dl->AddText(ImVec2(x + tw + gap, std::floor(cy - ts.y * 0.5f)), ink, label);
    return pressed;
}

}  // namespace

void App::draw_fit_button() {
    const auto& def = kin::model_def(model_);
    // An equation fitted to the runs together needs data in any run, not this one.
    const bool haveData = kin::uses_level(model_) ? have_data() : !kin::clean_data(table_points()).empty();

    ImGui::BeginDisabled(!haveData);
    const char* label = results_stale() ? "Fit again (F5)" : "Fit (F5)";
    if (play_button(label)) request_fit();
    ImGui::EndDisabled();
    if (!haveData)
        item_tooltip("Enter data first: type or paste " + std::string(def.xName) + " and " + std::string(def.yName) +
                     " values in the table above.");
    else
        item_tooltip(std::string(results_stale() ? "The equation or settings have changed: fit again to update the "
                                                   "results"
                                                 : "Fit the equation to this run's data") +
                     (runs_.size() > 1 ? ". Fit all runs, on the Runs tab, fits every run." : "."));
}

void App::draw_fit_section() {
    section_fold_heading(Section::Fit, "Fitting options", fitOpen_);
    help_link(HelpId::FittingOptions);
    heading_gap();
    if (fitOpen_) {
        draw_parameter_table();
        ImGui::Spacing();
        draw_fit_settings();
    }
    if (analysis_ && !stale_ && !analysis_->linear && analysis_->fit.status != kin::FitStatus::Converged)
        warning_text("The last fit did not converge. See the Results tab.", analysis_->fit.message);
}

void App::draw_fit_settings() {
    const bool linear = kin::model_def(model_).family == kin::Family::Linear;
    // A group, so that one tooltip (at the end) covers the form, all disabled for linear regression.
    ImGui::BeginGroup();
    ImGui::BeginDisabled(linear);
    if (ImGui::BeginTable("##fitform", 2, ImGuiTableFlags_SizingFixedFit)) {
        ImGui::TableSetupColumn("label");
        ImGui::TableSetupColumn("field", ImGuiTableColumnFlags_WidthStretch);
        form_row("Method");
        // radio_button(label, bool) is true on a click even on the option already chosen.
        if (radio_button("Marquardt-Levenberg", method_ == kin::Method::Marquardt) &&
            method_ != kin::Method::Marquardt) {
            method_ = kin::Method::Marquardt;
            mark_stale();
        }
        next_choice();
        if (radio_button("Gauss-Newton", method_ == kin::Method::GaussNewton) &&
            method_ != kin::Method::GaussNewton) {
            method_ = kin::Method::GaussNewton;
            mark_stale();
        }
        form_row("Initial estimates");
        if (radio_button("Automatic", guess_ == kin::GuessMode::Automatic) &&
            guess_ != kin::GuessMode::Automatic) {
            guess_ = kin::GuessMode::Automatic;
            mark_stale();
        }
        next_choice();
        if (radio_button("Manual", guess_ == kin::GuessMode::Manual) && guess_ != kin::GuessMode::Manual) {
            guess_ = kin::GuessMode::Manual;
            mark_stale();
        }
        form_row("Weights");
        if (begin_combo("##weights", weighting_ == kin::Weighting::None ? "None (constant error)"
                                     : weighting_ == kin::Weighting::InverseY ? "1/Y"
                                     : weighting_ == kin::Weighting::InverseY2 ? "1/Y\xC2\xB2 (constant % error)"
                                                                               : "1/SD\xC2\xB2 of replicates")) {
            const std::pair<kin::Weighting, const char*> choices[] = {
                {kin::Weighting::None, "None (constant error)"},
                {kin::Weighting::InverseY, "1/Y"},
                {kin::Weighting::InverseY2, "1/Y\xC2\xB2 (constant % error)"},
                {kin::Weighting::ReplicateSd, "1/SD\xC2\xB2 of replicates"}};
            for (const auto& [w, label] : choices)
                if (ImGui::Selectable(label, w == weighting_) && w != weighting_) {
                    weighting_ = w;
                    mark_stale();
                    save_settings();
                }
            ImGui::EndCombo();
        }
        if (!linear)
            item_tooltip("How much each point counts. None: every point alike, for errors of the same size at every "
                         "concentration. 1/Y\xC2\xB2: for errors in proportion to the rate. 1/Y: in between, as for "
                         "counts. 1/SD\xC2\xB2: from the replicates at each concentration (every one needs two or "
                         "more).");
        form_row("Iteration limit");
        ImGui::SetNextItemWidth(ImGui::GetFontSize() * 7.0f);
        // 0 stands for the method's default.
        if (spin_box("##maxit", &maxIterations_, 10, 50)) {
            maxIterations_ = std::clamp(maxIterations_, 0, 100000);
            mark_stale();
        }
        if (!linear) ImGui::SetItemTooltip(method_ == kin::Method::Marquardt ? "0 = default (200)" : "0 = default (30)");
        if (!linear && maxIterations_ == 0) {
            ImGui::SameLine();
            ImGui::TextDisabled("(default: %d)", method_ == kin::Method::Marquardt ? 200 : 30);
        }
        ImGui::EndTable();
    }
    ImGui::EndDisabled();
    ImGui::EndGroup();
    if (linear) ImGui::SetItemTooltip("Linear regression is solved directly.");
}

namespace {

// The data table's height: what the panel leaves above `footer`, but always
// a few rows (the panel scrolls if the window is too short for both).
float table_height(float footer) {
    // The grid itself enforces three rows. Measure from the top of this
    // scrollable child so scrolling cannot change the number of visible rows.
    return ImGui::GetWindowHeight() - ImGui::GetCursorPosY() - footer;
}

// The current table row in the accent colour: the point under the mouse on
// the graph.
void highlight_row() {
    const ImVec4 a = palette().accent;
    ImGui::TableSetBgColor(ImGuiTableBgTarget_RowBg1, ImGui::GetColorU32(ImVec4(a.x, a.y, a.z, 0.35f)));
}

}  // namespace

void App::draw_citation() {
    const std::string text = citation(current_);
    if (text.empty()) return;
    // Its start, the authors and the year, as a link; the whole in the tooltip.
    const float room = ImGui::GetContentRegionAvail().x;
    ImGui::TextDisabled("Source:");
    ImGui::SameLine();
    const float left = room - ImGui::GetItemRectSize().x - ImGui::GetStyle().ItemSpacing.x;
    const auto year = text.find(')');
    const std::string authors = text.substr(0, year == std::string::npos || year > 80 ? 80 : year + 1);
    const std::string link(kin::citation_link(text));
    ImGui::PushID("##citation");
    if (link.empty()) ImGui::TextUnformatted(fit_text(authors, left).c_str());
    else if (text_link(fit_text(authors, left).c_str())) open_link(link);
    ImGui::PopID();
    // What a click opens comes first, where a long citation cannot push it out of sight.
    item_tooltip(link.empty() ? text : "Opens " + link + "\n\n" + text.substr(0, text.size() - link.size()));
}

void App::draw_data_table() {
    const auto& def = kin::model_def(model_);
    const bool arrhenius = def.family == kin::Family::Arrhenius;

    section_fold_heading(Section::Data, "Data", dataOpen_, true);
    help_link(HelpId::Data);
    heading_gap();

    // The table always ends with a blank row, to type the next point into.
    if (rows_.empty() || !rows_.back().x.empty() || !rows_.back().y.empty()) rows_.push_back({});
    if (!dataOpen_) return;

    // The run, and at the end of its row the table's own commands as icons.
    const float gap = tool_gap();
    const float icons = ImGui::GetFrameHeight() * 4.0f + gap * 3.0f;
    if (draw_run_row(icons + ImGui::GetFontSize() * 0.6f)) same_line_right(icons);
    const bool haveData = std::any_of(rows_.begin(), rows_.end(), [](const DataRow& r) {
        return !r.x.empty() || !r.y.empty();
    });
    if (icon_button("##paste", Icon::Paste,
                    "Paste two columns into this run with Undo, or paste more columns to import several runs"))
        paste_table_from_clipboard();
    ImGui::SameLine(0.0f, gap);
    if (icon_button("##open", Icon::Open, (std::string("Import data (File > Import data). ") + kImportDataTip).c_str()))
        show_open_dialog(FilePurpose::ImportData, default_dir());
    ImGui::SameLine(0.0f, gap);
    ImGui::BeginDisabled(!haveData);
    if (icon_button("##save", Icon::Save, "Save this run's data as a two-column CSV file"))
        show_save_dialog(FilePurpose::SaveTable,
                         tablePath_.empty() ? default_dir() + "data.csv" : path_to_utf8(tablePath_));
    ImGui::SameLine(0.0f, gap);
    if (icon_button("##clear", Icon::Clear, "Clear this run's data (Undo in the status bar)")) clear_table();
    ImGui::EndDisabled();
    draw_level_row();
    draw_citation();

    // After Fit (F5) with nothing to fit, say what to do here instead of in
    // an error box; the note goes once there are data.
    if (showEmptyHint_ && !kin::clean_data(table_points()).empty()) showEmptyHint_ = false;
    if (showEmptyHint_)
        warning_text(("Enter data first: type or paste " + std::string(def.xName) + " and " + std::string(def.yName) +
                      " values in the table, then press Fit.")
                         .c_str(),
                     "");

    int hoverRow = -1;
    if (const auto source = point_source(hoveredPoint_); source && source->first == current_)
        hoverRow = source->second;

    // A plain spreadsheet grid: thin lines, the headings and the row numbers
    // on grey, and blank rows to the bottom, to type in anywhere. A cell's
    // text field is the whole cell, without a box of its own; the cell being
    // edited has an outline.
    // A row's menu only notes an insertion or deletion: it is made after the
    // table, so that the row indices hold while it is drawn.
    int insertAt = -1, deleteAt = -1;
    const float fs = ImGui::GetFontSize();
    // (Whole pixels, so that every row is the same height, as the clipper
    // below assumes.)
    const ImVec2 pad(std::round(fs * 0.5f), std::round(fs * 0.22f));
    const float rowH = std::ceil(fs) + 2.0f * pad.y;
    const int headRows = arrhenius ? 1 : 2;  // the headings, and the units (none for Arrhenius)
    // As many rows as fit, so that the grid ends on a whole row; blank rows
    // below the data fill it (`shown` counts them).
    const float room = table_height(leftFooterHeight_);
    const int fit = std::max(static_cast<int>((room - 2.0f) / rowH) - headRows, 3);
    const int stored = static_cast<int>(rows_.size());  // the last of them is blank
    const int shown = std::max(stored, fit);
    const float tableH = rowH * static_cast<float>(headRows + fit) + 1.0f;

    const ImVec4 dim = palette().textDim;
    const ImU32 line = ImGui::GetColorU32(ImVec4(dim.x, dim.y, dim.z, 0.32f));
    const ImU32 grey = ImGui::GetColorU32(ImVec4(dim.x, dim.y, dim.z, 0.12f));
    ImGui::PushStyleVar(ImGuiStyleVar_CellPadding, ImVec2(0.0f, 0.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, pad);
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0.0f, 0.0f));
    ImGui::PushStyleColor(ImGuiCol_TableBorderLight, line);
    ImGui::PushStyleColor(ImGuiCol_TableBorderStrong, line);
    ImGui::PushStyleColor(ImGuiCol_FrameBg, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
    ImGui::PushStyleColor(ImGuiCol_NavCursor, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));  // the outline below instead
    // An outline on the cell just drawn while it is edited, or has the
    // keyboard's focus.
    auto outline = [&]() {
        if (!ImGui::IsItemActive() && !(ImGui::IsItemFocused() && ImGui::GetIO().NavVisible)) return;
        no_focus_ring();
        ImGui::GetWindowDrawList()->AddRect(ImGui::GetItemRectMin(), ImGui::GetItemRectMax(),
                                            ImGui::GetColorU32(palette().accent), 0.0f, 0, 2.0f);
    };
    // Enter and the arrow keys, after a cell's field: `row` is its data row,
    // or -1 for the units.
    auto step_cell = [&](int row, int col) {
        const bool enter = ImGui::IsKeyPressed(ImGuiKey_Enter) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter);
        if (ImGui::IsItemDeactivated() ? enter : ImGui::IsItemActive() && ImGui::IsKeyPressed(ImGuiKey_DownArrow))
            nextCell_ = {row + 1, col};
        else if (ImGui::IsItemActive() && ImGui::IsKeyPressed(ImGuiKey_UpArrow) && row > 0)
            nextCell_ = {row - 1, col};
    };
    const float tableW = ImGui::GetContentRegionAvail().x;
    if (style_native()) {  // white cells on the grey window
        const ImVec2 p = ImGui::GetCursorScreenPos();
        ImGui::GetWindowDrawList()->AddRectFilled(p, ImVec2(p.x + tableW, p.y + tableH),
                                                  ImGui::GetColorU32(card_colour()));
    }
    if (ImGui::BeginTable("##data", 3, ImGuiTableFlags_Borders | ImGuiTableFlags_ScrollY,
                          ImVec2(tableW, tableH))) {
        // The cell to put the cursor in: the first one, when asked for, or
        // the one above or below the last, as in a spreadsheet.
        int focusRow = -1, focusCol = 0;
        if (std::exchange(focusTable_, false)) {
            focusRow = 0;
            ImGui::SetScrollY(0.0f);
        } else if (nextCell_) {
            std::tie(focusRow, focusCol) = *nextCell_;
        }
        nextCell_.reset();
        focusRow = std::min(focusRow, shown - 1);  // down from the last row stays on it

        // The headings, with the units under them, stay in view while the
        // rows scroll.
        ImGui::TableSetupScrollFreeze(0, headRows);
        ImGui::TableSetupColumn("#", ImGuiTableColumnFlags_WidthFixed, fs * 2.4f);
        ImGui::TableSetupColumn("X", ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableSetupColumn("Y", ImGuiTableColumnFlags_WidthStretch);
        auto grey_row = [&]() {
            ImGui::TableNextRow(ImGuiTableRowFlags_None, rowH);
            ImGui::TableSetBgColor(ImGuiTableBgTarget_RowBg0, grey);
            ImGui::TableNextColumn();
        };
        grey_row();
        for (int c = 0; c < 2; ++c) {
            ImGui::TableNextColumn();
            ImGui::SetCursorPos(ImVec2(ImGui::GetCursorPosX() + pad.x, ImGui::GetCursorPosY() + pad.y));
            ImGui::TextUnformatted(std::string(c == 0 ? def.xName : def.yName).c_str());
        }
        if (!arrhenius) {
            // Optional units, used in the results, the graph and reports.
            grey_row();
            for (int c = 0; c < 2; ++c) {
                ImGui::TableNextColumn();
                std::string& unit = c == 0 ? xUnit_ : yUnit_;
                ImGui::PushStyleColor(ImGuiCol_Text, palette().textDim);
                ImGui::SetNextItemWidth(-FLT_MIN);
                ImGui::InputTextWithHint(c == 0 ? "##xunit" : "##yunit", "unit", &unit);
                ImGui::PopStyleColor();
                outline();
                step_cell(-1, c);
                if (ImGui::IsItemDeactivatedAfterEdit()) save_settings();
                item_tooltip(c == 0 ? "The unit of " + std::string(def.xName) + ", e.g. \xC2\xB5M (optional). It is "
                                      "shown with the half-saturation constant, on the graph and in reports."
                                    : "The unit of " + std::string(def.yName) + ", e.g. nmol/min/mg (optional). It "
                                      "is shown with Vmax and v0, on the graph and in reports.");
            }
        }

        // Only the rows in view are drawn, and those the cursor or the
        // highlight go to, so that focus and scrolling can reach them.
        ImGuiListClipper clipper;
        clipper.Begin(shown, rowH);
        if (focusRow >= 0) clipper.IncludeItemByIndex(focusRow);
        if (hoverRow >= 0) clipper.IncludeItemByIndex(hoverRow);
        while (clipper.Step()) {
            for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; ++i) {
                ImGui::PushID(i);
                ImGui::TableNextRow(ImGuiTableRowFlags_None, rowH);
                if (i == hoverRow) highlight_row();
                ImGui::TableNextColumn();
                ImGui::TableSetBgColor(ImGuiTableBgTarget_CellBg, grey);
                const bool blank = i + 1 >= stored;  // below the data
                // Keep row numbers out of the Tab order so Tab goes X -> Y -> next X.
                ImGui::PushItemFlag(ImGuiItemFlags_NoTabStop, true);
                ImGui::PushStyleVar(ImGuiStyleVar_SelectableTextAlign, ImVec2(0.5f, 0.5f));
                ImGui::PushStyleColor(ImGuiCol_Text, palette().textDim);
                ImGui::Selectable(std::to_string(i + 1).c_str(), false, 0, ImVec2(0.0f, rowH));
                outline();
                ImGui::PopStyleColor();
                ImGui::PopStyleVar();
                ImGui::PopItemFlag();
                if (i == hoverRow && !ImGui::IsItemVisible()) ImGui::SetScrollHereY(0.5f);
                if (!blank) {
                    // The menu has the theme's own spacing, not the grid's.
                    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(fs * 0.6f, fs * 0.4f));
                    if (ImGui::BeginPopupContextItem("##rowmenu")) {
                        if (ImGui::MenuItem("Insert row above")) insertAt = i;
                        if (ImGui::MenuItem("Delete row")) deleteAt = i;
                        ImGui::EndPopup();
                    }
                    ImGui::PopStyleVar();
                    ImGui::SetItemTooltip("Right-click to insert or delete a row");
                }

                for (int c = 0; c < 2; ++c) {
                    ImGui::TableNextColumn();
                    // Rows below the data come into being when typed in: the
                    // field edits `none`, which is then copied into the new row.
                    std::string none;
                    const bool exists = i < static_cast<int>(rows_.size());
                    std::string& cell = !exists ? none : c == 0 ? rows_[static_cast<size_t>(i)].x
                                                                : rows_[static_cast<size_t>(i)].y;
                    double tmp = 0.0;
                    const bool bad = parse_cell(cell, tmp) == CellState::Invalid;
                    if (bad) ImGui::TableSetBgColor(ImGuiTableBgTarget_CellBg, ImGui::GetColorU32(palette().badFill));
                    ImGui::SetNextItemWidth(-FLT_MIN);
                    if (i == focusRow && c == focusCol) ImGui::SetKeyboardFocusHere();
                    // An empty table says what to type where.
                    const std::string hint =
                        stored == 1 && i == 0 ? "type " + std::string(c == 0 ? def.xName : def.yName) : std::string();
                    if (ImGui::InputTextWithHint(c == 0 ? "##x" : "##y", hint.c_str(), &cell,
                                                 ImGuiInputTextFlags_CharsScientific)) {
                        if (!exists) {
                            rows_.resize(static_cast<size_t>(i) + 1);
                            (c == 0 ? rows_.back().x : rows_.back().y) = none;
                        }
                        mark_table_changed();
                        if (dataSource_ != "Entered by hand" && dataSource_.find("(edited)") == std::string::npos)
                            dataSource_ += " (edited)";
                    }
                    outline();
                    step_cell(i, c);
                    if (bad) ImGui::SetItemTooltip("Correct this value or clear the cell before fitting or saving");
                }
                ImGui::PopID();
            }
        }
        ImGui::EndTable();
    }
    ImGui::PopStyleColor(4);
    ImGui::PopStyleVar(5);
    if (insertAt >= 0) {
        rows_.insert(rows_.begin() + insertAt, DataRow{});
        mark_table_changed();
    }
    if (deleteAt >= 0) {
        rows_.erase(rows_.begin() + deleteAt);
        mark_table_changed();
    }
}

}  // namespace app
