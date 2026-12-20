// themes.cpp -- see themes.hpp.
#include "themes.hpp"

#include "../src/exe_path.hpp"

#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <set>
#include <string>
#include <vector>

// stb_truetype, a private copy (as imgui_draw.cpp keeps its own): to ask a
// system font which of the wanted characters it has before the atlas
// borrows it
#define STBTT_STATIC
#define STB_TRUETYPE_IMPLEMENTATION
#if defined(__clang__) || defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#elif defined(_MSC_VER)
#pragma warning(push)
#pragma warning(disable : 4505)  // an unreferenced static function
#endif
#include "imstb_truetype.h"
#if defined(__clang__) || defined(__GNUC__)
#pragma GCC diagnostic pop
#elif defined(_MSC_VER)
#pragma warning(pop)
#endif

namespace {

ImU32 hex(unsigned rgb, int a = 255) {
  return IM_COL32((rgb >> 16) & 0xff, (rgb >> 8) & 0xff, rgb & 0xff, a);
}
ImVec4 v4(ImU32 c) { return ImGui::ColorConvertU32ToFloat4(c); }
ImVec4 v4a(ImU32 c, float a) {
  ImVec4 v = v4(c);
  v.w = a;
  return v;
}

ImFont* f_default = nullptr;
ImFont* f_plex = nullptr;
ImFont* f_plex_big = nullptr;
ImFont* f_mono = nullptr;

// ---- characters beyond the bundled fonts -------------------------------
// The bundled fonts are baked with Latin (Latin-1 and Latin Extended:
// Romanian, Polish, Czech, Vietnamese), Greek and Cyrillic. Anything else
// -- Chinese, Japanese, Korean above all -- is added as it is first drawn:
// ImGui reports a character it has no glyph for (GImFontMissingGlyph, the
// one change to the vendored ImGui), and fonts_pump() bakes the atlas again
// with every character asked for so far, each from the first system font
// that has it. Baking all of CJK up front would be tens of thousands of
// glyphs at every size; a library or a set list asks for a few hundred.

const ImWchar kBase[] = {0x0020, 0x00FF, 0x0100, 0x024F, 0x0370, 0x03FF, 0x0400, 0x052F, 0x1E00, 0x1EFF,
                         0x2000, 0x206F, 0x20A0, 0x20CF, 0x2100, 0x214F, 0x2190, 0x21FF, 0x25A0, 0x25FF, 0};

float g_scale = 1.0f;
std::set<ImWchar> g_asked;       // every character reported missing: asked for once, never again
bool g_wanted = false;           // one asked for since the last bake
ImVector<ImWchar> g_extra;       // g_asked, as glyph ranges (the atlas reads them while it bakes)

void missing_glyph(ImWchar c) {
  if (c < 0xA0 || c == 0xFFFD) return;  // controls; the replacement for what UTF-8 could not say
  if (g_asked.insert(c).second) g_wanted = true;
}

// the system fonts looked in, in order: the first with a character gives it
std::vector<std::string> system_fonts() {
#if defined(_WIN32)
  const char* w = std::getenv("WINDIR");
  const std::string d = std::string(w ? w : "C:\\Windows") + "\\Fonts\\";
  return {d + "segoeui.ttf", d + "msyh.ttc", d + "msjh.ttc", d + "YuGothR.ttc", d + "meiryo.ttc",
          d + "malgun.ttf", d + "seguisym.ttf", d + "arialuni.ttf"};
#elif defined(__APPLE__)
  return {"/System/Library/Fonts/Supplemental/Arial Unicode.ttf", "/System/Library/Fonts/Hiragino Sans GB.ttc",
          "/System/Library/Fonts/\xe3\x83\x92\xe3\x83\xa9\xe3\x82\xae\xe3\x83\x8e\xe8\xa7\x92\xe3\x82\xb4"
          "\xe3\x82\xb7\xe3\x83\x83\xe3\x82\xaf W3.ttc",  // Hiragino Kaku Gothic (Japanese)
          "/System/Library/Fonts/AppleSDGothicNeo.ttc", "/System/Library/Fonts/Apple Symbols.ttf"};
#else
  return {"/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc", "/usr/share/fonts/noto-cjk/NotoSansCJK-Regular.ttc",
          "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf"};
#endif
}

// a system font, read the first time a character is asked of it and kept
// for the program's life (the atlas borrows the bytes; CJK fonts are 20 MB
// and more, so one is read only once every font before it lacked something)
struct SystemFont {
  std::string path;
  std::vector<unsigned char> bytes;
  stbtt_fontinfo info{};
  bool read = false, ok = false;
  bool open() {
    if (read) return ok;
    read = true;
    std::ifstream in(path, std::ios::binary);  // Windows' are plain ASCII paths
    if (in) bytes.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    const int at = bytes.empty() ? -1 : stbtt_GetFontOffsetForIndex(bytes.data(), 0);
    ok = at >= 0 && stbtt_InitFont(&info, bytes.data(), at);
    if (!ok) bytes.clear();
    return ok;
  }
};
std::vector<SystemFont>& fallbacks() {
  static std::vector<SystemFont> fonts;
  if (fonts.empty())
    for (const std::string& path : system_fonts()) fonts.emplace_back().path = path;
  return fonts;
}

// merge into the font just added, at its size, every system font that gives
// one of the characters asked for that no font before it gave
void merge_fallbacks(float px) {
  if (g_extra.empty()) return;
  std::set<ImWchar> left(g_asked.begin(), g_asked.end());
  for (SystemFont& f : fallbacks()) {
    if (left.empty()) break;
    if (!f.open()) continue;
    bool gives = false;
    for (auto it = left.begin(); it != left.end();)
      if (stbtt_FindGlyphIndex(&f.info, *it)) gives = true, it = left.erase(it);
      else ++it;
    if (!gives) continue;
    ImFontConfig cfg;
    cfg.MergeMode = true;
    cfg.FontDataOwnedByAtlas = false;
    cfg.OversampleH = 1;  // CJK is dense: no sideways oversampling keeps the atlas small
    cfg.GlyphRanges = g_extra.Data;
    ImGui::GetIO().Fonts->AddFontFromMemoryTTF(f.bytes.data(), static_cast<int>(f.bytes.size()), px, &cfg);
  }
}


// The fonts ship in third_party/fonts (SIL Open Font Licence): looked for
// beside the program first (fonts/, the Windows zip's -- a copied .exe has
// no build tree), then where it was built; a missing file falls back to
// ImGui's own rather than failing.
ImFont* font(const char* file, float px) {
  ImFontConfig cfg;
  cfg.OversampleH = 2;
  cfg.GlyphRanges = kBase;
  for (const std::string& dir : {(trekk::exe_path().parent_path() / "fonts").string() + "/", std::string(GUI_FONT_DIR)}) {
    std::string path = dir + file;
    if (FILE* f = std::fopen(path.c_str(), "rb")) {
      std::fclose(f);
      ImFont* added = ImGui::GetIO().Fonts->AddFontFromFileTTF(path.c_str(), px, &cfg);
      if (added) merge_fallbacks(px);
      return added;
    }
  }
  return nullptr;
}

Theme themes[] = {
    // ImGui as it comes: the "dev project" look, for comparison.
    {"ImGui default", nullptr, nullptr, hex(0x0f0f0f), hex(0x151515), hex(0x3d3d48), hex(0xffffff), hex(0x80808a),
     hex(0x4296fa), hex(0xfa8c42), hex(0x29292f), hex(0xffffff), false, 0.0f, hex(0x7fbf7f), hex(0xff4a3d)},
    // Elektron: black, square, monospaced, one warm accent.
    {"Elektron", nullptr, nullptr, hex(0x050505), hex(0x0d0d0d), hex(0x262626), hex(0xd9d9d9), hex(0x6b6b6b),
     hex(0xff6a1f), hex(0xe8e8e8), hex(0x1a1a1a), hex(0xffffff), false, 0.0f, hex(0xb8b8b8), hex(0xff3b30)},
    // Studio: warm charcoal, soft corners, amber -- hardware in a dim room.
    {"Studio", nullptr, nullptr, hex(0x1b1a18), hex(0x23211e), hex(0x34312c), hex(0xebe4d8), hex(0x8f877a),
     hex(0xe3a142), hex(0x6fb3a8), hex(0x2c2a26), hex(0xf6efe2), true, 6.0f, hex(0xcfc6b5), hex(0xe0563c)},
    // Paper: light, ink-blue -- for daylight and a laptop on a train.
    {"Paper", nullptr, nullptr, hex(0xefebe3), hex(0xf8f6f1), hex(0xd8d2c6), hex(0x26241f), hex(0x8a8478),
     hex(0x2d5bd3), hex(0xd2502c), hex(0xe6e1d6), hex(0x26241f), true, 4.0f, hex(0x55524a), hex(0xc8322a)},
    // Trekk: the artwork's -- a deep navy ground, pastel ink, the brand
    // orange (#f58020) and blue (#2281f5) of production/artwork.
    {"Trekk", nullptr, nullptr, hex(0x10131b), hex(0x161a24), hex(0x262c3b), hex(0xe4e9f5), hex(0x7d8599),
     hex(0xf58020), hex(0x2281f5), hex(0x1e2330), hex(0xf58020), true, 3.0f, hex(0xa9c8f2), hex(0xff5a4e)},
};

}  // namespace

