// Test build only (EXTRA_SRC): a small multiplayer match built in the game's memory,
// without the game's data: humans on one team, computer players (PLAYERS, HUMANS,
// BOTS, CHOICES; 2 and 2 of 4 by default), made-up unit
// stats, a flat map. The game's own set-up, AI and turns run on it, and commands
// loop back as if received. Started from headless.cpp's message box, i.e. once the
// game has initialised and found its data missing.
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <deque>
#include <string>
#include <vector>
#include "../../src/pathing.h"
#include "../../src/voices.h"
#include "../../src/mpbots.h"

namespace mpbots { void TestDump(const char* file); void TestChoices(int seed); }
namespace {
FILE* g_out;
template <class T> T& At(uintptr_t a) { return *(T*)a; }
template <class T> T& F(void* p, int o) { return *(T*)((char*)p + o); }
void Out(const char* f, ...) {
    va_list a; va_start(a, f); vfprintf(g_out, f, a); va_end(a); fputc('\n', g_out); fflush(g_out);
}
int Env(const char* n, int d) { const char* v = getenv(n); return v && *v ? atoi(v) : d; }

struct Cmd { int op; std::vector<short> w; };
std::deque<Cmd> g_queue;
int g_sent[256], g_checks, g_born, g_orders;
void __fastcall FakeSend(void*, void*, char* list) {
    Cmd c; c.op = F<int>(list, 8);
    short* d = F<short*>(list, 0x10);
    c.w.assign(d, d + F<int>(list, 0x14));
    g_sent[c.op & 255]++;
    g_queue.push_back(c);
    // The other humans' machines, saying the same (or, once corrupted, something else).
    // OTHERVER: the last human has that WarBreeds HD version; 0 = no WarBreeds HD, no hello.
    if (c.op == 0x48 && c.w.size() == 2) {
        const unsigned short id = c.w[0], word = c.w[1];
        const int humans = Env("HUMANS", 2), other = Env("OTHERVER", -1);
        const bool hello = id == 0xffff && (word & 0xff00) == 0x5700, check = id >= 0xffe0 && id < 0xffe8;
        if (check) ++g_checks;
        const int me = hello ? word >> 1 & 7 : id & 7;
        for (int i = 0; i < humans && (hello || check); ++i) {
            if (i == me) continue;
            const bool odd = i == humans - 1 && other >= 0;
            if (hello) {
                if (odd && other == 0) continue;
                c.w[1] = (short)((word & ~0xe) | i << 1);
                if (odd) c.w[1] = (short)((c.w[1] & ~0xf0) | other << 4);
            } else {
                if (odd) continue;  // an older copy doesn't check
                c.w[0] = (short)(0xffe0 + i);
                c.w[1] = (short)(Env("CORRUPT", 0) && g_checks * 100 >= Env("CORRUPT", 0) ? word ^ 0x1234 : word);
            }
            g_queue.push_back(c);
        }
    }
}
int __fastcall FakeFrames(void*, void*) { return 8; }
void Loopback() {
    std::deque<Cmd> q; q.swap(g_queue);
    for (Cmd& c : q) {
        struct { uint32_t vt, time; int op; uint32_t lvt; short* d; int n, cap; } l{0x504efc, 0, c.op, 0x5030dc, c.w.data(), (int)c.w.size(), (int)c.w.size()};
        ((void(__thiscall*)(void*, void*))(0x45d339 + At<int32_t>(0x45d335)))(&l, (void*)0x578d40);
    }
}
void Jmp(uintptr_t at, void* to) {
    DWORD o; VirtualProtect((void*)at, 5, PAGE_EXECUTE_READWRITE, &o);
    At<uint8_t>(at) = 0xe9; At<int32_t>(at + 1) = (int32_t)((uintptr_t)to - at - 5);
}
void Tables() {  // plausible, not the game's
    auto s = [](uintptr_t t, int n, int v) { for (int i = 0; i < n; ++i) At<short>(t + i * 2) = (short)v; };
    auto b = [](uintptr_t t, int n, int v) { memset((void*)t, v, n); };
    auto d = [](uintptr_t t, int n, int v) { for (int i = 0; i < n; ++i) At<int>(t + i * 4) = v; };
    s(0x54e370, 74, 32); s(0x54cf08, 74, 12); s(0x54eb28, 74, 256); s(0x54cdb0, 74, 100); s(0x54c670, 74, 60);
    for (int i = 0x2c; i <= 0x3e; ++i) At<short>(0x54cdb0 + i * 2) = 500, At<short>(0x54e370 + i * 2) = 64, At<short>(0x54cf08 + i * 2) = 28;
    s(0x54cb50, 44, 1); s(0x54cb50 + 0x31 * 2, 1, 1); s(0x54d6d8, 175, 60); b(0x54d140, 44, 6); s(0x54e478, 44, 40);
    b(0x54ecf0, 44, 10); b(0x5507b0, 44, 1); d(0x54e7c0, 44, 1); s(0x54caf0, 44, 0); s(0x54c590, 44, 1); s(0x54ce48, 44, 1);
    for (int c = 0; c < 4; ++c) for (int i = 0; i < 44; ++i) At<int>(0x54d838 + (c * 44 + i) * 4) = i / 9 == c ? i : c * 9 + i % 9;
    s(0x54dec0, 19, 300); b(0x54c588, 3, 64); d(0x5507a0, 3, 1);
    d(0x54cea0, 25, 1); b(0x54ed40, 25, 5); b(0x54d2f0, 25, 5); s(0x54e958, 25, 100); s(0x54dc60, 25, 30); b(0x54eca0, 25, 1); d(0x54cd48, 25, 10);
    s(0x54e920, 25, 20); s(0x54eaf0, 25, 30);
    b(0x54ed60, 44, 30); b(0x54ed20, 25, 8); b(0x54c638, 25, 8); d(0x54c5e8, 19, 0); d(0x54e158, 19, 4); b(0x54e460, 19, 20); b(0x54e954, 3, 5);
    s(0x54e408, 44, 8); s(0x54d010, 19, 0);
    b(0x54de90, 44, 1); b(0x54ecc0, 44, 1);
    for (int i = 0; i < 44; ++i) At<uint8_t>(0x54df10 + i) = 4;
}
// NEWFILL / FREEFILL: every allocation filled with a byte, every freed one too, so
// a read of either shows as a difference between two runs with different bytes.
int g_newFill, g_freeFill;
void* __cdecl TestNew(unsigned n) {
    uint32_t* p = (uint32_t*)malloc(n + 16);
    p[0] = 0x4e455721; p[1] = n; p[2] = p[3] = 0x4e455721;
    memset(p + 4, (int)n >= Env("FILLMIN", 0) && (int)n <= Env("FILLMAX", 1 << 30) ? g_newFill : 0, n);
    return p + 4;
}
void __cdecl TestFree(void* q) {
    if (!q) return;
    uint32_t* p = (uint32_t*)q - 4;
    if (p[0] != 0x4e455721 || p[2] != 0x4e455721) return;  // the game's own, from before: left
    p[0] = 0;
    if (g_freeFill >= 0) memset(q, g_freeFill, p[1]);
    free(p);
}
__attribute__((noinline)) void DirtyStack(int byte) {
    volatile char b[120000];
    memset((void*)b, byte, sizeof b);
    __asm__ __volatile__("" : : "r"(b) : "memory");
}
uint32_t g_stage; const char* g_what = "";
LONG CALLBACK Veh(EXCEPTION_POINTERS* e) {
    DWORD c = e->ExceptionRecord->ExceptionCode;
    if (c != 0xc0000005 && c != 0xc0000094 && c != 0xc000001d) return EXCEPTION_CONTINUE_SEARCH;
    CONTEXT* x = e->ContextRecord;
    Out("CRASH %08lx at %08lx during %s (turn %d) ecx %08lx eax %08lx edx %08lx esi %08lx edi %08lx", c, x->Eip, g_what,
        g_stage, x->Ecx, x->Eax, x->Edx, x->Esi, x->Edi);
    uint32_t* s = (uint32_t*)x->Esp; std::string l;
    for (int i = 0, n = 0; i < 500 && n < 24; ++i)
        if (s[i] > 0x401000 && s[i] < 0x502000 && *(uint8_t*)(s[i] - 5) == 0xe8) { char b[16]; snprintf(b, 16, " %x", s[i]); l += b; ++n; }
    Out("  stack:%s", l.c_str());
    TerminateProcess(GetCurrentProcess(), 3);
    return 0;
}
#include "voicetest.inc"
#include "lobbytest.inc"
}  // namespace

