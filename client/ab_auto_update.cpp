// BYTE Engineering — Arena Breakout Global (UE4 ARM64) Auto-Offset Updater & Code Generator v1.8
// Strictly 100% READ-ONLY (BYTE_IOC_INFO / BYTE_IOC_READ / BYTE_IOC_BATCH_READ only — zero writes).
// Fixes v1.0 chunk-stride alignment (4096 % 24) and resolves ALL struct fields via UE4 FField + SuperStruct
// reflection so future game updates produce 100% [VERIFIED LIVE] .hpp / .cpp / .ini files.

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <elf.h>
#include <fstream>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "byte_mem_client.hpp"

namespace {

class DualLog {
public:
    bool Open(const std::string& path) {
        if (path.empty()) return false;
        fp_ = std::fopen(path.c_str(), "wb");
        return fp_ != nullptr;
    }
    ~DualLog() { if (fp_) std::fclose(fp_); }

    void Printf(const char* fmt, ...) {
        char buf[4096];
        va_list ap;
        va_start(ap, fmt);
        int n = std::vsnprintf(buf, sizeof(buf), fmt, ap);
        va_end(ap);
        if (n <= 0) return;
        const size_t len = std::min<size_t>(static_cast<size_t>(n), sizeof(buf) - 1U);
        std::fwrite(buf, 1, len, stdout);
        if (fp_) std::fwrite(buf, 1, len, fp_);
        std::fflush(stdout);
        if (fp_) std::fflush(fp_);
    }

private:
    FILE* fp_ = nullptr;
};

struct FieldVal {
    uint64_t val      = 0;
    bool     verified = false;
    std::string note;
};

struct ReflectedProp {
    uint32_t offset    = 0;
    uint8_t  byte_mask = 0xFFU;
    std::string type;
};

struct DiscoveredOffsets {
    std::string pkg          = "com.proximabeta.mf.uamo";
    std::string mod_name     = "libUE4.so";
    std::string game_version = "1.0.516.516";
    std::string version_code = "516";
    std::string map_name     = "unknown";
    std::string timestamp;

    // Static RVAs inside REAL libUE4.so (.bss vault)
    FieldVal rva_fname_cur_block   { 0x10E233C0ULL, false, "FNamePool Entries.CurrentBlock" };
    FieldVal rva_fname_blocks      { 0x10E233C8ULL, false, "FNamePool Entries.Blocks[0]" };
    FieldVal rva_guobject_objs     { 0x10E43330ULL, false, "TUObjectArray::Objects" };
    FieldVal rva_gworld            { 0x1108BCB8ULL, false, "UWorld*" };

    // FNamePool & GUObjectArray decoding params
    uint32_t fname_header_bytes    = 2U;
    uint32_t fname_len_shift       = 6U;
    uint32_t fname_stride          = 2U;
    uint8_t  fname_xor_key         = 0U;
    uint32_t uobject_chunk_size    = 65536U;
    uint32_t uobject_item_stride   = 24U;

    // UObject header
    FieldVal uobj_class_private    { 0x010ULL, true,  "UObject::ClassPrivate" };
    FieldVal uobj_name_private     { 0x018ULL, true,  "UObject::NamePrivate" };
    FieldVal uobj_outer_private    { 0x020ULL, true,  "UObject::OuterPrivate" };

    // Core World / Level / GameInstance / Controller / Camera
    FieldVal world_persistent_lvl  { 0x030ULL, false, "UWorld::PersistentLevel" };
    FieldVal world_levels          { 0x138ULL, false, "UWorld::Levels (TArray<ULevel*>)" };
    FieldVal world_game_state      { 0x120ULL, false, "UWorld::GameState" };
    FieldVal world_owning_gi       { 0x180ULL, false, "UWorld::OwningGameInstance" };
    FieldVal level_actors          { 0x098ULL, false, "ULevel::Actors (TArray<AActor*>)" };
    FieldVal gi_local_players      { 0x038ULL, false, "UGameInstance::LocalPlayers" };
    FieldVal lp_player_controller  { 0x030ULL, false, "ULocalPlayer::PlayerController" };
    FieldVal pc_ack_pawn           { 0x330ULL, false, "APlayerController::AcknowledgedPawn" };
    FieldVal pc_cam_mgr            { 0x398ULL, false, "APlayerController::PlayerCameraManager" };
    FieldVal cam_pov_primary       { 0x1ED0ULL, false, "PlayerCameraManager::CameraCachePrivate.POV" };
    FieldVal cam_pov_fallback      { 0x1100ULL, false, "PlayerCameraManager secondary POV" };
    FieldVal pov_loc               { 0x000ULL, true,  "FMinimalViewInfo::Location" };
    FieldVal pov_rot               { 0x00CULL, true,  "FMinimalViewInfo::Rotation" };
    FieldVal pov_fov               { 0x018ULL, false, "FMinimalViewInfo::FOV" };

    // Actor / SceneComponent / Character (resolved via UE4 FField reflection!)
    FieldVal actor_owner           { 0x0108ULL, false, "AActor::Owner" };
    FieldVal actor_root_comp       { 0x0158ULL, false, "AActor::RootComponent" };
    FieldVal scene_attach_parent   { 0x00F0ULL, false, "USceneComponent::AttachParent" };
    FieldVal scene_rel_loc         { 0x0154ULL, false, "USceneComponent::RelativeLocation" };
    FieldVal scene_rel_rot         { 0x0160ULL, false, "USceneComponent::RelativeRotation" };
    FieldVal char_mesh             { 0x0370ULL, false, "ACharacter::Mesh" };

    // GameState / PlayerState / SGPlayerState / SGAICharacter / Corpse (UE4 reflection)
    FieldVal gs_player_array       { 0x0318ULL, false, "AGameStateBase::PlayerArray" };
    FieldVal ps_bot_flags          { 0x030AULL, false, "APlayerState::bIsABot byte" };
    uint8_t  ps_bot_mask           = 0x08U;
    FieldVal ps_pawn_private       { 0x0360ULL, false, "APlayerState::PawnPrivate" };
    FieldVal ps_player_name        { 0x0440ULL, false, "APlayerState::PlayerNamePrivate" };
    FieldVal sgps_character        { 0x05E0ULL, false, "SGPlayerState::SGCharacter" };
    FieldVal sgps_team_index       { 0x0620ULL, false, "SGPlayerState::TeamIndex" };
    FieldVal sgps_zone_name        { 0x0720ULL, false, "SGPlayerState::ZonePlayerName" };
    FieldVal sgps_death_type       { 0x0B50ULL, false, "SGPlayerState::DeathType" };
    FieldVal sgps_dummy_items      { 0x0D70ULL, false, "SGPlayerState::SyncDummyNetItems" };
    FieldVal sgps_dummy_inv_mgr    { 0x0E98ULL, false, "SGPlayerState::ClientDummyInventoryMgr" };
    FieldVal sgps_dummy_corpses    { 0x0EB0ULL, false, "SGPlayerState::SyncDummyNetCorpses" };
    FieldVal sgps_dummy_corpse_mgr { 0x0FD8ULL, false, "SGPlayerState::ClientDummyCorpseMgr" };
    FieldVal sgai_squad_type       { 0x2098ULL, false, "SGAICharacter::AISquadType" };
    FieldVal sgai_team_index       { 0x2074ULL, false, "SGAICharacter::AITeamIndex" };
    FieldVal sgai_active           { 0x21D0ULL, false, "SGAICharacter::bActive" };
    FieldVal sgai_safe_keeper      { 0x21E8ULL, false, "SGAICharacter::IsSafeKeeper" };
    FieldVal sgai_name             { 0x2250ULL, false, "SGAICharacter::AIName" };
    FieldVal corpse_ready_loot     { 0x0140ULL, false, "SGCharacterBeUsedCorpseComponent::bIsReadyForLoot" };
    FieldVal sgchar_corpse_comp    { 0x25F8ULL, false, "BP_UamAICharacter_C::BeUsedCorpseComponent" };
    FieldVal sgchar_is_dead        { 0x0000ULL, false, "SGCharacter::bIsDead / bDead (auto-reflected)" };
    uint8_t  sgchar_is_dead_mask   = 0xFFU;

    // Live Skeleton Offsets
    FieldVal mesh_skel_asset       { 0x06D0ULL, false, "USkinnedMeshComponent::SkeletalMesh" };
    FieldVal mesh_comp_to_world    { 0x0310ULL, false, "USceneComponent::ComponentToWorld (FTransform)" };
    FieldVal mesh_bone_array       { 0x0700ULL, false, "USkinnedMeshComponent::BoneArray (TArray<FTransform>)" };

    // Reflection layout (dynamically calibrated at runtime & exported to .dat!)
    uint32_t ref_super_off         = 0x40U;
    uint32_t ref_child_props_off   = 0x50U;
    uint32_t ref_ff_class_off      = 0x08U;
    uint32_t ref_ff_next_off       = 0x20U;
    uint32_t ref_ff_name_off       = 0x28U;
    uint32_t ref_fp_offset_off     = 0x4CU;
    uint32_t ref_fp_bool_mask_off  = 0x7AU; // UE4.25+ FBoolProperty::ByteMask (+0x7A)

    // Live health flags for strict CoreVerified=1 gating
    bool     live_uworld_found     = false;
    bool     reflection_calibrated = false;
    bool     uobj_layout_verified  = false;
};

static std::string CurrentTimestampUtc() {
    const std::time_t now = std::time(nullptr);
    struct tm tm_buf{};
    gmtime_r(&now, &tm_buf);
    char buf[64];
    std::strftime(buf, sizeof(buf), "%Y-%m-%d %H:%M:%S UTC", &tm_buf);
    return std::string(buf);
}

static std::string FormatStatusComment(const FieldVal& fv) {
    return std::string("// [") + (fv.verified ? "VERIFIED LIVE" : "FALLBACK") + "] " + fv.note;
}

static bool WriteHeaderHpp(const std::string& path, const DiscoveredOffsets& o) {
    FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) return false;

    std::fprintf(f, "#pragma once\n#include <cstdint>\n\n");
    std::fprintf(f, "// =========================================================================\n");
    std::fprintf(f, "// BYTE Engineering — Arena Breakout Global Auto-Generated Offsets Header\n");
    std::fprintf(f, "// Package      : %s (%s)\n", o.pkg.c_str(), o.mod_name.c_str());
    std::fprintf(f, "// Game Version : %s (versionCode=%s)\n", o.game_version.c_str(), o.version_code.c_str());
    std::fprintf(f, "// Map Verified : %s\n", o.map_name.c_str());
    std::fprintf(f, "// Generated At : %s (100%% Read-Only Auto-Updater v1.8)\n", o.timestamp.c_str());
    std::fprintf(f, "// Drop directly into: overlay/ab_offsets.hpp\n");
    std::fprintf(f, "// =========================================================================\n\n");

    std::fprintf(f, "namespace ab {\n\n");
    std::fprintf(f, "inline constexpr const char* kTargetPackage = \"%s\";\n", o.pkg.c_str());
    std::fprintf(f, "inline constexpr const char* kTargetModule  = \"%s\";\n", o.mod_name.c_str());
    std::fprintf(f, "inline constexpr const char* kGameVersion   = \"%s\";\n\n", o.game_version.c_str());

    auto emit64 = [&](const char* name, const FieldVal& fv) {
        std::fprintf(f, "inline constexpr uint64_t %-24s = 0x%08llXULL; %s\n",
                     name, static_cast<unsigned long long>(fv.val), FormatStatusComment(fv).c_str());
    };

    std::fprintf(f, "// Static RVAs inside REAL libUE4.so (.bss vault)\n");
    emit64("kRvaFNamePoolCurBlock", o.rva_fname_cur_block);
    emit64("kRvaFNamePoolBlocks",   o.rva_fname_blocks);
    emit64("kRvaGUObjectArrayObjs", o.rva_guobject_objs);
    emit64("kRvaGWorld",            o.rva_gworld);

    std::fprintf(f, "\n// FNamePool & GUObjectArray decoding parameters\n");
    std::fprintf(f, "inline constexpr uint32_t kFNameHeaderBytes        = %uU;\n", o.fname_header_bytes);
    std::fprintf(f, "inline constexpr uint32_t kFNameLenShift           = %uU;\n", o.fname_len_shift);
    std::fprintf(f, "inline constexpr uint32_t kFNameStride             = %uU;\n", o.fname_stride);
    std::fprintf(f, "inline constexpr uint8_t  kFNameXorKey             = 0x%02XU;\n", o.fname_xor_key);
    std::fprintf(f, "inline constexpr uint32_t kUObjectChunkSize        = %uU;\n", o.uobject_chunk_size);
    std::fprintf(f, "inline constexpr uint32_t kUObjectItemStride       = %uU;\n\n", o.uobject_item_stride);

    std::fprintf(f, "// UObject Header\n");
    emit64("kUObjectClassPrivate", o.uobj_class_private);
    emit64("kUObjectNamePrivate",  o.uobj_name_private);
    emit64("kUObjectOuterPrivate", o.uobj_outer_private);

    std::fprintf(f, "\n// World / Level / GameInstance / Controller / Camera\n");
    emit64("kWorldPersistentLevel",  o.world_persistent_lvl);
    emit64("kWorldLevels",           o.world_levels);
    emit64("kWorldGameState",        o.world_game_state);
    emit64("kWorldOwningGameInst",   o.world_owning_gi);
    emit64("kLevelActorsArray",      o.level_actors);
    emit64("kGameInstLocalPlayers",  o.gi_local_players);
    emit64("kLocalPlayerController", o.lp_player_controller);
    emit64("kControllerAckPawn",     o.pc_ack_pawn);
    emit64("kControllerCamManager",  o.pc_cam_mgr);
    emit64("kCamMgrPovPrimary",      o.cam_pov_primary);
    emit64("kCamMgrPovFallback",     o.cam_pov_fallback);
    emit64("kPovLocationOff",        o.pov_loc);
    emit64("kPovRotationOff",        o.pov_rot);
    emit64("kPovFovOff",             o.pov_fov);

    std::fprintf(f, "\n// Actor / SceneComponent / Character\n");
    emit64("kActorOwner",          o.actor_owner);
    emit64("kActorRootComponent",  o.actor_root_comp);
    emit64("kSceneAttachParent",   o.scene_attach_parent);
    emit64("kSceneRelLocation",    o.scene_rel_loc);
    emit64("kSceneRelRotation",    o.scene_rel_rot);
    emit64("kCharacterMesh",       o.char_mesh);

    std::fprintf(f, "\n// GameState / PlayerState / SGPlayerState / SGAICharacter / Corpse\n");
    emit64("kGameStatePlayerArray", o.gs_player_array);
    emit64("kPlayerStateBotFlags",  o.ps_bot_flags);
    std::fprintf(f, "inline constexpr uint8_t  kPlayerStateBotMask      = 0x%02XU;\n", o.ps_bot_mask);
    emit64("kPlayerStatePawn",      o.ps_pawn_private);
    emit64("kPlayerStateName",      o.ps_player_name);
    emit64("kSGPSCharacter",        o.sgps_character);
    emit64("kSGPSTeamIndex",        o.sgps_team_index);
    emit64("kSGPSZonePlayerName",   o.sgps_zone_name);
    emit64("kSGPSDeathType",        o.sgps_death_type);
    emit64("kSGPSDummyNetItems",    o.sgps_dummy_items);
    emit64("kSGPSDummyInvMgr",      o.sgps_dummy_inv_mgr);
    emit64("kSGPSDummyNetCorpses",  o.sgps_dummy_corpses);
    emit64("kSGPSDummyCorpseMgr",   o.sgps_dummy_corpse_mgr);
    emit64("kSGAISquadType",        o.sgai_squad_type);
    emit64("kSGAITeamIndex",        o.sgai_team_index);
    emit64("kSGAIActive",           o.sgai_active);
    emit64("kSGAISafeKeeper",       o.sgai_safe_keeper);
    emit64("kSGAIName",             o.sgai_name);
    emit64("kCorpseReadyForLoot",   o.corpse_ready_loot);
    emit64("kSGCharCorpseComp",     o.sgchar_corpse_comp);
    emit64("kSGCharIsDead",         o.sgchar_is_dead);
    std::fprintf(f, "inline constexpr uint8_t  kSGCharIsDeadMask        = 0x%02XU;\n", o.sgchar_is_dead_mask);

