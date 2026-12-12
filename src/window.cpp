// window.cpp -- see window.hpp. The frame loop is scenelab's (main.cpp):
// GLFW + OpenGL 3, redrawn on events, and on a timer while a scan runs.
#include "window.hpp"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <thread>
#include <vector>

#include "app.hpp"
#include "imgui.h"
#include "imgui_impl_glfw.h"
#include "imgui_impl_opengl3.h"
#include "softraster.hpp"
#include "themes.hpp"

#include <GLFW/glfw3.h>

#ifdef _WIN32
#include <windows.h>
#endif

#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb_image_write.h"

namespace crate {

namespace {
App* g_app = nullptr;

// why the window cannot open: on Windows in a box, since crate.exe is a
// windowed program there and has no console to print to
void cannot(const char* why) {
  std::fprintf(stderr, "crate: %s\n", why);
#ifdef _WIN32
  MessageBoxA(nullptr, why, "crate", MB_OK | MB_ICONERROR);
#endif
}
}

int run_window(const std::string& catalogue, const std::string& stick) {
  if (!glfwInit()) {
    cannot("no window: GLFW would not start (a desktop session is needed)");
    return 1;
  }
#ifdef __APPLE__
  const char* glsl = "#version 150";
  glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
  glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 2);
  glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
  glfwWindowHint(GLFW_OPENGL_FORWARD_COMPAT, GL_TRUE);
#else
  const char* glsl = "#version 130";
  glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
  glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 0);
#endif
  glfwWindowHint(GLFW_SCALE_TO_MONITOR, GLFW_TRUE);
  // filling the screen, as precession's window opens: a library wants the
  // table's width (1280 x 800 when it is put back down)
  glfwWindowHint(GLFW_MAXIMIZED, GLFW_TRUE);
  GLFWwindow* win = glfwCreateWindow(1280, 800, "crate", nullptr, nullptr);
  if (!win) {
    cannot("the window would not open (OpenGL 3 is needed)");
    glfwTerminate();
    return 1;
  }
  glfwMakeContextCurrent(win);
  glfwSwapInterval(1);

  App app;
  g_app = &app;
  if (!app.open(catalogue)) std::fprintf(stderr, "crate: %s\n", app.error.c_str());
  if (!stick.empty()) app.stick_to(stick), app.want_tab = 2;
  app.measure();  // the tempos of tracks not yet measured, in the background
  glfwSetDropCallback(win, [](GLFWwindow*, int n, const char** paths) {
    if (n <= 0 || !g_app) return;
    const std::filesystem::path p = std::filesystem::u8path(paths[0]);
    std::error_code ec;
    if (std::filesystem::is_directory(p, ec)) g_app->rescan(paths[0]);  // a library's folder: read it
    else if (p.extension() == ".json") {
      crate::Labels probe;
      std::string err;
      if (crate::load_labels(paths[0], probe, err)) g_app->use_labels(paths[0], true);  // labels.py's labels
      else if (crate::is_finds_store(paths[0])) g_app->use_finds(paths[0], true);       // months.py's store
      else if (g_app->open(paths[0])) g_app->measure();                                // another catalogue
    }
  });

  ImGui::CreateContext();
  ImGuiIO& io = ImGui::GetIO();
  io.IniFilename = nullptr;
  float xs = 1, ys = 1;
  glfwGetWindowContentScale(win, &xs, &ys);
#ifdef __APPLE__
  const float ui = 1.0f;
  io.FontGlobalScale = 1.0f / xs;
#else
  const float ui = xs;
#endif
  load_fonts(xs);
  apply_theme(app.theme_i, ui);
  int shown_theme = app.theme_i;
  ImGui_ImplGlfw_InitForOpenGL(win, true);
  ImGui_ImplOpenGL3_Init(glsl);

  while (!glfwWindowShouldClose(win)) {
    // a playing track's playhead moves: 30 frames a second then
    glfwWaitEventsTimeout(fonts_wanted() ? 0.0 : app.player.playing() || app.player.loading() ? 1.0 / 30
                                               : app.scanning() ? 0.1 : 0.5);
    app.pump();
    if (app.theme_i != shown_theme) apply_theme(shown_theme = app.theme_i, ui);
    if (fonts_pump()) ImGui_ImplOpenGL3_DestroyFontsTexture();  // characters first drawn last frame
    ImGui_ImplOpenGL3_NewFrame();
    ImGui_ImplGlfw_NewFrame();
    ImGui::NewFrame();
    app.draw(ui);
    ImGui::Render();
    int fw, fh;
    glfwGetFramebufferSize(win, &fw, &fh);
    glViewport(0, 0, fw, fh);
    const ImVec4 g = ImGui::ColorConvertU32ToFloat4(theme(app.theme_i).ground);
    glClearColor(g.x, g.y, g.z, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
    glfwSwapBuffers(win);
  }
  g_app = nullptr;
  ImGui_ImplOpenGL3_Shutdown();
  ImGui_ImplGlfw_Shutdown();
  ImGui::DestroyContext();
  glfwDestroyWindow(win);
  glfwTerminate();
  return 0;
}

