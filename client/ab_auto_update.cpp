// BYTE Engineering — Arena Breakout Global (UE4 ARM64) Auto-Offset Updater & Code Generator v1.0
// Strictly 100% READ-ONLY (BYTE_IOC_INFO / BYTE_IOC_READ / BYTE_IOC_BATCH_READ only — zero writes).
// Dynamically discovers static RVAs + UE4 struct offsets after any game update and emits ready-to-compile
// C++ header (.hpp), C++ source (.cpp), runtime .ini, and audit report (.txt).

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

// ============================================================================
// Dual Logger (stdout + report file)
// ============================================================================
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

// ============================================================================
// Discovered Offset Model (Tracks Verified vs Fallback Status Per Field)
// ============================================================================
struct FieldVal {
    uint64_t val = 0;
    bool     verified = false;
    std::string note;
};

struct DiscoveredOffsets {
    std::string pkg          = "com.proximabeta.mf.uamo";
    std::string mod_name     = "libUE4.so";
    std::string game_version = "unknown";
    std::string version_code = "0";
    std::string map_name     = "unknown";
    std::string timestamp;

    // Static RVAs inside real libUE4.so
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
    FieldVal uobj_name_private     { 0x018ULL, false, "UObject::NamePrivate" };
    FieldVal uobj_outer_private    { 0x020ULL, true,  "UObject::OuterPrivate" };

    // Core World / Level / GameInstance / Controller / Camera
    FieldVal world_persistent_lvl  { 0x030ULL, false, "UWorld::PersistentLevel" };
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

    // Actor / SceneComponent / Character
    FieldVal actor_root_comp       { 0x158ULL, false, "AActor::RootComponent" };
    FieldVal scene_rel_loc         { 0x154ULL, false, "USceneComponent::RelativeLocation" };
    FieldVal scene_rel_rot         { 0x160ULL, false, "USceneComponent::RelativeRotation" };
    FieldVal char_mesh             { 0x370ULL, false, "ACharacter::Mesh" };

    // GameState / PlayerState / SGPlayerState / SGAICharacter (from UE4 FField reflection)
    FieldVal gs_player_array       { 0x0318ULL, false, "AGameStateBase::PlayerArray" };
    FieldVal ps_bot_flags          { 0x030AULL, false, "APlayerState::bIsABot byte" };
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
    FieldVal sgai_team_index       { 0x2074ULL, false, "SGAICharacter::AITeamIndex" };
    FieldVal sgai_active           { 0x21D0ULL, false, "SGAICharacter::bActive" };
    FieldVal sgai_name             { 0x2250ULL, false, "SGAICharacter::AIName" };

    // Live Skeleton Offsets (0x0 if unverified in current map/pose)
    FieldVal mesh_comp_to_world    { 0x0ULL, false, "USceneComponent::ComponentToWorld (FTransform)" };
    FieldVal mesh_bone_array       { 0x0ULL, false, "USkinnedMeshComponent::BoneArray (TArray<FTransform>)" };

    // Reflection layout discovered
    uint32_t ref_super_off         = 0x40U;
    uint32_t ref_child_props_off   = 0x50U;
    uint32_t ref_ff_class_off      = 0x08U;
    uint32_t ref_ff_next_off       = 0x20U;
    uint32_t ref_ff_name_off       = 0x28U;
    uint32_t ref_fp_offset_off     = 0x4CU;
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

    std::fprintf(f, "#pragma once\n");
    std::fprintf(f, "#include <cstdint>\n\n");
    std::fprintf(f, "// =========================================================================\n");
    std::fprintf(f, "// BYTE Engineering — Arena Breakout Global Auto-Generated Offsets Header\n");
    std::fprintf(f, "// Package      : %s (%s)\n", o.pkg.c_str(), o.mod_name.c_str());
    std::fprintf(f, "// Game Version : %s (versionCode=%s)\n", o.game_version.c_str(), o.version_code.c_str());
    std::fprintf(f, "// Map Verified : %s\n", o.map_name.c_str());
    std::fprintf(f, "// Generated At : %s (100%% Read-Only Kernel Auto-Dumper v1.0)\n", o.timestamp.c_str());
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

    std::fprintf(f, "// -------------------------------------------------------------------------\n");
    std::fprintf(f, "// Static RVAs inside REAL libUE4.so (.bss vault, -w-p bypassed via byte_mem.ko)\n");
    std::fprintf(f, "// -------------------------------------------------------------------------\n");
    emit64("kRvaFNamePoolCurBlock", o.rva_fname_cur_block);
    emit64("kRvaFNamePoolBlocks",   o.rva_fname_blocks);
    emit64("kRvaGUObjectArrayObjs", o.rva_guobject_objs);
    emit64("kRvaGWorld",            o.rva_gworld);

    std::fprintf(f, "\n// FNamePool & GUObjectArray decoding parameters\n");
    std::fprintf(f, "inline constexpr uint32_t kFNameHeaderBytes       = %uU;\n", o.fname_header_bytes);
    std::fprintf(f, "inline constexpr uint32_t kFNameLenShift          = %uU;\n", o.fname_len_shift);
    std::fprintf(f, "inline constexpr uint32_t kFNameStride            = %uU;\n", o.fname_stride);
    std::fprintf(f, "inline constexpr uint8_t  kFNameXorKey            = 0x%02XU;\n", o.fname_xor_key);
    std::fprintf(f, "inline constexpr uint32_t kUObjectChunkSize       = %uU;\n", o.uobject_chunk_size);
    std::fprintf(f, "inline constexpr uint32_t kUObjectItemStride      = %uU;\n\n", o.uobject_item_stride);

    std::fprintf(f, "// -------------------------------------------------------------------------\n");
    std::fprintf(f, "// Standard UE4 UObject Header\n");
    std::fprintf(f, "// -------------------------------------------------------------------------\n");
    emit64("kUObjectClassPrivate", o.uobj_class_private);
    emit64("kUObjectNamePrivate",  o.uobj_name_private);
    emit64("kUObjectOuterPrivate", o.uobj_outer_private);

    std::fprintf(f, "\n// -------------------------------------------------------------------------\n");
    std::fprintf(f, "// World / Level / GameInstance / Controller / Camera\n");
    std::fprintf(f, "// -------------------------------------------------------------------------\n");
    emit64("kWorldPersistentLevel",  o.world_persistent_lvl);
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

    std::fprintf(f, "\n// -------------------------------------------------------------------------\n");
    std::fprintf(f, "// Actor / SceneComponent / Character\n");
    std::fprintf(f, "// -------------------------------------------------------------------------\n");
    emit64("kActorRootComponent", o.actor_root_comp);
    emit64("kSceneRelLocation",   o.scene_rel_loc);
    emit64("kSceneRelRotation",   o.scene_rel_rot);
    emit64("kCharacterMesh",      o.char_mesh);

