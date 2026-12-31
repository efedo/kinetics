// Modal dialogs and the help window: Getting started, the "too few points"
// question, replacing the runs, report options (v3.51 "printer Options"),
// help topics and About.
// Errors go to the status bar instead (ui_frame.cpp).

#include <SDL3/SDL_version.h>
#include <imgui.h>
#include <imgui_internal.h>  // ClosePopupToLevel
#include <imgui_stdlib.h>
#include <implot.h>

#include <algorithm>
#include <cfloat>
#include <functional>
#include <string>
#include <string_view>
#include <utility>

#include "app/app.hpp"
#include "app/help_text.hpp"
#include "app/theme.hpp"
#include "app/ui_common.hpp"

namespace app {

namespace {

void center_next_window() {
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(vp->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
}

// The type and padding of the title bar of the window begun next: the title
// lines up with the contents. Pop both after Begin.
void push_title_bar() {
    const auto& st = ImGui::GetStyle();
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(st.WindowPadding.x, st.FramePadding.y * 1.5f));
    push_text(TextStyle::Strong);
}

void pop_title_bar() {
    ImGui::PopFont();
    ImGui::PopStyleVar();
}

// A dialog sized to its contents. In the Default style it has the window's
// grey, on which its fields stand out, where menus and lists are white.
bool begin_dialog(const char* id) {
    if (style_native())
        for (int c : {ImGuiCol_PopupBg, ImGuiCol_TitleBg, ImGuiCol_TitleBgActive})
            ImGui::PushStyleColor(c, ImGui::GetStyleColorVec4(ImGuiCol_WindowBg));
    push_title_bar();
    const bool open = ImGui::BeginPopupModal(id, nullptr, ImGuiWindowFlags_AlwaysAutoResize);
    pop_title_bar();
    if (style_native()) ImGui::PopStyleColor(3);
    return open;
}

// A dialog's closing button, where keyboard navigation starts.
bool close_button(const char* label = "OK") {
    const bool pressed = push_button(label, ImVec2(ImGui::GetFontSize() * 6.0f, 0));
    ImGui::SetItemDefaultFocus();
    return pressed;
}

// Dialog buttons share one width, enough for the longest label.
float dialog_button_width(std::initializer_list<const char*> labels) {
    float w = ImGui::GetFontSize() * 6.0f;
    for (const char* l : labels) w = std::max(w, button_width(l));
    return w;
}

// A dialog's row of n buttons of width w, at its right edge as desktop
// dialogs place them, a little apart from the text above.
void dialog_footer(int n, float w) {
    ImGui::Dummy(ImVec2(0.0f, ImGui::GetFontSize() * 0.5f));
    const float row = w * static_cast<float>(n) + ImGui::GetStyle().ItemSpacing.x * static_cast<float>(n - 1);
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + std::max(0.0f, ImGui::GetContentRegionAvail().x - row));
}

}  // namespace

// The flags let code anywhere ask for a dialog; it is opened here, at the
// root of the ID stack, where BeginPopupModal looks for it.
void App::draw_dialogs() {
    draw_start_overlay();
    if (openFewPoints_) {
        ImGui::OpenPopup("Too few data points##modal");
        openFewPoints_ = false;
    }
    if (openReportOptions_) {
        ImGui::OpenPopup("Report options##modal");
        openReportOptions_ = false;
    }
    if (openAbout_) {
        ImGui::OpenPopup("About Kinetics##modal");
        openAbout_ = false;
    }

    center_next_window();
    if (begin_dialog("Too few data points##modal")) {
        // The points Fit uses: every run's, for an equation fitted to the runs together.
        const auto n = kin::uses_level(model_) ? joint_request().data.size() : kin::clean_data(table_points()).size();
        const int k = kin::free_param_count(model_, params_);
        ImGui::PushTextWrapPos(ImGui::GetFontSize() * 30.0f);
        ImGui::Text("You have %zu data point%s and %d parameters to fit.", n, n == 1 ? "" : "s", k);
        ImGui::TextWrapped("A reliable fit needs more points than parameters + 1: at least %d points here. With "
                           "fewer, the data cannot pin the curve down, so the fitted values mean little.",
                           k + 2);
        ImGui::PopTextWrapPos();
        const float w = dialog_button_width({"Cancel", "Fit anyway"});
        dialog_footer(2, w);
        if (push_button("Cancel", ImVec2(w, 0.0f))) ImGui::CloseCurrentPopup();
        ImGui::SetItemDefaultFocus();
        ImGui::SameLine();
        if (primary_button("Fit anyway", ImVec2(w, 0.0f))) {
            ImGui::CloseCurrentPopup();
            // As many points as parameters still fit (with no SDs); fewer cannot.
            if (n >= static_cast<size_t>(k)) request_fit(true);
            else error(std::to_string(n) + " data points cannot determine " + std::to_string(k) + " parameters.");
        }
        ImGui::EndPopup();
    }

    draw_report_options_dialog();
    draw_about_dialog();
    draw_replace_dialog();
}