    std::fprintf(f, "\n// Live Skeleton Offsets (USkeletalMeshComponent)\n");
    emit64("kMeshSkeletalMesh",     o.mesh_skel_asset);
    emit64("kMeshComponentToWorld", o.mesh_comp_to_world);
    emit64("kMeshBoneArray",        o.mesh_bone_array);

    std::fprintf(f, "\n} // namespace ab\n");
    std::fclose(f);
    return true;
}

static bool WriteSourceCpp(const std::string& path, const DiscoveredOffsets& o) {
    FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) return false;

    std::fprintf(f, "// =========================================================================\n");
    std::fprintf(f, "// BYTE Engineering — Arena Breakout Global Auto-Generated Offsets Source (.cpp)\n");
    std::fprintf(f, "// Package      : %s (%s)\n", o.pkg.c_str(), o.mod_name.c_str());
    std::fprintf(f, "// Game Version : %s (versionCode=%s)\n", o.game_version.c_str(), o.version_code.c_str());
    std::fprintf(f, "// Map Verified : %s\n", o.map_name.c_str());
    std::fprintf(f, "// Generated At : %s (100%% Read-Only Auto-Updater v1.8)\n", o.timestamp.c_str());
    std::fprintf(f, "// =========================================================================\n\n");
    std::fprintf(f, "#include <cstdint>\n\n");
    std::fprintf(f, "namespace ab_offsets {\n\n");
    std::fprintf(f, "extern const char* const kTargetPackage = \"%s\";\n", o.pkg.c_str());
    std::fprintf(f, "extern const char* const kTargetModule  = \"%s\";\n", o.mod_name.c_str());
    std::fprintf(f, "extern const char* const kGameVersion   = \"%s\";\n\n", o.game_version.c_str());

    auto emit64 = [&](const char* name, const FieldVal& fv) {
        std::fprintf(f, "extern const uint64_t %-24s = 0x%08llXULL; %s\n",
                     name, static_cast<unsigned long long>(fv.val), FormatStatusComment(fv).c_str());
    };

    emit64("kRvaFNamePoolCurBlock", o.rva_fname_cur_block);
    emit64("kRvaFNamePoolBlocks",   o.rva_fname_blocks);
    emit64("kRvaGUObjectArrayObjs", o.rva_guobject_objs);
    emit64("kRvaGWorld",            o.rva_gworld);
    std::fprintf(f, "extern const uint32_t kFNameHeaderBytes        = %uU;\n", o.fname_header_bytes);
    std::fprintf(f, "extern const uint32_t kFNameLenShift           = %uU;\n", o.fname_len_shift);
    std::fprintf(f, "extern const uint32_t kFNameStride             = %uU;\n", o.fname_stride);
    std::fprintf(f, "extern const uint8_t  kFNameXorKey             = 0x%02XU;\n", o.fname_xor_key);
    std::fprintf(f, "extern const uint32_t kUObjectChunkSize        = %uU;\n", o.uobject_chunk_size);
    std::fprintf(f, "extern const uint32_t kUObjectItemStride       = %uU;\n\n", o.uobject_item_stride);

    emit64("kUObjectClassPrivate",   o.uobj_class_private);
    emit64("kUObjectNamePrivate",    o.uobj_name_private);
    emit64("kUObjectOuterPrivate",   o.uobj_outer_private);
    emit64("kWorldPersistentLevel",  o.world_persistent_lvl);
    emit64("kWorldLevels",           o.world_levels);
    emit64("kWorldGameState",        o.world_game_state);
    emit64("kWorldOwningGameInst",   o.world_owning_gi);
    emit64("kLevelActorsArray",      o.level_actors);
    emit64("kGameInstLocalPlayers",  o.gi_local_players);
    emit64("kLocalPlayerController", o.lp_player_controller);
    emit64("kControllerAckPawn",     o.pc_ack_pawn);
    emit64("kControllerCamManager",  o.pc_cam_mgr);
    emit64("kCamMgrPovPrimary",      o.cam_pov_primary);
    emit64("kCamMgrPovFallback",     o.cam_pov_fallback);
    emit64("kPovLocationOff",        o.pov_loc);
    emit64("kPovRotationOff",        o.pov_rot);
    emit64("kPovFovOff",             o.pov_fov);
    emit64("kActorOwner",            o.actor_owner);
    emit64("kActorRootComponent",    o.actor_root_comp);
    emit64("kSceneAttachParent",     o.scene_attach_parent);
    emit64("kSceneRelLocation",      o.scene_rel_loc);
    emit64("kSceneRelRotation",      o.scene_rel_rot);
    emit64("kCharacterMesh",         o.char_mesh);
    emit64("kGameStatePlayerArray",  o.gs_player_array);
    emit64("kPlayerStateBotFlags",   o.ps_bot_flags);
    std::fprintf(f, "extern const uint8_t  kPlayerStateBotMask      = 0x%02XU;\n", o.ps_bot_mask);
    emit64("kPlayerStatePawn",       o.ps_pawn_private);
    emit64("kPlayerStateName",       o.ps_player_name);
    emit64("kSGPSCharacter",         o.sgps_character);
    emit64("kSGPSTeamIndex",         o.sgps_team_index);
    emit64("kSGPSZonePlayerName",    o.sgps_zone_name);
    emit64("kSGPSDeathType",         o.sgps_death_type);
    emit64("kSGPSDummyNetItems",     o.sgps_dummy_items);
    emit64("kSGPSDummyInvMgr",       o.sgps_dummy_inv_mgr);
    emit64("kSGPSDummyNetCorpses",   o.sgps_dummy_corpses);
    emit64("kSGPSDummyCorpseMgr",    o.sgps_dummy_corpse_mgr);
    emit64("kSGAISquadType",         o.sgai_squad_type);
    emit64("kSGAITeamIndex",         o.sgai_team_index);
    emit64("kSGAIActive",            o.sgai_active);
    emit64("kSGAISafeKeeper",        o.sgai_safe_keeper);
    emit64("kSGAIName",              o.sgai_name);
    emit64("kCorpseReadyForLoot",    o.corpse_ready_loot);
    emit64("kSGCharCorpseComp",      o.sgchar_corpse_comp);
    emit64("kSGCharIsDead",          o.sgchar_is_dead);
    std::fprintf(f, "extern const uint8_t  kSGCharIsDeadMask        = 0x%02XU;\n", o.sgchar_is_dead_mask);
    emit64("kMeshSkeletalMesh",      o.mesh_skel_asset);
    emit64("kMeshComponentToWorld",  o.mesh_comp_to_world);
    emit64("kMeshBoneArray",         o.mesh_bone_array);

    std::fprintf(f, "\n} // namespace ab_offsets\n");
    std::fclose(f);
    return true;
}

static int CountVerifiedFields(const DiscoveredOffsets& o, int& out_total, bool& out_core_ok) {
    const FieldVal* core_fields[] = {
        &o.rva_fname_blocks, &o.rva_guobject_objs, &o.rva_gworld,
        &o.world_persistent_lvl, &o.world_levels, &o.world_game_state, &o.world_owning_gi,
        &o.level_actors, &o.gi_local_players, &o.lp_player_controller,
        &o.pc_ack_pawn, &o.pc_cam_mgr, &o.cam_pov_primary, &o.cam_pov_fallback,
        &o.actor_owner, &o.actor_root_comp, &o.scene_attach_parent, &o.scene_rel_loc, &o.scene_rel_rot,
        &o.char_mesh, &o.mesh_skel_asset, &o.mesh_comp_to_world, &o.mesh_bone_array,
        &o.gs_player_array, &o.ps_bot_flags, &o.ps_pawn_private, &o.ps_player_name,
        &o.sgps_character, &o.sgps_team_index, &o.sgps_zone_name, &o.sgps_death_type,
        &o.sgps_dummy_items, &o.sgps_dummy_inv_mgr, &o.sgps_dummy_corpses, &o.sgps_dummy_corpse_mgr,
        &o.sgai_squad_type, &o.sgai_team_index, &o.sgai_active, &o.sgai_safe_keeper, &o.sgai_name,
        &o.corpse_ready_loot, &o.sgchar_corpse_comp
    };
    out_total = static_cast<int>(sizeof(core_fields) / sizeof(core_fields[0]));
    int ok = 0;
    for (const FieldVal* fv : core_fields) if (fv->verified) ok++;
    out_core_ok = o.rva_fname_blocks.verified &&
                  o.rva_guobject_objs.verified &&
                  (o.rva_gworld.verified || o.live_uworld_found) &&
                  o.reflection_calibrated &&
                  o.world_persistent_lvl.verified &&
                  o.actor_root_comp.verified &&
                  o.char_mesh.verified;
    return ok;
}

static bool WriteOffsetsIni(const std::string& path, const DiscoveredOffsets& o) {
    FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) return false;
    int tot = 0; bool core_ok = false;
    const int ok = CountVerifiedFields(o, tot, core_ok);
    std::fprintf(f, "# Runtime Profile (%s / %s)\n",
                 o.game_version.c_str(), o.timestamp.c_str());
    std::fprintf(f, "# LiveVerified=%d/%d CoreVerified=%d\n", ok, tot, core_ok ? 1 : 0);
    auto kv = [&](const char* k, uint64_t v) {
        std::fprintf(f, "%s=0x%llX\n", k, static_cast<unsigned long long>(v));
    };
    std::fprintf(f, "updater_ver=20\n");
    std::fprintf(f, "CoreVerified=%d\n", core_ok ? 1 : 0);
    std::fprintf(f, "game_version=%s\n", o.game_version.c_str());
    kv("kRvaFNamePoolCurBlock", o.rva_fname_cur_block.val);
    kv("kRvaFNamePoolBlocks",   o.rva_fname_blocks.val);
    kv("kRvaGUObjectArrayObjs", o.rva_guobject_objs.val);
    kv("kRvaGWorld",            o.rva_gworld.val);
    kv("kFNameHeaderBytes",     o.fname_header_bytes);
    kv("kFNameLenShift",        o.fname_len_shift);
    kv("kFNameStride",          o.fname_stride);
    kv("kFNameXorKey",          o.fname_xor_key);
    kv("kUObjectChunkSize",     o.uobject_chunk_size);
    kv("kUObjectItemStride",    o.uobject_item_stride);
    kv("kUObjectClassPrivate",  o.uobj_class_private.val);
    kv("kUObjectNamePrivate",   o.uobj_name_private.val);
    kv("kUObjectOuterPrivate",  o.uobj_outer_private.val);
    kv("kUStructSuperStruct",   o.ref_super_off);
    kv("kUStructChildProperties", o.ref_child_props_off);
    kv("kFFieldClass",          o.ref_ff_class_off);
    kv("kFFieldNext",           o.ref_ff_next_off);
    kv("kFFieldName",           o.ref_ff_name_off);
    kv("kFPropOffset",          o.ref_fp_offset_off);
    kv("kFBoolByteMask",        o.ref_fp_bool_mask_off);
    kv("kWorldPersistentLevel", o.world_persistent_lvl.val);
    kv("kWorldLevels",          o.world_levels.val);
    kv("kWorldGameState",       o.world_game_state.val);
    kv("kWorldOwningGameInst",  o.world_owning_gi.val);
    kv("kLevelActorsArray",     o.level_actors.val);
    kv("kGameInstLocalPlayers", o.gi_local_players.val);
    kv("kLocalPlayerController",o.lp_player_controller.val);
    kv("kControllerAckPawn",    o.pc_ack_pawn.val);
    kv("kControllerCamManager", o.pc_cam_mgr.val);
    kv("kCamMgrPovPrimary",     o.cam_pov_primary.val);
    kv("kCamMgrPovFallback",    o.cam_pov_fallback.val);
    kv("kActorOwner",           o.actor_owner.val);
    kv("kActorRootComponent",   o.actor_root_comp.val);
    kv("kSceneAttachParent",    o.scene_attach_parent.val);
    kv("kSceneRelLocation",     o.scene_rel_loc.val);
    kv("kSceneRelRotation",     o.scene_rel_rot.val);
    kv("kCharacterMesh",        o.char_mesh.val);
    kv("kGameStatePlayerArray", o.gs_player_array.val);
    kv("kPlayerStateBotFlags",  o.ps_bot_flags.val);
    kv("kPlayerStateBotMask",   o.ps_bot_mask);
    kv("kPlayerStatePawn",      o.ps_pawn_private.val);
    kv("kPlayerStateName",      o.ps_player_name.val);
    kv("kSGPSCharacter",        o.sgps_character.val);
    kv("kSGPSTeamIndex",        o.sgps_team_index.val);
    kv("kSGPSZonePlayerName",   o.sgps_zone_name.val);
    kv("kSGPSDeathType",        o.sgps_death_type.val);
    kv("kSGPSDummyNetItems",    o.sgps_dummy_items.val);
    kv("kSGPSDummyInvMgr",      o.sgps_dummy_inv_mgr.val);
    kv("kSGPSDummyNetCorpses",  o.sgps_dummy_corpses.val);
    kv("kSGPSDummyCorpseMgr",   o.sgps_dummy_corpse_mgr.val);
    kv("kSGAISquadType",        o.sgai_squad_type.val);
    kv("kSGAITeamIndex",        o.sgai_team_index.val);
    kv("kSGAIActive",           o.sgai_active.val);
    kv("kSGAISafeKeeper",       o.sgai_safe_keeper.val);
    kv("kSGAIName",             o.sgai_name.val);
    kv("kCorpseReadyForLoot",   o.corpse_ready_loot.val);
    kv("kSGCharCorpseComp",     o.sgchar_corpse_comp.val);
    kv("kSGCharIsDead",         o.sgchar_is_dead.val);
    kv("kSGCharIsDeadMask",     o.sgchar_is_dead_mask);
    kv("kMeshSkeletalMesh",     o.mesh_skel_asset.val);
    kv("kMeshComponentToWorld", o.mesh_comp_to_world.val);
    kv("kMeshBoneArray",        o.mesh_bone_array.val);
    std::fclose(f);
    return true;
}

// ============================================================================
// /proc/<pid>/maps + ELF64 PT_LOAD .bss Vault Resolver
// ============================================================================
struct MapSegment {
    uint64_t    start    = 0;
    uint64_t    end      = 0;
    uint64_t    file_off = 0;
    std::string perms;
    std::string path;

    bool IsWritable() const { return perms.size() >= 2 && perms[1] == 'w'; }
    bool IsExec()     const { return perms.size() >= 3 && perms[2] == 'x'; }
    uint64_t Size()   const { return (end > start) ? (end - start) : 0; }
};

struct ModuleCluster {
    uint64_t base     = 0;
    uint64_t file_end = 0;
    uint64_t bss_end  = 0;
    bool     has_exec = false;
    std::vector<MapSegment> writable_segs;
};

static bool PathEndsWithModule(const std::string& path, const std::string& mod_name) {
    if (path.size() < mod_name.size()) return false;
    if (path == mod_name) return true;
    const size_t pos = path.size() - mod_name.size();
    return path[pos - 1] == '/' && path.compare(pos, mod_name.size(), mod_name) == 0;
}

