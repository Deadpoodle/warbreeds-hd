// The battle slowdown of issue 1: a sound that starts at its own end.
//
// A sound is played by rewinding it (0x4c8c2b) and then calling Play (0x4c9034),
// whose Start (0x4cb9fa) first calls Stop (0x4cbb20). When the sound's last play
// has ended but its worker hasn't cleaned up yet (+0xa0 still set), Stop stores
// the device's position, the end, over the rewound one. Start then has nothing
// to play: the sound is silent, and its worker (0x4cc364), which can't finish
// while Play holds the sound's lock, wakes itself over and over until its 20 ms
// time slice is up, with the game waiting. The delay leaves more sounds not
// cleaned up, so in a big battle it fed itself: down to 1 frame a second.
//
// So a Start from Play does the Stop here and puts the rewound position back;
// the game's own Stop then finds nothing left to do. The other caller (0x4c8f0c,
// reopening the device under a sound that is still playing) needs the position
// Stop stores, and is left alone.
#include "soundfix.h"

#include <windows.h>

#include <stdint.h>

namespace soundfix {
namespace {

typedef short(__cdecl* Start_t)(char* sound, int paused);
typedef void(__cdecl* Stop_t)(char* sound);

constexpr uintptr_t kStart = 0x4cb9fa, kStop = 0x4cbb20;
constexpr uintptr_t kStartSlot = 0x509b5c, kStopSlot = 0x509b60;  // the sound's vtable
constexpr uintptr_t kPlayReturn = 0x4c9063;                       // after Play's call of Start
constexpr int kPosition = 0xdc;                                   // where the next Start plays from

short __cdecl h_Start(char* sound, int paused) {
    if ((uintptr_t)__builtin_return_address(0) == kPlayReturn) {
        int from = *(int*)(sound + kPosition);
        ((Stop_t)kStop)(sound);
        *(int*)(sound + kPosition) = from;
    }
    return ((Start_t)kStart)(sound, paused);
}

}  // namespace

bool Install() {
    static const uint8_t kCall[] = {0xff, 0x50, 0x14};  // call [eax+14h]
    if (*(uintptr_t*)kStartSlot != kStart || *(uintptr_t*)kStopSlot != kStop ||
        memcmp((void*)(kPlayReturn - sizeof kCall), kCall, sizeof kCall) != 0)
        return false;
    DWORD old;
    if (!VirtualProtect((void*)kStartSlot, 4, PAGE_READWRITE, &old)) return false;
    *(uintptr_t*)kStartSlot = (uintptr_t)&h_Start;
    VirtualProtect((void*)kStartSlot, 4, old, &old);
    return true;
}

}  // namespace soundfix