void BotTestRun(void (*log)(const char*, ...)) {
    static bool once; if (once) return; once = true;
    std::string name = std::string("bottest-") + (getenv("BOTTEST") ? getenv("BOTTEST") : "x") + ".txt";
    g_out = fopen(name.c_str(), "wb");
    AddVectoredExceptionHandler(1, Veh);
    if (Env("VOICE", 0)) { VoiceTest(); Out("DONE"); fclose(g_out); TerminateProcess(GetCurrentProcess(), 0); }
    if (Env("LOBBY", 0)) { LobbyTest(); Out("DONE"); fclose(g_out); TerminateProcess(GetCurrentProcess(), 0); }
    const int players = Env("PLAYERS", 4);
    auto homeX = [](int i) { return 600 + (i & 1 ? Env("DIST", 1500) : 0) + (i & 4 ? Env("DIST", 1500) / 2 : 0); };
    auto homeY = [](int i) { return 600 + (i & 2 ? Env("DIST", 1500) : 0) + (i & 4 ? Env("DIST", 1500) / 2 : 0); };
    // What differs from machine to machine: heap contents, the AI preference, the FPU state.
    int machine = Env("MACHINE", 0), turns = Env("TURNS", 2000), bots = Env("BOTS", 2);
    std::vector<void*> junk;
    srand(GetTickCount() + machine * 7919);
    for (int i = 0; i < 6000; ++i) { size_t n = 8 + rand() % 3000; void* p = ((void*(__cdecl*)(unsigned))0x4eba50)(n); memset(p, rand(), n); junk.push_back(p); }
    for (size_t i = 0; i < junk.size(); ++i) if (i % 7) ((void(__cdecl*)(void*))0x4eb770)(junk[i]);
    At<uint8_t>(0x53e0f8) = (uint8_t)(machine * 3);
    if (Env("SINGLE", machine & 1)) { unsigned short cw = 0x007f; __asm__ __volatile__("fldcw %0" : : "m"(cw)); }

    if (Env("STOCK", 0)) {  // the control: the AI as it was, without mpbots' guards
        auto put = [](uintptr_t a, uint32_t v) { DWORD o; VirtualProtect((void*)a, 4, PAGE_EXECUTE_READWRITE, &o); At<uint32_t>(a) = v; };
        put(0x509734, 0x4b5fe0); put(0x509770, 0x4b8bf0);
        if (Env("STOCK", 0) > 1) for (uintptr_t a : {0x4b5f69, 0x4b5f89, 0x4b5fa9, 0x4b5fc9}) put(a, 0x53e0f8);
    }
    if (Env("NEWFILL", -1) >= 0) {
        g_newFill = Env("NEWFILL", 0); g_freeFill = Env("FREEFILL", -1);
        Jmp(0x4eba50, (void*)&TestNew); Jmp(0x4eb770, (void*)&TestFree);
    }
    g_what = "tables"; Tables();
    if (char* sh = At<char*>(0x528274)) F<short>(sh, 0x10) = 60, F<short>(sh, 0x12) = 100;  // the Gene Lab's exit
    Jmp(0x45d6e0, (void*)&FakeSend);
    At<uint32_t>(0x579260) = 0x578d40;  // the multiplayer command model
    Jmp(0x46adf0, (void*)&FakeFrames);  // the art is missing: 8 pictures of everything
    g_what = "registries";
    ((short(__cdecl*)())0x471c40)();
    ((void(__cdecl*)())0x43a6a0)();  // player bits, genes per level
    g_what = "terrain analysis";
    {
        char* ita = ((char*(__cdecl*)(unsigned))0x4eba50)(0x58);
        memset(ita, 0, 0x58);
        ((void(__thiscall*)(void*, void*))0x4a7980)(ita + 4, ita);
        ((void(__thiscall*)(void*, void*))0x4a4550)(ita + 0x1c, ita);
        F<uint32_t>(ita, 0x4c) = 0x55dd60; F<char*>(ita, 0x50) = At<char*>(0x579278); F<uint32_t>(ita, 0) = 0x50435c;
        F<char*>((void*)0x55dd60, 4) = ita;
    }
    g_what = "map size";
    ((void(__thiscall*)(void*, int, int))0x42d740)((void*)0x55dd60, 128, 128);
    char* w = At<char*>(0x579278); char* reg = At<char*>(0x57927c);
    Out("world %p registry %p", w, reg);
    g_what = "add players";
    for (int i = 0; i < players; ++i) {
        ((short(__thiscall*)(void*, int, int, int, int))0x43b850)(reg, i & 3, 0, i, 0);
        char* p = F<char*>(reg, 4 + 4 * i);
        F<short>(p, 0x4a1c) = (short)homeX(i); F<short>(p, 0x4a1e) = (short)homeY(i);
        F<short>(p, 0x48f6) = 1;
    }
    static uint32_t masks[2] = {0, 0x02020202};  // tile 0: ground, tile 1: where pods grow
    At<uint32_t*>(0x567104) = masks; At<uint32_t>(0x567108) = 2;
    g_what = "things";
    auto thing = [&](int id) { return F<char**>(w, 0x10)[id & 0xffff]; };
    auto create = [&](int owner, int type, int x, int y) {
        return ((short(__thiscall*)(void*, int, int, int, int, int, int, int))0x446db0)(w, owner, type, x, y, 1, 1, 0);
    };
    for (int i = 0; i < players; ++i) {
        int x = homeX(i), y = homeY(i), clan = i & 3;
        for (int k = 0; k < Env("SHAMANS", 3); ++k) create(i, clan * 9, x + 64 * k, y);
        for (int k = 0; k < Env("UNITS", 6); ++k) {
            int id = create(i, clan * 9 + 1 + k % 3, x + 64 * k, y + 128);
            g_what = "gizmos";
            if (id < 0xc00 && Env("GIZMO", 1)) ((void(__thiscall*)(void*, int, int))0x405230)(thing(id), 0, 1 + k % 4);
            g_what = "things";
        }
        if (Env("BASE", 1)) { g_what = "buildings"; int types[] = {0x2c, 0x2d, 0x31}; for (int k = 0; k < 3; ++k) {
            int id = create(i, types[k], x - 200 + 160 * k, y - 200);
            if (id < 0xc00) { char* t = thing(id); F<short>(t, 0x2c) = 1; F<short>(t, 0x2a) = 1; F<short>(t, 0x28) = 1; F<short>(t, 0x24) = 3000; }
        } g_what = "things"; }
        if (Env("PODS", 1)) for (int k = 0; k < 12; ++k) {
            int px = x - 250 + 64 * k, py = y - 330;
            At<uint16_t>(0x55dd68 + ((py + 16) / 64 * 96 + (px + 16) / 64) * 2) = 1;
            create(9, 0x3f + k % 3, px, py);
        }
    }
    g_what = "guide";
    ((void(__thiscall*)(void*))0x4a8030)(F<void*>((void*)0x55dd60, 4));
    { short b[4] = {0, 0, 4095, 4095}; ((void(__thiscall*)(void*, void*))0x47d3b0)((void*)0x567ef8, b); }
    g_what = "session";
    char* s = (char*)0x578d44;
    const int humans = Env("HUMANS", 2);
    for (int i = 0; i < humans; ++i) {
        char* q = s + i * 0x28;
        q[0] = 1; snprintf(q + 1, 0x17, "Player%d", i); F<int>(q, 0x18) = 101 + i; q[0x1c] = (char)(i * 2 & 3); q[0x1d] = (char)(0xbf + 8 * i); q[0x1e] = 1;
        F<short>(q, 0x24) = i == 0;  // as the lobby leaves it (0x48c9c0): set for the first row only
    }
    if (int c = Env("CHOICES", 0)) mpbots::TestChoices(c);
    F<int>(s, 0x220) = bots; F<int>(s, 0x228) = 3; F<int>(s, 0x22c) = 1; F<int>(s, 0x21c) = 1;
    F<int>((void*)0x578d40, 0x2a4) = 101 + Env("LOCAL", machine % humans);
    g_what = "SetupMP";
    At<uint8_t>(0x5792b4) = 0; At<uint16_t>(0x5792ac) = 0;
    ((void(__thiscall*)(void*))(0x47ae8c + At<int32_t>(0x47ae88)))(reg);
    At<char*>(0x579288) = ((char*(__thiscall*)(void*, int))0x43ad30)(reg, 101 + Env("LOCAL", machine % humans));
    for (int i = 0; i < 8; ++i) {
        char* p = F<char*>(reg, 4 + 4 * i); if (!p) continue;
        Out("player %d %s clan %d team %d allies %02x colour %02x cgk %d %d %d %d", i, F<uint32_t>(p, 0) == 0x509734 ? "AI" : "human",
            F<int>(p, 0x4878), F<uint8_t>(p, 0x4a30), F<uint8_t>(p, 0x18), F<uint8_t>(p, 0x484e), F<int>(p, 0x4850), F<int>(p, 0x4854), F<int>(p, 0x4858), F<int>(p, 0x485c));
    }
    Out("moves sent during set-up: %d", g_sent[0x29]);
    g_what = "turns";
    ((void(__thiscall*)(void*))0x4630e0)((void*)0x578d40);
    for (int t = 1; t <= turns; ++t) {
        g_stage = t;
        if (int every = Env("BREED", 0)) if (t % every == 0)  // the labs give birth (the owner's OnCreatureBorn runs)
            for (int i = 0, n = F<int>(w, 0x14); i < n; ++i) {
                char* q = F<char**>(w, 0x10)[i];
                if (!q || F<int>(q, 0x18) != 0x2d) continue;
                char* o = F<char*>(q, 0x20);
                int own = 0;
                for (int k = 0; k < F<int>(w, 0x14); ++k) if (char* z = F<char**>(w, 0x10)[k]) own += F<char*>(z, 0x20) == o && F<int>(z, 0x18) < 0x2c;
                if (own > 40) continue;
                F<int>(q, 0x1e8) = F<int>(o, 0x4878) * 9 + 1 + t / every % 3;
                for (int k = 0; k < 4; ++k) F<int>(q, 0x1ec + 4 * k) = k ? 100 : 1 + t / every % 4;
                g_what = "breeding"; ((void(__thiscall*)(void*))0x429350)(q); g_what = "turns"; ++g_born;
                if (t <= every * 3) {
                    int now = 0; for (int k = 0; k < F<int>(w, 0x14); ++k) if (char* z = F<char**>(w, 0x10)[k]) now += F<char*>(z, 0x20) == o && F<int>(z, 0x18) < 0x2c;
                    char* sh = At<char*>(0x528264 + (0x2d - 0x2c) * 16) + 0xc;
                    int ex = F<short>(q, 0xa) + F<short>(sh, 4), ey = F<short>(q, 0xc) + F<short>(sh, 6);
                    char* z = ((char*(__thiscall*)(void*, int, int, int, int, int, int))0x44db90)(w, 0x9999, ex, ey, 12, 16, 0);
                    Out("birth t %d owner %d type %d: %d -> %d, exit %d,%d blocked by %#x at %d,%d", t, F<short>(o, 4), F<int>(q, 0x1e8), own, now, ex, ey, z ? F<int>(z, 0x18) : -1, z ? F<short>(z, 0x14) : 0, z ? F<short>(z, 0x16) : 0);
                }
            }
        Loopback();
        if (int cap = Env("SUPPLY", 0)) for (int i = 0; i < players; ++i) if (char* p = F<char*>(reg, 4 + 4 * i)) F<short>(p, 0x487c) = (short)cap;
        if (Env("ORDERS", 1) && t % 97 == 0) {  // a human's order: 5 units go to a computer player's base
            std::vector<short> ids;
            char* p = F<char*>(reg, 4 + 4 * (t / 97 % players));
            if (p && F<uint32_t>(p, 0) != 0x509734)
                for (int i = 0; i < F<int>(w, 0x14) && ids.size() < 5; ++i)
                    if (char* q = F<char**>(w, 0x10)[i]) if (F<char*>(q, 0x20) == p && F<int>(q, 0x18) % 9 && F<int>(q, 0x18) < 0x2c) ids.push_back(F<short>(q, 0x1c));
            if (!ids.empty()) {
                struct { uint32_t vt; short* d; int n, cap; } l{0x5030dc, ids.data(), (int)ids.size(), (int)ids.size()};
                struct { uint32_t vt; short x, y; } pt{0x5031c4, (short)(600 + t * 31 % 1500), (short)(600 + t * 17 % 1500)};
                struct { uint32_t vt; void* d; int n, cap; } pl{0x5033d4, &pt, 1, 1};
                void* cmd = (void*)0x578d40;
                ((void(__thiscall*)(void*, void*, void*, int))(*(void***)cmd)[0x34 / 4])(cmd, &l, &pl, 0);
                ++g_orders;
            }
        }
        DirtyStack(machine * 0x55);
        ((void(__thiscall*)(void*))0x463080)((void*)0x578d40);
        if (t == Env("DUMP", 0)) mpbots::TestDump("dump.txt");
        if (t % 50 == 0) {
            int own[8] = {};
            for (int i = 0; i < F<int>(w, 0x14); ++i) if (char* q = F<char**>(w, 0x10)[i]) if (char* o = F<char*>(q, 0x20)) own[F<short>(o, 4) & 7]++;
            Out("t %d hash %08x rand %u own %d %d %d %d %d %d %d %d", t, pathing::StateHash(t), At<uint16_t>(0x5792ac), own[0], own[1], own[2], own[3], own[4], own[5], own[6], own[7]);
        }
        if (F<short>(reg, 0x26)) { Out("game over at %d, winner %d", t, F<short>(reg, 0x28)); break; }
    }
    int n[74] = {}, who[8] = {};
    for (int i = 0; i < F<int>(w, 0x14); ++i) if (char* t = F<char**>(w, 0x10)[i]) { int y = F<int>(t, 0x18); if (y >= 0 && y < 74) n[y]++; char* o = F<char*>(t, 0x20); if (o) who[F<short>(o, 4) & 7]++; }
    std::string l; char b[40];
    for (int i = 0; i < 74; ++i) if (n[i]) snprintf(b, 40, " %#x:%d", i, n[i]), l += b;
    Out("types:%s; per player %d %d %d %d %d %d %d %d", l.c_str(), who[0], who[1], who[2], who[3], who[4], who[5], who[6], who[7]);
    l.clear(); for (int i = 0; i < 256; ++i) if (g_sent[i]) snprintf(b, 40, " %#x:%d", i, g_sent[i]), l += b;
    Out("commands sent:%s; births %d; human orders %d", l.c_str(), g_born, g_orders);
    Out("DONE");
    fclose(g_out);
    TerminateProcess(GetCurrentProcess(), 0);
}