static bool ParseMapsLine(const std::string& line, MapSegment& out) {
    std::istringstream iss(line);
    std::string rng, perms, off_s, dev, ino;
    if (!(iss >> rng >> perms >> off_s >> dev >> ino)) return false;
    const size_t dash = rng.find('-');
    if (dash == std::string::npos) return false;
    out.start    = std::strtoull(rng.substr(0, dash).c_str(), nullptr, 16);
    out.end      = std::strtoull(rng.substr(dash + 1).c_str(), nullptr, 16);
    out.perms    = perms;
    out.file_off = std::strtoull(off_s.c_str(), nullptr, 16);
    std::string rest;
    std::getline(iss, rest);
    const size_t first = rest.find_first_not_of(" \t\r\n");
    if (first != std::string::npos) {
        const size_t last = rest.find_last_not_of(" \t\r\n");
        out.path = rest.substr(first, last - first + 1);
    } else {
        out.path.clear();
    }
    return out.end > out.start;
}

static std::vector<MapSegment> ReadProcMaps(int32_t pid) {
    std::vector<MapSegment> segs;
    char path[64];
    std::snprintf(path, sizeof(path), "/proc/%d/maps", pid);
    std::ifstream f(path);
    if (!f.is_open()) return segs;
    std::string line;
    while (std::getline(f, line)) {
        MapSegment seg;
        if (ParseMapsLine(line, seg)) segs.push_back(std::move(seg));
    }
    return segs;
}

static bool ResolveRealModuleCluster(const std::vector<MapSegment>& all_maps,
                                     const std::string& mod_name,
                                     ModuleCluster& out_real) {
    out_real = {};
    std::vector<size_t> idxs;
    for (size_t i = 0; i < all_maps.size(); ++i) {
        if (PathEndsWithModule(all_maps[i].path, mod_name)) idxs.push_back(i);
    }
    if (idxs.empty()) return false;

    std::vector<std::vector<size_t>> clusters;
    for (size_t idx : idxs) {
        const auto& seg = all_maps[idx];
        bool start_new = clusters.empty();
        if (!start_new) {
            const auto& prev = all_maps[clusters.back().back()];
            const uint64_t gap = (seg.start >= prev.end) ? (seg.start - prev.end) : UINT64_MAX;
            if (gap > (64ULL << 20)) start_new = true;
            else if (seg.file_off == 0 && prev.file_off == 0 && !prev.IsExec() && prev.Size() >= (16ULL << 20))
                start_new = true;
        }
        if (start_new) clusters.emplace_back();
        clusters.back().push_back(idx);
    }

    uint64_t best_span = 0;
    for (const auto& cl : clusters) {
        ModuleCluster mc{};
        mc.base     = all_maps[cl.front()].start;
        mc.file_end = all_maps[cl.back()].end;
        mc.bss_end  = mc.file_end;
        for (size_t idx : cl) {
            const auto& seg = all_maps[idx];
            if (seg.IsExec()) mc.has_exec = true;
            if (seg.IsWritable() && !seg.IsExec()) mc.writable_segs.push_back(seg);
        }
        if (!mc.has_exec) continue;
        const uint64_t span = mc.file_end - mc.base;
        if (span > best_span) {
            best_span = span;
            out_real = std::move(mc);
        }
    }
    return out_real.base != 0;
}

static void AttachElfPtLoadBss(const byte_mem::Client& cli,
                               const std::vector<MapSegment>& all_maps,
                               uint32_t page_size,
                               ModuleCluster& mc,
                               DualLog& log) {
    bool attached_any = false;
    Elf64_Ehdr ehdr{};
    const bool ehdr_ok = (cli.Read<Elf64_Ehdr>(mc.base, ehdr) ||
                          cli.ReadTextPatch(mc.base, &ehdr, sizeof(ehdr))) &&
                         std::memcmp(ehdr.e_ident, ELFMAG, SELFMAG) == 0 &&
                         ehdr.e_ident[EI_CLASS] == ELFCLASS64 &&
                         ehdr.e_phnum > 0 && ehdr.e_phnum <= 32 &&
                         ehdr.e_phentsize == sizeof(Elf64_Phdr);

    if (ehdr_ok) {
        std::vector<Elf64_Phdr> phdrs(ehdr.e_phnum);
        const uint32_t pbytes = static_cast<uint32_t>(phdrs.size() * sizeof(Elf64_Phdr));
        if (cli.ReadRaw(mc.base + ehdr.e_phoff, phdrs.data(), pbytes) ||
            cli.ReadTextPatch(mc.base + ehdr.e_phoff, phdrs.data(), pbytes)) {
            const uint64_t pg = (page_size >= 4096U) ? static_cast<uint64_t>(page_size) : 4096ULL;
            const uint64_t mask = pg - 1ULL;
            for (size_t i = 0; i < phdrs.size(); ++i) {
                const auto& ph = phdrs[i];
                if (ph.p_type != PT_LOAD || ph.p_memsz <= ph.p_filesz) continue;
                const uint64_t s = (mc.base + ph.p_vaddr + ph.p_filesz + mask) & ~mask;
                const uint64_t e = (mc.base + ph.p_vaddr + ph.p_memsz  + mask) & ~mask;
                if (e <= s || (e - s) > (128ULL << 20)) continue;

                bool covered = false;
                for (const auto& ex : mc.writable_segs) {
                    if (ex.start <= s && ex.end >= e) { covered = true; break; }
                }
                if (!covered) {
                    mc.writable_segs.push_back(MapSegment{ s, e, 0, "rw-p", "[elf:PT_LOAD.bss]" });
                    if (e > mc.bss_end) mc.bss_end = e;
                    attached_any = true;
                    log.Printf("  [ELF .bss] PT_LOAD[%zu]: 0x%016llx - 0x%016llx (%.2f MB)\n",
                               i, static_cast<unsigned long long>(s), static_cast<unsigned long long>(e),
                               static_cast<double>(e - s) / 1048576.0);
                }
            }
        }
    }

    // Fallback when ELF header page is cold/paged out: scan /proc/<pid>/maps immediately after file_end
    // including write-only `-w-p` [anon:.bss] vaults!
    if (!attached_any) {
        uint64_t cursor = mc.file_end;
        uint64_t added = 0;
        for (const auto& m : all_maps) {
            if (m.start < cursor) continue;
            if ((m.start - cursor) > (64ULL << 10)) break;
            if (!m.IsWritable() || m.IsExec()) break; // accepts BOTH `rw-p` and `-w-p`!
            const bool is_bss = m.path.empty() || m.path == "[anon]" || m.path.find("[anon:.bss") == 0;
            if (!is_bss) break;
            if (added + m.Size() > (128ULL << 20)) break;
            mc.writable_segs.push_back(MapSegment{ m.start, m.end, 0, m.perms, "[maps:anon.bss]" });
            cursor = m.end;
            if (m.end > mc.bss_end) mc.bss_end = m.end;
            added += m.Size();
            log.Printf("  [MAPS .bss FALLBACK] %s 0x%016llx - 0x%016llx (%.2f MB) %s\n",
                       m.perms.c_str(),
                       static_cast<unsigned long long>(m.start),
                       static_cast<unsigned long long>(m.end),
                       static_cast<double>(m.Size()) / 1048576.0,
                       m.path.empty() ? "<anon>" : m.path.c_str());
        }
    }
}

struct MemoryRegionBuf {
    uint64_t start = 0;
    uint64_t size  = 0;
    std::vector<uint8_t> data;
    std::vector<uint8_t> page_valid;
    uint32_t page_size = 4096;
    uint32_t resident  = 0;
};

static bool ReadRegionPageSafe(const byte_mem::Client& cli, uint64_t start, uint64_t size,
                               uint32_t page_size, MemoryRegionBuf& out) {
    out = {};
    out.start = start;
    out.size  = size;
    out.page_size = (page_size >= 4096U) ? page_size : 4096U;
    if (out.size == 0 || out.size > (128ULL << 20)) return false;

    out.data.assign(static_cast<size_t>(out.size), 0U);
    const uint32_t total_pages = static_cast<uint32_t>((out.size + out.page_size - 1U) / out.page_size);
    out.page_valid.assign(total_pages, 0U);

    std::vector<byte_batch_item> batch;
    batch.reserve(BYTE_MAX_BATCH_OPS);
    for (uint32_t p0 = 0; p0 < total_pages; p0 += BYTE_MAX_BATCH_OPS) {
        batch.clear();
        const uint32_t cnt = std::min<uint32_t>(BYTE_MAX_BATCH_OPS, total_pages - p0);
        for (uint32_t i = 0; i < cnt; ++i) {
            const uint64_t off = static_cast<uint64_t>(p0 + i) * out.page_size;
            byte_batch_item it{};
            it.target_addr = out.start + off;
            it.user_buf    = reinterpret_cast<uint64_t>(out.data.data() + off);
            it.size        = static_cast<uint32_t>(std::min<uint64_t>(out.page_size, out.size - off));
            batch.push_back(it);
        }
        if (cli.BatchRead(batch)) {
            for (uint32_t i = 0; i < cnt; ++i) {
                if (batch[i].status == 0) { out.page_valid[p0 + i] = 1U; out.resident++; }
            }
        }
    }
    return out.resident > 0;
}

static inline bool IsValidPtr(uint64_t raw) {
    const uint64_t u = byte_mem::Client::UntagUserPtr(raw);
    return u >= 0x10000000ULL && u < 0x0001000000000000ULL && (u & 0x7ULL) == 0ULL;
}

static inline bool IsHeapPtr(uint64_t raw, uint64_t mod_base, uint64_t mod_end) {
    const uint64_t u = byte_mem::Client::UntagUserPtr(raw);
    return u >= 0x10000000ULL && u < 0x0001000000000000ULL && (u & 0x7ULL) == 0ULL &&
           !(u >= mod_base && u < mod_end);
}

static inline bool IsModPtr(uint64_t raw, uint64_t mod_base, uint64_t mod_end) {
    const uint64_t u = byte_mem::Client::UntagUserPtr(raw);
    return u >= mod_base && u < mod_end && (u & 0x7ULL) == 0ULL;
}

static bool ContainsBytes(const uint8_t* hay, size_t hay_len, const char* needle, size_t* out_pos = nullptr) {
    const size_t nlen = std::strlen(needle);
    if (nlen == 0 || hay_len < nlen) return false;
    for (size_t i = 0; i + nlen <= hay_len; ++i) {
        if (std::memcmp(hay + i, needle, nlen) == 0) {
            if (out_pos) *out_pos = i;
            return true;
        }
    }
    return false;
}

// ============================================================================
// Dynamic Anchor #1: FNamePool Discovery + Resolver
// ============================================================================
class DynamicFNameResolver {
public:
    bool Ready() const { return ready_; }

    bool Discover(const byte_mem::Client& cli, const std::vector<MemoryRegionBuf>& regs,
                  uint64_t ue4_base, uint64_t ue4_end, DiscoveredOffsets& out) {
        int best_score = 0;
        // Pass 0: strict zero-terminated Blocks[cur_blk+1]==0; Pass 1: relaxed if future UE4 stores metadata after Blocks[]
        for (int pass = 0; pass < 2 && best_score == 0; ++pass) {
            for (const auto& reg : regs) {
                if (reg.size < 0x100) continue;
                for (size_t off = 0; off + 0x40 <= reg.size; off += 4) {
                    const uint32_t page = static_cast<uint32_t>(off / reg.page_size);
                    if (!reg.page_valid[page]) { off = (static_cast<size_t>(page + 1) * reg.page_size) - 4; continue; }

                    uint32_t cur_blk = 0, cur_cur = 0;
                    std::memcpy(&cur_blk, reg.data.data() + off, 4);
                    std::memcpy(&cur_cur, reg.data.data() + off + 4, 4);
                    const uint32_t max_blk = (pass == 0) ? 8192U : 16384U;
                    if (cur_blk < 1U || cur_blk > max_blk || cur_cur > 0x100000U) continue;
                    if (cur_blk == 1U && cur_cur == 0U) continue;

                    const size_t base_delta = ((off & 7U) == 0U) ? 8U : 12U;
                    const size_t deltas[2] = { base_delta, base_delta + 8U };
                    for (size_t di = 0; di < (pass == 0 ? 1U : 2U); ++di) {
                        const size_t blk_delta = deltas[di];
                        if (off + blk_delta + 16U > reg.size) continue;
                        uint64_t b0 = 0, b1 = 0, b2 = 0;
                        std::memcpy(&b0, reg.data.data() + off + blk_delta + 0, 8);
                        std::memcpy(&b1, reg.data.data() + off + blk_delta + 8, 8);
                        if (!IsHeapPtr(b0, ue4_base, ue4_end) || !IsHeapPtr(b1, ue4_base, ue4_end) || b0 == b1) continue;
                        if (cur_blk >= 2U) {
                            if (off + blk_delta + 24U > reg.size) continue;
                            std::memcpy(&b2, reg.data.data() + off + blk_delta + 16, 8);
                            if (!IsHeapPtr(b2, ue4_base, ue4_end) || b1 == b2) continue;
                        }

                        if (pass == 0) {
                            const size_t after = off + blk_delta + static_cast<size_t>(cur_blk + 1U) * 8U;
                            if (after + 8U <= reg.size) {
                                uint64_t z = 0; std::memcpy(&z, reg.data.data() + after, 8);
                                if (z != 0ULL) continue;
                            }
                        }

                        uint8_t sample[256] = {};
                        if (!cli.ReadRaw(b0, sample, sizeof(sample))) continue;

                        auto try_calibrate = [&](uint8_t xk, uint32_t hdr_sz, const uint8_t* dec, int base_sc) {
                            size_t pos_none = 0, pos_bp = 0;
                            if (!ContainsBytes(dec, 64, "None", &pos_none) || pos_none != hdr_sz) return;
                            const bool has_bp = ContainsBytes(dec, 256, "ByteProperty", &pos_bp);
                            const bool has_ip = ContainsBytes(dec, 256, "IntProperty");
                            const bool has_fp = ContainsBytes(dec, 256, "FloatProperty");
                            if (!has_bp && !has_ip && !has_fp) return;

                            // Auto-detect len_shift (6, 1, 2, 5) by matching "None" length==4 AND "ByteProperty" length==12!
                            uint16_t h0 = 0; std::memcpy(&h0, sample, 2);
                            uint32_t best_sh = 6U;
                            bool sh_matched = false;
                            for (uint32_t sh : {6U, 1U, 2U, 5U}) {
                                if (((h0 >> sh) & 0x3FFU) == 4U) {
                                    best_sh = sh;
                                    sh_matched = true;
                                    // Cross-check on ByteProperty header if found!
                                    if (has_bp && pos_bp >= hdr_sz) {
                                        uint16_t hb = 0; std::memcpy(&hb, sample + pos_bp - hdr_sz, 2);
                                        if (((hb >> sh) & 0x3FFU) == 12U) break;
                                    } else {
                                        break;
                                    }
                                }
                            }
                            uint32_t best_st = 2U;
                            if (has_bp && pos_bp >= hdr_sz) {
                                const size_t entry1_off = pos_bp - hdr_sz;
                                // Standard UE4: hdr(2) + "None"(4) = 6 -> stride 2; aligned to 8 -> stride 4!
                                if (entry1_off == 8U || (entry1_off % 4U == 0U && hdr_sz == 4U)) best_st = 4U;
                            }
                            const int sc = base_sc + (sh_matched ? 20 : 0) + (has_bp ? 10 : 0) + (has_ip ? 10 : 0) + (has_fp ? 10 : 0);
                            if (sc > best_score) {
                                best_score = sc;
                                blocks_va_ = reg.start + off + blk_delta;
                                cur_block_ = cur_blk;
                                hdr_bytes_ = hdr_sz;
                                len_shift_ = best_sh;
                                stride_    = best_st;
                                xor_key_   = xk;
                                ready_     = true;
                                out.rva_fname_cur_block = { (reg.start + off) - ue4_base, true,
                                    xk == 0U ? "FNamePool Entries.CurrentBlock (PLAINTEXT)" : "FNamePool Entries.CurrentBlock (XOR)" };
                                out.rva_fname_blocks    = { blocks_va_ - ue4_base, true,
                                    xk == 0U ? "FNamePool Entries.Blocks[0] (PLAINTEXT)" : "FNamePool Entries.Blocks[0] (XOR)" };
                                out.fname_header_bytes  = hdr_sz;
                                out.fname_len_shift     = best_sh;
                                out.fname_stride        = best_st;
                                out.fname_xor_key       = xk;
                            }
                        };

                        // 1. Plaintext check (hdr_bytes = 2 or 4)
                        for (uint32_t hsz : {2U, 4U}) {
                            if (sample[hsz] == 'N' && sample[hsz + 1] == 'o' && sample[hsz + 2] == 'n' && sample[hsz + 3] == 'e') {
                                try_calibrate(0U, hsz, sample, 150);
                            }
                        }
                        // 2. Single-byte XOR auto-bruteforce (derived directly from 'N' at sample[hdr_sz]!)
                        if (best_score < 160) {
                            for (uint32_t hsz : {2U, 4U}) {
                                const uint8_t k = static_cast<uint8_t>(sample[hsz] ^ 'N');
                                if (k == 0U) continue;
                                if ((sample[hsz + 1] ^ k) == 'o' && (sample[hsz + 2] ^ k) == 'n' && (sample[hsz + 3] ^ k) == 'e') {
                                    uint8_t dec[256];
                                    for (size_t i = 0; i < sizeof(dec); ++i) dec[i] = static_cast<uint8_t>(sample[i] ^ k);
                                    try_calibrate(k, hsz, dec, 130);
                                }
                            }
                        }
                    }
                }
            }
        }
        return ready_;
    }

