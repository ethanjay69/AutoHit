#pragma once

#include "scotland2/shared/loader.hpp"

// the name shown in game, including in BeatLeader's "submission disabled by" message
constexpr char const* DisplayName = "Chromatic";

// at this reach your sabers don't matter and every note gets hit wherever it is
constexpr float ReachAnywhere = 200;

struct Settings {
    bool enabled = true;
    float hitChance = 99;     // % of notes that get hit for you
    float lowScoreChance = 3; // % of hits that score 103-109 instead of 110-115
    float reach = 60;         // how close (cm) your saber has to be to a note
};

extern Settings settings;

void LoadSettings(modloader::ModInfo const& info);
void SaveSettings();
void RegisterSettingsUI();

// Blocks score uploads whenever the mod is on, and lifts the block when it is off.
void UpdateScoreBlock();