namespace {

constexpr const char* kStartOverlay = "Getting started##start";

// A keyboard shortcut was pressed: a function key, or a letter with Ctrl or Alt.
bool shortcut_pressed() {
    auto any = [](int first, int last) {
        for (int k = first; k <= last; ++k)
            if (ImGui::IsKeyPressed(static_cast<ImGuiKey>(k), false)) return true;
        return false;
    };
    const auto& io = ImGui::GetIO();
    return any(ImGuiKey_F1, ImGuiKey_F12) || ((io.KeyCtrl || io.KeyAlt) && any(ImGuiKey_A, ImGuiKey_Z));
}

// A numbered step: the number in a circle, a title, and a dim line under it.
void start_step(int number, const char* title, const std::string& body) {
    const float fs = ImGui::GetFontSize(), r = fs * 0.65f;
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const ImVec2 c(p.x + r, p.y + r);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImU32 accent = ImGui::GetColorU32(palette().accent);
    const std::string num = std::to_string(number);
    push_text(TextStyle::Small);
    const ImVec2 ts = ImGui::CalcTextSize(num.c_str());
    dl->AddCircle(c, r, accent, 0, 1.5f);
    dl->AddText(ImVec2(c.x - ts.x * 0.5f, c.y - ts.y * 0.5f), accent, num.c_str());
    ImGui::PopFont();
    ImGui::Dummy(ImVec2(r * 2.0f + fs * 0.4f, r * 2.0f));
    ImGui::SameLine();
    ImGui::BeginGroup();
    push_text(TextStyle::Strong);
    ImGui::TextUnformatted(title);
    ImGui::PopFont();
    ImGui::PushStyleColor(ImGuiCol_Text, palette().textDim);
    ImGui::TextWrapped("%s", body.c_str());
    ImGui::PopStyleColor();
    ImGui::EndGroup();
    ImGui::Dummy(ImVec2(0.0f, fs * 0.3f));
}

}  // namespace

// Before the frame's windows, so that a shortcut to the table or the equation
// can put the cursor there: closing the popup later would take it away again.
void App::close_start_for_shortcut() {
    // (Another dialog, about unsaved changes, may have taken its place.)
    startOpen_ = startOpen_ && ImGui::IsPopupOpen(kStartOverlay);
    if (!startOpen_ || !shortcut_pressed()) return;
    const bool paste = ImGui::GetIO().KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_V, false);
    ImGui::ClosePopupToLevel(0, false);
    startOpen_ = false;
    if (paste) paste_table_from_clipboard();
}