    std::string Get(const byte_mem::Client& cli, uint32_t idx) {
        if (!ready_) return "";
        if (idx == 0) return "None";
        auto it = cache_.find(idx);
        if (it != cache_.end()) return it->second;
        const uint32_t blk = idx >> 16;
        const uint32_t off = (idx & 0xFFFFU) * stride_;
        if (blk > cur_block_ + 32U || blk >= 8192U) return "";

        uint64_t bptr = 0;
        auto bit = blocks_.find(blk);
        if (bit != blocks_.end()) {
            bptr = bit->second;
        } else {
            for (int tries = 0; tries < 5; ++tries) {
                uint64_t raw_b = 0;
                if (cli.Read<uint64_t>(blocks_va_ + static_cast<uint64_t>(blk) * 8ULL, raw_b) && IsValidPtr(raw_b)) {
                    bptr = byte_mem::Client::UntagUserPtr(raw_b);
                    break;
                }
                usleep(1000);
            }
            if (!IsValidPtr(bptr)) return "";
            blocks_[blk] = bptr;
        }

        uint8_t buf[136] = {};
        if (!cli.ReadRaw(bptr + off, buf, sizeof(buf))) return "";
        uint16_t hdr = 0; std::memcpy(&hdr, buf, 2);
        const bool wide = (hdr & 1U) != 0U;
        const uint32_t len = static_cast<uint32_t>(hdr >> len_shift_);
        if (len == 0 || len > 128U) return "";

        std::string out;
        out.reserve(len);
        if (!wide) {
            for (uint32_t i = 0; i < len; ++i) {
                const char c = static_cast<char>(buf[hdr_bytes_ + i] ^ xor_key_);
                if (c < 32 || c >= 127) return "";
                out.push_back(c);
            }
        } else {
            for (uint32_t i = 0; i < len && (i * 2 + 1) < 128U; ++i) {
                uint16_t wc = 0; std::memcpy(&wc, buf + hdr_bytes_ + i * 2, 2);
                wc ^= xor_key_;
                if (wc >= 32 && wc < 127) out.push_back(static_cast<char>(wc));
            }
        }
        if (cache_.size() < 131072U) cache_[idx] = out;
        return out;
    }

private:
    bool     ready_     = false;
    uint64_t blocks_va_ = 0;
    uint32_t cur_block_ = 0;
    uint32_t hdr_bytes_ = 2;
    uint32_t len_shift_ = 6;
    uint32_t stride_    = 2;
    uint8_t  xor_key_   = 0;
    std::unordered_map<uint32_t, uint64_t> blocks_;
    std::unordered_map<uint32_t, std::string> cache_;
};

// ============================================================================
// Dynamic Anchor #2: GUObjectArray Discovery
// ============================================================================
struct GObjMeta {
    uint64_t objs_va  = 0;
    uint64_t objs_ptr = 0;
    int32_t  num_el   = 0;
    int32_t  num_ch   = 0;
    uint32_t chunk_sz = 65536;
    uint32_t stride   = 24;
};

static uint64_t g_uobj_cls_off   = 0x10ULL;
static uint64_t g_uobj_name_off  = 0x18ULL;
static uint64_t g_uobj_outer_off = 0x20ULL;

static std::string ObjName(const byte_mem::Client& cli, DynamicFNameResolver& fn, uint64_t obj, uint64_t name_off = 0xFFFFFFFFULL) {
    if (!IsValidPtr(obj)) return "";
    const uint64_t eff = (name_off == 0xFFFFFFFFULL) ? g_uobj_name_off : name_off;
    uint32_t fidx = 0;
    if (!cli.Read<uint32_t>(byte_mem::Client::UntagUserPtr(obj) + eff, fidx)) return "";
    return fn.Get(cli, fidx);
}

static uint64_t ObjClass(const byte_mem::Client& cli, uint64_t obj, uint64_t cls_off = 0xFFFFFFFFULL) {
    if (!IsValidPtr(obj)) return 0;
    const uint64_t eff = (cls_off == 0xFFFFFFFFULL) ? g_uobj_cls_off : cls_off;
    uint64_t cls = 0;
    if (!cli.Read<uint64_t>(byte_mem::Client::UntagUserPtr(obj) + eff, cls)) return 0;
    cls = byte_mem::Client::UntagUserPtr(cls);
    return IsValidPtr(cls) ? cls : 0ULL;
}

static bool DiscoverGUObjectArray(const byte_mem::Client& cli, const std::vector<MemoryRegionBuf>& regs,
                                  uint64_t ue4_base, uint64_t ue4_end,
                                  GObjMeta& meta, DiscoveredOffsets& out) {
    for (const auto& reg : regs) {
        if (reg.size < 0x40) continue;
        for (size_t off = 0; off + 32 <= reg.size; off += 8) {
            const uint32_t page = static_cast<uint32_t>(off / reg.page_size);
            if (!reg.page_valid[page]) { off = (static_cast<size_t>(page + 1) * reg.page_size) - 8; continue; }

            uint64_t objs = 0; std::memcpy(&objs, reg.data.data() + off, 8);
            if (!IsHeapPtr(objs, ue4_base, ue4_end)) continue;

            for (int variant = 0; variant < 2; ++variant) {
                const size_t i32_off = (variant == 0) ? 16U : 8U;
                if (off + i32_off + 16U > reg.size) continue;
                if (variant == 0) {
                    uint64_t pa = 0; std::memcpy(&pa, reg.data.data() + off + 8, 8);
                    if (pa != 0ULL && !IsHeapPtr(pa, ue4_base, ue4_end)) continue;
                }
                int32_t f0 = 0, f1 = 0, f2 = 0, f3 = 0;
                std::memcpy(&f0, reg.data.data() + off + i32_off + 0,  4);
                std::memcpy(&f1, reg.data.data() + off + i32_off + 4,  4);
                std::memcpy(&f2, reg.data.data() + off + i32_off + 8,  4);
                std::memcpy(&f3, reg.data.data() + off + i32_off + 12, 4);
                // Support standard (Max, Num, MaxChunks, NumChunks) AND swapped (Num, Max, NumChunks, MaxChunks)
                int32_t me = f0, ne = f1, mc = f2, nc = f3;
                if (!(me >= 16384 && me <= 10000000 && ne >= 4096 && ne <= me && mc >= 1 && mc <= 2048 && nc >= 1 && nc <= mc)) {
                    me = f1; ne = f0; mc = f3; nc = f2;
                    if (!(me >= 16384 && me <= 10000000 && ne >= 4096 && ne <= me && mc >= 1 && mc <= 2048 && nc >= 1 && nc <= mc)) {
                        continue;
                    }
                }

                uint32_t csz_found = 0;
                for (uint32_t csz : {65536U, 16384U, 32768U, 131072U}) {
                    const int32_t emc = static_cast<int32_t>((static_cast<uint64_t>(me) + csz - 1U) / csz);
                    const int32_t enc = static_cast<int32_t>((static_cast<uint64_t>(ne) + csz - 1U) / csz);
                    if (std::abs(mc - emc) <= 1 && std::abs(nc - enc) <= 1) { csz_found = csz; break; }
                }
                if (!csz_found) continue;

                uint64_t chunks[4] = {};
                const uint32_t check_n = static_cast<uint32_t>(std::min<int32_t>(nc, 4));
                if (!cli.ReadRaw(objs, chunks, check_n * 8U)) continue;
                bool ok = true;
                for (uint32_t k = 0; k < check_n; ++k) if (!IsHeapPtr(chunks[k], ue4_base, ue4_end)) ok = false;
                if (!ok) continue;

                uint8_t c0[256] = {};
                if (!cli.ReadRaw(chunks[0], c0, sizeof(c0))) continue;
                auto score_st = [&](uint32_t st) {
                    int g = 0;
                    for (uint32_t k = 0; k < 8 && (k * st + 8U) <= sizeof(c0); ++k) {
                        uint64_t o = 0; std::memcpy(&o, c0 + k * st, 8);
                        if (IsHeapPtr(o, ue4_base, ue4_end)) g++;
                    }
                    return g;
                };
                uint32_t best_st = 24U;
                int best_sc = score_st(24U);
                for (uint32_t st : {16U, 32U}) {
                    const int sc = score_st(st);
                    if (sc > best_sc) { best_sc = sc; best_st = st; }
                }
                if (best_sc < 3) continue;

                meta.objs_va  = reg.start + off;
                meta.objs_ptr = byte_mem::Client::UntagUserPtr(objs);
                meta.num_el   = ne;
                meta.num_ch   = nc;
                meta.chunk_sz = csz_found;
                meta.stride   = best_st;

                out.rva_guobject_objs   = { meta.objs_va - ue4_base, true, "TUObjectArray::Objects" };
                out.uobject_chunk_size  = meta.chunk_sz;
                out.uobject_item_stride = meta.stride;
                return true;
            }
        }
    }
    return false;
}

static bool CalibrateUObjectHeaderLayout(const byte_mem::Client& cli, DynamicFNameResolver& fn,
                                         const GObjMeta& gobj, DiscoveredOffsets& out, DualLog& log) {
    if (!fn.Ready() || !IsValidPtr(gobj.objs_ptr) || gobj.num_ch <= 0) return false;
    uint64_t ch0 = 0;
    if (!cli.Read<uint64_t>(gobj.objs_ptr, ch0) || !IsValidPtr(ch0)) return false;
    ch0 = byte_mem::Client::UntagUserPtr(ch0);

    std::vector<uint8_t> raw(static_cast<size_t>(64) * gobj.stride, 0U);
    if (!cli.ReadRaw(ch0, raw.data(), static_cast<uint32_t>(raw.size()))) return false;
    std::vector<uint64_t> sample_objs;
    for (int i = 0; i < 64; ++i) {
        uint64_t o = 0; std::memcpy(&o, raw.data() + static_cast<size_t>(i) * gobj.stride, 8);
        o = byte_mem::Client::UntagUserPtr(o);
        if (IsValidPtr(o)) sample_objs.push_back(o);
    }
    if (sample_objs.size() < 8U) return false;

    const std::pair<uint64_t, uint64_t> pairs[] = {
        {0x10ULL, 0x18ULL}, {0x08ULL, 0x10ULL}, {0x10ULL, 0x20ULL}, {0x18ULL, 0x20ULL}, {0x18ULL, 0x28ULL}
    };
    int best_hits = 0;
    uint64_t best_cls = 0x10ULL, best_name = 0x18ULL;
    for (const auto& pr : pairs) {
        int hits = 0;
        for (size_t i = 0; i < std::min<size_t>(sample_objs.size(), 32U); ++i) {
            const uint64_t cp = ObjClass(cli, sample_objs[i], pr.first);
            if (!IsValidPtr(cp)) continue;
            const std::string cnm = ObjName(cli, fn, cp, pr.second);
            if (cnm == "Class" || cnm == "Package" || cnm == "ScriptStruct" || cnm == "Function" || cnm == "Object") {
                hits++;
            }
        }
        if (hits > best_hits) { best_hits = hits; best_cls = pr.first; best_name = pr.second; }
    }
    if (best_hits < 3) return false;

    g_uobj_cls_off  = best_cls;
    g_uobj_name_off = best_name;
    out.uobj_class_private = { best_cls,  true, "UObject::ClassPrivate (Calibrated)" };
    out.uobj_name_private  = { best_name, true, "UObject::NamePrivate (Calibrated)" };

    // Auto-calibrate OuterPrivate (pointer whose target ClassName == "Package" or "Class")
    uint64_t best_outer = 0x20ULL;
    int best_ohits = 0;
    for (uint64_t oo : {0x20ULL, 0x28ULL, 0x18ULL, 0x30ULL}) {
        if (oo == best_cls || oo == best_name) continue;
        int oh = 0;
        for (size_t i = 0; i < std::min<size_t>(sample_objs.size(), 32U); ++i) {
            uint64_t op = 0;
            if (!cli.Read<uint64_t>(sample_objs[i] + oo, op) || !IsValidPtr(op)) continue;
            const uint64_t ocls = ObjClass(cli, op, best_cls);
            if (!IsValidPtr(ocls)) continue;
            const std::string ocn = ObjName(cli, fn, ocls, best_name);
            if (ocn == "Package" || ocn == "Class") oh++;
        }
        if (oh > best_ohits) { best_ohits = oh; best_outer = oo; }
    }
    g_uobj_outer_off = best_outer;
    out.uobj_outer_private = { best_outer, best_ohits >= 2, "UObject::OuterPrivate (Calibrated)" };
    out.uobj_layout_verified = true;
    log.Printf("[OK] UObject Layout: Class=+0x%llX Name=+0x%llX Outer=+0x%llX (hits=%d/%d)\n",
               static_cast<unsigned long long>(best_cls),
               static_cast<unsigned long long>(best_name),
               static_cast<unsigned long long>(best_outer), best_hits, best_ohits);
    return true;
}

