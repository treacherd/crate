// softraster.cpp -- see softraster.hpp. Triangles, scissored, with
// barycentric colour and uv, a bilinear texture and source-over blending:
// what ImGui asks of a renderer, and no more.
#include "softraster.hpp"

#include <algorithm>
#include <cmath>

namespace {

struct V {
  float x, y, u, v, r, g, b, a;
};

V vert(const ImDrawVert& d, ImVec2 off, float s) {
  ImVec4 c = ImGui::ColorConvertU32ToFloat4(d.col);
  return {(d.pos.x - off.x) * s, (d.pos.y - off.y) * s, d.uv.x, d.uv.y, c.x, c.y, c.z, c.w};
}

float edge(const V& a, const V& b, float px, float py) { return (b.x - a.x) * (py - a.y) - (b.y - a.y) * (px - a.x); }

// A pixel exactly on an edge two triangles share belongs to one of them:
// they run that edge in opposite directions, so this picks exactly one.
bool owns(const V& a, const V& b) { return (b.y - a.y) > 0 || ((b.y - a.y) == 0 && (b.x - a.x) > 0); }

}  // namespace

void soft_render(const ImDrawData* dd, const unsigned char* atlas, int aw, int ah, int w, int h, float s,
                 std::vector<uint8_t>& out, const std::vector<SoftTexture>& extra) {
  const unsigned char* font = atlas;
  const int fw = aw, fh = ah;
  auto texel = [&](float u, float v, float* rgba) {
    float x = u * aw - 0.5f, y = v * ah - 0.5f;
    int x0 = (int)std::floor(x), y0 = (int)std::floor(y);
    float fx = x - x0, fy = y - y0;
    float acc[4] = {0, 0, 0, 0};
    for (int j = 0; j < 2; ++j)
      for (int i = 0; i < 2; ++i) {
        int xx = std::clamp(x0 + i, 0, aw - 1), yy = std::clamp(y0 + j, 0, ah - 1);
        float wgt = (i ? fx : 1 - fx) * (j ? fy : 1 - fy);
        const unsigned char* p = atlas + ((size_t)yy * aw + xx) * 4;
        for (int k = 0; k < 4; ++k) acc[k] += wgt * p[k] / 255.0f;
      }
    for (int k = 0; k < 4; ++k) rgba[k] = acc[k];
  };

  for (int n = 0; n < dd->CmdListsCount; ++n) {
    const ImDrawList* cl = dd->CmdLists[n];
    for (const ImDrawCmd& cmd : cl->CmdBuffer) {
      if (cmd.UserCallback) continue;
      atlas = font, aw = fw, ah = fh;
      for (const SoftTexture& x : extra)
        if (x.id == cmd.GetTexID() && x.rgba) atlas = x.rgba, aw = x.w, ah = x.h;
      int cx0 = std::max(0, (int)std::floor((cmd.ClipRect.x - dd->DisplayPos.x) * s));
      int cy0 = std::max(0, (int)std::floor((cmd.ClipRect.y - dd->DisplayPos.y) * s));
      int cx1 = std::min(w, (int)std::ceil((cmd.ClipRect.z - dd->DisplayPos.x) * s));
      int cy1 = std::min(h, (int)std::ceil((cmd.ClipRect.w - dd->DisplayPos.y) * s));
      if (cx0 >= cx1 || cy0 >= cy1) continue;
      for (unsigned e = 0; e + 2 < cmd.ElemCount; e += 3) {
        const ImDrawIdx* ix = cl->IdxBuffer.Data + cmd.IdxOffset + e;
        V a = vert(cl->VtxBuffer[cmd.VtxOffset + ix[0]], dd->DisplayPos, s);
        V b = vert(cl->VtxBuffer[cmd.VtxOffset + ix[1]], dd->DisplayPos, s);
        V c = vert(cl->VtxBuffer[cmd.VtxOffset + ix[2]], dd->DisplayPos, s);
        float area = edge(a, b, c.x, c.y);
        if (area == 0) continue;
        if (area < 0) std::swap(b, c), area = -area;
        int x0 = std::max(cx0, (int)std::floor(std::min({a.x, b.x, c.x})));
        int x1 = std::min(cx1, (int)std::ceil(std::max({a.x, b.x, c.x})));
        int y0 = std::max(cy0, (int)std::floor(std::min({a.y, b.y, c.y})));
        int y1 = std::min(cy1, (int)std::ceil(std::max({a.y, b.y, c.y})));
        bool oa = owns(b, c), ob = owns(c, a), oc = owns(a, b);
        for (int py = y0; py < y1; ++py)
          for (int px = x0; px < x1; ++px) {
            float fx = px + 0.5f, fy = py + 0.5f;
            float w0 = edge(b, c, fx, fy), w1 = edge(c, a, fx, fy), w2 = edge(a, b, fx, fy);
            if (w0 < 0 || w1 < 0 || w2 < 0) continue;
            if ((w0 == 0 && !oa) || (w1 == 0 && !ob) || (w2 == 0 && !oc)) continue;
            w0 /= area, w1 /= area, w2 /= area;
            float u = a.u * w0 + b.u * w1 + c.u * w2, v = a.v * w0 + b.v * w1 + c.v * w2;
            float t[4];
            texel(u, v, t);
            float sr = (a.r * w0 + b.r * w1 + c.r * w2) * t[0];
            float sg = (a.g * w0 + b.g * w1 + c.g * w2) * t[1];
            float sb = (a.b * w0 + b.b * w1 + c.b * w2) * t[2];
            float sa = (a.a * w0 + b.a * w1 + c.a * w2) * t[3];
            if (sa <= 0) continue;
            uint8_t* d = &out[((size_t)py * w + px) * 4];
            d[0] = (uint8_t)std::lround(std::clamp(sr * sa * 255.0f + d[0] * (1 - sa), 0.0f, 255.0f));
            d[1] = (uint8_t)std::lround(std::clamp(sg * sa * 255.0f + d[1] * (1 - sa), 0.0f, 255.0f));
            d[2] = (uint8_t)std::lround(std::clamp(sb * sa * 255.0f + d[2] * (1 - sa), 0.0f, 255.0f));
            d[3] = 255;
          }
      }
    }
  }
}
