// No game assets or Windows SDK required.
#include "../../src/render/software.h"
#include <cassert>

int main() {
    render::software::Surface screen;
    uint32_t palette[256] = {5, 10, 20, 30, 40};
    screen.begin(6, 4);
    // 2x2 world scaled to 4x4 with black bars. Index zero is opaque here.
    screen.blit({0, 1, 2, 3}, 2, 2, palette, false, 0, 0, 2, 2, 1, 0, 4, 4);
    assert((screen.pixels == std::vector<uint32_t>{
        0,5,5,10,10,0, 0,5,5,10,10,0, 0,20,20,30,30,0, 0,20,20,30,30,0}));
    // The HUD is independently positioned. Its zero index must be transparent.
    screen.blit({4, 0}, 2, 1, palette, true, 0, 0, 2, 1, 2, 1, 4, 1);
    assert(screen.pixels[8] == 40 && screen.pixels[9] == 40 && screen.pixels[10] == 10);
    // Cursor hotspot just inside the upper left corner. Clip both axes.
    screen.blit({1, 2, 3, 4}, 2, 2, palette, true, 0, 0, 2, 2, -1, -1, 2, 2);
    assert(screen.pixels[0] == 40 && screen.pixels[1] == 5 && screen.pixels[6] == 0);
    // Smooth zoom uses a fractional source box, independent of layer size.
    screen.begin(4, 1);
    screen.blit({1, 2, 3, 4}, 4, 1, palette, false, 0.75, 0, 2, 1, 0, 0, 4, 1);
    // A destination pixel that straddles two source pixels blends them.
    assert((screen.pixels == std::vector<uint32_t>{15,20,25,30}));
    screen.blit({}, 2, 2, palette, true, 0, 0, 2, 2, 0, 0, 2, 2);
    assert(screen.pixels[0] == 15);
    // 1.5x: whole pixels stay crisp and only the shared edge is mixed.
    screen.begin(3, 1);
    screen.blit({1, 3}, 2, 1, palette, false, 0, 0, 2, 1, 0, 0, 3, 1);
    assert((screen.pixels == std::vector<uint32_t>{10,20,30}));
    // The edge of a see-through layer fades into what is below it.
    screen.begin(3, 1);
    screen.pixels.assign(3, 100);
    screen.blit({0, 4}, 2, 1, palette, true, 0, 0, 2, 1, 0, 0, 3, 1);
    assert(screen.pixels[0] == 100 && screen.pixels[1] > 60 && screen.pixels[1] < 75 && screen.pixels[2] == 40);
    // Pixels outside the source box belong to other elements and must not bleed in.
    screen.begin(3, 1);
    screen.blit({4, 1, 1, 4}, 4, 1, palette, false, 1, 0, 2, 1, 0, 0, 3, 1);
    assert((screen.pixels == std::vector<uint32_t>{10,10,10}));
}