// ============================================================================
// Dynamic Anchor #3: GWorld + Live World/Controller/Camera/Pawn Discovery
// ============================================================================
static uint64_t DiscoverGWorldAndLivePointers(const byte_mem::Client& cli,
                                              DynamicFNameResolver& fn,
                                              const std::vector<MemoryRegionBuf>& regs,
                                              uint64_t ue4_base,
                                              uint64_t ue4_file_end,
                                              uint64_t ue4_total_end,
                                              DiscoveredOffsets& out,
                                              uint64_t& out_local_pawn,
                                              uint64_t& out_pc,
                                              uint64_t& out_cam_mgr,
                                              uint64_t& out_enemy_pawn) {
    out_local_pawn = 0; out_pc = 0; out_cam_mgr = 0; out_enemy_pawn = 0;

    std::unordered_map<uint64_t, uint64_t> ptr_to_slot;
    for (const auto& reg : regs) {
        for (size_t off = 0; off + 8 <= reg.size; off += 8) {
            const uint32_t page = static_cast<uint32_t>(off / reg.page_size);
            if (!reg.page_valid[page]) { off = (static_cast<size_t>(page + 1) * reg.page_size) - 8; continue; }
            uint64_t val = 0; std::memcpy(&val, reg.data.data() + off, 8);
            if (!IsHeapPtr(val, ue4_base, ue4_total_end)) continue;
            const uint64_t u = byte_mem::Client::UntagUserPtr(val);
            const uint64_t cur_slot = reg.start + off;
            auto it = ptr_to_slot.find(u);
            if (it == ptr_to_slot.end() || cur_slot < it->second) ptr_to_slot[u] = cur_slot;
        }
    }

    std::vector<uint64_t> uniq;
    uniq.reserve(ptr_to_slot.size());
    for (const auto& kv : ptr_to_slot) uniq.push_back(kv.first);

    struct RawHdr { uint8_t b[0x38]; };
    std::vector<RawHdr> hbuf(BYTE_MAX_BATCH_OPS);
    std::vector<byte_batch_item> batch;

    uint64_t best_world = 0, best_slot = 0, best_level = 0;
    int best_score = 0;

    for (size_t base = 0; base < uniq.size(); base += BYTE_MAX_BATCH_OPS) {
        const size_t n = std::min<size_t>(BYTE_MAX_BATCH_OPS, uniq.size() - base);
        batch.clear();
        for (size_t i = 0; i < n; ++i) {
            hbuf[i] = {};
            byte_batch_item it{};
            it.target_addr = uniq[base + i];
            it.user_buf    = reinterpret_cast<uint64_t>(&hbuf[i]);
            it.size        = sizeof(RawHdr);
            batch.push_back(it);
        }
        if (!cli.BatchRead(batch)) continue;
        for (size_t i = 0; i < n; ++i) {
            if (batch[i].status != 0) continue;
            uint64_t vtbl = 0, cls = 0;
            std::memcpy(&vtbl, hbuf[i].b + 0, 8);
            std::memcpy(&cls,  hbuf[i].b + g_uobj_cls_off, 8);
            if (!IsModPtr(vtbl, ue4_base, ue4_file_end)) continue;
            if (!IsHeapPtr(cls, ue4_base, ue4_total_end)) continue;
            const uint64_t w = uniq[base + i];
            if (ObjName(cli, fn, cls) != "World") continue;

            uint8_t wbuf[0x260] = {};
            if (!cli.ReadRaw(w, wbuf, sizeof(wbuf))) continue;
            int sc = 100;

            uint32_t lvl_off = 0, act_off = 0, gi_off = 0, lp_off = 0, pc_off = 0, gs_off = 0;
            uint64_t pc_found = 0, lvl_found = 0;

            for (uint32_t lo : {0x30U, 0x38U, 0x28U, 0x40U}) {
                uint64_t lvl = 0; std::memcpy(&lvl, wbuf + lo, 8);
                if (!IsHeapPtr(lvl, ue4_base, ue4_total_end)) continue;
                lvl = byte_mem::Client::UntagUserPtr(lvl);
                if (ObjName(cli, fn, ObjClass(cli, lvl)) == "Level") {
                    lvl_off = lo; lvl_found = lvl; sc += 100;
                    uint8_t lbuf[0x160] = {};
                    if (cli.ReadRaw(lvl, lbuf, sizeof(lbuf))) {
                        const uint32_t pref[] = {0x98U, 0xA0U, 0xA8U, 0xB0U, 0x90U, 0x88U, 0xB8U, 0xC0U, 0xC8U, 0xD0U};
                        auto try_ao = [&](uint32_t ao) -> bool {
                            if (ao + 16U > sizeof(lbuf)) return false;
                            uint64_t ad = 0; int32_t ac = 0, am = 0;
                            std::memcpy(&ad, lbuf + ao, 8);
                            std::memcpy(&ac, lbuf + ao + 8, 4);
                            std::memcpy(&am, lbuf + ao + 12, 4);
                            if (!IsHeapPtr(ad, ue4_base, ue4_total_end) || ac < 5 || ac > 30000 || am < ac || am > 65536) return false;
                            // Verify at least 2 entries in the array look like valid UObject* pointers
                            uint64_t sample_a[8] = {};
                            if (!cli.ReadRaw(byte_mem::Client::UntagUserPtr(ad), sample_a, sizeof(sample_a))) return false;
                            int valid_o = 0;
                            for (uint64_t sa : sample_a) if (IsHeapPtr(sa, ue4_base, ue4_total_end)) valid_o++;
                            return valid_o >= 2;
                        };
                        for (uint32_t ao : pref) { if (try_ao(ao)) { act_off = ao; sc += 100; break; } }
                        if (act_off == 0) {
                            for (uint32_t ao = 0x70U; ao <= 0x140U; ao += 8U) {
                                if (try_ao(ao)) { act_off = ao; sc += 100; break; }
                            }
                        }
                    }
                    break;
                }
            }

            for (uint32_t off = 0x100U; off <= 0x220U; off += 8U) {
                uint64_t p = 0; std::memcpy(&p, wbuf + off, 8);
                if (!IsHeapPtr(p, ue4_base, ue4_total_end)) continue;
                p = byte_mem::Client::UntagUserPtr(p);
                const std::string pcls = ObjName(cli, fn, ObjClass(cli, p));
                if (gs_off == 0 && pcls.find("GameState") != std::string::npos) { gs_off = off; sc += 40; }
                if (gi_off == 0 && pcls.find("GameInstance") != std::string::npos) {
                    gi_off = off; sc += 80;
                    uint8_t gbuf[0x70] = {};
                    if (cli.ReadRaw(p, gbuf, sizeof(gbuf))) {
                        for (uint32_t lpo : {0x38U, 0x40U, 0x30U, 0x48U}) {
                            uint64_t arr = 0; int32_t cnt = 0, mx = 0;
                            std::memcpy(&arr, gbuf + lpo, 8);
                            std::memcpy(&cnt, gbuf + lpo + 8, 4);
                            std::memcpy(&mx,  gbuf + lpo + 12, 4);
                            if (cnt == 1 && mx >= 1 && mx <= 16 && IsHeapPtr(arr, ue4_base, ue4_total_end)) {
                                uint64_t lp0 = 0;
                                if (cli.Read<uint64_t>(arr, lp0) && IsHeapPtr(lp0, ue4_base, ue4_total_end)) {
                                    lp0 = byte_mem::Client::UntagUserPtr(lp0);
                                    for (uint32_t pco : {0x30U, 0x38U, 0x28U, 0x40U}) {
                                        uint64_t pc = 0;
                                        if (cli.Read<uint64_t>(lp0 + pco, pc) && IsHeapPtr(pc, ue4_base, ue4_total_end)) {
                                            pc = byte_mem::Client::UntagUserPtr(pc);
                                            if (ObjName(cli, fn, ObjClass(cli, pc)).find("Controller") != std::string::npos) {
                                                lp_off = lpo; pc_off = pco; pc_found = pc; sc += 120; break;
                                            }
                                        }
                                    }
                                }
                            }
                            if (pc_found) break;
                        }
                    }
                }
            }

            if (sc > best_score) {
                best_score = sc; best_world = w; best_slot = ptr_to_slot[w]; best_level = lvl_found;
                out_pc = pc_found;
                out.map_name = ObjName(cli, fn, w);
                out.live_uworld_found = true;
                out.rva_gworld = { best_slot - ue4_base, true, "UWorld*" };
                // Structural World::Levels check (Levels[0] == PersistentLevel)
                if (lvl_found != 0) {
                    for (uint32_t loff = 0x100U; loff <= 0x220U; loff += 8U) {
                        uint64_t ld = 0; int32_t lc = 0, lm = 0;
                        std::memcpy(&ld, wbuf + loff, 8);
                        std::memcpy(&lc, wbuf + loff + 8, 4);
                        std::memcpy(&lm, wbuf + loff + 12, 4);
                        if (IsHeapPtr(ld, ue4_base, ue4_total_end) && lc >= 1 && lc <= 512 && lm >= lc && lm <= 1024) {
                            uint64_t l0 = 0;
                            if (cli.Read<uint64_t>(byte_mem::Client::UntagUserPtr(ld), l0) &&
                                byte_mem::Client::UntagUserPtr(l0) == lvl_found) {
                                out.world_levels = { loff, true, "UWorld::Levels (Structural Verified)" };
                                break;
                            }
                        }
                    }
                }
                if (lvl_off) out.world_persistent_lvl = { lvl_off, true, "UWorld::PersistentLevel" };
                if (gs_off)  out.world_game_state     = { gs_off,  true, "UWorld::GameState" };
                if (gi_off)  out.world_owning_gi      = { gi_off,  true, "UWorld::OwningGameInstance" };
                if (act_off) out.level_actors         = { act_off, true, "ULevel::Actors" };
                if (lp_off)  out.gi_local_players     = { lp_off,  true, "UGameInstance::LocalPlayers" };
                if (pc_off)  out.lp_player_controller = { pc_off,  true, "ULocalPlayer::PlayerController" };
            }
        }
    }

    // Grab LocalPawn + PlayerCameraManager from PlayerController
    if (IsValidPtr(out_pc)) {
        std::vector<uint8_t> pcbuf(0x600, 0U);
        if (cli.ReadRaw(out_pc, pcbuf.data(), static_cast<uint32_t>(pcbuf.size()))) {
            for (uint32_t off = 0x200U; off + 8U <= pcbuf.size(); off += 8U) {
                uint64_t p = 0; std::memcpy(&p, pcbuf.data() + off, 8);
                if (!IsHeapPtr(p, ue4_base, ue4_total_end)) continue;
                p = byte_mem::Client::UntagUserPtr(p);
                const std::string cnm = ObjName(cli, fn, ObjClass(cli, p));
                if (out_cam_mgr == 0 && cnm.find("CameraManager") != std::string::npos) {
                    out_cam_mgr = p;
                    out.pc_cam_mgr = { off, true, "APlayerController::PlayerCameraManager" };
                } else if (out_local_pawn == 0 && (cnm.find("Character") != std::string::npos || cnm.find("Pawn") != std::string::npos)) {
                    out_local_pawn = p;
                    out.pc_ack_pawn = { off, true, "APlayerController::AcknowledgedPawn" };
                }
            }
        }
    }

    // Also grab one live 3P enemy/AI pawn from Actors (for 3P BoneArray calibration)
    if (IsValidPtr(best_level) && out.level_actors.val != 0) {
        struct { uint64_t data; int32_t cnt; int32_t max; } ta{};
        if (cli.Read(best_level + out.level_actors.val, ta) && IsValidPtr(ta.data) && ta.cnt > 0 && ta.cnt <= 8192) {
            const int32_t rn = std::min<int32_t>(ta.cnt, 1024);
            std::vector<uint64_t> aptrs(static_cast<size_t>(rn), 0ULL);
            if (cli.ReadRaw(byte_mem::Client::UntagUserPtr(ta.data), aptrs.data(), static_cast<uint32_t>(aptrs.size() * 8U))) {
                for (uint64_t ap : aptrs) {
                    ap = byte_mem::Client::UntagUserPtr(ap);
                    if (!IsValidPtr(ap) || ap == out_local_pawn) continue;
                    const std::string cnm = ObjName(cli, fn, ObjClass(cli, ap));
                    if ((cnm.find("AICharacter") != std::string::npos || cnm.find("SGCharacter") != std::string::npos) &&
                        cnm.find("Preview") == std::string::npos &&
                        cnm.find("Proxy") == std::string::npos &&
                        cnm.find("Capture") == std::string::npos) {
                        out_enemy_pawn = ap;
                        break;
                    }
                }
            }
        }
    }

    return best_world;
}

// ============================================================================
// Stride-Aligned, Inheritance-Walking UE4 FField Reflection Engine (Zero 4096%24 Bug!)
// ============================================================================
static std::unordered_map<std::string, ReflectedProp> CollectClassPropsWithSuper(
    const byte_mem::Client& cli,
    DynamicFNameResolver& fn,
    uint64_t cls_ptr,
    const DiscoveredOffsets& o,
    bool walk_super = true) {

    std::unordered_map<std::string, ReflectedProp> out_props;
    uint64_t cur_cls = byte_mem::Client::UntagUserPtr(cls_ptr);
    std::set<uint64_t> seen_cls;
    int depth = 0;

    while (IsValidPtr(cur_cls) && depth < 16 && seen_cls.insert(cur_cls).second) {
        uint64_t head = 0;
        if (cli.Read<uint64_t>(cur_cls + o.ref_child_props_off, head) && IsValidPtr(head)) {
            uint64_t cur = byte_mem::Client::UntagUserPtr(head);
            std::set<uint64_t> seen_f;
            int steps = 0;
            while (IsValidPtr(cur) && steps < 1024 && seen_f.insert(cur).second) {
                uint8_t buf[0x88] = {};
                if (!cli.ReadRaw(cur, buf, sizeof(buf))) break;
                uint32_t fi = 0, poff = 0;
                uint64_t fcls = 0, nxt = 0;
                std::memcpy(&fcls, buf + o.ref_ff_class_off,  8);
                std::memcpy(&fi,   buf + o.ref_ff_name_off,   4);
                std::memcpy(&poff, buf + o.ref_fp_offset_off, 4);
                std::memcpy(&nxt,  buf + o.ref_ff_next_off,   8);
                std::string nm = fn.Get(cli, fi);
                if (!nm.empty() && nm != "None" && poff < 0x10000U && out_props.find(nm) == out_props.end()) {
                    ReflectedProp rp{};
                    rp.offset = poff;
                    rp.byte_mask = (buf[o.ref_fp_bool_mask_off] != 0U) ? buf[o.ref_fp_bool_mask_off] : 0xFFU;
                    fcls = byte_mem::Client::UntagUserPtr(fcls);
                    if (IsValidPtr(fcls)) {
                        uint32_t tf = 0;
                        if (cli.Read<uint32_t>(fcls, tf)) rp.type = fn.Get(cli, tf);
                    }
                    out_props[nm] = std::move(rp);
                }
                cur = byte_mem::Client::UntagUserPtr(nxt);
                steps++;
            }
        }
        if (!walk_super) break;
        uint64_t sup = 0;
        if (!cli.Read<uint64_t>(cur_cls + o.ref_super_off, sup)) break;
        cur_cls = byte_mem::Client::UntagUserPtr(sup);
        depth++;
    }
    return out_props;
}

static bool ReadChunkStrideAligned(const byte_mem::Client& cli, uint64_t chunk_ptr,
                                   int32_t in_chunk, uint32_t stride, uint32_t page_size,
                                   std::vector<uint64_t>& out_objs) {
    out_objs.clear();
    if (!IsValidPtr(chunk_ptr) || in_chunk <= 0 || stride < 16U || stride > 64U) return false;
    const uint64_t total_bytes = static_cast<uint64_t>(in_chunk) * stride;
    MemoryRegionBuf buf;
    if (!ReadRegionPageSafe(cli, byte_mem::Client::UntagUserPtr(chunk_ptr), total_bytes, page_size, buf)) {
        return false;
    }
    out_objs.reserve(static_cast<size_t>(in_chunk));
    for (int32_t i = 0; i < in_chunk; ++i) {
        const uint64_t byte_off = static_cast<uint64_t>(i) * stride;
        const uint32_t pg = static_cast<uint32_t>(byte_off / buf.page_size);
        if (pg >= buf.page_valid.size() || !buf.page_valid[pg]) continue;
        uint64_t obj = 0;
        std::memcpy(&obj, buf.data.data() + byte_off, 8);
        obj = byte_mem::Client::UntagUserPtr(obj);
        if (IsValidPtr(obj)) out_objs.push_back(obj);
    }
    return !out_objs.empty();
}

