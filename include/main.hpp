#pragma once

// must come before the game headers
#include "scotland2/shared/modloader.h"

#include <fstream>

#include "beatsaber-hook/shared/utils/hooking.hpp"
#include "paper2_scotland2/shared/logger.hpp"

static constexpr auto logger = Paper::ConstLoggerContext(MOD_ID);
