#include "main.hpp"

#include "autohit.hpp"

#include <algorithm>
#include <random>
#include <unordered_map>
#include <vector>

#include "GlobalNamespace/AudioTimeSyncController.hpp"
#include "GlobalNamespace/BeatmapDifficultyMask.hpp"
#include "GlobalNamespace/BeatmapObjectManager.hpp"
#include "GlobalNamespace/BladeMovementDataElement.hpp"
#include "GlobalNamespace/BurstSliderGameNoteController.hpp"
#include "GlobalNamespace/ColorType.hpp"
#include "GlobalNamespace/CreateServerFormData.hpp"
#include "GlobalNamespace/CutScoreBuffer.hpp"
#include "GlobalNamespace/GameNoteController.hpp"
#include "GlobalNamespace/ISaberMovementData.hpp"
#include "GlobalNamespace/INetworkPlayer.hpp"
#include "GlobalNamespace/MultiplayerController.hpp"
#include "GlobalNamespace/MultiplayerLobbyConnectionController.hpp"
#include "GlobalNamespace/NoteController.hpp"
#include "GlobalNamespace/NoteCutInfo.hpp"
#include "GlobalNamespace/NoteData.hpp"
#include "GlobalNamespace/NoteSpawnData.hpp"
#include "GlobalNamespace/Saber.hpp"
#include "GlobalNamespace/SaberManager.hpp"
#include "GlobalNamespace/SaberMovementData.hpp"
#include "GlobalNamespace/SaberType.hpp"
#include "GlobalNamespace/ScoreModel.hpp"
#include "GlobalNamespace/SelectMultiplayerLobbyDestination.hpp"
#include "GlobalNamespace/SongPackMask.hpp"
#include "GlobalNamespace/StandardLevelGameplayManager.hpp"
#include "UnityEngine/Object.hpp"
#include "UnityEngine/Quaternion.hpp"
#include "UnityEngine/Transform.hpp"
#include "UnityEngine/Vector3.hpp"
#include "metacore/shared/events.hpp"
#include "metacore/shared/game.hpp"
#include "score.hpp"
#include "settings.hpp"

using namespace GlobalNamespace;

struct Plan {
    float time;    // earliest song time to hit the note at
    bool autoHit;  // false: left alone, so it is missed unless you touch it
};

enum class MapState { Unknown, Active, Inactive };

static std::mt19937 rng{std::random_device{}()};
static std::unordered_map<NoteController*, Plan> notes;
static std::unordered_map<CutScoreBuffer*, int> deficits;
static MapState mapState = MapState::Unknown;
static UnityW<SaberManager> sabers;
static float songTime = 0;
// true in a lobby you created or joined by code or invite, until you leave it
static bool inPrivateLobby = false;

static void ResetMap() {
    notes.clear();
    deficits.clear();
    sabers = nullptr;
    songTime = 0;
    mapState = MapState::Unknown;
}

// Decided once per map. Counts for solo, party, and private multiplayer lobbies.
// Never quick play, campaign or replays.
static bool IsActive() {
    if (mapState == MapState::Unknown) {
        auto const& blockers = MetaCore::Game::GetScoreSubmissionDisablers();
        bool replay = blockers.contains("Replay") || blockers.contains("replay");
        bool multiplayer = (bool) UnityEngine::Object::FindObjectOfType<MultiplayerController*>();
        bool solo = !multiplayer && (bool) UnityEngine::Object::FindObjectOfType<StandardLevelGameplayManager*>();
        bool active = settings.enabled && !replay && (solo || (multiplayer && inPrivateLobby));
        mapState = active ? MapState::Active : MapState::Inactive;
        logger.info("Map started, auto hit active: {}, multiplayer: {}, private lobby: {}", active, multiplayer, inPrivateLobby);
    }
    return mapState == MapState::Active;
}

static Saber* SaberFor(NoteController* note) {
    if (!sabers)
        sabers = UnityEngine::Object::FindObjectOfType<SaberManager*>();
    if (!sabers)
        return nullptr;
    return note->noteData->colorType == ColorType::ColorA ? sabers->_leftSaber : sabers->_rightSaber;
}

struct Slice {
    UnityEngine::Vector3 point;
    UnityEngine::Vector3 normal;
    UnityEngine::Vector3 direction;
};

