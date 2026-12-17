#pragma once

// The stock journal screen (ARCHITECTURE.md §15.9, roadmap M14.3): the started quests in a list
// on the left (active ones first, then completed and failed), and the focused one's details on
// the right: its name, the current stage's description and its objectives with their counts.
// Confirm on an active quest tracks it (the HUD's quest line follows it). East closes.

#include "ui/screen.hpp"

#include <functional>

namespace obskur {

class Engine;

struct JournalScreenDesc {
    std::function<void()> onClose;
};

// Pushes the screen onto the engine's UI stack and returns it.
ui::Screen& pushJournalScreen(Engine& engine, JournalScreenDesc desc = {});

} // namespace obskur
