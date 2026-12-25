#include "main.hpp"

#include "autohit.hpp"
#include "settings.hpp"

static modloader::ModInfo modInfo = {MOD_ID, VERSION, 0};

extern "C" __attribute__((visibility("default"))) void setup(CModInfo* info) {
    *info = modInfo.to_c();
    Paper::Logger::RegisterFileContextId(MOD_ID);
    LoadSettings(modInfo);
}

extern "C" __attribute__((visibility("default"))) void late_load() {
    il2cpp_functions::Init();
    UpdateScoreBlock();
    InstallAutoHit();
    RegisterSettingsUI();
    logger.info("AutoHit loaded, enabled: {}", settings.enabled);
}
