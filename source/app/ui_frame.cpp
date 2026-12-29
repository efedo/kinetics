// The window frame: the menus and shortcuts, the strip with the six steps
// of the work, the banner shown with a run from an imported file, the two
// panels and the splitter between them, and the status bar.

#include <imgui.h>

#include <algorithm>
#include <cmath>

#include "app/app.hpp"
#include "app/help_text.hpp"
#include "app/theme.hpp"
#include "app/ui_common.hpp"

namespace app {
namespace {

// A step's state: Pending is dim, Ready an accent ring, Done/Warn/Bad a filled circle.
enum class StepState { Pending, Ready, Done, Warn, Bad };

ImVec4 step_colour(StepState s) {
    switch (s) {
    case StepState::Pending: return palette().textDim;
    case StepState::Ready:
    case StepState::Done: return palette().accent;
    case StepState::Warn: return palette().warning;
    case StepState::Bad: return palette().bad;
    }
    return palette().text;
}

// One step of the strip: a numbered circle (a tick once done, "!" when it
// needs a look) and its label. Returns true when clicked.
bool step_item(int number, const std::string& label, StepState state, const std::string& tooltip) {
    ImGui::PushID(number);
    const float fs = ImGui::GetFontSize();
    const ImGuiStyle& st = ImGui::GetStyle();
    const float r = fs * 0.5f;
    const ImVec2 ts = ImGui::CalcTextSize(label.c_str());
    const ImVec2 size(st.FramePadding.x * 2.0f + r * 2.0f + fs * 0.4f + ts.x, ImGui::GetFrameHeight());
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const bool clicked = ImGui::InvisibleButton("##step", size);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    if (ImGui::IsItemHovered())
        dl->AddRectFilled(p, ImVec2(p.x + size.x, p.y + size.y), ImGui::GetColorU32(ImGuiCol_ButtonHovered),
                          st.FrameRounding);
    const ImU32 col = ImGui::GetColorU32(step_colour(state));
    const ImU32 bg = ImGui::GetColorU32(ImGuiCol_WindowBg);
    const ImVec2 c(p.x + st.FramePadding.x + r, p.y + size.y * 0.5f);
    const bool filled = state == StepState::Done || state == StepState::Warn || state == StepState::Bad;
    if (filled) dl->AddCircleFilled(c, r, col);
    else dl->AddCircle(c, r, col, 0, 1.5f);
    if (state == StepState::Done) {
        // A tick.
        const float w = std::max(1.5f, fs * 0.11f);
        dl->AddLine(ImVec2(c.x - r * 0.45f, c.y + r * 0.02f), ImVec2(c.x - r * 0.1f, c.y + r * 0.38f), bg, w);
        dl->AddLine(ImVec2(c.x - r * 0.1f, c.y + r * 0.38f), ImVec2(c.x + r * 0.48f, c.y - r * 0.35f), bg, w);
    } else {
        char num[4];
        std::snprintf(num, sizeof num, "%s", filled ? "!" : std::to_string(number).c_str());
        push_text(TextStyle::Small);
        const ImVec2 ns = ImGui::CalcTextSize(num);
        dl->AddText(ImVec2(c.x - ns.x * 0.5f, c.y - ns.y * 0.5f), filled ? bg : col, num);
        ImGui::PopFont();
    }
    dl->AddText(ImVec2(c.x + r + fs * 0.4f, p.y + (size.y - ts.y) * 0.5f),
                ImGui::GetColorU32(state == StepState::Pending ? palette().textDim : palette().text), label.c_str());
    item_tooltip(tooltip);
    ImGui::PopID();
    return clicked;
}

// "›" between two steps.
void step_chevron() {
    ImGui::SameLine(0.0f, 0.0f);
    const float fs = ImGui::GetFontSize();
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float h = ImGui::GetFrameHeight();
    ImGui::Dummy(ImVec2(fs * 1.2f, h));
    const ImVec2 c(p.x + fs * 0.6f, p.y + h * 0.5f);
    const ImU32 col = ImGui::GetColorU32(palette().textDim);
    const float d = fs * 0.2f;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddLine(ImVec2(c.x - d * 0.5f, c.y - d), ImVec2(c.x + d * 0.5f, c.y), col, 1.5f);
    dl->AddLine(ImVec2(c.x + d * 0.5f, c.y), ImVec2(c.x - d * 0.5f, c.y + d), col, 1.5f);
    ImGui::SameLine(0.0f, 0.0f);
}

// The Results step's label and state, from the worst line of the fit's verdict.
StepState verdict_state(const kin::Analysis& a, std::string& label) {
    switch (worst_level(fit_verdict(a))) {
    case VerdictLevel::Good: label = "Results: good fit"; return StepState::Done;
    case VerdictLevel::Caution: label = "Results: check the verdict"; return StepState::Warn;
    case VerdictLevel::Bad: label = "Results: poor fit"; return StepState::Bad;
    }
    return StepState::Done;
}

}  // namespace

// ===========================================================================
// Frame
// ===========================================================================

bool App::frame() {
    // File dialog results (queued by SDL's callbacks on another thread) and
    // shortcuts are handled before any window, so the frame shows their effect.
    handle_file_results();
    handle_shortcuts();
    // The point the graph found under the mouse last frame, for the table
    // (drawn before the graph, so it lags a frame).
    hoveredPoint_ = std::exchange(hoverNext_, -1);

    const ImGuiViewport* vp = ImGui::GetMainViewport();
    const float fs = ImGui::GetFontSize();
    if (std::exchange(firstFrame_, false) && vp->WorkSize.y < fs * 41.0f)
        fitOpen_ = false;  // a short window keeps the fit settings folded

    // The main window fills the viewport above the status bar, a window of its own.
    const float statusH = ImGui::GetFrameHeight() + ImGui::GetStyle().FramePadding.y * 2.0f;
    ImGui::SetNextWindowPos(vp->WorkPos);
    ImGui::SetNextWindowSize(ImVec2(vp->WorkSize.x, std::max(vp->WorkSize.y - statusH, fs * 10.0f)));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    const ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                                   ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_MenuBar |
                                   ImGuiWindowFlags_NoBringToFrontOnFocus;
    ImGui::Begin("Kinetics##main", nullptr, flags);
    ImGui::PopStyleVar(2);

    draw_menu_bar();
    if (ImGui::GetContentRegionAvail().x >= fs * 65.0f) draw_step_strip();
    draw_panels(ImGui::GetContentRegionAvail());
    ImGui::End();

    draw_status_bar(statusH);
    // Outside every window: the dialogs' OpenPopup and BeginPopupModal calls
    // must share this (root) ID stack.
    draw_dialogs();
    draw_help_window();
    return !quit_;
}

void App::draw_panels(const ImVec2& room) {
    const ImVec2 size(std::floor(room.x), std::floor(room.y));  // borders on whole pixels are sharp
    const float fs = ImGui::GetFontSize();
    // The left panel keeps a width in font heights, so it suits the text size;
    // the right panel, with the graph, takes the rest.
    // In a narrow window it gives way, keeping at least half for the results.
    const float minW = std::min(fs * 22.0f, size.x * 0.4f);
    const float maxW = std::max(minW, std::min(fs * 34.0f, size.x * 0.5f));
    const float leftW = std::clamp(leftWidthEm_ * fs, minW, maxW);
    const float splitW = std::round(fs * 0.9f);
    // A style with cards draws each panel as a rounded card on the tinted
    // window; the gap between them is the splitter.
    // In the Default style the controls sit on the window itself, and the
    // tabs draw their page (tab_page).
    const bool cards = style_cards() && !style_native();
    const ImGuiChildFlags panel = cards ? ImGuiChildFlags_AlwaysUseWindowPadding : ImGuiChildFlags_None;
    if (cards) ImGui::PushStyleColor(ImGuiCol_ChildBg, card_colour());

    if (size.x < fs * 52.0f) {
        if (ImGui::BeginChild("##single", ImVec2(0, size.y), panel)) draw_right_panel(true);
        ImGui::EndChild();
        if (cards) ImGui::PopStyleColor();
        return;
    }

    if (ImGui::BeginChild("##left", ImVec2(leftW, size.y), panel)) draw_left_panel();
    ImGui::EndChild();

    // The splitter. Dragging stores the width back in font heights, clamped as
    // the layout is (a narrow window may still show it narrower).
    ImGui::SameLine(0.0f, 0.0f);
    const ImVec2 p = ImGui::GetCursorScreenPos();
    ImGui::InvisibleButton("##split", ImVec2(splitW, size.y));
    const bool hot = ImGui::IsItemHovered() || ImGui::IsItemActive();
    if (hot) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
    if (ImGui::IsItemActive() && ImGui::GetIO().MouseDelta.x != 0.0f)
        leftWidthEm_ = std::clamp((leftW + ImGui::GetIO().MouseDelta.x) / fs, 22.0f, 34.0f);
    if (ImGui::IsItemDeactivated()) save_settings();
    if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
        leftWidthEm_ = 26.0f;
        save_settings();
    }
    ImGui::SetItemTooltip("Drag to widen or narrow the panels; double-click for the usual width");
    if ((!cards && !style_native()) || hot)
        ImGui::GetWindowDrawList()->AddLine(
            ImVec2(p.x + splitW * 0.5f, p.y), ImVec2(p.x + splitW * 0.5f, p.y + size.y),
            ImGui::GetColorU32(ImGui::IsItemActive() ? ImGuiCol_SeparatorActive : hot ? ImGuiCol_SeparatorHovered
                                                                                      : ImGuiCol_Separator),
            hot ? 2.0f : 1.0f);

