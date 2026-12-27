// CPU presenter for the 8-bit layers when Direct3D is unavailable (e.g. Wine on macOS).
#pragma once
#include <algorithm>
#include <cstdint>
#include <vector>

namespace render::software {

// Map the same destination rectangles as the mouse hit tests. Clipping a
// partially visible cursor must not move its hotspot or stretch its image.
struct Surface {
    int width = 0, height = 0;
    std::vector<uint32_t> pixels;
    std::vector<int> columns;

    void begin(int w, int h) {
        width = w;
        height = h;
        pixels.assign(size_t(w) * h, 0);
        columns.resize(w);
    }

    void blit(const std::vector<uint8_t>& src, int w, int h, const uint32_t* palette, bool transparent,
              double sx, double sy, double sw, double sh, int dx, int dy, int dw, int dh) {
        if (w <= 0 || h <= 0 || src.size() < size_t(w) * h || dw <= 0 || dh <= 0) return;
        const int left = std::max(dx, 0), right = std::min(dx + dw, width);
        const int top = std::max(dy, 0), bottom = std::min(dy + dh, height);
        if (left >= right || top >= bottom) return;
        for (int x = left; x < right; ++x)
            columns[x] = std::clamp(int(sx + (x - dx) * sw / dw), 0, w - 1);
        for (int y = top; y < bottom; ++y) {
            const int row = std::clamp(int(sy + (y - dy) * sh / dh), 0, h - 1);
            const uint8_t* in = src.data() + size_t(row) * w;
            uint32_t* out = pixels.data() + size_t(y) * width;
            if (transparent) {
                for (int x = left; x < right; ++x)
                    if (uint8_t index = in[columns[x]]) out[x] = palette[index];
            } else {
                for (int x = left; x < right; ++x) out[x] = palette[in[columns[x]]];
            }
        }
    }
};

}  // namespace render::software
