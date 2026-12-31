// Exercise the same state transitions as the modern interface, without a window.
#include <imgui.h>
#include <imgui_internal.h>
#include <implot.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <optional>
#include <regex>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>

#include "app/app.hpp"
#include "app/theme.hpp"
#include "app/ui_common.hpp"
#include "check.hpp"
#include "classic/host.hpp"
#include "classic/kinetics.hpp"
#include "classic/view/plot.hpp"
#include "core/examples.hpp"
#include "core/figures.hpp"
#include "core/project.hpp"

namespace app {
using M = kin::ModelId;
namespace fs = std::filesystem;

struct AppTest {
    App a;
    fs::path dir = fs::temp_directory_path() /
                   ("kinetics-test-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));

    AppTest() {
        ImGui::CreateContext();
        if (!fs::create_directory(dir)) throw std::runtime_error("Cannot create test directory");
        a.init({}, fs::path(KINETICS_EXAMPLES_DIR).parent_path());
    }
    ~AppTest() {
        if (ImPlot::GetCurrentContext()) ImPlot::DestroyContext();
        ImGui::DestroyContext();
        fs::remove_all(dir);
    }

    bool failed() const { return a.has_error(); }

    void display(float width, float height, float scale = 1.0f) {
        ImPlot::CreateContext();
        init_style(1.0f);
        auto& io = ImGui::GetIO();
        io.IniFilename = nullptr;
        io.DisplaySize = ImVec2(width, height);
        io.Fonts->AddFontDefault();
        io.Fonts->Build();
        ImGui::GetStyle().FontSizeBase = 17;
        ImGui::GetStyle().FontScaleMain = scale;
    }

    void advice() {
        display(1024, 640);
        ImGui::GetIO().ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
        auto render = [&] {
            for (int i = 0; i < 5; ++i) {
                ImGui::NewFrame();
                a.frame();
                ImGui::Render();
            }
        };
        a.open_example_named("outlier");
        CHECK(a.request_fit());
        const auto lines = a.current_verdict();
        CHECK(!lines.empty() && lines[0].headline == "Check point 8 against the original record.");
        CHECK(lines.size() > 1 && lines[0].point == 7 && lines[1].headline.find("poorly determined") != std::string::npos);
        if (lines.empty() || !a.analysis_) return;
        render();
        a.show_point(lines[0].point, true);
        CHECK(a.markedPoint_ == 7 && a.scrollToPlot_ && a.plotType_ == kin::PlotType::Normal);
        render();
        CHECK(!a.scrollToPlot_ && a.markedPoint_ == 7);
        a.show_point(lines[0].point, false);
        CHECK(a.nextCell_ && a.nextCell_->first == 7 && a.nextCell_->second == 1);
        render();
        const auto* cell = ImGui::GetInputTextState(ImGui::GetActiveID());
        CHECK(cell && std::string(cell->TextA.Data) == "7.2");
        CHECK(a.analysis_ && a.analysis_->data.size() == 11 && a.analysis_->data[7].y == 7.2 && a.run_point_count(0) == 11);

        CHECK(a.open_example_named("wrong-equation"));
        if (a.pendingReplace_) a.resolve_replace(App::Decision::Discard);
        CHECK(a.request_fit());
        const auto pattern = a.current_verdict();
        CHECK(!pattern.empty() && pattern[0].point < 0 && pattern[0].headline.find("pattern") != std::string::npos);
        CHECK(a.markedPoint_ == -1);

        CHECK(a.open_example_named("low-substrate"));
        if (a.pendingReplace_) a.resolve_replace(App::Decision::Discard);
        CHECK(a.request_fit());
        const auto range = a.current_verdict();
        CHECK(!range.empty() && range[0].point < 0 && range[0].advice.find("at higher") != std::string::npos);
    }

    void joint_point() {
        a.open_example_named("competitive");
        CHECK(a.runs_.size() >= 2);
        if (a.runs_.size() < 2) return;
        a.set_model(M::Competitive);
        a.select_run(1);
        // Make the suspect observation the second row in this run, after a gap.
        std::swap(a.rows_[0], a.rows_[3]);
        a.rows_.insert(a.rows_.begin(), {"0.123", ""});
        a.rows_[1].y = "6.8";
        a.mark_table_changed();
        a.select_run(0);
        CHECK(a.request_fit() && a.joint_ && a.analysis_);
        if (!a.analysis_) return;
        constexpr int index = 9;  // fourth complete pair of the second six-point run
        CHECK(a.analysis_->data.size() == 24 && a.analysis_->data[index].y == 6.8);
        const auto source = a.point_source(index);
        CHECK(source && source->first == 1 && source->second == 1);
        const auto lines = a.current_verdict();
        CHECK(std::any_of(lines.begin(), lines.end(), [&](const auto& v) {
            return v.point == index && v.advice.find(a.run_label(1) + ", row 2.") != std::string::npos;
        }));
        a.show_point(index, false);
        CHECK(a.current_ == 1 && a.nextCell_ && a.nextCell_->first == 1 && a.rows_[1].y == "6.8");
        CHECK(a.joint_ && a.analysis_ && a.markedPoint_ == index);
        a.mark_stale();
        CHECK(a.markedPoint_ < 0);
    }

    void contrast() {
        ImPlot::CreateContext();
        init_style(1.0f);
        const auto oldStyle = style_choice();
        const auto oldTheme = theme_choice();
        const auto luminance = [](ImVec4 c) {
            auto linear = [](double v) { return v <= 0.04045 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4); };
            return 0.2126 * linear(c.x) + 0.7152 * linear(c.y) + 0.0722 * linear(c.z);
        };
        auto ratio = [&](ImVec4 fg, ImVec4 bg) {
            const double x = luminance(fg), y = luminance(bg);
            return (std::max(x, y) + 0.05) / (std::min(x, y) + 0.05);
        };
        for (auto style : kStyles) {
            set_style(style);
            for (auto theme : {ThemeChoice::Light, ThemeChoice::Dark}) {
                set_theme(theme);
                auto* c = ImGui::GetStyle().Colors;
                const auto panel = style_cards() ? card_colour() : c[ImGuiCol_WindowBg];
                for (auto fg : {palette().good, palette().warning, palette().bad, c[ImGuiCol_TextLink]})
                    CHECK(ratio(fg, panel) >= 4.5);
                for (auto field : {ImGuiCol_FrameBg, ImGuiCol_FrameBgHovered, ImGuiCol_FrameBgActive})
                    CHECK(ratio(prediction_text_colour(), c[field]) >= 4.5);
                CHECK(ImGui::GetColorU32(prediction_text_colour()) != ImGui::GetColorU32(prediction_marker_colour()));
            }
        }
        set_style(oldStyle);
        set_theme(oldTheme);
    }

    void keyboard_links() {
        auto& io = ImGui::GetIO();
        io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
        io.IniFilename = nullptr;
        io.DisplaySize = {600, 400};
        io.Fonts->AddFontDefault();
        io.Fonts->Build();
        int presses = 0;
        auto frame = [&] {
            ImGui::NewFrame();
            ImGui::SetNextWindowSize({400, 250});
            ImGui::Begin("Keyboard navigation");
            if (text_link("Show data row")) ++presses;
            const bool focused = ImGui::IsItemFocused();
            ImGui::End();
            ImGui::Render();
            return focused;
        };
        frame();
        frame();
        io.AddKeyEvent(ImGuiKey_Tab, true);
        frame();
        io.AddKeyEvent(ImGuiKey_Tab, false);
        CHECK(frame() && presses == 0);
        io.AddKeyEvent(ImGuiKey_Enter, true);
        frame();
        io.AddKeyEvent(ImGuiKey_Enter, false);
        frame();
        CHECK(presses == 1);
    }

    // The Default style draws its own controls: they must answer the mouse
    // and the keyboard as ImGui's do, which the other styles use.
    void controls() {
        ImPlot::CreateContext();
        init_style(1.0f);
        const auto oldStyle = style_choice();
        auto& io = ImGui::GetIO();
        io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
        io.IniFilename = nullptr;
        io.DisplaySize = {600, 500};
        io.Fonts->AddFontDefault();
        io.Fonts->Build();
        for (const auto style : {StyleChoice::Slate, StyleChoice::Default}) {
            set_style(style);
            bool ticked = false, disabled = false, open = false;
            int choice = 0, number = 5, presses = 0;
            ImVec2 at[7];
            float spinRight = 0;
            auto frame = [&] {
                ImGui::NewFrame();
                ImGui::SetNextWindowPos({0, 0});
                ImGui::SetNextWindowSize({600, 500});
                ImGui::Begin("Controls");
                ImGui::PushID(style_name(style));  // each style starts afresh
                auto place = [&](int i) {
                    const auto p = ImGui::GetItemRectMin(), q = ImGui::GetItemRectMax();
                    at[i] = {p.x + 6, (p.y + q.y) / 2};
                };
                check_box("Tick", &ticked);
                place(0);
                ImGui::BeginDisabled();
                check_box("Disabled", &disabled);
                place(1);
                ImGui::EndDisabled();
                radio_button("One", &choice, 0);
                next_choice();
                radio_button("Two", &choice, 1);
                place(2);
                if (push_button("Press")) ++presses;
                place(3);
                ImGui::SetNextItemWidth(120);
                spin_box("##number", &number, 1, 10);
                place(4);
                spinRight = ImGui::GetItemRectMax().x;
                open = fold_header("Fold");
                place(5);
                ImGui::PopID();
                draw_focus_ring();
                ImGui::End();
                ImGui::Render();
            };
            auto click = [&](ImVec2 p) {
                io.AddMousePosEvent(p.x, p.y);
                frame();
                io.AddMouseButtonEvent(0, true);
                frame();
                io.AddMouseButtonEvent(0, false);
                frame();
            };
            frame();
            frame();
            click(at[0]);
            CHECK(ticked);
            // Space works the control with the focus, once the keyboard is in use.
            ImGui::SetNavCursorVisible(true);
            for (const bool down : {true, false}) {
                io.AddKeyEvent(ImGuiKey_Space, down);
                frame();
            }
            CHECK(!ticked);
            click(at[1]);
            CHECK(!disabled);
            click(at[2]);
            CHECK(choice == 1);
            click(at[3]);
            CHECK(presses == 1);
            // Up is the upper half in one style, the right-hand button in the other.
            const float half = style_native() ? ImGui::GetFrameHeight() * 0.25f : 0.0f;
            click({spinRight - 6, at[4].y - half});
            CHECK(number == 6);
            if (style_native()) {
                click({spinRight - 6, at[4].y + half});
                CHECK(number == 5);
            }
            CHECK(!open);
            click({at[5].x + 40, at[5].y});
            CHECK(open);
        }
        set_style(oldStyle);
    }

    void worked_example() {
        a.import_data_file(fs::path(KINETICS_EXAMPLES_DIR) / "substrate" / "michaelis_menten.csv", false);
        CHECK(!failed() && a.run_point_count(0) == 10);
        a.xUnit_ = "uM";
        a.yUnit_ = "uM/min";
        CHECK(a.request_fit());
        CHECK(a.analysis_ && std::abs(a.analysis_->fit.p[0] - 2.71376106597407) < 1e-6);
        const auto path = dir / "example.kinetics";
        CHECK(a.save_analysis(path));
        a.open_analysis_file(path, false);
        CHECK(!failed() && a.run_point_count(0) == 10 && a.xUnit_ == "uM" && a.yUnit_ == "uM/min");
        CHECK(a.analysis_ && a.analysis_->fit.n == 10 && std::abs(a.analysis_->fit.p[0] - 2.71376106597407) < 1e-6);
    }

