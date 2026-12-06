// window.hpp -- crate's window (app.hpp) on a screen, or drawn into PNGs
// with no screen (--shot), as scenelab's are.
#pragma once

#include <string>

namespace crate {

// the window over the catalogue file (made by a rescan or a dropped folder
// if it is not there yet)
int run_window(const std::string& catalogue, const std::string& stick = "");
// PNGs of the window in DIR, LIBRARY and CHECKS in every theme, w x h
// points at twice the pixels
int run_shot(const std::string& catalogue, const std::string& dir, int w, int h, const std::string& stick = "");

}  // namespace crate
