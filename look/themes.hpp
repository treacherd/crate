// themes.hpp -- how the window looks, as data: a style for ImGui's own
// widgets, fonts, and the colours the custom drawing (lanes, knobs) takes.
// A theme is chosen live from the top bar; nothing else depends on which.
// The suite's, shared by every program in software/ (precession's window,
// scenelab) since 2026-12-04, so their looks cannot drift apart; the rules
// it serves are software/precession/app/DESIGN.md.
#pragma once

#include "imgui.h"

struct Theme {
  const char* name;
  ImFont* font = nullptr;  // body text
  ImFont* mono = nullptr;  // numbers, step counts, the console
  ImU32 ground;            // behind everything
  ImU32 panel;             // a column's background
  ImU32 line;              // rules and grid lines
  ImU32 text, dim;         // text, and text that matters less
  ImU32 accent;            // the one colour that means "this is live"
  ImU32 accent2;           // a second, rarer
  ImU32 step_off;          // an empty step
  ImU32 playhead;
  bool lane_tints;         // each lane its own colour (else all accent)
  float rounding;          // the custom widgets follow the style's corners
  ImU32 signal = 0;        // audio: meters, gain reduction, spectra (DESIGN.md 3)
  ImU32 hot = 0;           // a limit or a problem: over, no audio, unsaved
};

// The grid (DESIGN.md 1): every size a multiple of one unit, at `scale`
struct Grid {
  float u;       // the unit, 4 px
  float gap;     // 2u: between sections in a row
  float region;  // 3u: between a tab's regions
  float knob;    // 13u: a knob cell's width
  float stroke;  // rules and outlines
};
inline Grid grid(float scale) { return {4 * scale, 8 * scale, 12 * scale, 52 * scale, 1 * scale}; }

// Load the fonts (once, before the atlas is built), at `scale` pixels per
// point so they stay sharp on a Retina or 150% display.
void load_fonts(float scale);
// Characters beyond the bundled fonts' Latin, Greek and Cyrillic --
// Chinese, Japanese, Korean -- are added as they are first drawn, from a
// system font that has them (themes.cpp says how). Call fonts_pump() before
// each frame, ahead of the renderer's NewFrame: true means the atlas was
// baked again and its texture must be made again (GL:
// ImGui_ImplOpenGL3_DestroyFontsTexture(), which NewFrame remakes; --shot:
// GetTexDataAsRGBA32 and SetTexID again). Until then such a character
// draws as '?' for one frame. fonts_wanted(): one is waiting -- a window
// that sleeps between events should not.
bool fonts_pump();
bool fonts_wanted();
int theme_count();
Theme& theme(int i);
// Make theme i current: ImGui's style and the custom colours.
void apply_theme(int i, float scale);
// A lane's colour in theme t, for Subtrack number i.
ImU32 lane_colour(const Theme& t, int i);