static void ResolveAllReflectionOffsets(const byte_mem::Client& cli,
                                        DynamicFNameResolver& fn,
                                        const GObjMeta& gobj,
                                        uint32_t page_size,
                                        uint64_t cam_mgr,
                                        DiscoveredOffsets& out,
                                        DualLog& log) {
    if (!IsValidPtr(gobj.objs_ptr) || gobj.num_ch <= 0 || gobj.num_ch > 64) return;

    static const std::set<std::string> kWantClasses = {
        "Actor", "Pawn", "Character", "SGCharacter", "SGAICharacter", "BP_UamAICharacter_C",
        "SceneComponent", "PlayerController", "PlayerCameraManager", "CameraCacheEntry",
        "GameStateBase", "PlayerState", "SGPlayerState", "SGCharacterBeUsedCorpseComponent",
        "World", "Level", "GameInstance", "LocalPlayer", "SkinnedMeshComponent"
    };
    std::unordered_map<std::string, uint64_t> cls_map;

    std::vector<uint64_t> chunks(static_cast<size_t>(gobj.num_ch), 0ULL);
    cli.ReadRaw(gobj.objs_ptr, chunks.data(), static_cast<uint32_t>(chunks.size() * 8U));

    uint64_t class_uclass = 0, struct_uclass = 0;
    struct RawMini { uint8_t b[0x38]; };
    std::vector<uint64_t> objs;
    std::vector<RawMini> hdrs(BYTE_MAX_BATCH_OPS);
    std::vector<byte_batch_item> batch;

    for (int32_t ci = 0; ci < gobj.num_ch && cls_map.size() < kWantClasses.size(); ++ci) {
        const int32_t in_ch = std::min<int32_t>(
            static_cast<int32_t>(gobj.chunk_sz),
            gobj.num_el - ci * static_cast<int32_t>(gobj.chunk_sz));
        if (!ReadChunkStrideAligned(cli, chunks[static_cast<size_t>(ci)], in_ch, gobj.stride, page_size, objs)) {
            continue;
        }

        for (size_t bi = 0; bi < objs.size() && cls_map.size() < kWantClasses.size(); bi += BYTE_MAX_BATCH_OPS) {
            const size_t n = std::min<size_t>(BYTE_MAX_BATCH_OPS, objs.size() - bi);
            batch.clear();
            for (size_t k = 0; k < n; ++k) {
                hdrs[k] = {};
                byte_batch_item it{};
                it.target_addr = objs[bi + k];
                it.user_buf    = reinterpret_cast<uint64_t>(&hdrs[k]);
                it.size        = sizeof(RawMini);
                batch.push_back(it);
            }
            if (!cli.BatchRead(batch)) continue;
            for (size_t k = 0; k < n; ++k) {
                if (batch[k].status != 0) continue;
                uint64_t raw_cls = 0; uint32_t nidx = 0;
                std::memcpy(&raw_cls, hdrs[k].b + g_uobj_cls_off,  8);
                std::memcpy(&nidx,    hdrs[k].b + g_uobj_name_off, 4);
                const uint64_t cls = byte_mem::Client::UntagUserPtr(raw_cls);
                if (!IsValidPtr(cls)) continue;
                bool ok_meta = (cls == class_uclass || cls == struct_uclass);
                if (!ok_meta) {
                    const std::string cnm = ObjName(cli, fn, cls);
                    if (cnm == "Class")        { class_uclass  = cls; ok_meta = true; }
                    else if (cnm == "ScriptStruct") { struct_uclass = cls; ok_meta = true; }
                    else if (cnm == "BlueprintGeneratedClass") { ok_meta = true; }
                }
                if (!ok_meta) continue;
                const std::string nm = fn.Get(cli, nidx);
                if (kWantClasses.count(nm) && cls_map.find(nm) == cls_map.end()) {
                    cls_map[nm] = objs[bi + k];
                }
            }
        }
    }

    log.Printf("  [GUObjectArray Stride-Aligned Scan] Found %zu / %zu core UClasses\n",
               cls_map.size(), kWantClasses.size());
    if (cls_map.find("Actor") == cls_map.end()) {
        log.Printf("  [WARN] UClass(Actor) missing — cannot calibrate reflection.\n");
        return;
    }

    // Calibrate SuperStruct + full FField / FBoolProperty layout dynamically using Actor::RootComponent & Actor::bHidden!
    const uint64_t cls_actor = cls_map["Actor"];
    for (uint32_t soff : {0x40U, 0x30U, 0x38U, 0x48U, 0x50U, 0x28U}) {
        uint64_t sup = 0;
        if (cli.Read<uint64_t>(cls_actor + soff, sup) && ObjName(cli, fn, sup) == "Object") {
            out.ref_super_off = soff; break;
        }
    }

    bool calibrated = false;
    for (uint32_t cpo : {0x50U, 0x70U, 0x48U, 0x58U, 0x60U, 0x68U, 0x78U}) {
        uint64_t head = 0;
        if (!cli.Read<uint64_t>(cls_actor + cpo, head) || !IsValidPtr(head)) continue;
        head = byte_mem::Client::UntagUserPtr(head);
        for (uint32_t no : {0x20U, 0x18U, 0x28U, 0x10U}) {
            for (uint32_t mo : {0x28U, 0x20U, 0x30U, 0x18U}) {
                if (no == mo) continue;
                uint64_t cur = head;
                std::set<uint64_t> seen;
                int steps = 0;
                while (IsValidPtr(cur) && steps < 1024 && seen.insert(cur).second) {
                    uint32_t fi = 0;
                    if (!cli.Read<uint32_t>(cur + mo, fi)) break;
                    if (fn.Get(cli, fi) == "RootComponent") {
                        uint8_t pbuf[0x88] = {};
                        if (cli.ReadRaw(cur, pbuf, sizeof(pbuf))) {
                            // Match expected RootComponent (~0x100..0x280) or verified value if already found
                            for (uint32_t oo : {0x4CU, 0x44U, 0x48U, 0x50U, 0x54U, 0x58U, 0x40U}) {
                                uint32_t v = 0; std::memcpy(&v, pbuf + oo, 4);
                                if ((out.actor_root_comp.verified && v == static_cast<uint32_t>(out.actor_root_comp.val)) ||
                                    (!out.actor_root_comp.verified && v >= 0x100U && v <= 0x280U && (v & 7U) == 0U)) {
                                    out.ref_child_props_off = cpo;
                                    out.ref_ff_next_off     = no;
                                    out.ref_ff_name_off     = mo;
                                    out.ref_fp_offset_off   = oo;
                                    out.actor_root_comp     = { v, true, "AActor::RootComponent (Reflected)" };
                                    // Calibrate FField::ClassPrivate on RootComponent (must resolve "ObjectProperty")!
                                    for (uint32_t co : {0x08U, 0x10U, 0x00U, 0x18U}) {
                                        if (co == no || co == mo) continue;
                                        uint64_t fc = 0; std::memcpy(&fc, pbuf + co, 8);
                                        fc = byte_mem::Client::UntagUserPtr(fc);
                                        uint32_t tf = 0;
                                        if (IsValidPtr(fc) && cli.Read<uint32_t>(fc, tf) && fn.Get(cli, tf) == "ObjectProperty") {
                                            out.ref_ff_class_off = co;
                                            break;
                                        }
                                    }
                                    calibrated = true;
                                    break;
                                }
                            }
                        }
                        break;
                    }
                    uint64_t nxt = 0;
                    if (!cli.Read<uint64_t>(cur + no, nxt)) break;
                    cur = byte_mem::Client::UntagUserPtr(nxt);
                    steps++;
                }
                if (calibrated) break;
            }
            if (calibrated) break;
        }
        if (calibrated) break;
    }

    if (!calibrated) {
        log.Printf("  [WARN] FField calibration failed.\n");
        return;
    }
    // Auto-calibrate FBoolProperty::ByteMask offset on Actor::bHidden (FieldSize==1 right before ByteOffset + single-bit power-of-2 ByteMask)!
    {
        uint64_t head = 0;
        if (cli.Read<uint64_t>(cls_actor + out.ref_child_props_off, head) && IsValidPtr(head)) {
            uint64_t cur = byte_mem::Client::UntagUserPtr(head);
            std::set<uint64_t> seen;
            for (int st = 0; st < 1024 && IsValidPtr(cur) && seen.insert(cur).second; ++st) {
                uint8_t bbuf[0x88] = {};
                if (!cli.ReadRaw(cur, bbuf, sizeof(bbuf))) break;
                uint32_t fi = 0; std::memcpy(&fi, bbuf + out.ref_ff_name_off, 4);
                if (fn.Get(cli, fi) == "bHidden") {
                    for (uint32_t bo : {0x7AU, 0x79U, 0x7BU, 0x78U, 0x72U, 0x73U, 0x74U, 0x7EU, 0x82U}) {
                        if (bo < 2U || bo + 1U >= sizeof(bbuf)) continue;
                        const uint8_t fsz = bbuf[bo - 2U];
                        const uint8_t msk = bbuf[bo];
                        if (fsz == 1U && msk != 0U && (msk & (msk - 1U)) == 0U) {
                            out.ref_fp_bool_mask_off = bo;
                            break;
                        }
                    }
                    break;
                }
                uint64_t nxt = 0; std::memcpy(&nxt, bbuf + out.ref_ff_next_off, 8);
                cur = byte_mem::Client::UntagUserPtr(nxt);
            }
        }
    }
    out.reflection_calibrated = true;
    log.Printf("  [REFLECTION CALIBRATED] Super=+0x%X ChildProps=+0x%X FCls=+0x%X Next=+0x%X Name=+0x%X Off=+0x%X BoolMask=+0x%X\n",
               out.ref_super_off, out.ref_child_props_off, out.ref_ff_class_off,
               out.ref_ff_next_off, out.ref_ff_name_off, out.ref_fp_offset_off, out.ref_fp_bool_mask_off);

    auto get_p = [&](const std::string& name, bool walk_sup = true) {
        auto it = cls_map.find(name);
        if (it == cls_map.end()) return std::unordered_map<std::string, ReflectedProp>{};
        return CollectClassPropsWithSuper(cli, fn, it->second, out, walk_sup);
    };

    auto apply = [&](const std::unordered_map<std::string, ReflectedProp>& pm, const char* prop, FieldVal& dst, uint8_t* out_mask = nullptr) {
        auto it = pm.find(prop);
        if (it != pm.end()) {
            dst.val = it->second.offset;
            dst.verified = true;
            if (out_mask) *out_mask = it->second.byte_mask;
        }
    };
    auto apply_any = [&](const std::unordered_map<std::string, ReflectedProp>& pm,
                         std::initializer_list<const char*> aliases, FieldVal& dst, uint8_t* out_mask = nullptr) {
        for (const char* prop : aliases) {
            auto it = pm.find(prop);
            if (it != pm.end()) {
                dst.val = it->second.offset;
                dst.verified = true;
                if (out_mask) *out_mask = it->second.byte_mask;
                return;
            }
        }
    };

    // 1. Core UE4 classes (100% authoritative — overrides any proximity scan!)
    const auto p_world  = get_p("World");
    const auto p_gi     = get_p("GameInstance");
    const auto p_lp     = get_p("LocalPlayer");
    const auto p_pc     = get_p("PlayerController");
    const auto p_cam    = get_p("PlayerCameraManager");
    const auto p_cce    = get_p("CameraCacheEntry");
    const auto p_actor  = get_p("Actor");
    const auto p_scene  = get_p("SceneComponent");
    const auto p_char   = get_p("Character");
    const auto p_sgchar = get_p("SGCharacter");
    const auto p_gs     = get_p("GameStateBase");
    const auto p_ps     = get_p("PlayerState");
    const auto p_sgps   = get_p("SGPlayerState");
    const auto p_sgai   = get_p("SGAICharacter");
    const auto p_corpse = get_p("SGCharacterBeUsedCorpseComponent");

    apply(p_world, "PersistentLevel",     out.world_persistent_lvl);
    apply(p_world, "Levels",              out.world_levels);
    const auto p_skm = get_p("SkinnedMeshComponent");
    apply(p_skm,   "SkeletalMesh",        out.mesh_skel_asset);
    apply(p_world, "GameState",           out.world_game_state);
    apply(p_world, "OwningGameInstance",  out.world_owning_gi);
    apply(p_gi,    "LocalPlayers",        out.gi_local_players);
    apply(p_lp,    "PlayerController",    out.lp_player_controller);
    apply(p_pc,    "AcknowledgedPawn",    out.pc_ack_pawn);
    apply(p_pc,    "PlayerCameraManager", out.pc_cam_mgr);

    // Exact CameraCachePrivate.POV = CameraCachePrivate + CameraCacheEntry::POV (typically +0x10)
    uint32_t pov_in_cce = 0x10U;
    if (auto it = p_cce.find("POV"); it != p_cce.end()) pov_in_cce = it->second.offset;
    if (auto it = p_cam.find("CameraCachePrivate"); it != p_cam.end()) {
        out.cam_pov_primary = { static_cast<uint64_t>(it->second.offset) + pov_in_cce, true,
                                "PlayerCameraManager::CameraCachePrivate.POV (Reflected)" };
    } else if (auto it2 = p_cam.find("CameraCache"); it2 != p_cam.end()) {
        out.cam_pov_primary = { static_cast<uint64_t>(it2->second.offset) + pov_in_cce, true,
                                "PlayerCameraManager::CameraCache.POV (Reflected)" };
    }
    // Live-verify CameraCachePrivate.POV + detect secondary POV if cam_mgr is live
    if (IsValidPtr(cam_mgr)) {
        float test[7] = {};
        if (cli.ReadRaw(cam_mgr + out.cam_pov_primary.val, test, sizeof(test)) &&
            std::isfinite(test[6]) && test[6] >= 30.0f && test[6] <= 135.0f) {
            out.pov_fov = { 0x18ULL, true, "FMinimalViewInfo::FOV (Verified Live)" };
        }
        // Check ViewTarget.POV fallback
        if (auto it = p_cam.find("ViewTarget"); it != p_cam.end()) {
            // FTViewTarget = { Target (8), [pad 8], POV (FMinimalViewInfo at +0x10) }
            const uint64_t vt_pov = static_cast<uint64_t>(it->second.offset) + 0x10ULL;
            float vt[7] = {};
            if (cli.ReadRaw(cam_mgr + vt_pov, vt, sizeof(vt)) &&
                std::isfinite(vt[6]) && vt[6] >= 25.0f && vt[6] <= 135.0f) {
                out.cam_pov_fallback = { vt_pov, true, "PlayerCameraManager::ViewTarget.POV (Reflected)" };
            }
        }
        // Value-signature POV fallback if CameraCachePrivate wasn't reflected or failed live validation!
        if (!out.pov_fov.verified) {
            std::vector<uint8_t> cbuf(0x2800, 0U);
            for (size_t co = 0; co < cbuf.size(); co += 0x400) {
                cli.ReadRaw(cam_mgr + co, cbuf.data() + co, 0x400);
            }
            for (size_t co = 0x300; co + 28U <= cbuf.size(); co += 4U) {
                float v[7] = {}; std::memcpy(v, cbuf.data() + co, sizeof(v));
                bool fin = true;
                for (float x : v) if (!std::isfinite(x)) { fin = false; break; }
                if (!fin) continue;
                const float lmag = std::fabs(v[0]) + std::fabs(v[1]) + std::fabs(v[2]);
                if (lmag < 50.0f || lmag > 2000000.0f) continue;
                if (std::fabs(v[3]) > 360.5f || std::fabs(v[4]) > 360.5f || std::fabs(v[5]) > 360.5f) continue;
                if (v[6] < 35.0f || v[6] > 125.0f) continue;
                out.cam_pov_primary = { co, true, "PlayerCameraManager::POV (Value-Signature Fallback)" };
                out.pov_fov         = { 0x18ULL, true, "FMinimalViewInfo::FOV (Value-Signature Verified)" };
                break;
            }
        }
    }

    apply(p_actor, "Owner",            out.actor_owner);
    apply(p_actor, "RootComponent",    out.actor_root_comp);
    apply(p_scene, "AttachParent",     out.scene_attach_parent);
    apply(p_scene, "RelativeLocation", out.scene_rel_loc);
    apply(p_scene, "RelativeRotation", out.scene_rel_rot);
    apply(p_char,  "Mesh",             out.char_mesh);

    apply(p_gs,   "PlayerArray",             out.gs_player_array);
    apply_any(p_ps,   {"bIsABot", "bIsBot"},                                         out.ps_bot_flags, &out.ps_bot_mask);
    apply_any(p_ps,   {"PawnPrivate", "Pawn"},                                       out.ps_pawn_private);
    apply_any(p_ps,   {"PlayerNamePrivate", "PlayerName"},                           out.ps_player_name);
    apply_any(p_sgps, {"SGCharacter", "OwnerCharacter", "Character"},                out.sgps_character);
    apply_any(p_sgps, {"TeamIndex", "TeamId", "TeamID"},                             out.sgps_team_index);
    apply_any(p_sgps, {"ZonePlayerName", "PlayerNickName", "NickName", "PlayerNamePrivate"}, out.sgps_zone_name);
    apply_any(p_sgps, {"DeathType", "DeathState", "CurrentDeathState"},              out.sgps_death_type);
    apply_any(p_sgps, {"SyncDummyNetItems", "DummyNetItems"},                        out.sgps_dummy_items);
    apply_any(p_sgps, {"ClientDummyInventoryMgr", "DummyInventoryMgr", "DummyInvMgr"}, out.sgps_dummy_inv_mgr);
    apply_any(p_sgps, {"SyncDummyNetCorpses", "DummyNetCorpses"},                    out.sgps_dummy_corpses);
    apply_any(p_sgps, {"ClientDummyCorpseMgr", "DummyCorpseMgr"},                    out.sgps_dummy_corpse_mgr);
    apply_any(p_sgai, {"AISquadType", "SquadType"},                                  out.sgai_squad_type);
    apply_any(p_sgai, {"AITeamIndex", "TeamIndex", "TeamId"},                        out.sgai_team_index);
    apply_any(p_sgai, {"bActive", "bIsActive"},                                      out.sgai_active);
    apply_any(p_sgai, {"IsSafeKeeper", "bIsSafeKeeper"},                             out.sgai_safe_keeper);
    apply_any(p_sgai, {"AIName", "BotName", "DisplayName"},                          out.sgai_name);
    apply_any(p_corpse, {"bIsReadyForLoot", "bReadyForLoot", "ReadyForLoot"},        out.corpse_ready_loot);

    // Auto-discover BP_UamAICharacter_C & SGCharacter corpse component / dead bool via reflection!
    const auto p_bpai = get_p("BP_UamAICharacter_C");
    for (const auto& kv : p_bpai) {
        if (!out.sgchar_corpse_comp.verified && kv.second.type == "ObjectProperty" &&
            (kv.first.find("BeUsedCorpse") != std::string::npos || kv.first.find("CorpseComp") != std::string::npos)) {
            out.sgchar_corpse_comp = { kv.second.offset, true, "BP_UamAICharacter_C::" + kv.first };
        }
    }
    for (const auto& kv : p_sgchar) {
        const std::string& nm = kv.first;
        const auto& rp = kv.second;
        if (!out.sgchar_corpse_comp.verified && rp.type == "ObjectProperty" &&
            (nm.find("BeUsedCorpse") != std::string::npos || nm.find("CorpseComp") != std::string::npos)) {
            out.sgchar_corpse_comp = { rp.offset, true, "SGCharacter::" + nm };
        }
        if (!out.sgchar_is_dead.verified && rp.type == "BoolProperty" &&
            (nm == "bIsDead" || nm == "bDead" || nm == "bIsDeath" || nm == "bIsDying" || nm == "IsDead")) {
            out.sgchar_is_dead = { rp.offset, true, "SGCharacter::" + nm };
            out.sgchar_is_dead_mask = rp.byte_mask;
        }
    }
}