// true if the saber is moving roughly along the note's allowed cut direction
static bool SwingLooksRight(Slice const& slice, NoteController* note) {
    // the note's local -Y axis points along its cut arrow (same as GetSlice's fallback)
    auto arrowDir = UnityEngine::Quaternion::op_Multiply(note->noteTransform->rotation, UnityEngine::Vector3(0, -1, 0));
    float dot = UnityEngine::Vector3::Dot(slice.direction, arrowDir.normalized);
    if (dot < 0)
        dot = -dot; // reverse swing also counts in-game
    return dot > 0.7f; // within ~45 degrees of the arrow
}

// Slice the way the saber is really moving, or neatly along the arrow if it is nearly still.
static Slice GetSlice(NoteController* note, Saber* saber) {
    auto transform = note->noteTransform;
    auto position = transform->position;
    auto movement = saber->_movementData;
    if (movement && movement->bladeSpeed > 2) {
        auto now = movement->lastAddedData;
        auto before = movement->prevAddedData;
        auto direction = UnityEngine::Vector3::op_Subtraction(now.topPos, before.topPos).normalized;
        if (now.segmentNormal.sqrMagnitude > 0.5f && direction.sqrMagnitude > 0.5f)
            return {position, now.segmentNormal, direction};
    }
    auto rotation = transform->rotation;
    return {
        position,
        UnityEngine::Quaternion::op_Multiply(rotation, UnityEngine::Vector3(1, 0, 0)),
        UnityEngine::Quaternion::op_Multiply(rotation, UnityEngine::Vector3(0, -1, 0))
    };
}

static void HitNote(NoteController* note, Saber* saber, Slice const& slice, bool touched) {
    // the game's own way of announcing a cut, so score, combo, sound and effects all work normally
    static auto sendCut = il2cpp_utils::FindMethodUnsafe(classof(NoteController*), "SendNoteWasCutEvent", 1);
    if (!sendCut)
        return;

    // if the saber wasn't moving along the arrow, claim the arrow direction instead,
    // so the replay never shows a wrong-direction cut with a good score
    Slice use = slice;
    if (!touched && !SwingLooksRight(slice, note)) {
        auto rotation = note->noteTransform->rotation;
        use = {
            slice.point,
            slice.normal,
            UnityEngine::Quaternion::op_Multiply(rotation, UnityEngine::Vector3(0, -1, 0))
        };
    }

    auto data = note->noteData;
    auto transform = note->noteTransform;
    // slight inaccuracy so cuts aren't pixel-perfect every time
    float dirDev = std::uniform_real_distribution<float>(0.0f, 15.0f)(rng);     // degrees off the arrow
    float centerDist = std::uniform_real_distribution<float>(0.0f, 0.15f)(rng); // up to 15cm off-center
    NoteCutInfo info(
        data,
        true,   // speedOK
        true,   // directionOK
        true,   // saberTypeOK
        false,  // wasCutTooSoon
        std::max(saber->bladeSpeed, 3.0f),
        use.direction,
        data->colorType == ColorType::ColorA ? SaberType::SaberA : SaberType::SaberB,
        data->time - songTime,
        dirDev,  // cutDirDeviation
        use.point,
        use.normal,
        0,  // cutAngle
        centerDist,  // cutDistanceToCenter
        note->worldRotation,
        note->inverseWorldRotation,
        transform->rotation,
        transform->position,
        (ISaberMovementData*) saber->_movementData
    );

    notes.erase(note);
    il2cpp_utils::RunMethod<void, false>(note, sendCut, byref(info));
}

static bool InReach(NoteController* note, Saber* saber) {
    if (settings.reach >= ReachAnywhere)
        return true;
    float meters = DistanceToBlade(note->noteTransform->position, saber->saberBladeBottomPos, saber->saberBladeTopPos);
    return meters * 100 <= settings.reach;
}

// once per frame while a song plays
MAKE_HOOK_MATCH(AutoHit_SongUpdate, &AudioTimeSyncController::Update, void, AudioTimeSyncController* self) {
    AutoHit_SongUpdate(self);
    songTime = self->songTime;
    if (notes.empty() || !IsActive())
        return;

    // hitting a note removes it from the map, so collect them first
    std::vector<NoteController*> due;
    for (auto const& [note, plan] : notes) {
        if (plan.autoHit && plan.time <= songTime)
            due.emplace_back(note);
    }
    for (auto note : due) {
        if (!notes.contains(note))
            continue;
        auto saber = SaberFor(note);
        if (saber && InReach(note, saber))
            HitNote(note, saber, GetSlice(note, saber), false);
    }
}