    void compare_runs() {
        display(1600, 800);
        auto visible = [&] {
            ImGui::NewFrame();
            ImGui::SetNextWindowPos({0, 0});
            ImGui::SetNextWindowSize({1560, 740});
            ImGui::Begin("Run comparison");
            ImGui::LogToBuffer(0);
            a.draw_runs_tab();
            const std::string labels = ImGui::GetCurrentContext()->LogBuffer.c_str();
            ImGui::LogFinish();
            ImGui::End();
            ImGui::Render();
            return labels;
        };
        CHECK(a.open_example_named("kcat") && a.fit_all_runs());
        CHECK(a.runs_.size() == 3);
        if (a.runs_.size() != 3) return;
        visible();  // allow the table to measure its columns
        const auto labels = visible();
        CHECK(labels.find("Copy all runs") != std::string::npos);
        CHECK(labels.find("kcat/Km (1/s per µM)") != std::string::npos);
        CHECK(labels.find("Residual SD (µM/min)") != std::string::npos);
        const auto text = a.all_runs_text();
        CHECK(text.starts_with("Run number\tRun name\tPoints\tStatus\tkcat (1/s)\tkcat (1/s) SD\t"
                               "kcat/Km (1/s per µM)\tkcat/Km (1/s per µM) SD\tKm (µM)\tKm (µM) SD\t"
                               "Vmax (µM/min)\tVmax (µM/min) SD\tResidual SD (µM/min)\tNote\n"));
        const double turnover[] = {50.8587, 46.5339, 2.53317};
        const double efficiency[] = {2.46221, 0.276015, 0.111285};
        const std::string names[] = {"Wild type", "Mutant A", "Mutant B"};
        std::istringstream data(text);
        std::string line;
        std::getline(data, line);
        for (int i = 0; i < 3; ++i) {
            CHECK(bool(std::getline(data, line)));
            CHECK(line.starts_with(std::to_string(i + 1) + "\t" + names[i] + "\t"));
            const auto* fit = a.run_analysis(i);
            CHECK(fit);
            if (!fit) return;
            const auto derived = fit->derived_quantities();
            CHECK(derived.size() == 2);
            if (derived.size() != 2) return;
            CHECK(std::abs(derived[0].value - turnover[i]) < 0.0001);
            CHECK(std::abs(derived[1].value - efficiency[i]) < 0.00001);
            CHECK(derived[0].sd > 0 && derived[1].sd > 0);
            for (const auto& r : derived) {
                CHECK(labels.find(kin::value_text(r, kin::data_digits(*fit))) != std::string::npos);
                CHECK(line.find("\t" + number_text(r.value) + "\t" + number_text(r.sd) + "\t") != std::string::npos);
            }
        }
        a.runs_[1].name = "A\t\"quoted\"";
        CHECK(a.all_runs_text().find("2\t\"A\t\"\"quoted\"\"\"\t") != std::string::npos);
        a.set_enzyme("", kin::TimeUnit::Minute);
        const auto missing = a.all_runs_text();
        CHECK(visible().find("positive enzyme concentration [E]t") != std::string::npos);
        CHECK(missing.find("kcat/Km (1/s per µM)") != std::string::npos);
        CHECK(missing.find("positive enzyme concentration [E]t") != std::string::npos);
        CHECK(missing.find("\t\t\t\t\t" + number_text(a.analysis_->fit.p[0])) != std::string::npos);
        a.runs_[1].stale = true;
        CHECK(a.all_runs_text().find("\tout of date\t\t\t\t\t\t\t\t\t\t") != std::string::npos);
        a.mark_stale();
        CHECK(a.all_runs_text().empty());
    }

    void adopted_enzyme() {
        a.open_example_named("tight-binding");
        a.set_model(M::InhibitionLinear);
        CHECK(a.request_fit());
        if (!a.analysis_) return;
        const auto& rivals = a.comparison().rows;
        const auto it = std::find_if(rivals.begin(), rivals.end(), [](const auto& r) {
            return r.model == M::TightBinding && r.converged();
        });
        CHECK(it != rivals.end());
        if (it == rivals.end()) return;
        a.use_compared(static_cast<size_t>(it - rivals.begin()));
        CHECK(a.params_[2].fixed && a.params_[2].value == 0 && a.analysis_->fit.p[2] == 40);
        const auto saved = dir / "enzyme.kinetics";
        CHECK(a.save_analysis(saved));
        a.open_analysis_file(saved, false);
        a.set_enzyme("2", kin::TimeUnit::Minute);
        CHECK(a.request_fit());
        CHECK(a.analysis_ && a.analysis_->fit.p[2] == 2 && std::abs(a.analysis_->fit.p[0] - 13.73984) < 0.001);
        // An explicit override from Fitting options still wins.
        a.params_[2].value = 40;
        a.mark_stale();
        CHECK(a.request_fit() && a.analysis_->fit.p[2] == 40);
        CHECK(a.save_analysis(saved));
        a.open_analysis_file(saved, false);
        CHECK(a.analysis_ && a.analysis_->fit.p[2] == 40 && a.params_[2].value == 40);
    }

    void replacement_assay() {
        a.open_example_named("kcat");
        const auto data = fs::path(KINETICS_EXAMPLES_DIR) / "substrate";
        a.params_[1].max = 25;
        a.assaySubstrateText_ = "1";
        a.assayKmText_ = "3";
        a.set_enzyme("0.01", kin::TimeUnit::Hour);
        a.import_data_file(data / "michaelis_menten.csv", false);
        CHECK(a.enzyme() == 0.01 && a.params_[1].max == 25 && !a.xUnit_.empty());
        a.import_data_file(data / "hill_runs.csv", true);
        CHECK(static_cast<bool>(a.pendingReplace_));
        a.resolve_replace(App::Decision::Cancel);
        CHECK(a.enzyme() == 0.01 && a.params_[1].max == 25 && a.runs_.size() == 3);
        a.import_data_file(data / "hill_runs.csv", true);
        a.resolve_replace(App::Decision::Discard);
        CHECK(a.runs_.size() == 4 && a.enzyme() == 0 && a.assay_substrate() == 0 && a.assay_km() == 0);
        CHECK(a.xUnit_.empty() && a.yUnit_.empty() && a.rateTime_ == kin::TimeUnit::Minute);
        CHECK(a.params_ == kin::default_param_settings(a.model_) && a.guess_ == kin::GuessMode::Automatic);
        CHECK(a.fit_all_runs());
        CHECK(a.analysis_ && a.analysis_->derived_quantities().empty());
        a.set_enzyme("0.01", kin::TimeUnit::Minute);
        CHECK(a.analysis_ && a.analysis_->derived_quantities().size() == 2);
        a.reread_runs_file(false, kin::MissingValues::MinusOne);
        a.resolve_replace(App::Decision::Discard);
        CHECK(a.enzyme() == 0.01);
    }

    void classic_pairs() {
        a.set_model(M::Linear);
        a.set_table({{1.00000002, 5}, {1.00000001, 4}, {2, 1.00000003}, {3, 7}, {4, NAN}});
        a.rows_.insert(a.rows_.begin() + 2, {"", "6"});
        auto session = make_classic_session(a);
        classic::set_session(session.get());
        CHECK(a.prepare_for_classic());
        classic::load_from_session();
        CHECK(classic::num_vals == 4);
        classic::val[2][4] = 10;
        classic::sort();
        classic::store_data("Entered by hand", std::nullopt, classic::TableChange::EditPairs);
        CHECK(a.rows_.size() == 7);
        if (a.rows_.size() == 7) {
            CHECK(a.rows_[2].x.empty() && a.rows_[2].y == "6");
            CHECK(a.rows_[5].x == "4" && a.rows_[5].y.empty());
        }
        const auto pts = session->table();
        CHECK(pts.size() == 4);
        if (pts.size() == 4) {
            CHECK(pts[0].x == 1.00000001 && pts[0].y == 4);
            CHECK(pts[1].x == 1.00000002 && pts[1].y == 5);
            CHECK(pts[2].x == 2 && pts[2].y == 1.00000003);
            CHECK(pts[3].x == 3 && pts[3].y == 10);
        }
        classic::store_data("Imported");
        CHECK(a.rows_.size() == 5);
        classic::set_session(nullptr);
    }

    // The classic program driven by clicks on the text it shows.
    void classic_mouse() {
        CHECK(a.open_example_named("michaelis-menten") && a.request_fit());
        auto session = make_classic_session(a);
        classic::Host host;
        host.start(*session, nullptr);
        auto& m = classic::machine();
        // The text cell where `text` starts on the screen, if it is there.
        const auto find = [&](const std::string& utf8) -> std::optional<std::pair<int, int>> {
            const std::string text = classic::cp437(utf8);
            for (int y = 1; y <= classic::kRows; ++y) {
                std::string row;
                for (int x = 1; x <= classic::kCols; ++x)
                    row += static_cast<char>(m.vram[((y - 1) * classic::kCols + (x - 1)) * 2]);
                if (const size_t at = row.find(text); at != std::string::npos)
                    return std::pair(static_cast<int>(at) + 1, y);
            }
            return std::nullopt;
        };
        const auto shows = [&](const std::string& text) { return !m.graphics && find(text).has_value(); };
        const auto click_cell = [&](int x, int y) {
            host.inject_keys("click:" + std::to_string(x) + ":" + std::to_string(y));
        };
        const auto click = [&](const std::string& text) {
            const auto at = find(text);
            CHECK(at.has_value());
            if (at) click_cell(at->first, at->second);
        };

        // The bar opens a menu; its name again, or a click beside the menu, closes it; another name changes to that one.
        click("CALCULATE");
        CHECK(shows("change Guess type"));
        click("CALCULATE");
        CHECK(!shows("change Guess type"));
        click("CALCULATE");
        click_cell(3, 20);
        CHECK(!shows("change Guess type"));
        click("CALCULATE");
        click("VIEW");
        CHECK(shows("caLculated parameters") && !shows("change Guess type"));

        // View > Graph > a plot, which a click closes. The second click of a double click does not.
        click("Graph     ");
        CHECK(shows("SELECT TYPE OF PLOT DESIRED"));
        click("HANES-WOLF");
        CHECK(m.graphics);
        m.click(20, 10, true);
        CHECK(m.keys.empty() && m.graphics);
        const auto drawn = m.changes;
        click_cell(35, 1);  // SPACE BAR to change display mode
        CHECK(m.graphics && m.changes != drawn);
        click_cell(20, 10);
        CHECK(shows("HANES-WOLF"));
        // The names of keys can be clicked.
        click("ESC");
        CHECK(shows("Press HIGHLIGHTED letter"));

        // A dialog, where a click outside does nothing.
        click("CALCULATE");
        click("change Guess type");
        CHECK(shows("Automatic guess"));
        click_cell(3, 20);
        CHECK(shows("Automatic guess"));
        click("Enter initial estimates");
        CHECK(!shows("Automatic guess") && classic::GUESS_TYPE == classic::MANUAL);

        // The grid: a click moves the cursor, and keeps a number typed before it.
        click("EDIT");
        click("enter/edit Data");
        click("KEEP");
        const auto fifth = find("5.5706"), seventh = find("6.8661");
        CHECK(fifth && seventh);
        if (fifth && seventh) {
            click_cell(fifth->first, fifth->second);
            click("INS");  // now numbers replace
            host.inject_keys("5.6");
            click_cell(seventh->first + 4, seventh->second);
            CHECK(classic::val[2][5] == 5.6 && classic::num_per_column[2] == 10);
            host.inject_keys("6.9,enter");
            CHECK(classic::val[2][7] == 6.9 && classic::val[2][8] == 7.6587);
            // Inserting moves the values below down: the cursor goes with the value clicked.
            click_cell(71, 25);
            click_cell(fifth->first, fifth->second);
            host.inject_keys("5");
            click_cell(seventh->first, seventh->second);
            CHECK(classic::num_per_column[2] == 11 && classic::val[2][8] == 6.9);
            host.inject_keys("del");
            CHECK(classic::num_per_column[2] == 10 && classic::val[2][5] == 5 && classic::val[2][8] == 7.6587);
            // Far below the values: the cell after the last one.
            click_cell(seventh->first, 23);
            host.inject_keys("9,enter");
            CHECK(classic::num_per_column[2] == 11 && classic::val[2][11] == 9);
            host.inject_keys("up,del");
        }
        // The bar leaves the grid for a menu, which can lead to an error box: a click closes it.
        click("FILE");
        CHECK(shows("import Spreadsheet file"));
        click("Print to printer/file");
        CHECK(shows("ERROR  ERROR"));
        click_cell(3, 20);
        CHECK(!shows("ERROR  ERROR"));

        // The printer options' lines, and their fields left with the ESC a right click types.
        click("FILE");
        click("printer Options");
        const int format = classic::output.format;
        click("File format");
        click("File format");
        CHECK(classic::output.format == (format + 2) % 3);
        click("Header string");
        host.inject_keys("abc,enter");
        CHECK(std::string(classic::output.header) == "abc");
        click("Quit and save");
        CHECK(!shows("HARDCOPY OPTIONS"));

        // The equations, with the two lines that toggle and the one that accepts.
        click("EDIT");
        click("edit equation Type");
        click("d. ACTIVATOR");
        CHECK(shows("PRESS # TO TOGGLE"));
        click("2. v0");
        CHECK(shows("2. v0: FIXED") && shows("1. Vmax: VARIABLE"));
        click("PRESS RETURN TO ACCEPT");
        CHECK(classic::eqn_type == classic::ACT_G0 && classic::v0 == classic::FIXED);

        // The help: a menu, and pages turned with clicks or the wheel.
        click("HELP");
        click("choosing an Equation");
        CHECK(shows("CHOOSING AN EQUATION:") && shows("one to fit enzyme mechanisms"));
        m.scroll(1);  // already at the top
        host.inject_keys("");
        CHECK(shows("one to fit enzyme mechanisms"));
        m.scroll(-1);
        host.inject_keys("");
        CHECK(!shows("substrate reactions") && shows("one to fit enzyme mechanisms"));
        click_cell(40, 20);
        CHECK(!shows("one to fit enzyme mechanisms"));
        click_cell(40, 6);
        CHECK(shows("one to fit enzyme mechanisms"));

        // The files: a folder, then a file in it.
        click("FILE");
        click("import Spreadsheet file");
        CHECK(shows("LIST OF FILES FROM"));
        click("[second_look]");
        CHECK(shows(".csv") && !shows("[second_look]"));
        click("{ ..");
        CHECK(shows("[second_look]"));
        click("ESC");
        CHECK(!shows("LIST OF FILES FROM"));
        host.stop();
        CHECK(m.mouse.spots.empty() && !m.mouse.elsewhere);
        classic::set_session(nullptr);
    }

