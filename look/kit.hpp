// kit.hpp -- the window's controls as DESIGN.md has them, shared by every
// tab of every program in software/ (precession's window, scenelab): a
// switch, an action, a choice, a heading. Anything new on screen is drawn
// with these (or a knob), so it slots in with the rest.
#pragma once

#include <vector>

#include "imgui.h"
#include "themes.hpp"

namespace kit {

ImU32 alpha(ImU32 c, float a);

// Mute red and solo green in every theme, as on a mixer and the Launch
// Control (user, 2026-10-17): the one exception to "on = accent"
// (DESIGN.md 3)
inline constexpr ImU32 kMute = IM_COL32(0xe0, 0x3c, 0x31, 0xff);
inline constexpr ImU32 kSolo = IM_COL32(0x3f, 0xb9, 0x50, 0xff);

// A switch (DESIGN.md 4): a small square, filled with the accent when on,
// outlined when off, its label beside it -- text when on, dim when off; a
// one-letter label (M, S) inside a square of its own. A line high. True
// when clicked. `on_col`: the fill when on, if not the accent (M, S).
bool switch_box(const Theme& t, const char* label, bool on, ImU32 on_col = 0);

// An action: no fill until hovered, dim text; `hot` when it needs attention
// (an unsaved mix), `framed` (and its text full) where it stands alone. Small (a line high)
// unless given a width; `ink` overrides the text colour (the UF1's pick).
bool action(const Theme& t, const char* label, bool hot = false, float w = 0, bool framed = false, ImU32 ink = 0);

// A choice: segments side by side 1 px apart, the chosen one filled with
// accent2. Returns the segment clicked, or -1. `tips`, when given, one a
// segment, shown over it.
int choice(const Theme& t, const char* id, const std::vector<const char*>& names, int cur,
           const std::vector<const char*>& tips = {});

// A knob's face (DESIGN.md 4), drawn at p in a cell w wide: the empty arc,
// the filled arc from `origin` (0..1 of the travel: 0 the minimum, the
// middle for a +/- value) to f, the pointer, the value above the label
// (mono), the label fitted -- drawn smaller, to three quarters, before it
// is cut. `arc` the fill's colour (identity, faded when its section is
// off), `ink` the value's and pointer's. The caller owns the input.
void knob_face(const Theme& t, ImVec2 p, float w, float r, float f, float origin, ImU32 arc, ImU32 ink,
               const char* value, const char* label);

// A status dot, a frame high: `col` the state (DESIGN.md 3: accent running,
// dim waiting, hot trouble); its tooltip the caller's. True when hovered.
bool status_dot(const Theme& t, ImU32 col);

// A section's or a panel's name: capitals, dim; `tip` (the explanation that
// would otherwise be a sentence on screen) on hover.
void heading(const Theme& t, const char* text, const char* tip = nullptr);

}  // namespace kit