    ImGui::SameLine(0.0f, 0.0f);
    if (ImGui::BeginChild("##right", ImVec2(0, size.y), panel)) draw_right_panel();
    ImGui::EndChild();
    if (cards) ImGui::PopStyleColor();
}

// ===========================================================================
// Step strip, status bar
// ===========================================================================

// Every step's label and state are worked out afresh each frame from the
// session, for the run shown.
void App::draw_step_strip() {
    int invalid = 0;
    const size_t n = kin::clean_data(table_points(&invalid)).size();

    // 1. Run: which of the analysis's runs is shown.
    const int runCount = static_cast<int>(runs_.size());
    const std::string own = run_own_name(current_);
    std::string label = "Run " + std::to_string(current_ + 1) + (runCount > 1 ? " of " + std::to_string(runCount) : "") +
                        (own.empty() ? "" : ": " + own);
    if (step_item(1, fit_text(label, ImGui::GetFontSize() * 14.0f), StepState::Done,
                  "Go to the runs: the run shown is chosen at the top of the Data section, and the Runs tab lists "
                  "them all (Alt+W)")) {
        gotoSection_ = Section::Data;
        requestedTab_ = Tab::Runs;
    }

    // 2. Data
    step_chevron();
    StepState state;
    std::string tip = "Go to the data table";
    if (n == 0) {
        label = "Data: none yet";
        state = StepState::Ready;
    } else {
        label = "Data: " + std::to_string(n) + " point" + (n == 1 ? "" : "s");
        state = StepState::Done;
        if (invalid > 0) {
            label += ", " + std::to_string(invalid) + " not a number";
            state = StepState::Warn;
            tip = std::to_string(invalid) + " cell" + (invalid == 1 ? " is" : "s are") +
                  " invalid. Correct or clear them before fitting or saving. " + tip;
        }
    }
    // A click on a step only goes to its place in the window; it never fits
    // or writes anything.
    if (step_item(2, label, state, tip)) {
        gotoSection_ = Section::Data;
        focusTable_ = true;
    }

    // 3. Equation
    step_chevron();
    const bool started = n > 0 || analysis_;
    if (step_item(3, std::string("Equation: ") + equation_name(model_), started ? StepState::Done : StepState::Pending,
                  "Go to the equation (Alt+T)")) {
        gotoSection_ = Section::Equation;
        focusModel_ = true;
    }

    // 4. Fit
    step_chevron();
    const kin::Analysis* shown = analysis_ ? &*analysis_ : nullptr;
    const bool outOfDate = analysis_ && stale_;
    const std::string& failure = runs_[static_cast<size_t>(current_)].error;
    if (outOfDate) {
        label = "Fit: out of date";
        state = StepState::Warn;
    } else if (!shown && !failure.empty()) {
        label = "Fit: failed";
        state = StepState::Bad;
    } else if (shown && !shown->linear && shown->fit.status != kin::FitStatus::Converged) {
        label = "Fit: did not converge";
        state = StepState::Bad;
    } else if (shown) {
        label = "Fit: done";
        state = StepState::Done;
    } else if (n > 0) {
        label = "Fit: press F5";
        state = StepState::Ready;
    } else {
        label = "Fit";
        state = StepState::Pending;
    }
    if (step_item(4, label, state, "Go to the fit settings and the Fit button. Fit, or F5, fits."))
        gotoSection_ = Section::Fit;

    // 5. Results
    step_chevron();
    tip = "Go to the results (Alt+L)";
    if (!shown) {
        label = "Results";
        state = StepState::Pending;
        tip = "The results appear on the right after a fit.";
    } else if (outOfDate) {
        label = "Results";
        state = StepState::Pending;
        tip = "These results are out of date: the equation or settings have changed since the fit. Press Fit (F5) "
              "to update them.";
    } else {
        state = verdict_state(*shown, label);
    }
    if (step_item(5, label, state, tip) && shown) requestedTab_ = Tab::Results;

    // 6. Report
    step_chevron();
    const bool haveFit = any_results();
    if (step_item(6, reportWritten_ ? "Report: written" : "Report",
                  reportWritten_ ? StepState::Done : haveFit ? StepState::Ready : StepState::Pending,
                  haveFit ? "Go to the Report tab, to write or copy a report of the results (Alt+P writes it)"
                          : "Report options (Alt+O). Reports can be written once there are results.")) {
        if (haveFit) requestedTab_ = Tab::Report;
        else show_report_options();
    }
    ImGui::Separator();
}