    void report_columns() {
        a.open_example_named("kcat");
        a.set_enzyme("", kin::TimeUnit::Minute);
        CHECK(a.fit_all_runs());
        a.report_.options.format = kin::ReportFormat::Short;
        a.report_.options.layout = kin::ReportLayout::Csv;
        const auto path = dir / "params.csv";
        a.set_report_file(path);
        a.write_report();
        const auto first = kin::read_text_file(path);
        CHECK(first && first->find("Km") != std::string::npos);
        a.write_report();
        const auto twice = kin::read_text_file(path);
        CHECK(first && twice && twice->size() > first->size());
        const auto next = a.report_.nextNumber;
        const auto unit = a.yUnit_;
        a.yUnit_ = "nmol/s";
        a.write_report();
        CHECK(failed() && kin::read_text_file(path) == twice && a.report_.nextNumber == next);
        a.yUnit_ = unit;
        a.set_model(M::Linear);  // also two parameters
        CHECK(a.fit_all_runs());
        a.write_report();
        CHECK(failed() && kin::read_text_file(path) == twice && a.report_.nextNumber == next);
        a.set_report_file(dir / "linear.csv");
        a.write_report();
        CHECK(!failed() && fs::exists(dir / "linear.csv"));
    }

    void derived_limits() {
        a.open_example_named("kcat");
        const auto defaults = a.params_;
        a.params_[1].max = 25;
        a.mark_stale();
        CHECK(a.fit_all_runs());
        if (!a.analysis_) return;
        const auto rows = a.analysis_->derived_quantities();
        CHECK(rows.size() == 2);
        for (const auto& r : rows) CHECK(r.atBound && std::isnan(r.lo) && std::isnan(r.hi));
        const auto text = a.current_results_text();
        CHECK(text.find("1/s\t\t\t\t\tDerived (input at limit)") != std::string::npos);
        CHECK(a.current_report_text(false).find("(input at limit)") != std::string::npos);
        a.params_ = defaults;
        a.mark_stale();
        CHECK(a.request_fit());
        if (!a.analysis_) return;
        for (const auto& r : a.analysis_->derived_quantities())
            CHECK(!r.atBound && std::isfinite(r.lo) && std::isfinite(r.hi));
    }

    void centred_line() {
        a.set_model(M::Linear);
        for (double start : {0.0, 1e12, 1e15}) {
            a.set_table({{start, 0.1}, {start + 1, 1.4}, {start + 2, 2.7}, {start + 3, 4}, {start + 4, 5.3}});
            CHECK(a.request_fit());
            if (!a.analysis_) return;
            const auto& fit = *a.analysis_;
            for (size_t i = 0; i < fit.data.size(); ++i) {
                const auto& p = fit.data[i];
                a.set_calculation(number_text(p.x), true);
                const auto xy = a.calculated_point(fit);
                CHECK(xy && xy->second == fit.yhat[i] && std::abs(xy->second - p.y) < 1e-12);
                a.set_calculation(number_text(p.y), false);
                const auto inverse = a.calculated_point(fit);
                CHECK(inverse && std::abs(inverse->first - p.x) < 1e-12);
            }
            const classic::LinearPlotData vga(fit);
            CHECK(vga.xOffset == start && vga.yOffset == 0);
            for (size_t i = 0; i < fit.data.size(); ++i) {
                CHECK(vga.x[i + 1] == static_cast<float>(i));
                CHECK_NEAR(vga.fitted_y(vga.x[i + 1]), fit.yhat[i], 1e-6);
            }
            const auto graph = kin::make_plot(fit, kin::PlotType::Normal, {false, false, false});
            CHECK(!graph.cx.empty());
            for (size_t i = 0; i < graph.cx.size(); ++i)
                CHECK_NEAR(graph.cy[i], 0.1 + 1.3 * (graph.cx[i] - start), 1e-12);
        }
    }

    void weighted_residuals() {
        a.open_example_named("weights");
        CHECK(a.request_fit());
        if (!a.analysis_) return;
        const auto& fit = *a.analysis_;
        CHECK(fit.data.size() >= 21 && !fit.weights.empty());
        if (fit.data.size() < 21 || fit.weights.empty()) return;
        CHECK_NEAR(2 * fit.fit.stdDev, 2.05365, 1e-5);
        CHECK_NEAR(fit.resid[3], 1.27977, 1e-5);
        CHECK_NEAR(fit.weighted_residual(3), 2.27755, 1e-5);
        CHECK_NEAR(fit.resid[20], -3.52638, 1e-5);
        CHECK_NEAR(fit.weighted_residual(20), -1.08027, 1e-5);
        CHECK(fit.largeResidual[3] && !fit.largeResidual[20]);
        const auto verdict = a.current_verdict();
        CHECK(std::any_of(verdict.begin(), verdict.end(), [](const auto& line) {
            return line.point == 3 && line.advice.find("weighted residual") != std::string::npos;
        }));
        const auto report = a.current_report_text(false);
        CHECK(report.find("Weighted residual") != std::string::npos && report.find("2 SD (2.1)") != std::string::npos);
        for (size_t i : {3u, 20u}) {
            const auto pos = report.find(i == 3 ? "+1.3          +2.3 " : "-3.5          -1.1");
            CHECK(pos != std::string::npos);
            if (pos != std::string::npos)
                CHECK((report.substr(pos, report.find('\n', pos) - pos).find('*') != std::string::npos) == (i == 3));
        }
        const auto text = a.current_results_text();
        CHECK(text.find("Weight\tWeighted residual\tFlagged") != std::string::npos);
        CHECK(text.find(number_text(fit.weighted_residual(3)) + "\tYes") != std::string::npos);
        CHECK(text.find(number_text(fit.weighted_residual(20)) + "\tNo") != std::string::npos);
        a.set_weighting(kin::Weighting::None);
        CHECK(a.request_fit());
        CHECK(a.analysis_ && a.analysis_->weighted_residual(3) == a.analysis_->resid[3]);
        CHECK(a.current_report_text(false).find("Weighted residual") == std::string::npos);
        CHECK(a.current_results_text().find("Weighted residual") == std::string::npos);
    }

    void bounded() {
        a.open_example_named("competitive");
        CHECK(a.model_ == M::MixedInhibition);
        if (a.model_ != M::MixedInhibition) return;
        // The default upper bound is enormous compared with the largest [I] (10).
        for (double limit : {5.0, 1e6}) {
            a.params_[2].max = limit;
            a.mark_stale();
            CHECK(a.request_fit());
            CHECK(a.analysis_ && a.analysis_->fit.p[2] == limit);
            if (!a.analysis_) return;
            const auto rows = a.analysis_->parameter_rows();
            CHECK(rows[2].atBound && !std::isfinite(rows[2].lo) && !std::isfinite(rows[2].hi));
            const auto text = a.current_results_text();
            CHECK(text.find("\t\t\t" + number_text(a.params_[2].min) + "\t" + number_text(limit) +
                            "\tAt limit\n") != std::string::npos);
            CHECK(!rows[0].atBound && std::isfinite(rows[0].lo) && std::isfinite(rows[0].hi));
            bool explained = false;
            for (const auto& v : fit_verdict(*a.analysis_)) {
                if (v.headline.find("Kiu") == std::string::npos) continue;
                CHECK(v.headline == "Kiu reached its upper limit of " + number_text(limit) + ".");
                CHECK(v.advice.find("compare with Competitive inhibition") != std::string::npos);
                CHECK(v.advice.find("interval") != std::string::npos);
                explained = true;
            }
            CHECK(explained);
        }
    }

    void activity() {
        a.open_example_named("inactivation");
        CHECK(a.model_ == M::Inactivation);
        if (a.model_ != M::Inactivation) return;
        a.params_[2].fixed = true;
        a.params_[2].value = 95;
        CHECK(a.request_fit());
        CHECK(a.analysis_ && a.analysis_->fit.fixed[2] && a.analysis_->fit.p[2] == 95);
        const auto path = dir / "activity.kinetics";
        CHECK(a.save_analysis(path));
        a.open_analysis_file(path, false);
        CHECK(!failed() && a.analysis_ && a.analysis_->fit.p[2] == 95);
        a.params_[2].meanAtZero = true;
        a.mark_stale();
        CHECK(a.request_fit());
        const auto mean = kin::mean_at_zero(a.joint_request().data);
        CHECK(mean && std::fabs(*mean - 99.7631) < 0.001);
        CHECK(mean && a.analysis_ && std::fabs(a.analysis_->fit.p[2] - *mean) < 1e-10);
        CHECK(a.analysis_ && !a.analysis_->notes.empty() && a.analysis_->notes[0].find("A0") != std::string::npos);
        CHECK(a.save_analysis(path));
        a.open_analysis_file(path, false);
        CHECK(!failed() && a.params_[2].meanAtZero && a.params_[2].value == 95);
        CHECK(mean && a.analysis_ && std::fabs(a.analysis_->fit.p[2] - *mean) < 1e-10);
    }

