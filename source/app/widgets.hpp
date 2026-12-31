#pragma once
// The controls whose shape ImGui fixes: check boxes, radio buttons, push
// buttons, spin boxes, folding headers and the tabs' pane.
//
// In the Default style (style_native()) they are drawn here with the
// proportions of desktop toolkits, after Qt's Fusion style: small indicators
// beside their text, buttons of one height with a least width, up and down
// arrows inside a number's field, thin chevrons, tabs joined to their page,
// and a ring on the control that has the focus. In the other styles each
// function is ImGui's own widget. Behaviour, IDs and keyboard navigation are
// ImGui's in every style.

#include <imgui.h>

#include <initializer_list>

namespace app {

bool push_button(const char* label, const ImVec2& size = ImVec2(0.0f, 0.0f));
// The width push_button gives a label.
float button_width(const char* label);
// A button that is a line of text high in the other styles, for a minor
// action; desktop buttons are all one height.
bool minor_button(const char* label);

bool check_box(const char* label, bool* v);
bool radio_button(const char* label, bool active);  // true on every click
bool radio_button(const char* label, int* v, int value);
// SameLine between the choices of a row, set further apart than a choice is
// from its own label.
void next_choice();

// A whole number with buttons to step it (faster with Ctrl). Its item state
// (IsItemActive and the like) covers the field and the buttons.
bool spin_box(const char* id, int* v, int step = 1, int fast = 100);

// A square button with an arrow to the left or right.
bool arrow_button(const char* id, ImGuiDir dir);

// The label of a group in a list or menu: small and dim, a heading rather
// than an entry.
void group_label(const char* text);

// A menu inside a menu: BeginMenu, with the Default style's thin arrow. The
// `mark` is drawn before the label.
bool begin_submenu(const char* label, const char* mark = nullptr);

// Bullet, smaller in the Default style. SameLine follows, as after Bullet.
void bullet();

// The headings of a table's columns, which Tab passes by: they do nothing.
// On a bar, or for a `plain` table, which has none, dim.
// `tips`, if any, has a tooltip for each column ("" for none).
void table_headings(bool plain = false, std::initializer_list<const char*> tips = {});

// CollapsingHeader and TreeNode (which needs TreePop when open).
bool fold_header(const char* label);
bool fold_node(const char* label);

// Draws the page under a tab bar and leaves the cursor at its top left
// corner, joined to the tab. Call after BeginTabItem returns true. Does
// nothing in the other styles. Returns whether it drew a page.
bool tab_page();

// An open arrow ("v", "^", "<" or ">") centred on c, 2r across.
void draw_chevron(ImDrawList* dl, ImVec2 c, float r, ImGuiDir dir, ImU32 ink, float width);
// The raised surface of a button or drop-down list.
void draw_button_face(ImDrawList* dl, ImVec2 a, ImVec2 b, bool hovered, bool held);

// The ring on the control with the focus: a field being typed in, or any
// control reached with the keyboard. Call after the frame's windows, before
// ImGui::Render(). The data grid outlines its own cells: it calls
// no_focus_ring() for the one it has outlined.
void draw_focus_ring();
void no_focus_ring();

}  // namespace app