// keep track of every note on screen
MAKE_HOOK_MATCH(
    AutoHit_AddSpawnedNote,
    &BeatmapObjectManager::AddSpawnedNoteController,
    void,
    BeatmapObjectManager* self,
    NoteController* noteController,
    NoteSpawnData noteSpawnData
) {
    AutoHit_AddSpawnedNote(self, noteController, noteSpawnData);

    // other players' notes in multiplayer are different types, leave those alone
    if (!il2cpp_utils::try_cast<GameNoteController>(noteController) && !il2cpp_utils::try_cast<BurstSliderGameNoteController>(noteController))
        return;
    auto data = noteController->noteData;
    if (data->gameplayType == NoteData::GameplayType::Bomb || !(data->scoringType > NoteData::ScoringType::NoScore))
        return;
    // humans are late more often than early: mostly within ±30-90ms
    float offset = std::uniform_real_distribution<float>(-0.03f, 0.09f)(rng);
    notes[noteController] = {data->time + offset, Score::Chance(rng, settings.hitChance)};
}

MAKE_HOOK_MATCH(
    AutoHit_DespawnNote,
    static_cast<void (BeatmapObjectManager::*)(NoteController*)>(&BeatmapObjectManager::Despawn),
    void,
    BeatmapObjectManager* self,
    NoteController* noteController
) {
    notes.erase(noteController);
    AutoHit_DespawnNote(self, noteController);
}

// a missed note is final, never hit it afterwards
MAKE_HOOK_MATCH(
    AutoHit_NoteMissed,
    &BeatmapObjectManager::HandleNoteControllerNoteWasMissed,
    void,
    BeatmapObjectManager* self,
    NoteController* noteController
) {
    notes.erase(noteController);
    AutoHit_NoteMissed(self, noteController);
}

static bool HitTouchedNote(NoteController* note, UnityEngine::Vector3 point, UnityEngine::Quaternion orientation, UnityEngine::Vector3 direction) {
    if (!notes.contains(note) || !IsActive())
        return false;
    auto saber = SaberFor(note);
    if (!saber)
        return false;
    HitNote(note, saber, {point, UnityEngine::Quaternion::op_Multiply(orientation, UnityEngine::Vector3(0, 1, 0)), direction.normalized}, true);
    return true;
}

// touching a note yourself always counts as a good hit, whichever way you swing
MAKE_HOOK_MATCH(
    AutoHit_NoteTouched,
    &GameNoteController::HandleCut,
    void,
    GameNoteController* self,
    Saber* saber,
    UnityEngine::Vector3 cutPoint,
    UnityEngine::Quaternion orientation,
    UnityEngine::Vector3 cutDirVec,
    bool allowBadCut
) {
    if (!HitTouchedNote(self, cutPoint, orientation, cutDirVec))
        AutoHit_NoteTouched(self, saber, cutPoint, orientation, cutDirVec, allowBadCut);
}

MAKE_HOOK_MATCH(
    AutoHit_ChainTouched,
    &BurstSliderGameNoteController::HandleCut,
    void,
    BurstSliderGameNoteController* self,
    Saber* saber,
    UnityEngine::Vector3 cutPoint,
    UnityEngine::Quaternion orientation,
    UnityEngine::Vector3 cutDirVec,
    bool allowBadCut
) {
    if (!HitTouchedNote(self, cutPoint, orientation, cutDirVec))
        AutoHit_ChainTouched(self, saber, cutPoint, orientation, cutDirVec, allowBadCut);
}

// pick the score once per hit...
MAKE_HOOK_MATCH(AutoHit_ScoreInit, &CutScoreBuffer::Init, bool, CutScoreBuffer* self, ByRef<NoteCutInfo> noteCutInfo) {
    if (IsActive())
        deficits[self] = Score::RollDeficit(rng, settings.lowScoreChance);
    return AutoHit_ScoreInit(self, noteCutInfo);
}