    void fresh_assay() {
        a.open_example_named("kcat");
        CHECK(a.enzyme() > 0 && !a.xUnit_.empty());
        a.textScale_ = 125;
        a.new_analysis();
        CHECK(!a.pendingReplace_ && !a.has_unsaved_changes() && a.textScale_ == 125);
        CHECK(a.enzymeText_.empty() && a.xUnit_.empty() && a.yUnit_.empty());
        a.apply_pasted_text("X,Y\n1,2\n2,4\n4,6\n8,8\n16,9\n");
        CHECK(a.request_fit());
        CHECK(a.analysis_ && a.analysis_->derived_quantities().empty());
        a.set_enzyme("0.01", kin::TimeUnit::Hour);
        CHECK(a.request_fit() && a.analysis_ && !a.analysis_->derived_quantities().empty());
        a.assaySubstrateText_ = "10";
        a.assayKmText_ = "2";
        a.params_[0].fixed = true;
        a.params_[0].value = 2;
        a.new_analysis();
        a.resolve_replace(App::Decision::Discard);
        CHECK(a.assaySubstrateText_.empty() && a.assayKmText_.empty() && a.enzymeText_.empty());
        CHECK(a.rateTime_ == kin::TimeUnit::Minute && !a.params_[0].fixed && a.textScale_ == 125);
    }

    void rejected_project() {
        a.open_example_named("michaelis-menten");
        CHECK(a.request_fit());
        const auto path = dir / "bad.kinetics";
        for (const auto* setting : {"format = 3", "weights = 1/y2", "parameter = Wrong"}) {
            CHECK(kin::write_text_file(path, std::string("Kinetics analysis\nequation = k\n") + setting +
                                       "\nrun = new\n1,2\n2,4\n3,6\n4,8\n", false));
            a.import_runs_file(path, false);
            CHECK(failed() && a.model_ == M::MichaelisMenten && a.analysis_ && a.analysis_->fit.n == 10);
            CHECK(failed() && a.notice_->text.find("Line 3") != std::string::npos);
            a.open_analysis_file(path, false);
            CHECK(failed() && a.run_point_count(0) == 10);
        }
        const auto renamed = dir / "other.csv";
        CHECK(kin::write_text_file(renamed, "\xEF\xBB\xBF\nKinetics analysis\nformat = 3\nrun = R\n1,2\n2,4\n", false));
        a.import_data_file(renamed, false);
        CHECK(failed() && a.notice_->text.find("newer version") != std::string::npos);
        a.apply_pasted_text("Kinetics analysis\nweights = 1/y2\nrun = R\n1,2\n2,4\n");
        CHECK(failed() && a.notice_->text.find("Line 2") != std::string::npos && !a.pendingReplace_);
        CHECK(a.analysis_ && a.analysis_->fit.n == 10 && a.run_point_count(0) == 10);
        a.apply_pasted_text("Kinetics analysis\nequation = k\nrun = R\n1,2\n2,4\n");
        CHECK(a.openReplace_ && a.pendingReplace_);
        a.resolve_replace(App::Decision::Discard);
        CHECK(!failed() && a.model_ == M::Linear && a.run_point_count(0) == 2);
        CHECK(a.analysisPath_.empty() && a.has_unsaved_changes());
    }

    void changed_example() {
        a.open_example_named("kcat");
        a.select_run(2);
        CHECK(!a.has_unsaved_changes());
        a.set_enzyme("0.03", kin::TimeUnit::Hour);
        a.new_analysis();
        CHECK(a.pendingReplace_ && a.runs_.size() == 3);
        a.resolve_replace(App::Decision::Cancel);
        CHECK(a.has_unsaved_changes() && a.enzymeText_ == "0.03");
        a.set_enzyme("0.01", kin::TimeUnit::Minute);
        CHECK(!a.has_unsaved_changes());
        a.params_[0].max = 100;
        a.request_quit();
        CHECK(!a.quit_ && a.pendingReplace_);
        a.resolve_replace(App::Decision::Discard);
        CHECK(a.quit_);
    }

    void close_sheet() {
        a.rows_.push_back({});
        a.textScale_ = 150;
        CHECK(!a.has_unsaved_changes());
        a.rows_[0].x = "2?";
        CHECK(a.has_unsaved_changes());
        a.request_quit();
        CHECK(!a.quit_ && a.pendingReplace_);
        a.resolve_replace(App::Decision::Cancel);
        CHECK(!a.quit_ && !a.pendingReplace_ && a.rows_[0].x == "2?");
        a.rows_[0] = {};
        CHECK(!a.has_unsaved_changes());
        a.apply_pasted_text("X,Y\n1,2\n2,3\n");
        a.request_quit();
        CHECK(!a.quit_ && a.pendingReplace_);
        // Stand in for an asynchronous native Save As picker returning Cancel.
        a.afterSave_ = std::exchange(a.pendingReplace_, {});
        a.finish_save({});
        CHECK(!a.quit_ && !a.afterSave_ && a.has_unsaved_changes());
        const auto path = dir / "saved.kinetics";
        a.finish_save(path);
        CHECK(!a.quit_ && !a.has_unsaved_changes() && fs::exists(path));
        a.request_quit();
        CHECK(a.quit_ && !a.pendingReplace_);
    }

    void save_on_close() {
        a.open_example_named("kcat");
        const auto path = dir / "assay.kinetics";
        CHECK(a.save_analysis(path));
        const auto original = kin::read_text_file(path);
        a.set_enzyme("invalid", kin::TimeUnit::Hour);
        a.request_quit();
        a.resolve_replace(App::Decision::Save);
        CHECK(failed() && !a.quit_ && a.has_unsaved_changes() && kin::read_text_file(path) == original);
        a.set_enzyme("0.03", kin::TimeUnit::Hour);
        a.analysisPath_ = dir / "missing" / "assay.kinetics";
        a.request_quit();
        a.resolve_replace(App::Decision::Save);
        CHECK(failed() && !a.quit_ && !a.afterSave_ && a.has_unsaved_changes());
        a.analysisPath_ = path;
        a.request_quit();
        CHECK(!a.quit_ && a.pendingReplace_);
        a.resolve_replace(App::Decision::Save);
        CHECK(a.quit_ && !a.has_unsaved_changes());
        const auto saved = kin::read_text_file(path);
        const auto p = kin::parse_project(saved.value_or("")).project;
        CHECK(p && p->enzyme == 0.03 && p->rateTime == kin::TimeUnit::Hour && p->runs.size() == 3);
    }

    void reread() {
        using Missing = kin::MissingValues;
        a.set_model(M::Linear);
        a.apply_pasted_text("X,A,B\n0,-2,-3\n1,-1,-1\n2,0,1\n3,1,3\n4,2,5\n5,3,7\n");
        if (a.pendingReplace_) a.resolve_replace(App::Decision::Discard);
        CHECK(a.request_fit());
        a.reread_runs_file(false, Missing::Negative);
        CHECK(a.pendingReplace_ && a.runsMissing_ == Missing::Blanks && a.run_point_count(0) == 6);
        a.resolve_replace(App::Decision::Cancel);
        CHECK(a.analysis_ && a.analysis_->fit.n == 6 && a.runsMissing_ == Missing::Blanks);
        a.reread_runs_file(false, Missing::Negative);
        a.resolve_replace(App::Decision::Discard);
        CHECK(!a.any_results() && a.runsMissing_ == Missing::Negative && a.run_point_count(0) == 4);
        a.runs_[0].level = "25";
        a.level_changed();
        a.reread_runs_file(false, Missing::Blanks);
        CHECK(a.runs_[0].level == "25" && a.run_point_count(0) == 4);
    }

    void rival() {
        a.set_model(M::MichaelisMenten);
        a.guess_ = kin::GuessMode::Manual;
        a.params_[0].fixed = a.params_[1].fixed = true;
        a.params_[0].value = 1;
        a.params_[1].value = 120;
        a.read_into_run("A", {{1,80}, {2,80}, {3,90}, {4,96}, {5,100}, {7,105}});
        a.add_run();
        a.read_into_run("B", {{1,60}, {2,80}, {3,90}, {4,96}, {5,100}, {7,125}});
        a.fit_all_runs();
        for (int run : {0, 1, 0, 1}) {
            a.select_run(run);
            CHECK(a.analysis_ && a.analysis_->fit.sse == 400);
            if (!a.analysis_) return;
            CHECK(!a.comparison_);
            const auto& rows = a.comparison().rows;
            const auto it = std::find_if(rows.begin(), rows.end(), [](const auto& r) { return r.model == M::HillGt0; });
            CHECK(it != rows.end() && it->analysis);
            if (it == rows.end() || !it->analysis) return;
            CHECK(it->analysis->data.front().y == a.table_points().front().y);
            CHECK(it->analysis->data.back().y == a.table_points().back().y);
        }
        auto snapshot = a.snapshot_table();
        a.clear_table();
        CHECK(!a.comparison_);
        a.restore_table(std::move(snapshot));
        CHECK(!a.comparison_ && a.analysis_);
        if (!a.analysis_) return;
        a.comparison();
        a.params_[0].max = 100;
        a.mark_stale();
        CHECK(!a.comparison_ && a.results_stale());
        a.use_compared(1);
        CHECK(a.model_ == M::MichaelisMenten);
        CHECK(a.request_fit());
        if (!a.analysis_) return;
        const auto& rows = a.comparison().rows;
        const auto hill = std::find_if(rows.begin(), rows.end(), [](const auto& r) { return r.model == M::HillGt0; });
        CHECK(hill != rows.end());
        if (hill == rows.end()) return;
        a.use_compared(static_cast<size_t>(hill - rows.begin()));
        CHECK(a.analysis_ && a.analysis_->model() == M::HillGt0);
        CHECK(a.analysis_ && a.analysis_->data.front().y == 60 && a.analysis_->data.back().y == 125);
        CHECK(a.guess_ == kin::GuessMode::Automatic);
        CHECK(!a.results_stale());
        CHECK(!a.comparison_);
    }

    void adopt_and_save() {
        a.open_example_named("competitive");
        CHECK(a.request_fit());
        if (!a.analysis_) return;
        const auto& rows = a.comparison().rows;
        CHECK(!rows.empty() && rows.front().model == M::Competitive);
        if (rows.empty()) return;
        a.use_compared(0);
        a.select_run(1);
        CHECK(a.joint_ && !a.results_stale() && a.table_points().front().y == 1.4045);
        const auto copy = a.current_results_text();
        const auto point = copy.find("\n7\t0.5\t2\t1.4045\t");
        CHECK(point != std::string::npos);
        if (point != std::string::npos) {
            const auto row = copy.substr(point + 1, copy.find('\n', point + 1) - point - 1);
            CHECK(row.find("\t2\t" + a.runs_[1].name + "\t1") != std::string::npos);
        }
        const auto path = dir / "rival.kinetics";
        CHECK(a.save_analysis(path));
        const auto p = kin::parse_project(kin::read_text_file(path).value_or("")).project;
        CHECK(p && p->model == M::Competitive && p->guess == a.guess_ && p->weighting == a.weighting_);
        CHECK(p && p->runs.size() == 4 && p->runs[1].fitted && p->runs[1].level == 2);
        CHECK(p && p->params.size() == 3 && !p->params[0].fixed && !p->params[1].fixed);
        a.open_analysis_file(path, false);
        a.select_run(1);
        CHECK(!failed() && !a.results_stale() && a.current_results_text() == copy);
        CHECK(a.analysis_ && a.analysis_->data.size() == 24 && a.analysis_->data[6].y == a.table_points().front().y);
    }

