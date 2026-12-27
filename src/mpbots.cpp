// Computer players in multiplayer.
//
// The 1998 game is a lockstep simulation: every machine runs the whole game and
// only the humans' orders travel. Its set-up code already turns spare map players
// into computer players in multiplayer (AssignPlayers 0x43bd40, while the session's
// AI count, settings +0x220, is above 0), and the lobby already sends that count to
// everyone (0x48e500 -> 0x45d3e0). What was missing:
//   - Lobby: the options dialog hides its AI Players button in multiplayer (0x48aed7;
//     layout shift 0x48affb), the settings list its line (0x48c509), and the host's
//     Start zeroes the count (0x48d424).
//     The dialog shifts, and the list's lines, are the skirmish's then (0x48c330).
//     The lobby only has rows for humans: the computer players are drawn on the free
//     ones (see "the lobby's rows" below), and the host picks each one's clan, colour
//     and team there, as in the skirmish.
//   - Set-up: in multiplayer a converted player gets no clan, technology, colour or
//     aggression of its own (the skirmish does that in ApplySlotToPlayer 0x43c130),
//     and computer players aren't allied. HookPostSetup does both just before
//     PostSetupAI: they share a team no human uses, unless
//     the host picked another.
//   - The AI thinks on every machine. Most of its orders call the executors directly,
//     but three moves go through the command model (Think -> 0x44ccd0, OnCreatureBorn
//     and PostSetup -> 0x4a1d70), which in multiplayer would send each of them once
//     per machine. While the AI runs, CMultiPlayer's vtable is swapped for a copy
//     whose Move and SetRallyPoint run at once, as in single player.
//   - The AI's timers add a preference byte of this machine ([0x53e0f8]): 0 in
//     multiplayer.
//   - The simulation has x87 floats, and the control word (24, 53 or 64 bits kept) is
//     whatever DirectX and the drivers left on that machine: it is pinned while the
//     game is set up, a turn runs or an order is carried out. Pinned only while the AI
//     thought, a match with 6 computer players still came apart, at turn 11050.
//   - The game reads memory it never set. Found by running the same match with
//     different bytes in new memory (tests/mpbots): the AI's decisions depended on a
//     field of the Gene Lab (0x228 bytes, allocated at 0x447e85) its constructor
//     leaves as it was. In multiplayer every allocation is cleared, so whatever
//     nobody set is 0 on every machine.
//
// Desync check: every kCheckTurns turns each machine sends a hash of its simulation
// through the command stream (SetStance on thing 0xffe0 + slot, which the stock
// executor ignores). A difference is logged, told to the player, and the state of
// both machines around that turn is written to WarBreedsHD-desync-*.txt; comparing
// the two files shows the first thing that went apart.
#include "mpbots.h"

#include <windows.h>
#include <stdio.h>
#include <string.h>

#include <deque>
#include <string>
#include <vector>

#include "lang.h"
#include "pathing.h"