// ...and apply it each time the game recalculates that hit
MAKE_HOOK_MATCH(AutoHit_ScoreRefresh, &CutScoreBuffer::RefreshScores, void, CutScoreBuffer* self) {
    AutoHit_ScoreRefresh(self);

    auto deficit = deficits.find(self);
    if (deficit == deficits.end() || !IsActive())
        return;
    auto rules = self->_noteScoreDefinition;
    // chain links are always worth a flat 20
    if (!rules || rules->fixedCutScore > 0)
        return;
    int before, center, after;
    Score::SplitDeficit(rules->maxBeforeCutScore, before,
                       rules->maxCenterDistanceCutScore, center,
                       rules->maxAfterCutScore, after, deficit->second);
    self->_beforeCutScore = before;
    self->_afterCutScore = after;
    self->_centerDistanceCutScore = center;
}

// know which kind of multiplayer lobby this is
MAKE_HOOK_MATCH(
    AutoHit_CreateLobby,
    &MultiplayerLobbyConnectionController::CreateParty,
    void,
    MultiplayerLobbyConnectionController* self,
    CreateServerFormData data
) {
    AutoHit_CreateLobby(self, data);
    inPrivateLobby = true;
}
MAKE_HOOK_MATCH(
    AutoHit_JoinByCode, &MultiplayerLobbyConnectionController::ConnectToParty, void, MultiplayerLobbyConnectionController* self, StringW serverCode
) {
    AutoHit_JoinByCode(self, serverCode);
    inPrivateLobby = true;
}
MAKE_HOOK_MATCH(
    AutoHit_JoinServer,
    &MultiplayerLobbyConnectionController::ConnectToServer,
    void,
    MultiplayerLobbyConnectionController* self,
    INetworkPlayer* server,
    StringW password
) {
    inPrivateLobby = false;
    AutoHit_JoinServer(self, server, password);
}
MAKE_HOOK_MATCH(
    AutoHit_QuickPlay,
    &MultiplayerLobbyConnectionController::ConnectToMatchmaking,
    void,
    MultiplayerLobbyConnectionController* self,
    BeatmapDifficultyMask beatmapDifficultyMask,
    SongPackMask songPackMask,
    bool allowSongSelection
) {
    inPrivateLobby = false;
    AutoHit_QuickPlay(self, beatmapDifficultyMask, songPackMask, allowSongSelection);
}
MAKE_HOOK_MATCH(
    AutoHit_JoinInvite,
    &MultiplayerLobbyConnectionController::CreateOrConnectToDestinationParty,
    void,
    MultiplayerLobbyConnectionController* self,
    SelectMultiplayerLobbyDestination* lobbyDestination
) {
    AutoHit_JoinInvite(self, lobbyDestination);
    inPrivateLobby = true;
}
MAKE_HOOK_MATCH(AutoHit_LeaveLobby, &MultiplayerLobbyConnectionController::LeaveLobby, void, MultiplayerLobbyConnectionController* self) {
    inPrivateLobby = false;
    AutoHit_LeaveLobby(self);
}

void InstallAutoHit() {
    INSTALL_HOOK(logger, AutoHit_SongUpdate);
    INSTALL_HOOK(logger, AutoHit_NoteMissed);
    INSTALL_HOOK(logger, AutoHit_CreateLobby);
    INSTALL_HOOK(logger, AutoHit_JoinByCode);
    INSTALL_HOOK(logger, AutoHit_JoinServer);
    INSTALL_HOOK(logger, AutoHit_QuickPlay);
    INSTALL_HOOK(logger, AutoHit_JoinInvite);
    INSTALL_HOOK(logger, AutoHit_LeaveLobby);
    INSTALL_HOOK(logger, AutoHit_AddSpawnedNote);
    INSTALL_HOOK(logger, AutoHit_DespawnNote);
    INSTALL_HOOK(logger, AutoHit_NoteTouched);
    INSTALL_HOOK(logger, AutoHit_ChainTouched);
    INSTALL_HOOK(logger, AutoHit_ScoreInit);
    INSTALL_HOOK(logger, AutoHit_ScoreRefresh);

    MetaCore::Events::AddCallback(MetaCore::Events::GameplaySceneStarted, ResetMap);
    MetaCore::Events::AddCallback(MetaCore::Events::GameplaySceneEnded, ResetMap);
}