    // Drive the real controls without SDL or a GPU. Use the same pointer
    // press and release as a mouse click or a tap on the web canvas.
    void layout(float width, float height, float scale, bool derived = false) {
        display(width, height, scale);
        auto& io = ImGui::GetIO();
        a.open_example_named("michaelis-menten");
        if (derived) {
            a.xUnit_ = "uM";
            a.yUnit_ = "uM/min";
            a.set_enzyme("0.01", kin::TimeUnit::Minute);
        }
        auto frame = [&] {
            ImGui::NewFrame();
            a.frame();
            ImGui::Render();
        };
        auto active = [](std::string_view name) -> ImGuiWindow* {
            for (auto* w : ImGui::GetCurrentContext()->Windows)
                if (w->Active && std::string_view(w->Name).find(name) != std::string_view::npos) return w;
            return nullptr;
        };
        for (int i = 0; i < 4; ++i) frame();
        auto* footer = active("##fitFooter");
        CHECK(footer && footer->Pos.y > 0 && footer->Pos.y + footer->Size.y <= height);
        if (!footer) return;
        CHECK(!a.analysis_);
        io.AddMousePosEvent(footer->Pos.x + footer->Size.x / 2, footer->Pos.y + footer->Size.y / 2);
        frame();
        io.AddMouseButtonEvent(0, true);
        frame();
        io.AddMouseButtonEvent(0, false);
        for (int i = 0; i < 5; ++i) frame();
        CHECK(a.analysis_ && !a.results_stale());
        const auto* box = active("##predict");
        CHECK(box && box->Size.x >= 200 && box->Pos.x + box->Size.x <= width);
        if (!a.analysis_) return;

        // Capture the visible labels, with no tooltip or horizontal scrolling:
        // on a phone, then with room for the comparison as a table.
        for (const float w : {std::min(width, 390.0f), 1000.0f * scale}) {
            ImGui::NewFrame();
            ImGui::SetNextWindowPos({0, 0});
            ImGui::SetNextWindowSize({w, height});
            a.compareOpen_ = true;
            ImGui::Begin("Details");
            ImGui::LogToBuffer(0);
            a.draw_parameter_values(*a.analysis_);
            a.draw_comparison_section(*a.analysis_);
            const std::string labels = ImGui::GetCurrentContext()->LogBuffer.c_str();
            ImGui::LogFinish();
            ImGui::End();
            ImGui::Render();
            CHECK(labels.find("95% interval") != std::string::npos);
            if (derived) CHECK(labels.find("derived") != std::string::npos && labels.find("uM/min") != std::string::npos);
            for (const char* text : {"Copy results", "Use", "Shown", "P = "}) CHECK(labels.find(text) != std::string::npos);
            CHECK((labels.find("Constants") != std::string::npos) == (w > 390.0f));  // a column of the table
        }
    }

    // The Results tab's parts in a window of their own, for the text they show
    // and to work their controls as the keyboard does.
    struct ResultsWindow {
        App& a;
        float width;
        std::string text;

        void draw() {
            ImGui::NewFrame();
            ImGui::SetNextWindowPos({0, 0});
            ImGui::SetNextWindowSize({width, 2000});
            ImGui::Begin("Results text");
            ImGui::LogToBuffer(0);
            a.draw_results_summary(*a.analysis_);
            const auto choice = a.draw_comparison_section(*a.analysis_);
            a.draw_residuals_section(*a.analysis_);
            text = ImGui::GetCurrentContext()->LogBuffer.c_str();
            ImGui::LogFinish();
            ImGui::End();
            ImGui::Render();
            if (choice) a.use_compared(*choice);
        }
        bool has(const char* part) const { return text.find(part) != std::string::npos; }
        ImGuiID id(const char* label) const {
            return ImHashStr(label, 0, ImGui::FindWindowByName("Results text")->ID);
        }
        void press(ImGuiID item) {
            draw();
            ImGui::ActivateItemByID(item);
            for (int i = 0; i < 4; ++i) draw();  // and it stays as it was left
        }
        // Whether pointing somewhere in the window brings up a tooltip with this text.
        bool tooltip(const char* part) {
            auto& st = ImGui::GetStyle();
            st.HoverStationaryDelay = st.HoverDelayShort = st.HoverDelayNormal = 0.0f;
            const float line = ImGui::GetFrameHeight();
            for (float y = line * 0.5f; y < 900; y += line * 0.5f)
                for (float x = 30; x < width; x += 45) {
                    ImGui::GetIO().AddMousePosEvent(x, y);
                    draw();
                    draw();
                    if (has(part)) return true;
                }
            return false;
        }
    };

    // What the Results tab says without unfolding or pointing at anything,
    // and what its controls add.
    void results_text() {
        display(1400, 2000);
        const auto open = [&](const char* example) {
            a.open_example_named(example);
            if (a.pendingReplace_) a.resolve_replace(App::Decision::Discard);
            CHECK(a.request_fit());
        };
        ResultsWindow w{a, 1000, {}};
        open("michaelis-menten");
        w.draw();
        CHECK(w.has("Good fit") && w.has("R\xC2\xB2") && w.has("10 points"));
        CHECK(w.has("Michaelis-Menten fits best") && !w.has("Use"));  // folded, as nothing is to be done
        CHECK(!w.has("Marquardt") && !w.has("AICc") && !w.has("Runs test"));

        w.press(w.id("Details"));
        CHECK(a.detailsOpen_ && w.has("Marquardt") && w.has("AICc") && w.has("[S] range"));
        CHECK(w.has("Km") && w.has("2.71") && w.has("\xC2\xB1 0.14") && !w.has("2.713"));  // to its SD's digits
        w.press(w.id("Details"));
        CHECK(!a.detailsOpen_ && !w.has("Marquardt"));
        w.press(w.id("###residuals"));
        CHECK(w.has("Signs") && w.has("Runs test") && w.has("Sign test") && w.has("Far points"));
        w.press(w.id("###residuals"));
        CHECK(!w.has("Runs test"));

        open("outlier");
        w.press(w.id("###residuals"));
        CHECK(w.has("point 8, at least 2 SDs"));
        w.press(w.id("###residuals"));

        // Compare equations opens by itself when another equation is clearly
        // better, stays as it is put, and each analysis starts afresh.
        open("wrong-equation");
        w.width = 600;  // a list, whose buttons have plain IDs
        w.draw();
        CHECK(w.has("Hill (h > 0) fits best") && w.has("Use") && w.has("residual SD"));
        w.press(w.id("###compare"));
        CHECK(!w.has("Use"));
        w.press(w.id("###compare"));
        CHECK(w.has("Use") && a.model_ == M::MichaelisMenten);
        const int row = 0;
        w.press(ImHashStr("Use", 0, ImHashData(&row, sizeof row, ImGui::FindWindowByName("Results text")->ID)));
        CHECK(a.model_ == M::HillGt0 && w.has("Shown") && w.has("Use"));
        open("michaelis-menten");
        w.draw();
        CHECK(!w.has("Use"));

        // A test that finds no difference does not say that there is none, and
        // where P is an upper bound it says so.
        open("competitive");
        w.width = 1000;
        w.draw();
        CHECK(w.has("P \xE2\x89\xA4 1.0: Mixed inhibition not significantly better"));
        CHECK(w.tooltip("P is at most this") && w.has("F = "));
    }

    // With everything unfolded, no example shows a figure with more digits
    // than its data support, nor a calculated one with fewer than two. (The
    // data are shown as entered, and levels such as P < 0.05 as they are.)
    void figures() {
        display(1400, 2000);
        ResultsWindow w{a, 1300, {}};
        const std::regex number(R"([0-9]+(\.[0-9]+)?(e[-+][0-9]+)?)");
        const auto given = [&](double v) {
            for (double level : {0.0001, 0.0005, 0.001, 0.005, 0.01, 0.05, 0.2})
                if (v == level) return true;
            if (kin::fmt_g(v) == a.calcInput_) return true;
            for (const auto& p : a.analysis_->data)
                if (v == p.x || v == std::fabs(p.y)) return true;
            return std::find(a.analysis_->z.begin(), a.analysis_->z.end(), v) != a.analysis_->z.end();
        };
        const auto check = [&](const std::string& text, int most, std::string_view where) {
            for (std::sregex_iterator it(text.begin(), text.end(), number), end; it != end; ++it) {
                const std::string whole = it->str(), mantissa = whole.substr(0, whole.find('e'));
                std::string digits;
                for (char c : mantissa)
                    if (c != '.' && (c != '0' || !digits.empty())) digits += c;
                const bool decimal = mantissa.find('.') != std::string::npos;
                if (digits.empty()) continue;  // zero
                const bool enough = !decimal || digits.size() >= 2 || given(std::stod(whole));
                test::check(static_cast<int>(digits.size()) <= most && enough, whole.c_str(), __FILE__, __LINE__, std::string(where));
            }
        };
        int shown = 0;
        for (const auto& e : kin::examples()) {
            a.open_example_named(std::string(e.name));
            if (a.pendingReplace_) a.resolve_replace(App::Decision::Discard);
            if (!a.request_fit() || !a.analysis_) continue;
            a.detailsOpen_ = true;
            a.compareOpen_ = true;
            a.openResiduals_ = true;
            for (int i = 0; i < 3; ++i) w.draw();
            const int most = kin::data_digits(*a.analysis_) + 2;
            check(w.text, most, e.name);
            for (auto format : {kin::ReportFormat::Short, kin::ReportFormat::Medium, kin::ReportFormat::Long}) {
                a.report_.options.format = format;
                a.report_.options.layout = kin::ReportLayout::Text;
                const auto text = a.current_report_text(false);
                CHECK(!text.empty());
                check(text, most, e.name);
            }
            ++shown;
        }
        CHECK(shown > 20);
    }

    // The words for a line follow what its statistics are.
    void line_text() {
        display(1400, 2000);
        ResultsWindow w{a, 1000, {}};
        const auto fit = [&](std::vector<kin::Point> data) {
            a.set_table(std::move(data));
            CHECK(a.request_fit());
            w.draw();
        };
        a.set_model(M::Linear);
        // Not significantly different from 0, nor from 1: it is neither shown to be.
        fit({{1, 2}, {2, 0}, {3, 3}, {4, 1}, {5, 3}});
        w.press(w.id("Details"));
        for (const char* test : {"Slope against 0", "Slope against 1", "Intercept against 0"}) {
            const auto at = w.text.find(test);
            CHECK(at != std::string::npos);
            if (at == std::string::npos) continue;
            const auto said = w.text.find("difference, P = ", at);
            CHECK(said != std::string::npos && said - at < 60 && w.text.compare(said - 15, 15, "no significant ") == 0);
        }
        // Residuals of 1 and -1 at each X: their means have no signs.
        fit({{1, 1}, {1, 3}, {2, 3}, {2, 5}, {3, 5}, {3, 7}});
        CHECK(w.has("no signs to test") && !w.has("all zero"));
        CHECK(w.tooltip("than to their mean"));
        // R² is about a fixed intercept, not the mean.
        a.params_[0].fixed = true;
        a.params_[0].value = 0.0;
        a.mark_stale();
        CHECK(a.request_fit());
        CHECK(w.tooltip("than to the fixed intercept"));
        // The weights' mean is 1, so the SD keeps its unit.
        a.open_example_named("weights");
        if (a.pendingReplace_) a.resolve_replace(App::Decision::Discard);
        a.yUnit_ = "nM/min";
        CHECK(a.request_fit());
        w.draw();
        CHECK(w.has("Weighted residual SD 1.0 nM/min"));
    }

