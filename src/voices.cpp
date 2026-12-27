#include "voices.h"

#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include <map>

#include "render/render.h"

// The sound player (g_SoundPlayer 0x55aeb8) opens SFX.MHK and GLOBSFX.MHK by bare
// name from DATA\ (FUN_00463bd0, from App_StartRunning at start-up and after every
// alt-tab) and closes them on focus loss (FUN_00463e50). The Mohawk library opens
// files through CreateFileA (IAT slot 0x5957f0, call at 0x4d59ad). GLOBSFX.MHK's
// sounds are found by type and id in every open archive (FUN_004e6aa6), and a
// localized copy has the same 137 tWAV ids (250-386; ids 250-356 are the spoken
// announcements, longer in French), so it replaces the English one whole.

namespace voices {
namespace {

void (*g_log)(const char*, ...);
std::string g_dir;
std::string g_current = "en";
std::string g_open = "en";  // the voices the open GLOBSFX.MHK holds
bool g_openMerged = false;  // ... with the added lines in it
std::vector<std::string> g_available;
std::map<std::string, bool> g_valid;  // code|size:date -> its file checked and good

constexpr uintptr_t kCreateFileSlot = 0x5957f0;
constexpr uintptr_t kSoundPlayer = 0x55aeb8, kOpenSounds = 0x463bd0, kCloseSounds = 0x463e50;
constexpr uintptr_t kAppRunning = 0x5792c8;  // set by App_StartRunning 0x471eb0, cleared by App_StopRunning

decltype(&CreateFileA) o_CreateFileA;

// Announcements wait in a queue (IList<tGlobalSoundInfo> at 0x54c570: up to 12, count
// at 0x54c578), each due 20 game turns after it was queued (FUN_004641d0), played from
// SGame::Idle (FUN_004643b0). Only closing the sounds (quitting, alt-tab) emptied it,
// so what a game left pending played in the next: in the map editor, whose clock
// stands still, every building placed queued its "construction complete", and they
// all played in the next skirmish (a player's report). Each new world (all five calls
// of Game_CreateRegistries 0x471c40: a mission or a load starting, the editor opening
// a map) now starts with the queue empty.
constexpr uintptr_t kQueueCount = 0x54c578, kCreateRegistries = 0x471c40;
const uintptr_t kCreateRegistriesCalls[] = {0x47ac09, 0x480673, 0x487af6, 0x48f072, 0x493694};

// The Esc menu waited for the voice: Scenes_ProcessCommand 0x4717e0 puts every
// queued scene change off while the sound player plays (FUN_00463fb0, at 0x4717f2;
// 2 ticks more each time, up to 80 times, then it stops the sound and goes on), and
// while a change is pending, more Esc presses are dropped (QueueSceneChange, the
// key-up dispatcher). With announcements playing, Esc took several presses, or
// seconds. Opening the Esc menu (0x1f, 7) and leaving it (0x20) no longer wait:
// the voice stops at once, as it would after the wait.
constexpr uintptr_t kSoundBusyCall = 0x4717f2, kSoundBusy = 0x463fb0;
constexpr uintptr_t kSceneCmd = 0x5792d0, kSceneCmdId = 0x5792d4;

// "Construction complete": ADevice::OnComplete 0x40de70 plays a sound id per
// building through 0x464070 (cdecl, at 0x40df51). The French and German
// GLOBSFX.MHK hold the wrong lines under three of those ids (heard by a player):
// 0x106 (Collector) says "Cannon complete", which no building is called; 0x10c
// (Healer) says "Plasma Cannon complete"; 0x110 (Plasma Cannon) is a copy of
// 0x107's "Turret complete". They have no Collector or Healer line. With those
// voices an archive with the two lines added is opened instead (BuildMerged below),
// which puts all three right. Without it (a file the lines can't be made from) the
// Plasma Cannon plays 0x10c, and the Collector and the Healer nothing.
constexpr uintptr_t kCompleteSoundCall = 0x40df51, kPlaySound = 0x464070;

void __cdecl HookCompleteSound(int id, int volume, int rate, int a, int b) {
    if (!g_openMerged && (g_open == "fr" || g_open == "de")) {
        int sound = id & 0xffff;
        if (sound == 0x106 || sound == 0x10c) return;
        if (sound == 0x110) id = (id & ~0xffff) | 0x10c;
    }
    ((void(__cdecl*)(int, int, int, int, int))kPlaySound)(id, volume, rate, a, b);
}

short __fastcall HookSoundBusy(void* player) {
    int cmd = *(int*)kSceneCmd, id = *(int*)kSceneCmdId;
    if ((cmd == 0x1f && id == 7) || cmd == 0x20) return 0;
    return ((short(__fastcall*)(void*))kSoundBusy)(player);
}

unsigned __cdecl HookCreateRegistries() {
    if (int& n = *(int*)kQueueCount) {
        g_log("voices: %d queued announcement%s dropped (a new game)", n, n == 1 ? "" : "s");
        n = 0;
    }
    return ((unsigned(__cdecl*)())kCreateRegistries)();
}

bool PatchCall(uintptr_t site, uintptr_t expect, void* hook) {
    uint8_t* p = (uint8_t*)site;
    if (p[0] != 0xe8 || site + 5 + *(int32_t*)(p + 1) != expect) return false;
    DWORD old;
    if (!VirtualProtect(p + 1, 4, PAGE_EXECUTE_READWRITE, &old)) return false;
    *(int32_t*)(p + 1) = (int32_t)((uintptr_t)hook - (site + 5));
    VirtualProtect(p + 1, 4, old, &old);
    FlushInstructionCache(GetCurrentProcess(), p, 5);
    return true;
}

std::string FileOf(const std::string& code) { return g_dir + "Voices\\" + code + "\\GLOBSFX.MHK"; }

uint32_t BE32(const uint8_t* p) { return (uint32_t)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3]; }
uint16_t BE16(const uint8_t* p) { return (uint16_t)(p[0] << 8 | p[1]); }

// A Mohawk archive whose tWAV resources include every announcement id (250-356).
bool Valid(const std::string& path) {
    FILE* f = fopen(path.c_str(), "rb");
    if (!f) return false;
    std::vector<uint8_t> d;
    uint8_t buf[65536];
    size_t n;
    // The directory is near the end; the whole file is a few MB.
    while ((n = fread(buf, 1, sizeof buf, f)) > 0) d.insert(d.end(), buf, buf + n);
    fclose(f);
    if (d.size() < 28 || memcmp(&d[0], "MHWK", 4) != 0 || memcmp(&d[8], "RSRC", 4) != 0) return false;
    uint32_t dir = BE32(&d[20]);  // RSRC header: version, compaction, size, then the directory's offset
    if (dir + 4 > d.size()) return false;
    int types = BE16(&d[dir + 2]);
    for (int t = 0; t < types; ++t) {
        size_t e = dir + 4 + 8 * t;
        if (e + 8 > d.size()) return false;
        if (memcmp(&d[e], "tWAV", 4) != 0) continue;
        size_t table = dir + BE16(&d[e + 4]);
        if (table + 2 > d.size()) return false;
        int count = BE16(&d[table]);
        bool have[107] = {};
        int found = 0;
        for (int k = 0; k < count && table + 6 + 4 * k <= d.size(); ++k) {
            int id = BE16(&d[table + 2 + 4 * k]);
            if (id >= 250 && id <= 356 && !have[id - 250]) have[id - 250] = true, ++found;
        }
        return found == 107;
    }
    return false;
}

// Checked once per file version (size and date): the file the game has open can't be
// read again, so a rescan while it is in use keeps the earlier verdict.
std::string Stamp(const std::string& path) {
    WIN32_FILE_ATTRIBUTE_DATA a;
    if (!GetFileAttributesExA(path.c_str(), GetFileExInfoStandard, &a)) return "";
    char s[64];
    snprintf(s, sizeof s, "%lu:%lu:%lu", a.nFileSizeLow, a.ftLastWriteTime.dwLowDateTime, a.ftLastWriteTime.dwHighDateTime);
    return s;
}

bool Good(const std::string& code) {
    std::string key = code + "|" + Stamp(FileOf(code));
    auto it = g_valid.find(key);
    if (it != g_valid.end()) return it->second;
    bool ok = Valid(FileOf(code));
    if (!ok && GetFileAttributesA(FileOf(code).c_str()) != INVALID_FILE_ATTRIBUTES)
        g_log("voices: %s is not a WarBreeds GLOBSFX.MHK (no announcements 250-356); ignored", FileOf(code).c_str());
    return g_valid[key] = ok;
}

// --- added lines ------------------------------------------------------------------
// The French and German releases have no "Collector complete" or "Healer complete".
// They are spliced from other lines in the player's own GLOBSFX.MHK (kSplices), so
// no game audio comes with the mod; or the player's own collector_complete.wav and
// healer_complete.wav, when both are in Voices/<code>. A complete archive is made
// from the GLOBSFX.MHK (never changed) and opened in its place:
//   0x106 = the Collector's line, 0x10c = the Healer's,
//   0x110 = what 0x10c held, "Plasma Cannon complete".
// It is the original file with the two sounds and a new directory after it.
//
// A tWAV resource: "MHWK", u32 size - 8, "WAVE", then chunks (tag, u32 size); the
// last is "Data": u16 rate, u32 frames, u8 bits, u8 channels, u16 encoding (0 raw,
// 1 IMA ADPCM), u16 loops, u32 loop start, u32 loop end, samples. All big-endian.
// The player (0x4cafe5) takes Data's size less 0x1c as the samples' length, 8 less
// than there are, so 8 bytes of silence follow them. IMA (0x4cf79e): state 0,0 at the
// start; a stereo byte is left (high nibble), right; a mono one two samples, high first.
constexpr int kCollectorLine = 0x106, kHealerLine = 0x10c, kPlasmaLine = 0x110;

bool ReadAll(const std::string& path, std::vector<uint8_t>& d) {
    d.clear();
    FILE* f = fopen(path.c_str(), "rb");
    if (!f) return false;
    uint8_t buf[65536];
    size_t n;
    while ((n = fread(buf, 1, sizeof buf, f)) > 0) d.insert(d.end(), buf, buf + n);
    fclose(f);
    return true;
}
void Put16(std::vector<uint8_t>& d, uint32_t v) { d.push_back(v >> 8), d.push_back(v); }
void Put32(std::vector<uint8_t>& d, uint32_t v) { Put16(d, v >> 16), Put16(d, v & 0xffff); }
void Set16(uint8_t* p, uint32_t v) { p[0] = v >> 8, p[1] = v; }
void Set32(uint8_t* p, uint32_t v) { Set16(p, v >> 16), Set16(p + 2, v & 0xffff); }

const int16_t kImaStep[89] = {
    7,     8,     9,     10,    11,    12,    13,    14,    16,    17,    19,    21,    23,    25,    28,
    31,    34,    37,    41,    45,    50,    55,    60,    66,    73,    80,    88,    97,    107,   118,
    130,   143,   157,   173,   190,   209,   230,   253,   279,   307,   337,   371,   408,   449,   494,
    544,   598,   658,   724,   796,   876,   963,   1060,  1166,  1282,  1411,  1552,  1707,  1878,  2066,
    2272,  2499,  2749,  3024,  3327,  3660,  4026,  4428,  4871,  5358,  5894,  6484,  7132,  7845,  8630,
    9493,  10442, 11487, 12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767};
const int kImaIndex[8] = {-1, -1, -1, -1, 2, 4, 6, 8};

struct Ima {
    int value = 0, index = 0;
    int Decode(int code) {
        int step = kImaStep[index], moved = step >> 3;
        if (code & 4) moved += step;
        if (code & 2) moved += step >> 1;
        if (code & 1) moved += step >> 2;
        value += code & 8 ? -moved : moved;
        value = value > 32767 ? 32767 : value < -32768 ? -32768 : value;
        index += kImaIndex[code & 7];
        index = index < 0 ? 0 : index > 88 ? 88 : index;
        return value;
    }
    int Encode(int sample) {
        int step = kImaStep[index], diff = sample - value, code = 0;
        if (diff < 0) code = 8, diff = -diff;
        int moved = step >> 3;
        if (diff >= step) code |= 4, diff -= step, moved += step;
        if (diff >= step >> 1) code |= 2, diff -= step >> 1, moved += step >> 1;
        if (diff >= step >> 2) code |= 1, moved += step >> 2;
        value += code & 8 ? -moved : moved;
        value = value > 32767 ? 32767 : value < -32768 ? -32768 : value;
        index += kImaIndex[code & 7];
        index = index < 0 ? 0 : index > 88 ? 88 : index;
        return code;
    }
};

struct Pcm {
    uint32_t rate = 0, channels = 0;
    std::vector<int16_t> samples;  // interleaved; none: not usable
    size_t Frames() const { return channels ? samples.size() / channels : 0; }
};

// A 16-bit PCM .wav (mono or stereo).
Pcm ReadWav(const std::string& path) {
    std::vector<uint8_t> w;
    Pcm out;
    if (!ReadAll(path, w) || w.size() < 44 || memcmp(&w[0], "RIFF", 4) || memcmp(&w[8], "WAVE", 4)) return out;
    auto le16 = [&](size_t i) { return (uint32_t)(w[i] | w[i + 1] << 8); };
    auto le32 = [&](size_t i) { return le16(i) | le16(i + 2) << 16; };
    uint32_t format = 0, channels = 0, rate = 0, bits = 0;
    size_t data = 0, size = 0;
    for (size_t i = 12; i + 8 <= w.size();) {
        size_t n = le32(i + 4);
        if (n > w.size() - i - 8) n = w.size() - i - 8;  // a cut-off last chunk
        if (!memcmp(&w[i], "fmt ", 4) && n >= 16) {
            format = le16(i + 8), channels = le16(i + 10), rate = le32(i + 12), bits = le16(i + 22);
            if (format == 0xfffe && n >= 26) format = le16(i + 32);  // "extensible"
        }
        if (!memcmp(&w[i], "data", 4)) { data = i + 8, size = n; break; }
        i += 8 + n + (n & 1);
    }
    if (!data || format != 1 || bits != 16 || channels < 1 || channels > 2 || rate < 4000 || rate > 48000) return out;
    size_t frames = size / (2 * channels);
    if (!frames || frames > rate * 30) return out;
    out.rate = rate, out.channels = channels;
    for (size_t k = 0; k < frames * channels; ++k) out.samples.push_back((int16_t)le16(data + 2 * k));
    return out;
}

// Samples as a tWAV resource.
std::vector<uint8_t> SoundResource(const Pcm& pcm) {
    std::vector<uint8_t> out, coded;
    const uint32_t rate = pcm.rate, channels = pcm.channels;
    const size_t frames = pcm.Frames();
    Ima a, b;
    auto sample = [&](size_t k) { return k < pcm.samples.size() ? pcm.samples[k] : 0; };
    if (channels == 2)
        for (size_t k = 0; k < frames; ++k) {
            int left = a.Encode(sample(2 * k)), right = b.Encode(sample(2 * k + 1));
            coded.push_back(left << 4 | right);
        }
    else
        for (size_t k = 0; k < frames; k += 2) {
            int first = a.Encode(sample(k)), second = a.Encode(sample(k + 1));
            coded.push_back(first << 4 | second);
        }
    coded.insert(coded.end(), 8, 0);
    auto tag = [&](const char* t) { out.insert(out.end(), t, t + 4); };
    tag("MHWK"), Put32(out, 4 + 8 + 20 + coded.size()), tag("WAVE");
    tag("Data"), Put32(out, 20 + coded.size());
    Put16(out, rate), Put32(out, frames), out.push_back(16), out.push_back(channels), Put16(out, 1);
    Put16(out, 0), Put32(out, 0), Put32(out, 0);
    out.insert(out.end(), coded.begin(), coded.end());
    return out;
}

// The two lines, spliced from three of the archive's: 0x11a (starts with the
// Collector's name), 0x120 (the Healer's) and 0x102 (ends with "complete"). Worked
// out by Xario123, whose recordings these follow to the sample. A piece plays its
// sound from frame `from` at frame `at` of the line, up to `end`, with straight
// fades of `in` and `out` frames; pieces that overlap are added together.
constexpr int kLineSounds[] = {0x102, 0x11a, 0x120};
struct Piece {
    int sound, from, at, end, in, out;
};
struct Splice {
    const char* code;
    uint32_t print;  // FNV-1a of the three sounds' coded samples: the recordings the frames were found in
    std::vector<Piece> collector, healer;
};
const Splice kSplices[] = {
    {"fr", 0xd9df44b9,
     {{0x11a, 0, 0, 28560, 0, 110}, {0x102, 20895, 28450, 42691, 110, 0}},
     {{0x120, 0, 0, 20390, 0, 110}, {0x102, 19992, 20280, 35424, 110, 0}}},
    {"de", 0x5ee975bc,
     {{0x11a, 0, 0, 16992, 0, 32}, {0x102, 15718, 16960, 45850, 32, 0}},
     {{0x120, 293, 24, 2425, 146, 175},  // (the name, its long vowel shortened)
      {0x120, 2112, 2250, 4675, 175, 167},
      {0x120, 3979, 4508, 6925, 167, 180},
      {0x120, 5828, 6745, 8640, 180, 160},
      {0x102, 14717, 9950, 39841, 290, 0}}},
};

// A sound's coded samples in the archive `d`; null unless 22050 Hz stereo IMA.
const uint8_t* FindSound(const std::vector<uint8_t>& d, int id, uint32_t& frames) {
    uint64_t dir = BE32(&d[20]), files = dir + BE16(&d[24]);
    if (files + 4 > d.size()) return nullptr;
    uint32_t count = BE32(&d[files]);
    for (int t = 0, types = BE16(&d[dir + 2]); t < types && dir + 12 + 8 * t <= files; ++t) {
        if (memcmp(&d[dir + 4 + 8 * t], "tWAV", 4) != 0) continue;
        uint64_t table = dir + BE16(&d[dir + 8 + 8 * t]);
        if (table + 2 > files) return nullptr;
        for (int k = 0, n = BE16(&d[table]); k < n && table + 6 + 4 * k <= files; ++k) {
            if (BE16(&d[table + 2 + 4 * k]) != id) continue;
            uint32_t file = BE16(&d[table + 4 + 4 * k]);
            uint64_t entry = files + 4 + 10 * ((uint64_t)file - 1);
            if (file < 1 || file > count || entry + 10 > d.size()) return nullptr;
            uint64_t at = BE32(&d[entry]);
            if (at + 12 > d.size() || memcmp(&d[at], "MHWK", 4) || memcmp(&d[at + 8], "WAVE", 4)) return nullptr;
            uint64_t end = at + (BE16(&d[entry + 4]) | d[entry + 6] << 16);  // (the sound's own header says 32 too few)
            if (end > d.size()) end = d.size();
            for (uint64_t c = at + 12; c + 8 <= end; c += 8 + (uint64_t)BE32(&d[c + 4])) {
                if (memcmp(&d[c], "Data", 4) != 0) continue;
                if (c + 28 > end || BE16(&d[c + 8]) != 22050 || d[c + 15] != 2 || BE16(&d[c + 16]) != 1) return nullptr;
                frames = BE32(&d[c + 10]);
                return c + 28 + frames <= end ? &d[c + 28] : nullptr;
            }
            return nullptr;
        }
    }
    return nullptr;
}

// Both lines from the archive's own sounds; false if it hasn't the known recordings.
bool SpliceLines(const std::string& code, const std::vector<uint8_t>& d, Pcm& collector, Pcm& healer) {
    const Splice* splice = nullptr;
    for (const Splice& s : kSplices)
        if (code == s.code) splice = &s;
    if (!splice || d.size() < 28) return false;
    std::map<int, Pcm> sounds;
    uint32_t print = 2166136261u;
    for (int id : kLineSounds) {
        uint32_t frames = 0;
        const uint8_t* coded = FindSound(d, id, frames);
        if (!coded) return false;
        Pcm& pcm = sounds[id];
        pcm.rate = 22050, pcm.channels = 2;
        Ima left, right;
        for (uint32_t k = 0; k < frames; ++k) {
            print = (print ^ coded[k]) * 16777619u;
            pcm.samples.push_back(left.Decode(coded[k] >> 4)), pcm.samples.push_back(right.Decode(coded[k] & 15));
        }
    }
    if (print != splice->print) return false;
    auto make = [&](const std::vector<Piece>& pieces) {
        Pcm out;
        out.rate = 22050, out.channels = 2;
        std::vector<int> mix(2 * pieces.back().end);
        for (const Piece& p : pieces) {
            const std::vector<int16_t>& from = sounds[p.sound].samples;
            for (int n = p.at; n < p.end; ++n) {
                size_t k = 2 * (size_t)(p.from + n - p.at);
                if (k + 1 >= from.size()) break;
                double gain = 1;
                if (n - p.at < p.in) gain = (n - p.at + 0.5) / p.in;
                if (p.end - n <= p.out) gain = (p.end - n - 0.5) / p.out;
                mix[2 * n] += (int)(from[k] * gain), mix[2 * n + 1] += (int)(from[k + 1] * gain);
            }
        }
        for (int v : mix) out.samples.push_back(v > 32767 ? 32767 : v < -32768 ? -32768 : v);
        return out;
    };
    collector = make(splice->collector), healer = make(splice->healer);
    return true;
}

// The archive `d` with the lines added; false (d unusable) if it isn't laid out as expected.
bool AddLines(std::vector<uint8_t>& d, const std::vector<uint8_t>& collector, const std::vector<uint8_t>& healer) {
    uint32_t at = BE32(&d[20]), files = BE16(&d[24]), filesSize = BE16(&d[26]);
    if (at + files + filesSize > d.size() || files < 4 || filesSize < 4) return false;
    std::vector<uint8_t> dir(d.begin() + at, d.begin() + at + files + filesSize);
    uint32_t count = BE32(&dir[files]);
    if (4 + 10 * count > filesSize || filesSize + 20 > 0xffff) return false;
    dir.resize(files + 4 + 10 * count);
    uint8_t *collectorId = nullptr, *healerId = nullptr, *plasmaId = nullptr;  // the entries' file numbers (from 1)
    for (int t = 0, types = BE16(&dir[2]); t < types && 12u + 8 * t <= files; ++t) {
        if (memcmp(&dir[4 + 8 * t], "tWAV", 4) != 0) continue;
        size_t table = BE16(&dir[8 + 8 * t]);
        if (table + 2 > files) return false;
        for (int k = 0, n = BE16(&dir[table]); k < n && table + 6 + 4 * k <= files; ++k) {
            uint8_t* e = &dir[table + 2 + 4 * k];
            int id = BE16(e);
            if (id == kCollectorLine) collectorId = e + 2;
            if (id == kHealerLine) healerId = e + 2;
            if (id == kPlasmaLine) plasmaId = e + 2;
        }
    }
    if (!collectorId || !healerId || !plasmaId) return false;
    uint32_t like = BE16(collectorId);
    if (like < 1 || like > count) return false;
    uint8_t flags = dir[files + 4 + 10 * (like - 1) + 7] & 0xf8;  // (the low bits are the size's top ones)
    uint8_t rest[2] = {dir[files + 4 + 10 * (like - 1) + 8], dir[files + 4 + 10 * (like - 1) + 9]};
    memcpy(plasmaId, healerId, 2);
    Set16(collectorId, count + 1);
    Set16(healerId, count + 2);
    for (const std::vector<uint8_t>* sound : {&collector, &healer}) {
        d.resize((d.size() + 3) & ~(size_t)3);
        Put32(dir, d.size());
        Put16(dir, sound->size() & 0xffff);
        dir.push_back(sound->size() >> 16 & 0xff);
        dir.push_back(flags);
        dir.push_back(rest[0]), dir.push_back(rest[1]);
        d.insert(d.end(), sound->begin(), sound->end());
    }
    Set32(&dir[files], count + 2);
    d.resize((d.size() + 3) & ~(size_t)3);
    at = d.size();
    d.insert(d.end(), dir.begin(), dir.end());
    Set32(&d[4], d.size() - 8);
    Set32(&d[16], d.size());  // checked against the file's length when opened (0x4e6d03)
    Set32(&d[20], at);
    Set16(&d[26], dir.size() - files);
    return true;
}

// The complete archive's path, made if need be; "" if there are no lines to add.
std::string BuildMerged(const std::string& code) {
    std::string dir = g_dir + "Voices\\" + code + "\\";
    std::string c = dir + "collector_complete.wav", h = dir + "healer_complete.wav";
    static std::map<std::string, std::string> made;  // the files' versions -> the result, for alt-tab
    std::string key = code + "|" + Stamp(FileOf(code)) + "|" + Stamp(c) + "|" + Stamp(h);
    auto it = made.find(key);
    if (it != made.end()) return it->second;
    std::string& result = made[key];
    std::vector<uint8_t> d, there;
    if (!ReadAll(FileOf(code), d)) return "";
    Pcm collector, healer;
    bool own = !Stamp(c).empty() && !Stamp(h).empty();
    if (own) {
        collector = ReadWav(c), healer = ReadWav(h);
        if (collector.samples.empty() || healer.samples.empty()) {
            g_log("voices: %s is not a 16-bit PCM .wav, mono or stereo; the added lines are ignored",
                  collector.samples.empty() ? c.c_str() : h.c_str());
            own = false;
        }
    }
    if (!own && !SpliceLines(code, d, collector, healer)) {
        g_log("voices: no Collector or Healer line: %s holds other recordings than the ones they are made from",
              FileOf(code).c_str());
        return "";
    }
    if (!AddLines(d, SoundResource(collector), SoundResource(healer))) {
        g_log("voices: the lines could not be added to %s", FileOf(code).c_str());
        return "";
    }
    char temp[MAX_PATH] = "";
    GetTempPathA(sizeof temp, temp);
    for (const std::string& path : {dir + "GLOBSFX-complete.MHK", std::string(temp) + "WarBreedsHD-voices-" + code + ".MHK"}) {
        bool same = ReadAll(path, there) && there == d;  // kept from last time (another copy of the game may have it open)
        if (!same) {
            FILE* f = fopen(path.c_str(), "wb");
            if (!f) continue;
            size_t n = fwrite(d.data(), 1, d.size(), f);
            if (fclose(f) != 0 || n != d.size()) continue;
        }
        g_log("voices: Collector and Healer lines added, %s (%s)%s", own ? "from the player's .wav files" : "from the file's own words",
              path.c_str(), same ? "" : ": written");
        return result = path;
    }
    g_log("voices: the archive with the added lines could not be written; without them");
    return "";
}

HANDLE WINAPI h_CreateFileA(LPCSTR name, DWORD access, DWORD share, LPSECURITY_ATTRIBUTES sa, DWORD disposition,
                            DWORD flags, HANDLE templ) {
    const char* base = name ? strrchr(name, '\\') : nullptr;
    base = base ? base + 1 : name;
    if (base && _stricmp(base, "GLOBSFX.MHK") == 0) g_open = "en", g_openMerged = false;
    if (name && g_current != "en") {
        if (_stricmp(base, "GLOBSFX.MHK") == 0) {
            std::string merged = BuildMerged(g_current);
            if (!merged.empty()) {
                HANDLE h = o_CreateFileA(merged.c_str(), access, share, sa, disposition, flags, templ);
                if (h != INVALID_HANDLE_VALUE) {
                    g_log("voices: %s -> %s", name, merged.c_str());
                    g_open = g_current;
                    g_openMerged = true;
                    return h;
                }
                g_log("voices: %s could not be opened (%lu)", merged.c_str(), GetLastError());
            }
            std::string own = FileOf(g_current);
            HANDLE h = o_CreateFileA(own.c_str(), access, share, sa, disposition, flags, templ);
            if (h != INVALID_HANDLE_VALUE) {
                g_log("voices: %s -> %s", name, own.c_str());
                g_open = g_current;
                return h;
            }
            g_log("voices: %s could not be opened (%lu); English voices", own.c_str(), GetLastError());
        }
    }
    return o_CreateFileA(name, access, share, sa, disposition, flags, templ);
}

}  // namespace