int run_shot(const std::string& catalogue, const std::string& dir, int w, int h, const std::string& stick) {
  App app;
  app.player.no_device();   // drawn, never heard
  if (!app.open(catalogue)) {
    std::fprintf(stderr, "crate: %s\n", app.error.c_str());
    return 1;
  }
  const float fb = 2.0f;
  ImGui::CreateContext();
  ImGuiIO& io = ImGui::GetIO();
  io.IniFilename = nullptr;
  io.DisplaySize = ImVec2(static_cast<float>(w), static_cast<float>(h));
  io.DisplayFramebufferScale = ImVec2(fb, fb);
  io.BackendFlags |= ImGuiBackendFlags_RendererHasVtxOffset;
  load_fonts(fb);
  io.FontGlobalScale = 1.0f / fb;
  unsigned char* atlas;
  int aw, ah;
  io.Fonts->GetTexDataAsRGBA32(&atlas, &aw, &ah);
  io.Fonts->SetTexID((ImTextureID)0x5eed);
  auto frame = [&] {
    if (fonts_pump()) {  // characters first drawn last frame: the atlas again
      io.Fonts->GetTexDataAsRGBA32(&atlas, &aw, &ah);
      io.Fonts->SetTexID((ImTextureID)0x5eed);
    }
    io.DeltaTime = 1.0f / 60.0f;
    app.pump();  // a stick's plan, made in the background
    ImGui::NewFrame();
    app.draw(1.0f);
    ImGui::Render();
  };

  std::filesystem::create_directories(std::filesystem::u8path(dir));
  std::vector<uint8_t> px(static_cast<size_t>(w * fb) * static_cast<size_t>(h * fb) * 4);
  for (int i = 0; i < theme_count(); ++i) {
    app.theme_i = i;
    apply_theme(i, 1.0f);
    // the tabs, then LIBRARY's inbox view twice, where the inbox has tracks:
    // the ready group, and the group whose month is to type, its cell open
    for (int shot = 0; shot < 5; ++shot) {
      const int tab = shot >= 3 ? 0 : shot;
      const char* inbox_group = shot == 3 ? "ready" : "month to type";
      if (shot >= 3 && std::none_of(app.intake().items.begin(), app.intake().items.end(),
                                     [&](const IntakeItem& it) { return it.status == inbox_group; }))
        continue;
      app.want_tab = tab;
      if (shot == 0) app.by = 1, app.group = "ii";
      if (shot >= 3) app.by = 4, app.group = inbox_group, app.edit_mood(-1);
      if (tab == 1)   // a kind with an action, where it has rows: names tidied, else names to tidy
        for (const char* id : {"names", "tidied"})
          for (size_t k = 0; k < kKindCount; ++k)
            if (std::string(kKinds[k].id) == id)
              for (const Finding& f : app.report.findings)
                if (f.kind == id) app.kind = static_cast<int>(k);
      if (tab == 2 && !stick.empty()) app.stick_to(stick);
      for (int f = 0; f < 3; ++f) app.want_tab = tab, frame();
      for (int f = 0; tab == 2 && app.stick_busy() && f < 600; ++f) {  // the plan, made in the background
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
        frame();
      }
      // the player: the view's second track playing, a third of the way in,
      // its overview read (the first row is the chosen one: both show)
      if (tab == 0 && app.player.path().empty() && app.rows().size() > 1) {
        const size_t r = app.rows()[1];
        app.play_track(static_cast<long>(r), &app.rows(), app.cat.media(app.cat.tracks[r]).seconds * 0.35);
        for (int f = 0; f < 500 && app.player.loading(); ++f) {
          std::this_thread::sleep_for(std::chrono::milliseconds(10));
          frame();
        }
        for (int f = 0; f < 1000 && !app.player.overview(); ++f) {
          std::this_thread::sleep_for(std::chrono::milliseconds(10));
          frame();
        }
      }
      if (!app.rows().empty()) {  // the first row chosen, its track shown
        const size_t r = app.rows().front();
        app.selected = tab == 0 ? static_cast<long>(r) : app.report.findings[r].track;
        if (shot == 0) app.edit_mood(static_cast<long>(r));   // and its mood cell open, as typing
        if (shot == 4) app.edit_month(static_cast<long>(r));  // its month cell, as typing
      }
      for (int f = 0; f < 2; ++f) frame();
      const ImU32 g = theme(i).ground;
      for (size_t p = 0; p < px.size(); p += 4)
        px[p] = g & 0xff, px[p + 1] = (g >> 8) & 0xff, px[p + 2] = (g >> 16) & 0xff, px[p + 3] = 255;
      soft_render(ImGui::GetDrawData(), atlas, aw, ah, static_cast<int>(w * fb), static_cast<int>(h * fb), fb, px);
      std::string name = theme(i).name;
      std::replace(name.begin(), name.end(), ' ', '_');
      const char* what[] = {"_library", "_checks", "_stick", "_inbox", "_inbox_month"};
      const std::string out = dir + "/" + std::to_string(i + 1) + "_" + name + what[shot] + ".png";
      stbi_write_png(out.c_str(), static_cast<int>(w * fb), static_cast<int>(h * fb), 4, px.data(),
                     static_cast<int>(w * fb) * 4);
      std::printf("%s\n", out.c_str());
    }
  }
  ImGui::DestroyContext();
  return 0;
}

}  // namespace crate
