// One short-lived WoW64 process per CD playlist. The player's own _inmm
// decodes the original local tracks. Exit on stop or if the game disappears.
#include <windows.h>
#include <mmsystem.h>
#include <stdio.h>
#include <stdlib.h>

int main(int argc, char** argv) {
    if (argc != 7) return 1;
    const auto arg = [argv](int i) { return strtoul(argv[i], nullptr, 10); };
    DWORD pid = arg(1);
    char name[80];
    snprintf(name, sizeof name, "Local\\WarBreedsHD.CD.%lu.%lu", pid, arg(2));
    HANDLE parent = OpenProcess(SYNCHRONIZE, FALSE, pid);
    HANDLE playing = OpenEventA(EVENT_MODIFY_STATE, FALSE, name);
    if (!parent || !playing || WaitForSingleObject(parent, 0) != WAIT_TIMEOUT) return 1;

    HMODULE mm = LoadLibraryA(".\\_inmm.dll");
    if (!mm) return 2;
    auto send = reinterpret_cast<decltype(&mciSendCommandA)>(GetProcAddress(mm, "mciSendCommandA"));
    if (!send) return 3;
    MCI_OPEN_PARMSA open{};
    open.lpstrDeviceType = "cdaudio";
    if (send(0, MCI_OPEN, MCI_OPEN_TYPE | MCI_WAIT, (DWORD_PTR)&open)) return 4;
    MCIDEVICEID id = open.wDeviceID;
    MCI_SET_PARMS format{};
    format.dwTimeFormat = MCI_FORMAT_TMSF;
    if (send(id, MCI_SET, MCI_SET_TIME_FORMAT | MCI_WAIT, (DWORD_PTR)&format)) return 5;
    // The callback window belongs to the game, so it still receives MM_MCINOTIFY.
    MCI_PLAY_PARMS play{arg(4), arg(5), arg(6)};
    if (WaitForSingleObject(parent, 0) != WAIT_TIMEOUT) return 0;
    if (send(id, MCI_PLAY, arg(3), (DWORD_PTR)&play)) return 6;
    SetEvent(playing);
    // The game owns our lifetime. Also exit if it terminates unexpectedly.
    WaitForSingleObject(parent, INFINITE);
    return 0;
}