void Install(const std::string& dir, void (*log)(const char*, ...)) {
    g_dir = dir;
    g_log = log;
    if (!render::HookImport(kCreateFileSlot, &h_CreateFileA, &o_CreateFileA)) log("voices: CreateFileA hook FAILED");
    bool ok = true;
    for (uintptr_t site : kCreateRegistriesCalls) ok &= PatchCall(site, kCreateRegistries, (void*)&HookCreateRegistries);
    log("voices: announcement queue emptied for each new game: %s", ok ? "hooked" : "FAILED (unexpected code)");
    log("voices: construction-complete lines remapped for the French and German voices: %s",
        PatchCall(kCompleteSoundCall, kPlaySound, (void*)&HookCompleteSound) ? "hooked" : "FAILED (unexpected code)");
    log("voices: the Esc menu doesn't wait for a voice: %s",
        PatchCall(kSoundBusyCall, kSoundBusy, (void*)&HookSoundBusy) ? "hooked" : "FAILED (unexpected code)");
}

const std::vector<std::string>& Available(bool rescan) {
    if (rescan || g_available.empty()) {
        g_available.clear();
        WIN32_FIND_DATAA fd;
        HANDLE h = FindFirstFileA((g_dir + "Voices\\*").c_str(), &fd);
        if (h != INVALID_HANDLE_VALUE) {
            do {
                if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || fd.cFileName[0] == '.') continue;
                std::string code = fd.cFileName;
                for (char& c : code) c = (char)tolower((unsigned char)c);
                if (code != "en" && Good(code)) g_available.push_back(code);
            } while (FindNextFileA(h, &fd));
            FindClose(h);
        }
    }
    return g_available;
}

void Set(const std::string& setting, const std::string& language) {
    std::string want = setting.empty() || _stricmp(setting.c_str(), "auto") == 0 ? language : setting;
    for (char& c : want) c = (char)tolower((unsigned char)c);
    if (want != "en" && !Good(want)) want = "en";
    if (want == g_current) return;
    g_current = want;
    g_log("voices: %s", want == "en" ? "English (the game's own)" : FileOf(want).c_str());
    // The sound files are open while the game runs (g_AppRunning): reopen them now,
    // as after alt-tab. Before that, the game's first open picks the choice up.
    if (*(short*)kAppRunning) {
        ((void(__fastcall*)(void*))kCloseSounds)((void*)kSoundPlayer);
        ((short(__fastcall*)(void*))kOpenSounds)((void*)kSoundPlayer);
    }
}

const std::string& Current() { return g_current; }

}  // namespace voices