void App::draw_status_bar(float height) {
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    const ImGuiStyle& st = ImGui::GetStyle();
    ImGui::SetNextWindowPos(ImVec2(vp->WorkPos.x, vp->WorkPos.y + vp->WorkSize.y - height));
    ImGui::SetNextWindowSize(ImVec2(vp->WorkSize.x, height));
    ImVec4 bg = bar_colour();
    if (notice_) {
        // A message tints the bar: red for an error, the accent otherwise.
        const ImVec4 c = notice_->isError ? palette().bad : palette().accent;
        const float t = notice_->isError ? 0.3f : 0.22f;
        bg = ImVec4(bg.x + (c.x - bg.x) * t, bg.y + (c.y - bg.y) * t, bg.z + (c.z - bg.z) * t, 1.0f);
    }
    ImGui::PushStyleColor(ImGuiCol_WindowBg, bg);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding,
                        ImVec2(st.WindowPadding.x, std::max(0.0f, (height - ImGui::GetFrameHeight()) * 0.5f)));
    const ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                                   ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBringToFrontOnFocus |
                                   ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav;
    if (ImGui::Begin("##statusbar", nullptr, flags)) {
        if (style_native()) {
            const ImVec2 p = ImGui::GetWindowPos();
            ImGui::GetWindowDrawList()->AddLine(p, ImVec2(p.x + vp->WorkSize.x, p.y),
                                                ImGui::GetColorU32(ImGuiCol_Separator));
        }
        if (has_unsaved_changes()) {
            ImGui::AlignTextToFramePadding();
            ImGui::TextColored(palette().warning, "Unsaved");
            ImGui::SetItemTooltip("Save the analysis with Ctrl+S to keep your changes.");
            ImGui::SameLine();
        }
        const float avail = ImGui::GetContentRegionAvail().x;
        if (notice_) {
            bool close = false, undo = false;
            const bool canUndo = static_cast<bool>(notice_->undo);
            const float closeW = ImGui::GetFrameHeight();
            const float undoW = canUndo ? button_width("Undo") + st.ItemSpacing.x : 0.0f;
            const float textW = std::max(0.0f, avail - closeW - undoW - st.ItemSpacing.x);
            const std::string shown = fit_text(notice_->text, textW);
            ImGui::AlignTextToFramePadding();
            if (notice_->isError) ImGui::TextColored(palette().bad, "%s", shown.c_str());
            else ImGui::TextUnformatted(shown.c_str());
            if (shown != notice_->text || !notice_->detail.empty())
                item_tooltip(shown != notice_->text && !notice_->detail.empty()
                                 ? notice_->text + "\n\n" + notice_->detail
                                 : shown != notice_->text ? notice_->text : notice_->detail);
            same_line_right(closeW + undoW);
            if (canUndo) {
                undo = push_button("Undo");
                item_tooltip(notice_->undoTooltip);
                ImGui::SameLine();
            }
            // A drawn cross: the font's multiplication sign is too small to hit.
            close = ImGui::InvisibleButton("##closenotice", ImVec2(closeW, closeW));
            {
                const ImVec2 a0 = ImGui::GetItemRectMin(), a1 = ImGui::GetItemRectMax();
                ImDrawList* dl = ImGui::GetWindowDrawList();
                if (ImGui::IsItemHovered())
                    dl->AddRectFilled(a0, a1, ImGui::GetColorU32(ImGuiCol_ButtonHovered), st.FrameRounding);
                const float r = closeW * 0.22f;
                const ImVec2 c((a0.x + a1.x) * 0.5f, (a0.y + a1.y) * 0.5f);
                const ImU32 ink = ImGui::GetColorU32(ImGuiCol_Text);
                dl->AddLine(ImVec2(c.x - r, c.y - r), ImVec2(c.x + r, c.y + r), ink, 1.5f);
                dl->AddLine(ImVec2(c.x - r, c.y + r), ImVec2(c.x + r, c.y - r), ink, 1.5f);
            }
            ImGui::SetItemTooltip("Close this message");
            // The message goes before the undo runs, which may post one of its own.
            if (undo) {
                auto putBack = std::move(notice_->undo);
                notice_.reset();
                putBack();
            } else if (close) {
                notice_.reset();
            }
        } else {
            // Where the data came from.
            std::string where = runs_.size() > 1 ? run_label(current_) + " of " + std::to_string(runs_.size()) + " \xC2\xB7 " : "";
            const size_t n = kin::clean_data(table_points()).size();
            where += n == 0 ? std::string("No data yet")
                            : dataSource_ + ", " + std::to_string(n) + " point" + (n == 1 ? "" : "s");
            if (!analysisPath_.empty()) where = path_to_utf8(analysisPath_.filename()) + " \xC2\xB7 " + where;
            const std::string whereShown = fit_text(where, avail);
            ImGui::AlignTextToFramePadding();
            ImGui::TextDisabled("%s", whereShown.c_str());
            if (whereShown != where) item_tooltip(where);
        }
    }
    ImGui::End();
    ImGui::PopStyleVar(3);
    ImGui::PopStyleColor();
}

