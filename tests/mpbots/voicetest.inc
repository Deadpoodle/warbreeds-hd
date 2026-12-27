// VOICE=1: the game's own code opens GLOBSFX.MHK (through voices.cpp), finds the
// announcements by id and decodes them; the samples go to voice-<id>.raw.
void VoiceTest() {
    voices::Set(getenv("VOICELANG"), "en");
    g_what = "opening the sounds";
    short err = ((short(__fastcall*)(void*))0x463bd0)((void*)0x55aeb8);
    Out("open: %d", err);
    for (int id : {0x105, 0x106, 0x107, 0x10c, 0x110}) {
        g_what = "loading a sound";
        uint32_t res = ((uint32_t(__stdcall*)(uint32_t, int, int))0x4e6aa6)(0x74574156, id, 0);
        uint32_t h = res ? ((uint32_t(__stdcall*)(uint32_t, int))0x4e68cb)(res, 0) : 0;
        char* o = h ? ((char*(__stdcall*)(uint32_t))0x4c9118)(h) : nullptr;
        if (!o) { Out("sound %#x: resource %08x handle %08x, NOT playable (error %#x)", id, res, h, At<uint16_t>(0x5927e0)); continue; }
        int frames = F<int>(o, 0x7c), channels = F<uint16_t>(o, 0x82);
        Out("sound %#x: %d Hz %d ch %d bits encoding %d frames %d", id, F<uint16_t>(o, 0x78), channels, F<uint16_t>(o, 0x80), F<uint16_t>(o, 0x84), frames);
        std::vector<short> pcm((frames + 16) * channels);
        int state[3] = {};
        char* codec = F<char*>(o, 0x60);
        g_what = "decoding";
        short e = ((short(__cdecl*)(void*, void*, int, int, void*))F<void**>(codec, 0)[2])(codec, pcm.data(), frames, 0, state);
        char name[40]; snprintf(name, 40, "voice-%x.raw", id);
        FILE* f = fopen(name, "wb"); fwrite(pcm.data(), 2 * channels, frames, f); fclose(f);
        Out("  decoded: %d", e);
    }
}
