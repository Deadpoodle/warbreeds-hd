// CPU presenter for the 8-bit layers, used when Direct3D is unavailable or switched off.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace render::software {

// Maps the same destination rectangles as the mouse hit tests. Clipping a
// partially visible cursor must not move its hotspot or stretch its image.
// Scaling is "sharp bilinear", like Direct3D's default filter: whole pixels
// stay crisp and only the edges between them are blended.
struct Surface {
    int width = 0, height = 0;
    std::vector<uint32_t> pixels;

    void begin(int w, int h) {
        width = w;
        height = h;
        pixels.assign(size_t(w) * h, 0);
    }

    void blit(const std::vector<uint8_t>& src, int w, int h, const uint32_t* palette, bool transparent,
              double sx, double sy, double sw, double sh, int dx, int dy, int dw, int dh) {
        if (w <= 0 || h <= 0 || src.size() < size_t(w) * h || dw <= 0 || dh <= 0) return;
        const int left = std::max(dx, 0), right = std::min(dx + dw, width);
        const int top = std::max(dy, 0), bottom = std::min(dy + dh, height);
        if (left >= right || top >= bottom) return;
        // Alpha in the top byte; index 0 is see-through in the overlay layers.
        uint32_t colour[256];
        for (int i = 0; i < 256; ++i) colour[i] = palette[i] | 0xff000000u;
        if (transparent) colour[0] = 0;

        columns.resize(right - left);
        for (int x = left; x < right; ++x) columns[x - left] = sample(x - dx, sx, sw, dw, w);
        rows[0].index = rows[1].index = -1;
        for (int y = top; y < bottom; ++y) {
            const Sample s = sample(y - dy, sy, sh, dh, h);
            const uint32_t* a = row(s.a, s.b, src, w, colour);
            const uint32_t* b = s.f ? row(s.b, s.a, src, w, colour) : a;
            uint32_t* out = pixels.data() + size_t(y) * width + left;
            const int n = right - left;
            if (!transparent) {
                if (s.f) for (int x = 0; x < n; ++x) out[x] = mix(a[x], b[x], s.f) & 0xffffff;
                else for (int x = 0; x < n; ++x) out[x] = a[x] & 0xffffff;
                continue;
            }
            for (int x = 0; x < n; ++x) {
                const uint32_t c = s.f ? mix(a[x], b[x], s.f) : a[x];
                const uint32_t alpha = c >> 24;
                if (alpha >= 254) out[x] = c & 0xffffff;
                else if (alpha) out[x] = (c & 0xffffff) + mix(out[x], 0, alpha + 1);
            }
        }
    }

private:
    struct Sample {
        int a, b;    // the two source pixels
        uint32_t f;  // weight of b, 0 to 256
    };
    struct Row {
        int index = -1;
        std::vector<uint32_t> px;
    };
    std::vector<Sample> columns;
    Row rows[2];  // source rows already scaled across; neighbouring lines share them

    static uint32_t mix(uint32_t a, uint32_t b, uint32_t f) {
        const uint32_t rb = ((a & 0xff00ff) * (256 - f) + (b & 0xff00ff) * f) >> 8;
        const uint32_t ag = ((a >> 8) & 0xff00ff) * (256 - f) + ((b >> 8) & 0xff00ff) * f;
        return (rb & 0xff00ff) | (ag & 0xff00ff00);
    }

    static Sample sample(int i, double start, double size, int dest, int limit) {
        const double u = start + (i + 0.5) * size / dest - 0.5, whole = std::floor(u);
        const double scale = std::max(1.0, dest / size);
        const double f = std::clamp((u - whole - 0.5) * scale + 0.5, 0.0, 1.0);
        // Stay inside the source rectangle: its neighbours belong to other elements.
        const int lo = std::clamp(int(std::floor(start)), 0, limit - 1);
        const int hi = std::clamp(int(std::ceil(start + size)) - 1, lo, limit - 1);
        Sample s{std::clamp(int(whole), lo, hi), std::clamp(int(whole) + 1, lo, hi), uint32_t(f * 256 + 0.5)};
        if (s.f == 256) s = {s.b, s.b, 0};
        if (s.a == s.b) s.f = 0;
        return s;
    }

    const uint32_t* row(int index, int keep, const std::vector<uint8_t>& src, int w, const uint32_t* colour) {
        for (Row& r : rows)
            if (r.index == index) return r.px.data();
        Row& r = rows[0].index == keep ? rows[1] : rows[0];
        r.index = index;
        r.px.resize(columns.size());
        const uint8_t* in = src.data() + size_t(index) * w;
        for (size_t x = 0; x < columns.size(); ++x) {
            const Sample& c = columns[x];
            r.px[x] = c.f ? mix(colour[in[c.a]], colour[in[c.b]], c.f) : colour[in[c.a]];
        }
        return r.px.data();
    }
};

}  // namespace render::software