    std::fprintf(f, "\n// -------------------------------------------------------------------------\n");
    std::fprintf(f, "// GameState / PlayerState / SGPlayerState / SGAICharacter (UE4 Reflection)\n");
    std::fprintf(f, "// -------------------------------------------------------------------------\n");
    emit64("kGameStatePlayerArray", o.gs_player_array);
    emit64("kPlayerStateBotFlags",  o.ps_bot_flags);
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
    emit64("kSGAITeamIndex",        o.sgai_team_index);
    emit64("kSGAIActive",           o.sgai_active);
    emit64("kSGAIName",             o.sgai_name);

    std::fprintf(f, "\n// -------------------------------------------------------------------------\n");
    std::fprintf(f, "// Live Skeleton Offsets (USkeletalMeshComponent)\n");
    std::fprintf(f, "// -------------------------------------------------------------------------\n");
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
    std::fprintf(f, "// Generated At : %s (100%% Read-Only Kernel Auto-Dumper v1.0)\n", o.timestamp.c_str());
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
    emit64("kActorRootComponent",    o.actor_root_comp);
    emit64("kSceneRelLocation",      o.scene_rel_loc);
    emit64("kSceneRelRotation",      o.scene_rel_rot);
    emit64("kCharacterMesh",         o.char_mesh);
    emit64("kGameStatePlayerArray",  o.gs_player_array);
    emit64("kPlayerStateBotFlags",   o.ps_bot_flags);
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
    emit64("kSGAITeamIndex",         o.sgai_team_index);
    emit64("kSGAIActive",            o.sgai_active);
    emit64("kSGAIName",              o.sgai_name);
    emit64("kMeshComponentToWorld",  o.mesh_comp_to_world);
    emit64("kMeshBoneArray",         o.mesh_bone_array);

    std::fprintf(f, "\n} // namespace ab_offsets\n");
    std::fclose(f);
    return true;
}

static bool WriteOffsetsIni(const std::string& path, const DiscoveredOffsets& o) {
    FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) return false;
    std::fprintf(f, "# BYTE Engineering — Arena Breakout Global Runtime Offsets (%s / %s)\n",
                 o.game_version.c_str(), o.timestamp.c_str());
    auto kv = [&](const char* k, uint64_t v) {
        std::fprintf(f, "%s=0x%llX\n", k, static_cast<unsigned long long>(v));
    };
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
    kv("kWorldPersistentLevel", o.world_persistent_lvl.val);
    kv("kWorldGameState",       o.world_game_state.val);
    kv("kWorldOwningGameInst",  o.world_owning_gi.val);
    kv("kLevelActorsArray",     o.level_actors.val);
    kv("kGameInstLocalPlayers", o.gi_local_players.val);
    kv("kLocalPlayerController",o.lp_player_controller.val);
    kv("kControllerAckPawn",    o.pc_ack_pawn.val);
    kv("kControllerCamManager", o.pc_cam_mgr.val);
    kv("kCamMgrPovPrimary",     o.cam_pov_primary.val);
    kv("kCamMgrPovFallback",    o.cam_pov_fallback.val);
    kv("kActorRootComponent",   o.actor_root_comp.val);
    kv("kSceneRelLocation",     o.scene_rel_loc.val);
    kv("kSceneRelRotation",     o.scene_rel_rot.val);
    kv("kCharacterMesh",        o.char_mesh.val);
    kv("kGameStatePlayerArray", o.gs_player_array.val);
    kv("kPlayerStateBotFlags",  o.ps_bot_flags.val);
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
    kv("kSGAITeamIndex",        o.sgai_team_index.val);
    kv("kSGAIActive",           o.sgai_active.val);
    kv("kSGAIName",             o.sgai_name.val);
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

    bool IsReadable() const { return perms.size() >= 1 && perms[0] == 'r'; }
    bool IsWritable() const { return perms.size() >= 2 && perms[1] == 'w'; }
    bool IsExec()     const { return perms.size() >= 3 && perms[2] == 'x'; }
    uint64_t Size()   const { return (end > start) ? (end - start) : 0; }
};

