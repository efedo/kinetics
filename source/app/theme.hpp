#pragma once
// The app's colour schemes: neutral greys with one muted accent, in a dark
// and a light version.
//
// Colour is reserved for things that need attention. The accent marks the main
// action (Fit), the selected tab, the fitted curve and keyboard focus; amber
// and red mark warnings and errors. Ordinary text, values and controls stay
// grey.

#include <imgui.h>

#include <optional>
#include <string_view>

namespace app {

enum class ThemeChoice { System, Dark, Light };

// The look: sizes, rounding and colours, each in a light and a dark version.
// Default is Slate when light and Soft when dark; Flat is the original look,
// without cards.
enum class StyleChoice { Default, Soft, Slate, Paper, Flat };

// Colours the UI code uses directly. Plain text needs none: keep colour for
// what needs attention.
struct Palette {
    ImVec4 text;
    ImVec4 textDim;
    ImVec4 accent;   // main action, selected tab, fitted curve
    ImVec4 warning;  // out of date, poor precision, large residuals
    ImVec4 bad;      // errors
    ImVec4 badFill;  // background of a cell that is not a number
    ImVec4 good;     // a fit that needs no further attention
};

// Sets the Dear ImGui sizes (ImPlot's keep their defaults) and the colours.
// `scale` is the display scale (1.0 at 96 dpi). Call once, after
// ImPlot::CreateContext and before set_style and set_theme.
void init_style(float scale);

// Shadows and outlines for the overlays (menus, lists, tooltips, dialogs):
// call after the frame's windows, before ImGui::Render().
void draw_overlay_shadows();

// Sets the colours. System, the default, follows the operating system's (or
// browser's) light or dark setting.
void set_theme(ThemeChoice choice);
ThemeChoice theme_choice();

// Call when the operating system's light or dark setting changes.
void system_theme_changed();

// Sets the style's sizes and colours, keeping the font sizes.
void set_style(StyleChoice style);
StyleChoice style_choice();
const char* style_name(StyleChoice style);   // "default", ... (settings, command line)
const char* style_label(StyleChoice style);  // "Default", ... (menu)
std::optional<StyleChoice> style_from_name(std::string_view name);
inline constexpr StyleChoice kStyles[] = {StyleChoice::Default, StyleChoice::Soft, StyleChoice::Slate,
                                          StyleChoice::Paper, StyleChoice::Flat};
// Whether the panels are cards on a tinted background, and their colour.
bool style_cards();
ImVec4 card_colour();
// Text on the accent-filled main button.
ImVec4 primary_text_colour();
ImVec4 prediction_text_colour();

// Colours of the theme in use.
const Palette& palette();

// "system", "dark", "light", as stored in the settings file.
const char* theme_name(ThemeChoice choice);
std::optional<ThemeChoice> theme_from_name(std::string_view name);

// A button filled with the accent colour, for the main action on a panel.
bool primary_button(const char* label, const ImVec2& size = ImVec2(0.0f, 0.0f));
// A button for an action that cannot be undone: filled in the error colour.
bool danger_button(const char* label, const ImVec2& size = ImVec2(0.0f, 0.0f));

// The fonts loaded at start-up (main.cpp). Any may be null; the default
// font is then used.
struct Fonts {
    ImFont* ui = nullptr;
    ImFont* mono = nullptr;     // the report preview, file formats in help
    ImFont* heading = nullptr;  // section titles: semibold where the system has one
};
Fonts& fonts();

// The background of the menu bar, and of the status bar (which a message tints).
ImVec4 bar_colour();

}  // namespace app