    void citation() {
        const auto open = [&](const char* example) {
            a.open_example_named(example);
            if (a.pendingReplace_) a.resolve_replace(App::Decision::Discard);
        };
        open("puromycin");
        const auto source = a.citation(0);
        CHECK(a.runs_.size() == 2 && source.find("Treloar") != std::string::npos && a.citation(1) == source);
        CHECK(!a.has_unsaved_changes() && a.tablePath_.empty());  // and Save data does not suggest the example's file
        // It is saved with the analysis, and read back.
        const auto path = dir / "cited.kinetics";
        CHECK(a.save_analysis(path));
        a.open_analysis_file(path, false);
        CHECK(!failed() && a.runs_.size() == 2 && a.citation(0) == source && a.citation(1) == source);
        // Another order, a blank row or half a pair leave the published data as they were.
        std::swap(a.rows_[0], a.rows_[2]);
        a.sort_table();
        a.rows_.insert(a.rows_.begin() + 1, DataRow{});
        a.rows_.push_back({"5", ""});
        a.mark_table_changed();
        CHECK(a.citation(0) == source);
        // Another value does not, until it is put back.
        const auto y = std::exchange(a.rows_[0].y, "1000");
        a.mark_table_changed();
        CHECK(a.citation(0).empty() && a.citation(1) == source);
        CHECK(a.save_analysis(dir / "edited.kinetics"));
        const auto edited = kin::parse_project(kin::read_text_file(dir / "edited.kinetics").value_or("")).project;
        CHECK(edited && edited->runs[0].citation.empty() && edited->runs[1].citation == source);
        a.rows_[0].y = y;
        a.mark_table_changed();
        CHECK(a.citation(0) == source);
        a.clear_table();
        CHECK(a.citation(0).empty() && a.notice_ && a.notice_->undo);
        if (!a.notice_) return;
        const auto undo = a.notice_->undo;
        undo();
        CHECK(a.citation(0) == source);
        // Nor does another concentration of what the runs differ in.
        a.runs_[1].level = "5";
        a.level_changed();
        CHECK(a.citation(1).empty());
        a.runs_[1].level.clear();
        CHECK(a.citation(1) == source);
        a.add_run();
        CHECK(a.citation(2).empty());
        // A corrected citation is a change to save.
        a.open_analysis_file(path, false);
        CHECK(!a.has_unsaved_changes());
        a.cite(0, source + " (corrected)");
        CHECK(a.has_unsaved_changes());
        // The same file read another way is still from there.
        open("gapdh");
        const auto gapdh = a.citation(0);
        CHECK(gapdh.find("Bell") != std::string::npos);
        a.reread_runs_file(false, kin::MissingValues::MinusOne);
        CHECK(a.citation(0) == gapdh && a.citation(4) == gapdh);
        // Simulated data have none. The link is drawn for the others.
        open("michaelis-menten");
        CHECK(a.citation(0).empty());
        display(1024, 640);
        const auto panel = [&] {
            ImGui::NewFrame();
            ImGui::SetNextWindowSize({500, 200});
            ImGui::Begin("Data panel");
            ImGui::LogToBuffer(0);
            a.draw_citation();
            const std::string text = ImGui::GetCurrentContext()->LogBuffer.c_str();
            ImGui::LogFinish();
            ImGui::End();
            ImGui::Render();
            return text;
        };
        CHECK(panel().find("Source") == std::string::npos);
        open("norris");
        auto& st = ImGui::GetStyle();
        st.HoverStationaryDelay = st.HoverDelayShort = st.HoverDelayNormal = 0.0f;
        std::string text = panel();
        CHECK(text.find("Source:") != std::string::npos);
        // Pointing at it says who, and first of all where a click goes.
        const auto pos = ImGui::FindWindowByName("Data panel")->DC.CursorStartPos;
        for (float x = 0; x < 300 && text.find("Opens ") == std::string::npos; x += 10) {
            ImGui::GetIO().AddMousePosEvent(pos.x + x, pos.y + 5);
            for (int i = 0; i < 3; ++i) text = panel();
        }
        const auto link = text.find("Opens https://www.itl.nist.gov/div898/strd/lls/data/Norris.shtml");
        CHECK(link != std::string::npos && text.find("Norris J, ") != std::string::npos && link < text.find("Norris J, "));
    }

    // Getting started covers the window at startup, and gets out of the way.
    void start_overlay() {
        display(1024, 640);
        auto& io = ImGui::GetIO();
        io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
        const auto frames = [&](int n) {
            for (int i = 0; i < n; ++i) {
                ImGui::NewFrame();
                a.frame();
                ImGui::Render();
            }
        };
        const auto press = [&](ImGuiKey key, ImGuiKey mod = ImGuiKey_None) {
            if (mod != ImGuiKey_None) io.AddKeyEvent(mod, true);
            io.AddKeyEvent(key, true);
            frames(2);
            io.AddKeyEvent(key, false);
            if (mod != ImGuiKey_None) io.AddKeyEvent(mod, false);
            frames(3);
        };
        const auto reopen = [&] {
            a.show_window("start");
            frames(3);
            CHECK(a.startOpen_);
        };
        frames(3);
        CHECK(a.startOpen_);
        press(ImGuiKey_Escape);
        CHECK(!a.startOpen_);

        // A shortcut works through it, and closes it. The cursor goes where
        // the shortcut puts it.
        const auto typing = [&] { return ImGui::GetInputTextState(ImGui::GetActiveID()) != nullptr; };
        reopen();
        press(ImGuiKey_F5);
        CHECK(!a.startOpen_ && a.showEmptyHint_ && typing());
        press(ImGuiKey_Escape);
        CHECK(!typing());
        reopen();
        press(ImGuiKey_D, ImGuiMod_Alt);
        CHECK(!a.startOpen_ && typing());
        press(ImGuiKey_Escape);
        reopen();
        press(ImGuiKey_H, ImGuiMod_Alt);
        CHECK(!a.startOpen_ && a.showHelp_);
        a.showHelp_ = false;
        // Enter chooses Enter data, with the cursor in the first cell.
        reopen();
        press(ImGuiKey_Enter);
        CHECK(!a.startOpen_ && typing());
        press(ImGuiKey_Escape);
        // A click beside it closes it and does nothing else.
        reopen();
        io.AddMousePosEvent(5, 5);
        frames(1);
        io.AddMouseButtonEvent(0, true);
        frames(1);
        io.AddMouseButtonEvent(0, false);
        frames(3);
        CHECK(!a.startOpen_ && !ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopup));
        // Closing the program asks about unsaved changes in its place. A
        // shortcut then does not answer for the user, or leave it unanswered.
        a.set_table({{1, 2}, {2, 3}});
        reopen();
        CHECK(!a.request_quit() && a.pendingReplace_);
        frames(1);
        press(ImGuiKey_F1);
        const auto* asked = ImGui::GetTopMostPopupModal();
        CHECK(a.pendingReplace_ && !a.showHelp_ && asked && std::string_view(asked->Name).starts_with("Unsaved changes"));
        press(ImGuiKey_Escape);
        CHECK(!a.pendingReplace_ && !a.startOpen_ && !ImGui::GetTopMostPopupModal());
        a.clear_table();
        frames(2);

        // Its own controls take clicks: Tab goes round them to find where they are.
        const auto click_item = [&](const char* label) {
            const auto* overlay = ImGui::GetTopMostPopupModal();
            CHECK(overlay != nullptr);
            if (!overlay) return;
            const ImGuiID id = ImHashStr(label, 0, overlay->ID);
            std::optional<ImVec2> at;
            for (int i = 0; i < 12 && !at; ++i) {
                press(ImGuiKey_Tab);
                if (ImGui::GetCurrentContext()->NavId != id) continue;
                const auto r = ImGui::WindowRectRelToAbs(const_cast<ImGuiWindow*>(overlay), overlay->NavRectRel[0]);
                at = r.GetCenter();
            }
            CHECK(at.has_value());
            if (!at) return;
            io.AddMousePosEvent(at->x, at->y);
            io.AddMouseButtonEvent(0, true);
            frames(2);
            io.AddMouseButtonEvent(0, false);
            frames(3);
        };
        reopen();
        click_item("Show at startup");
        CHECK(a.startOpen_ && !a.startAtLaunch_);
        click_item("Show at startup");
        CHECK(a.startOpen_ && a.startAtLaunch_);
        click_item("Try an example");
        CHECK(!a.startOpen_ && a.have_data());
        a.new_analysis();
        frames(2);
        CHECK(!a.have_data() && !a.startOpen_);

        // Data arriving another way close it; asked for with data, it stays.
        reopen();
        a.open_example_named("michaelis-menten");
        frames(3);
        CHECK(!a.startOpen_ && a.have_data());
        reopen();
        press(ImGuiKey_Escape);
        CHECK(!a.startOpen_ && a.have_data());
    }

    enum class NoOverlay { Data, SwitchedOff, ViewAsked };
    void no_overlay(NoOverlay why) {
        display(1024, 640);
        if (why == NoOverlay::Data) a.open_example_named("michaelis-menten");
        else if (why == NoOverlay::SwitchedOff) a.startAtLaunch_ = false;
        else a.show_window("fit-options");
        for (int i = 0; i < 4; ++i) {
            ImGui::NewFrame();
            a.frame();
            ImGui::Render();
        }
        CHECK(!a.startOpen_);
    }

    void missing_level() {
        a.open_example_named("competitive");
        a.set_model(M::Competitive);
        a.request_fit();
        CHECK(a.joint_ && a.analysis_ && a.analysis_->fit.n == 24);
        const auto path = dir / "joint.kinetics";
        a.save_analysis(path);
        const auto saved = kin::read_text_file(path);
        CHECK(saved.has_value());
        if (!saved) return;
        auto project = kin::parse_project(*saved).project;
        CHECK(project && project->runs.size() == 4);
        if (!project || project->runs.size() != 4) return;
        project->runs[2].level.reset();  // simulate a file saved with stale fitted flags
        CHECK(kin::write_text_file(path, kin::format_project(*project), false));
        a.open_analysis_file(path, false);
        CHECK(failed());
        CHECK(!a.any_results() && !a.joint_);
        a.request_fit();
        CHECK(failed());
        const auto output = dir / "results.txt";
        a.set_report_file(output);
        a.write_current_report();
        CHECK(!fs::exists(output));
        a.runs_[2].level = "5";
        a.level_changed();
        a.request_fit();
        CHECK(a.joint_ && a.analysis_ && a.analysis_->fit.n == 24);
        a.write_current_report();
        CHECK(!failed() && fs::exists(output));
    }

    void stale() {
        a.open_example_named("kcat");
        a.fit_all_runs();
        a.set_model(M::HillGt0);
        a.request_fit();
        CHECK(!a.results_stale() && a.run_stale(1) && a.run_stale(2));
        const auto path = dir / "changed.kinetics";
        a.save_analysis(path);
        CHECK(a.current_report_text(false).empty());
        a.open_analysis_file(path, false);
        CHECK(a.run_analysis(0) && !a.run_analysis(1) && !a.run_analysis(2));
        CHECK(a.run_analysis(0) && a.run_analysis(0)->model() == M::HillGt0);
    }

