// kit.cpp -- see kit.hpp and DESIGN.md.
#include "kit.hpp"

#include <algorithm>
#include <cmath>
#include <string>

namespace kit {

ImU32 alpha(ImU32 c, float a) {
  int al = (int)(((c >> IM_COL32_A_SHIFT) & 0xff) * a);
  return (c & ~IM_COL32_A_MASK) | ((ImU32)al << IM_COL32_A_SHIFT);
}

bool switch_box(const Theme& t, const char* label, bool on, ImU32 on_col) {
  ImU32 lit = on_col ? on_col : t.accent;
  ImDrawList* dl = ImGui::GetWindowDrawList();
  float lh = ImGui::GetTextLineHeight();
  // what is drawn stops at "##" (an id after it, as ImGui's own labels)
  std::string shown = label;
  if (size_t h = shown.find("##"); h != std::string::npos) shown.resize(h);
  bool letter = shown.size() == 1;
  ImVec2 ts = ImGui::CalcTextSize(shown.c_str()), p = ImGui::GetCursorScreenPos();
  float sq = letter ? lh : std::round(lh * 0.5f), gap = std::round(lh * 0.4f);
  ImGui::PushID(label);
  bool hit = ImGui::InvisibleButton("sw", letter ? ImVec2(lh + 4, lh) : ImVec2(sq + gap + ts.x, lh));
  bool hov = ImGui::IsItemHovered();
  ImGui::PopID();
  float rd = std::min(t.rounding, 2.0f);
  if (letter) {
    ImVec2 a(p.x, p.y), b(p.x + lh + 4, p.y + lh);
    dl->AddRectFilled(a, b, on ? lit : hov ? t.line : t.step_off, rd);
    dl->AddText(ImVec2(p.x + (lh + 4 - ts.x) * 0.5f, p.y), on ? t.ground : t.dim, shown.c_str());
  } else {
    ImVec2 a(p.x, p.y + (lh - sq) * 0.5f), b(a.x + sq, a.y + sq);
    if (on) dl->AddRectFilled(a, b, lit, rd);
    else dl->AddRect(a, b, hov ? t.text : t.dim, rd, 0, 1.0f);
    dl->AddText(ImVec2(b.x + gap, p.y), on || hov ? t.text : t.dim, shown.c_str());
  }
  return hit;
}

bool action(const Theme& t, const char* label, bool hot, float w, bool framed, ImU32 ink) {
  ImGui::PushStyleColor(ImGuiCol_Button, ImGui::ColorConvertU32ToFloat4(hot ? t.hot : alpha(t.panel, 0.0f)));
  ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImGui::ColorConvertU32ToFloat4(hot ? t.hot : t.line));
  ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImGui::ColorConvertU32ToFloat4(t.step_off));
  // dim inline; a framed one stands alone and must read as a button: text
  ImGui::PushStyleColor(ImGuiCol_Text, ImGui::ColorConvertU32ToFloat4(ink ? ink : hot ? t.ground : framed ? t.text : t.dim));
  ImGui::PushStyleColor(ImGuiCol_Border, ImGui::ColorConvertU32ToFloat4(t.line));
  ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, framed ? 1.0f : 0.0f);
  bool hit = w > 0 ? ImGui::Button(label, ImVec2(w, 0)) : ImGui::SmallButton(label);
  ImGui::PopStyleVar();
  ImGui::PopStyleColor(5);
  return hit;
}

int choice(const Theme& t, const char* id, const std::vector<const char*>& names, int cur,
           const std::vector<const char*>& tips) {
  int hit = -1;
  ImGui::PushID(id);
  for (int i = 0; i < (int)names.size(); ++i) {
    if (i) ImGui::SameLine(0, 1);
    bool on = i == cur;
    ImGui::PushID(i);
    ImGui::PushStyleColor(ImGuiCol_Button, ImGui::ColorConvertU32ToFloat4(on ? t.accent2 : t.step_off));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImGui::ColorConvertU32ToFloat4(on ? t.accent2 : t.line));
    ImGui::PushStyleColor(ImGuiCol_Text, ImGui::ColorConvertU32ToFloat4(on ? t.ground : t.dim));
    if (ImGui::SmallButton(names[(size_t)i])) hit = i;
    ImGui::PopStyleColor(3);
    if ((size_t)i < tips.size() && tips[(size_t)i] && ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tips[(size_t)i]);
    ImGui::PopID();
  }
  ImGui::PopID();
  return hit;
}

