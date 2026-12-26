// LOBBY=1: the game's own lobby code (spacing 0x48c9c0, drawing 0x48cba0, clicks
// 0x48d2c0 through the scene's vtable) on a made-up lobby whose icons only record
// what they are asked to show; then the same on a client given the host's settings.
struct Rec { uint32_t vt; int icon, frame, x, y; bool drawn; };
std::string g_name[8]; int g_links, g_sends; char g_wire[0x234];
void __fastcall RecFrame(Rec* r, void*, void*, int f) { r->frame = (short)f; }
void __fastcall RecDraw(Rec* r, void*) { r->drawn = true; }
int __fastcall RecHit(Rec* r, void*, int x, int y) { return x >= r->x && x < r->x + 20 && y >= r->y && y < r->y + 20; }
void __fastcall RecPos(Rec* r, void*, int x, int y) { r->x = x; r->y = y; }
void __fastcall RecText(Rec* r, void*, const char* t) { g_name[r->icon & 7] = t; }
void __fastcall RecLink(void*, void*, int, int, int, int, int, int, int) { ++g_links; }
void __fastcall StubBase(void*, void*, int) {}
void __fastcall StubNone(void*, void*) {}
void __fastcall RecSend(void* c, void*) { memcpy(g_wire, (char*)c + 4, 0x234); ++g_sends; }
char g_lobby[0x3000]; uint32_t g_recVt[16];
Rec* R(int base, int w) { return (Rec*)(g_lobby + base + w * 0x2c); }
std::string Paint() {
    for (int w = 0; w < 8; ++w) { for (int b : {0x221c, 0x237c, 0x24dc, 0x263c, 0x279c}) R(b, w)->drawn = false, R(b, w)->frame = -1; g_name[w] = "-"; ((Rec*)(g_lobby + 0x3c + w * 0x43c))->drawn = false; }
    g_links = 0;
    ((void(__thiscall*)(void*))0x48c9c0)(g_lobby);
    ((void(__thiscall*)(void*, int))0x48cba0)(g_lobby, 0);
    std::string l; char b[160];
    for (int row = 0; row < 8; ++row) {
        int w = *(uint8_t*)(g_lobby + 0x2968 + 2 * row);
        if (!R(0x221c, w)->drawn) continue;
        snprintf(b, sizeof b, "[y%d %s ready%d team%d colour%d clan%d]", R(0x263c, w)->y, g_name[w].c_str(), R(0x263c, w)->frame - 0xf, R(0x279c, w)->frame - 0x24, R(0x237c, w)->frame - 6, R(0x24dc, w)->frame - 1);
        l += b;
    }
    return l;
}
int g_bad;
void Check(bool ok, const char* what) { Out("%s: %s", ok ? "ok  " : "FAIL", what); g_bad += !ok; }
int Rows(const std::string& s) { int n = 0; for (char c : s) n += c == '['; return n; }
void LobbyTest() {
    g_what = "lobby";
    void* f[16] = {}; f[0] = f[1] = f[2] = f[3] = f[4] = (void*)&StubNone;
    f[1] = (void*)&RecDraw; f[3] = (void*)&RecHit; f[4] = (void*)&RecPos; f[9] = (void*)&RecFrame;
    memcpy(g_recVt, f, sizeof f);
    for (int w = 0; w < 8; ++w) {
        for (int b : {0x221c, 0x237c, 0x24dc, 0x263c, 0x279c}) R(b, w)->vt = (uint32_t)g_recVt, R(b, w)->icon = w;
        Rec* t = (Rec*)(g_lobby + 0x3c + w * 0x43c); t->vt = (uint32_t)g_recVt; t->icon = w;
        F<short>(g_lobby, 0x2968 + 2 * w) = (short)w;
    }
    F<uint32_t>(g_lobby, 0) = 0x508214; F<short>(g_lobby, 0x292e) = 1; F<short>(g_lobby, 0x292c) = 1;
    At<void*>(0x5793c4) = g_lobby;
    Jmp(0x499da0, (void*)&RecText); Jmp(0x4675f0, (void*)&RecLink); Jmp(0x495090, (void*)&StubBase); Jmp(0x45d3e0, (void*)&RecSend);
    Jmp(0x46fa70, (void*)&StubNone); Jmp(0x4951f0, (void*)&RecHit);  // click sound; the base's own buttons
    Jmp(0x48cc55, (void*)0x48cd41);  // the drawing after the rows
    static char player[8][16]; char* reg = (char*)calloc(1, 0x100); At<char*>(0x57927c) = reg;
    auto places = [&](int n) { for (int i = 0; i < 8; ++i) F<char*>(reg, 4 + 4 * i) = i < n ? player[i] : nullptr; };
    char* cmd = (char*)0x578d40; char* s = cmd + 4;
    static int session[64]; F<void*>(cmd, 0x290) = session; F<short>(cmd, 0x2d0) = 1; F<int>(cmd, 0x2a4) = 101; F<short>(cmd, 0x306) = 1;
    F<void*>(cmd, 0x2ec) = nullptr; F<int>(cmd, 0x2f0) = 0;
    auto human = [&](int i, const char* n, int clan, int colour, int team) {
        char* q = s + i * 0x28; memset(q, 0, 0x28);
        if (!n) return;
        q[0] = 1; strcpy(q + 1, n); F<int>(q, 0x18) = 101 + i; q[0x1c] = (char)clan; q[0x1d] = (char)(0xbf + 8 * colour); q[0x1e] = (char)team;
    };
    auto click = [&](int base, int w, bool right) { Rec* r = R(base, w); return ((short(__thiscall*)(void*, int, int))(*(void***)g_lobby)[right ? 9 : 7])(g_lobby, r->x + 3, r->y + 3); };
    memset(s, 0, 0x234); strcpy(s + 0x170, "Maps\\4 coins.mhk");

    human(0, "Host", 0, 0, 1); places(5); F<int>(s, 0x220) = 4;
    std::string a = Paint(); Out("%s", a.c_str());
    Check(Rows(a) == 5, "1 human + 4 computer players on a 5-place map: 5 rows");
    places(4); a = Paint(); Out("%s", a.c_str());
    Check(Rows(a) == 4, "the same on a 4-place map: 4 rows (3 computer players fit)");
    human(1, "Ami", 1, 1, 1); a = Paint(); Out("%s", a.c_str());
    Check(Rows(a) == 4, "a friend joins: 2 humans + 2 computer players");
    F<int>(s, 0x220) = 2; Paint();
    int sent = g_sends;
    Check(click(0x279c, 2, false) == 1, "the host clicks a computer player's team");
    click(0x279c, 2, false); click(0x24dc, 3, false); click(0x24dc, 3, false); click(0x237c, 3, false);
    Check(g_sends >= sent + 5, "each click is sent to the others");
    std::string host = Paint(); Out("host   %s", host.c_str());
    // the friend's machine, from what was sent
    static char keep[0x234]; memcpy(keep, s, 0x234); memset(s, 0xcc, 0x234); memcpy(s, g_wire, 0x234); F<short>(cmd, 0x2d0) = 0; F<int>(cmd, 0x2a4) = 102;
    std::string client = Paint(); Out("client %s", client.c_str());
    Check(host == client, "the friend sees the same rows");
    sent = g_sends; click(0x279c, 2, false); click(0x24dc, 3, true); std::string again = Paint();
    Check(again == host && g_sends == sent, "the friend cannot change the computer players");
    F<short>(cmd, 0x2d0) = 1; F<int>(cmd, 0x2a4) = 101; memcpy(s, keep, 0x234);
    sent = g_sends; Paint(); Paint();
    Check(g_sends == sent, "nothing is resent when nothing changed");
    // everyone in one team
    auto allied = [&] { auto call = (short(__thiscall*)(void*))(0x48d0f1 + At<int32_t>(0x48d0ed)); return call(cmd); };
    for (int i = 0; i < 5 && Paint().find("team1", Paint().find("[y172")) == std::string::npos; ++i) click(0x279c, 2, false);
    Out("%s", Paint().c_str());
    Check(allied() == 0, "Start is allowed with the computer players against us");
    for (int w = 2; w < 4; ++w) for (int i = 0; i < 6 && R(0x279c, w)->frame != 0x25; ++i) click(0x279c, w, false), Paint();
    Out("%s", Paint().c_str());
    Check(allied() == 1, "Start is refused when everyone is allied");
    click(0x279c, 2, true); click(0x279c, 3, true); click(0x24dc, 3, true); click(0x237c, 3, true);
    Out("%s", Paint().c_str());
    F<int>(cmd, 0x144) = 1; sent = g_sends; click(0x279c, 2, false);
    Check(g_sends == sent, "no change once the host has said ready"); F<int>(cmd, 0x144) = 0;
    F<int>(s, 0x220) = 0; a = Paint(); Out("%s", a.c_str());
    Check(Rows(a) == 2, "no computer players: the lobby as before");
    F<int>(s, 0x220) = 7; places(8); a = Paint(); Out("%s", a.c_str());
    Check(Rows(a) == 8, "2 humans + 6 computer players on an 8-place map: 8 rows, distinct colours");
    Check(At<uint8_t>(0x48c330) == 0x90 && At<uint8_t>(0x48c331) == 0x90, "six lines in the settings list");
    Out("lobby: %d failure(s)", g_bad);
}