    void failed_fit() {
        a.open_example_named("michaelis-menten");
        a.request_fit();
        const auto path = dir / "report.txt";
        a.set_report_file(path);
        a.write_current_report();
        const auto before = kin::read_text_file(path);
        CHECK(before && !before->empty());
        a.set_weighting(kin::Weighting::ReplicateSd);
        a.request_fit();
        CHECK(failed() && a.current_results_text().empty());
        a.write_current_report();
        CHECK(failed() && kin::read_text_file(path) == before);
    }

    void precision() {
        a.open_example_named("michaelis-menten");
        a.xUnit_ = "uM";
        a.yUnit_ = "uM/min";
        a.params_[0].max = 123.456789012345;
        a.set_weighting(kin::Weighting::InverseY);
        CHECK(a.request_fit());
        if (!a.analysis_) return;
        const auto text = a.current_results_text();
        CHECK(text.find("Fit status\tConverged") != std::string::npos);
        CHECK(text.find("Weighting\t1/Y\n") != std::string::npos);
        CHECK(text.find("95% lower\t95% upper\tLower bound\tUpper bound") != std::string::npos);
        const auto pos = text.find("\nKm\t");
        CHECK(pos != std::string::npos);
        if (pos == std::string::npos) return;
        auto end = text.find('\n', pos + 1);
        std::istringstream row(text.substr(pos + 1, end - pos - 1));
        std::vector<std::string> fields;
        for (std::string cell; std::getline(row, cell, '\t');) fields.push_back(cell);
        CHECK(fields.size() == 10);
        if (fields.size() != 10) return;
        const auto km = a.analysis_->parameter_rows().front();
        CHECK(std::stod(fields[1]) == km.value && std::stod(fields[2]) == km.sd && fields[4] == "uM");
        CHECK(std::stod(fields[5]) == km.lo && std::stod(fields[6]) == km.hi);
        CHECK(std::stod(fields[7]) == a.params_[0].min && std::stod(fields[8]) == a.params_[0].max);
        a.runs_[0].name = "Control, \"A\"";
        const auto path = dir / "precision.csv";
        CHECK(a.export_results(path));
        const auto csv = kin::read_text_file(path);
        CHECK(csv && csv->find("Km," + fields[1] + "," + fields[2]) != std::string::npos);
        CHECK(csv && csv->find(",1,\"Control, \"\"A\"\"\",") != std::string::npos);
        a.mark_stale();
        CHECK(!a.export_results(path) && kin::read_text_file(path) == csv);
    }

    void close_observations() {
        a.set_model(M::Linear);
        const double x = std::nextafter(0.1, 1.0);
        const double y = std::nextafter(1.23456, 2.0);
        a.read_into_run("control", {{0.1, 1.23456}, {x, y}, {1, 2}, {2, 3}, {3, 4}});
        CHECK(a.request_fit());
        const auto path = dir / "observations.csv";
        CHECK(a.export_results(path));
        std::istringstream input(kin::read_text_file(path).value_or(""));
        std::string line;
        while (std::getline(input, line) && !line.starts_with("Point,")) {}
        for (const auto& point : a.table_points()) {
            CHECK(static_cast<bool>(std::getline(input, line)));
            std::istringstream row(line);
            std::string cell;
            std::getline(row, cell, ',');
            std::getline(row, cell, ',');
            CHECK(std::stod(cell) == point.x);
            std::getline(row, cell, ',');
            CHECK(std::stod(cell) == point.y);
        }
    }

    void exact_line() {
        a.set_model(M::Linear);
        a.apply_pasted_text("X,Y\n100000000,1\n100000001,3\n100000002,5\n100000003,7\n100000004,9\n100000005,11\n");
        CHECK(a.request_fit());
        const auto copy = a.current_results_text();
        CHECK(copy.find("Intercept\t-199999999\t0") != std::string::npos);
        CHECK(copy.find("6\t100000005\t11\t11\t0") != std::string::npos);
        a.mark_stale();
        CHECK(a.current_results_text().empty());
    }

    void unfinished() {
        a.open_example_named("michaelis-menten");
        a.maxIterations_ = 1;
        a.mark_stale();
        CHECK(!a.request_fit());
        CHECK(a.analysis_ && a.analysis_->fit.status != kin::FitStatus::Converged);
        CHECK(a.current_report_text(false).empty());
        CHECK(!a.fit_all_runs() && failed());
        const auto output = dir / "unfinished.txt";
        a.set_report_file(output);
        a.write_current_report();
        CHECK(failed() && !fs::exists(output));
        const auto draft = dir / "unfinished.kinetics";
        a.save_analysis(draft);
        a.open_analysis_file(draft, false);
        CHECK(!failed() && !a.any_results() && a.run_point_count(0) == 10);
    }

    void import() {
        const auto path = dir / "runs.csv";
        CHECK(kin::write_text_file(path, "X,A,B\n0,-2,-3\n1,-1,-1\n2,0,1\n3,1,3\n4,2,5\n5,3,7\n6,4,9\n", false));
        a.import_data_file(path, false);
        CHECK(a.runs_.size() == 2);
        if (a.runs_.size() != 2) return;
        CHECK(a.run_point_count(0) == 7 && a.run_point_count(1) == 7);
        a.export_runs(path);
        a.import_runs_file(path, false);
        CHECK(a.runs_.size() == 2);
        if (a.runs_.size() != 2) return;
        CHECK(a.run_point_count(0) == 7 && a.run_point_count(1) == 7);
        CHECK(a.table_points().size() == 7 && a.table_points()[1].y == -1);
        for (auto missing : {kin::MissingValues::MinusOne, kin::MissingValues::Negative, kin::MissingValues::Blanks}) {
            a.reread_runs_file(false, missing);
            const int n = missing == kin::MissingValues::Negative ? 5 : missing == kin::MissingValues::MinusOne ? 6 : 7;
            CHECK(a.runs_.size() == 2 && a.run_point_count(0) == n && a.run_point_count(1) == n);
        }
        CHECK(kin::write_text_file(path, "X,Y\n1,1\n2,4.4805?\n3,4\n", false));
        a.import_data_file(path, false);
        CHECK(failed() && a.notice_->text.find("row 3, column 2") != std::string::npos);
        CHECK(a.run_point_count(0) == 7);
        a.import_runs_file(path, false);
        CHECK(failed() && a.run_point_count(0) == 7);
    }

    void paste() {
        a.apply_pasted_text("X\tY\n1\t-1\n2\t0\n");
        CHECK(a.table_points().size() == 2 && a.table_points().front().y == -1);
        a.apply_pasted_text("X,A,B\n1,2,3\n2,4,6?\n");
        CHECK(failed() && a.notice_->text.find("row 3, column 3") != std::string::npos);
        CHECK(!a.pendingReplace_ && a.runs_.size() == 1 && a.run_point_count(0) == 2);
        a.apply_pasted_text("X\tA\tB\n1\t-1\t-3\n2\t0\tNA\n3\t1\t2\n");
        CHECK(a.openReplace_ && a.pendingReplace_);
        CHECK(a.runs_.size() == 1 && a.run_point_count(0) == 2);
        CHECK(a.replaceDetails_.find("B   2 complete, 1 missing") != std::string::npos);
        if (!a.pendingReplace_) return;
        a.resolve_replace(App::Decision::Discard);
        CHECK(a.runs_.size() == 2 && a.run_point_count(0) == 3 && a.run_point_count(1) == 2);
        CHECK(a.runs_.size() == 2 && a.runs_[1].name == "B" && a.runs_[1].rows.front().y == "-3");
    }

    void invalid_cell() {
        a.open_example_named("michaelis-menten");
        a.rows_[0].y = "2.8?";
        a.mark_table_changed();
        const auto path = dir / "draft.kinetics";
        CHECK(kin::write_text_file(path, "previous", false));
        a.save_analysis(path);
        CHECK(failed() && kin::read_text_file(path) == "previous");
        a.request_fit();
        CHECK(failed() && !a.any_results());
        a.export_runs(path);
        CHECK(failed() && kin::read_text_file(path) == "previous");
        a.save_table(path);
        CHECK(failed() && kin::read_text_file(path) == "previous");
        CHECK(a.nextCell_.has_value());
        a.apply_pasted_text("X,Y\n1,1\n2,2\n3,3\n4,4\n5,5\n");
        a.set_model(M::Linear);
        CHECK(a.request_fit());
        a.add_run();
        a.rows_[0].x = "1?";
        a.mark_table_changed();
        CHECK(!a.fit_all_runs());
        CHECK(a.current_report_text(false).empty());
        a.set_report_file(path);
        a.write_current_report();
        CHECK(failed() && kin::read_text_file(path) == "previous");
    }

    void save_reopen() {
        const auto file = dir / "same.kinetics";
        CHECK(a.open_example_named("kcat"));
        CHECK(a.save_analysis(file));
        a.rows_[0].y = "1234";
        a.mark_table_changed();
        a.open_analysis_file(dir / "." / "same.kinetics");
        CHECK(bool(a.pendingReplace_));
        a.resolve_replace(App::Decision::Save);
        CHECK(!failed() && !a.has_unsaved_changes() && a.rows_[0].y == "1234");
        CHECK(kin::read_text_file(file)->find("1234") != std::string::npos);
        a.rows_[0].y = "2345";
        a.mark_table_changed();
        a.open_analysis_file(file);
        a.resolve_replace(App::Decision::Cancel);
        CHECK(a.rows_[0].y == "2345" && a.has_unsaved_changes());
        a.open_analysis_file(file);
        a.resolve_replace(App::Decision::Discard);
        CHECK(a.rows_[0].y == "1234" && !a.has_unsaved_changes());
    }

    void late_report() {
        CHECK(a.open_example_named("michaelis-menten"));
        CHECK(a.request_fit());
        const auto file = dir / "report.txt";
        a.set_report_file(file);
        const auto n = a.report_.nextNumber;
        CHECK(kin::write_text_file(file, "Other document", false));
        a.write_report();
        CHECK(failed() && a.report_.nextNumber == n);
        CHECK(kin::read_text_file(file) == "Other document");
        a.set_report_file(file);
        a.write_report();
        CHECK(failed() && kin::read_text_file(file) == "Other document");
        a.report_.newFile = true;
        a.write_report();
        CHECK(!failed() && a.report_.nextNumber == n + 1);
        CHECK(kin::read_text_file(file)->find("RESULTS") != std::string::npos);
    }

    void classic_validation() {
        a.set_model(M::Linear);
        a.set_table({{1,2},{2,4},{3,6},{4,8},{5,10}});
        a.rows_.insert(a.rows_.begin()+1, {"2.22","bad"});
        a.mark_table_changed();
        CHECK(!a.request_fit() && !a.prepare_for_classic());
        CHECK(failed() && a.rows_[1].y == "bad");
        CHECK(a.current_results_text().empty() && a.current_report_text(false).empty());
        a.rows_[1].y = "4.44";
        a.mark_table_changed();
        CHECK(a.prepare_for_classic() && a.request_fit());
    }