void knob_face(const Theme& t, ImVec2 p, float w, float r, float f, float origin, ImU32 arc, ImU32 ink,
               const char* value, const char* label) {
  ImDrawList* dl = ImGui::GetWindowDrawList();
  ImVec2 c(p.x + w * 0.5f, p.y + r + 2);
  const float a0 = 3.14159265f * 0.75f, a1 = 3.14159265f * 2.25f;
  float thick = std::max(2.0f, r * 0.16f);
  dl->PathArcTo(c, r - thick, a0, a1, 40);
  dl->PathStroke(t.step_off, 0, thick);
  float mid = a0 + (a1 - a0) * std::clamp(origin, 0.0f, 1.0f), at = a0 + (a1 - a0) * std::clamp(f, 0.0f, 1.0f);
  dl->PathArcTo(c, r - thick, std::min(mid, at), std::max(mid, at), 32);
  dl->PathStroke(arc, 0, thick);
  dl->AddLine(c, ImVec2(c.x + std::cos(at) * (r - thick * 2.4f), c.y + std::sin(at) * (r - thick * 2.4f)), ink,
              std::max(1.5f, thick * 0.6f));
  // the value, mono, cut to the cell
  ImFont* mono = t.mono ? t.mono : ImGui::GetFont();
  float fsz = mono->FontSize * ImGui::GetIO().FontGlobalScale;
  std::string num = value;
  while (num.size() > 3 && mono->CalcTextSizeA(fsz, 1e9f, 0, num.c_str()).x > w - 2) num.pop_back();
  ImVec2 ns = mono->CalcTextSizeA(fsz, 1e9f, 0, num.c_str());
  dl->AddText(mono, fsz, ImVec2(c.x - ns.x * 0.5f, c.y + r + 2), ink, num.c_str());
  // the label, fitted: smaller first (to three quarters), only then cut
  std::string lab = label;
  ImFont* font = ImGui::GetFont();
  float lsz = ImGui::GetFontSize(), lw = font->CalcTextSizeA(lsz, 1e9f, 0, lab.c_str()).x;
  if (lw > w - 2) lsz = std::max(lsz * 0.75f, lsz * (w - 2) / lw);
  while (lab.size() > 3 && font->CalcTextSizeA(lsz, 1e9f, 0, lab.c_str()).x > w - 2) lab.pop_back();
  ImVec2 ls = font->CalcTextSizeA(lsz, 1e9f, 0, lab.c_str());
  dl->AddText(font, lsz, ImVec2(c.x - ls.x * 0.5f, c.y + r + 3 + fsz + (ImGui::GetFontSize() - lsz) * 0.5f), t.dim,
              lab.c_str());
}

bool status_dot(const Theme& t, ImU32 col) {
  (void)t;
  ImVec2 p = ImGui::GetCursorScreenPos();
  float fh = ImGui::GetFrameHeight(), rd = ImGui::GetFontSize() * 0.28f;
  ImGui::GetWindowDrawList()->AddCircleFilled(ImVec2(p.x + rd + 2, p.y + fh * 0.5f), rd, col);
  ImGui::Dummy(ImVec2(rd * 2 + 4, fh));
  return ImGui::IsItemHovered();
}

void heading(const Theme& t, const char* text, const char* tip) {
  ImGui::PushStyleColor(ImGuiCol_Text, ImGui::ColorConvertU32ToFloat4(t.dim));
  ImGui::TextUnformatted(text);
  ImGui::PopStyleColor();
  if (tip && ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tip);
}

}  // namespace kit
