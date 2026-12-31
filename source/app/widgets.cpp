#include "app/widgets.hpp"

#include <imgui_internal.h>  // ButtonBehavior and the item calls, as ImGui's own widgets use them

#include <algorithm>
#include <cmath>
#include <utility>

#include "app/theme.hpp"

namespace app {
namespace {

bool g_noRing = false;  // this frame's focused control draws its own outline

float line_width() { return std::max(1.0f, std::round(ImGui::GetFontSize() / 17.0f)); }
// An arrow grows with the text smoothly, where an outline keeps to whole pixels.
float chevron_width() { return std::max(1.4f, ImGui::GetFontSize() * 0.085f); }

ImVec4 mix(ImVec4 a, ImVec4 b, float t) {
    return ImVec4(a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t, a.w + (b.w - a.w) * t);
}

ImU32 ink(ImVec4 c) { return ImGui::GetColorU32(c); }  // applies a disabled control's fading

// A surface lit slightly from above, with a hairline outline.
void face(ImDrawList* dl, ImVec2 a, ImVec2 b, ImVec4 fill, ImVec4 outline, bool held, float rounding) {
    const ImVec4 white(1.0f, 1.0f, 1.0f, 1.0f), black(0.0f, 0.0f, 0.0f, 1.0f);
    const int first = dl->VtxBuffer.Size;
    dl->AddRectFilled(a, b, ink(fill), rounding);
    if (!held)
        ImGui::ShadeVertsLinearColorGradientKeepAlpha(dl, first, dl->VtxBuffer.Size, a, ImVec2(a.x, b.y),
                                                      ink(mix(fill, white, 0.05f)), ink(mix(fill, black, 0.035f)));
    dl->AddRect(a, b, ink(outline), rounding, 0, line_width());
}

struct Press {
    bool drawn = false, pressed = false, hovered = false, held = false;
};

// Submits an item of the given size as a button.
Press button_item(ImGuiID id, const ImRect& bb, ImVec2 size, float baseline) {
    Press r;
    ImGui::ItemSize(size, baseline);
    if (!ImGui::ItemAdd(bb, id)) return r;
    r.drawn = true;
    r.pressed = ImGui::ButtonBehavior(bb, id, &r.hovered, &r.held);
    return r;
}

// A check box or radio button: the indicator, centred on a control's height
// so that it lines up with fields, and its label. The label takes clicks too.
bool indicator(const char* label, bool on, bool round) {
    ImGuiWindow* w = ImGui::GetCurrentWindow();
    if (w->SkipItems) return false;
    const ImGuiStyle& st = ImGui::GetStyle();
    const float fs = ImGui::GetFontSize(), h = ImGui::GetFrameHeight();
    const float s = std::round(fs * 0.9f), gap = std::round(fs * 0.4f);
    const ImVec2 ts = ImGui::CalcTextSize(label, nullptr, true);
    const ImVec2 p = w->DC.CursorPos;
    const ImVec2 size(s + (ts.x > 0.0f ? gap + ts.x : 0.0f), h);
    const ImRect bb(p, ImVec2(p.x + size.x, p.y + size.y));
    const Press r = button_item(w->GetID(label), bb, size, st.FramePadding.y);
    if (!r.drawn) return false;

    const Palette& c = palette();
    const ImVec4 field = ImGui::GetStyleColorVec4(ImGuiCol_FrameBg), edge = ImGui::GetStyleColorVec4(ImGuiCol_Border);
    const ImVec4 fillOn = r.held ? mix(accent_fill(), ImVec4(0, 0, 0, 1), 0.15f) : accent_fill();
    const ImVec4 fill = on ? fillOn : r.held ? mix(field, c.accent, 0.18f) : field;
    const ImVec4 outline = on ? fillOn : r.hovered ? c.accent : mix(edge, c.text, 0.25f);
    const ImVec2 a(p.x, p.y + std::floor((h - s) * 0.5f)), b(a.x + s, a.y + s);
    const ImVec2 m((a.x + b.x) * 0.5f, (a.y + b.y) * 0.5f);
    ImDrawList* dl = w->DrawList;
    if (round) {
        // A disc of the outline's colour with a smaller one on it is rounder
        // at this size than a thin ring; faded, the disc would show through.
        const float r0 = s * 0.5f;
        if (on || st.Alpha >= 1.0f) {
            dl->AddCircleFilled(m, r0, ink(outline), 32);
            if (!on) dl->AddCircleFilled(m, r0 - line_width(), ink(fill), 32);
        } else {
            dl->AddCircle(m, r0 - 0.5f, ink(outline), 32, line_width());
        }
        if (on) dl->AddCircleFilled(m, s * 0.21f, ink(primary_text_colour()), 24);
    } else {
        const float rounding = s * 0.2f;
        dl->AddRectFilled(a, b, ink(fill), rounding);
        dl->AddRect(a, b, ink(outline), rounding, 0, line_width());
        if (on) {
            const ImVec2 tick[] = {ImVec2(a.x + s * 0.24f, a.y + s * 0.52f), ImVec2(a.x + s * 0.43f, a.y + s * 0.70f),
                                   ImVec2(a.x + s * 0.77f, a.y + s * 0.31f)};
            dl->AddPolyline(tick, 3, ink(primary_text_colour()), 0, std::max(1.6f, s * 0.12f));
        }
    }
    if (ts.x > 0.0f)
        ImGui::RenderText(ImVec2(a.x + s + gap, p.y + st.FramePadding.y), label);
    return r.pressed;
}

// ImGui's own folding item with its arrow, label and bar hidden; the caller
// draws the label over it. `text` gets the colour the label should have.
template <class Submit>
bool hidden_fold(ImVec4& text, Submit submit) {
    text = ImGui::GetStyleColorVec4(ImGuiCol_Text);
    const ImVec4 none(0.0f, 0.0f, 0.0f, 0.0f);
    for (int col : {ImGuiCol_Text, ImGuiCol_Header, ImGuiCol_HeaderHovered, ImGuiCol_HeaderActive, ImGuiCol_Border})
        ImGui::PushStyleColor(col, none);
    const bool open = submit();
    ImGui::PopStyleColor(5);
    return open;
}

}  // namespace

void draw_chevron(ImDrawList* dl, ImVec2 c, float r, ImGuiDir dir, ImU32 col, float width) {
    const float k = r * 0.5f;
    ImVec2 p[3];
    switch (dir) {
    case ImGuiDir_Left: p[0] = {c.x + k, c.y - r}, p[1] = {c.x - k, c.y}, p[2] = {c.x + k, c.y + r}; break;
    case ImGuiDir_Right: p[0] = {c.x - k, c.y - r}, p[1] = {c.x + k, c.y}, p[2] = {c.x - k, c.y + r}; break;
    case ImGuiDir_Up: p[0] = {c.x - r, c.y + k}, p[1] = {c.x, c.y - k}, p[2] = {c.x + r, c.y + k}; break;
    default: p[0] = {c.x - r, c.y - k}, p[1] = {c.x, c.y + k}, p[2] = {c.x + r, c.y - k}; break;
    }
    dl->AddPolyline(p, 3, col, 0, width);
}

void draw_button_face(ImDrawList* dl, ImVec2 a, ImVec2 b, bool hovered, bool held) {
    const ImVec4 fill = ImGui::GetStyleColorVec4(held      ? ImGuiCol_ButtonActive
                                                 : hovered ? ImGuiCol_ButtonHovered
                                                           : ImGuiCol_Button);
    const ImVec4 edge = ImGui::GetStyleColorVec4(ImGuiCol_Border);
    face(dl, a, b, fill, hovered || held ? mix(edge, palette().accent, 0.55f) : edge, held,
         ImGui::GetStyle().FrameRounding);
}

float button_width(const char* label) {
    const float w = ImGui::CalcTextSize(label, nullptr, true).x + ImGui::GetStyle().FramePadding.x * 2.0f;
    if (!style_native()) return w;
    // Room at the ends of the text, and a least width, so that short labels
    // don't make stubs.
    return std::round(std::max(w + ImGui::GetFontSize() * 0.5f, ImGui::GetFontSize() * 4.6f));
}

bool push_button(const char* label, const ImVec2& sizeArg) {
    if (!style_native()) return ImGui::Button(label, sizeArg);
    ImGuiWindow* w = ImGui::GetCurrentWindow();
    if (w->SkipItems) return false;
    const ImGuiStyle& st = ImGui::GetStyle();
    const ImVec2 p = w->DC.CursorPos;
    const ImVec2 size = ImGui::CalcItemSize(sizeArg, button_width(label), ImGui::GetFrameHeight());
    const ImRect bb(p, ImVec2(p.x + size.x, p.y + size.y));
    const Press r = button_item(w->GetID(label), bb, size, st.FramePadding.y);
    if (!r.drawn) return false;
    draw_button_face(w->DrawList, bb.Min, bb.Max, r.hovered, r.held);
    const ImVec2 ts = ImGui::CalcTextSize(label, nullptr, true);
    ImGui::RenderTextClipped(ImVec2(bb.Min.x + 2.0f, bb.Min.y), ImVec2(bb.Max.x - 2.0f, bb.Max.y), label, nullptr, &ts,
                             ImVec2(0.5f, 0.5f), &bb);
    return r.pressed;
}

bool minor_button(const char* label) { return style_native() ? push_button(label) : ImGui::SmallButton(label); }

bool check_box(const char* label, bool* v) {
    if (!style_native()) return ImGui::Checkbox(label, v);
    if (!indicator(label, *v, false)) return false;
    *v = !*v;
    ImGui::MarkItemEdited(ImGui::GetItemID());
    return true;
}

bool radio_button(const char* label, bool active) {
    if (!style_native()) return ImGui::RadioButton(label, active);
    if (!indicator(label, active, true)) return false;
    ImGui::MarkItemEdited(ImGui::GetItemID());
    return true;
}

bool radio_button(const char* label, int* v, int value) {
    const bool pressed = radio_button(label, *v == value);
    if (pressed) *v = value;
    return pressed;
}

void next_choice() { ImGui::SameLine(0.0f, style_native() ? std::round(ImGui::GetFontSize() * 1.1f) : -1.0f); }

void group_label(const char* text) {
    // A little space above it, unless it comes first, parts the groups.
    if (ImGui::GetCursorPosY() > ImGui::GetStyle().WindowPadding.y + 1.0f)
        ImGui::Dummy(ImVec2(0.0f, ImGui::GetFontSize() * 0.1f));
    push_text(TextStyle::Small);
    ImGui::TextDisabled("%s", text);
    ImGui::PopFont();
}

bool begin_submenu(const char* label, const char* mark) {
    if (!style_native()) return ImGui::BeginMenuEx(label, mark);
    // ImGui's arrow cannot be changed alone, so its whole line is hidden and
    // drawn again. The menu's own contents then have the usual colour.
    ImGuiWindow* w = ImGui::GetCurrentWindow();
    ImDrawList* dl = w->DrawList;
    const ImVec4 text = ImGui::GetStyleColorVec4(ImGuiCol_Text);
    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float fs = ImGui::GetFontSize();
    const bool open = ImGui::BeginMenuEx(label, mark);
    ImGui::PopStyleColor();
    const ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
    const float y = std::round((a.y + b.y) * 0.5f);
    // The menu's columns: a mark on any line indents the labels of them all.
    const ImVec2 at(p.x + static_cast<float>(w->DC.MenuColumns.OffsetLabel), p.y);
    if (mark)
        dl->AddText(ImVec2(p.x + static_cast<float>(w->DC.MenuColumns.OffsetIcon), p.y), ink(palette().accent), mark);
    dl->AddText(at, ink(text), label, ImGui::FindRenderedTextEnd(label));
    draw_chevron(dl, ImVec2(b.x - fs * 0.7f, y), fs * 0.22f, ImGuiDir_Right, ink(palette().textDim), chevron_width());
    return open;
}

void bullet() {
    if (!style_native()) return ImGui::Bullet();
    const float fs = ImGui::GetFontSize(), line = ImGui::GetTextLineHeight();
    const ImVec2 p = ImGui::GetCursorScreenPos();
    ImGui::Dummy(ImVec2(fs, line));
    ImGui::GetWindowDrawList()->AddCircleFilled(ImVec2(p.x + fs * 0.5f, p.y + line * 0.55f), fs * 0.12f,
                                                ink(palette().textDim));
    ImGui::SameLine(0.0f, fs * 0.4f);
}

void table_headings(bool plain, std::initializer_list<const char*> tips) {
    if (plain) {
        ImGui::PushStyleColor(ImGuiCol_TableHeaderBg, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
        ImGui::PushStyleColor(ImGuiCol_Text, palette().textDim);
    }
    ImGui::PushItemFlag(ImGuiItemFlags_NoTabStop, true);
    if (tips.size() == 0) {
        ImGui::TableHeadersRow();
    } else {
        ImGui::TableNextRow(ImGuiTableRowFlags_Headers, ImGui::TableGetHeaderRowHeight());
        int column = 0;
        for (const char* tip : tips) {
            const int n = column++;
            if (!ImGui::TableSetColumnIndex(n)) continue;
            ImGui::PushID(n);
            ImGui::TableHeader(ImGui::TableGetColumnName(n));
            if (*tip) ImGui::SetItemTooltip("%s", tip);
            ImGui::PopID();
        }
    }
    ImGui::PopItemFlag();
    if (plain) ImGui::PopStyleColor(2);
}

bool spin_box(const char* id, int* v, int step, int fast) {
    if (!style_native()) return ImGui::InputInt(id, v, step, fast);
    if (ImGui::GetCurrentWindow()->SkipItems) return false;
    const float w = ImGui::CalcItemWidth(), h = ImGui::GetFrameHeight();
    const float bw = std::round(h * 0.76f), half = std::floor(h * 0.5f);
    const ImGuiStyle& st = ImGui::GetStyle();
    ImGui::BeginGroup();
    ImGui::PushID(id);
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const ImVec2 a(p.x + w - bw, p.y), b(p.x + w, p.y + h);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(p, b, ImGui::GetColorU32(ImGuiCol_FrameBg), st.FrameRounding);

    // The two buttons first, so that the field is the last item and text
    // after the control lines up with its text. Tab skips them, as on the
    // desktop: they do only what typing does.
    bool changed = false;
    ImGui::PushItemFlag(ImGuiItemFlags_ButtonRepeat, true);
    ImGui::PushItemFlag(ImGuiItemFlags_NoNav, true);
    for (int k = 0; k < 2; ++k) {
        const float y0 = k == 0 ? a.y : a.y + half, y1 = k == 0 ? a.y + half : b.y;
        ImGui::SetCursorScreenPos(ImVec2(a.x, y0));
        if (ImGui::InvisibleButton(k == 0 ? "##up" : "##down", ImVec2(bw, y1 - y0))) {
            const int by = ImGui::GetIO().KeyCtrl ? fast : step;
            ImGui::DataTypeApplyOp(ImGuiDataType_S32, k == 0 ? '+' : '-', v, v, &by);
            changed = true;
        }
        const bool hot = ImGui::IsItemHovered(), held = ImGui::IsItemActive();
        if (hot || held)
            dl->AddRectFilled(ImVec2(a.x, y0), ImVec2(b.x, y1),
                              ImGui::GetColorU32(held ? ImGuiCol_ButtonActive : ImGuiCol_ButtonHovered), st.FrameRounding,
                              k == 0 ? ImDrawFlags_RoundCornersTopRight : ImDrawFlags_RoundCornersBottomRight);
        draw_chevron(dl, ImVec2(std::round((a.x + b.x) * 0.5f), (y0 + y1) * 0.5f), h * 0.12f,
                     k == 0 ? ImGuiDir_Up : ImGuiDir_Down, ImGui::GetColorU32(hot ? ImGuiCol_Text : ImGuiCol_TextDisabled),
                     chevron_width());
    }
    ImGui::PopItemFlag();
    ImGui::PopItemFlag();
    dl->AddLine(ImVec2(a.x, a.y + 1.0f), ImVec2(a.x, b.y - 1.0f), ImGui::GetColorU32(ImGuiCol_Separator), line_width());
    dl->AddRect(p, b, ImGui::GetColorU32(ImGuiCol_Border), st.FrameRounding, 0, line_width());

    ImGui::SetCursorScreenPos(p);
    ImGui::SetNextItemWidth(w - bw);
    ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 0.0f);
    for (int col : {ImGuiCol_FrameBg, ImGuiCol_FrameBgHovered, ImGuiCol_FrameBgActive})
        ImGui::PushStyleColor(col, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
    changed |= ImGui::InputInt("##value", v, 0, 0);
    ImGui::PopStyleColor(3);
    ImGui::PopStyleVar();
    ImGui::PopID();
    ImGui::EndGroup();
    return changed;
}

bool arrow_button(const char* id, ImGuiDir dir) {
    if (!style_native()) return ImGui::ArrowButton(id, dir);
    const float h = ImGui::GetFrameHeight();
    const bool pressed = push_button(id, ImVec2(h, h));
    const ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
    draw_chevron(ImGui::GetWindowDrawList(), ImVec2(std::round((a.x + b.x) * 0.5f), std::round((a.y + b.y) * 0.5f)),
                 h * 0.17f, dir, ImGui::GetColorU32(ImGuiCol_Text), chevron_width());
    return pressed;
}

bool fold_header(const char* label) {
    if (!style_native()) return ImGui::CollapsingHeader(label, ImGuiTreeNodeFlags_AllowOverlap);
    ImVec4 text;
    const bool open = hidden_fold(text, [&] { return ImGui::CollapsingHeader(label, ImGuiTreeNodeFlags_AllowOverlap); });
    if (!ImGui::IsItemVisible()) return open;
    // A chevron, the title in the headings' face, and a hairline from it to
    // the help link at the right.
    const float fs = ImGui::GetFontSize(), left = ImGui::GetCursorScreenPos().x;
    const ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
    const float y = std::round((a.y + b.y) * 0.5f);
    const bool hot = ImGui::IsItemHovered();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    draw_chevron(dl, ImVec2(left + fs * 0.35f, y), fs * 0.24f, open ? ImGuiDir_Down : ImGuiDir_Right,
                 ink(hot ? palette().accent : palette().textDim), chevron_width());
    push_text(TextStyle::Strong);
    const ImVec2 ts = ImGui::CalcTextSize(label, nullptr, true);
    const ImVec2 at(left + fs * 0.95f, std::round(y - ts.y * 0.5f));
    dl->AddText(at, ink(text), label, ImGui::FindRenderedTextEnd(label));
    ImGui::PopFont();
    const float x0 = at.x + ts.x + fs * 0.6f, x1 = b.x - fs * 2.2f;
    if (x1 > x0) dl->AddLine(ImVec2(x0, y), ImVec2(x1, y), ImGui::GetColorU32(ImGuiCol_Separator), line_width());
    return open;
}

bool fold_node(const char* label) {
    if (!style_native()) return ImGui::TreeNode(label);
    ImVec4 text;
    const float left = ImGui::GetCursorScreenPos().x;
    const bool open = hidden_fold(text, [&] { return ImGui::TreeNodeEx(label, ImGuiTreeNodeFlags_SpanLabelWidth); });
    if (!ImGui::IsItemVisible()) return open;
    const float fs = ImGui::GetFontSize();
    const ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
    const float y = std::round((a.y + b.y) * 0.5f);
    const ImVec4 colour = ImGui::IsItemHovered() ? palette().accent : text;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    draw_chevron(dl, ImVec2(left + fs * 0.35f, y), fs * 0.22f, open ? ImGuiDir_Down : ImGuiDir_Right,
                 ink(ImGui::IsItemHovered() ? palette().accent : palette().textDim), chevron_width());
    dl->AddText(ImVec2(left + fs * 0.95f, std::round(y - ImGui::GetTextLineHeight() * 0.5f)), ink(colour), label,
                ImGui::FindRenderedTextEnd(label));
    return open;
}

bool tab_page() {
    if (!style_native()) return false;
    // The tab's own rectangle, then the page below it to the panel's end.
    const ImVec2 t0 = ImGui::GetItemRectMin(), t1 = ImGui::GetItemRectMax();
    const ImVec2 room = ImGui::GetContentRegionAvail(), at = ImGui::GetCursorScreenPos();
    const float lw = line_width();
    const ImVec2 a(at.x, t1.y - lw), b(at.x + room.x, at.y + room.y);
    const ImU32 fill = ink(card_colour()), edge = ImGui::GetColorU32(ImGuiCol_Border);
    const float r = ImGui::GetStyle().TabRounding;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(a, b, fill, r, ImDrawFlags_RoundCornersBottom);
    dl->AddRect(a, b, edge, r, ImDrawFlags_RoundCornersBottom, lw);
    // The tab: the same surface and outline, with the page's top line open
    // beneath it.
    dl->AddRectFilled(ImVec2(t0.x, t1.y - lw), ImVec2(t1.x, t1.y), fill);
    const float o = lw * 0.5f, top = t0.y + 1.0f + o;
    dl->PathLineTo(ImVec2(t0.x + o, t1.y));
    dl->PathArcToFast(ImVec2(t0.x + o + r, top + r), r, 6, 9);
    dl->PathArcToFast(ImVec2(t1.x - o - r, top + r), r, 9, 12);
    dl->PathLineTo(ImVec2(t1.x - o, t1.y));
    dl->PathStroke(edge, 0, lw);
    ImGui::SetCursorScreenPos(ImVec2(a.x, t1.y));
    return true;
}

void no_focus_ring() { g_noRing = true; }

void draw_focus_ring() {
    const bool own = std::exchange(g_noRing, false);
    ImGuiContext& g = *GImGui;
    ImGuiWindow* w = g.NavWindow;
    if (own || !style_native() || !w || !w->Active || g.NavId == 0 || !g.NavIdIsAlive) return;
    const bool typing = g.ActiveId == g.NavId && g.InputTextState.ID == g.ActiveId;
    if (!typing && !g.NavCursorVisible) return;
    ImRect r = ImGui::WindowRectRelToAbs(w, w->NavRectRel[g.NavLayer]);
    if (r.IsInverted()) return;
    const ImVec4 accent = palette().accent;
    const float lw = line_width(), rounding = g.Style.FrameRounding;
    // Room for the ring's glow outside a control at the edge of its panel.
    ImRect clip = w->InnerRect;
    w->DrawList->PushClipRect(clip.Min, clip.Max);
    // The outline in the accent, and a soft band around it.
    w->DrawList->AddRect(ImVec2(r.Min.x - lw, r.Min.y - lw), ImVec2(r.Max.x + lw, r.Max.y + lw),
                         ImGui::ColorConvertFloat4ToU32(ImVec4(accent.x, accent.y, accent.z, 0.35f)), rounding + lw, 0,
                         lw * 2.0f);
    w->DrawList->AddRect(r.Min, r.Max, ImGui::ColorConvertFloat4ToU32(accent), rounding, 0, lw);
    w->DrawList->PopClipRect();
}

}  // namespace app