static void DiscoverLiveSkeleton(const byte_mem::Client& cli, uint64_t pawn, const DiscoveredOffsets& o,
                                 FieldVal& out_c2w, FieldVal& out_bones) {
    if (!IsValidPtr(pawn)) return;
    uint64_t mesh = 0, root = 0;
    if (!cli.Read<uint64_t>(pawn + o.char_mesh.val, mesh) || !IsValidPtr(mesh)) return;
    mesh = byte_mem::Client::UntagUserPtr(mesh);

    float ref[3] = {};
    bool has_ref = false;
    if (cli.Read<uint64_t>(pawn + o.actor_root_comp.val, root) && IsValidPtr(root)) {
        if (cli.ReadRaw(byte_mem::Client::UntagUserPtr(root) + o.scene_rel_loc.val, ref, 12)) {
            has_ref = std::isfinite(ref[0]) && (std::fabs(ref[0]) + std::fabs(ref[1]) > 1.0f);
        }
    }

    std::vector<uint8_t> mbuf(0x1400, 0U);
    for (size_t off = 0; off < mbuf.size(); off += 0x400) {
        const uint32_t sz = static_cast<uint32_t>(std::min<size_t>(0x400, mbuf.size() - off));
        cli.ReadRaw(mesh + off, mbuf.data() + off, sz);
    }

    // Support BOTH Non-Vectorized FTransform (Scale @ +0x1C,+0x20,+0x24; verified in ab_live_debug_3.txt!)
    // and SIMD FTransform (Scale @ +0x20,+0x24,+0x28).
    auto scale_ok = [](const float* f) -> bool {
        const bool nonvec = std::isfinite(f[7]) && std::isfinite(f[8]) && std::isfinite(f[9]) &&
                            std::fabs(f[7] - 1.0f) < 0.4f && std::fabs(f[8] - 1.0f) < 0.4f && std::fabs(f[9] - 1.0f) < 0.4f;
        const bool simd   = std::isfinite(f[8]) && std::isfinite(f[9]) && std::isfinite(f[10]) &&
                            std::fabs(f[8] - 1.0f) < 0.4f && std::fabs(f[9] - 1.0f) < 0.4f && std::fabs(f[10] - 1.0f) < 0.4f;
        return nonvec || simd;
    };

    if (!out_c2w.verified) {
        for (size_t off = 0x080; off + 0x30 <= 0x3E0; off += 0x04) {
            float f[12] = {}; std::memcpy(f, mbuf.data() + off, sizeof(f));
            const float qn = f[0]*f[0] + f[1]*f[1] + f[2]*f[2] + f[3]*f[3];
            if (!std::isfinite(qn) || std::fabs(qn - 1.0f) > 0.08f) continue;
            if (!std::isfinite(f[4]) || !std::isfinite(f[5]) || !std::isfinite(f[6])) continue;
            if (!scale_ok(f)) continue;
            if (has_ref && (std::hypot(f[4] - ref[0], f[5] - ref[1]) > 260.0f || std::fabs(f[6] - ref[2]) > 260.0f)) continue;
            out_c2w = { off, true, "USceneComponent::ComponentToWorld (FTransform)" };
            break;
        }
    }

    if (!out_bones.verified) {
        for (size_t off = 0x580; off + 16 <= mbuf.size(); off += 8) {
            uint64_t data = 0; int32_t cnt = 0, mx = 0;
            std::memcpy(&data, mbuf.data() + off, 8);
            std::memcpy(&cnt,  mbuf.data() + off + 8, 4);
            std::memcpy(&mx,   mbuf.data() + off + 12, 4);
            if (!IsValidPtr(data) || cnt < 20 || cnt > 512 || mx < cnt || mx > 1024) continue;
            float b[6 * 12] = {};
            if (!cli.ReadRaw(byte_mem::Client::UntagUserPtr(data), b, sizeof(b))) continue;
            int good = 0;
            for (int k = 0; k < 6; ++k) {
                const float* q = b + k * 12;
                const float qn = q[0]*q[0] + q[1]*q[1] + q[2]*q[2] + q[3]*q[3];
                if (std::isfinite(qn) && std::fabs(qn - 1.0f) < 0.12f && scale_ok(q)) good++;
            }
            if (good >= 3) {
                out_bones = { off, true, "USkinnedMeshComponent::BoneArray (TArray<FTransform>)" };
                break;
            }
        }
    }
}


// Fallback #2 when ACE wipes the .bss GWorld slot: find active live UWorld* directly in GUObjectArray!
static uint64_t DiscoverLiveWorldFromGUObjectArray(const byte_mem::Client& cli,
                                                   DynamicFNameResolver& fn,
                                                   const GObjMeta& gobj,
                                                   uint32_t page_size,
                                                   uint64_t ue4_base,
                                                   uint64_t ue4_total_end,
                                                   DiscoveredOffsets& out,
                                                   uint64_t& out_local_pawn,
                                                   uint64_t& out_pc,
                                                   uint64_t& out_cam_mgr,
                                                   uint64_t& out_enemy_pawn,
                                                   DualLog& log) {
    if (!fn.Ready() || !IsValidPtr(gobj.objs_ptr) || gobj.num_ch <= 0 || gobj.num_ch > 64) return 0ULL;
    std::vector<uint64_t> chunks(static_cast<size_t>(gobj.num_ch), 0ULL);
    if (!cli.ReadRaw(gobj.objs_ptr, chunks.data(), static_cast<uint32_t>(chunks.size() * 8U))) return 0ULL;

    struct RawMini { uint8_t b[0x38]; };
    std::vector<uint64_t> objs;
    std::vector<RawMini> hdrs(BYTE_MAX_BATCH_OPS);
    std::vector<byte_batch_item> batch;

    uint64_t world_uclass = 0ULL;
    uint64_t best_world = 0ULL, best_level = 0ULL;
    int best_score = 0;

    for (int32_t ci = 0; ci < gobj.num_ch; ++ci) {
        const int32_t in_ch = std::min<int32_t>(
            static_cast<int32_t>(gobj.chunk_sz),
            gobj.num_el - ci * static_cast<int32_t>(gobj.chunk_sz));
        if (!ReadChunkStrideAligned(cli, chunks[static_cast<size_t>(ci)], in_ch, gobj.stride, page_size, objs)) continue;
        for (size_t bi = 0; bi < objs.size(); bi += BYTE_MAX_BATCH_OPS) {
            const size_t n = std::min<size_t>(BYTE_MAX_BATCH_OPS, objs.size() - bi);
            batch.clear();
            for (size_t k = 0; k < n; ++k) {
                hdrs[k] = {};
                byte_batch_item it{};
                it.target_addr = objs[bi + k];
                it.user_buf    = reinterpret_cast<uint64_t>(&hdrs[k]);
                it.size        = sizeof(RawMini);
                batch.push_back(it);
            }
            if (!cli.BatchRead(batch)) continue;
            for (size_t k = 0; k < n; ++k) {
                if (batch[k].status != 0) continue;
                uint64_t raw_cls = 0;
                std::memcpy(&raw_cls, hdrs[k].b + g_uobj_cls_off, 8);
                const uint64_t cls = byte_mem::Client::UntagUserPtr(raw_cls);
                if (!IsValidPtr(cls)) continue;
                bool is_world = (world_uclass != 0ULL && cls == world_uclass);
                if (!is_world && world_uclass == 0ULL && ObjName(cli, fn, cls) == "World") {
                    world_uclass = cls;
                    is_world = true;
                }
                if (!is_world) continue;

                const uint64_t w = objs[bi + k];
                uint8_t wbuf[0x260] = {};
                if (!cli.ReadRaw(w, wbuf, sizeof(wbuf))) continue;
                int sc = 100;
                uint64_t lvl_found = 0, pc_found = 0;
                uint32_t lvl_off = 0, act_off = 0, gi_off = 0, lp_off = 0, pc_off = 0, gs_off = 0;

                for (uint32_t lo : {0x30U, 0x38U, 0x28U, 0x40U}) {
                    uint64_t lvl = 0; std::memcpy(&lvl, wbuf + lo, 8);
                    if (!IsHeapPtr(lvl, ue4_base, ue4_total_end)) continue;
                    lvl = byte_mem::Client::UntagUserPtr(lvl);
                    if (ObjName(cli, fn, ObjClass(cli, lvl)) == "Level") {
                        lvl_off = lo; lvl_found = lvl; sc += 100;
                        uint8_t lbuf[0x160] = {};
                        if (cli.ReadRaw(lvl, lbuf, sizeof(lbuf))) {
                            for (uint32_t ao : {0x98U, 0xA0U, 0xA8U, 0xB0U, 0x90U, 0x88U, 0xB8U}) {
                                uint64_t ad = 0; int32_t ac = 0, am = 0;
                                std::memcpy(&ad, lbuf + ao, 8);
                                std::memcpy(&ac, lbuf + ao + 8, 4);
                                std::memcpy(&am, lbuf + ao + 12, 4);
                                if (IsHeapPtr(ad, ue4_base, ue4_total_end) && ac >= 5 && ac <= 30000 && am >= ac) {
                                    act_off = ao; sc += 100; break;
                                }
                            }
                        }
                        break;
                    }
                }
                for (uint32_t off = 0x100U; off <= 0x220U; off += 8U) {
                    uint64_t p = 0; std::memcpy(&p, wbuf + off, 8);
                    if (!IsHeapPtr(p, ue4_base, ue4_total_end)) continue;
                    p = byte_mem::Client::UntagUserPtr(p);
                    const std::string pcls = ObjName(cli, fn, ObjClass(cli, p));
                    if (gs_off == 0 && pcls.find("GameState") != std::string::npos) { gs_off = off; sc += 40; }
                    if (gi_off == 0 && pcls.find("GameInstance") != std::string::npos) {
                        gi_off = off; sc += 80;
                        uint8_t gbuf[0x70] = {};
                        if (cli.ReadRaw(p, gbuf, sizeof(gbuf))) {
                            for (uint32_t lpo : {0x38U, 0x40U, 0x30U, 0x48U}) {
                                uint64_t arr = 0; int32_t cnt = 0, mx = 0;
                                std::memcpy(&arr, gbuf + lpo, 8);
                                std::memcpy(&cnt, gbuf + lpo + 8, 4);
                                std::memcpy(&mx,  gbuf + lpo + 12, 4);
                                if (cnt == 1 && mx >= 1 && mx <= 16 && IsHeapPtr(arr, ue4_base, ue4_total_end)) {
                                    uint64_t lp0 = 0;
                                    if (cli.Read<uint64_t>(arr, lp0) && IsHeapPtr(lp0, ue4_base, ue4_total_end)) {
                                        lp0 = byte_mem::Client::UntagUserPtr(lp0);
                                        for (uint32_t pco : {0x30U, 0x38U, 0x28U, 0x40U}) {
                                            uint64_t pc = 0;
                                            if (cli.Read<uint64_t>(lp0 + pco, pc) && IsHeapPtr(pc, ue4_base, ue4_total_end)) {
                                                pc = byte_mem::Client::UntagUserPtr(pc);
                                                if (ObjName(cli, fn, ObjClass(cli, pc)).find("Controller") != std::string::npos) {
                                                    lp_off = lpo; pc_off = pco; pc_found = pc; sc += 120; break;
                                                }
                                            }
                                        }
                                    }
                                }
                                if (pc_found) break;
                            }
                        }
                    }
                }
                if (sc > best_score) {
                    best_score = sc; best_world = w; best_level = lvl_found; out_pc = pc_found;
                    out.map_name = ObjName(cli, fn, w);
                    out.live_uworld_found = true;
                    if (lvl_off) out.world_persistent_lvl = { lvl_off, true, "UWorld::PersistentLevel (GUObj)" };
                    if (gs_off)  out.world_game_state     = { gs_off,  true, "UWorld::GameState (GUObj)" };
                    if (gi_off)  out.world_owning_gi      = { gi_off,  true, "UWorld::OwningGameInstance (GUObj)" };
                    if (act_off) out.level_actors         = { act_off, true, "ULevel::Actors (GUObj)" };
                    if (lp_off)  out.gi_local_players     = { lp_off,  true, "UGameInstance::LocalPlayers (GUObj)" };
                    if (pc_off)  out.lp_player_controller = { pc_off,  true, "ULocalPlayer::PlayerController (GUObj)" };
                }
            }
        }
    }

    if (best_world != 0ULL) {
        log.Printf("[OK] GUObjectArray UWorld Fallback: 0x%llx (Map='%s', score=%d)\n",
                   static_cast<unsigned long long>(best_world), out.map_name.c_str(), best_score);
        if (IsValidPtr(out_pc)) {
            std::vector<uint8_t> pcbuf(0x600, 0U);
            if (cli.ReadRaw(out_pc, pcbuf.data(), static_cast<uint32_t>(pcbuf.size()))) {
                for (uint32_t off = 0x200U; off + 8U <= pcbuf.size(); off += 8U) {
                    uint64_t p = 0; std::memcpy(&p, pcbuf.data() + off, 8);
                    if (!IsHeapPtr(p, ue4_base, ue4_total_end)) continue;
                    p = byte_mem::Client::UntagUserPtr(p);
                    const std::string cnm = ObjName(cli, fn, ObjClass(cli, p));
                    if (out_cam_mgr == 0 && cnm.find("CameraManager") != std::string::npos) {
                        out_cam_mgr = p;
                        out.pc_cam_mgr = { off, true, "APlayerController::PlayerCameraManager" };
                    } else if (out_local_pawn == 0 && (cnm.find("Character") != std::string::npos || cnm.find("Pawn") != std::string::npos)) {
                        out_local_pawn = p;
                        out.pc_ack_pawn = { off, true, "APlayerController::AcknowledgedPawn" };
                    }
                }
            }
        }
        if (IsValidPtr(best_level) && out.level_actors.val != 0) {
            struct { uint64_t data; int32_t cnt; int32_t max; } ta{};
            if (cli.Read(best_level + out.level_actors.val, ta) && IsValidPtr(ta.data) && ta.cnt > 0 && ta.cnt <= 8192) {
                const int32_t rn = std::min<int32_t>(ta.cnt, 1024);
                std::vector<uint64_t> aptrs(static_cast<size_t>(rn), 0ULL);
                if (cli.ReadRaw(byte_mem::Client::UntagUserPtr(ta.data), aptrs.data(), static_cast<uint32_t>(aptrs.size() * 8U))) {
                    for (uint64_t ap : aptrs) {
                        ap = byte_mem::Client::UntagUserPtr(ap);
                        if (!IsValidPtr(ap) || ap == out_local_pawn) continue;
                        const std::string cnm = ObjName(cli, fn, ObjClass(cli, ap));
                        if ((cnm.find("AICharacter") != std::string::npos || cnm.find("SGCharacter") != std::string::npos) &&
                            cnm.find("Preview") == std::string::npos && cnm.find("Proxy") == std::string::npos &&
                            cnm.find("Capture") == std::string::npos) {
                            out_enemy_pawn = ap;
                            break;
                        }
                    }
                }
            }
        }
    }
    return best_world;
}

