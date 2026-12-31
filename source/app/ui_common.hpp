#pragma once
// Small helpers shared by the UI files.

#include <imgui.h>

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <initializer_list>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <vector>

#include "app/theme.hpp"
#include "app/widgets.hpp"

namespace app {

// Opacity of results that are out of date (the data or settings changed).
inline constexpr float kStaleAlpha = 0.45f;

enum class CellState { Blank, Number, Invalid };

// A table cell's text: blank (spaces and tabs only), a finite number (out is
// set only then), or anything else, including inf and nan. strtod reads it in
// the C locale, which the program never changes.
inline CellState parse_cell(const std::string& s, double& out) {
    size_t b = s.find_first_not_of(" \t");
    if (b == std::string::npos) return CellState::Blank;
    const size_t e = s.find_last_not_of(" \t");
    const std::string t = s.substr(b, e - b + 1);
    char* end = nullptr;
    const double v = std::strtod(t.c_str(), &end);
    if (end == t.c_str() || *end != '\0' || !std::isfinite(v)) return CellState::Invalid;
    out = v;
    return CellState::Number;
}

// Keep user-provided names and units in a single spreadsheet cell.
inline void append_row(std::string& text, char separator, const std::vector<std::string>& fields) {
    for (size_t i = 0; i < fields.size(); ++i) {
        if (i) text += separator;
        const auto& field = fields[i];
        if (field.find(separator) == std::string::npos && field.find_first_of("\"\n\r") == std::string::npos)
            text += field;
        else {
            text += '"';
            for (char c : field) {
                if (c == '"') text += '"';
                text += c;
            }
            text += '"';
        }
    }
    text += '\n';
}

// The shortest text, from 10 significant digits up, that reads back as the
// same double, so that a table cell keeps a value read from a file exactly.
inline std::string number_text(double v) {
    if (!std::isfinite(v)) return {};
    char buf[48];
    for (int digits = 10; digits <= 17; ++digits) {
        std::snprintf(buf, sizeof buf, "%.*g", digits, v);
        if (std::strtod(buf, nullptr) == v) break;
    }
    return buf;
}

// A path from UTF-8 text (SDL's dialogs, the command line). Constructing one
// from a std::string would read it in the ANSI code page on Windows.
inline std::filesystem::path path_from_utf8(const std::string& s) {
    return std::filesystem::path(std::u8string(reinterpret_cast<const char8_t*>(s.data()), s.size()));
}

// A path as UTF-8 text, for the screen, the settings and SDL. (path::string()
// is in the ANSI code page on Windows, and throws for a character outside it.)
inline std::string path_to_utf8(const std::filesystem::path& p) {
    const auto u = p.u8string();
    return std::string(reinterpret_cast<const char*>(u.data()), u.size());
}

// A tooltip for the last item that wraps long text.
inline void item_tooltip(const char* text) {
    if (ImGui::BeginItemTooltip()) {
        ImGui::PushTextWrapPos(ImGui::GetFontSize() * 30.0f);
        ImGui::TextUnformatted(text);
        ImGui::PopTextWrapPos();
        ImGui::EndTooltip();
    }
}

inline void item_tooltip(const std::string& text) { item_tooltip(text.c_str()); }

// After an item that may be greyed out: while it is, a tooltip saying why.
// (ImGui's tooltips show over disabled items too.)
inline void why_disabled(bool enabled, const char* why) {
    if (!enabled) ImGui::SetItemTooltip("%s", why);
}

// A short warning in amber, wrapped to the available width, with any
// explanation in a tooltip.
inline void warning_text(const char* text, const std::string& tooltip) {
    ImGui::PushStyleColor(ImGuiCol_Text, palette().warning);
    ImGui::TextWrapped("%s", text);
    ImGui::PopStyleColor();
    if (!tooltip.empty()) item_tooltip(tooltip);
}

inline void no_results_text() { ImGui::TextDisabled("No results yet: press Fit (F5)."); }

// A label before the next widget, which then takes a "##id" label (ImGui
// draws labels after widgets, which reverses the reading order).
inline void field_label(const char* label) {
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(label);
    ImGui::SameLine();
}

inline void field_label(const std::string& label) { field_label(label.c_str()); }

// A drop-down list. In the styles with cards its arrow is a light chevron
// inside the field rather than ImGui's square button.
inline bool begin_combo(const char* id, const char* preview, ImGuiComboFlags flags = 0) {
    if (!style_cards()) return ImGui::BeginCombo(id, preview, flags);
    // The field's place, before the list (if it opens) becomes the window.
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float w = ImGui::CalcItemWidth(), h = ImGui::GetFrameHeight();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImU32 ink = ImGui::GetColorU32(ImGuiCol_TextDisabled);
    const bool native = style_native();
    if (native) {
        // The surface of a button, as a list that cannot be typed in has;
        // ImGui's own frame is then left clear.
        draw_button_face(dl, p, ImVec2(p.x + w, p.y + h),
                         ImGui::IsMouseHoveringRect(p, ImVec2(p.x + w, p.y + h)) && ImGui::IsWindowHovered(), false);
        const ImVec4 none(0.0f, 0.0f, 0.0f, 0.0f);
        for (int c : {ImGuiCol_FrameBg, ImGuiCol_FrameBgHovered, ImGuiCol_Border}) ImGui::PushStyleColor(c, none);
    }
    const bool open = ImGui::BeginCombo(id, preview, flags | ImGuiComboFlags_NoArrowButton);
    if (native) ImGui::PopStyleColor(3);
    const float r = h * 0.14f;
    const ImVec2 c(p.x + w - h * 0.55f, p.y + h * 0.5f);
    dl->AddLine(ImVec2(c.x - r, c.y - r * 0.5f), ImVec2(c.x, c.y + r * 0.5f), ink, 1.6f);
    dl->AddLine(ImVec2(c.x, c.y + r * 0.5f), ImVec2(c.x + r, c.y - r * 0.5f), ink, 1.6f);
    return open;
}

// The plot marker stays bright even when the answer needs darker ink.
inline ImVec4 prediction_marker_colour() { return ImVec4(0.93f, 0.49f, 0.13f, 1.0f); }

// A section title, with some space above it unless it
// starts its panel. Space and type set sections apart, not lines.
inline void section_heading(const char* title, bool first = false) {
    if (!first) ImGui::Dummy(ImVec2(0.0f, ImGui::GetFontSize() * 0.5f));
    push_text(TextStyle::Strong);
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(title);
    ImGui::PopFont();
}

inline void section_heading(const std::string& title, bool first = false) { section_heading(title.c_str(), first); }

// A section heading that folds: the title after a large arrow, underlined
// across the panel so that it reads as a heading. A click on the arrow or
// the title folds or unfolds the section (`open`). Returns true when
// clicked. Leave a little space (heading_gap) after the heading's line.
inline bool foldable_heading(const char* title, bool& open, bool first = false) {
    if (!first) ImGui::Dummy(ImVec2(0.0f, ImGui::GetFontSize() * 0.6f));
    push_text(TextStyle::Strong);
    const ImGuiStyle& st = ImGui::GetStyle();
    const float fs = ImGui::GetFontSize();
    const float h = ImGui::GetFrameHeight();
    const float arrowW = std::round(fs * 1.35f);
    const ImVec2 ts = ImGui::CalcTextSize(title);
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float right = p.x + ImGui::GetContentRegionAvail().x;
    const ImVec2 size(arrowW + ts.x + st.FramePadding.x, h);
    ImGui::AlignTextToFramePadding();  // so that buttons and links after it line up with the title
    ImGui::PushID(title);
    const bool clicked = ImGui::InvisibleButton("##fold", size);
    ImGui::PopID();
    if (clicked) open = !open;
    const bool hovered = ImGui::IsItemHovered();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    if (style_native()) {
        // A thin arrow, the title, and a hairline on from it to the help link.
        const float y = std::round(p.y + h * 0.5f);
        draw_chevron(dl, ImVec2(p.x + fs * 0.35f, y), fs * 0.24f, open ? ImGuiDir_Down : ImGuiDir_Right,
                     ImGui::GetColorU32(hovered ? palette().accent : palette().textDim), std::max(1.5f, fs * 0.09f));
        const float x = p.x + fs * 0.95f;
        dl->AddText(ImVec2(x, p.y + std::round((h - ts.y) * 0.5f)), ImGui::GetColorU32(ImGuiCol_Text), title);
        dl->AddLine(ImVec2(x + ts.x + fs * 0.6f, y), ImVec2(right - fs * 1.7f, y), ImGui::GetColorU32(ImGuiCol_Separator),
                    1.0f);
        ImGui::PopFont();
        ImGui::SetItemTooltip(open ? "Click to fold this section" : "Click to show this section");
        return clicked;
    }
    if (hovered)
        dl->AddRectFilled(p, ImVec2(p.x + size.x, p.y + size.y), ImGui::GetColorU32(ImGuiCol_ButtonHovered),
                          st.FrameRounding);
    // The underline, across the panel just below the heading's line: a
    // neutral rule, the accent only under the mouse (the accent is kept for
    // what can be acted on: Fit, the selected tab, links).
    const ImVec4 a = palette().accent, d = palette().textDim;
    const float lineY = std::round(p.y + h + st.ItemSpacing.y * 0.5f);
    dl->AddLine(ImVec2(p.x, lineY), ImVec2(right, lineY),
                ImGui::GetColorU32(hovered ? ImVec4(a.x, a.y, a.z, 0.7f) : ImVec4(d.x, d.y, d.z, 0.35f)), 1.0f);
    // The arrow: pointing down when open, right when folded.
    const ImU32 arrow = ImGui::GetColorU32(hovered ? palette().accent : ImGui::GetStyleColorVec4(ImGuiCol_Text));
    const float r = fs * 0.36f;
    const ImVec2 c(p.x + arrowW * 0.42f, p.y + h * 0.5f);
    if (open)
        dl->AddTriangleFilled(ImVec2(c.x - r, c.y - r * 0.55f), ImVec2(c.x + r, c.y - r * 0.55f),
                              ImVec2(c.x, c.y + r * 0.65f), arrow);
    else
        dl->AddTriangleFilled(ImVec2(c.x - r * 0.55f, c.y - r), ImVec2(c.x + r * 0.65f, c.y),
                              ImVec2(c.x - r * 0.55f, c.y + r), arrow);
    dl->AddText(ImVec2(p.x + arrowW, p.y + std::round((h - ts.y) * 0.5f)), ImGui::GetColorU32(ImGuiCol_Text), title);
    ImGui::PopFont();
    ImGui::SetItemTooltip(open ? "Click to fold this section" : "Click to show this section");
    return clicked;
}

// The space under a foldable heading's line, clear of its underline.
inline void heading_gap() {
    if (!style_native()) ImGui::Dummy(ImVec2(0.0f, ImGui::GetFontSize() * 0.3f));
}

// The space between the buttons of a toolbar, closer than separate ones.
inline float tool_gap() { return std::round(ImGui::GetFontSize() * 0.2f); }

// Puts the next item, `width` wide, at the right edge of the last item's line.
// Call after that item; on a full line the two overlap.
inline void same_line_right(float width) {
    const float x = ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x - width;
    ImGui::SameLine(std::max(x, ImGui::GetCursorPosX()));
}

// Use normal button navigation and a pixel-aligned underline. ImGui's
// TextLink brightens hovered text, losing contrast on light backgrounds.
inline bool text_link(const char* label) {
    const bool pressed = ImGui::InvisibleButton(label, ImGui::CalcTextSize(label), ImGuiButtonFlags_EnableNav);
    if (!ImGui::IsItemVisible()) return pressed;
    if (ImGui::IsItemHovered()) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    const ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
    const float y = std::floor(b.y - 1.0f);
    const auto ink = ImGui::GetColorU32(ImGuiCol_TextLink);
    auto* draw = ImGui::GetWindowDrawList();
    draw->AddText(a, ink, label);
    draw->AddRectFilled(ImVec2(a.x, y), ImVec2(b.x, y + 1.0f), ink);
    return pressed;
}

// A square button showing a cross, to close something. (Drawn: the fonts'
// multiplication sign is too small to hit.)
inline bool close_cross(const char* id) {
    const float h = ImGui::GetFrameHeight();
    const bool pressed = ImGui::InvisibleButton(id, ImVec2(h, h));
    const ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    if (ImGui::IsItemHovered())
        dl->AddRectFilled(a, b, ImGui::GetColorU32(ImGuiCol_ButtonHovered), ImGui::GetStyle().FrameRounding);
    const float r = h * 0.22f;
    const ImVec2 c((a.x + b.x) * 0.5f, (a.y + b.y) * 0.5f);
    const ImU32 ink = ImGui::GetColorU32(ImGuiCol_Text);
    dl->AddLine(ImVec2(c.x - r, c.y - r), ImVec2(c.x + r, c.y + r), ink, 1.5f);
    dl->AddLine(ImVec2(c.x - r, c.y + r), ImVec2(c.x + r, c.y - r), ink, 1.5f);
    return pressed;
}

// SameLine if an item `width` wide still fits after the last item;
// otherwise the next item starts a new line.
inline void same_line_if_fits(float width) {
    // Called after an item: the cursor is at the start of the next line.
    const float right = ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x;
    if (ImGui::GetItemRectMax().x + ImGui::GetStyle().ItemSpacing.x + width <= right) ImGui::SameLine();
}

// A group in a menu: a line, then its label (if any) small and dim, as a
// heading rather than an item. Quieter than ImGui's SeparatorText, which runs
// a line through the label.
inline void menu_section(const char* label) {
    ImGui::Separator();
    if (label && *label) group_label(label);
}

// The width of the help icon (App::help_link), a circle the height of a capital.
inline float help_icon_size() { return std::round(ImGui::GetFontSize() * 1.05f); }

// What File > Import data (and the Data section's Open) reads.
inline constexpr const char* kImportDataTip =
    "A data file saved as CSV or text. Two columns (concentrations and rates) go into the run shown. A table of "
    "several runs, a run in each column or row, or version 3.51's print-to-file format, replaces the runs.";

// Small line drawings for the buttons of a toolbar.
enum class Icon { Paste, Open, Save, Clear, Plus };

// Draws `icon` centred on c, about s across, in `ink`. The strokes' ends are
// on whole pixels, so that level and upright strokes are sharp.
inline void draw_icon(ImDrawList* dl, Icon icon, ImVec2 c, float s, ImU32 ink) {
    const float w = std::max(1.0f, std::round(s * 0.09f));  // line width
    // The middle of a stroke: of a pixel if the stroke is an odd number wide.
    const float mid = std::fmod(w, 2.0f) * 0.5f;
    auto at = [&](float x, float y) {
        return ImVec2(std::round(c.x + x * s - mid) + mid, std::round(c.y + y * s - mid) + mid);
    };
    auto path = [&](std::initializer_list<ImVec2> p, bool closed = false) {
        dl->AddPolyline(p.begin(), static_cast<int>(p.size()), ink, closed ? ImDrawFlags_Closed : ImDrawFlags_None, w);
    };
    auto box = [&](float x0, float y0, float x1, float y1) {
        path({at(x0, y0), at(x1, y0), at(x1, y1), at(x0, y1)}, true);
    };
    switch (icon) {
    case Icon::Paste:  // a clipboard: the board, its clip and two lines of text
        path({at(-0.2f, -0.38f), at(-0.42f, -0.38f), at(-0.42f, 0.5f), at(0.42f, 0.5f), at(0.42f, -0.38f),
              at(0.2f, -0.38f)});
        box(-0.2f, -0.5f, 0.2f, -0.26f);
        path({at(-0.22f, 0.02f), at(0.22f, 0.02f)});
        path({at(-0.22f, 0.24f), at(0.1f, 0.24f)});
        break;
    case Icon::Open:  // a folder, its tab at the top left
        path({at(-0.5f, 0.42f), at(-0.5f, -0.4f), at(-0.12f, -0.4f), at(0.0f, -0.26f), at(0.5f, -0.26f),
              at(0.5f, 0.42f)}, true);
        path({at(-0.5f, -0.1f), at(0.5f, -0.1f)});
        break;
    case Icon::Save:  // a floppy disk: the case with a cut corner, its shutter and label
        path({at(-0.46f, -0.46f), at(0.28f, -0.46f), at(0.46f, -0.28f), at(0.46f, 0.46f), at(-0.46f, 0.46f)}, true);
        box(-0.24f, -0.46f, 0.16f, -0.16f);
        box(-0.26f, 0.1f, 0.26f, 0.46f);
        break;
    case Icon::Clear:  // a waste bin: the lid and its handle, the bin with two ribs
        path({at(-0.46f, -0.3f), at(0.46f, -0.3f)});
        path({at(-0.14f, -0.3f), at(-0.14f, -0.46f), at(0.14f, -0.46f), at(0.14f, -0.3f)});
        path({at(-0.34f, -0.16f), at(-0.27f, 0.48f), at(0.27f, 0.48f), at(0.34f, -0.16f)});
        path({at(-0.1f, -0.02f), at(-0.1f, 0.32f)});
        path({at(0.1f, -0.02f), at(0.1f, 0.32f)});
        break;
    case Icon::Plus:
        path({at(-0.36f, 0.0f), at(0.36f, 0.0f)});
        path({at(0.0f, -0.36f), at(0.0f, 0.36f)});
        break;
    }
}

// A square button showing `icon`, with a tooltip saying what it does. In the
// Default style a toolbar's buttons are flat until the mouse is over them,
// unless `framed`.
inline bool icon_button(const char* id, Icon icon, const char* tooltip, bool framed = false) {
    const float h = ImGui::GetFrameHeight();
    bool pressed;
    if (style_native() && !framed) {
        const ImVec2 p = ImGui::GetCursorScreenPos();
        pressed = ImGui::InvisibleButton(id, ImVec2(h, h), ImGuiButtonFlags_EnableNav);
        if (ImGui::IsItemHovered() || ImGui::IsItemActive())
            draw_button_face(ImGui::GetWindowDrawList(), p, ImVec2(p.x + h, p.y + h), true, ImGui::IsItemActive());
    } else {
        pressed = push_button(id, ImVec2(h, h));
    }
    const ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
    // GetColorU32 applies the faded alpha of a disabled button.
    draw_icon(ImGui::GetWindowDrawList(), icon, ImVec2(std::round((a.x + b.x) * 0.5f), std::round((a.y + b.y) * 0.5f)),
              std::round(h * 0.52f), ImGui::GetColorU32(ImGuiCol_Text));
    if (ImGui::BeginItemTooltip()) {  // also over a disabled button
        ImGui::PushTextWrapPos(ImGui::GetFontSize() * 30.0f);
        ImGui::TextUnformatted(tooltip);
        ImGui::PopTextWrapPos();
        ImGui::EndTooltip();
    }
    return pressed;
}

// Text that fits `width`, shortened with "..." at the end if need be (cut at
// a UTF-8 character boundary).
inline std::string fit_text(const std::string& text, float width) {
    if (ImGui::CalcTextSize(text.c_str()).x <= width) return text;
    const float dots = ImGui::CalcTextSize("...").x;
    size_t n = text.size();
    while (n > 0) {
        --n;
        while (n > 0 && (static_cast<unsigned char>(text[n]) & 0xC0) == 0x80) --n;  // UTF-8 boundary
        if (ImGui::CalcTextSize(text.c_str(), text.c_str() + n).x + dots <= width) break;
    }
    return text.substr(0, n) + "...";
}

// One row of a two-column form table: the label, then the widget in the
// second column at full width.
inline void form_row(const char* label) {
    ImGui::TableNextRow();
    ImGui::TableNextColumn();
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(label);
    ImGui::TableNextColumn();
    ImGui::SetNextItemWidth(-FLT_MIN);
}

// A value and its standard deviation, both rounded to the precision the SD
// supports (two significant figures of the SD): {"2.71", "0.14"}. Very large
// or very small numbers use scientific notation. Without a usable SD (a
// fixed parameter) the value keeps six significant figures and sd is empty.
struct ValueText {
    std::string value;
    std::string sd;
};

inline ValueText format_value_sd(double v, double sd) {
    char a[64], b[64];
    if (!std::isfinite(v)) return {"n/a", ""};
    if (sd == 0.0) return {number_text(v), "0"};  // an exact fit
    if (!std::isfinite(sd) || sd < 0.0) {
        std::snprintf(a, sizeof a, "%.6g", v);
        return {a, ""};
    }
    // Decimals that give the SD two significant figures; negative rounds to
    // tens, hundreds and so on.
    const int sdExp = static_cast<int>(std::floor(std::log10(sd)));
    const int decimals = 1 - sdExp;
    if (std::max(std::fabs(v), sd) < 1e6 && decimals <= 6) {
        const int d = std::max(decimals, 0);
        const double q = std::pow(10.0, -decimals);
        double vr = decimals < 0 ? std::round(v / q) * q : v;
        const double sr = decimals < 0 ? std::round(sd / q) * q : sd;
        if (std::fabs(vr) < 0.5 * std::pow(10.0, -d)) vr = 0.0;  // no "-0.00"
        std::snprintf(a, sizeof a, "%.*f", d, vr);
        std::snprintf(b, sizeof b, "%.*f", d, sr);
    } else {
        const int vExp = v != 0.0 ? static_cast<int>(std::floor(std::log10(std::fabs(v)))) : sdExp;
        const int sig = std::clamp(vExp - sdExp + 2, 2, 8);
        std::snprintf(a, sizeof a, "%.*e", sig - 1, v);
        std::snprintf(b, sizeof b, "%.1e", sd);
    }
    return {a, b};
}

// "2.71 ± 0.14", or the value alone without a usable SD.
inline std::string format_value_pm(double v, double sd) {
    const auto t = format_value_sd(v, sd);
    return t.sd.empty() ? t.value : t.value + " \xC2\xB1 " + t.sd;
}

// The SD as a percentage of the value: "5.1%", "22%", ">1000%".
inline std::string format_percent(double pct) {
    if (!std::isfinite(pct)) return {};
    if (pct >= 1000.0) return ">1000%";
    char buf[32];
    std::snprintf(buf, sizeof buf, pct < 10.0 ? "%.1f%%" : "%.0f%%", pct);
    return buf;
}

// Decimals that show residuals of this standard deviation to about two
// significant figures.
inline int residual_decimals(double sd) {
    if (!std::isfinite(sd) || sd <= 0.0) return 4;
    return std::clamp(2 - static_cast<int>(std::floor(std::log10(sd))), 0, 8);
}

// v with `decimals` decimals (a + sign when `sign`), without "-0.00"; "n/a" if not finite.
inline std::string format_fixed(double v, int decimals, bool sign = false) {
    char buf[64];
    if (!std::isfinite(v)) return "n/a";
    if (std::fabs(v) < 0.5 * std::pow(10.0, -decimals)) v = 0.0;
    std::snprintf(buf, sizeof buf, sign ? "%+.*f" : "%.*f", decimals, v);
    return buf;
}

}  // namespace app