// Getting started: over the dimmed window when the program starts with no
// data, and from the View menu. Any way of going on closes it: its buttons,
// a click beside it, Esc, a shortcut, or data arriving some other way.
void App::draw_start_overlay() {
    const char* id = kStartOverlay;
    if (std::exchange(openStart_, false)) {
        ImGui::OpenPopup(id);
        startOnEmpty_ = !have_data();
    }
    startOpen_ = ImGui::IsPopupOpen(id);
    if (!startOpen_) return;

    const float fs = ImGui::GetFontSize();
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    const float width = std::min(fs * 32.0f, vp->WorkSize.x - fs);
    ImGui::SetNextWindowPos(vp->GetWorkCenter(), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(width, 0.0f));
    ImGui::SetNextWindowSizeConstraints(ImVec2(width, 0.0f), ImVec2(width, vp->WorkSize.y - fs));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(std::round(fs * 1.4f), std::round(fs * 1.1f)));
    const bool open = ImGui::BeginPopupModal(id, nullptr, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
                                                              ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings);
    ImGui::PopStyleVar();
    if (!open) return;

    std::function<void()> then;  // what to do once it has closed
    push_text(TextStyle::Title);
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("Getting started");
    ImGui::PopFont();
    same_line_right(ImGui::GetFrameHeight());
    bool close = close_cross("##close");
    ImGui::SetItemTooltip("Close (Esc)");
    ImGui::Dummy(ImVec2(0.0f, fs * 0.2f));

    const auto& def = kin::model_def(model_);
    start_step(1, "Enter your data", "Type or paste " + std::string(def.xName) + " and " + std::string(def.yName) +
                                         " into the table, " +
                                         (kin::uses_level(model_) ? "in a run for each " + std::string(def.zName) + ", " : "") +
                                         "or import a file.");
    start_step(2, "Choose the equation", "Currently " + std::string(equation_name(model_)) + ".");
    start_step(3, "Press Fit (F5)", "Results shows the constants, their SDs and the graph.");

    // Enter means the main button until the keyboard has moved to another
    // (ImGui presses only an item that shows its focus).
    const auto& io = ImGui::GetIO();
    if (primary_button("Enter data") || (!io.NavVisible && ImGui::IsKeyPressed(ImGuiKey_Enter, false)))
        then = [this] {
            focusTable_ = true;
            requestedTab_ = Tab::Data;
        };
    ImGui::SetItemDefaultFocus();
    same_line_if_fits(button_width("Paste data"));
    if (push_button("Paste data")) then = [this] { paste_table_from_clipboard(); };
    ImGui::SetItemTooltip("Paste two columns into one run, or a spreadsheet of several runs (Ctrl+V)");
    same_line_if_fits(button_width("Import data..."));
    if (push_button("Import data...")) then = [this] { show_open_dialog(FilePurpose::ImportData, default_dir()); };
    item_tooltip(kImportDataTip);
    same_line_if_fits(button_width("Try an example"));
    if (push_button("Try an example")) then = [this] { open_example_named("michaelis-menten"); };
    ImGui::SetItemTooltip("Ten Michaelis-Menten points. More under File > Open example.");

    ImGui::Dummy(ImVec2(0.0f, fs * 0.3f));
    ImGui::Separator();
    if (check_box("Show at startup", &startAtLaunch_)) save_settings();
    const char *saved = "Open analysis", *help = "Help";
    const float links = ImGui::CalcTextSize(saved).x + ImGui::CalcTextSize(help).x + ImGui::GetStyle().ItemSpacing.x * 2.0f;
    if (ImGui::GetItemRectSize().x + links <= ImGui::GetContentRegionAvail().x) {
        same_line_right(links);
        ImGui::SetCursorPosY(ImGui::GetCursorPosY() + ImGui::GetStyle().FramePadding.y);  // level with the check box
    }
    const float level = ImGui::GetCursorPosY();
    if (text_link(saved)) then = [this] { show_open_dialog(FilePurpose::OpenAnalysis, default_dir()); };
    ImGui::SetItemTooltip("An analysis saved by Kinetics (Ctrl+O)");
    ImGui::SameLine(0.0f, ImGui::GetStyle().ItemSpacing.x * 2.0f);
    ImGui::SetCursorPosY(level);
    if (text_link(help)) then = [this] { open_help(HelpId::GettingStarted); };
    ImGui::SetItemTooltip("The Getting started topic (F1)");

    // (While one of its buttons is held, the window counts as hovered only with the second flag.)
    const bool beside = ImGui::IsMouseClicked(ImGuiMouseButton_Left) && !ImGui::IsWindowAppearing() &&
                        !ImGui::IsWindowHovered(ImGuiHoveredFlags_RootAndChildWindows |
                                                ImGuiHoveredFlags_AllowWhenBlockedByActiveItem);
    close = close || then || beside || ImGui::IsKeyPressed(ImGuiKey_Escape, false) || (startOnEmpty_ && have_data());
    if (close) {
        ImGui::CloseCurrentPopup();
        startOpen_ = false;
    }
    ImGui::EndPopup();
    if (then) then();
}