struct ModuleCluster {
    uint64_t base      = 0;
    uint64_t file_end  = 0;
    uint64_t bss_end   = 0;
    bool     has_exec  = false;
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
    std::string range_str, perms_str, off_str, dev_str, inode_str;
    if (!(iss >> range_str >> perms_str >> off_str >> dev_str >> inode_str)) return false;
    const size_t dash = range_str.find('-');
    if (dash == std::string::npos) return false;
    out.start    = std::strtoull(range_str.substr(0, dash).c_str(), nullptr, 16);
    out.end      = std::strtoull(range_str.substr(dash + 1).c_str(), nullptr, 16);
    out.perms    = perms_str;
    out.file_off = std::strtoull(off_str.c_str(), nullptr, 16);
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

static void AttachElfPtLoadBss(const byte_mem::Client& cli, uint32_t page_size, ModuleCluster& mc, DualLog& log) {
    Elf64_Ehdr ehdr{};
    if (!cli.Read<Elf64_Ehdr>(mc.base, ehdr) ||
        std::memcmp(ehdr.e_ident, ELFMAG, SELFMAG) != 0 ||
        ehdr.e_ident[EI_CLASS] != ELFCLASS64 ||
        ehdr.e_phnum == 0 || ehdr.e_phnum > 32 || ehdr.e_phentsize != sizeof(Elf64_Phdr)) {
        return;
    }
    std::vector<Elf64_Phdr> phdrs(ehdr.e_phnum);
    if (!cli.ReadRaw(mc.base + ehdr.e_phoff, phdrs.data(),
                     static_cast<uint32_t>(phdrs.size() * sizeof(Elf64_Phdr)))) {
        return;
    }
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
            log.Printf("  [ELF .bss] PT_LOAD[%zu]: 0x%016llx - 0x%016llx (%.2f MB)\n",
                       i, static_cast<unsigned long long>(s), static_cast<unsigned long long>(e),
                       static_cast<double>(e - s) / 1048576.0);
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

static bool ReadRegionPageSafe(const byte_mem::Client& cli, const MapSegment& seg,
                               uint32_t page_size, MemoryRegionBuf& out) {
    out = {};
    out.start = seg.start;
    out.size  = seg.Size();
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
        for (const auto& reg : regs) {
            if (reg.size < 0x100) continue;
            for (size_t off = 0; off + 0x40 <= reg.size; off += 4) {
                const uint32_t page = static_cast<uint32_t>(off / reg.page_size);
                if (!reg.page_valid[page]) { off = (static_cast<size_t>(page + 1) * reg.page_size) - 4; continue; }

                uint32_t cur_blk = 0, cur_cur = 0;
                std::memcpy(&cur_blk, reg.data.data() + off, 4);
                std::memcpy(&cur_cur, reg.data.data() + off + 4, 4);
                if (cur_blk < 2U || cur_blk > 8192U || cur_cur == 0U || cur_cur > 0x80000U) continue;

                const size_t blk_delta = ((off & 7U) == 0U) ? 8U : 12U;
                if (off + blk_delta + 24U > reg.size) continue;
                uint64_t b0 = 0, b1 = 0, b2 = 0;
                std::memcpy(&b0, reg.data.data() + off + blk_delta + 0,  8);
                std::memcpy(&b1, reg.data.data() + off + blk_delta + 8,  8);
                std::memcpy(&b2, reg.data.data() + off + blk_delta + 16, 8);
                if (!IsHeapPtr(b0, ue4_base, ue4_end) || !IsHeapPtr(b1, ue4_base, ue4_end) ||
                    !IsHeapPtr(b2, ue4_base, ue4_end) || b0 == b1 || b1 == b2) continue;

                const size_t after = off + blk_delta + static_cast<size_t>(cur_blk + 1U) * 8U;
                if (after + 8U <= reg.size) {
                    uint64_t z = 0;
                    std::memcpy(&z, reg.data.data() + after, 8);
                    if (z != 0ULL) continue;
                }

                uint8_t sample[256] = {};
                if (!cli.ReadRaw(b0, sample, sizeof(sample))) continue;

                size_t pos_none = 0, pos_bp = 0;
                if (ContainsBytes(sample, 64, "None", &pos_none) &&
                    (ContainsBytes(sample, sizeof(sample), "ByteProperty", &pos_bp) ||
                     ContainsBytes(sample, sizeof(sample), "IntProperty"))) {
                    const int sc = 150;
                    if (sc > best_score) {
                        best_score = sc;
                        uint16_t h0 = 0;
                        std::memcpy(&h0, sample, 2);
                        const uint32_t hdr_sz = (pos_none == 4) ? 4U : 2U;
                        const uint32_t sh = ((h0 >> 6) == 4) ? 6U : (((h0 >> 1) == 4) ? 1U : 6U);
                        uint32_t st = 2U;
                        if (pos_bp > hdr_sz && (pos_bp - hdr_sz) == 8U) st = 4U;

                        blocks_va_   = reg.start + off + blk_delta;
                        cur_block_   = cur_blk;
                        hdr_bytes_   = hdr_sz;
                        len_shift_   = sh;
                        stride_      = st;
                        xor_key_     = 0U;
                        ready_       = true;

                        out.rva_fname_cur_block = { (reg.start + off) - ue4_base, true, "FNamePool Entries.CurrentBlock (PLAINTEXT)" };
                        out.rva_fname_blocks    = { blocks_va_ - ue4_base,        true, "FNamePool Entries.Blocks[0] (PLAINTEXT)" };
                        out.fname_header_bytes  = hdr_sz;
                        out.fname_len_shift     = sh;
                        out.fname_stride        = st;
                        out.fname_xor_key       = 0U;
                    }
                } else if (best_score < 140) {
                    for (uint32_t hdr_sz : {2U, 4U}) {
                        const uint8_t k = static_cast<uint8_t>(sample[hdr_sz] ^ 'N');
                        if (k == 0) continue;
                        if ((sample[hdr_sz + 1] ^ k) == 'o' && (sample[hdr_sz + 2] ^ k) == 'n' && (sample[hdr_sz + 3] ^ k) == 'e') {
                            uint8_t dec[256];
                            for (size_t i = 0; i < sizeof(dec); ++i) dec[i] = static_cast<uint8_t>(sample[i] ^ k);
                            if (ContainsBytes(dec, sizeof(dec), "ByteProperty") || ContainsBytes(dec, sizeof(dec), "IntProperty")) {
                                best_score = 140;
                                blocks_va_ = reg.start + off + blk_delta;
                                cur_block_ = cur_blk;
                                hdr_bytes_ = hdr_sz;
                                len_shift_ = 6U;
                                stride_    = 2U;
                                xor_key_   = k;
                                ready_     = true;
                                out.rva_fname_cur_block = { (reg.start + off) - ue4_base, true, "FNamePool Entries.CurrentBlock (XOR)" };
                                out.rva_fname_blocks    = { blocks_va_ - ue4_base,        true, "FNamePool Entries.Blocks[0] (XOR)" };
                                out.fname_header_bytes  = hdr_sz;
                                out.fname_len_shift     = 6U;
                                out.fname_stride        = 2U;
                                out.fname_xor_key       = k;
                                break;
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
            if (!cli.Read<uint64_t>(blocks_va_ + static_cast<uint64_t>(blk) * 8ULL, bptr)) return "";
            bptr = byte_mem::Client::UntagUserPtr(bptr);
            if (!IsValidPtr(bptr)) return "";
            blocks_[blk] = bptr;
        }

        uint8_t buf[136] = {};
        if (!cli.ReadRaw(bptr + off, buf, sizeof(buf))) return "";
        uint16_t hdr = 0;
        std::memcpy(&hdr, buf, 2);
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
                uint16_t wc = 0;
                std::memcpy(&wc, buf + hdr_bytes_ + i * 2, 2);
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
    uint64_t objs_va   = 0;
    uint64_t objs_ptr  = 0;
    int32_t  num_el    = 0;
    int32_t  num_ch    = 0;
    uint32_t chunk_sz  = 65536;
    uint32_t stride    = 24;
};

static bool DiscoverGUObjectArray(const byte_mem::Client& cli, const std::vector<MemoryRegionBuf>& regs,
                                  uint64_t ue4_base, uint64_t ue4_end,
                                  GObjMeta& meta, DiscoveredOffsets& out) {
    for (const auto& reg : regs) {
        if (reg.size < 0x40) continue;
        for (size_t off = 0; off + 32 <= reg.size; off += 8) {
            const uint32_t page = static_cast<uint32_t>(off / reg.page_size);
            if (!reg.page_valid[page]) { off = (static_cast<size_t>(page + 1) * reg.page_size) - 8; continue; }

            uint64_t objs = 0;
            std::memcpy(&objs, reg.data.data() + off, 8);
            if (!IsHeapPtr(objs, ue4_base, ue4_end)) continue;

            for (int variant = 0; variant < 2; ++variant) {
                const size_t i32_off = (variant == 0) ? 16U : 8U;
                if (off + i32_off + 16U > reg.size) continue;
                if (variant == 0) {
                    uint64_t pa = 0;
                    std::memcpy(&pa, reg.data.data() + off + 8, 8);
                    if (pa != 0ULL && !IsHeapPtr(pa, ue4_base, ue4_end)) continue;
                }
                int32_t me = 0, ne = 0, mc = 0, nc = 0;
                std::memcpy(&me, reg.data.data() + off + i32_off + 0,  4);
                std::memcpy(&ne, reg.data.data() + off + i32_off + 4,  4);
                std::memcpy(&mc, reg.data.data() + off + i32_off + 8,  4);
                std::memcpy(&nc, reg.data.data() + off + i32_off + 12, 4);
                if (me < 16384 || me > 10000000 || ne < 4096 || ne > me || mc < 1 || mc > 2048 || nc < 1 || nc > mc) continue;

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

                uint8_t c0[192] = {};
                if (!cli.ReadRaw(chunks[0], c0, sizeof(c0))) continue;
                auto score_st = [&](uint32_t st) {
                    int g = 0;
                    for (uint32_t k = 0; k < 6; ++k) {
                        uint64_t o = 0; std::memcpy(&o, c0 + k * st, 8);
                        if (IsHeapPtr(o, ue4_base, ue4_end)) g++;
                    }
                    return g;
                };
                const int s24 = score_st(24), s16 = score_st(16);
                if (std::max(s24, s16) < 3) continue;

                meta.objs_va  = reg.start + off;
                meta.objs_ptr = byte_mem::Client::UntagUserPtr(objs);
                meta.num_el   = ne;
                meta.num_ch   = nc;
                meta.chunk_sz = csz_found;
                meta.stride   = (s24 >= s16) ? 24U : 16U;

                out.rva_guobject_objs   = { meta.objs_va - ue4_base, true, "TUObjectArray::Objects" };
                out.uobject_chunk_size  = meta.chunk_sz;
                out.uobject_item_stride = meta.stride;
                return true;
            }
        }
    }
    return false;
}

static std::string ObjName(const byte_mem::Client& cli, DynamicFNameResolver& fn, uint64_t obj, uint64_t name_off = 0x18ULL) {
    if (!IsValidPtr(obj)) return "";
    uint32_t fidx = 0;
    if (!cli.Read<uint32_t>(byte_mem::Client::UntagUserPtr(obj) + name_off, fidx)) return "";
    return fn.Get(cli, fidx);
}

static uint64_t ObjClass(const byte_mem::Client& cli, uint64_t obj) {
    if (!IsValidPtr(obj)) return 0;
    uint64_t cls = 0;
    if (!cli.Read<uint64_t>(byte_mem::Client::UntagUserPtr(obj) + 0x10ULL, cls)) return 0;
    cls = byte_mem::Client::UntagUserPtr(cls);
    return IsValidPtr(cls) ? cls : 0ULL;
}

// ============================================================================
// Dynamic Anchor #3: GWorld + Live World/Camera/Pawn Discovery
// ============================================================================
static uint64_t DiscoverGWorldAndLiveStruct(const byte_mem::Client& cli,
                                            DynamicFNameResolver& fn,
                                            const std::vector<MemoryRegionBuf>& regs,
                                            uint64_t ue4_base,
                                            uint64_t ue4_file_end,
                                            uint64_t ue4_total_end,
                                            DiscoveredOffsets& out,
                                            uint64_t& out_local_pawn,
                                            uint64_t& out_pc) {
    out_local_pawn = 0;
    out_pc = 0;

    std::unordered_map<uint64_t, uint64_t> ptr_to_slot;
    for (const auto& reg : regs) {
        for (size_t off = 0; off + 8 <= reg.size; off += 8) {
            const uint32_t page = static_cast<uint32_t>(off / reg.page_size);
            if (!reg.page_valid[page]) { off = (static_cast<size_t>(page + 1) * reg.page_size) - 8; continue; }
            uint64_t val = 0;
            std::memcpy(&val, reg.data.data() + off, 8);
            if (!IsHeapPtr(val, ue4_base, ue4_total_end)) continue;
            const uint64_t u = byte_mem::Client::UntagUserPtr(val);
            if (ptr_to_slot.find(u) == ptr_to_slot.end()) ptr_to_slot[u] = reg.start + off;
        }
    }

    std::vector<uint64_t> uniq;
    uniq.reserve(ptr_to_slot.size());
    for (const auto& kv : ptr_to_slot) uniq.push_back(kv.first);

    struct Hdr { uint64_t vtbl; uint32_t fl; int32_t idx; uint64_t cls; uint32_t nidx; uint32_t nnum; };
    std::vector<Hdr> hbuf(BYTE_MAX_BATCH_OPS);
    std::vector<byte_batch_item> batch;

    uint64_t best_world = 0;
    uint64_t best_slot  = 0;
    int      best_score = 0;

    for (size_t base = 0; base < uniq.size(); base += BYTE_MAX_BATCH_OPS) {
        const size_t n = std::min<size_t>(BYTE_MAX_BATCH_OPS, uniq.size() - base);
        batch.clear();
        for (size_t i = 0; i < n; ++i) {
            hbuf[i] = {};
            byte_batch_item it{};
            it.target_addr = uniq[base + i];
            it.user_buf    = reinterpret_cast<uint64_t>(&hbuf[i]);
            it.size        = sizeof(Hdr);
            batch.push_back(it);
        }
        if (!cli.BatchRead(batch)) continue;
        for (size_t i = 0; i < n; ++i) {
            if (batch[i].status != 0) continue;
            if (!IsModPtr(hbuf[i].vtbl, ue4_base, ue4_file_end)) continue;
            if (!IsHeapPtr(hbuf[i].cls, ue4_base, ue4_total_end)) continue;
            const uint64_t w = uniq[base + i];
            const std::string cnm = ObjName(cli, fn, hbuf[i].cls);
            if (cnm != "World") continue;

            uint8_t wbuf[0x260] = {};
            if (!cli.ReadRaw(w, wbuf, sizeof(wbuf))) continue;
            int sc = 100;

            uint32_t lvl_off = 0, act_off = 0, gi_off = 0, lp_off = 0, pc_off = 0, gs_off = 0;
            uint64_t pc_found = 0;

            for (uint32_t lo : {0x30U, 0x38U, 0x28U, 0x40U}) {
                uint64_t lvl = 0; std::memcpy(&lvl, wbuf + lo, 8);
                if (!IsHeapPtr(lvl, ue4_base, ue4_total_end)) continue;
                lvl = byte_mem::Client::UntagUserPtr(lvl);
                if (ObjName(cli, fn, ObjClass(cli, lvl)) == "Level") {
                    lvl_off = lo; sc += 100;
                    uint8_t lbuf[0xE0] = {};
                    if (cli.ReadRaw(lvl, lbuf, sizeof(lbuf))) {
                        for (uint32_t ao : {0x98U, 0xA0U, 0xA8U, 0xB0U, 0x90U}) {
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
                best_score = sc;
                best_world = w;
                best_slot  = ptr_to_slot[w];
                out_pc     = pc_found;
                out.map_name = ObjName(cli, fn, w);
                out.uobj_name_private = { 0x18ULL, true, "UObject::NamePrivate" };
                out.rva_gworld        = { best_slot - ue4_base, true, "UWorld*" };
                if (lvl_off) out.world_persistent_lvl = { lvl_off, true, "UWorld::PersistentLevel" };
                if (gs_off)  out.world_game_state     = { gs_off,  true, "UWorld::GameState" };
                if (gi_off)  out.world_owning_gi      = { gi_off,  true, "UWorld::OwningGameInstance" };
                if (act_off) out.level_actors         = { act_off, true, "ULevel::Actors" };
                if (lp_off)  out.gi_local_players     = { lp_off,  true, "UGameInstance::LocalPlayers" };
                if (pc_off)  out.lp_player_controller = { pc_off,  true, "ULocalPlayer::PlayerController" };
            }
        }
    }

    // Discover PlayerController -> AckPawn, PlayerCameraManager -> POV, Pawn -> RootComp -> RelLoc, Pawn -> Mesh
    if (IsValidPtr(out_pc)) {
        std::vector<uint8_t> pcbuf(0x600, 0U);
        if (cli.ReadRaw(out_pc, pcbuf.data(), static_cast<uint32_t>(pcbuf.size()))) {
            uint64_t cam_mgr = 0;
            for (uint32_t off = 0x200U; off + 8U <= pcbuf.size(); off += 8U) {
                uint64_t p = 0; std::memcpy(&p, pcbuf.data() + off, 8);
                if (!IsHeapPtr(p, ue4_base, ue4_total_end)) continue;
                p = byte_mem::Client::UntagUserPtr(p);
                const std::string cnm = ObjName(cli, fn, ObjClass(cli, p));
                if (cam_mgr == 0 && cnm.find("CameraManager") != std::string::npos) {
                    cam_mgr = p;
                    out.pc_cam_mgr = { off, true, "APlayerController::PlayerCameraManager" };
                } else if (out_local_pawn == 0 && (cnm.find("Character") != std::string::npos || cnm.find("Pawn") != std::string::npos)) {
                    out_local_pawn = p;
                    out.pc_ack_pawn = { off, true, "APlayerController::AcknowledgedPawn" };
                }
            }

            // Scan CameraManager for live POV { Loc, Rot, FOV }
            float cam_loc[3] = {};
            bool have_cam_loc = false;
            if (cam_mgr != 0) {
                std::vector<uint8_t> cmbuf(0x2800, 0U);
                for (size_t off = 0; off < cmbuf.size(); off += 0x1000) {
                    cli.ReadRaw(cam_mgr + off, cmbuf.data() + off, 0x1000);
                }
                std::vector<std::pair<uint32_t, uint32_t>> povs;
                for (size_t off = 0x800; off + 0x24 <= cmbuf.size(); off += 4) {
                    float f[8] = {};
                    std::memcpy(f, cmbuf.data() + off, sizeof(f));
                    bool fin = true;
                    for (int k = 0; k < 7; ++k) if (!std::isfinite(f[k])) fin = false;
                    if (!fin) continue;
                    const float lmag = std::fabs(f[0]) + std::fabs(f[1]) + std::fabs(f[2]);
                    if (lmag < 20.0f || lmag > 2000000.0f) continue;
                    // Reject static default presets (0, 8000, 5000) or (8, 1, 7)
                    if (std::fabs(f[0]) < 0.01f && std::fabs(f[1] - 8000.0f) < 1.0f) continue;
                    if (std::fabs(f[3]) > 89.9f || std::fabs(f[4]) > 360.0f || std::fabs(f[5]) > 15.0f) continue;
                    if (std::fabs(f[3]) < 0.001f && std::fabs(f[4]) < 0.001f) continue;
                    if (f[6] >= 35.0f && f[6] <= 125.0f) {
                        povs.emplace_back(static_cast<uint32_t>(off), 0x18U);
                        if (!have_cam_loc) {
                            cam_loc[0] = f[0]; cam_loc[1] = f[1]; cam_loc[2] = f[2];
                            have_cam_loc = true;
                        }
                    }
                }
                if (!povs.empty()) {
                    // Highest offset is usually CameraCachePrivate.POV (+0x1ED0); lowest is +0x1100
                    out.cam_pov_primary  = { povs.back().first,  true, "PlayerCameraManager::CameraCachePrivate.POV" };
                    out.cam_pov_fallback = { povs.front().first, true, "PlayerCameraManager secondary POV" };
                    out.pov_fov          = { povs.back().second, true, "FMinimalViewInfo::FOV" };
                }
            }

            // Scan LocalPawn for RootComponent + RelativeLocation + Mesh
            if (out_local_pawn != 0) {
                std::vector<uint8_t> pbuf(0x600, 0U);
                if (cli.ReadRaw(out_local_pawn, pbuf.data(), static_cast<uint32_t>(pbuf.size()))) {
                    uint64_t root_comp = 0;
                    for (uint32_t off = 0x100U; off + 8U <= pbuf.size(); off += 8U) {
                        uint64_t c = 0; std::memcpy(&c, pbuf.data() + off, 8);
                        if (!IsHeapPtr(c, ue4_base, ue4_total_end)) continue;
                        c = byte_mem::Client::UntagUserPtr(c);
                        const std::string cnm = ObjName(cli, fn, ObjClass(cli, c));
                        if (root_comp == 0 && (cnm.find("CapsuleComponent") != std::string::npos || cnm == "SceneComponent")) {
                            root_comp = c;
                            out.actor_root_comp = { off, true, "AActor::RootComponent" };
                        } else if (!out.char_mesh.verified && cnm.find("SkeletalMeshComponent") != std::string::npos) {
                            out.char_mesh = { off, true, "ACharacter::Mesh" };
                        }
                    }
                    if (root_comp != 0 && have_cam_loc) {
                        uint8_t rbuf[0x220] = {};
                        if (cli.ReadRaw(root_comp, rbuf, sizeof(rbuf))) {
                            float best_err = 1e9f;
                            uint32_t best_off = 0;
                            for (uint32_t off = 0x110U; off + 12U <= sizeof(rbuf); off += 4U) {
                                float v[3] = {}; std::memcpy(v, rbuf + off, 12);
                                if (!std::isfinite(v[0]) || !std::isfinite(v[1]) || !std::isfinite(v[2])) continue;
                                const float dxy = std::hypot(v[0] - cam_loc[0], v[1] - cam_loc[1]);
                                const float dz  = std::fabs(cam_loc[2] - v[2]);
                                if (dxy < 120.0f && dz < 160.0f && (dxy + dz * 0.5f) < best_err) {
                                    best_err = dxy + dz * 0.5f;
                                    best_off = off;
                                }
                            }
                            if (best_off != 0) {
                                out.scene_rel_loc = { best_off, true, "USceneComponent::RelativeLocation" };
                                out.scene_rel_rot = { best_off + 0x0CULL, true, "USceneComponent::RelativeRotation" };
                            }
                        }
                    }
                }
            }
        }
    }

    return best_world;
}

// ============================================================================
// Dynamic UE4 FField Reflection Calibration + Property Lookup
// ============================================================================
static void ResolveReflectionOffsets(const byte_mem::Client& cli,
                                     DynamicFNameResolver& fn,
                                     const GObjMeta& gobj,
                                     DiscoveredOffsets& out,
                                     DualLog& log) {
    if (!IsValidPtr(gobj.objs_ptr) || gobj.num_ch <= 0 || gobj.num_ch > 64) return;

    // Scan GUObjectArray page-by-page to locate exact target UClasses
    static const std::set<std::string> kWantClasses = {
        "Actor", "PlayerController", "GameStateBase", "PlayerState", "SGPlayerState", "SGAICharacter"
    };
    std::unordered_map<std::string, uint64_t> cls_map;

    std::vector<uint64_t> chunks(static_cast<size_t>(gobj.num_ch), 0ULL);
    cli.ReadRaw(gobj.objs_ptr, chunks.data(), static_cast<uint32_t>(chunks.size() * 8U));

    uint64_t class_uclass = 0;
    std::vector<uint8_t> page_buf(4096U, 0U);
    struct Mini { uint64_t vtbl; uint32_t fl; int32_t idx; uint64_t cls; uint32_t nidx; uint32_t nnum; };
    std::vector<uint64_t> objs;
    std::vector<Mini> hdrs(BYTE_MAX_BATCH_OPS);
    std::vector<byte_batch_item> batch;

    for (int32_t ci = 0; ci < gobj.num_ch && cls_map.size() < kWantClasses.size(); ++ci) {
        const uint64_t cp = byte_mem::Client::UntagUserPtr(chunks[static_cast<size_t>(ci)]);
        if (!IsValidPtr(cp)) continue;
        const int32_t in_ch = std::min<int32_t>(
            static_cast<int32_t>(gobj.chunk_sz),
            gobj.num_el - ci * static_cast<int32_t>(gobj.chunk_sz));
        const size_t total_b = static_cast<size_t>(in_ch) * gobj.stride;

        objs.clear();
        for (size_t off = 0; off < total_b; off += 4096U) {
            const uint32_t sz = static_cast<uint32_t>(std::min<size_t>(4096U, total_b - off));
            if (!cli.ReadRaw(cp + off, page_buf.data(), sz)) continue;
            for (size_t k = 0; k + gobj.stride <= sz; k += gobj.stride) {
                uint64_t o = 0; std::memcpy(&o, page_buf.data() + k, 8);
                o = byte_mem::Client::UntagUserPtr(o);
                if (IsValidPtr(o)) objs.push_back(o);
            }
        }

        for (size_t bi = 0; bi < objs.size() && cls_map.size() < kWantClasses.size(); bi += BYTE_MAX_BATCH_OPS) {
            const size_t n = std::min<size_t>(BYTE_MAX_BATCH_OPS, objs.size() - bi);
            batch.clear();
            for (size_t k = 0; k < n; ++k) {
                hdrs[k] = {};
                byte_batch_item it{};
                it.target_addr = objs[bi + k];
                it.user_buf    = reinterpret_cast<uint64_t>(&hdrs[k]);
                it.size        = sizeof(Mini);
                batch.push_back(it);
            }
            if (!cli.BatchRead(batch)) continue;
            for (size_t k = 0; k < n; ++k) {
                if (batch[k].status != 0) continue;
                const uint64_t cls = byte_mem::Client::UntagUserPtr(hdrs[k].cls);
                if (!IsValidPtr(cls)) continue;
                if (class_uclass == 0) {
                    if (ObjName(cli, fn, cls) == "Class") class_uclass = cls;
                    else continue;
                } else if (cls != class_uclass) {
                    continue;
                }
                const std::string nm = fn.Get(cli, hdrs[k].nidx);
                if (kWantClasses.count(nm) && cls_map.find(nm) == cls_map.end()) {
                    cls_map[nm] = objs[bi + k];
                }
            }
        }
    }

    if (cls_map.find("Actor") == cls_map.end()) {
        log.Printf("  [WARN] UClass(Actor) not located in GUObjectArray; skipping reflection lookup.\n");
        return;
    }

    // Calibrate FField layout using verified Actor::RootComponent
    bool calibrated = false;
    const uint64_t cls_actor = cls_map["Actor"];
    for (uint32_t cpo : {0x50U, 0x70U, 0x48U, 0x58U}) {
        uint64_t head = 0;
        if (!cli.Read<uint64_t>(cls_actor + cpo, head) || !IsValidPtr(head)) continue;
        head = byte_mem::Client::UntagUserPtr(head);
        for (uint32_t no : {0x20U, 0x18U, 0x28U}) {
            for (uint32_t mo : {0x28U, 0x20U, 0x30U}) {
                if (no == mo) continue;
                uint64_t cur = head;
                std::set<uint64_t> seen;
                int steps = 0;
                while (IsValidPtr(cur) && steps < 1024 && seen.insert(cur).second) {
                    uint32_t fi = 0;
                    if (!cli.Read<uint32_t>(cur + mo, fi)) break;
                    if (fn.Get(cli, fi) == "RootComponent") {
                        uint8_t pbuf[0x80] = {};
                        if (cli.ReadRaw(cur, pbuf, sizeof(pbuf))) {
                            for (uint32_t oo = 0x30U; oo <= 0x70U; oo += 4U) {
                                uint32_t v = 0; std::memcpy(&v, pbuf + oo, 4);
                                if (v == static_cast<uint32_t>(out.actor_root_comp.val)) {
                                    out.ref_child_props_off = cpo;
                                    out.ref_ff_next_off     = no;
                                    out.ref_ff_name_off     = mo;
                                    out.ref_fp_offset_off   = oo;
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
        log.Printf("  [WARN] FField reflection calibration skipped; keeping verified live offsets.\n");
        return;
    }
    log.Printf("  [REFLECTION CALIBRATED] ChildProps=+0x%X Next=+0x%X Name=+0x%X Offset=+0x%X\n",
               out.ref_child_props_off, out.ref_ff_next_off, out.ref_ff_name_off, out.ref_fp_offset_off);

    auto get_props = [&](const std::string& cls_name) -> std::unordered_map<std::string, uint32_t> {
        std::unordered_map<std::string, uint32_t> m;
        auto it = cls_map.find(cls_name);
        if (it == cls_map.end()) return m;
        uint64_t head = 0;
        if (!cli.Read<uint64_t>(it->second + out.ref_child_props_off, head)) return m;
        uint64_t cur = byte_mem::Client::UntagUserPtr(head);
        std::set<uint64_t> seen;
        int steps = 0;
        while (IsValidPtr(cur) && steps < 1024 && seen.insert(cur).second) {
            uint8_t buf[0x80] = {};
            if (!cli.ReadRaw(cur, buf, sizeof(buf))) break;
            uint32_t fi = 0, poff = 0;
            uint64_t nxt = 0;
            std::memcpy(&fi,   buf + out.ref_ff_name_off,   4);
            std::memcpy(&poff, buf + out.ref_fp_offset_off, 4);
            std::memcpy(&nxt,  buf + out.ref_ff_next_off,   8);
            std::string nm = fn.Get(cli, fi);
            if (!nm.empty() && nm != "None" && poff < 0x10000U) m[nm] = poff;
            cur = byte_mem::Client::UntagUserPtr(nxt);
            steps++;
        }
        return m;
    };

    auto apply = [&](const std::unordered_map<std::string, uint32_t>& pm, const char* prop, FieldVal& dst) {
        auto it = pm.find(prop);
        if (it != pm.end()) { dst.val = it->second; dst.verified = true; }
    };

    const auto gs_p   = get_props("GameStateBase");
    const auto ps_p   = get_props("PlayerState");
    const auto sgps_p = get_props("SGPlayerState");
    const auto sgai_p = get_props("SGAICharacter");

    apply(gs_p,   "PlayerArray",             out.gs_player_array);
    apply(ps_p,   "bIsABot",                 out.ps_bot_flags);
    apply(ps_p,   "PawnPrivate",             out.ps_pawn_private);
    apply(ps_p,   "PlayerNamePrivate",       out.ps_player_name);
    apply(sgps_p, "SGCharacter",             out.sgps_character);
    apply(sgps_p, "TeamIndex",               out.sgps_team_index);
    apply(sgps_p, "ZonePlayerName",          out.sgps_zone_name);
    apply(sgps_p, "DeathType",               out.sgps_death_type);
    apply(sgps_p, "SyncDummyNetItems",       out.sgps_dummy_items);
    apply(sgps_p, "ClientDummyInventoryMgr", out.sgps_dummy_inv_mgr);
    apply(sgps_p, "SyncDummyNetCorpses",     out.sgps_dummy_corpses);
    apply(sgps_p, "ClientDummyCorpseMgr",    out.sgps_dummy_corpse_mgr);
    apply(sgai_p, "AITeamIndex",             out.sgai_team_index);
    apply(sgai_p, "bActive",                 out.sgai_active);
    apply(sgai_p, "AIName",                  out.sgai_name);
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

    std::vector<uint8_t> mbuf(0x1200, 0U);
    for (size_t off = 0; off < mbuf.size(); off += 0x400) cli.ReadRaw(mesh + off, mbuf.data() + off, 0x400);

    for (size_t off = 0x100; off + 0x30 <= 0x380; off += 0x10) {
        float f[12] = {}; std::memcpy(f, mbuf.data() + off, sizeof(f));
        const float qn = f[0]*f[0] + f[1]*f[1] + f[2]*f[2] + f[3]*f[3];
        if (!std::isfinite(qn) || std::fabs(qn - 1.0f) > 0.08f) continue;
        if (std::fabs(f[8] - 1.0f) > 0.3f || std::fabs(f[9] - 1.0f) > 0.3f || std::fabs(f[10] - 1.0f) > 0.3f) continue;
        if (has_ref && std::hypot(f[4] - ref[0], f[5] - ref[1]) > 250.0f) continue;
        out_c2w = { off, true, "USceneComponent::ComponentToWorld (FTransform)" };
        break;
    }

    for (size_t off = 0x6C0; off + 16 <= mbuf.size(); off += 8) {
        uint64_t data = 0; int32_t cnt = 0, mx = 0;
        std::memcpy(&data, mbuf.data() + off, 8);
        std::memcpy(&cnt,  mbuf.data() + off + 8, 4);
        std::memcpy(&mx,   mbuf.data() + off + 12, 4);
        if (!IsValidPtr(data) || cnt < 25 || cnt > 400 || mx < cnt || mx > 1024) continue;
        float b[6 * 12] = {};
        if (!cli.ReadRaw(byte_mem::Client::UntagUserPtr(data), b, sizeof(b))) continue;
        int good = 0;
        for (int k = 0; k < 6; ++k) {
            const float* q = b + k * 12;
            const float qn = q[0]*q[0] + q[1]*q[1] + q[2]*q[2] + q[3]*q[3];
            if (std::isfinite(qn) && std::fabs(qn - 1.0f) < 0.1f &&
                std::fabs(q[8] - 1.0f) < 0.3f && std::fabs(q[9] - 1.0f) < 0.3f && std::fabs(q[10] - 1.0f) < 0.3f) good++;
        }
        if (good >= 4) {
            out_bones = { off, true, "USkinnedMeshComponent::BoneArray (TArray<FTransform>)" };
            break;
        }
    }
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
    std::string dev_path    = "/dev/diag_ipc0";
    std::string pkg_name    = "com.proximabeta.mf.uamo";
    std::string game_ver    = "unknown";
    std::string ver_code    = "0";
    std::string out_hpp;
    std::string out_cpp;
    std::string out_ini;
    std::string out_report;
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

    if (out_hpp.empty() && out_cpp.empty() && out_ini.empty()) {
        out_hpp = "/data/local/tmp/ab_offsets.hpp";
    }

    DiscoveredOffsets out{};
    out.pkg          = pkg_name;
    out.game_version = game_ver;
    out.version_code = ver_code;
    out.timestamp    = CurrentTimestampUtc();

    if (self_test) {
        out.map_name = "SelfTest_Mock";
        if (!out_hpp.empty()) WriteHeaderHpp(out_hpp, out);
        if (!out_cpp.empty()) WriteSourceCpp(out_cpp, out);
        if (!out_ini.empty()) WriteOffsetsIni(out_ini, out);
        std::printf("[SELF-TEST] Emitted requested outputs cleanly.\n");
        return 0;
    }

    DualLog log;
    log.Open(out_report);
    log.Printf("========================================================================\n");
    log.Printf("  BYTE Engineering — Arena Breakout Auto-Offset Updater v1.0 (100%% RO)\n");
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
    AttachElfPtLoadBss(cli, info.page_size, ue4, log);

    std::vector<MemoryRegionBuf> rw_regs;
    for (const auto& seg : ue4.writable_segs) {
        MemoryRegionBuf rb;
        if (ReadRegionPageSafe(cli, seg, info.page_size, rb)) rw_regs.push_back(std::move(rb));
    }
    if (rw_regs.empty()) {
        log.Printf("[ERROR] Zero resident writable .data/.bss pages.\n");
        return 1;
    }

    // 1. Discover FNamePool
    DynamicFNameResolver fnames;
    if (fnames.Discover(cli, rw_regs, ue4.base, ue4.bss_end, out)) {
        log.Printf("[OK] FNamePool     : CurBlock=0x%08llX Blocks=0x%08llX (hdr=%u shift=>>%u stride=%u xor=0x%02X)\n",
                   static_cast<unsigned long long>(out.rva_fname_cur_block.val),
                   static_cast<unsigned long long>(out.rva_fname_blocks.val),
                   out.fname_header_bytes, out.fname_len_shift, out.fname_stride, out.fname_xor_key);
    } else {
        log.Printf("[WARN] FNamePool not discovered dynamically — using fallback.\n");
    }

    // 2. Discover GUObjectArray
    GObjMeta gobj{};
    if (DiscoverGUObjectArray(cli, rw_regs, ue4.base, ue4.bss_end, gobj, out)) {
        log.Printf("[OK] GUObjectArray : RVA=0x%08llX (Num=%d Chunks=%d ChunkSz=%u Stride=%u)\n",
                   static_cast<unsigned long long>(out.rva_guobject_objs.val),
                   gobj.num_el, gobj.num_ch, gobj.chunk_sz, gobj.stride);
    } else {
        log.Printf("[WARN] GUObjectArray not discovered dynamically — using fallback.\n");
    }

    // 3. Discover GWorld + Live Camera / Pawn / RootComp
    uint64_t local_pawn = 0, local_pc = 0;
    uint64_t gworld = DiscoverGWorldAndLiveStruct(cli, fnames, rw_regs, ue4.base, ue4.file_end, ue4.bss_end,
                                                  out, local_pawn, local_pc);
    // Retry .bss snapshot once if GWorld was transiently 0x0 during the first pass!
    if (gworld == 0ULL) {
        log.Printf("[INFO] GWorld .bss slot transiently 0x0 — retrying .bss sweep...\n");
        usleep(120000);
        rw_regs.clear();
        for (const auto& seg : ue4.writable_segs) {
            MemoryRegionBuf rb;
            if (ReadRegionPageSafe(cli, seg, info.page_size, rb)) rw_regs.push_back(std::move(rb));
        }
        gworld = DiscoverGWorldAndLiveStruct(cli, fnames, rw_regs, ue4.base, ue4.file_end, ue4.bss_end,
                                             out, local_pawn, local_pc);
    }

    if (gworld != 0ULL) {
        log.Printf("[OK] GWorld        : RVA=0x%08llX (Map='%s', Level=+0x%llX, Actors=+0x%llX, GI=+0x%llX)\n",
                   static_cast<unsigned long long>(out.rva_gworld.val), out.map_name.c_str(),
                   static_cast<unsigned long long>(out.world_persistent_lvl.val),
                   static_cast<unsigned long long>(out.level_actors.val),
                   static_cast<unsigned long long>(out.world_owning_gi.val));
        log.Printf("[OK] Cam & Pawn    : PC->Pawn=+0x%llX CamMgr=+0x%llX POV=+0x%llX/+0x%llX Root=+0x%llX RelLoc=+0x%llX Mesh=+0x%llX\n",
                   static_cast<unsigned long long>(out.pc_ack_pawn.val),
                   static_cast<unsigned long long>(out.pc_cam_mgr.val),
                   static_cast<unsigned long long>(out.cam_pov_primary.val),
                   static_cast<unsigned long long>(out.cam_pov_fallback.val),
                   static_cast<unsigned long long>(out.actor_root_comp.val),
                   static_cast<unsigned long long>(out.scene_rel_loc.val),
                   static_cast<unsigned long long>(out.char_mesh.val));
    } else {
        log.Printf("[WARN] Live GWorld not found (are you inside Shooting Range or a Raid?).\n");
    }

    // 4. Dynamic Reflection for GameState/PlayerState/SGPlayerState/SGAICharacter
    if (fnames.Ready() && gobj.objs_ptr != 0ULL) {
        ResolveReflectionOffsets(cli, fnames, gobj, out, log);
    }

    // 5. Optional Live Skeleton scan on LocalPawn
    if (local_pawn != 0ULL) {
        DiscoverLiveSkeleton(cli, local_pawn, out, out.mesh_comp_to_world, out.mesh_bone_array);
    }

    // 6. Emit requested C++ Header (.hpp) / Source (.cpp) / Runtime INI
    int emitted = 0;
    if (!out_hpp.empty()) {
        if (WriteHeaderHpp(out_hpp, out)) { log.Printf("[EMITTED HPP] %s\n", out_hpp.c_str()); emitted++; }
        else log.Printf("[ERROR] Failed writing %s\n", out_hpp.c_str());
    }
    if (!out_cpp.empty()) {
        if (WriteSourceCpp(out_cpp, out)) { log.Printf("[EMITTED CPP] %s\n", out_cpp.c_str()); emitted++; }
        else log.Printf("[ERROR] Failed writing %s\n", out_cpp.c_str());
    }
    if (!out_ini.empty()) {
        if (WriteOffsetsIni(out_ini, out)) { log.Printf("[EMITTED INI] %s\n", out_ini.c_str()); emitted++; }
        else log.Printf("[ERROR] Failed writing %s\n", out_ini.c_str());
    }

    log.Printf("========================================================================\n");
    log.Printf("  Auto-Update Complete (%d file(s) generated) — BYTE Engineering\n", emitted);
    log.Printf("========================================================================\n");
    return (emitted > 0) ? 0 : 1;
}