void App::help_link(HelpId id) {
    // A small circled "?" at the right of the line: quiet until the mouse is
    // over it, then the accent, as a link is.
    // Centred on the item it follows (a heading, a text line, a row of
    // frames), and no taller, so the line keeps its height.
    const float d = help_icon_size();
    const float top = ImGui::GetItemRectMin().y;
    const float h = std::max(ImGui::GetItemRectSize().y, ImGui::GetFontSize());
    same_line_right(d);
    ImGui::PushID(static_cast<int>(id));
    ImGui::SetCursorScreenPos(ImVec2(ImGui::GetCursorScreenPos().x, top));
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const bool clicked = ImGui::InvisibleButton("##help", ImVec2(d, h));
    const bool hovered = ImGui::IsItemHovered();
    if (hovered) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    const ImVec4 dim = palette().textDim;
    const ImU32 ink = ImGui::GetColorU32(hovered ? palette().accent : dim);
    const ImU32 line = hovered ? ink : ImGui::GetColorU32(ImVec4(dim.x, dim.y, dim.z, 0.45f));
    const ImVec2 c(std::round(p.x + d * 0.5f), std::round(p.y + h * 0.5f));
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddCircle(c, d * 0.5f - 1.0f, line, 0, std::max(1.0f, std::round(d * 0.08f)));
    push_text(TextStyle::Small);
    const ImVec2 ts = ImGui::CalcTextSize("?");
    dl->AddText(ImVec2(std::round(c.x - ts.x * 0.5f), std::round(c.y - ts.y * 0.5f)), ink, "?");
    ImGui::PopFont();
    if (clicked) open_help(id);
    item_tooltip(std::string("Help: ") + help_topics()[static_cast<size_t>(id)].title);
    ImGui::PopID();
}