    void run_metadata() {
        const auto file = dir / "levels.csv";
        a.import_text("X,A,B\n1,4,5\n2,6,7\n3,8,9\n4,10,11\n", {}, false, false);
        if (a.runs_.size() != 2) { CHECK(false); return; }
        a.runs_[0].name = "Control, \"intact\"";
        a.runs_[1].name = "Mutant 1";
        a.runs_[0].level = a.runs_[1].level = "10";
        a.levelName_ = "[I] (uM)";
        a.rows_.insert(a.rows_.begin()+1, {"", "23"});
        a.mark_table_changed();
        a.export_runs(file);
        CHECK(failed() && !fs::exists(file) && a.rows_[1].y == "23");
        a.rows_.erase(a.rows_.begin()+1);
        a.mark_table_changed();
        a.export_runs(file);
        CHECK(!failed());
        a.import_runs_file(file, false);
        CHECK(!failed() && a.runs_.size() == 2);
        CHECK(a.runs_[0].name == "Control, \"intact\"" && a.runs_[1].name == "Mutant 1");
        CHECK(a.runs_[0].level == "10" && a.runs_[1].level == "10");
        CHECK(a.levelName_ == "[I] (uM)");
        a.delete_run(1);
        a.export_runs(file);
        a.add_run();
        a.runs_[1].name = "Kept";
        a.select_run(0);
        a.runs_[0].name = "changed";
        a.import_data_file(file, false);
        CHECK(a.runs_.size() == 2 && a.runs_[1].name == "Kept");
        CHECK(a.runs_[0].name == "Control, \"intact\"" && a.runs_[0].level == "10");
    }

    void failed_reopen() {
        const auto path = dir / "partial.kinetics";
        a.open_analysis_text("Kinetics analysis\nequation=k\nrun=A\nfitted=1\n1,8\n"
                             "run=B\nfitted=1\n1,2\n2,4\n3,6\n4,8\n", path, false);
        CHECK(failed() && !a.runs_[0].error.empty() && a.run_analysis(1));
        CHECK(!a.report_problem().empty() && a.save_analysis(path));
        a.open_analysis_file(path, false);
        CHECK(failed() && !a.runs_[0].error.empty() && a.current_report_text(false).empty());
        a.set_table({{1,2},{2,4},{3,6},{4,8}});
        CHECK(a.request_fit() && a.report_problem().empty());
    }

    void assay_validation() {
        CHECK(a.open_example_named("kcat"));
        CHECK(a.request_fit());
        const auto path = dir / "assay.kinetics";
        for (auto* field : {&a.enzymeText_, &a.assaySubstrateText_, &a.assayKmText_}) {
            const auto original = *field;
            for (const char* bad : {"-1", "oops"}) {
                *field = bad;
                a.enzyme_changed();
                CHECK(a.current_results_text().empty() && !a.report_problem().empty());
                CHECK(!a.request_fit() && !a.fit_all_runs());
                CHECK(!a.save_analysis(path));
            }
            *field = original;
            a.enzyme_changed();
            CHECK(a.request_fit());
        }
        CHECK(a.save_analysis(path));
    }

    void fixed_verdict() {
        a.set_model(M::MichaelisMenten);
        a.set_table({{1,1},{2,2},{3,3},{4,4},{5,5}});
        a.params_[0].fixed = a.params_[1].fixed = true;
        a.params_[0].value = 1;
        a.params_[1].value = 0;
        CHECK(a.request_fit());
        const auto verdict = a.current_verdict();
        CHECK(!verdict.empty() && verdict.front().headline.find("Fixed curve") != std::string::npos);
        const auto text = a.current_report_text(false);
        CHECK(text.find("Fixed curve") != std::string::npos && text.find("inf to inf") == std::string::npos);
    }

    void classic_print() {
        CHECK(a.open_example_named("michaelis-menten"));
        auto session = make_classic_session(a);
        a.maxIterations_ = 1;
        CHECK(!a.request_fit());
        CHECK(session->result() && !session->printable_result());
        a.maxIterations_ = 200;
        CHECK(a.request_fit() && session->printable_result());
        a.mark_stale();
        CHECK(!session->printable_result());
    }

    void source_ids() {
        a.set_model(M::Linear);
        a.import_text("S=4\n# 1 2 3 4\n42 2 4 6 8\n77 3 5 7 9\n#\n", {}, false, false);
        CHECK(a.fit_all_runs());
        const auto check = [&] {
            const auto text = a.current_report_text(false);
            CHECK(text.find("run #42 of the imported file") != std::string::npos);
            CHECK(text.find("run #77 of the imported file") != std::string::npos);
        };
        check();
        const auto path = dir / "records.kinetics";
        CHECK(a.save_analysis(path));
        a.open_analysis_file(path, false);
        check();
        a.export_runs(dir / "records.csv");
        a.import_runs_file(dir / "records.csv", false);
        CHECK(a.fit_all_runs());
        check();
        CHECK(a.run_label(0) == "Run 42" && a.run_label(1) == "Run 77");
        a.select_run(1);
        CHECK(a.current_results_text().find("Run 77") != std::string::npos);
        a.clear_table();
        CHECK(!a.runs_[1].sourceNumber);
        auto undo = std::move(a.notice_->undo);
        undo();
        CHECK(a.runs_[1].sourceNumber == 77);
        check();
    }
};

TEST_CASE(app_save_reopen, "app: saving before reopening reads the updated file even through an alias") {
    AppTest{}.save_reopen();
}
TEST_CASE(app_late_report, "app: a file appearing after report selection survives the write") {
    AppTest{}.late_report();
}
TEST_CASE(app_classic_validation, "app: classic mode rejects the same malformed pair as the modern grid") {
    AppTest{}.classic_validation();
}
TEST_CASE(app_run_metadata, "app: export preserves quoted names and duplicate levels and warns before losing partial pairs") {
    AppTest{}.run_metadata();
}
TEST_CASE(app_failed_reopen, "app: a failed automatic refit remains visible after save and reopen") {
    AppTest{}.failed_reopen();
}
TEST_CASE(app_assay_validation, "app: invalid assay fields block fits reports and saving") {
    AppTest{}.assay_validation();
}
TEST_CASE(app_fixed_verdict, "app: an all-fixed zero curve gets no precision claim or infinite range") {
    AppTest{}.fixed_verdict();
}
TEST_CASE(app_classic_print, "app: classic manual and automatic printing require a current converged analysis") {
    AppTest{}.classic_print();
}
TEST_CASE(app_source_ids, "app: the reported source number survives project and CSV round trips") {
    AppTest{}.source_ids();
}

TEST_CASE(app_advice, "app: a single large residual, a pattern and limited range give different advice") {
    AppTest{}.advice();
}
TEST_CASE(app_point_source, "app: a joint residual leads to the local row, including gaps") { AppTest{}.joint_point(); }
TEST_CASE(app_contrast, "app: answer, verdict and link contrast in every theme and style") { AppTest{}.contrast(); }
TEST_CASE(app_keyboard, "app: a focused text link activates once on Enter") { AppTest{}.keyboard_links(); }
TEST_CASE(app_controls, "app: controls answer the mouse and keyboard drawn here and by ImGui") { AppTest{}.controls(); }
TEST_CASE(app_worked_example, "app: the documented CSV example refits on reopening") { AppTest{}.worked_example(); }
TEST_CASE(app_compare_runs, "app: compare and copy turnover, SDs, units and missing results across runs") {
    AppTest{}.compare_runs();
}
TEST_CASE(app_adopted_enzyme, "app: tight binding follows the enzyme field after adoption and reopen") {
    AppTest{}.adopted_enzyme();
}
TEST_CASE(app_replace_assay, "app: only whole-table replacement starts a fresh assay") { AppTest{}.replacement_assay(); }
TEST_CASE(app_classic_pairs, "app: edits in the classic grid preserve doubles and partial rows") {
    AppTest{}.classic_pairs();
}
TEST_CASE(app_classic_mouse, "app: the classic menus, dialogs, grid, lists and plots answer clicks") {
    AppTest{}.classic_mouse();
}
TEST_CASE(app_report_columns, "app: mismatched short reports leave the file and counter unchanged") {
    AppTest{}.report_columns();
}
TEST_CASE(app_derived_limits, "app: a Vmax cap suppresses kcat intervals in results and reports") {
    AppTest{}.derived_limits();
}
TEST_CASE(app_centred_line, "app: Calculate, inverse, fitted points and graph agree for translated X") {
    AppTest{}.centred_line();
}
TEST_CASE(app_weighted_residuals, "app: weighted residual flags agree with verdict, report and export") {
    AppTest{}.weighted_residuals();
}
TEST_CASE(app_limit, "app: a user limit cannot establish a mechanism") { AppTest{}.bounded(); }
TEST_CASE(app_activity, "app: a fixed initial activity survives fitting and reopening") { AppTest{}.activity(); }
TEST_CASE(app_fresh, "app: new analyses cannot inherit turnover from another experiment") { AppTest{}.fresh_assay(); }
TEST_CASE(app_project, "app: invalid settings leave the open analysis intact") { AppTest{}.rejected_project(); }
TEST_CASE(app_edits, "app: settings alone protect an otherwise unchanged example") { AppTest{}.changed_example(); }
TEST_CASE(app_close, "app: cancellation protects a new sheet and a clean close is immediate") { AppTest{}.close_sheet(); }
TEST_CASE(app_save_close, "app: closing after a save requires a successful write") { AppTest{}.save_on_close(); }
TEST_CASE(app_reread, "app: rereading a table protects fits, entered levels and import options") { AppTest{}.reread(); }
TEST_CASE(app_rival, "app: equal fit summaries still compare the selected run") { AppTest{}.rival(); }
TEST_CASE(app_adopt_save, "app: chosen rival, levels and copied results survive reopening") {
    AppTest{}.adopt_and_save();
}
TEST_CASE(app_layout, "app: fit, interval, Calculate and rival actions on short and narrow screens") {
    AppTest{}.layout(1024, 640, 1.0f);
    AppTest{}.layout(1024, 640, 1.5f);
    AppTest{}.layout(390, 844, 1.0f);
    AppTest{}.layout(1280, 720, 1.0f, true);
}
TEST_CASE(app_figures, "app: no example shows more digits than its data support") { AppTest{}.figures(); }
TEST_CASE(app_results_text, "app: Results shows the outcome, and Details the rest") { AppTest{}.results_text(); }
TEST_CASE(app_line_text, "app: the words for a line claim no more than its statistics") { AppTest{}.line_text(); }
TEST_CASE(app_citation, "app: a citation follows the published data and no others") { AppTest{}.citation(); }
TEST_CASE(app_start, "app: Getting started opens over an empty program and never blocks it") {
    AppTest{}.start_overlay();
    for (auto why : {AppTest::NoOverlay::Data, AppTest::NoOverlay::SwitchedOff, AppTest::NoOverlay::ViewAsked})
        AppTest{}.no_overlay(why);
}
TEST_CASE(app_joint, "app: reopening and fitting both reject a missing level") { AppTest{}.missing_level(); }
TEST_CASE(app_stale, "app: stale fits are neither reported nor recreated on open") { AppTest{}.stale(); }
TEST_CASE(app_failed, "app: a failed refit leaves the report untouched") { AppTest{}.failed_fit(); }
TEST_CASE(app_unfinished, "app: unfinished fits cannot be reported or saved as fitted") { AppTest{}.unfinished(); }
TEST_CASE(app_precision, "app: copied estimates preserve intervals, bounds and settings") { AppTest{}.precision(); }
TEST_CASE(app_close_observations, "app: CSV keeps observations one floating-point step apart") {
    AppTest{}.close_observations();
}
TEST_CASE(app_exact_line, "app: an exact fitted coefficient has a numeric zero SD") {
    AppTest{}.exact_line();
}
TEST_CASE(app_import, "app: signed CSV round trip and malformed input") { AppTest{}.import(); }
TEST_CASE(app_paste, "app: a wide paste offers all columns before replacing existing data") { AppTest{}.paste(); }
TEST_CASE(app_invalid, "app: invalid cells cannot be silently fitted or saved") { AppTest{}.invalid_cell(); }
}  // namespace app
