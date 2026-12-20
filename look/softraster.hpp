// softraster.hpp -- an ImGui frame drawn into an image on the CPU, with no
// window and no graphics card: what --shot uses to show the GUI from a
// session that cannot open one (Claude Code's, or a headless check) -- in
// precession's window and in scenelab.
#pragma once

#include <cstdint>
#include <vector>

#include "imgui.h"

// A texture an ImGui::Image draws, by its id: RGBA8, `rows` in GL's order
// (bottom row first) so the uvs the window gives a GL texture read it the
// same way here.
struct SoftTexture {
  ImTextureID id;
  const unsigned char* rgba;
  int w, h;
};

// Draw `dd` into `out` (w x h, RGBA8), which should already hold the
// background. The font atlas is the texture for any id not in `extra`:
// RGBA32, as GetTexDataAsRGBA32 gives it. fb_scale: pixels per ImGui unit.
// `extra`: the images (scenelab's picture), drawn from their pixels.
void soft_render(const ImDrawData* dd, const unsigned char* atlas, int aw, int ah, int w, int h, float fb_scale,
                 std::vector<uint8_t>& out, const std::vector<SoftTexture>& extra = {});
