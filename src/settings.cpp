#include "main.hpp"

#include "settings.hpp"

#include <algorithm>
#include <memory>

#include "UnityEngine/GameObject.hpp"
#include "beatsaber-hook/shared/config/config-utils.hpp"
#include "bsml/shared/BSML-Lite.hpp"
#include "bsml/shared/BSML.hpp"
#include "metacore/shared/game.hpp"

Settings settings;

static std::unique_ptr<Configuration> config;

void LoadSettings(modloader::ModInfo const& info) {
    config = std::make_unique<Configuration>(info);
    config->Load();
    auto& doc = config->config;
    if (doc.IsObject()) {
        if (doc.HasMember("enabled") && doc["enabled"].IsBool())
            settings.enabled = doc["enabled"].GetBool();
        if (doc.HasMember("hitChance") && doc["hitChance"].IsNumber())
            settings.hitChance = std::clamp(doc["hitChance"].GetFloat(), 0.0f, 100.0f);
        if (doc.HasMember("lowScoreChance") && doc["lowScoreChance"].IsNumber())
            settings.lowScoreChance = std::clamp(doc["lowScoreChance"].GetFloat(), 0.0f, 100.0f);
        if (doc.HasMember("reach") && doc["reach"].IsNumber())
            settings.reach = std::clamp(doc["reach"].GetFloat(), 0.0f, ReachAnywhere);
    }
    SaveSettings();
}

void SaveSettings() {
    if (!config)
        return;
    auto& doc = config->config;
    doc.SetObject();
    auto& alloc = doc.GetAllocator();
    doc.AddMember("enabled", settings.enabled, alloc);
    doc.AddMember("hitChance", settings.hitChance, alloc);
    doc.AddMember("lowScoreChance", settings.lowScoreChance, alloc);
    doc.AddMember("reach", settings.reach, alloc);
    config->Write();
}

void UpdateScoreBlock() {
    // BeatLeader, ScoreSaber and the base game leaderboards all respect this
    MetaCore::Game::SetScoreSubmission(DisplayName, !settings.enabled);
}

void RegisterSettingsUI() {
    BSML::Register::RegisterGameplaySetupTab(
        DisplayName,
        [](UnityEngine::GameObject* parent, bool firstActivation) {
            if (!firstActivation)
                return;
            auto layout = BSML::Lite::CreateVerticalLayoutGroup(parent);
            BSML::Lite::CreateToggle(layout, "Chromatic (blocks score uploads)", settings.enabled, [](bool value) {
                settings.enabled = value;
                UpdateScoreBlock();
                SaveSettings();
            });
            BSML::Lite::CreateSliderSetting(layout, "Notes hit %", 1, settings.hitChance, 0, 100, 0.2f, [](float value) {
                settings.hitChance = value;
                SaveSettings();
            });
            BSML::Lite::CreateSliderSetting(layout, "Saber reach (cm, 200 = anywhere)", 5, settings.reach, 0, ReachAnywhere, 0.2f, [](float value) {
                settings.reach = value;
                SaveSettings();
            });
            BSML::Lite::CreateSliderSetting(layout, "Low hits (103-109) %", 1, settings.lowScoreChance, 0, 100, 0.2f, [](float value) {
                settings.lowScoreChance = value;
                SaveSettings();
            });
        },
        // solo and online
        static_cast<BSML::MenuType>((int) BSML::MenuType::Solo | (int) BSML::MenuType::Online)
    );
}