// Closing and replacing the analysis share the same save decision.
void App::draw_replace_dialog() {
    const char* id = "Unsaved changes##replace";
    if (openReplace_) {
        ImGui::OpenPopup(id);
        openReplace_ = false;
    }
    center_next_window();
    if (!begin_dialog(id)) return;
    const int n = static_cast<int>(runs_.size());
    int points = 0;
    for (int k = 0; k < n; ++k) points += run_point_count(k);
    ImGui::PushTextWrapPos(ImGui::GetFontSize() * 30.0f);
    if (replaceWhat_.empty()) ImGui::TextWrapped("Save your changes before quitting?");
    else ImGui::TextWrapped("%s will replace this analysis. Save your changes first?", replaceWhat_.c_str());
    ImGui::TextWrapped("The current analysis has %d run%s and %d complete pair%s.", n, n == 1 ? "" : "s",
                       points, points == 1 ? "" : "s");
    if (!replaceDetails_.empty()) {
        const float h = ImGui::GetTextLineHeightWithSpacing();
        const float w = ImGui::GetFontSize() * 30.0f;
        if (ImGui::BeginChild("##incoming", ImVec2(w, 5.0f * h))) ImGui::TextWrapped("%s", replaceDetails_.c_str());
        ImGui::EndChild();
    }
    ImGui::TextWrapped("Discard loses all unsaved changes.");
    ImGui::PopTextWrapPos();
    const float w = dialog_button_width({"Cancel", "Discard", "Save"});
    dialog_footer(3, w);
    if (close_button("Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape)) {
        ImGui::CloseCurrentPopup();
        resolve_replace(Decision::Cancel);
    }
    ImGui::SameLine();
    if (danger_button("Discard", ImVec2(w, 0.0f))) {
        ImGui::CloseCurrentPopup();
        resolve_replace(Decision::Discard);
    }
    ImGui::SameLine();
    if (push_button("Save", ImVec2(w, 0.0f))) {
        ImGui::CloseCurrentPopup();
        resolve_replace(Decision::Save);
    }
    ImGui::EndPopup();
}

void App::draw_report_options_dialog() {
    center_next_window();
    if (!begin_dialog("Report options##modal")) return;
    draw_report_options_form();
    same_line_right(ImGui::GetFontSize() * 6.0f);  // on the line of the form's Reset button
    if (close_button("Done") || ImGui::IsKeyPressed(ImGuiKey_Escape)) {
        save_settings();
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

std::string App::report_options_summary() const {
    const auto& o = report_.options;
    std::string s = o.format == kin::ReportFormat::Short    ? "Short report"
                    : o.format == kin::ReportFormat::Medium ? "Medium report"
                                                            : "Long report";
    if (o.format != kin::ReportFormat::Long)
        s += o.layout == kin::ReportLayout::Csv ? ", comma-separated" : ", text columns";
    if (o.numbering == kin::Numbering::Sequential) s += ", numbered from " + std::to_string(report_.nextNumber);
    else if (o.numbering == kin::Numbering::RunNumber) s += ", numbered by file run";
    if (kIsWeb)
        s += ", downloaded as " +
             (report_.file.empty() ? std::string("results.txt") : path_to_utf8(report_.file.filename()));
    else if (report_.file.empty()) s += ", no file chosen yet";
    else s += (report_.newFile ? ", starting " : ", appended to ") + path_to_utf8(report_.file.filename());
    return s + ".";
}

void App::draw_report_options_form() {
    auto& o = report_.options;
    const float w = ImGui::GetFontSize() * 22.0f;
    const auto before = o;
    if (!ImGui::BeginTable("##reportform", 2, ImGuiTableFlags_SizingFixedFit)) return;
    ImGui::TableSetupColumn("label");
    ImGui::TableSetupColumn("field", ImGuiTableColumnFlags_WidthFixed, w);

    form_row("Format");
    if (begin_combo("##format", kin::report_format_name(o.format).c_str())) {
        for (auto f : {kin::ReportFormat::Short, kin::ReportFormat::Medium, kin::ReportFormat::Long})
            if (ImGui::Selectable(kin::report_format_name(f).c_str(), f == o.format)) o.format = f;
        ImGui::EndCombo();
    }
    ImGui::SetItemTooltip("Short: one line per run. Medium: the data and parameters. Long: everything, with the "
                          "residuals and tests.");
    ImGui::BeginDisabled(o.format == kin::ReportFormat::Long);
    form_row("Layout");
    // The radio values are the enums' (ReportLayout Csv 0, Text 1; Numbering Off 0,
    // Sequential 1, RunNumber 2).
    int layout = static_cast<int>(o.layout);
    radio_button("Comma-separated (spreadsheet)", &layout, 0);
    next_choice();
    radio_button("Text columns", &layout, 1);
    o.layout = static_cast<kin::ReportLayout>(layout);
    ImGui::EndDisabled();
    if (o.format == kin::ReportFormat::Long) ImGui::SetItemTooltip("For the short and medium formats");

    form_row("Experiment type");
    ImGui::InputText("##header", &o.header);
    bool save = ImGui::IsItemDeactivatedAfterEdit();
    ImGui::SetItemTooltip("The report's heading. If blank, the report has a line to fill in by hand.");
    form_row("Date of experiment");
    ImGui::InputText("##date", &o.experimentDate);
    save |= ImGui::IsItemDeactivatedAfterEdit();
    ImGui::SetItemTooltip("If blank, the report has a line to fill in by hand.");
    form_row("Numbering");
    int num = static_cast<int>(o.numbering);
    radio_button("Off", &num, 0);
    next_choice();
    radio_button("Sequential", &num, 1);
    next_choice();
    radio_button("File run number", &num, 2);
    o.numbering = static_cast<kin::Numbering>(num);
    ImGui::BeginDisabled(o.numbering != kin::Numbering::Sequential);
    form_row("Start numbering at");
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 7.0f);
    if (spin_box("##start", &o.startNumber)) report_.nextNumber = o.startNumber;
    save |= o.startNumber != before.startNumber && !ImGui::IsItemActive();  // typed, or a step button
    save |= ImGui::IsItemDeactivatedAfterEdit();
    ImGui::SameLine();
    ImGui::TextDisabled("(next: %d)", report_.nextNumber);
    ImGui::EndDisabled();

    form_row("Report file");
    if (kIsWeb) {
        ImGui::TextDisabled("Downloaded after each write");
        if (check_box("Start a new file on next write", &report_.newFile) && report_.newFile)
            report_.nextNumber = o.startNumber;
    } else {
        if (report_.file.empty()) ImGui::TextDisabled("None chosen yet");
        else {
            ImGui::TextUnformatted(path_to_utf8(report_.file.filename()).c_str());
            ImGui::SetItemTooltip("%s", path_to_utf8(report_.file).c_str());
        }
        ImGui::SameLine();
        if (minor_button("Choose...")) {
            pendingReport_ = PendingReport::None;
            choose_report_file();
        }
        ImGui::SetItemTooltip("Reports are text files; print them from any editor.");
        if (!report_.file.empty()) {
            form_row("");
            int mode = report_.newFile ? 1 : 0;
            radio_button("Append to the file", &mode, 0);
            next_choice();
            radio_button("Start a new file (overwrite)", &mode, 1);
            if ((mode == 1) != report_.newFile) {
                report_.newFile = mode == 1;
                report_.exclusiveCreate = false;  // user explicitly selected append or overwrite
                if (report_.newFile) report_.nextNumber = o.startNumber;
            }
        }
    }
    ImGui::EndTable();

    ImGui::Spacing();
    if (minor_button("Reset the options to their defaults")) {
        o = kin::ReportOptions{};
        report_.nextNumber = o.startNumber;
        save = true;
    }
    // Keep the choices for the next session: at once for the choices, and
    // when a text field is left.
    if (save || o.format != before.format || o.layout != before.layout || o.numbering != before.numbering)
        save_settings();
}

void App::draw_about_dialog() {
    center_next_window();
    if (!begin_dialog("About Kinetics##modal")) return;
    push_text(TextStyle::Title);
    ImGui::TextUnformatted("Kinetics");
    ImGui::PopFont();
    ImGui::Text("Version %s, based on SB's Kinetics Program 3.51 for MS-DOS", KINETICS_VERSION);
    ImGui::TextUnformatted("S. P. Brooks, BioTechniques 13:906-911 (1992)");
    ImGui::Spacing();
    ImGui::TextDisabled("Built with SDL %d.%d.%d, Dear ImGui %s and ImPlot %s.", SDL_MAJOR_VERSION,
                        SDL_MINOR_VERSION, SDL_MICRO_VERSION, IMGUI_VERSION, IMPLOT_VERSION);
    if (kIsWeb) ImGui::TextDisabled("WebAssembly build. Preferences are kept in this browser's local storage.");
    else ImGui::TextDisabled("Preferences: %s", path_to_utf8(prefDir_ / "kinetics.ini").c_str());
    dialog_footer(1, ImGui::GetFontSize() * 6.0f);
    if (close_button() || ImGui::IsKeyPressed(ImGuiKey_Escape)) ImGui::CloseCurrentPopup();
    ImGui::EndPopup();
}

namespace {

// A help topic's body: paragraphs separated by blank lines, where "## " starts
// a heading, lines indented by four spaces are a fixed-width block and lines
// starting with "- " are a list. A paragraph's first line decides its kind; in
// a list every line is an item.
void draw_help_body(std::string_view body) {
    const float fs = ImGui::GetFontSize();
    size_t pos = 0;
    bool first = true;
    while (pos < body.size()) {
        size_t end = body.find("\n\n", pos);
        if (end == std::string_view::npos) end = body.size();
        const std::string_view para = body.substr(pos, end - pos);
        pos = end + 2;
        if (para.empty()) continue;
        if (para.rfind("## ", 0) == 0) {
            section_heading(std::string(para.substr(3)), first);
        } else if (para.rfind("    ", 0) == 0) {
            if (!first) ImGui::Spacing();
            push_text(TextStyle::Mono);
            ImGui::Indent(fs);
            ImGui::TextUnformatted(para.data(), para.data() + para.size());
            ImGui::Unindent(fs);
            ImGui::PopFont();
        } else if (para.rfind("- ", 0) == 0) {
            if (!first) ImGui::Spacing();
            size_t lp = 0;
            while (lp < para.size()) {
                size_t le = para.find('\n', lp);
                if (le == std::string_view::npos) le = para.size();
                std::string line(para.substr(lp, le - lp));
                lp = le + 1;
                if (line.rfind("- ", 0) == 0) line.erase(0, 2);
                bullet();
                ImGui::TextWrapped("%s", line.c_str());
            }
        } else {
            if (!first) ImGui::Spacing();
            const std::string text(para);
            ImGui::TextWrapped("%s", text.c_str());
        }
        first = false;
    }
}

}  // namespace

void App::draw_help_window() {
    if (!showHelp_) return;
    const auto topics = help_topics();
    helpTopic_ = std::clamp(helpTopic_, 0, static_cast<int>(topics.size()) - 1);
    const float fs = ImGui::GetFontSize();
    // The topic list fits the longest title.
    float listW = 0.0f;
    for (const auto& t : topics) listW = std::max(listW, ImGui::CalcTextSize(t.title).x);
    const float indent = fs * 0.6f;
    listW += indent;
    listW += ImGui::GetStyle().WindowPadding.x * 2.0f + ImGui::GetStyle().ScrollbarSize;
    ImGui::SetNextWindowSize(ImVec2(listW + fs * 40.0f, fs * 36.0f), ImGuiCond_FirstUseEver);
    center_next_window();
    // On the overlays' surface, as its title bar is, rather than the canvas.
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImGui::GetStyleColorVec4(ImGuiCol_PopupBg));
    push_title_bar();
    const bool helpOpen = ImGui::Begin("Help", &showHelp_,
                                       style_native() ? ImGuiWindowFlags_NoCollapse : ImGuiWindowFlags_None);
    pop_title_bar();
    ImGui::PopStyleColor();
    if (helpOpen) {
        if (ImGui::BeginChild("##topics", ImVec2(listW, 0), ImGuiChildFlags_Borders | ImGuiChildFlags_ResizeX)) {
            // In groups, as in the Help menu: a group's topics are indented
            // under its heading.
            bool named = false;
            for (const auto& entry : help_contents()) {
                if (entry.group) {
                    named = *entry.group != '\0';
                    ImGui::Dummy(ImVec2(0.0f, fs * 0.15f));
                    if (named) group_label(entry.group);
                    else ImGui::Separator();
                }
                const int i = static_cast<int>(entry.id);
                if (named) ImGui::SetCursorPosX(ImGui::GetCursorPosX() + indent);
                if (ImGui::Selectable(topics[static_cast<size_t>(i)].title, i == helpTopic_)) helpTopic_ = i;
            }
        }
        ImGui::EndChild();
        ImGui::SameLine();
        if (ImGui::BeginChild("##body", ImVec2(0, 0), ImGuiChildFlags_Borders | ImGuiChildFlags_AlwaysUseWindowPadding)) {
            // Another topic starts at its top.
            static int shownTopic = -1;
            if (std::exchange(shownTopic, helpTopic_) != helpTopic_) ImGui::SetScrollY(0.0f);
            const auto& t = topics[static_cast<size_t>(helpTopic_)];
            push_text(TextStyle::Title);
            ImGui::TextUnformatted(t.title);
            ImGui::PopFont();
            ImGui::Spacing();
            ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + std::min(ImGui::GetContentRegionAvail().x, fs * 40.0f));
            draw_help_body(t.body);
            ImGui::PopTextWrapPos();
        }
        ImGui::EndChild();
        if (ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) && ImGui::IsKeyPressed(ImGuiKey_Escape))
            showHelp_ = false;
    }
    ImGui::End();
}

}  // namespace app