static bool EndsWithCI(const std::string& s, const std::string& suffix) {
    if (s.size() < suffix.size()) return false;
    const size_t off = s.size() - suffix.size();
    for (size_t i = 0; i < suffix.size(); ++i) {
        if (std::tolower(static_cast<unsigned char>(s[off + i])) !=
            std::tolower(static_cast<unsigned char>(suffix[i]))) return false;
    }
    return true;
}

} // namespace

int main(int argc, char** argv) {
    std::string dev_path   = "/dev/diag_ipc0";
    std::string pkg_name   = "com.proximabeta.mf.uamo";
    std::string game_ver   = "unknown";
    std::string ver_code   = "0";
    std::string out_hpp, out_cpp, out_ini, out_report;
    bool self_test = false;

    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--dev") == 0 && i + 1 < argc) dev_path = argv[++i];
        else if (std::strcmp(argv[i], "--pkg") == 0 && i + 1 < argc) pkg_name = argv[++i];
        else if (std::strcmp(argv[i], "--ver") == 0 && i + 1 < argc) game_ver = argv[++i];
        else if (std::strcmp(argv[i], "--vcode") == 0 && i + 1 < argc) ver_code = argv[++i];
        else if (std::strcmp(argv[i], "--out-hpp") == 0 && i + 1 < argc) out_hpp = argv[++i];
        else if (std::strcmp(argv[i], "--out-cpp") == 0 && i + 1 < argc) out_cpp = argv[++i];
        else if (std::strcmp(argv[i], "--out-ini") == 0 && i + 1 < argc) out_ini = argv[++i];
        else if (std::strcmp(argv[i], "--out-report") == 0 && i + 1 < argc) out_report = argv[++i];
        else if (std::strcmp(argv[i], "--out") == 0 && i + 1 < argc) {
            const std::string p = argv[++i];
            if (EndsWithCI(p, ".cpp") || EndsWithCI(p, ".cc") || EndsWithCI(p, ".cxx")) out_cpp = p;
            else if (EndsWithCI(p, ".ini")) out_ini = p;
            else out_hpp = p;
        } else if (std::strcmp(argv[i], "--self-test-emit") == 0) {
            self_test = true;
        } else if (std::strcmp(argv[i], "--help") == 0 || std::strcmp(argv[i], "-h") == 0) {
            std::printf("Usage: %s [--dev /dev/diag_ipc0] [--pkg com.proximabeta.mf.uamo]\n"
                        "          [--ver 1.0.516.516] [--vcode 516]\n"
                        "          [--out file.hpp|file.cpp|file.ini] [--out-hpp path] [--out-cpp path] [--out-ini path] [--out-report path]\n",
                        argv[0]);
            return 0;
        }
    }

    if (out_hpp.empty() && out_cpp.empty() && out_ini.empty()) out_hpp = "/data/local/tmp/ab_offsets.hpp";

    DiscoveredOffsets out{};
    out.pkg          = pkg_name;
    out.game_version = game_ver;
    out.version_code = ver_code;
    out.timestamp    = CurrentTimestampUtc();

    if (self_test) {
        out.map_name = "SelfTest_v1.1";
        if (!out_hpp.empty()) WriteHeaderHpp(out_hpp, out);
        if (!out_cpp.empty()) WriteSourceCpp(out_cpp, out);
        if (!out_ini.empty()) WriteOffsetsIni(out_ini, out);
        std::printf("[SELF-TEST v1.1] Emitted outputs cleanly.\n");
        return 0;
    }

    DualLog log;
    log.Open(out_report);
    log.Printf("========================================================================\n");
    log.Printf("  BYTE Engineering — Arena Breakout Auto-Offset Updater v2.0 (Future-Proof Multi-Fallback RO)\n");
    log.Printf("========================================================================\n");
    log.Printf("Package: %s | Version: %s (code %s)\n", pkg_name.c_str(), game_ver.c_str(), ver_code.c_str());

    byte_mem::Client cli;
    if (!cli.Open(dev_path) && !cli.Open(BYTE_DEV_PATH)) {
        log.Printf("[ERROR] Cannot open %s. Load byte_mem.ko first.\n", dev_path.c_str());
        return 1;
    }
    byte_info_req info{};
    if (!cli.GetInfo(info)) {
        log.Printf("[ERROR] BYTE_IOC_INFO failed.\n");
        return 1;
    }
    log.Printf("Driver : %s (API=0x%08X, PageSize=%u)\n", dev_path.c_str(), info.api_version, info.page_size);

    const int32_t pid = byte_mem::Client::FindPidByPackage(pkg_name.c_str());
    if (pid <= 0) {
        log.Printf("[ERROR] %s not running. Load into Shooting Range or a Raid first!\n", pkg_name.c_str());
        return 1;
    }
    cli.SetTargetPid(pid);
    log.Printf("PID    : %d\n", pid);

    const auto maps = ReadProcMaps(pid);
    ModuleCluster ue4{};
    if (!ResolveRealModuleCluster(maps, "libUE4.so", ue4)) {
        log.Printf("[ERROR] Could not resolve real libUE4.so cluster.\n");
        return 1;
    }
    log.Printf("REAL libUE4.so: 0x%016llx - 0x%016llx\n",
               static_cast<unsigned long long>(ue4.base), static_cast<unsigned long long>(ue4.file_end));
    AttachElfPtLoadBss(cli, maps, info.page_size, ue4, log);

    std::vector<MemoryRegionBuf> rw_regs;
    for (const auto& seg : ue4.writable_segs) {
        MemoryRegionBuf rb;
        if (ReadRegionPageSafe(cli, seg.start, seg.Size(), info.page_size, rb)) rw_regs.push_back(std::move(rb));
    }
    if (rw_regs.empty()) {
        log.Printf("[ERROR] Zero resident writable .data/.bss pages.\n");
        return 1;
    }

    // 1-3. Discover FNamePool, GUObjectArray & GWorld with unified .bss retry (handles transient ACE -w-p sweeps!)
    DynamicFNameResolver fnames;
    GObjMeta gobj{};
    uint64_t local_pawn = 0, local_pc = 0, cam_mgr = 0, enemy_pawn = 0;
    uint64_t gworld = 0;

    for (int attempt = 0; attempt < 4; ++attempt) {
        if (attempt > 0) {
            log.Printf("[INFO] Transient .bss sweep miss — retry #%d...\n", attempt);
            usleep(150000);
            rw_regs.clear();
            for (const auto& seg : ue4.writable_segs) {
                MemoryRegionBuf rb;
                if (ReadRegionPageSafe(cli, seg.start, seg.Size(), info.page_size, rb)) rw_regs.push_back(std::move(rb));
            }
        }
        if (!fnames.Ready() && fnames.Discover(cli, rw_regs, ue4.base, ue4.bss_end, out)) {
            log.Printf("[OK] FNamePool     : CurBlock=0x%08llX Blocks=0x%08llX (hdr=%u shift=>>%u stride=%u xor=0x%02X)\n",
                       static_cast<unsigned long long>(out.rva_fname_cur_block.val),
                       static_cast<unsigned long long>(out.rva_fname_blocks.val),
                       out.fname_header_bytes, out.fname_len_shift, out.fname_stride, out.fname_xor_key);
        }
        if (gobj.objs_ptr == 0ULL && DiscoverGUObjectArray(cli, rw_regs, ue4.base, ue4.bss_end, gobj, out)) {
            log.Printf("[OK] GUObjectArray : RVA=0x%08llX (Num=%d Chunks=%d ChunkSz=%u Stride=%u)\n",
                       static_cast<unsigned long long>(out.rva_guobject_objs.val),
                       gobj.num_el, gobj.num_ch, gobj.chunk_sz, gobj.stride);
        }
        if (fnames.Ready() && gobj.objs_ptr != 0ULL && !out.uobj_layout_verified) {
            CalibrateUObjectHeaderLayout(cli, fnames, gobj, out, log);
        }
        if (fnames.Ready() && gworld == 0ULL) {
            gworld = DiscoverGWorldAndLivePointers(cli, fnames, rw_regs, ue4.base, ue4.file_end, ue4.bss_end,
                                                   out, local_pawn, local_pc, cam_mgr, enemy_pawn);
        }
        if (fnames.Ready() && gobj.objs_ptr != 0ULL && gworld != 0ULL) break;
    }

    // Fallback #2: If ACE wiped .bss GWorld during raid, recover live UWorld* directly from GUObjectArray!
    if (gworld == 0ULL && fnames.Ready() && gobj.objs_ptr != 0ULL) {
        gworld = DiscoverLiveWorldFromGUObjectArray(cli, fnames, gobj, info.page_size, ue4.base, ue4.bss_end,
                                                    out, local_pawn, local_pc, cam_mgr, enemy_pawn, log);
    }

    // 4. Authoritative Stride-Aligned UE4 FField + SuperStruct Reflection (Zero Proximity Guesswork!)
    if (fnames.Ready() && gobj.objs_ptr != 0ULL) {
        ResolveAllReflectionOffsets(cli, fnames, gobj, info.page_size, cam_mgr, out, log);
    }

    log.Printf("[OK] GWorld        : RVA=0x%08llX (Map='%s', Level=+0x%llX, Actors=+0x%llX, GI=+0x%llX)\n",
               static_cast<unsigned long long>(out.rva_gworld.val), out.map_name.c_str(),
               static_cast<unsigned long long>(out.world_persistent_lvl.val),
               static_cast<unsigned long long>(out.level_actors.val),
               static_cast<unsigned long long>(out.world_owning_gi.val));
    log.Printf("[OK] Cam & Pawn    : PC->Pawn=+0x%llX CamMgr=+0x%llX POV=+0x%llX/+0x%llX Root=+0x%llX RelLoc=+0x%llX RelRot=+0x%llX Mesh=+0x%llX\n",
               static_cast<unsigned long long>(out.pc_ack_pawn.val),
               static_cast<unsigned long long>(out.pc_cam_mgr.val),
               static_cast<unsigned long long>(out.cam_pov_primary.val),
               static_cast<unsigned long long>(out.cam_pov_fallback.val),
               static_cast<unsigned long long>(out.actor_root_comp.val),
               static_cast<unsigned long long>(out.scene_rel_loc.val),
               static_cast<unsigned long long>(out.scene_rel_rot.val),
               static_cast<unsigned long long>(out.char_mesh.val));
    log.Printf("[OK] Raid Structs  : PlayerArray=+0x%llX TeamIdx=+0x%llX DeathType=+0x%llX CorpseComp=+0x%llX SGCharDead=+0x%llX\n",
               static_cast<unsigned long long>(out.gs_player_array.val),
               static_cast<unsigned long long>(out.sgps_team_index.val),
               static_cast<unsigned long long>(out.sgps_death_type.val),
               static_cast<unsigned long long>(out.sgchar_corpse_comp.val),
               static_cast<unsigned long long>(out.sgchar_is_dead.val));

    // 5. Live Skeleton scan on 3P Enemy/AI Pawn first, then LocalPawn
    if (enemy_pawn != 0ULL) DiscoverLiveSkeleton(cli, enemy_pawn, out, out.mesh_comp_to_world, out.mesh_bone_array);
    if (local_pawn != 0ULL) DiscoverLiveSkeleton(cli, local_pawn, out, out.mesh_comp_to_world, out.mesh_bone_array);

    int v_tot = 0; bool v_core = false;
    const int v_ok = CountVerifiedFields(out, v_tot, v_core);
    log.Printf("[SUMMARY] LiveVerified=%d/%d CoreVerified=%d (UObj=%d Refl=%d GWorld=%d LiveWorld=%d)\n",
               v_ok, v_tot, v_core ? 1 : 0,
               out.uobj_layout_verified ? 1 : 0, out.reflection_calibrated ? 1 : 0,
               out.rva_gworld.verified ? 1 : 0, out.live_uworld_found ? 1 : 0);

    int emitted = 0;
    if (!out_hpp.empty() && WriteHeaderHpp(out_hpp, out)) { log.Printf("[EMITTED HPP] %s\n", out_hpp.c_str()); emitted++; }
    if (!out_cpp.empty() && WriteSourceCpp(out_cpp, out)) { log.Printf("[EMITTED CPP] %s\n", out_cpp.c_str()); emitted++; }
    if (!out_ini.empty() && WriteOffsetsIni(out_ini, out)) { log.Printf("[EMITTED INI] %s\n", out_ini.c_str()); emitted++; }

    log.Printf("========================================================================\n");
    log.Printf("  Auto-Update v2.0 Complete (%d file(s) generated) — BYTE Engineering\n", emitted);
    log.Printf("========================================================================\n");
    return (emitted > 0) ? 0 : 1;
}