void load_fonts(float scale) {
  ImGuiIO& io = ImGui::GetIO();
  g_scale = scale;
  GImFontMissingGlyph = missing_glyph;
  g_extra.clear();
  if (!g_asked.empty()) {
    ImFontGlyphRangesBuilder b;
    for (ImWchar c : g_asked) b.AddChar(c);
    b.BuildRanges(&g_extra);
  }
  f_default = io.Fonts->AddFontDefault();
  merge_fallbacks(13.0f);  // ImGui's own font is 13 px
  f_plex = font("IBMPlexSans-Regular.ttf", 16.5f * scale);
  f_plex_big = font("IBMPlexSans-Regular.ttf", 22.0f * scale);
  f_mono = font("JetBrainsMono-Regular.ttf", 15.0f * scale);
  if (!f_plex) f_plex = f_default;
  if (!f_mono) f_mono = f_default;
  themes[0].font = f_default, themes[0].mono = f_default;
  themes[1].font = f_mono, themes[1].mono = f_mono;
  for (int i = 2; i < theme_count(); ++i) themes[i].font = f_plex, themes[i].mono = f_mono;
}

bool fonts_wanted() { return g_wanted; }

bool fonts_pump() {
  if (!g_wanted) return false;
  g_wanted = false;
  ImGuiIO& io = ImGui::GetIO();
  io.Fonts->Clear();
  load_fonts(g_scale);
  io.Fonts->Build();
  return true;
}