// ===========================================================================
// Menus and shortcuts
// ===========================================================================

void App::draw_example_menu() {
    if (!begin_submenu("Open example")) return;
    // A submenu for each group, in the table's order, where the examples of
    // a group are together.
    std::string_view group;
    bool open = false;
    for (const auto& e : kin::examples()) {
        if (e.group != group) {
            if (open) ImGui::EndMenu();
            group = e.group;
            open = begin_submenu(std::string(group).c_str());
        }
        if (!open) continue;
        if (ImGui::MenuItem(std::string(e.title).c_str())) open_example(e);
        item_tooltip(std::string(e.about));
    }
    if (open) ImGui::EndMenu();
    ImGui::EndMenu();
}

void App::draw_menu_bar() {
    if (!ImGui::BeginMenuBar()) return;
    // Leave room for the browser's Table view button beside the menu.
    const bool nested = ImGui::GetWindowWidth() < ImGui::GetFontSize() * 17.0f + (kIsWeb ? 90.0f : 0.0f);
    if (nested && !ImGui::BeginMenu("Menu")) {
        ImGui::EndMenuBar();
        return;
    }
    const bool haveFit = analysis_.has_value();  // the run shown has results
    const bool haveReport = any_results();       // some run has
    // The shortcuts shown here are handled in handle_shortcuts (Ctrl+F12 in main.cpp).

    // File: the analysis as a whole (its runs, equation and options), and
    // the report, which is today's print-out. The run shown's own data is
    // under Edit, beside the table's other commands.
    if (ImGui::BeginMenu("File")) {
        if (ImGui::MenuItem("New analysis", "Ctrl+N")) new_analysis();
        if (ImGui::MenuItem("Open analysis...", "Ctrl+O")) show_open_dialog(FilePurpose::OpenAnalysis, default_dir());
        ImGui::SetItemTooltip("An analysis saved by Kinetics (.kinetics)");
        if (ImGui::MenuItem("Save analysis", "Ctrl+S")) save_analysis_or_ask();
        if (ImGui::MenuItem("Save analysis as...")) ask_analysis_file();
        ImGui::Separator();
        // Data from and to other programs (MPA plate-reader files are read by
        // the classic interface).
        if (ImGui::MenuItem("Import data...")) show_open_dialog(FilePurpose::ImportData, default_dir());
        item_tooltip(kImportDataTip);
        if (ImGui::MenuItem("Export runs to CSV...")) {
            const std::string stem = runsFile_.empty() ? std::string("runs") : path_to_utf8(runsFile_.stem());
            show_save_dialog(FilePurpose::ExportRuns, default_dir() + stem + ".csv");
        }
        ImGui::SetItemTooltip("Every run's data in one CSV file, a run in each column, for a spreadsheet");
        const bool exportable = analysis_ && !stale_ && analysis_->fit.status == kin::FitStatus::Converged;
        if (ImGui::MenuItem("Export results to CSV...", nullptr, false, exportable))
            show_save_dialog(FilePurpose::ExportResults, default_dir() + "fit-results.csv");
        ImGui::SetItemTooltip("Full precision estimates, intervals, bounds and observations for the current fit");
        ImGui::Separator();
        draw_example_menu();
        ImGui::Separator();
        // The report's options and Copy are on the Report tab (Alt+O).
        const auto problem = report_problem();
        if (ImGui::MenuItem("Write report", "Alt+P", false, haveReport && problem.empty())) write_report();
        if (!problem.empty()) why_disabled(false, problem.c_str());
        else ImGui::SetItemTooltip("%s%s", haveReport ? "" : "After a fit (F5). ",
                                   "Add every fitted run to the report file. Options are on the Report tab (Alt+O).");
        if (!kIsWeb) {  // a browser tab is closed by the browser
            ImGui::Separator();
            if (ImGui::MenuItem("Quit", "Alt+Q")) request_quit();
        }
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu("Edit")) {
        // (Alt+T goes to the Equation section's list; a tooltip here would
        // sit over the items below.)
        if (begin_submenu("Equation")) {
            draw_equation_menu();
            ImGui::EndMenu();
        }
        if (ImGui::MenuItem("Enter/edit data", "Alt+D")) focusTable_ = true;
        if (ImGui::MenuItem("Add a run")) add_run();
        ImGui::Separator();
        // The run shown's data (Undo in the status bar). Reading a file is
        // File > Import data.
        if (ImGui::MenuItem("Paste data from clipboard")) paste_table_from_clipboard();
        ImGui::SetItemTooltip("Paste two columns into this run, or paste more columns to import several runs");
        if (ImGui::MenuItem("Save data to a file..."))
            show_save_dialog(FilePurpose::SaveTable,
                             tablePath_.empty() ? default_dir() + "data.csv" : path_to_utf8(tablePath_));
        ImGui::SetItemTooltip("This run's data as a two-column CSV file");
        if (ImGui::MenuItem("Sort data")) sort_table();
        if (ImGui::MenuItem("Clear data")) clear_table();
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu("Calculate")) {
        const auto m = analysis_ ? analysis_->model() : model_;
        const std::string xName = x_heading(m), yName = y_heading(m);
        if (ImGui::MenuItem("Fit this run", "F5 / Alt+R")) request_fit();
        if (ImGui::MenuItem("Fit all runs", "Alt+A")) {
            requestedTab_ = Tab::Runs;
            fit_all_runs();
        }
        if (ImGui::MenuItem("Show the runs", "Alt+W")) requestedTab_ = Tab::Runs;
        ImGui::Separator();
        // To find X, type a Y: each puts the cursor in the Calculate box's
        // field for the value given.
        const bool calcBox = haveFit && !kin::uses_level(analysis_->model());  // runs fitted together have none
        const char* noCalc = !haveFit ? "After this run is fitted (F5)"
                                      : "Not for runs fitted together: each level has a curve of its own";
        if (ImGui::MenuItem(("Find " + xName + " for a given " + yName + "...").c_str(), "Alt+X", false, calcBox)) {
            requestedTab_ = Tab::Results;
            focusCalcY_ = true;
        }
        why_disabled(calcBox, noCalc);
        if (ImGui::MenuItem(("Find " + yName + " for a given " + xName + "...").c_str(), "Alt+Y", false, calcBox)) {
            requestedTab_ = Tab::Results;
            focusCalcX_ = true;
        }
        why_disabled(calcBox, noCalc);
        ImGui::Separator();
        group_label("Initial estimates");
        if (ImGui::MenuItem("Automatic", nullptr, guess_ == kin::GuessMode::Automatic)) {
            guess_ = kin::GuessMode::Automatic;
            mark_stale();
        }
        if (ImGui::MenuItem("Manual (values in the parameter table)", nullptr, guess_ == kin::GuessMode::Manual)) {
            guess_ = kin::GuessMode::Manual;
            mark_stale();
            gotoSection_ = Section::Fit;  // the estimates are entered there
        }
        group_label("Fitting method");
        if (ImGui::MenuItem("Marquardt-Levenberg", nullptr, method_ == kin::Method::Marquardt)) {
            method_ = kin::Method::Marquardt;
            mark_stale();
        }
        if (ImGui::MenuItem("Gauss-Newton", nullptr, method_ == kin::Method::GaussNewton)) {
            method_ = kin::Method::GaussNewton;
            mark_stale();
        }
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu("View")) {
        // The Results and Report tabs appear once there are results; Getting
        // started comes back from here once closed.
        if (ImGui::MenuItem("Getting started")) select_tab(Tab::GettingStarted);
        if (ImGui::MenuItem("Runs", "Alt+W")) requestedTab_ = Tab::Runs;
        // Greyed out until there is something to show, with a tooltip saying so.
        if (ImGui::MenuItem("Results", "Alt+L", false, haveReport)) requestedTab_ = Tab::Results;
        why_disabled(haveReport, "After a fit (F5)");
        if (ImGui::MenuItem("Graph", "Alt+G", false, haveFit)) show_window("graph");
        why_disabled(haveFit, "After this run is fitted (F5)");
        if (ImGui::MenuItem("Residuals", "Alt+I", false, haveFit)) show_window("residuals");
        why_disabled(haveFit, "After this run is fitted (F5)");
        if (ImGui::MenuItem("Report", nullptr, false, haveReport)) requestedTab_ = Tab::Report;
        why_disabled(haveReport, "After a fit (F5)");
        ImGui::Separator();
        if (ImGui::MenuItem("Classic interface (v3.51)", "Ctrl+F12")) classicRequested_ = true;
        if (begin_submenu("Text size")) {
            if (ImGui::MenuItem("Larger", "Ctrl+=", false, textScale_ < kTextScales.back())) step_text_scale(+1);
            why_disabled(textScale_ < kTextScales.back(), "The text is at its largest");
            if (ImGui::MenuItem("Smaller", "Ctrl+-", false, textScale_ > kTextScales.front())) step_text_scale(-1);
            why_disabled(textScale_ > kTextScales.front(), "The text is at its smallest");
            ImGui::Separator();
            for (int pct : kTextScales) {
                const std::string label = std::to_string(pct) + "%";
                if (ImGui::MenuItem(label.c_str(), pct == 100 ? "Ctrl+0" : nullptr, textScale_ == pct) && pct != textScale_) {
                    set_text_scale(pct);
                    save_settings();
                }
            }
            ImGui::EndMenu();
        }
        if (begin_submenu("Style")) {
            const StyleChoice now = style_choice();
            for (const StyleChoice s : kStyles)
                if (ImGui::MenuItem(style_label(s), nullptr, now == s) && s != now) {
                    set_style(s);
                    save_settings();
                }
            ImGui::EndMenu();
        }
        if (begin_submenu("Theme")) {
            const ThemeChoice now = theme_choice();
            for (const auto& [choice, label] : {std::pair{ThemeChoice::Dark, "Dark"},
                                                std::pair{ThemeChoice::Light, "Light"},
                                                std::pair{ThemeChoice::System, "Same as the system"}})
                if (ImGui::MenuItem(label, nullptr, now == choice) && choice != now) {
                    set_theme(choice);
                    save_settings();
                }
            ImGui::EndMenu();
        }
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu("Help")) {
        // The topics in groups, as in the help window's list.
        const auto topics = help_topics();
        for (const auto& entry : help_contents()) {
            if (entry.group) menu_section(entry.group);
            const auto i = static_cast<size_t>(entry.id);
            if (ImGui::MenuItem(topics[i].title, entry.id == HelpId::GettingStarted ? "Alt+H / F1" : nullptr))
                open_help(entry.id);
        }
        ImGui::Separator();
        if (ImGui::MenuItem("About Kinetics")) openAbout_ = true;
        ImGui::EndMenu();
    }
    if (nested) ImGui::EndMenu();
    ImGui::EndMenuBar();
}

