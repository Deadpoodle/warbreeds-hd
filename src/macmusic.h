#pragma once
#include <windows.h>
#include <mmsystem.h>
#include <stdio.h>
#include <string>
#include "render/render.h"

// Wine WoW64 on Apple Silicon: the Steam CD driver's worker can crash when
// the game switches from menu to battle music. Keep its original playlist
// and notifications, but give each play request a separate process. No game
// files are moved and waveOut, voices and movie audio stay in the game.
namespace macmusic {
namespace {
decltype(&mciSendCommandA) original;
void (*writeLog)(const char*, ...);
HANDLE player, playing;
std::string directory, helper;
unsigned serial;

void Stop() {
    if (!player) return;
    // _inmm can deadlock on STOP, and a delayed abort notification can
    // interrupt the next playlist. This child only streams read-only music.
    bool started = WaitForSingleObject(playing, 0) == WAIT_OBJECT_0;
    DWORD status = STILL_ACTIVE;
    if (WaitForSingleObject(player, 0) == WAIT_TIMEOUT) {
        TerminateProcess(player, 0);
        WaitForSingleObject(player, 250);
    }
    GetExitCodeProcess(player, &status);
    writeLog("mac music: stopped, playback started %d, helper status %lu", started, status);
    CloseHandle(player);
    CloseHandle(playing);
    player = playing = nullptr;
}

DWORD WINAPI Command(MCIDEVICEID id, UINT msg, DWORD_PTR flags, DWORD_PTR data) {
    if (msg == MCI_STOP || msg == MCI_CLOSE || msg == MCI_PLAY) Stop();
    if (msg != MCI_PLAY || !data) return original(id, msg, flags, data);

    const auto& play = *reinterpret_cast<MCI_PLAY_PARMS*>(data);
    DWORD pid = GetCurrentProcessId();
    char name[80];
    snprintf(name, sizeof name, "Local\\WarBreedsHD.CD.%lu.%u", pid, ++serial);
    playing = CreateEventA(nullptr, TRUE, FALSE, name);
    if (!playing) {
        writeLog("mac music: cannot create playback event (%lu)", GetLastError());
        return MCIERR_HARDWARE;
    }
    char command[160];
    snprintf(command, sizeof command, "WBHDMusic.exe %lu %u %lu %lu %lu %lu", pid, serial,
             flags, play.dwCallback, play.dwFrom, play.dwTo);
    STARTUPINFOA startup{};
    startup.cb = sizeof startup;
    PROCESS_INFORMATION process{};
    if (!CreateProcessA(helper.c_str(), command, nullptr, nullptr, FALSE, CREATE_NO_WINDOW,
                        nullptr, directory.c_str(), &startup, &process)) {
        writeLog("mac music: cannot start helper (%lu)", GetLastError());
        CloseHandle(playing);
        playing = nullptr;
        return MCIERR_HARDWARE;
    }
    CloseHandle(process.hThread);
    player = process.hProcess;
    writeLog("mac music: play %lu to %lu, helper %lu", play.dwFrom, play.dwTo, process.dwProcessId);
    return 0;
}
}  // namespace

inline void Install(const std::string& path, void (*log)(const char*, ...)) {
    directory = path;
    helper = path + "WBHDMusic.exe";
    writeLog = log;
    // The same mciSendCommandA import used by the headless test backend.
    if (render::HookImport(0x595ab0, &Command, &original)) log("mac music: isolated CD playback enabled");
}
}  // namespace macmusic
