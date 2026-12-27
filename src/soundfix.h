#pragma once
// Fix for a bug in the game's sound library that stalled big battles (issue 1).
namespace soundfix {
bool Install();  // false: the game's code isn't what was expected; nothing changed
}  // namespace soundfix