// Global routes: they act whatever window has focus, and also under a modal
// popup. While a text field is active ImGui drops Alt+letter chords (they may
// type a character), so Alt shortcuts wait; Ctrl chords and F-keys still fire.
void App::handle_shortcuts() {
    using namespace ImGui;
    // Not behind a dialog ("Replace the data?" and the like) or an open menu
    // or list: RouteGlobal itself does not stop at a modal.
    if (IsPopupOpen("", ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel)) return;
    constexpr ImGuiInputFlags g = ImGuiInputFlags_RouteGlobal;
    // Alt+X and Alt+Y go to the Calculate box, which only a curve of one
    // variable has; set otherwise, the request would wait for a later fit.
    const bool calcBox = analysis_ && !kin::uses_level(analysis_->model());
    if (Shortcut(ImGuiMod_Alt | ImGuiKey_Q, g) && !kIsWeb) request_quit();
    if (Shortcut(ImGuiMod_Alt | ImGuiKey_O, g)) show_report_options();
    if (Shortcut(ImGuiMod_Alt | ImGuiKey_P, g)) write_report();
    if (Shortcut(ImGuiMod_Alt | ImGuiKey_T, g)) focusModel_ = true;
    if (Shortcut(ImGuiMod_Alt | ImGuiKey_D, g)) focusTable_ = true;
    if (Shortcut(ImGuiMod_Alt | ImGuiKey_R, g) || Shortcut(ImGuiKey_F5, g)) request_fit();
    if (Shortcut(ImGuiMod_Alt | ImGuiKey_A, g)) {
        requestedTab_ = Tab::Runs;
        fit_all_runs();
    }
    if (Shortcut(ImGuiMod_Alt | ImGuiKey_W, g)) requestedTab_ = Tab::Runs;
    if (Shortcut(ImGuiMod_Alt | ImGuiKey_X, g) && calcBox) {
        requestedTab_ = Tab::Results;
        focusCalcY_ = true;
    }
    if (Shortcut(ImGuiMod_Alt | ImGuiKey_Y, g) && calcBox) {
        requestedTab_ = Tab::Results;
        focusCalcX_ = true;
    }
    if (Shortcut(ImGuiMod_Alt | ImGuiKey_L, g) && any_results()) requestedTab_ = Tab::Results;
    if (Shortcut(ImGuiMod_Alt | ImGuiKey_G, g) && analysis_) show_window("graph");
    if (Shortcut(ImGuiMod_Alt | ImGuiKey_I, g) && analysis_) show_window("residuals");
    if (Shortcut(ImGuiMod_Alt | ImGuiKey_H, g) || Shortcut(ImGuiKey_F1, g)) open_help(HelpId::GettingStarted);
    if (Shortcut(ImGuiMod_Ctrl | ImGuiKey_N, g)) new_analysis();
    if (Shortcut(ImGuiMod_Ctrl | ImGuiKey_O, g)) show_open_dialog(FilePurpose::OpenAnalysis, default_dir());
    if (Shortcut(ImGuiMod_Ctrl | ImGuiKey_S, g)) save_analysis_or_ask();
    // Text size: Ctrl+= (or Ctrl++), Ctrl+-, Ctrl+0, also on the keypad.
    if (Shortcut(ImGuiMod_Ctrl | ImGuiKey_Equal, g) || Shortcut(ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_Equal, g) ||
        Shortcut(ImGuiMod_Ctrl | ImGuiKey_KeypadAdd, g))
        step_text_scale(+1);
    if (Shortcut(ImGuiMod_Ctrl | ImGuiKey_Minus, g) || Shortcut(ImGuiMod_Ctrl | ImGuiKey_KeypadSubtract, g))
        step_text_scale(-1);
    if ((Shortcut(ImGuiMod_Ctrl | ImGuiKey_0, g) || Shortcut(ImGuiMod_Ctrl | ImGuiKey_Keypad0, g)) && textScale_ != 100) {
        set_text_scale(100);
        save_settings();
    }
}

}  // namespace app
