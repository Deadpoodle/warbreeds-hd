#pragma once
// Computer players in multiplayer: humans against (or beside) computer players.
// See mpbots.cpp for how, and for the desync check that comes with it.
#include <stdint.h>

namespace mpbots {

void Install(void (*log)(const char*, ...), const char* dir);
// Start of every simulation turn (pathing.cpp's turn hook). `allHd`: every human
// player said hello with this version, so the check's commands are understood.
void OnTurn(int turn, bool allHd);
// The players don't all have the same WarBreeds HD version.
void OnVersionMismatch();
// A SetStance command as executed (on every machine, same turn); true if it was ours.
bool OnStance(int id, int stance);

// The multiplayer lobby (skirmish_teams.cpp owns the hooks): a row was drawn; a click
// (true if it was on a computer player's clan, colour or team, the host's to pick).
void OnLobbyRow(void* lobby, int row);
bool OnLobbyClick(void* lobby, int x, int y, bool right);

}  // namespace mpbots