namespace mpbots {
namespace {

void (*g_log)(const char*, ...);
std::string g_dir;

template <class T>
T& F(void* p, int off) { return *(T*)((char*)p + off); }

constexpr uintptr_t kCommands = 0x579260, kMultiPlayer = 0x578d40, kSettings = kMultiPlayer + 4;
constexpr uintptr_t kMpVtbl = 0x504f04;
constexpr int kMpSlots = 0xd8 / 4, kVMove = 0x34 / 4, kVRally = 0x4c / 4, kVSetStance = 0xa0 / 4, kVLocalSlot = 0xd0 / 4;
constexpr uintptr_t kRegistry = 0x57927c, kLocalPlayer = 0x579288, kWorld = 0x579278;
constexpr uintptr_t kRandIndex = 0x5792b4, kRandCount = 0x5792ac;
constexpr int kSlotSize = 0x28, kSlotClan = 0x1c, kSlotTeam = 0x1e;  // settings: tPlayerSlot[8], [0] used
constexpr int kAiCount = 0x220, kNativeCgk = 0x228, kForeignCgk = 0x22c;
constexpr int kClan = 0x4878, kTeam = 0x4a30, kAllyMask = 0x18, kAlive = 0x48f6, kColour = 0x484e;
constexpr uintptr_t kAlloc = 0x4ecd10, kRallyExec = 0x461c00;

bool Multiplayer() { return *(uintptr_t*)kCommands == kMultiPlayer; }
char* Player(int i) {
    char* r = *(char**)kRegistry;
    return r ? F<char*>(r, 4 + 4 * i) : nullptr;
}
bool IsHuman(char* p) { return ((int(__thiscall*)(void*))(*(void***)p)[0x7c / 4])(p) != 0; }

bool Write(uintptr_t at, const void* bytes, size_t n) {
    DWORD old;
    if (!VirtualProtect((void*)at, n, PAGE_EXECUTE_READWRITE, &old)) return false;
    memcpy((void*)at, bytes, n);
    VirtualProtect((void*)at, n, old, &old);
    FlushInstructionCache(GetCurrentProcess(), (void*)at, n);
    return true;
}
bool CallsTo(uintptr_t site, uintptr_t target) {
    return *(uint8_t*)site == 0xe8 && site + 5 + *(int32_t*)(site + 1) == target;
}
bool PatchCall(uintptr_t site, uintptr_t expect, void* hook) {
    if (!CallsTo(site, expect)) return false;
    int32_t rel = (int32_t)((uintptr_t)hook - (site + 5));
    return Write(site + 1, &rel, 4);
}
bool PatchSlot(uintptr_t slot, uintptr_t expect, void* hook) {
    return *(uintptr_t*)slot == expect && Write(slot, &hook, 4);
}
bool PatchBytes(uintptr_t at, std::initializer_list<uint8_t> expect, std::initializer_list<uint8_t> bytes) {
    return memcmp((void*)at, expect.begin(), expect.size()) == 0 && Write(at, bytes.begin(), bytes.size());
}

// --- while the AI runs ----------------------------------------------------------

uint8_t g_aiPref;  // read by the AI's four timers in place of [0x53e0f8]
void* g_directTable[1 + kMpSlots];  // [0] = the RTTI pointer in front of the vtable
int g_depth;

void __fastcall DirectMove(void* cmd, void*, void* ids, void* pts, int tolerance) {
    pathing::ExecuteMove(cmd, ids, pts, tolerance);
}
void __fastcall DirectRally(void*, void*, int lab, void* pts, int flag) {
    ((void(__stdcall*)(int, void*, int))kRallyExec)(lab, pts, flag);
}

struct FloatScope {
    bool mp;
    unsigned short cw = 0;
    FloatScope() : mp(Multiplayer()) {
        if (!mp) return;
        __asm__ __volatile__("fnstcw %0" : "=m"(cw));
        unsigned short pinned = 0x027f;  // 53 bits, to nearest, no exceptions: the C runtime's default
        __asm__ __volatile__("fldcw %0" : : "m"(pinned));
    }
    ~FloatScope() {
        if (mp) __asm__ __volatile__("fldcw %0" : : "m"(cw));
    }
    FloatScope(const FloatScope&) = delete;
};

// CommandModel::GameTurn 0x463080 (its first 6 bytes, inc [ecx+0x238], become a jump here).
void __fastcall HookGameTurn(void* cmd, void*) {
    FloatScope pinned;
    ++F<int>(cmd, 0x238);
    ((void(__thiscall*)(void*))0x463086)(cmd);
}
// An order carried out: 0x45ab10(command list, command model), on arrival or from the queue.
void __fastcall HookExecute(void* list, void*, void* cmd) {
    FloatScope pinned;
    ((void(__thiscall*)(void*, void*))0x45ab10)(list, cmd);
}
// The map's load (its terrain analysis too) and the players' set-up.
int __fastcall HookLoadMap(void* game, void*, void* path, int kind) {
    FloatScope pinned;
    return ((int(__thiscall*)(void*, void*, int))0x480610)(game, path, kind);
}
void __fastcall HookSetupMp(void* registry, void*) {
    FloatScope pinned;
    ((void(__thiscall*)(void*))0x43bd00)(registry);
}

struct AiScope {
    FloatScope pinned;
    bool mp;
    AiScope() : mp(pinned.mp) {
        g_aiPref = mp ? 0 : *(uint8_t*)0x53e0f8;
        if (!mp) return;
        if (g_depth++ == 0) *(void***)kMultiPlayer = g_directTable + 1;
    }
    ~AiScope() {
        if (!mp) return;
        if (--g_depth == 0) *(uintptr_t*)kMultiPlayer = kMpVtbl;
    }
    AiScope(const AiScope&) = delete;
};

constexpr uintptr_t kAiVtbl = 0x509734;
constexpr uintptr_t kThink = 0x4b5fe0, kCreatureBorn = 0x4b8bf0, kPostSetup = 0x43cc90;

void __fastcall HookThink(void* ai, void*) {
    AiScope scope;
    ((void(__thiscall*)(void*))kThink)(ai);
}
void __fastcall HookCreatureBorn(void* ai, void*, void* lab, void* creature) {
    AiScope scope;
    ((void(__thiscall*)(void*, void*, void*))kCreatureBorn)(ai, lab, creature);
}

// The C runtime's allocator (size, call the new handler), under both operator new
// 0x4eba50 and malloc 0x4eccf0.
void* __cdecl HookAlloc(unsigned n, int handler) {
    void* p = ((void*(__cdecl*)(unsigned, int))kAlloc)(n, handler);
    if (p && Multiplayer()) memset(p, 0, n);
    return p;
}

// --- a crash in the 1998 AI --------------------------------------------------------
// AssignSquadGoals 0x4b97b0 keeps each map row's best region (score >= 0). When no
// region of the first row qualifies (all negative or not a number), it follows a
// pointer that was never set: a loop index (crash at 0x4b99a1); on a later row it
// follows the previous row's and never ends. Seen in long fights (tests/mpbots).
// Such a score now counts as 0: other scores rank as before.
constexpr uintptr_t kScoreCompare = 0x4b996f;  // ... 0x4b9975
int g_badScores;
double __cdecl FixScore(double v);
double(__cdecl* g_fixScore)(double) = &FixScore;

double __cdecl FixScore(double v) {
    if (v >= 0) return v;
    if (g_badScores++ == 0) g_log("bots: a region's score was %s: counted as 0 (turn %d)", v < 0 ? "negative" : "not a number",
                                  ((int(__cdecl*)())0x4708b0)());
    return 0;
}

// st(0) = the score; ends as the code it replaces: fcom qword [esp+0x24]; fnstsw ax.
__attribute__((naked)) void ScoreStub() {
    __asm__ __volatile__(
        "ftst\n fnstsw %%ax\n testb $1, %%ah\n jz 1f\n"
        "pushl %%ecx\n pushl %%edx\n subl $8, %%esp\n fstpl (%%esp)\n call *%0\n addl $8, %%esp\n popl %%edx\n popl %%ecx\n"
        "1: fcoml 0x24(%%esp)\n fnstsw %%ax\n pushl $0x4b9975\n ret\n"
        : : "m"(g_fixScore));
}

// --- the host's choices for each computer player ---------------------------------

// Shared with the other players in the session settings, which any change sends
// whole (0x234 bytes, 0x45d3e0): in the last 16 bytes of the map path's 80-byte
// buffer (+0x170), where a path only comes if it is over 63 characters long; the
// choices are then not there and everything is automatic, on every machine alike.
//   "BO", then for each of 7 a big-endian u16: check, clan, team, colour (4 bits each).
constexpr int kBots = 7, kChoices = 0x1b0;
constexpr int kAuto = 15, kRandomClan = 4;

struct Choice {
    int clan = kRandomClan;  // 0..3, 4 = random
    int team = kAuto;        // 0 = none, 1..4, 15 = the computer players' own
    int colour = kAuto;      // 0..7, 15 = one nobody has
};
Choice g_choices[kBots];  // the host's

char* Settings() { return (char*)kSettings; }
char* HumanSlot(int i) { return Settings() + i * kSlotSize; }  // in use when [0] is 1
bool Hosting() { return *(short*)(kMultiPlayer + 0x2d0) == 1; }

void Encode(const Choice* c, uint8_t out[16]) {
    out[0] = 'B', out[1] = 'O';
    for (int k = 0; k < kBots; ++k) {
        int check = c[k].clan ^ c[k].team ^ c[k].colour ^ 9 ^ k;
        out[2 + 2 * k] = (uint8_t)(check << 4 | c[k].clan);
        out[3 + 2 * k] = (uint8_t)(c[k].team << 4 | c[k].colour);
    }
}
// From the settings, on every machine; anything unexpected is all automatic.
void Decode(Choice out[kBots]) {
    const uint8_t* b = (const uint8_t*)Settings() + kChoices;
    Choice c[kBots];
    for (int k = 0; k < kBots; ++k) out[k] = Choice();
    if (b[0] != 'B' || b[1] != 'O') return;
    for (int k = 0; k < kBots; ++k) {
        int check = b[2 + 2 * k] >> 4;
        c[k].clan = b[2 + 2 * k] & 15, c[k].team = b[3 + 2 * k] >> 4, c[k].colour = b[3 + 2 * k] & 15;
        if (check != (c[k].clan ^ c[k].team ^ c[k].colour ^ 9 ^ k) || c[k].clan > kRandomClan ||
            (c[k].team > 4 && c[k].team != kAuto) || (c[k].colour > 7 && c[k].colour != kAuto))
            return;
    }
    for (int k = 0; k < kBots; ++k) out[k] = c[k];
}

// What the choices come to, given the humans' slots: the same on every machine.
struct Bot {
    int clan;    // 0..3, 4 = random
    int team;    // 0..5 (5: the humans use all four)
    int colour;  // 0..7
};
int ColourIndex(int c) { return c >= 0xbf && c <= 0xf7 && (c - 0xbf) % 8 == 0 ? (c - 0xbf) / 8 : -1; }
void HumanColours(bool taken[8]) {
    for (int i = 0; i < 8; ++i) {
        int c = HumanSlot(i)[0] == 1 ? ColourIndex((uint8_t)HumanSlot(i)[0x1d]) : -1;
        if (c >= 0) taken[c] = true;
    }
}
void Resolve(Bot out[kBots]) {
    Choice c[kBots];
    Decode(c);
    bool team[256] = {}, colour[8] = {};
    for (int i = 0; i < 8; ++i)
        if (HumanSlot(i)[0] == 1) team[(uint8_t)HumanSlot(i)[kSlotTeam]] = true;
    int own = 1;
    while (own < 5 && team[own]) ++own;
    HumanColours(colour);
    for (int k = 0; k < kBots; ++k) {
        out[k] = {c[k].clan, c[k].team == kAuto ? own : c[k].team, -1};
        if (c[k].colour != kAuto && !colour[c[k].colour]) colour[out[k].colour = c[k].colour] = true;
    }
    const uint8_t spares[8] = {7, 4, 2, 1, 5, 3, 6, 0};  // the order the skirmish hands them out in
    for (int k = 0; k < kBots; ++k) {
        if (out[k].colour >= 0) continue;
        out[k].colour = 0;
        for (int s : spares)
            if (!colour[s]) {
                colour[out[k].colour = s] = true;
                break;
            }
    }
}

// --- the lobby's rows ---------------------------------------------------------------
// SMultiSetup (0x508214) in multiplayer (+0x292e): eight rows, one per session slot,
// drawn for the slots a human has (0x48cde0 finds it, 0 = free). The computer players
// take the free slots' rows, in order: the calls to 0x48cde0 that draw, space and
// compare the rows get a made-up slot for them. The slots themselves stay free, for
// a player who joins; the computer players then move down.

constexpr uintptr_t kFindSlot = 0x48cde0;
constexpr int kLobbyMultiplayer = 0x292e, kLobbyMapLoaded = 0x292c, kLobbyRows = 0x2968;
constexpr int kReadyIcons = 0x263c, kTeamIcons = 0x279c, kColourIcons = 0x237c, kClanIcons = 0x24dc, kIconSize = 0x2c;

int HumanCount() {
    int n = 0;
    for (int i = 0; i < 8; ++i) n += HumanSlot(i)[0] == 1;
    return n;
}
// How many will play: the map's places left, as AssignPlayers does it. The lobby's
// map preview has loaded the map's players into the registry.
int BotCount(void* lobby) {
    int n = F<int>((void*)kSettings, kAiCount), humans = HumanCount(), places = 0;
    if (lobby && F<short>(lobby, kLobbyMapLoaded))
        for (int i = 0; i < 8; ++i) places += Player(i) != nullptr;
    if (places && n > places - humans) n = places - humans;
    if (n > 8 - humans) n = 8 - humans;
    return n < 0 ? 0 : n > kBots ? kBots : n;
}
// The computer player shown on session slot w's row, or -1.
int BotOnSlot(void* lobby, int w) {
    if (w < 0 || w > 7 || HumanSlot(w)[0] == 1) return -1;
    int k = 0;
    for (int r = 0; r < 8; ++r) {
        int at = F<uint8_t>(lobby, kLobbyRows + 2 * r);
        if (at == w) return k < BotCount(lobby) ? k : -1;
        if (at < 8 && HumanSlot(at)[0] != 1) ++k;
    }
    return -1;
}

const char* GameText(int i) { return *(const char**)((*(char***)0x55dd54)[i]); }

char* __fastcall FindSlotOrBot(void* lobby, void*, int w) {
    char* slot = ((char*(__thiscall*)(void*, int))kFindSlot)(lobby, w);
    if (slot || !F<short>(lobby, kLobbyMultiplayer)) return slot;
    int k = BotOnSlot(lobby, w & 0xff);
    if (k < 0) return nullptr;
    static char made[kBots][kSlotSize];
    Bot b[kBots];
    Resolve(b);
    char* m = made[k];
    memset(m, 0, kSlotSize);
    m[0] = 1;
    // "Kelika (AI)", as the skirmish names them (0x48f980)
    const int clanText[5] = {0x62, 0xfe, 0xff, 0x100, 0x1ad};
    snprintf(m + 1, 0x18 - 1, "%s%s", GameText(clanText[b[k].clan]), GameText(0x103));
    F<int>(m, 0x18) = -1;  // no machine's
    m[kSlotClan] = (char)b[k].clan;
    m[0x1d] = (char)(0xbf + 8 * b[k].colour);
    m[kSlotTeam] = (char)(b[k].team < 5 ? b[k].team : 0);
    return m;
}

void* Icon(void* lobby, int icons, int w) { return (char*)lobby + icons + w * kIconSize; }
bool Hit(void* icon, int x, int y) {
    return ((short(__thiscall*)(void*, int, int))(*(uintptr_t**)icon)[0xc / 4])(icon, x, y) == 1;
}

// The host's choices go into the settings whenever they aren't there: after a change,
// or when another player's older copy of the settings came in on top.
void ShareChoices() {
    if (!Hosting() || !*(void**)(kMultiPlayer + 0x290) || F<int>((void*)kSettings, kAiCount) <= 0) return;
    if (memchr(Settings() + 0x170, 0, kChoices - 0x170) == nullptr) return;  // the path needs the room
    uint8_t b[16];
    Encode(g_choices, b);
    if (memcmp(Settings() + kChoices, b, sizeof b) == 0) return;
    memcpy(Settings() + kChoices, b, sizeof b);
    ((void(__thiscall*)(void*))0x45d3e0)((void*)kMultiPlayer);
}

// The row spacing's count (once per lobby tick for each row).
char* __fastcall LayoutSlot(void* lobby, void*, int w) {
    if (F<short>(lobby, kLobbyMultiplayer)) ShareChoices();
    return FindSlotOrBot(lobby, nullptr, w);
}

// --- set-up -----------------------------------------------------------------------

int g_bots;  // computer players in this multiplayer mission

// The skirmish's own steps for a computer player (ApplySlotToPlayer 0x43c130), from
// what every machine has alike: the session settings and the map.
void SetUpBots(void* registry) {
    char* s = Settings();
    g_bots = 0;
    Bot b[kBots];
    Resolve(b);
    unsigned taken = 0;  // clans
    for (int i = 0; i < 8; ++i)
        if (HumanSlot(i)[0] == 1) taken |= 1u << (HumanSlot(i)[kSlotClan] & 3);
    for (int k = 0; k < kBots && k < F<int>(s, kAiCount); ++k)
        if (b[k].clan != kRandomClan) taken |= 1u << b[k].clan;
    // Random clans: the ones nobody has first, starting from a synced random place.
    int start = (*(uint16_t*)kRandCount + *(uint8_t*)kRandIndex) & 3, next = 0;
    std::vector<int> clans;
    for (int pass = 0; pass < 2; ++pass)
        for (int k = 0; k < 4; ++k) {
            int c = (start + k) & 3;
            if ((int)(taken >> c & 1) == pass) clans.push_back(c);
        }
    for (int i = 0; i < 8; ++i) {
        char* p = Player(i);
        if (!p || !F<short>(p, kAlive) || IsHuman(p)) continue;
        const Bot& bot = b[g_bots < kBots ? g_bots : kBots - 1];
        ++g_bots;
        int clan = bot.clan == kRandomClan ? clans[next++ % 4] : bot.clan;
        ((void(__thiscall*)(void*, int, int))0x4379a0)(p, clan, 0);  // SetClan: its units change too
        for (int c = 0; c < 4; ++c) {
            ((void(__thiscall*)(void*, int, int))0x438700)(p, c, F<int>(s, kForeignCgk));
            ((void(__thiscall*)(void*, int, int))0x435ed0)(p, 0, c);
        }
        ((void(__thiscall*)(void*, int, int))0x438700)(p, clan, F<int>(s, kNativeCgk));
        ((void(__thiscall*)(void*, int, int))0x435ed0)(p, 1, clan);
        F<uint8_t>(p, kColour) = (uint8_t)(0xbf + 8 * bot.colour);
        F<uint8_t>(p, kTeam) = (uint8_t)bot.team;  // allied by ApplyTeams, right after this
        ((void(__thiscall*)(void*, void*))0x43c2f0)(registry, p);  // the clan's aggression
        g_log("bots: player %d is a computer player, clan %d%s, colour %d, team %d", i, clan,
              bot.clan == kRandomClan ? " (random)" : "", bot.colour, bot.team);
    }
    g_log("bots: %d computer player(s) in this multiplayer game (asked for: %d)", g_bots, F<int>(s, kAiCount));
}

void __fastcall HookPostSetup(void* registry, void*) {
    AiScope scope;
    if (scope.mp) SetUpBots(registry);
    ((void(__thiscall*)(void*))kPostSetup)(registry);
}

// "All players are allied." at Start: with computer players, only when everyone,
// they too, is on one team.
short __fastcall HookAllSameTeam(void* cmd, void*) {
    int n = BotCount(*(void**)0x5793c4);  // the lobby
    if (n <= 0) return ((short(__thiscall*)(void*))0x45dc50)(cmd);
    Bot b[kBots];
    Resolve(b);
    int team = b[0].team;
    if (team == 0) return 0;
    for (int k = 1; k < n; ++k)
        if (b[k].team != team) return 0;
    for (int i = 0; i < 8; ++i)
        if (HumanSlot(i)[0] == 1 && (uint8_t)HumanSlot(i)[kSlotTeam] != team) return 0;
    return 1;
}

// --- the desync check -------------------------------------------------------------

constexpr int kCheckTurns = 100, kKeep = 8, kCheckId = 0xffe0;
constexpr size_t kDraws = 30000;

struct Snapshot {
    int turn = 0;
    uint16_t hash = 0;
    std::string text;
};
std::deque<Snapshot> g_snaps;  // the last kKeep
struct Draw {
    int turn;
    uint32_t caller;
    uint16_t value;
    uint8_t tag;
};
std::vector<Draw> g_draws;  // ring
size_t g_drawAt;
uint32_t g_drawHash;
int g_checkStart, g_seen[8], g_agreed[8], g_checks;
bool g_reported, g_warned;
int g_turnNow;

// Synced random draws (0x471320), through its leftover debug call (0x40d5b0, an empty
// function, only called in multiplayer): which code drew, in order.
void __cdecl HookDraw(unsigned value, unsigned tag) {
    // Above our frame: saved ebp, return address, our two arguments, 0x471320's return address.
    uint32_t caller = ((const volatile uint32_t*)__builtin_frame_address(0))[4];
    g_drawHash = (g_drawHash ^ caller ^ (value & 0xffff)) * 16777619u;
    Draw d{g_turnNow, caller, (uint16_t)value, (uint8_t)tag};
    if (g_draws.size() < kDraws) g_draws.push_back(d);
    else g_draws[g_drawAt] = d;
    g_drawAt = (g_drawAt + 1) % kDraws;
}

void Say(const char* text) {
    char* me = *(char**)kLocalPlayer;
    if (!me) return;
    char line[80];
    snprintf(line, sizeof line, "%s", text);
    ((void(__thiscall*)(void*, int, int, const char*))0x439600)(me, F<unsigned short>(me, 4), 0xff, line);
}
const char* InLanguage(const char* en, const char* fr, const char* de) {
    const std::string& l = lang::Current();
    return l == "fr" ? fr : l == "de" ? de : en;
}

std::string StateText(int turn) {
    char b[400];
    std::string s;
    snprintf(b, sizeof b, "turn %d hash %08x draws %08x rand %u/%u\n", turn, pathing::StateHash(turn), g_drawHash,
             *(uint8_t*)kRandIndex, *(uint16_t*)kRandCount);
    s += b;
    for (int i = 0; i < 8; ++i) {
        char* p = Player(i);
        if (!p) continue;
        bool human = IsHuman(p);
        snprintf(b, sizeof b, "player %d %s alive %d clan %d team %d allies %02x supply %d/%d counts %d %d %d", i,
                 human ? "human" : "computer", F<short>(p, kAlive), F<int>(p, kClan), F<uint8_t>(p, kTeam),
                 F<uint8_t>(p, kAllyMask), F<short>(p, 0x487c), F<short>(p, 0x487e), F<int>(p, 0x48e8), F<int>(p, 0x48ec),
                 F<int>(p, 0x48f0));
        s += b;
        if (!human) {  // the AI's timers, aggression and squads
            for (int off = 0x4d48; off <= 0x4d90; off += 4) snprintf(b, sizeof b, " %08x", F<uint32_t>(p, off)), s += b;
            int squads = F<int>(p, 0x4d9c);
            for (int k = 0; k < squads && k < 32; ++k) {
                char* q = F<char**>(p, 0x4d98)[k];
                snprintf(b, sizeof b, "\n  squad %d: %d units role %d goal %d,%d state %d target %d", k, F<int>(q, 8),
                         F<int>(q, 0x74), F<short>(q, 0x18), F<short>(q, 0x1a), F<short>(q, 0x2c), F<short>(q, 0x78));
                s += b;
            }
        }
        s += "\n";
    }
    char* w = *(char**)kWorld;
    int count = w ? F<int>(w, 0x14) : 0;
    char** things = w ? F<char**>(w, 0x10) : nullptr;
    for (int i = 0; i < count; ++i) {
        char* t = things[i];
        if (!t) continue;
        int type = F<int>(t, 0x18);
        char* o = F<char*>(t, 0x20);
        snprintf(b, sizeof b, "thing %d type %#x owner %d at %d,%d hp %d", F<unsigned short>(t, 0x1c), type,
                 o ? F<short>(o, 4) : -1, F<short>(t, 0x14), F<short>(t, 0x16), F<short>(t, pathing::kThingHp));
        s += b;
        if (type >= 0 && type <= 0x2b)
            snprintf(b, sizeof b, " activity %#x target %d\n", F<int>(t, pathing::kThingActivity), F<short>(t, 0x30));
        else
            snprintf(b, sizeof b, "\n");
        s += b;
    }
    return s;
}

int LocalSlot() {
    void* cmd = *(void**)kCommands;
    return ((int(__thiscall*)(void*))(*(void***)cmd)[kVLocalSlot])(cmd) & 7;
}

void Report(int turn, int slot, uint16_t theirs, uint16_t ours) {
    if (g_reported) return;
    g_reported = true;
    int me = LocalSlot();
    g_log("bots: DESYNC at turn %d: the player in slot %d has %04x, this machine (slot %d) %04x", turn, slot, theirs, me,
          ours);
    std::string name = g_dir + "WarBreedsHD-desync-slot" + std::to_string(me) + ".txt";
    if (FILE* f = fopen(name.c_str(), "wb")) {
        fprintf(f, "WarBreeds HD desync report, slot %d: first difference seen at turn %d (slot %d)\n\n", me, turn, slot);
        for (const Snapshot& s : g_snaps) fprintf(f, "%s\n", s.text.c_str());
        fprintf(f, "random draws (turn caller value tag), oldest first\n");
        for (size_t i = 0; i < g_draws.size(); ++i) {
            const Draw& d = g_draws[g_draws.size() < kDraws ? i : (g_drawAt + i) % kDraws];
            fprintf(f, "%d %06x %04x %02x\n", d.turn, d.caller, d.value, d.tag);
        }
        fclose(f);
        g_log("bots: written to %s", name.c_str());
    }
    Say(InLanguage("Out of sync: the players' games are no longer the same.",
                   "Desynchronisation : les parties ne sont plus identiques.",
                   "Nicht mehr synchron: Die Spiele laufen nicht mehr gleich."));
}

}  // namespace

void OnLobbyRow(void* lobby, int row) {
    int w = F<uint8_t>(lobby, kLobbyRows + 2 * (row & 0xff));
    if (BotOnSlot(lobby, w) < 0) return;
    void* icon = Icon(lobby, kReadyIcons, w);  // a computer player is always ready
    ((void(__thiscall*)(void*, void*, int))(*(uintptr_t**)icon)[0x24 / 4])(icon, F<void*>(lobby, 0x18), 0x10);
    ((void(__thiscall*)(void*))(*(uintptr_t**)icon)[4 / 4])(icon);
}

bool OnLobbyClick(void* lobby, int x, int y, bool right) {
    if (!Hosting() || !F<short>(lobby, kLobbyMapLoaded)) return false;
    if (((int(__thiscall*)(void*))0x45d570)((void*)kMultiPlayer)) return false;  // said ready: as for the host's own row
    for (int r = 0; r < 8; ++r) {
        int w = F<uint8_t>(lobby, kLobbyRows + 2 * r), k = BotOnSlot(lobby, w);
        if (k < 0) continue;
        Bot b[kBots];
        Resolve(b);
        Choice& c = g_choices[k];
        if (Hit(Icon(lobby, kTeamIcons, w), x, y)) {
            c.team = right ? kAuto : ((b[k].team < 5 ? b[k].team : 0) + 1) % 5;
        } else if (Hit(Icon(lobby, kClanIcons, w), x, y)) {
            c.clan = right ? kRandomClan : (b[k].clan + 1) % 5;
        } else if (Hit(Icon(lobby, kColourIcons, w), x, y)) {
            bool taken[8] = {};
            HumanColours(taken);
            for (int o = 0; o < BotCount(lobby); ++o)
                if (o != k && g_choices[o].colour != kAuto) taken[g_choices[o].colour] = true;
            int next = kAuto;
            for (int d = 1; d <= 8 && next == kAuto && !right; ++d)
                if (!taken[(b[k].colour + d) % 8]) next = (b[k].colour + d) % 8;
            c.colour = next;
        } else {
            continue;
        }
        ((void(*)())0x46fa70)();  // the click's sound
        ShareChoices();
        g_log("bots: row %d, computer player %d: clan %d team %d colour %d", r, k, c.clan, c.team, c.colour);
        return true;
    }
    return false;
}

#ifdef BOTTEST
void TestChoices(int seed) {  // tests/mpbots: the host's picks, any of them, the same on every machine
    srand(seed);
    for (Choice& c : g_choices) c = {rand() % 5, rand() % 3 ? 1 + rand() % 4 : kAuto, rand() % 3 ? rand() % 8 : kAuto};
    Encode(g_choices, (uint8_t*)Settings() + kChoices);
}
void TestDump(const char* file) {  // tests/mpbots
    FILE* f = fopen(file, "wb");
    fprintf(f, "%s\n", StateText(g_turnNow).c_str());
    for (size_t i = 0; i < g_draws.size(); ++i) {
        const Draw& d = g_draws[g_draws.size() < kDraws ? i : (g_drawAt + i) % kDraws];
        fprintf(f, "%d %06x %04x %02x\n", d.turn, d.caller, d.value, d.tag);
    }
    fclose(f);
}
#endif

bool OnStance(int id, int stance) {
    id &= 0xffff;
    if (id < kCheckId || id >= kCheckId + 8) return false;
    int slot = id - kCheckId;
    int turn = g_checkStart + g_seen[slot]++ * kCheckTurns;
    for (const Snapshot& s : g_snaps) {
        if (s.turn != turn) continue;
        if (s.hash != (uint16_t)stance) Report(turn, slot, (uint16_t)stance, s.hash);
        else if (slot != LocalSlot() && ++g_agreed[slot] % 12 == 1)
            g_log("bots: in sync with slot %d at turn %d (%04x)", slot, turn, s.hash);
        break;
    }
    return true;
}

void OnVersionMismatch() {
    if (g_warned) return;
    g_warned = true;
    g_log("bots: the players' WarBreeds HD versions differ%s", g_bots ? ": the computer players will go out of sync" : "");
    if (g_bots)
        Say(InLanguage("Computer players: everyone needs the same WarBreeds HD.",
                       "Bots : tous les joueurs doivent avoir la meme version du mod.",
                       "Computerspieler: Alle brauchen dieselbe WarBreeds-HD-Version."));
}

void OnTurn(int turn, bool allHd) {
    g_turnNow = turn;
    if (turn <= 1) {  // a new mission
        g_snaps.clear();
        g_draws.clear();
        g_drawAt = 0;
        g_checkStart = g_checks = 0;
        g_drawHash = 0;
        memset(g_seen, 0, sizeof g_seen);
        memset(g_agreed, 0, sizeof g_agreed);
        g_reported = g_warned = false;
    }
    if (!Multiplayer() || !allHd || g_reported || turn % kCheckTurns) return;
    // Everyone agrees at the same turn (the hellos run in the command stream), so the
    // first check, and with it the numbering, is the same everywhere.
    if (g_checks++ == 0) g_checkStart = turn;
    Snapshot s;
    s.turn = turn;
    uint32_t h = pathing::StateHash(turn) ^ g_drawHash;
    s.hash = (uint16_t)(h ^ h >> 16);
    s.text = StateText(turn);
    g_snaps.push_back(std::move(s));
    if (g_snaps.size() > kKeep) g_snaps.pop_front();
    void* cmd = *(void**)kCommands;
    ((void(__thiscall*)(void*, int, int))(*(void***)cmd)[kVSetStance])(cmd, kCheckId + LocalSlot(), g_snaps.back().hash);
}

void Install(void (*log)(const char*, ...), const char* dir) {
    g_log = log;
    g_dir = dir;
    memcpy(g_directTable, (void*)(kMpVtbl - 4), sizeof g_directTable);
    bool ok = g_directTable[1 + kVMove] == (void*)0x45dfc0 && g_directTable[1 + kVRally] == (void*)0x45ebf0;
    g_directTable[1 + kVMove] = (void*)&DirectMove;
    g_directTable[1 + kVRally] = (void*)&DirectRally;

    ok = ok && PatchSlot(kAiVtbl, kThink, (void*)&HookThink) &&
         PatchSlot(kAiVtbl + 0x3c, kCreatureBorn, (void*)&HookCreatureBorn) &&
         PatchCall(0x43c0d7, kPostSetup, (void*)&HookPostSetup) && PatchCall(0x47137d, 0x40d5b0, (void*)&HookDraw);
    uint32_t pref = (uint32_t)(uintptr_t)&g_aiPref;
    for (uintptr_t at : {0x4b5f68, 0x4b5f88, 0x4b5fa8, 0x4b5fc8})  // mov al, [0x53e0f8]
        ok = ok && *(uint8_t*)at == 0xa0 && *(uint32_t*)(at + 1) == 0x53e0f8 && Write(at + 1, &pref, 4);
    int32_t turn = (int32_t)((uintptr_t)&HookGameTurn - 0x463085);
    const uint8_t* t = (const uint8_t*)&turn;
    ok = ok && PatchBytes(0x463080, {0xff, 0x81, 0x38, 0x02, 0, 0}, {0xe9, t[0], t[1], t[2], t[3], 0x90}) &&
         PatchCall(0x45d334, 0x45ab10, (void*)&HookExecute) && PatchCall(0x460228, 0x45ab10, (void*)&HookExecute) &&
         PatchCall(0x47ae4c, 0x480610, (void*)&HookLoadMap) && PatchCall(0x47ae87, 0x43bd00, (void*)&HookSetupMp);
    ok = ok && PatchCall(0x4eba57, kAlloc, (void*)&HookAlloc) && PatchCall(0x4eccfb, kAlloc, (void*)&HookAlloc);
    {  // jmp ScoreStub; nop
        uint8_t j[6] = {0xe9, 0, 0, 0, 0, 0x90};
        int32_t rel = (int32_t)((uintptr_t)&ScoreStub - (kScoreCompare + 5));
        memcpy(j + 1, &rel, 4);
        const uint8_t expect[6] = {0xdc, 0x54, 0x24, 0x24, 0xdf, 0xe0};
        ok = ok && memcmp((void*)kScoreCompare, expect, 6) == 0 && Write(kScoreCompare, j, 6);
    }
    // The lobby last: without everything above, no computer players are offered.
    bool lobby = ok && PatchCall(0x48d0ec, 0x45dc50, (void*)&HookAllSameTeam) &&
                 PatchBytes(0x48aed7, {0x75, 0x3c}, {0x90, 0x90}) &&  // the AI Players button
                 PatchBytes(0x48affb, {0x74, 0x3c}, {0xeb, 0x3c}) &&  // laid out as in the skirmish
                 PatchBytes(0x48c509, {0x75, 0x2e}, {0x90, 0x90}) &&  // its line in the settings list,
                 PatchBytes(0x48c330, {0x75, 0x17}, {0x90, 0x90}) &&  // and the room for it
                 PatchCall(0x48cc13, kFindSlot, (void*)&FindSlotOrBot) &&  // the rows: draw,
                 PatchCall(0x48ca13, kFindSlot, (void*)&LayoutSlot) &&     // spacing (twice),
                 PatchCall(0x48dee0, kFindSlot, (void*)&FindSlotOrBot) &&
                 PatchCall(0x48dfc5, kFindSlot, (void*)&FindSlotOrBot) &&  // shared colour,
                 PatchCall(0x48e02d, kFindSlot, (void*)&FindSlotOrBot) &&  // shared team
                 PatchBytes(0x48d424, {0xc7, 0x80, 0x20, 0x02, 0, 0, 0, 0, 0, 0},
                            {0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90});
    log("bots: computer players in multiplayer %s, lobby %s",
        ok ? "installed" : "FAILED (unexpected code)", lobby ? "installed" : "FAILED (unexpected code)");
}

}  // namespace mpbots