int theme_count() { return (int)(sizeof themes / sizeof themes[0]); }
Theme& theme(int i) { return themes[i]; }

ImU32 lane_colour(const Theme& t, int i) {
  if (!t.lane_tints) return t.accent;
  // pastel tints round the hue circle, the accent first (the Digitakt's lane)
  static const unsigned studio[] = {0xe3a142, 0x6fb3a8, 0xc9785d, 0x9aa66a, 0xb98fb0, 0x7d9cc4, 0xd6c27a, 0x8fb39a};
  static const unsigned paper[] = {0x2d5bd3, 0xd2502c, 0x2e8b6f, 0x8a5bb8, 0xc08a1e, 0x3a8fb5, 0xb84a6e, 0x5b7d2e};
  static const unsigned trekk[] = {0xf58020, 0x2281f5, 0xf2c6a0, 0xa9c8f2, 0xc7e3b5, 0xe8b6d0, 0xf4e3a1, 0xb9e4e6};
  const unsigned* p = t.name[0] == 'S' ? studio : t.name[0] == 'P' ? paper : trekk;
  return hex(p[i % 8]);
}

void apply_theme(int i, float scale) {
  Theme& t = themes[i];
  ImGuiStyle& s = ImGui::GetStyle();
  s = ImGuiStyle();
  if (i == 0) {
    ImGui::StyleColorsDark(&s);
    s.ScaleAllSizes(scale);
    return;
  }
  ImGui::StyleColorsDark(&s);
  if (i == 3) ImGui::StyleColorsLight(&s);
  s.WindowRounding = s.ChildRounding = s.PopupRounding = t.rounding;
  s.FrameRounding = s.GrabRounding = s.ScrollbarRounding = t.rounding;
  s.TabRounding = t.rounding;
  s.WindowBorderSize = 0.0f;
  s.ChildBorderSize = 0.0f;
  s.FrameBorderSize = i == 1 ? 1.0f : 0.0f;
  s.WindowPadding = ImVec2(14, 12);
  s.FramePadding = ImVec2(10, 5);
  s.ItemSpacing = ImVec2(10, 8);
  s.ItemInnerSpacing = ImVec2(8, 6);
  s.ScrollbarSize = 10.0f;
  s.GrabMinSize = 10.0f;

  ImVec4* c = s.Colors;
  c[ImGuiCol_Text] = v4(t.text);
  c[ImGuiCol_TextDisabled] = v4(t.dim);
  c[ImGuiCol_WindowBg] = v4(t.ground);
  c[ImGuiCol_ChildBg] = v4(t.panel);
  c[ImGuiCol_PopupBg] = v4(t.panel);
  c[ImGuiCol_Border] = v4(t.line);
  c[ImGuiCol_FrameBg] = v4(t.step_off);
  c[ImGuiCol_FrameBgHovered] = v4(t.line);
  c[ImGuiCol_FrameBgActive] = v4(t.line);
  c[ImGuiCol_Button] = v4(t.step_off);
  c[ImGuiCol_ButtonHovered] = v4(t.line);
  c[ImGuiCol_ButtonActive] = v4a(t.accent, 0.6f);
  c[ImGuiCol_Header] = v4(t.step_off);
  c[ImGuiCol_HeaderHovered] = v4(t.line);
  c[ImGuiCol_HeaderActive] = v4a(t.accent, 0.5f);
  c[ImGuiCol_SliderGrab] = v4(t.accent);
  c[ImGuiCol_SliderGrabActive] = v4(t.accent);
  c[ImGuiCol_CheckMark] = v4(t.accent);
  c[ImGuiCol_Separator] = v4(t.line);
  c[ImGuiCol_ScrollbarBg] = v4a(t.panel, 0.0f);
  c[ImGuiCol_ScrollbarGrab] = v4(t.line);
  c[ImGuiCol_TextSelectedBg] = v4a(t.accent, 0.35f);
  // the view and knob-page tabs, and the scenes/arrangement tables
  c[ImGuiCol_Tab] = v4(t.step_off);
  c[ImGuiCol_TabHovered] = v4(t.line);
  c[ImGuiCol_TabSelected] = v4a(t.accent, 0.75f);
  c[ImGuiCol_TabSelectedOverline] = v4(t.accent);
  c[ImGuiCol_TabDimmed] = v4(t.step_off);
  c[ImGuiCol_TabDimmedSelected] = v4a(t.accent, 0.5f);
  c[ImGuiCol_TableHeaderBg] = v4(t.step_off);
  c[ImGuiCol_TableBorderLight] = v4(t.line);
  c[ImGuiCol_TableRowBgAlt] = v4a(t.step_off, 0.35f);
  s.ScaleAllSizes(scale);
}
