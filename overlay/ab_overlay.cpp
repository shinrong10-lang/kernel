// Arena Breakout Global (UE4) Stage 3.33 External Display Host Module (Layer 1 + Layer 2 + Layer 4 Cloaked)
// 100% STRICTLY READ-ONLY (Zero memory writes, zero .text patches, zero touch injection)
// Shares DisplayCompositorHost.java + StudioFonts + StudioUI (EGL + GLES3 + Dear ImGui)

#include <EGL/egl.h>
#include <GLES3/gl3.h>
#include <android/native_window.h>
#include <android/native_window_jni.h>
#include <jni.h>

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/input.h>
#include <poll.h>
#include <signal.h>
#include <sys/ioctl.h>
#include <sys/prctl.h>
#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cfloat>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <fstream>
#include <functional>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "imgui.h"
#include "imgui_impl_opengl3.h"

#include "StudioFonts.h"
#include "byte_mem_client.hpp"
#include "ab_offsets.hpp"

namespace {

static constexpr float kPi = 3.14159265358979323846f;
static constexpr float kDeg2Rad = kPi / 180.0f;
static constexpr int kConfigVersion = 137;
static inline std::string PathRuntimeOffsets() { return DC_STR("/data/local/tmp/.dc_a_off.dat"); }
static inline std::string PathDebugDump()      { return DC_STR("/data/local/tmp/.dc_a_diag.txt"); }
static inline std::string PathConfigFile()     { return DC_STR("/data/local/tmp/.dc_a_prefs.dat"); }

enum StudioThemeId {
    THEME_FRIEREN_DAWN = 0,
    THEME_FRIEREN_SKY = 1,
    THEME_FRIEREN_NIGHT = 2,
    THEME_CHRONICLE_AMBER = 3,
    THEME_WINTER_SNOW = 4,
    THEME_EMERALD_GLADE = 5,
    THEME_WHITE_SKY = 6,
    THEME_SAKURA = 7,
    THEME_COUNT = 8
};

enum ActorKind : uint8_t {
    ACTOR_CHARACTER = 0, // Alive PMC / Boss / Scav / AI PMC
    ACTOR_CONTAINER = 1, // Loot Crate / Safe / Corpse / DeathBox
    ACTOR_LOOT_ITEM = 2, // True Loose Ground Gear / Weapon / Item
    ACTOR_THROWABLE = 3  // Grenade / Smoke / Flash Projectile
};

enum ActorRole : uint8_t {
    ROLE_PMC    = 0, // Real Player PMC (Crimson/Red)
    ROLE_BOSS   = 1, // Boss / SafeKeeper (Gold)
    ROLE_AI_PMC = 2, // AI PMC Bot (Orange)
    ROLE_SCAV   = 3  // Scav / Guard (Cyan)
};

enum LootRarity : uint8_t {
    RARITY_WHITE  = 0, // Common / Junk (Food, Paper, Fridge, Low Loot)
    RARITY_BLUE   = 1, // Uncommon / Utility (Sport Bags, Tool Boxes, Jackets, Trunks, Scav Box, Corpse)
    RARITY_PURPLE = 2, // Rare / Tactical (Weapon Cases, Med Crates, Briefcases, PCs, Cash Reg, Armor, Portable Jack)
    RARITY_GOLD   = 3  // Mythic / High Value (Safes, Airdrops, Contraband, Special Drops, Keys, PMC Box, Red/Gold)
};

enum LootCategory : uint8_t {
    LCAT_SAFE_HIGH  = 0, // Safes, Airdrops, Keys, Contraband, Special Drops
    LCAT_WEAPON_TAC = 1, // Weapon Cases, Med Crates, Grenade Boxes, Ammo/Med Boxes
    LCAT_PC_CASH    = 2, // PCs, Briefcases, Cash Registers
    LCAT_BAGS_TOOLS = 3, // Sport Bags, Jackets, Tool Boxes, Trunks, Drawers
    LCAT_CORPSES    = 4, // Corpses, PMC Boxes, Scav Boxes
    LCAT_GROUND     = 5  // Loose Ground / Desk Items (SGInventory + SyncDummyNetItems)
};

// Runtime offset table initialized from ab_offsets.hpp and optionally overridden by /data/local/tmp/ab_offsets.ini
struct RuntimeOffsets {
    uint64_t rva_fname_cur_block   = ab::kRvaFNamePoolCurBlock;
    uint64_t rva_fname_blocks      = ab::kRvaFNamePoolBlocks;
    uint64_t rva_guobject_objs     = ab::kRvaGUObjectArrayObjs;
    uint64_t rva_gworld            = ab::kRvaGWorld;
    uint32_t fname_header_bytes    = ab::kFNameHeaderBytes;
    uint32_t fname_len_shift       = ab::kFNameLenShift;
    uint32_t fname_stride          = ab::kFNameStride;
    uint8_t  fname_xor_key         = ab::kFNameXorKey;
    uint32_t uobj_chunk_size       = ab::kUObjectChunkSize;
    uint32_t uobj_item_stride      = ab::kUObjectItemStride;
    uint64_t uobj_class_private    = ab::kUObjectClassPrivate;
    uint64_t uobj_name_private     = ab::kUObjectNamePrivate;
    uint64_t uobj_outer_private    = ab::kUObjectOuterPrivate;
    uint64_t ref_super_off         = 0x40ULL;
    uint64_t ref_child_props_off   = 0x50ULL;
    uint32_t ref_ff_class_off      = 0x08U;
    uint32_t ref_ff_next_off       = 0x20U;
    uint32_t ref_ff_name_off       = 0x28U;
    uint32_t ref_fp_offset_off     = 0x4CU;
    uint32_t ref_fp_bool_mask_off  = 0x7AU;
    uint64_t world_persistent_lvl  = ab::kWorldPersistentLevel;
    uint64_t world_levels          = ab::kWorldLevels;
    uint64_t world_game_state      = ab::kWorldGameState;
    uint64_t world_owning_gi       = ab::kWorldOwningGameInst;
    uint64_t level_actors          = ab::kLevelActorsArray;
    uint64_t gi_local_players      = ab::kGameInstLocalPlayers;
    uint64_t lp_player_controller  = ab::kLocalPlayerController;
    uint64_t pc_ack_pawn           = ab::kControllerAckPawn;
    uint64_t pc_cam_mgr            = ab::kControllerCamManager;
    uint64_t cam_pov_primary       = ab::kCamMgrPovPrimary;
    uint64_t cam_pov_fallback      = ab::kCamMgrPovFallback;
    uint64_t actor_owner           = ab::kActorOwner;
    uint64_t actor_root_comp       = ab::kActorRootComponent;
    uint64_t scene_attach_parent   = ab::kSceneAttachParent;
    uint64_t scene_rel_loc         = ab::kSceneRelLocation;
    uint64_t scene_rel_rot         = ab::kSceneRelRotation;
    uint64_t char_mesh             = ab::kCharacterMesh;
    uint64_t mesh_skel_asset       = ab::kMeshSkeletalMesh;
    uint64_t mesh_comp_to_world    = ab::kMeshComponentToWorld;
    uint64_t mesh_bone_array       = ab::kMeshBoneArray;
    uint64_t gs_player_array       = ab::kGameStatePlayerArray;
    uint64_t ps_bot_flags          = ab::kPlayerStateBotFlags;
    uint8_t  ps_bot_mask           = ab::kPlayerStateBotMask;
    uint64_t ps_pawn_private       = ab::kPlayerStatePawn;
    uint64_t ps_player_name        = ab::kPlayerStateName;
    uint64_t sgps_character        = ab::kSGPSCharacter;
    uint64_t sgps_team_index       = ab::kSGPSTeamIndex;
    uint64_t sgps_zone_name        = ab::kSGPSZonePlayerName;
    uint64_t sgps_death_type       = ab::kSGPSDeathType;
    uint64_t sgps_dummy_items      = ab::kSGPSDummyNetItems;
    uint64_t sgps_dummy_inv_mgr    = ab::kSGPSDummyInvMgr;
    uint64_t sgps_dummy_corpses    = ab::kSGPSDummyNetCorpses;
    uint64_t sgai_squad_type       = ab::kSGAISquadType;
    uint64_t sgai_team_index       = ab::kSGAITeamIndex;
    uint64_t sgai_active           = ab::kSGAIActive;
    uint64_t sgai_safe_keeper      = ab::kSGAISafeKeeper;
    uint64_t sgai_name             = ab::kSGAIName;
    uint64_t corpse_ready_loot     = ab::kCorpseReadyForLoot;
    uint64_t sgchar_corpse_comp    = (ab::kSGCharCorpseComp != 0ULL) ? ab::kSGCharCorpseComp : 0x25F8ULL;
    uint64_t sgchar_is_dead        = ab::kSGCharIsDead;
    uint8_t  sgchar_is_dead_mask   = ab::kSGCharIsDeadMask;
    bool     loaded_ini            = false;
};

struct Ue4DynamicLayout {
    uint32_t uobj_chunk_size     = ab::kUObjectChunkSize;
    uint32_t uobj_item_stride    = ab::kUObjectItemStride;
    uint64_t uobj_cls            = ab::kUObjectClassPrivate;
    uint64_t uobj_name           = ab::kUObjectNamePrivate;
    uint64_t uobj_outer          = ab::kUObjectOuterPrivate;
    uint64_t ref_super           = 0x40ULL;
    uint64_t ref_child_props     = 0x50ULL;
    uint32_t ref_ff_class        = 0x08U;
    uint32_t ref_ff_next         = 0x20U;
    uint32_t ref_ff_name         = 0x28U;
    uint32_t ref_fp_offset       = 0x4CU;
    uint32_t ref_fp_bool_mask    = 0x7AU;
};
static Ue4DynamicLayout g_rt_layout{};

static void SyncDynamicLayout(const RuntimeOffsets& ro) {
    g_rt_layout.uobj_chunk_size  = (ro.uobj_chunk_size >= 4096U && ro.uobj_chunk_size <= 262144U) ? ro.uobj_chunk_size : ab::kUObjectChunkSize;
    g_rt_layout.uobj_item_stride = (ro.uobj_item_stride >= 16U && ro.uobj_item_stride <= 64U) ? ro.uobj_item_stride : ab::kUObjectItemStride;
    g_rt_layout.uobj_cls         = (ro.uobj_class_private >= 0x08ULL && ro.uobj_class_private <= 0x40ULL) ? ro.uobj_class_private : ab::kUObjectClassPrivate;
    g_rt_layout.uobj_name        = (ro.uobj_name_private >= 0x08ULL && ro.uobj_name_private <= 0x40ULL) ? ro.uobj_name_private : ab::kUObjectNamePrivate;
    g_rt_layout.uobj_outer       = (ro.uobj_outer_private >= 0x08ULL && ro.uobj_outer_private <= 0x48ULL) ? ro.uobj_outer_private : ab::kUObjectOuterPrivate;
    g_rt_layout.ref_super        = (ro.ref_super_off >= 0x20ULL && ro.ref_super_off <= 0x80ULL) ? ro.ref_super_off : 0x40ULL;
    g_rt_layout.ref_child_props  = (ro.ref_child_props_off >= 0x30ULL && ro.ref_child_props_off <= 0x90ULL) ? ro.ref_child_props_off : 0x50ULL;
    g_rt_layout.ref_ff_class     = (ro.ref_ff_class_off <= 0x40U) ? ro.ref_ff_class_off : 0x08U;
    g_rt_layout.ref_ff_next      = (ro.ref_ff_next_off <= 0x50U) ? ro.ref_ff_next_off : 0x20U;
    g_rt_layout.ref_ff_name      = (ro.ref_ff_name_off <= 0x50U) ? ro.ref_ff_name_off : 0x28U;
    g_rt_layout.ref_fp_offset    = (ro.ref_fp_offset_off <= 0x70U) ? ro.ref_fp_offset_off : 0x4CU;
    g_rt_layout.ref_fp_bool_mask = (ro.ref_fp_bool_mask_off <= 0x86U) ? ro.ref_fp_bool_mask_off : 0x7AU;
}

static RuntimeOffsets LoadRuntimeOffsets() {
    RuntimeOffsets o{};
    const std::string p_ini = PathRuntimeOffsets();
    std::ifstream ifs(p_ini);
    if (!ifs.is_open()) return o;
    std::vector<std::pair<std::string, std::string>> kvs;
    std::string line;
    int upd_ver = 0;
    while (std::getline(ifs, line)) {
        if (line.empty() || line[0] == '#' || line[0] == ';') continue;
        const size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        std::string k = line.substr(0, eq);
        std::string v = line.substr(eq + 1);
        while (!v.empty() && (v.back() == '\r' || v.back() == '\n' || v.back() == ' ')) v.pop_back();
        if (k == "updater_ver") upd_ver = std::atoi(v.c_str());
        kvs.emplace_back(std::move(k), std::move(v));
    }
    // Reject stale v1.0 INIs (had kCharacterMesh=0x2D0 / kCamMgrPovPrimary=0x2590)
    if (upd_ver < 12) return o;
    int applied = 0;
    for (const auto& kv : kvs) {
        const std::string& k = kv.first;
        const uint64_t uv = std::strtoull(kv.second.c_str(), nullptr, 0);
        if (k == "kRvaFNamePoolCurBlock" && uv) { o.rva_fname_cur_block = uv; applied++; }
        else if (k == "kRvaFNamePoolBlocks" && uv) { o.rva_fname_blocks = uv; applied++; }
        else if (k == "kRvaGUObjectArrayObjs" && uv) { o.rva_guobject_objs = uv; applied++; }
        else if (k == "kRvaGWorld" && uv) { o.rva_gworld = uv; applied++; }
        else if (k == "kFNameHeaderBytes" && uv) { o.fname_header_bytes = static_cast<uint32_t>(uv); }
        else if (k == "kFNameLenShift" && uv) { o.fname_len_shift = static_cast<uint32_t>(uv); }
        else if (k == "kFNameStride" && uv) { o.fname_stride = static_cast<uint32_t>(uv); }
        else if (k == "kFNameXorKey") { o.fname_xor_key = static_cast<uint8_t>(uv); }
        else if (k == "kUObjectChunkSize" && uv >= 4096ULL && uv <= 262144ULL) { o.uobj_chunk_size = static_cast<uint32_t>(uv); }
        else if (k == "kUObjectItemStride" && uv >= 16ULL && uv <= 64ULL) { o.uobj_item_stride = static_cast<uint32_t>(uv); }
        else if (k == "kUObjectClassPrivate" && uv >= 0x08ULL && uv <= 0x40ULL) { o.uobj_class_private = uv; }
        else if (k == "kUObjectNamePrivate" && uv >= 0x08ULL && uv <= 0x40ULL) { o.uobj_name_private = uv; }
        else if (k == "kUObjectOuterPrivate" && uv >= 0x08ULL && uv <= 0x48ULL) { o.uobj_outer_private = uv; }
        else if (k == "kUStructSuperStruct" && uv >= 0x20ULL && uv <= 0x80ULL) { o.ref_super_off = uv; }
        else if (k == "kUStructChildProperties" && uv >= 0x30ULL && uv <= 0x90ULL) { o.ref_child_props_off = uv; }
        else if (k == "kFFieldClass" && uv <= 0x40ULL) { o.ref_ff_class_off = static_cast<uint32_t>(uv); }
        else if (k == "kFFieldNext" && uv <= 0x50ULL) { o.ref_ff_next_off = static_cast<uint32_t>(uv); }
        else if (k == "kFFieldName" && uv <= 0x50ULL) { o.ref_ff_name_off = static_cast<uint32_t>(uv); }
        else if (k == "kFPropOffset" && uv <= 0x70ULL) { o.ref_fp_offset_off = static_cast<uint32_t>(uv); }
        else if (k == "kFBoolByteMask" && uv <= 0x86ULL) { o.ref_fp_bool_mask_off = static_cast<uint32_t>(uv); }
        else if (k == "kWorldPersistentLevel" && uv) { o.world_persistent_lvl = uv; }
        else if (k == "kWorldLevels" && uv) { o.world_levels = uv; }
        else if (k == "kWorldGameState" && uv) { o.world_game_state = uv; }
        else if (k == "kWorldOwningGameInst" && uv) { o.world_owning_gi = uv; }
        else if (k == "kLevelActorsArray" && uv) { o.level_actors = uv; }
        else if (k == "kGameInstLocalPlayers" && uv) { o.gi_local_players = uv; }
        else if (k == "kLocalPlayerController" && uv) { o.lp_player_controller = uv; }
        else if (k == "kControllerAckPawn" && uv) { o.pc_ack_pawn = uv; }
        else if (k == "kControllerCamManager" && uv) { o.pc_cam_mgr = uv; }
        else if (k == "kCamMgrPovPrimary" && uv) { o.cam_pov_primary = uv; }
        else if (k == "kCamMgrPovFallback" && uv) { o.cam_pov_fallback = uv; }
        else if (k == "kActorOwner" && uv) { o.actor_owner = uv; }
        else if (k == "kActorRootComponent" && uv) { o.actor_root_comp = uv; }
        else if (k == "kSceneAttachParent" && uv) { o.scene_attach_parent = uv; }
        else if (k == "kSceneRelLocation" && uv) { o.scene_rel_loc = uv; }
        else if (k == "kSceneRelRotation" && uv) { o.scene_rel_rot = uv; }
        else if (k == "kCharacterMesh" && uv) { o.char_mesh = uv; }
        else if (k == "kMeshSkeletalMesh" && uv) { o.mesh_skel_asset = uv; }
        else if (k == "kMeshComponentToWorld" && uv) { o.mesh_comp_to_world = uv; }
        else if (k == "kMeshBoneArray" && uv) { o.mesh_bone_array = uv; }
        else if (k == "kGameStatePlayerArray" && uv) { o.gs_player_array = uv; }
        else if (k == "kPlayerStateBotFlags" && uv) { o.ps_bot_flags = uv; }
        else if (k == "kPlayerStateBotMask" && uv) { o.ps_bot_mask = static_cast<uint8_t>(uv); }
        else if (k == "kPlayerStatePawn" && uv) { o.ps_pawn_private = uv; }
        else if (k == "kPlayerStateName" && uv) { o.ps_player_name = uv; }
        else if (k == "kSGPSCharacter" && uv) { o.sgps_character = uv; }
        else if (k == "kSGPSTeamIndex" && uv) { o.sgps_team_index = uv; }
        else if (k == "kSGPSZonePlayerName" && uv) { o.sgps_zone_name = uv; }
        else if (k == "kSGPSDeathType" && uv) { o.sgps_death_type = uv; }
        else if (k == "kSGPSDummyNetItems" && uv) { o.sgps_dummy_items = uv; }
        else if (k == "kSGPSDummyInvMgr" && uv) { o.sgps_dummy_inv_mgr = uv; }
        else if (k == "kSGPSDummyNetCorpses" && uv) { o.sgps_dummy_corpses = uv; }
        else if (k == "kSGAISquadType" && uv) { o.sgai_squad_type = uv; }
        else if (k == "kSGAITeamIndex" && uv) { o.sgai_team_index = uv; }
        else if (k == "kSGAIActive" && uv) { o.sgai_active = uv; }
        else if (k == "kSGAISafeKeeper" && uv) { o.sgai_safe_keeper = uv; }
        else if (k == "kSGAIName" && uv) { o.sgai_name = uv; }
        else if (k == "kCorpseReadyForLoot" && uv) { o.corpse_ready_loot = uv; }
        else if (k == "kSGCharCorpseComp" && uv) { o.sgchar_corpse_comp = uv; }
        else if (k == "kSGCharIsDead" && uv) { o.sgchar_is_dead = uv; }
        else if (k == "kSGCharIsDeadMask" && uv) { o.sgchar_is_dead_mask = static_cast<uint8_t>(uv); }
    }
    if (o.char_mesh < 0x300ULL) o.char_mesh = ab::kCharacterMesh;
    if (o.cam_pov_primary > 0x2400ULL) o.cam_pov_primary = ab::kCamMgrPovPrimary;
    o.loaded_ini = (applied >= 3);
    SyncDynamicLayout(o);
    return o;
}

// Clean All-OFF defaults (menu closed on boot until user taps the Dynamic Island pill)
struct OverlayConfig {
    bool menu_open = false;
    int active_page = 0; // 0=Home, 1=Players, 2=Loot, 3=Radar, 4=Settings
    int theme_id = THEME_WHITE_SKY; // Clean Light Frosted Glass default (7 Dark Glass themes in Settings!)
    float ui_alpha = 0.96f;
    bool show_touch_dot = false;
    bool streamproof = true; // Layer 1 Stealth: ON by default
    int pill_mode = 0; // 0=Full, 1=Stealth Dot, 2=Ghost Zone
    int touch_rot_override = -1; // -1=Auto, 0..3

    // Players / Characters ESP (100% Read-Only)
    bool esp_enabled = false; // Strict All-OFF on boot (enable in Visuals or tap a Home preset)
    bool esp_box = false;
    int esp_box_style = 0; // 0=Corner, 1=Full Box, 2=3D Box
    bool esp_skeleton = false;       // Real UE4 3D Skeleton (auto-calibrated BoneArray + FinalRefBoneInfo)
    float skel_thick = 1.6f;
    bool esp_filled_box = false;
    bool esp_line = false;
    int esp_line_target = 0; // 0=Top, 1=Center, 2=Bottom
    bool esp_name = false;
    bool esp_show_ai_names = false; // OFF by default: guards show clean 'SCAV' instead of random AIName!
    bool esp_hide_ai = false;       // Hide Scavs/Guards, show Real PMCs + Bosses only
    bool esp_distance = false;
    bool esp_count = false;
    bool esp_alert = false;
    bool esp_threat_warn = false;
    float threat_dist_m = 30.0f;
    float player_max_dist = 280.0f;
    int w2s_aspect_mode = 2; // 0=Auto, 1=MaintainXFOV, 2=YFOV 16:9 (Verified pixel-perfect on AB Global!)
    bool crosshair_fov = false;
    int crosshair_type = 0; // 0=Circle, 1=Plus, 2=Ekis
    float fov_radius = 150.0f;

    // Loot / Container / Throwable ESP (100% Read-Only, Rarity & Category Picker)
    bool loot_containers = false;
    bool loot_corpses = false;        // Show lootable dead bodies as Corpse tag (never red hostile!)
    bool loot_items = false;         // Real Ground & Desk Loot (PersistentLevel + SyncDummyNetItems)
    bool loot_show_spawn_spots = false; // OFF by default: hides empty LootLoose_* map spawn markers!
    bool loot_throwables = false;
    // Rarity filter ("what rarity to show")
    bool loot_rarity_gold   = true;  // Red / Gold (Safes, Airdrops, Contraband, Keys, High Loot)
    bool loot_rarity_purple = true;  // Purple (Weapon Cases, PCs, Briefcases, Cash Reg, Rare Desk Items)
    bool loot_rarity_blue   = true;  // Blue (Sport Bags, Tool Boxes, Jackets, Trunks, Corpses)
    bool loot_rarity_white  = true;  // White / Gray (Real Bolts, Tape, Fuse, Canned Food — toggle OFF for Purple/Gold only!)
    // Container category picker ("what to open")
    bool loot_cat_safes     = true;  // Safes, Airdrops, Special Drops
    bool loot_cat_crates    = true;  // Weapon Cases, Med Crates, Grenade / Ammo Boxes
    bool loot_cat_pc_cash   = true;  // PCs, Briefcases, Cash Registers
    bool loot_cat_bags      = true;  // Sport Bags, Jackets, Tool Boxes, Trunks, Drawers
    bool loot_hide_ads      = true;  // Auto-hide loot in ADS + fade near crosshair
    float loot_max_dist     = 40.0f; // Clean 40m default (adjustable 10m..120m)
    float loot_max_shown    = 18.0f; // Cap screen loot labels to closest N (4..40)
    float loot_text_size    = 14.0f; // Crisp readable mobile loot label size (11..20 px)

    // Draggable 2D Circular Mini-Radar
    bool radar_enabled = false;
    bool radar_rotate = true;
    bool radar_show_loot = false;
    float radar_range = 140.0f;
    float radar_size = 185.0f;

    // System Stretch Screen (wm size — zero game writes, auto-resets)
    bool stretch_enabled = false;
    int stretch_preset = 0; // 0=16:10, 1=4:3, 2=iPad
};

static constexpr int kMaxSkelSegs = 16;
struct BoneSeg3D {
    byte_mem::Vec3 a{};
    byte_mem::Vec3 b{};
};

struct ActorSnap {
    uint64_t actor = 0;
    ActorKind kind = ACTOR_CHARACTER;
    ActorRole role = ROLE_SCAV;
    LootRarity rarity = RARITY_BLUE;
    LootCategory category = LCAT_GROUND;
    uint8_t loot_prio = 2; // 4=Weapon/Safe, 3=Container/Gold, 2=Item, 1=GunAttachment
    bool pos_verified = false; // true when pos came from live Root+0x320 or active RemotePlayerHold
    bool occluded_hold = false; // true when velocity-tracked behind cover (Hid=1) for >0.6s
    bool still_stale   = false; // true when pos+yaw+vel+hands motionless >3.0s on decoyed remote PMC
    byte_mem::Vec3 vel{}; // live cm/s for 0ms render-time micro-extrapolation
    std::string label;
    byte_mem::Vec3 pos{}; // UE4 world cm (X, Y, Z)
    float dist_m = 0.0f;
    bool has_head_bone = false;
    byte_mem::Vec3 head_pos{};
    bool has_foot_bone = false;
    byte_mem::Vec3 foot_pos{};
    int bone_seg_count = 0;
    BoneSeg3D bone_segs[kMaxSkelSegs]{};
};

struct Ue4Camera {
    bool valid = false;
    byte_mem::Vec3 loc{}; // cm
    float pitch = 0.0f;
    float yaw = 0.0f;
    float roll = 0.0f;
    float fov = 75.0f;
    uint8_t aspect_constraint = 1; // 0=MaintainYFOV, 1=MaintainXFOV, 2=MajorAxisFOV
    byte_mem::Vec3 fwd{ 1.0f, 0.0f, 0.0f };
    byte_mem::Vec3 right{ 0.0f, 1.0f, 0.0f };
    byte_mem::Vec3 up{ 0.0f, 0.0f, 1.0f };
};

struct WorldSnapshot {
    int32_t pid = -1;
    uint64_t ue4_base = 0;
    uint64_t gworld = 0;
    uint64_t local_pawn = 0;
    uint32_t root_loc_off = static_cast<uint32_t>(ab::kSceneRelLocation);
    std::string map_name = "WAIT";
    std::string gw_diag = "WAIT";
    std::string skel_diag = "SCAN";
    Ue4Camera cam{};
    bool has_local_pos = false;
    byte_mem::Vec3 local_pos{};
    std::chrono::steady_clock::time_point snap_tp{};
    int total_actors = 0;
    int level_count = 0;
    int count_chars = 0;
    int count_pmcs = 0;
    int count_dead_filtered = 0;
    int count_containers = 0;
    int count_items = 0;
    int count_throwables = 0;
    uint64_t fast_catch_hits = 0;
    int fast_catch_targets = 0;
    std::vector<ActorSnap> entities;
};

struct TouchEvent {
    float x = 0.0f;
    float y = 0.0f;
    bool down = false;
};

struct TouchScrollState {
    bool active = false;
    bool dragging = false;
    bool suppress_clicks = false;
    bool slider_locked = false;
    ImVec2 start_pos{0, 0};
    ImVec2 last_pos{0, 0};
    float velocity = 0.0f;
    int last_page = -1;
};

struct EngineState {
    std::atomic<bool> running{false};
    std::atomic<bool> exit_requested{false};
    std::atomic<bool> streamproof_flag{true};
    std::atomic<int> screen_w{2712};
    std::atomic<int> screen_h{1220};
    std::atomic<int> display_rot{1};
    std::atomic<int> touch_rot_override{-1};
    std::atomic<bool> touch_dirty{false};
    std::atomic<bool> cfg_dirty{true};
    // Lock-free shared camera target so RenderThreadMain reads live 0ms POV right before drawing!
    std::atomic<int32_t>  live_pid{0};
    std::atomic<uint64_t> live_cam_mgr{0};
    std::atomic<uint64_t> live_cam_pov_primary{ab::kCamMgrPovPrimary};
    std::atomic<uint64_t> live_cam_pov_fallback{ab::kCamMgrPovFallback};
    std::atomic<uint8_t>  live_cam_aspect{1};

    std::string dev_path;

    std::mutex win_mtx;
    ANativeWindow* active_win = nullptr;
    ANativeWindow* pending_win = nullptr;
    bool has_pending_win = false;

    std::mutex cfg_mtx;
    OverlayConfig cfg;

    std::mutex snap_mtx;
    WorldSnapshot snap;

    std::mutex touch_mtx;
    std::vector<TouchEvent> touch_queue;
    std::string touch_dev_name = "scanning...";
    bool touch_active = false;
    float last_touch_x = 0.0f;
    float last_touch_y = 0.0f;

    std::mutex toast_mtx;
    std::string toast_msg;
    std::chrono::steady_clock::time_point toast_until{};
    std::atomic<pid_t> record_pid{-1};
    std::string record_path;

    // GPU Composite Screenshot handshake (matches DisplayCompositorHost.java 1:1)
    std::atomic<bool> shot_requested{false};
    std::mutex shot_mtx;
    bool shot_ready = false;
    int shot_w = 0;
    int shot_h = 0;
    bool shot_include_overlay = true;
    std::vector<uint8_t> shot_rgba;

    // Layer 4 shared fd & one-shot kernel handshake seal
    std::atomic<int>  shared_drv_fd{-1};
    std::atomic<bool> seal_hook_req{false};
    std::atomic<bool> hook_sealed{false};
    std::atomic<bool> hook_sealable{false};

    // Stretch screen tracker
    std::atomic<bool> dump_debug_req{false};
    std::atomic<bool> reload_ini_req{false};
    std::atomic<bool> stretch_applied{false};
    int applied_stretch_preset = -1;
    int phys_disp_w = 0;
    int phys_disp_h = 0;

    ImFont* body_font = nullptr;
    ImFont* title_font = nullptr;
    TouchScrollState scroll_l{};
    TouchScrollState scroll_r{};

    std::thread render_thread;
    std::thread reader_thread;
    std::thread touch_thread;
};

static EngineState g_eng;

static void SetToast(const std::string& msg, int duration_ms = 2400) {
    std::lock_guard<std::mutex> lk(g_eng.toast_mtx);
    g_eng.toast_msg = msg;
    g_eng.toast_until = std::chrono::steady_clock::now() + std::chrono::milliseconds(duration_ms);
}

static inline bool TestBit(const uint8_t* bits, int bit) {
    return (bits[bit / 8] & (1u << (bit % 8))) != 0;
}

static inline bool IsValidPtr(uint64_t raw) {
    const uint64_t u = byte_mem::Client::UntagUserPtr(raw);
    return u >= 0x10000000ULL && u < 0x0001000000000000ULL && (u & 0x7ULL) == 0ULL;
}

// =========================================================================
// Config Persistence
// =========================================================================
static void SaveConfigToFile(const OverlayConfig& c) {
    const std::string p_cfg = PathConfigFile();
    FILE* f = std::fopen(p_cfg.c_str(), "w");
    if (!f) { SetToast("Save failed"); return; }
    std::fprintf(f, "cfg_ver=%d\n", kConfigVersion);
    std::fprintf(f, "theme_id=%d\n", c.theme_id);
    std::fprintf(f, "ui_alpha=%.3f\n", c.ui_alpha);
    std::fprintf(f, "protected_layer=%d\n", c.streamproof ? 1 : 0);
    std::fprintf(f, "pill_mode=%d\n", c.pill_mode);
    std::fprintf(f, "touch_rot=%d\n", c.touch_rot_override);
    std::fprintf(f, "esp_enabled=%d\n", c.esp_enabled ? 1 : 0);
    std::fprintf(f, "esp_box=%d\n", c.esp_box ? 1 : 0);
    std::fprintf(f, "esp_box_style=%d\n", c.esp_box_style);
    std::fprintf(f, "esp_skeleton=%d\n", c.esp_skeleton ? 1 : 0);
    std::fprintf(f, "skel_thick=%.2f\n", c.skel_thick);
    std::fprintf(f, "esp_filled_box=%d\n", c.esp_filled_box ? 1 : 0);
    std::fprintf(f, "esp_line=%d\n", c.esp_line ? 1 : 0);
    std::fprintf(f, "esp_line_target=%d\n", c.esp_line_target);
    std::fprintf(f, "esp_name=%d\n", c.esp_name ? 1 : 0);
    std::fprintf(f, "esp_show_ai_names=%d\n", c.esp_show_ai_names ? 1 : 0);
    std::fprintf(f, "esp_hide_ai=%d\n", c.esp_hide_ai ? 1 : 0);
    std::fprintf(f, "esp_distance=%d\n", c.esp_distance ? 1 : 0);
    std::fprintf(f, "esp_count=%d\n", c.esp_count ? 1 : 0);
    std::fprintf(f, "esp_alert=%d\n", c.esp_alert ? 1 : 0);
    std::fprintf(f, "esp_threat_warn=%d\n", c.esp_threat_warn ? 1 : 0);
    std::fprintf(f, "threat_dist_m=%.1f\n", c.threat_dist_m);
    std::fprintf(f, "player_max_dist=%.1f\n", c.player_max_dist);
    std::fprintf(f, "w2s_aspect_mode=%d\n", c.w2s_aspect_mode);
    std::fprintf(f, "crosshair_fov=%d\n", c.crosshair_fov ? 1 : 0);
    std::fprintf(f, "crosshair_type=%d\n", c.crosshair_type);
    std::fprintf(f, "fov_radius=%.1f\n", c.fov_radius);
    std::fprintf(f, "loot_containers=%d\n", c.loot_containers ? 1 : 0);
    std::fprintf(f, "loot_corpses=%d\n", c.loot_corpses ? 1 : 0);
    std::fprintf(f, "loot_items=%d\n", c.loot_items ? 1 : 0);
    std::fprintf(f, "loot_show_spawn_spots=%d\n", c.loot_show_spawn_spots ? 1 : 0);
    std::fprintf(f, "loot_throwables=%d\n", c.loot_throwables ? 1 : 0);
    std::fprintf(f, "loot_rarity_gold=%d\n", c.loot_rarity_gold ? 1 : 0);
    std::fprintf(f, "loot_rarity_purple=%d\n", c.loot_rarity_purple ? 1 : 0);
    std::fprintf(f, "loot_rarity_blue=%d\n", c.loot_rarity_blue ? 1 : 0);
    std::fprintf(f, "loot_rarity_white=%d\n", c.loot_rarity_white ? 1 : 0);
    std::fprintf(f, "loot_cat_safes=%d\n", c.loot_cat_safes ? 1 : 0);
    std::fprintf(f, "loot_cat_crates=%d\n", c.loot_cat_crates ? 1 : 0);
    std::fprintf(f, "loot_cat_pc_cash=%d\n", c.loot_cat_pc_cash ? 1 : 0);
    std::fprintf(f, "loot_cat_bags=%d\n", c.loot_cat_bags ? 1 : 0);
    std::fprintf(f, "loot_hide_ads=%d\n", c.loot_hide_ads ? 1 : 0);
    std::fprintf(f, "loot_max_dist=%.1f\n", c.loot_max_dist);
    std::fprintf(f, "loot_max_shown=%.0f\n", c.loot_max_shown);
    std::fprintf(f, "loot_text_size=%.1f\n", c.loot_text_size);
    std::fprintf(f, "radar_enabled=%d\n", c.radar_enabled ? 1 : 0);
    std::fprintf(f, "radar_rotate=%d\n", c.radar_rotate ? 1 : 0);
    std::fprintf(f, "radar_show_loot=%d\n", c.radar_show_loot ? 1 : 0);
    std::fprintf(f, "radar_range=%.1f\n", c.radar_range);
    std::fprintf(f, "radar_size=%.1f\n", c.radar_size);
    std::fprintf(f, "stretch_preset=%d\n", c.stretch_preset);
    std::fclose(f);
    SetToast("Config saved");
}

static void LoadConfigFromFile(OverlayConfig& c) {
    const std::string p_cfg = PathConfigFile();
    std::ifstream ifs(p_cfg);
    if (!ifs.is_open()) return;
    std::vector<std::pair<std::string, std::string>> kvs;
    std::string line;
    int ver = 0;
    while (std::getline(ifs, line)) {
        const size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        std::string k = line.substr(0, eq);
        std::string v = line.substr(eq + 1);
        if (k == "cfg_ver") ver = std::atoi(v.c_str());
        kvs.emplace_back(std::move(k), std::move(v));
    }
    if (ver != kConfigVersion) return;
    for (const auto& kv : kvs) {
        const std::string& k = kv.first;
        const int iv = std::atoi(kv.second.c_str());
        const float fv = static_cast<float>(std::atof(kv.second.c_str()));
        if (k == "theme_id") c.theme_id = std::clamp(iv, 0, THEME_COUNT - 1);
        else if (k == "ui_alpha") c.ui_alpha = std::clamp(fv, 0.55f, 1.0f);
        else if (k == "protected_layer") c.streamproof = (iv != 0);
        else if (k == "pill_mode") c.pill_mode = std::clamp(iv, 0, 2);
        else if (k == "touch_rot") c.touch_rot_override = std::clamp(iv, -1, 3);
        else if (k == "esp_enabled") c.esp_enabled = (iv != 0);
        else if (k == "esp_box") c.esp_box = (iv != 0);
        else if (k == "esp_box_style") c.esp_box_style = std::clamp(iv, 0, 2);
        else if (k == "esp_skeleton") c.esp_skeleton = (iv != 0);
        else if (k == "skel_thick") c.skel_thick = std::clamp(fv, 1.0f, 3.5f);
        else if (k == "esp_filled_box") c.esp_filled_box = (iv != 0);
        else if (k == "esp_line") c.esp_line = (iv != 0);
        else if (k == "esp_line_target") c.esp_line_target = std::clamp(iv, 0, 2);
        else if (k == "esp_name") c.esp_name = (iv != 0);
        else if (k == "esp_show_ai_names") c.esp_show_ai_names = (iv != 0);
        else if (k == "esp_hide_ai") c.esp_hide_ai = (iv != 0);
        else if (k == "esp_distance") c.esp_distance = (iv != 0);
        else if (k == "esp_count") c.esp_count = (iv != 0);
        else if (k == "esp_alert") c.esp_alert = (iv != 0);
        else if (k == "esp_threat_warn") c.esp_threat_warn = (iv != 0);
        else if (k == "threat_dist_m") c.threat_dist_m = std::clamp(fv, 10.0f, 80.0f);
        else if (k == "player_max_dist") c.player_max_dist = std::clamp(fv, 40.0f, 450.0f);
        else if (k == "w2s_aspect_mode") c.w2s_aspect_mode = std::clamp(iv, 0, 2);
        else if (k == "crosshair_fov") c.crosshair_fov = (iv != 0);
        else if (k == "crosshair_type") c.crosshair_type = std::clamp(iv, 0, 2);
        else if (k == "fov_radius") c.fov_radius = std::clamp(fv, 40.0f, 400.0f);
        else if (k == "loot_containers") c.loot_containers = (iv != 0);
        else if (k == "loot_corpses") c.loot_corpses = (iv != 0);
        else if (k == "loot_items") c.loot_items = (iv != 0);
        else if (k == "loot_show_spawn_spots") c.loot_show_spawn_spots = (iv != 0);
        else if (k == "loot_throwables") c.loot_throwables = (iv != 0);
        else if (k == "loot_rarity_gold") c.loot_rarity_gold = (iv != 0);
        else if (k == "loot_rarity_purple") c.loot_rarity_purple = (iv != 0);
        else if (k == "loot_rarity_blue") c.loot_rarity_blue = (iv != 0);
        else if (k == "loot_rarity_white") c.loot_rarity_white = (iv != 0);
        else if (k == "loot_cat_safes") c.loot_cat_safes = (iv != 0);
        else if (k == "loot_cat_crates") c.loot_cat_crates = (iv != 0);
        else if (k == "loot_cat_pc_cash") c.loot_cat_pc_cash = (iv != 0);
        else if (k == "loot_cat_bags") c.loot_cat_bags = (iv != 0);
        else if (k == "loot_hide_ads") c.loot_hide_ads = (iv != 0);
        else if (k == "loot_max_dist") c.loot_max_dist = std::clamp(fv, 10.0f, 120.0f);
        else if (k == "loot_max_shown") c.loot_max_shown = std::clamp(fv, 4.0f, 40.0f);
        else if (k == "loot_text_size") c.loot_text_size = std::clamp(fv, 11.0f, 20.0f);
        else if (k == "radar_enabled") c.radar_enabled = (iv != 0);
        else if (k == "radar_rotate") c.radar_rotate = (iv != 0);
        else if (k == "radar_show_loot") c.radar_show_loot = (iv != 0);
        else if (k == "radar_range") c.radar_range = std::clamp(fv, 40.0f, 350.0f);
        else if (k == "radar_size") c.radar_size = std::clamp(fv, 130.0f, 300.0f);
        else if (k == "stretch_preset") c.stretch_preset = std::clamp(iv, 0, 2);
    }
    c.stretch_enabled = false;
    c.menu_open = false;
}

static void TriggerRootScreenshot() {
    g_eng.shot_requested.store(true, std::memory_order_release);
    SetToast("Capturing composite PNG...", 1600);
}

static void QueryPhysicalWmSize(int& out_w, int& out_h) {
    if (g_eng.phys_disp_w > 200 && g_eng.phys_disp_h > 200) {
        out_w = g_eng.phys_disp_w; out_h = g_eng.phys_disp_h; return;
    }
    const std::string wm_q = DC_STR("wm size 2>/dev/null");
    FILE* fp = popen(wm_q.c_str(), "r");
    if (fp) {
        char buf[256];
        while (std::fgets(buf, sizeof(buf), fp)) {
            if (std::strstr(buf, "Physical size:")) {
                int pw = 0, ph = 0;
                if (std::sscanf(std::strchr(buf, ':') + 1, " %dx%d", &pw, &ph) == 2 && pw > 200 && ph > 200) {
                    g_eng.phys_disp_w = pw; g_eng.phys_disp_h = ph; break;
                }
            }
        }
        pclose(fp);
    }
    if (g_eng.phys_disp_w <= 200 || g_eng.phys_disp_h <= 200) {
        const int cw = g_eng.screen_w.load(), ch = g_eng.screen_h.load();
        g_eng.phys_disp_w = std::min(cw, ch);
        g_eng.phys_disp_h = std::max(cw, ch);
    }
    out_w = g_eng.phys_disp_w; out_h = g_eng.phys_disp_h;
}

static void ApplyStretchScreenState(bool enable, int preset) {
    if (!enable) {
        if (g_eng.stretch_applied.exchange(false)) {
            g_eng.applied_stretch_preset = -1;
            std::thread([]() { const std::string c = DC_STR("wm size reset >/dev/null 2>&1"); std::system(c.c_str()); }).detach();
            SetToast("Display reset to native");
        }
        return;
    }
    if (g_eng.stretch_applied.load() && g_eng.applied_stretch_preset == preset) return;
    int pw = 1220, ph = 2712;
    QueryPhysicalWmSize(pw, ph);
    const int short_e = std::min(pw, ph);
    const int long_e = std::max(pw, ph);
    float ratio = (preset == 1) ? 1.45f : ((preset == 2) ? 1.333f : 1.60f);
    int new_long = std::clamp(static_cast<int>(std::lround(static_cast<float>(short_e) * ratio)),
                              short_e + 120, long_e);
    new_long = (new_long / 4) * 4;
    const int out_w = (pw < ph) ? short_e : new_long;
    const int out_h = (pw < ph) ? new_long : short_e;
    g_eng.stretch_applied.store(true);
    g_eng.applied_stretch_preset = preset;
    std::thread([out_w, out_h]() {
        char cmd[128];
        const std::string fmt = DC_STR("wm size %dx%d >/dev/null 2>&1");
        std::snprintf(cmd, sizeof(cmd), fmt.c_str(), out_w, out_h);
        std::system(cmd);
    }).detach();
    char msg[64];
    std::snprintf(msg, sizeof(msg), "Stretch %dx%d applied", out_w, out_h);
    SetToast(msg);
}

static void ToggleRootScreenRecord() {
    const pid_t cur = g_eng.record_pid.load();
    if (cur > 0) {
        kill(cur, SIGINT);
        g_eng.record_pid.store(-1);
        std::string saved = g_eng.record_path;
        std::thread([cur, saved]() {
            int st = 0;
            waitpid(cur, &st, 0);
            if (!saved.empty()) {
                char cmd[512];
                std::snprintf(cmd, sizeof(cmd),
                              "am broadcast -a android.intent.action.MEDIA_SCANNER_SCAN_FILE -d 'file://%s' >/dev/null 2>&1",
                              saved.c_str());
                std::system(cmd);
            }
        }).detach();
        SetToast("Recording saved to Movies/");
        return;
    }
    const std::time_t now = std::time(nullptr);
    char path[128];
    std::snprintf(path, sizeof(path), "/sdcard/Movies/VID_%lld.mp4", static_cast<long long>(now));
    std::system("mkdir -p /sdcard/Movies");
    pid_t pid = fork();
    if (pid == 0) {
        execl("/system/bin/screenrecord", "screenrecord", "--time-limit", "180", path, nullptr);
        _exit(127);
    } else if (pid > 0) {
        g_eng.record_path = path;
        g_eng.record_pid.store(pid);
        SetToast("Recording started...");
    } else {
        SetToast("Record start failed");
    }
}

// =========================================================================
// Read-Only Touchscreen Reader (UI & Radar only — zero injection)
// =========================================================================
static int OpenTouchscreenDevice(int& out_min_x, int& out_max_x,
                                 int& out_min_y, int& out_max_y,
                                 std::string& out_name) {
    const std::string in_dir = DC_STR("/dev/input");
    DIR* dir = opendir(in_dir.c_str());
    if (!dir) return -1;
    int best_fd = -1, best_area = 0;
    struct dirent* ent = nullptr;
    while ((ent = readdir(dir)) != nullptr) {
        if (std::strncmp(ent->d_name, "event", 5) != 0) continue;
        std::string path = in_dir + "/" + ent->d_name;
        int fd = open(path.c_str(), O_RDONLY | O_NONBLOCK);
        if (fd < 0) continue;
        uint8_t ev_bits[(EV_MAX + 7) / 8]{};
        uint8_t abs_bits[(ABS_MAX + 7) / 8]{};
        if (ioctl(fd, EVIOCGBIT(0, sizeof(ev_bits)), ev_bits) >= 0 &&
            TestBit(ev_bits, EV_ABS) &&
            ioctl(fd, EVIOCGBIT(EV_ABS, sizeof(abs_bits)), abs_bits) >= 0 &&
            TestBit(abs_bits, ABS_MT_POSITION_X) && TestBit(abs_bits, ABS_MT_POSITION_Y)) {
            struct input_absinfo ax{}, ay{};
            if (ioctl(fd, EVIOCGABS(ABS_MT_POSITION_X), &ax) == 0 &&
                ioctl(fd, EVIOCGABS(ABS_MT_POSITION_Y), &ay) == 0 &&
                ax.maximum > 100 && ay.maximum > 100) {
                const int area = (ax.maximum - ax.minimum) + (ay.maximum - ay.minimum);
                if (area > best_area) {
                    if (best_fd >= 0) close(best_fd);
                    best_fd = fd; best_area = area;
                    out_min_x = ax.minimum; out_max_x = ax.maximum;
                    out_min_y = ay.minimum; out_max_y = ay.maximum;
                    char nm[128] = "touchscreen";
                    ioctl(fd, EVIOCGNAME(sizeof(nm) - 1), nm);
                    out_name = std::string(ent->d_name) + " (" + nm + ")";
                    continue;
                }
            }
        }
        close(fd);
    }
    closedir(dir);
    return best_fd;
}

static void TouchThreadMain() {
    prctl(PR_SET_NAME, "InputReader", 0, 0, 0);
    int min_x = 0, max_x = 1220, min_y = 0, max_y = 2712;
    std::string dev_name = "not found";
    int fd = OpenTouchscreenDevice(min_x, max_x, min_y, max_y, dev_name);
    { std::lock_guard<std::mutex> lk(g_eng.touch_mtx); g_eng.touch_dev_name = dev_name; }
    if (fd < 0) return;

    int cur_slot = 0, raw_x = 0, raw_y = 0;
    bool slot0_down = false, dirty = false;
    while (g_eng.running.load(std::memory_order_relaxed)) {
        struct pollfd pfd{ fd, POLLIN, 0 };
        if (poll(&pfd, 1, 50) <= 0) continue;
        struct input_event evs[64];
        ssize_t n = read(fd, evs, sizeof(evs));
        if (n <= 0) continue;
        const size_t cnt = static_cast<size_t>(n) / sizeof(struct input_event);
        for (size_t i = 0; i < cnt; ++i) {
            const auto& e = evs[i];
            if (e.type == EV_ABS) {
                if (e.code == ABS_MT_SLOT) cur_slot = e.value;
                else if (cur_slot == 0) {
                    if (e.code == ABS_MT_TRACKING_ID) { slot0_down = (e.value >= 0); dirty = true; }
                    else if (e.code == ABS_MT_POSITION_X) { raw_x = e.value; dirty = true; }
                    else if (e.code == ABS_MT_POSITION_Y) { raw_y = e.value; dirty = true; }
                }
            } else if (e.type == EV_KEY && e.code == BTN_TOUCH) {
                slot0_down = (e.value != 0); dirty = true;
            } else if (e.type == EV_SYN && e.code == SYN_REPORT && dirty) {
                dirty = false;
                const float nx = std::clamp(static_cast<float>(raw_x - min_x) / static_cast<float>(std::max(1, max_x - min_x)), 0.0f, 1.0f);
                const float ny = std::clamp(static_cast<float>(raw_y - min_y) / static_cast<float>(std::max(1, max_y - min_y)), 0.0f, 1.0f);
                const float sw = static_cast<float>(g_eng.screen_w.load(std::memory_order_relaxed));
                const float sh = static_cast<float>(g_eng.screen_h.load(std::memory_order_relaxed));
                int rot = g_eng.display_rot.load(std::memory_order_relaxed);
                const int rot_ov = g_eng.touch_rot_override.load(std::memory_order_relaxed);
                if (rot_ov >= 0 && rot_ov <= 3) rot = rot_ov;
                float sx = nx * sw, sy = ny * sh;
                if (rot == 1) { sx = ny * sw; sy = (1.0f - nx) * sh; }
                else if (rot == 2) { sx = (1.0f - nx) * sw; sy = (1.0f - ny) * sh; }
                else if (rot == 3) { sx = (1.0f - ny) * sw; sy = nx * sh; }

                {
                    std::lock_guard<std::mutex> lk(g_eng.touch_mtx);
                    if (g_eng.touch_queue.size() < 64) g_eng.touch_queue.push_back(TouchEvent{ sx, sy, slot0_down });
                    g_eng.touch_active = slot0_down;
                    g_eng.last_touch_x = sx;
                    g_eng.last_touch_y = sy;
                }
                g_eng.touch_dirty.store(true, std::memory_order_release);
            }
        }
    }
    close(fd);
}

// =========================================================================
// UE4 Engine Helpers (Decoy-Safe libUE4.so + Plaintext FNamePool + W2S)
// =========================================================================
static bool ResolveRealLibUE4Base(int32_t pid, uint64_t& out_base) {
    out_base = 0;
    char pbuf[64];
    const std::string maps_fmt = DC_STR("/proc/%d/maps");
    std::snprintf(pbuf, sizeof(pbuf), maps_fmt.c_str(), pid);
    std::ifstream f(pbuf);
    if (!f.is_open()) return false;

    struct Seg { uint64_t s, e, off; bool exec; };
    const std::string target_mod = DC_STR("libUE4.so");
    std::vector<Seg> segs;
    std::string line;
    while (std::getline(f, line)) {
        if (line.find(target_mod) == std::string::npos) continue;
        std::istringstream iss(line);
        std::string rng, perms, off_s;
        if (!(iss >> rng >> perms >> off_s)) continue;
        const size_t dash = rng.find('-');
        if (dash == std::string::npos) continue;
        Seg sg{};
        sg.s = std::strtoull(rng.substr(0, dash).c_str(), nullptr, 16);
        sg.e = std::strtoull(rng.substr(dash + 1).c_str(), nullptr, 16);
        sg.off = std::strtoull(off_s.c_str(), nullptr, 16);
        sg.exec = (perms.size() >= 3 && perms[2] == 'x');
        segs.push_back(sg);
    }
    if (segs.empty()) return false;

    std::vector<std::vector<size_t>> clusters;
    for (size_t i = 0; i < segs.size(); ++i) {
        bool start_new = clusters.empty();
        if (!start_new) {
            const auto& prev = segs[clusters.back().back()];
            const uint64_t gap = (segs[i].s >= prev.e) ? (segs[i].s - prev.e) : UINT64_MAX;
            if (gap > (64ULL << 20)) start_new = true;
            else if (segs[i].off == 0 && prev.off == 0 && !prev.exec && (prev.e - prev.s) >= (16ULL << 20)) start_new = true;
        }
        if (start_new) clusters.emplace_back();
        clusters.back().push_back(i);
    }

    uint64_t best_span = 0;
    for (const auto& cl : clusters) {
        bool has_exec = false;
        for (size_t idx : cl) if (segs[idx].exec) has_exec = true;
        if (!has_exec) continue;
        const uint64_t span = segs[cl.back()].e - segs[cl.front()].s;
        if (span > best_span) {
            best_span = span;
            out_base = segs[cl.front()].s;
        }
    }
    return out_base != 0;
}

class CachedFNamePool {
public:
    void Reset(uint64_t ue4_base, const RuntimeOffsets& ro) {
        blocks_va_ = ue4_base ? (ue4_base + ro.rva_fname_blocks) : 0ULL;
        hdr_bytes_ = ro.fname_header_bytes;
        len_shift_ = ro.fname_len_shift;
        stride_    = ro.fname_stride;
        xor_key_   = ro.fname_xor_key;
        blocks_.clear();
        names_.clear();
    }

    std::string Get(const byte_mem::Client& cli, uint32_t idx) {
        if (!blocks_va_) return "";
        if (idx == 0) return "None";
        auto it = names_.find(idx);
        if (it != names_.end()) return it->second;

        const uint32_t blk = idx >> 16;
        const uint32_t off = (idx & 0xFFFFU) * stride_;
        if (blk >= 4096U) return "";

        uint64_t bptr = 0;
        auto bit = blocks_.find(blk);
        if (bit != blocks_.end()) {
            bptr = bit->second;
        } else {
            for (int tries = 0; tries < 4; ++tries) {
                uint64_t raw_b = 0;
                if (cli.Read<uint64_t>(blocks_va_ + static_cast<uint64_t>(blk) * 8ULL, raw_b) && IsValidPtr(raw_b)) {
                    bptr = byte_mem::Client::UntagUserPtr(raw_b);
                    break;
                }
                usleep(800);
            }
            if (!IsValidPtr(bptr)) return "";
            blocks_[blk] = bptr;
        }

        uint8_t buf[136] = {};
        if (!cli.ReadRaw(bptr + off, buf, sizeof(buf))) return "";
        uint16_t hdr = 0;
        std::memcpy(&hdr, buf, 2);
        const bool wide = (hdr & 1U) != 0U;
        const uint32_t len = static_cast<uint32_t>(hdr >> len_shift_);
        if (len == 0 || len > 120U) return "";

        std::string out;
        out.reserve(len);
        if (!wide) {
            for (uint32_t i = 0; i < len; ++i) {
                const char c = static_cast<char>(buf[hdr_bytes_ + i] ^ xor_key_);
                if (c < 32 || c >= 127) return "";
                out.push_back(c);
            }
        } else {
            for (uint32_t i = 0; i < len && (i * 2 + 1) < 120U; ++i) {
                uint16_t wc = 0;
                std::memcpy(&wc, buf + hdr_bytes_ + i * 2, 2);
                wc ^= xor_key_;
                if (wc >= 32 && wc < 127) out.push_back(static_cast<char>(wc));
            }
        }
        if (names_.size() < 65536U) names_[idx] = out;
        return out;
    }

private:
    uint64_t blocks_va_ = 0;
    uint32_t hdr_bytes_ = 2;
    uint32_t len_shift_ = 6;
    uint32_t stride_    = 2;
    uint8_t  xor_key_   = 0;
    std::unordered_map<uint32_t, uint64_t> blocks_;
    std::unordered_map<uint32_t, std::string> names_;
};

// =========================================================================
// Runtime UE4 FField + SuperStruct Reflection Engine (Per-UClass* + Skeleton)
// =========================================================================
struct BoolFieldDesc {
    uint32_t off  = 0;
    uint8_t  mask = 0xFFU;
    bool     is_enum_or_byte = false; // true -> dead if raw byte != 0
    std::string name;
};

struct GlobalReflectionCache {
    bool calibrated = false;
    uint32_t actor_owner_off  = static_cast<uint32_t>(ab::kActorOwner);
    bool     has_owner        = false;
    uint32_t actor_hidden_off = 0;
    uint8_t  actor_hidden_mask= 0;
    uint32_t scene_attach_off  = static_cast<uint32_t>(ab::kSceneAttachParent);
    bool     has_attach        = false;
    uint32_t scene_rel_loc_off = static_cast<uint32_t>(ab::kSceneRelLocation);
    uint32_t scene_rel_rot_off = static_cast<uint32_t>(ab::kSceneRelRotation);
    bool     has_scene_rot     = false;
    uint32_t char_mesh_off    = static_cast<uint32_t>(ab::kCharacterMesh);
    uint32_t skel_mesh_asset_off = 0;
    uint32_t pc_player_state_off = 0;
    uint32_t pawn_player_state_off = 0;
    uint32_t char_team_off         = 0;  // Optional reflected SGCharacter::TeamIndex / TeamId
    uint32_t actor_rep_move_off = 0;     // AActor::ReplicatedMovement (FRepMovement, Location @ +0x18)
    uint32_t char_move_comp_off = 0;     // ACharacter::CharacterMovement (UCharacterMovementComponent*)
    uint32_t move_last_loc_off  = 0;     // UCharacterMovementComponent::LastUpdateLocation (FVector)
    uint32_t move_last_rot_off  = 0;     // UCharacterMovementComponent::LastUpdateRotation (FQuat)
    uint32_t move_vel_off       = 0;     // UMovementComponent::Velocity (FVector)
    bool     cmov_calibrated    = false;
    uint32_t cmov_loc_offs[4]   = {0, 0, 0, 0}; // Live LocalPos-calibrated FVector offsets inside CharacterMovement
    int      cmov_loc_cnt       = 0;
    bool     ps_dummy_reflected = false;
    uint32_t ps_dummy_mgr_off   = 0;
    uint32_t ps_dummy_items_off = 0;
};

struct CachedClassMeta {
    std::string name;
    bool is_character   = false;
    bool is_ai_char     = false;
    bool is_inventory   = false;
    bool is_pickup      = false;
    bool is_container   = false;
    bool is_throwable   = false;
    bool is_spawn_point = false; // Static LootLoose_* map spawn-point placeholder
    bool is_dummy_inv_mgr = false; // SGClientDummyInventoryMgr actor in PersistentLevel
    bool is_char_proxy    = false; // SGCharacterFastRepProxy / SGCharacterProxy
    LootRarity rarity   = RARITY_BLUE;
    LootCategory category = LCAT_GROUND;
    bool rejected       = false;
    std::string clean_label;

    // Per-UClass* character reflection (CRITICAL: BP_UamCharacter_C != BP_UamAICharacter_C!)
    bool char_refl_done          = false;
    int  char_refl_tries         = 0;
    uint32_t mesh_off            = static_cast<uint32_t>(ab::kCharacterMesh);
    uint32_t corpse_comp_off     = 0;     // SGCharacterBeUsedCorpseComponent* (+0x140 bIsReadyForLoot)
    uint32_t corpse_ready_off    = 0x140U;
    uint32_t death_comp_off      = 0;     // SGCharacterDeathComponent*
    bool     death_comp_reflected= false;
    std::vector<BoolFieldDesc> death_comp_signals;
    uint32_t ai_sound_comp_off   = 0;     // BPC_UamCharacterAISoundComponent_V2_C* (+0x7E0 HeadHP, +0x7E4 ChestHP)
    std::vector<BoolFieldDesc> char_dead_signals;
};

static void ScanClassFFields(const byte_mem::Client& cli, CachedFNamePool& fn,
                             uint64_t leaf_cls, int max_depth,
                             const std::function<void(const std::string& cls_nm, const std::string& prop_nm,
                                                      const std::string& prop_tp, uint32_t off, uint8_t bmask)>& cb) {
    uint64_t cur_cls = byte_mem::Client::UntagUserPtr(leaf_cls);
    for (int depth = 0; depth < max_depth && IsValidPtr(cur_cls); ++depth) {
        uint32_t cfidx = 0;
        std::string cls_nm;
        if (cli.Read<uint32_t>(cur_cls + g_rt_layout.uobj_name, cfidx)) cls_nm = fn.Get(cli, cfidx);
        if (cls_nm == "Object" || cls_nm.empty()) break;

        uint64_t head = 0;
        if (cli.Read<uint64_t>(cur_cls + g_rt_layout.ref_child_props, head) && IsValidPtr(head)) {
            uint64_t cur = byte_mem::Client::UntagUserPtr(head);
            for (int step = 0; step < 512 && IsValidPtr(cur); ++step) {
                uint8_t buf[0x88] = {};
                if (!cli.ReadRaw(cur, buf, sizeof(buf))) break;
                uint64_t fcls = 0, nxt = 0;
                uint32_t nf = 0, poff = 0;
                std::memcpy(&fcls, buf + g_rt_layout.ref_ff_class,  8);
                std::memcpy(&nxt,  buf + g_rt_layout.ref_ff_next,   8);
                std::memcpy(&nf,   buf + g_rt_layout.ref_ff_name,   4);
                std::memcpy(&poff, buf + g_rt_layout.ref_fp_offset, 4);
                const std::string pnm = fn.Get(cli, nf);
                std::string ptp;
                fcls = byte_mem::Client::UntagUserPtr(fcls);
                if (IsValidPtr(fcls)) {
                    uint32_t tf = 0;
                    if (cli.Read<uint32_t>(fcls, tf)) ptp = fn.Get(cli, tf);
                }
                const uint8_t raw_bm = buf[g_rt_layout.ref_fp_bool_mask];
                const uint8_t bmask = (raw_bm != 0U) ? raw_bm : 0xFFU;
                if (!pnm.empty() && pnm != "None" && poff < 0x10000U) {
                    cb(cls_nm, pnm, ptp, poff, bmask);
                }
                cur = byte_mem::Client::UntagUserPtr(nxt);
            }
        }
        uint64_t sup = 0;
        if (!cli.Read<uint64_t>(cur_cls + g_rt_layout.ref_super, sup)) break;
        cur_cls = byte_mem::Client::UntagUserPtr(sup);
    }
}

static std::string ToLowerStr(std::string s);

static void CalibrateGlobalReflection(const byte_mem::Client& cli, CachedFNamePool& fn,
                                      uint64_t local_pawn, uint64_t local_root,
                                      const RuntimeOffsets& ro, GlobalReflectionCache& gr) {
    // Always seed verified INI / header offsets immediately so Owner/Attach/Mesh are active from tick 0!
    if (!gr.has_owner && ro.actor_owner != 0) {
        gr.actor_owner_off = static_cast<uint32_t>(ro.actor_owner);
        gr.has_owner = true;
    }
    if (!gr.has_attach && ro.scene_attach_parent != 0) {
        gr.scene_attach_off = static_cast<uint32_t>(ro.scene_attach_parent);
        gr.has_attach = true;
    }
    if (gr.char_mesh_off == 0 && ro.char_mesh != 0) {
        gr.char_mesh_off = static_cast<uint32_t>(ro.char_mesh);
    }
    if (gr.skel_mesh_asset_off == 0 && ro.mesh_skel_asset != 0) {
        gr.skel_mesh_asset_off = static_cast<uint32_t>(ro.mesh_skel_asset);
    }

    if (gr.calibrated || !IsValidPtr(local_pawn)) return;
    uint64_t pawn_cls = 0;
    if (!cli.Read<uint64_t>(local_pawn + g_rt_layout.uobj_cls, pawn_cls) || !IsValidPtr(pawn_cls)) return;

    bool saw_actor = false;
    ScanClassFFields(cli, fn, pawn_cls, 12,
        [&](const std::string& cls_nm, const std::string& pnm, const std::string& ptp, uint32_t off, uint8_t bmask) {
            if (cls_nm == "Actor") {
                saw_actor = true;
                if (pnm == "Owner") { gr.actor_owner_off = off; gr.has_owner = true; }
                else if (pnm == "bHidden" && ptp == "BoolProperty") { gr.actor_hidden_off = off; gr.actor_hidden_mask = bmask; }
                else if (pnm == "ReplicatedMovement" && ptp == "StructProperty") { gr.actor_rep_move_off = off; }
            } else if (cls_nm == "Character" && pnm == "Mesh") {
                gr.char_mesh_off = off;
            } else if (cls_nm == "Character" && pnm == "CharacterMovement" && ptp == "ObjectProperty" && off < 0x480U) {
                gr.char_move_comp_off = off;
            } else if ((cls_nm == "Pawn" || gr.pawn_player_state_off == 0) && pnm == "PlayerState" && ptp == "ObjectProperty") {
                gr.pawn_player_state_off = off;
            } else if (gr.char_team_off == 0 && ptp == "IntProperty" &&
                       (pnm == "TeamIndex" || pnm == "TeamId" || pnm == "TeamID")) {
                gr.char_team_off = off;
            }
        });

    if (IsValidPtr(local_root)) {
        uint64_t rcls = 0;
        if (cli.Read<uint64_t>(local_root + g_rt_layout.uobj_cls, rcls) && IsValidPtr(rcls)) {
            ScanClassFFields(cli, fn, rcls, 6,
                [&](const std::string& cls_nm, const std::string& pnm, const std::string&, uint32_t off, uint8_t) {
                    if (cls_nm == "SceneComponent") {
                        if (pnm == "AttachParent") {
                            gr.scene_attach_off = off;
                            gr.has_attach = true;
                        } else if (pnm == "RelativeLocation") {
                            gr.scene_rel_loc_off = off;
                        } else if (pnm == "RelativeRotation") {
                            gr.scene_rel_rot_off = off;
                            gr.has_scene_rot = true;
                        }
                    }
                });
        }
    }

    // Also reflect USkinnedMeshComponent::SkeletalMesh from LocalPawn->Mesh
    uint64_t lmesh = 0;
    if (cli.Read<uint64_t>(local_pawn + gr.char_mesh_off, lmesh) && IsValidPtr(lmesh)) {
        uint64_t mcls = 0;
        if (cli.Read<uint64_t>(byte_mem::Client::UntagUserPtr(lmesh) + g_rt_layout.uobj_cls, mcls) && IsValidPtr(mcls)) {
            ScanClassFFields(cli, fn, mcls, 8,
                [&](const std::string&, const std::string& pnm, const std::string& ptp, uint32_t off, uint8_t) {
                    if (gr.skel_mesh_asset_off == 0 && pnm == "SkeletalMesh" && ptp == "ObjectProperty") {
                        gr.skel_mesh_asset_off = off;
                    }
                });
        }
    }

    // Direct pointer-scan fallback on LocalPawn (+0x378 first, then +0x348..0x460) if FField missed CharacterMovement!
    if (gr.char_move_comp_off == 0) {
        auto check_cm_slot = [&](uint32_t off) -> bool {
            uint64_t ptr = 0;
            if (!cli.Read<uint64_t>(local_pawn + off, ptr) || !IsValidPtr(ptr)) return false;
            ptr = byte_mem::Client::UntagUserPtr(ptr);
            uint64_t ccls = 0; uint32_t cfn = 0;
            if (!cli.Read<uint64_t>(ptr + g_rt_layout.uobj_cls, ccls) || !IsValidPtr(ccls)) return false;
            if (!cli.Read<uint32_t>(byte_mem::Client::UntagUserPtr(ccls) + g_rt_layout.uobj_name, cfn)) return false;
            const std::string cnm = ToLowerStr(fn.Get(cli, cfn));
            if (cnm.find("movement") != std::string::npos) {
                gr.char_move_comp_off = off;
                return true;
            }
            return false;
        };
        if (!check_cm_slot(gr.char_mesh_off + 0x08U)) {
            for (uint32_t off = 0x348U; off <= 0x460U; off += 8U) {
                if (check_cm_slot(off)) break;
            }
        }
    }

    // Reflect UCharacterMovementComponent::LastUpdateLocation / LastUpdateRotation / Velocity from LocalPawn!
    if (gr.char_move_comp_off != 0) {
        uint64_t lcm = 0;
        if (cli.Read<uint64_t>(local_pawn + gr.char_move_comp_off, lcm) && IsValidPtr(lcm)) {
            uint64_t cm_cls = 0;
            if (cli.Read<uint64_t>(byte_mem::Client::UntagUserPtr(lcm) + g_rt_layout.uobj_cls, cm_cls) && IsValidPtr(cm_cls)) {
                ScanClassFFields(cli, fn, cm_cls, 10,
                    [&](const std::string&, const std::string& pnm, const std::string& ptp, uint32_t off, uint8_t) {
                        if (gr.move_last_loc_off == 0 && pnm == "LastUpdateLocation" && ptp == "StructProperty") gr.move_last_loc_off = off;
                        else if (gr.move_last_rot_off == 0 && pnm == "LastUpdateRotation" && ptp == "StructProperty") gr.move_last_rot_off = off;
                        else if (gr.move_vel_off == 0 && pnm == "Velocity" && ptp == "StructProperty") gr.move_vel_off = off;
                    });
            }
        }
    }

    // Only latch calibrated=true once Actor was actually reached (prevents transient .bss miss from sticking!)
    if (saw_actor) gr.calibrated = true;
}


// Discovers LocalPawn->SGCharacterMovementComponent (+0x378) independently of Lobby calibration,
// reflects LastUpdateLocation/LastUpdateRotation/Velocity, AND calibrates live LocalPos-matching FVector slots (0x040..0x600)!
static void CalibrateCharMoveLiveOffsets(const byte_mem::Client& cli, CachedFNamePool& fn,
                                         uint64_t local_pawn, const byte_mem::Vec3& local_pos,
                                         GlobalReflectionCache& gr) {
    if (gr.cmov_calibrated || !IsValidPtr(local_pawn)) return;

    // 1. Discover CharacterMovement pointer (+0x378 first -> proven SGCharacterMovementComponent in ab_live_debug_25.txt!)
    if (gr.char_move_comp_off == 0 || gr.char_move_comp_off >= 0x480U) {
        gr.char_move_comp_off = 0;
        auto check_cm_slot = [&](uint32_t off) -> bool {
            uint64_t ptr = 0;
            if (!cli.Read<uint64_t>(local_pawn + off, ptr) || !IsValidPtr(ptr)) return false;
            ptr = byte_mem::Client::UntagUserPtr(ptr);
            uint64_t ccls = 0; uint32_t cfn = 0;
            if (!cli.Read<uint64_t>(ptr + g_rt_layout.uobj_cls, ccls) || !IsValidPtr(ccls)) return false;
            if (!cli.Read<uint32_t>(byte_mem::Client::UntagUserPtr(ccls) + g_rt_layout.uobj_name, cfn)) return false;
            const std::string cnm = ToLowerStr(fn.Get(cli, cfn));
            if (cnm.find("movement") != std::string::npos) {
                gr.char_move_comp_off = off;
                return true;
            }
            return false;
        };
        const uint32_t pri = (gr.char_mesh_off != 0) ? (gr.char_mesh_off + 0x08U) : 0x378U;
        if (!check_cm_slot(pri) && !check_cm_slot(0x378U)) {
            for (uint32_t off = 0x348U; off <= 0x460U; off += 8U) {
                if (check_cm_slot(off)) break;
            }
        }
    }
    if (gr.char_move_comp_off == 0) return;

    uint64_t lcm = 0;
    if (!cli.Read<uint64_t>(local_pawn + gr.char_move_comp_off, lcm) || !IsValidPtr(lcm)) return;
    lcm = byte_mem::Client::UntagUserPtr(lcm);

    // 2. Reflect LastUpdateLocation / LastUpdateRotation / Velocity FFields on SGCharacterMovementComponent
    if (gr.move_last_loc_off == 0 || gr.move_vel_off == 0) {
        uint64_t cm_cls = 0;
        if (cli.Read<uint64_t>(lcm + g_rt_layout.uobj_cls, cm_cls) && IsValidPtr(cm_cls)) {
            ScanClassFFields(cli, fn, byte_mem::Client::UntagUserPtr(cm_cls), 10,
                [&](const std::string&, const std::string& pnm, const std::string& ptp, uint32_t off, uint8_t) {
                    if (gr.move_last_loc_off == 0 && pnm == "LastUpdateLocation" && ptp == "StructProperty") gr.move_last_loc_off = off;
                    else if (gr.move_last_rot_off == 0 && pnm == "LastUpdateRotation" && ptp == "StructProperty") gr.move_last_rot_off = off;
                    else if (gr.move_vel_off == 0 && pnm == "Velocity" && ptp == "StructProperty") gr.move_vel_off = off;
                });
        }
    }

    uint8_t buf[0x600] = {};
    for (size_t o = 0; o < sizeof(buf); o += 0x200) {
        cli.ReadRaw(lcm + o, buf + o, 0x200);
    }
    gr.cmov_loc_cnt = 0;
    if (gr.move_last_loc_off != 0 && gr.move_last_loc_off + 12U <= sizeof(buf)) {
        float v[3] = {}; std::memcpy(v, buf + gr.move_last_loc_off, 12);
        if (std::isfinite(v[0]) && std::isfinite(v[1]) && std::isfinite(v[2]) &&
            std::hypot(v[0] - local_pos.x, v[1] - local_pos.y) < 120.0f &&
            std::fabs(v[2] - local_pos.z) < 160.0f) {
            gr.cmov_loc_offs[gr.cmov_loc_cnt++] = gr.move_last_loc_off;
        }
    }
    for (uint32_t o = 0x040U; o + 12U <= static_cast<uint32_t>(sizeof(buf)) && gr.cmov_loc_cnt < 4; o += 4U) {
        if (o == gr.move_last_loc_off) continue;
        float v[3] = {}; std::memcpy(v, buf + o, 12);
        if (!std::isfinite(v[0]) || !std::isfinite(v[1]) || !std::isfinite(v[2])) continue;
        if (std::hypot(v[0] - local_pos.x, v[1] - local_pos.y) < 85.0f &&
            std::fabs(v[2] - local_pos.z) < 140.0f) {
            bool too_close = false;
            for (int k = 0; k < gr.cmov_loc_cnt; ++k) {
                if (o >= gr.cmov_loc_offs[k] && o < gr.cmov_loc_offs[k] + 12U) { too_close = true; break; }
            }
            if (!too_close) gr.cmov_loc_offs[gr.cmov_loc_cnt++] = o;
        }
    }
    if (gr.cmov_loc_cnt > 0 && gr.move_last_loc_off == 0) {
        gr.move_last_loc_off = gr.cmov_loc_offs[0];
    }
    gr.cmov_calibrated = true;
}

static void ReflectCharacterClassOnce(const byte_mem::Client& cli, CachedFNamePool& fn,
                                      uint64_t cls_ptr, uint64_t sample_pawn,
                                      const GlobalReflectionCache& gr, const RuntimeOffsets& ro,
                                      CachedClassMeta& cm) {
    if (cm.char_refl_done) return;
    cm.mesh_off = gr.char_mesh_off;
    int props_seen = 0;

    ScanClassFFields(cli, fn, cls_ptr, 12,
        [&](const std::string& cls_nm, const std::string& pnm, const std::string& ptp, uint32_t off, uint8_t bmask) {
            props_seen++;
            if (cls_nm == "Character" && pnm == "Mesh") cm.mesh_off = off;

            if (ptp == "ObjectProperty") {
                if (cm.corpse_comp_off == 0 &&
                    (pnm.find("BeUsedCorpse") != std::string::npos || pnm.find("CorpseComp") != std::string::npos)) {
                    cm.corpse_comp_off = off;
                }
                if (cm.death_comp_off == 0 &&
                    (pnm.find("DeathComp") != std::string::npos || pnm.find("CharacterDeath") != std::string::npos)) {
                    cm.death_comp_off = off;
                }
                if (cm.ai_sound_comp_off == 0 &&
                    (pnm.find("AISoundComp") != std::string::npos || pnm.find("CharacterAISound") != std::string::npos)) {
                    cm.ai_sound_comp_off = off;
                }
            } else if (ptp == "BoolProperty") {
                if (pnm == "bIsDead" || pnm == "bDead" || pnm == "bIsDeath" ||
                    pnm == "bIsDying" || pnm == "IsDead" || pnm == "bDied" || pnm == "bHasDied") {
                    if (cm.char_dead_signals.size() < 4U) {
                        cm.char_dead_signals.push_back({ off, bmask, false, cls_nm + "::" + pnm });
                    }
                }
            }
        });

    // Reflect DeathComponent instance's own class on first live pawn of this UClass!
    if (cm.death_comp_off != 0 && !cm.death_comp_reflected && IsValidPtr(sample_pawn)) {
        uint64_t dcomp = 0;
        if (cli.Read<uint64_t>(sample_pawn + cm.death_comp_off, dcomp) && IsValidPtr(dcomp)) {
            uint64_t dcls = 0;
            if (cli.Read<uint64_t>(byte_mem::Client::UntagUserPtr(dcomp) + g_rt_layout.uobj_cls, dcls) && IsValidPtr(dcls)) {
                cm.death_comp_reflected = true;
                ScanClassFFields(cli, fn, dcls, 5,
                    [&](const std::string& cnm, const std::string& pnm, const std::string& ptp, uint32_t off, uint8_t bmask) {
                        if (cm.death_comp_signals.size() >= 6U) return;
                        if (ptp == "BoolProperty") {
                            if (pnm == "bIsDead" || pnm == "bDead" || pnm == "bIsDeath" ||
                                pnm == "bIsDying" || pnm == "IsDead" || pnm == "bDied" ||
                                pnm == "bHasDead" || pnm == "bCharacterDead" || pnm == "bInDeath") {
                                cm.death_comp_signals.push_back({ off, bmask, false, cnm + "::" + pnm });
                            }
                        } else if (ptp == "EnumProperty" || ptp == "ByteProperty") {
                            if (pnm == "DeathState" || pnm == "CurrentDeathState" || pnm == "DeathType" ||
                                pnm == "CharacterDeathState" || pnm == "AliveState") {
                                // Only treat DeathState/DeathType (0=Alive, >0=Dead) as enum dead signal
                                if (pnm != "AliveState") {
                                    cm.death_comp_signals.push_back({ off, 0xFFU, true, cnm + "::" + pnm });
                                }
                            }
                        }
                    });
            }
        }
    }
    // Only latch done once CorpseComp is found (prevents transient FNamePool misses from locking CorpseComp=0!)
    // After 6 attempts, apply verified AB Global fallbacks (+0x25F8 AI / +0x2178 Player) and lock.
    ++cm.char_refl_tries;
    if (cm.corpse_comp_off != 0 || cm.char_refl_tries >= 6) {
        if (cm.corpse_comp_off == 0) {
            if (cm.is_ai_char) cm.corpse_comp_off = (ro.sgchar_corpse_comp != 0) ? static_cast<uint32_t>(ro.sgchar_corpse_comp) : 0x25F8U;
            else if (cm.name.find("UamCharacter") != std::string::npos) cm.corpse_comp_off = 0x2178U;
        }
        if (cm.death_comp_off == 0) {
            if (cm.is_ai_char) cm.death_comp_off = 0x2560U;
            else if (cm.name.find("UamCharacter") != std::string::npos) cm.death_comp_off = 0x2088U;
        }
        if (props_seen >= 8 || cm.char_refl_tries >= 6) cm.char_refl_done = true;
    }
}

static bool IsCharacterDeadPerClass(const byte_mem::Client& cli, uint64_t pawn,
                                    const CachedClassMeta& cm, const RuntimeOffsets& ro,
                                    bool ai_bactive_reliable) {
    // 1. Per-class reflected SGCharacter dead bools
    for (const auto& bf : cm.char_dead_signals) {
        uint8_t b = 0;
        if (cli.Read<uint8_t>(pawn + bf.off, b) && (b & bf.mask) != 0U) return true;
    }
    // 2. Per-class BeUsedCorpseComponent -> bIsReadyForLoot (+0x140 verified in ab_sdk_dump.txt!)
    if (cm.corpse_comp_off != 0) {
        uint64_t ccomp = 0;
        if (cli.Read<uint64_t>(pawn + cm.corpse_comp_off, ccomp) && IsValidPtr(ccomp)) {
            uint8_t ready = 0;
            if (cli.Read<uint8_t>(byte_mem::Client::UntagUserPtr(ccomp) + cm.corpse_ready_off, ready) && ready != 0U) {
                return true;
            }
        }
    }
    // 3. Per-class DeathComponent reflected dead bool / DeathState enum
    if (cm.death_comp_off != 0 && !cm.death_comp_signals.empty()) {
        uint64_t dcomp = 0;
        if (cli.Read<uint64_t>(pawn + cm.death_comp_off, dcomp) && IsValidPtr(dcomp)) {
            dcomp = byte_mem::Client::UntagUserPtr(dcomp);
            for (const auto& s : cm.death_comp_signals) {
                uint8_t b = 0;
                if (!cli.Read<uint8_t>(dcomp + s.off, b)) continue;
                if (s.is_enum_or_byte) { if (b != 0U) return true; }
                else                   { if ((b & s.mask) != 0U) return true; }
            }
        }
    }
    // (AISoundComponent HP is server-only 0,0 on clients — skipped; CorpseComp->bIsReadyForLoot is authoritative)
    // (bActive turns 0 on alive distant AI >100m — NOT a death flag; CorpseComp->bIsReadyForLoot is exact!)
    (void)ro; (void)ai_bactive_reliable;
    return false;
}

// =========================================================================
// UE4 3D Auto-Calibrated Skeleton Engine (ComponentToWorld + BoneArray + FinalRefBoneInfo)
// =========================================================================
// Arena Breakout ARM64 UE4 uses Non-Vectorized FTransform (sizeof=48, align=16):
//   +0x00..+0x0F: FQuat   Rotation    (qx, qy, qz, qw)
//   +0x10..+0x1B: FVector Translation (tx, ty, tz)
//   +0x1C..+0x27: FVector Scale3D     (sx, sy, sz)   <-- proven by ab_live_debug_3.txt M+0x700 & M+0x9B0!
//   +0x28..+0x2F: 8B alignment tail padding (uninitialized!)
struct FTransform48 {
    float qx, qy, qz, qw;
    float tx, ty, tz;
    float sx, sy, sz;
    float pad0, pad1;
};
static_assert(sizeof(FTransform48) == 48, "FTransform48 size");

static inline bool FTransformScaleOk(const FTransform48& t, float& out_sx, float& out_sy, float& out_sz, bool& is_simd) {
    // Prefer Non-Vectorized layout (+0x1C, +0x20, +0x24)
    if (std::isfinite(t.sx) && std::isfinite(t.sy) && std::isfinite(t.sz) &&
        std::fabs(t.sx - 1.0f) < 0.45f && std::fabs(t.sy - 1.0f) < 0.45f && std::fabs(t.sz - 1.0f) < 0.45f) {
        out_sx = t.sx; out_sy = t.sy; out_sz = t.sz; is_simd = false;
        return true;
    }
    // Fallback SIMD layout (+0x20, +0x24, +0x28)
    if (std::isfinite(t.sy) && std::isfinite(t.sz) && std::isfinite(t.pad0) &&
        std::fabs(t.sy - 1.0f) < 0.45f && std::fabs(t.sz - 1.0f) < 0.45f && std::fabs(t.pad0 - 1.0f) < 0.45f) {
        out_sx = t.sy; out_sy = t.sz; out_sz = t.pad0; is_simd = true;
        return true;
    }
    return false;
}

struct BonePair { int child = -1; int parent = -1; };

struct BoneIndexMap {
    bool valid = false;
    int32_t bone_count = 0;
    int32_t ref_count = 0;
    int head = -1, neck = -1, spine = -1, pelvis = -1;
    int l_sh = -1, l_el = -1, l_ha = -1;
    int r_sh = -1, r_el = -1, r_ha = -1;
    int l_hi = -1, l_kn = -1, l_fo = -1;
    int r_hi = -1, r_kn = -1, r_fo = -1;
    // Exact anatomically verified parent-child links (explicit limb chains verified via ParentIndex!)
    int pair_count = 0;
    BonePair pairs[kMaxSkelSegs]{};
    int max_bone_idx = 0;
    std::string summary;
};

struct SkeletonCalib {
    bool offsets_locked    = false;
    bool c2w_is_simd       = false;
    uint32_t c2w_off       = 0;
    uint32_t bone_arr_off  = 0;
    uint32_t ref_bones_off = 0; // Offset of FinalRefBoneInfo TArray inside USkeletalMesh
    int fail_streak        = 0;
    std::unordered_map<uint64_t, BoneIndexMap> skel_asset_cache;
    std::string diag       = "SCAN";
};

static inline void Ue4RotatorToQuat(float pitch_deg, float yaw_deg, float roll_deg,
                                    float& qx, float& qy, float& qz, float& qw) {
    const float hp = pitch_deg * (kDeg2Rad * 0.5f);
    const float hy = yaw_deg   * (kDeg2Rad * 0.5f);
    const float hr = roll_deg  * (kDeg2Rad * 0.5f);
    const float sp = std::sin(hp), cp = std::cos(hp);
    const float sy = std::sin(hy), cy = std::cos(hy);
    const float sr = std::sin(hr), cr = std::cos(hr);
    qx =  cr * sp * sy - sr * cp * cy;
    qy = -cr * sp * cy - sr * cp * sy;
    qz =  cr * cp * sy - sr * sp * cy;
    qw =  cr * cp * cy + sr * sp * sy;
}

static inline void QuatMul(float ax, float ay, float az, float aw,
                           float bx, float by, float bz, float bw,
                           float& ox, float& oy, float& oz, float& ow) {
    ox = aw * bx + ax * bw + ay * bz - az * by;
    oy = aw * by - ax * bz + ay * bw + az * bx;
    oz = aw * bz + ax * by - ay * bx + az * bw;
    ow = aw * bw - ax * bx - ay * by - az * bz;
}

static inline byte_mem::Vec3 QuatRotateVec(float qx, float qy, float qz, float qw, const byte_mem::Vec3& v) {
    const float tx = 2.0f * (qy * v.z - qz * v.y);
    const float ty = 2.0f * (qz * v.x - qx * v.z);
    const float tz = 2.0f * (qx * v.y - qy * v.x);
    return byte_mem::Vec3{
        v.x + qw * tx + (qy * tz - qz * ty),
        v.y + qw * ty + (qz * tx - qx * tz),
        v.z + qw * tz + (qx * ty - qy * tx)
    };
}

static inline byte_mem::Vec3 TransformBoneToWorld(const FTransform48& c2w, bool c2w_simd, const FTransform48& bone) {
    float sx = c2w_simd ? c2w.sy : c2w.sx;
    float sy = c2w_simd ? c2w.sz : c2w.sy;
    float sz = c2w_simd ? c2w.pad0 : c2w.sz;
    // Guard against SIMD Translation.W padding (+0x1C) corrupting bone X-scale on characters
    if (!std::isfinite(sx) || !std::isfinite(sy) || !std::isfinite(sz) ||
        sx < 0.5f || sx > 1.8f || sy < 0.5f || sy > 1.8f || sz < 0.5f || sz > 1.8f) {
        sx = 1.0f; sy = 1.0f; sz = 1.0f;
    }
    const byte_mem::Vec3 scaled{ bone.tx * sx, bone.ty * sy, bone.tz * sz };
    const byte_mem::Vec3 rot = QuatRotateVec(c2w.qx, c2w.qy, c2w.qz, c2w.qw, scaled);
    return byte_mem::Vec3{ c2w.tx + rot.x, c2w.ty + rot.y, c2w.tz + rot.z };
}

// Reconstructs CharacterMesh0 ComponentToWorld directly from RootComponent (+0x154/+0x160) * MeshRelative (+0x154/+0x160)!
static bool BuildMeshWorldFromRoot(const byte_mem::Client& cli, uint64_t root, uint64_t mesh,
                                   uint32_t loc_off, uint32_t rot_off, uint64_t c2w_off,
                                   const byte_mem::Vec3& root_pos, FTransform48& out_c2w,
                                   const float* fallback_root_quat = nullptr) {
    float rqx = 0.0f, rqy = 0.0f, rqz = 0.0f, rqw = 1.0f;
    bool got_root_q = false;
    // Prefer live RootComponent->ComponentToWorld.Rotation (+0x310) ONLY when normalized, non-identity, AND near root_pos!
    // (dc_a_diag_3.txt proved scrubbed +0x310 holds exact identity (0,0,0,1) while +0x160 holds live yaw -126.6 deg!)
    if (c2w_off >= 0x80ULL && c2w_off <= 0x6F0ULL) {
        FTransform48 rt{};
        if (cli.Read(root + c2w_off, rt)) {
            const float qn = rt.qx*rt.qx + rt.qy*rt.qy + rt.qz*rt.qz + rt.qw*rt.qw;
            const float q_vec = std::fabs(rt.qx) + std::fabs(rt.qy) + std::fabs(rt.qz);
            const bool t_ok = std::isfinite(rt.tx) && std::isfinite(rt.ty) && std::isfinite(rt.tz) &&
                              std::hypot(rt.tx - root_pos.x, rt.ty - root_pos.y) < 300.0f &&
                              std::fabs(rt.tz - root_pos.z) < 300.0f;
            if (std::isfinite(qn) && std::fabs(qn - 1.0f) < 0.15f && q_vec > 0.002f && t_ok) {
                rqx = rt.qx; rqy = rt.qy; rqz = rt.qz; rqw = rt.qw;
                got_root_q = true;
            }
        }
    }
    if (!got_root_q && fallback_root_quat != nullptr) {
        const float fq_vec = std::fabs(fallback_root_quat[0]) + std::fabs(fallback_root_quat[1]) + std::fabs(fallback_root_quat[2]);
        if (fq_vec > 0.002f) {
            rqx = fallback_root_quat[0]; rqy = fallback_root_quat[1];
            rqz = fallback_root_quat[2]; rqw = fallback_root_quat[3];
            got_root_q = true;
        }
    }
    if (!got_root_q) {
        float rrot[3] = { 0.0f, 0.0f, 0.0f };
        cli.ReadRaw(root + rot_off, rrot, sizeof(rrot));
        if (!std::isfinite(rrot[0]) || !std::isfinite(rrot[1]) || !std::isfinite(rrot[2])) {
            rrot[0] = rrot[1] = rrot[2] = 0.0f;
        }
        Ue4RotatorToQuat(rrot[0], rrot[1], rrot[2], rqx, rqy, rqz, rqw);
    }

    // Verified in dc_a_diag_3.txt (Root.Yaw=-126.6, Mesh.Yaw=-7.2, Weapon.Yaw=-143.2) & video_1.mp4 00:10.0 vs 00:10.5:
    // Arena Breakout's CharacterMesh0 skeleton is aligned at RelativeRotation=(0,0,0) (NOT -90 deg!).
    // Accept ALL valid finite RelativeRotation values including (0,0,0) so skeletons NEVER snap 90 deg when turning stops!
    float mloc[3] = { 0.0f, 0.0f, -88.0f };
    float mrot[3] = { 0.0f, 0.0f, 0.0f };
    float rd_loc[3] = {}, rd_rot[3] = {};
    if (cli.ReadRaw(mesh + loc_off, rd_loc, sizeof(rd_loc)) &&
        std::isfinite(rd_loc[0]) && std::isfinite(rd_loc[1]) && std::isfinite(rd_loc[2])) {
        const float mag = std::fabs(rd_loc[0]) + std::fabs(rd_loc[1]) + std::fabs(rd_loc[2]);
        if (mag > 0.5f && mag < 300.0f) {
            mloc[0] = rd_loc[0]; mloc[1] = rd_loc[1]; mloc[2] = rd_loc[2];
        }
    }
    if (cli.ReadRaw(mesh + rot_off, rd_rot, sizeof(rd_rot)) &&
        std::isfinite(rd_rot[0]) && std::isfinite(rd_rot[1]) && std::isfinite(rd_rot[2]) &&
        std::fabs(rd_rot[0]) <= 360.0f && std::fabs(rd_rot[1]) <= 360.0f && std::fabs(rd_rot[2]) <= 360.0f) {
        mrot[0] = rd_rot[0]; mrot[1] = rd_rot[1]; mrot[2] = rd_rot[2];
    }

    float mqx, mqy, mqz, mqw;
    Ue4RotatorToQuat(mrot[0], mrot[1], mrot[2], mqx, mqy, mqz, mqw);

    const byte_mem::Vec3 rel_w = QuatRotateVec(rqx, rqy, rqz, rqw, byte_mem::Vec3{ mloc[0], mloc[1], mloc[2] });
    QuatMul(rqx, rqy, rqz, rqw, mqx, mqy, mqz, mqw, out_c2w.qx, out_c2w.qy, out_c2w.qz, out_c2w.qw);
    out_c2w.tx = root_pos.x + rel_w.x;
    out_c2w.ty = root_pos.y + rel_w.y;
    out_c2w.tz = root_pos.z + rel_w.z;
    out_c2w.sx = 1.0f; out_c2w.sy = 1.0f; out_c2w.sz = 1.0f;
    out_c2w.pad0 = 1.0f; out_c2w.pad1 = 0.0f;
    return true;
}

static std::string ToLowerStr(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

static bool TryCalibrateMeshOffsets(const byte_mem::Client& cli, uint64_t mesh,
                                    const byte_mem::Vec3& root_pos, const RuntimeOffsets& ro, SkeletonCalib& sc) {
    if (sc.offsets_locked || !IsValidPtr(mesh)) return sc.offsets_locked;
    std::vector<uint8_t> mbuf(0x1400, 0U);
    for (size_t off = 0; off < mbuf.size(); off += 0x400) {
        const uint32_t sz = static_cast<uint32_t>(std::min<size_t>(0x400, mbuf.size() - off));
        cli.ReadRaw(mesh + off, mbuf.data() + off, sz);
    }

    // Optional inline C2W check (0x080..0x6F0); if not stored inline, Root*MeshRel builds C2W cleanly!
    if (sc.c2w_off == 0) {
        for (uint32_t off = 0x080U; off + 48U <= 0x6F0U; off += 0x04U) {
            FTransform48 t{};
            std::memcpy(&t, mbuf.data() + off, sizeof(t));
            const float qn = t.qx*t.qx + t.qy*t.qy + t.qz*t.qz + t.qw*t.qw;
            if (!std::isfinite(qn) || std::fabs(qn - 1.0f) > 0.08f) continue;
            if (!std::isfinite(t.tx) || !std::isfinite(t.ty) || !std::isfinite(t.tz)) continue;
            if (std::hypot(t.tx - root_pos.x, t.ty - root_pos.y) > 260.0f) continue;
            if (std::fabs(t.tz - root_pos.z) > 260.0f) continue;
            float sx = 1, sy = 1, sz = 1; bool simd = false;
            if (!FTransformScaleOk(t, sx, sy, sz, simd)) continue;
            sc.c2w_off = off;
            sc.c2w_is_simd = simd;
            break;
        }
    }

    auto check_bone_slot = [&](uint32_t off, int32_t& out_cnt) -> bool {
        out_cnt = 0;
        if (off + 16U > static_cast<uint32_t>(mbuf.size())) return false;
        uint64_t data = 0; int32_t cnt = 0, mx = 0;
        std::memcpy(&data, mbuf.data() + off, 8);
        std::memcpy(&cnt,  mbuf.data() + off + 8, 4);
        std::memcpy(&mx,   mbuf.data() + off + 12, 4);
        if (!IsValidPtr(data) || cnt < 20 || cnt > 512 || mx < cnt || mx > 1024) return false;
        FTransform48 b[6]{};
        if (!cli.ReadRaw(byte_mem::Client::UntagUserPtr(data), b, sizeof(b))) return false;
        int good = 0;
        for (int k = 0; k < 6; ++k) {
            const float qn = b[k].qx*b[k].qx + b[k].qy*b[k].qy + b[k].qz*b[k].qz + b[k].qw*b[k].qw;
            float sx = 1, sy = 1, sz = 1; bool simd = false;
            if (std::isfinite(qn) && std::fabs(qn - 1.0f) < 0.12f &&
                std::isfinite(b[k].tx) && std::isfinite(b[k].ty) && std::isfinite(b[k].tz) &&
                std::fabs(b[k].tx) + std::fabs(b[k].ty) + std::fabs(b[k].tz) < 5000.0f &&
                FTransformScaleOk(b[k], sx, sy, sz, simd)) {
                good++;
            }
        }
        if (good >= 3) { out_cnt = cnt; return true; }
        return false;
    };

    // 1. ALWAYS probe verified ro.mesh_bone_array (+0x700) first (prevents locking onto Lobby +0x9B0!)
    if (sc.bone_arr_off == 0 && ro.mesh_bone_array >= 0x580ULL && ro.mesh_bone_array + 0x20ULL <= mbuf.size()) {
        int32_t c0 = 0, c1 = 0;
        const uint32_t hint = static_cast<uint32_t>(ro.mesh_bone_array);
        if (check_bone_slot(hint, c0) || check_bone_slot(hint + 0x10U, c1)) {
            sc.bone_arr_off = hint;
        }
    }

    // 2. Fallback scan: prefer UE4's double-buffered pair (off & off+0x10 sharing identical bone count!)
    if (sc.bone_arr_off == 0) {
        uint32_t single_fb = 0;
        for (uint32_t off = 0x580U; off + 0x20U <= static_cast<uint32_t>(mbuf.size()); off += 8U) {
            int32_t c0 = 0, c1 = 0;
            if (!check_bone_slot(off, c0)) continue;
            if (check_bone_slot(off + 0x10U, c1) && c0 == c1) {
                sc.bone_arr_off = off;
                break;
            }
            if (single_fb == 0) single_fb = off;
        }
        if (sc.bone_arr_off == 0 && single_fb != 0) sc.bone_arr_off = single_fb;
    }

    // Lock as soon as BoneArray is found (uses inline C2W if found, else exact Root*MeshRel!)
    if (sc.bone_arr_off != 0) {
        sc.offsets_locked = true;
        char buf[48];
        if (sc.c2w_off != 0) std::snprintf(buf, sizeof(buf), "C2W+0x%X B+0x%X", sc.c2w_off, sc.bone_arr_off);
        else                 std::snprintf(buf, sizeof(buf), "ROOT+B+0x%X", sc.bone_arr_off);
        sc.diag = buf;
    }
    return sc.offsets_locked;
}

static bool IsHelperBoneName(const std::string& nm) {
    static const char* kBad[] = {
        "twist", "roll", "ik_", "_ik", "fk_", "_fk", "vb_", "ctrl", "driver", "helper",
        "corrective", "target", "pole", "effector", "weapon", "gun", "rifle", "pistol",
        "knife", "grenade", "mag", "sling", "prop", "finger", "thumb", "index", "middle",
        "ring", "pinky", "toe", "ball", "eye", "jaw", "face", "hair", "cloth", "bag",
        "pack", "pouch", "holster", "pad", "armor", "plate", "strap", "belt", "buckle",
        "collar", "skirt", "coat", "gear", "socket", "camera", "attach", "aim", "look",
        "vest", "helmet", "end", "nub", "dummy", "clavicle"
    };
    for (const char* b : kBad) if (nm.find(b) != std::string::npos) return true;
    return false;
}

// Token-boundary side matcher: prevents "_l" matching "_lowerarm"/"_leg" and "_r" matching "_root"/"_rib"!
static bool HasSideToken(const std::string& nm, char side) {
    const char* word = (side == 'l') ? "left" : "right";
    if (nm.find(word) != std::string::npos) return true;
    auto is_sep = [](char c) { return c == '_' || c == '-' || c == ' ' || c == '.'; };
    const size_t n = nm.size();
    for (size_t i = 0; i < n; ++i) {
        if (nm[i] != side) continue;
        const bool left_ok  = (i == 0) || is_sep(nm[i - 1]);
        const bool right_ok = (i + 1 == n) || is_sep(nm[i + 1]) || std::isdigit(static_cast<unsigned char>(nm[i + 1]));
        if (left_ok && right_ok) return true;
    }
    return false;
}

static bool IsBoneAncestor(const std::vector<int32_t>& parents, int child, int ancestor, int max_hops = 12) {
    if (child < 0 || ancestor < 0 || child == ancestor) return false;
    const int n = static_cast<int>(parents.size());
    int cur = (child < n) ? parents[static_cast<size_t>(child)] : -1;
    for (int h = 0; h < max_hops && cur >= 0 && cur < n; ++h) {
        if (cur == ancestor) return true;
        const int nxt = parents[static_cast<size_t>(cur)];
        if (nxt == cur) break;
        cur = nxt;
    }
    return false;
}

static bool ScanObjectForRefBoneInfo(const byte_mem::Client& cli, CachedFNamePool& fn,
                                     uint64_t obj_ptr, uint32_t scan_end, int32_t bone_count,
                                     uint32_t& io_ref_off, BoneIndexMap& out_bm) {
    if (!IsValidPtr(obj_ptr) || scan_end < 0x100U) return false;
    std::vector<uint8_t> buf(scan_end, 0U);
    for (size_t off = 0; off < buf.size(); off += 0x400) {
        cli.ReadRaw(obj_ptr + off, buf.data() + off, static_cast<uint32_t>(std::min<size_t>(0x400, buf.size() - off)));
    }

    auto parse_at = [&](uint32_t off, int32_t max_diff, BoneIndexMap& cand_bm) -> bool {
        if (off + 16U > buf.size()) return false;
        uint64_t data = 0; int32_t cnt = 0, mx = 0;
        std::memcpy(&data, buf.data() + off, 8);
        std::memcpy(&cnt,  buf.data() + off + 8, 4);
        std::memcpy(&mx,   buf.data() + off + 12, 4);
        if (!IsValidPtr(data) || cnt < 20 || cnt > 450 || mx < cnt || mx > 1024) return false;
        if (std::abs(cnt - bone_count) > max_diff) return false;
        data = byte_mem::Client::UntagUserPtr(data);

        for (uint32_t elem_sz : {12U, 16U}) {
            const int32_t read_cnt = std::min<int32_t>(cnt, 256);
            std::vector<uint8_t> raw(static_cast<size_t>(read_cnt) * elem_sz, 0U);
            if (!cli.ReadRaw(data, raw.data(), static_cast<uint32_t>(raw.size()))) continue;

            int32_t p0 = 0; uint32_t f0 = 0;
            std::memcpy(&f0, raw.data(), 4);
            std::memcpy(&p0, raw.data() + 8, 4);
            if (p0 != -1) continue;
            const std::string n0 = ToLowerStr(fn.Get(cli, f0));
            if (n0.empty() || n0 == "none") continue;

            std::vector<int32_t> parents(static_cast<size_t>(read_cnt), -1);
            std::vector<std::string> names(static_cast<size_t>(read_cnt));
            int valid_topo = 0;
            for (int32_t i = 0; i < read_cnt; ++i) {
                uint32_t fi = 0; int32_t par = -1;
                std::memcpy(&fi,  raw.data() + static_cast<size_t>(i) * elem_sz, 4);
                std::memcpy(&par, raw.data() + static_cast<size_t>(i) * elem_sz + 8, 4);
                parents[static_cast<size_t>(i)] = par;
                if (i == 0 || (par >= 0 && par < i)) valid_topo++;
                names[static_cast<size_t>(i)] = ToLowerStr(fn.Get(cli, fi));
            }
            if (valid_topo < (read_cnt * 3) / 4) continue;

            std::vector<int> c_head, c_neck, c_spine, c_pelvis;
            std::vector<int> c_lsh, c_lel, c_lha, c_rsh, c_rel, c_rha;
            std::vector<int> c_lhi, c_lkn, c_lfo, c_rhi, c_rkn, c_rfo;

            for (int32_t i = 0; i < read_cnt; ++i) {
                const std::string& nm = names[static_cast<size_t>(i)];
                if (nm.empty() || nm == "none" || IsHelperBoneName(nm)) continue;

                const bool is_l = HasSideToken(nm, 'l');
                const bool is_r = HasSideToken(nm, 'r');

                if (!is_l && !is_r) {
                    if (nm == "head" || nm == "b_head" || nm == "bip001_head" || nm == "bip01_head" ||
                        nm == "head_01" || (nm.rfind("head", 0) == 0 && nm.size() <= 7)) {
                        c_head.push_back(i);
                    } else if (nm == "neck" || nm == "neck_01" || nm == "b_neck" ||
                               nm == "bip001_neck" || nm == "bip01_neck" ||
                               nm.rfind("neck", 0) == 0 || nm.find("_neck") != std::string::npos) {
                        c_neck.push_back(i);
                    } else if (nm == "pelvis" || nm == "hips" || nm == "b_pelvis" ||
                               nm == "bip001_pelvis" || nm == "bip01_pelvis" ||
                               nm.find("pelvis") != std::string::npos) {
                        c_pelvis.push_back(i);
                    } else if (nm == "spine_03" || nm == "spine_02" || nm == "spine2" || nm == "ribcage" ||
                               nm == "chest" || nm == "bip001_spine2" || nm == "bip01_spine2" ||
                               nm.find("spine") != std::string::npos) {
                        c_spine.push_back(i);
                    }
                } else if (is_l && !is_r) {
                    if (nm.find("upperarm") != std::string::npos || nm.find("upper_arm") != std::string::npos || nm.find("shoulder") != std::string::npos) c_lsh.push_back(i);
                    else if (nm.find("lowerarm") != std::string::npos || nm.find("lower_arm") != std::string::npos || nm.find("forearm") != std::string::npos || nm.find("elbow") != std::string::npos) c_lel.push_back(i);
                    else if (nm.find("hand") != std::string::npos || nm.find("wrist") != std::string::npos) c_lha.push_back(i);
                    else if (nm.find("thigh") != std::string::npos || nm.find("upleg") != std::string::npos) c_lhi.push_back(i);
                    else if (nm.find("calf") != std::string::npos || nm.find("shin") != std::string::npos || nm.find("knee") != std::string::npos) c_lkn.push_back(i);
                    else if (nm.find("foot") != std::string::npos || nm.find("ankle") != std::string::npos) c_lfo.push_back(i);
                } else if (is_r && !is_l) {
                    if (nm.find("upperarm") != std::string::npos || nm.find("upper_arm") != std::string::npos || nm.find("shoulder") != std::string::npos) c_rsh.push_back(i);
                    else if (nm.find("lowerarm") != std::string::npos || nm.find("lower_arm") != std::string::npos || nm.find("forearm") != std::string::npos || nm.find("elbow") != std::string::npos) c_rel.push_back(i);
                    else if (nm.find("hand") != std::string::npos || nm.find("wrist") != std::string::npos) c_rha.push_back(i);
                    else if (nm.find("thigh") != std::string::npos || nm.find("upleg") != std::string::npos) c_rhi.push_back(i);
                    else if (nm.find("calf") != std::string::npos || nm.find("shin") != std::string::npos || nm.find("knee") != std::string::npos) c_rkn.push_back(i);
                    else if (nm.find("foot") != std::string::npos || nm.find("ankle") != std::string::npos) c_rfo.push_back(i);
                }
            }

            if (c_head.empty() || c_pelvis.empty()) continue;

            BoneIndexMap bm{};
            bm.bone_count = bone_count;
            bm.ref_count  = cnt;

            // Pick pelvis -> spine -> neck -> head along ONE connected hierarchy
            for (int p : c_pelvis) {
                for (int h : c_head) {
                    if (IsBoneAncestor(parents, h, p, 14)) { bm.pelvis = p; bm.head = h; break; }
                }
                if (bm.pelvis >= 0) break;
            }
            if (bm.pelvis < 0) { bm.pelvis = c_pelvis[0]; bm.head = c_head[0]; }

            // Neck: ancestor of head & descendant of pelvis
            for (int n : c_neck) {
                if (IsBoneAncestor(parents, bm.head, n, 4) && IsBoneAncestor(parents, n, bm.pelvis, 10)) { bm.neck = n; break; }
            }
            if (bm.neck < 0 && !c_neck.empty()) bm.neck = c_neck[0];

            // Spine: highest spine bone that is ancestor of neck/head & descendant of pelvis
            const int spine_child = (bm.neck >= 0) ? bm.neck : bm.head;
            for (int s : c_spine) {
                if (IsBoneAncestor(parents, spine_child, s, 8) && IsBoneAncestor(parents, s, bm.pelvis, 8)) {
                    bm.spine = s; // later spine index = higher chest/spine_03
                }
            }
            if (bm.spine < 0 && !c_spine.empty()) bm.spine = c_spine.back();

            // Helper to pick an anatomically chained limb (root -> mid -> tip) verified by ParentIndex!
            auto pick_limb = [&](const std::vector<int>& r_cands, const std::vector<int>& m_cands,
                                 const std::vector<int>& t_cands, int anchor, int& out_r, int& out_m, int& out_t) {
                for (int r : r_cands) {
                    if (anchor >= 0 && !IsBoneAncestor(parents, r, anchor, 8)) continue;
                    for (int m : m_cands) {
                        if (!IsBoneAncestor(parents, m, r, 4)) continue;
                        for (int t : t_cands) {
                            if (!IsBoneAncestor(parents, t, m, 4)) continue;
                            out_r = r; out_m = m; out_t = t;
                            return;
                        }
                        if (out_r < 0) { out_r = r; out_m = m; }
                    }
                    if (out_r < 0) out_r = r;
                }
                // Fallback without strict anchor if clavicles attach elsewhere
                if (out_r < 0) {
                    for (int r : r_cands) {
                        for (int m : m_cands) {
                            if (!IsBoneAncestor(parents, m, r, 4)) continue;
                            for (int t : t_cands) {
                                if (!IsBoneAncestor(parents, t, m, 4)) continue;
                                out_r = r; out_m = m; out_t = t;
                                return;
                            }
                            if (out_r < 0) { out_r = r; out_m = m; }
                        }
                    }
                }
            };

            const int arm_anchor = (bm.spine >= 0) ? bm.spine : bm.pelvis;
            pick_limb(c_lsh, c_lel, c_lha, arm_anchor, bm.l_sh, bm.l_el, bm.l_ha);
            pick_limb(c_rsh, c_rel, c_rha, arm_anchor, bm.r_sh, bm.r_el, bm.r_ha);
            pick_limb(c_lhi, c_lkn, c_lfo, bm.pelvis,  bm.l_hi, bm.l_kn, bm.l_fo);
            pick_limb(c_rhi, c_rkn, c_rfo, bm.pelvis,  bm.r_hi, bm.r_kn, bm.r_fo);

            auto add_pair = [&](int a, int b) {
                if (a >= 0 && b >= 0 && a != b && bm.pair_count < kMaxSkelSegs) {
                    bm.pairs[bm.pair_count++] = BonePair{ a, b };
                }
            };
            const int upper_hub = (bm.neck >= 0) ? bm.neck : ((bm.spine >= 0) ? bm.spine : bm.head);
            if (bm.neck >= 0) add_pair(bm.head, bm.neck);
            if (bm.neck >= 0 && bm.spine >= 0) add_pair(bm.neck, bm.spine);
            else if (bm.spine >= 0) add_pair(bm.head, bm.spine);
            if (bm.spine >= 0) add_pair(bm.spine, bm.pelvis);
            else add_pair(upper_hub, bm.pelvis);

            // Explicit limb chains (never connects hand straight to pelvis or skips joints!)
            add_pair(bm.l_sh, upper_hub); add_pair(bm.l_el, bm.l_sh); add_pair(bm.l_ha, bm.l_el);
            add_pair(bm.r_sh, upper_hub); add_pair(bm.r_el, bm.r_sh); add_pair(bm.r_ha, bm.r_el);
            add_pair(bm.l_hi, bm.pelvis); add_pair(bm.l_kn, bm.l_hi); add_pair(bm.l_fo, bm.l_kn);
            add_pair(bm.r_hi, bm.pelvis); add_pair(bm.r_kn, bm.r_hi); add_pair(bm.r_fo, bm.r_kn);

            const int core[16] = {
                bm.head, bm.neck, bm.spine, bm.pelvis,
                bm.l_sh, bm.l_el, bm.l_ha, bm.r_sh, bm.r_el, bm.r_ha,
                bm.l_hi, bm.l_kn, bm.l_fo, bm.r_hi, bm.r_kn, bm.r_fo
            };
            for (int id : core) if (id > bm.max_bone_idx) bm.max_bone_idx = id;

            if (bm.pair_count >= 6 && bm.max_bone_idx < bone_count) {
                auto bn = [&](int idx) -> const char* {
                    return (idx >= 0 && idx < read_cnt) ? names[static_cast<size_t>(idx)].c_str() : "-";
                };
                char sbuf[256];
                std::snprintf(sbuf, sizeof(sbuf),
                    "ref=%d/arr=%d off=+0x%X H=%d(%s) N=%d(%s) S=%d(%s) P=%d(%s) LA=(%d,%d,%d) RA=(%d,%d,%d) LL=(%d,%d,%d) RL=(%d,%d,%d)",
                    cnt, bone_count, off,
                    bm.head, bn(bm.head), bm.neck, bn(bm.neck), bm.spine, bn(bm.spine), bm.pelvis, bn(bm.pelvis),
                    bm.l_sh, bm.l_el, bm.l_ha, bm.r_sh, bm.r_el, bm.r_ha,
                    bm.l_hi, bm.l_kn, bm.l_fo, bm.r_hi, bm.r_kn, bm.r_fo);
                bm.summary = sbuf;
                bm.valid = true;
                cand_bm = std::move(bm);
                return true;
            }
        }
        return false;
    };

    // Fast path: cached offset ONLY if exact count matches
    if (io_ref_off != 0) {
        BoneIndexMap cached_bm{};
        if (parse_at(io_ref_off, 0, cached_bm)) {
            out_bm = std::move(cached_bm);
            return true;
        }
    }

    // Pass 1: EXACT cnt == bone_count — take the LAST match in USkeletalMesh so FinalRefBoneInfo wins over RawRefBoneInfo!
    bool found_exact = false;
    uint32_t exact_off = 0;
    BoneIndexMap exact_bm{};
    for (uint32_t off = 0x040U; off + 16U <= scan_end; off += 8U) {
        BoneIndexMap tmp{};
        if (parse_at(off, 0, tmp)) {
            if (!found_exact || tmp.pair_count >= exact_bm.pair_count) {
                exact_bm = std::move(tmp);
                exact_off = off;
                found_exact = true;
            }
        }
    }
    if (found_exact) {
        io_ref_off = exact_off;
        out_bm = std::move(exact_bm);
        return true;
    }

    // Pass 2: Close count fallback (<= 16 bones delta) — pick closest count & highest pair_count
    bool found_close = false;
    int32_t best_diff = 999;
    uint32_t close_off = 0;
    BoneIndexMap close_bm{};
    for (uint32_t off = 0x040U; off + 16U <= scan_end; off += 8U) {
        BoneIndexMap tmp{};
        if (parse_at(off, 16, tmp)) {
            const int32_t diff = std::abs(tmp.ref_count - bone_count);
            if (!found_close || diff < best_diff || (diff == best_diff && tmp.pair_count >= close_bm.pair_count)) {
                close_bm = std::move(tmp);
                close_off = off;
                best_diff = diff;
                found_close = true;
            }
        }
    }
    if (found_close) {
        io_ref_off = close_off;
        out_bm = std::move(close_bm);
        return true;
    }
    return false;
}

static const BoneIndexMap* ResolveBoneMapForMesh(const byte_mem::Client& cli, CachedFNamePool& fn,
                                                 uint64_t mesh, int32_t bone_count,
                                                 const GlobalReflectionCache& gr, SkeletonCalib& sc) {
    if (gr.skel_mesh_asset_off == 0 || bone_count < 20 || bone_count > 512) return nullptr;
    uint64_t skel_asset = 0;
    if (!cli.Read<uint64_t>(mesh + gr.skel_mesh_asset_off, skel_asset) || !IsValidPtr(skel_asset)) return nullptr;
    skel_asset = byte_mem::Client::UntagUserPtr(skel_asset);

    auto it = sc.skel_asset_cache.find(skel_asset);
    if (it != sc.skel_asset_cache.end()) return it->second.valid ? &it->second : nullptr;

    BoneIndexMap bm{};
    bool ok = ScanObjectForRefBoneInfo(cli, fn, skel_asset, 0x580U, bone_count, sc.ref_bones_off, bm);

    // Fallback: follow USkeletalMesh::Skeleton (USkeleton*) if FinalRefBoneInfo wasn't directly on USkeletalMesh
    if (!ok) {
        uint64_t sm_cls = 0;
        if (cli.Read<uint64_t>(skel_asset + g_rt_layout.uobj_cls, sm_cls) && IsValidPtr(sm_cls)) {
            uint32_t sk_off = 0;
            ScanClassFFields(cli, fn, sm_cls, 4,
                [&](const std::string&, const std::string& pnm, const std::string& ptp, uint32_t off, uint8_t) {
                    if (sk_off == 0 && pnm == "Skeleton" && ptp == "ObjectProperty") sk_off = off;
                });
            if (sk_off != 0) {
                uint64_t uskel = 0;
                if (cli.Read<uint64_t>(skel_asset + sk_off, uskel) && IsValidPtr(uskel)) {
                    uint32_t tmp_off = 0;
                    ok = ScanObjectForRefBoneInfo(cli, fn, byte_mem::Client::UntagUserPtr(uskel), 0x400U, bone_count, tmp_off, bm);
                }
            }
        }
    }

    if (ok) {
        char db[48];
        std::snprintf(db, sizeof(db), "OK(B+0x%X)", sc.bone_arr_off);
        sc.diag = db;
    }
    auto ins = sc.skel_asset_cache.emplace(skel_asset, bm).first;
    return ins->second.valid ? &ins->second : nullptr;
}

struct PoseSig {
    bool valid = false;
    byte_mem::Vec3 l_hand{};
    byte_mem::Vec3 r_hand{};
    byte_mem::Vec3 head{};
};

static void ReadCharacterSkeleton(const byte_mem::Client& cli, CachedFNamePool& fn,
                                  uint64_t pawn, uint64_t root, const CachedClassMeta& cm,
                                  const GlobalReflectionCache& gr, const RuntimeOffsets& ro,
                                  uint32_t loc_off, SkeletonCalib& sc, ActorSnap& out,
                                  const float* fallback_root_quat = nullptr,
                                  PoseSig* out_pose = nullptr) {
    uint64_t mesh = 0;
    if (!cli.Read<uint64_t>(pawn + cm.mesh_off, mesh) || !IsValidPtr(mesh)) return;
    mesh = byte_mem::Client::UntagUserPtr(mesh);

    // Seed verified INI/header C2W (+0x310) & BoneArray (+0x700) before fallback scanning
    if (!sc.offsets_locked) {
        if (sc.c2w_off == 0 && ro.mesh_comp_to_world >= 0x80ULL && ro.mesh_comp_to_world <= 0x6F0ULL) {
            FTransform48 probe_c2w{};
            if (cli.Read(mesh + ro.mesh_comp_to_world, probe_c2w)) {
                const float qn = probe_c2w.qx*probe_c2w.qx + probe_c2w.qy*probe_c2w.qy +
                                 probe_c2w.qz*probe_c2w.qz + probe_c2w.qw*probe_c2w.qw;
                float sx = 1, sy = 1, sz = 1; bool simd = false;
                if (std::isfinite(qn) && std::fabs(qn - 1.0f) < 0.10f &&
                    std::isfinite(probe_c2w.tx) && std::isfinite(probe_c2w.ty) && std::isfinite(probe_c2w.tz) &&
                    std::hypot(probe_c2w.tx - out.pos.x, probe_c2w.ty - out.pos.y) < 260.0f &&
                    std::fabs(probe_c2w.tz - out.pos.z) < 260.0f &&
                    FTransformScaleOk(probe_c2w, sx, sy, sz, simd)) {
                    sc.c2w_off = static_cast<uint32_t>(ro.mesh_comp_to_world);
                    sc.c2w_is_simd = simd;
                }
            }
        }
        if (!TryCalibrateMeshOffsets(cli, mesh, out.pos, ro, sc)) return;
    }

    // If C2W offset wasn't captured during initial lock (e.g. first character had C2W scrubbed),
    // always probe live Mesh->ComponentToWorld (+0x310) directly so we get UE4's exact world mesh transform!
    const uint32_t try_c2w_off = (sc.c2w_off != 0) ? sc.c2w_off
        : ((ro.mesh_comp_to_world >= 0x80ULL && ro.mesh_comp_to_world <= 0x6F0ULL)
            ? static_cast<uint32_t>(ro.mesh_comp_to_world) : 0U);

    FTransform48 c2w{};
    bool use_simd = sc.c2w_is_simd;
    bool c2w_valid = false;
    if (try_c2w_off != 0) {
        FTransform48 rd{};
        if (cli.Read(mesh + try_c2w_off, rd)) {
            const float qn = rd.qx*rd.qx + rd.qy*rd.qy + rd.qz*rd.qz + rd.qw*rd.qw;
            const float q_vec = std::fabs(rd.qx) + std::fabs(rd.qy) + std::fabs(rd.qz);
            if (std::isfinite(qn) && std::fabs(qn - 1.0f) < 0.12f && q_vec > 0.002f &&
                std::isfinite(rd.tx) && std::isfinite(rd.ty) && std::isfinite(rd.tz) &&
                std::hypot(rd.tx - out.pos.x, rd.ty - out.pos.y) < 260.0f &&
                std::fabs(rd.tz - out.pos.z) < 260.0f) {
                float tsx = 1, tsy = 1, tsz = 1; bool tsimd = false;
                if (FTransformScaleOk(rd, tsx, tsy, tsz, tsimd)) {
                    use_simd = tsimd;
                    if (sc.c2w_off == 0) { sc.c2w_off = try_c2w_off; sc.c2w_is_simd = tsimd; }
                }
                c2w = rd;
                c2w_valid = true;
            }
        }
    }
    if (!c2w_valid) {
        const uint32_t eff_rot_off = gr.has_scene_rot ? gr.scene_rel_rot_off : static_cast<uint32_t>(ro.scene_rel_rot);
        if (!BuildMeshWorldFromRoot(cli, root, mesh, loc_off, eff_rot_off, ro.mesh_comp_to_world, out.pos, c2w, fallback_root_quat)) return;
        use_simd = false;
    }

    // Read UE4 double-buffered ComponentSpaceTransformsArray ([0] at +0x700, [1] at +0x710)
    // Prefer UE4's active CurrentReadComponentTransforms index (+0x24) when paired with EditIndex (+0x20 == 1-ReadIndex)!
    struct BoneArr { uint64_t data; int32_t cnt; int32_t mx; };
    uint32_t primary_off = sc.bone_arr_off;
    uint32_t alt_off     = sc.bone_arr_off + 0x10U;
    {
        int32_t idxs[2] = { -1, -1 };
        if (cli.ReadRaw(mesh + sc.bone_arr_off + 0x20U, idxs, sizeof(idxs)) &&
            (idxs[1] == 0 || idxs[1] == 1) && (idxs[0] == 1 - idxs[1])) {
            primary_off = sc.bone_arr_off + static_cast<uint32_t>(idxs[1]) * 0x10U;
            alt_off     = sc.bone_arr_off + static_cast<uint32_t>(1 - idxs[1]) * 0x10U;
        }
    }
    BoneArr barr{};
    if (!cli.Read(mesh + primary_off, barr) || !IsValidPtr(barr.data) || barr.cnt < 20 || barr.cnt > 512) {
        std::swap(primary_off, alt_off);
        if (!cli.Read(mesh + primary_off, barr) || !IsValidPtr(barr.data) || barr.cnt < 20 || barr.cnt > 512) {
            if (++sc.fail_streak >= 25 && sc.bone_arr_off != static_cast<uint32_t>(ro.mesh_bone_array)) {
                sc.offsets_locked = false;
                sc.bone_arr_off = 0;
                sc.fail_streak = 0;
                sc.diag = "RESCAN";
            }
            return;
        }
    }
    sc.fail_streak = 0;
    barr.data = byte_mem::Client::UntagUserPtr(barr.data);

    const BoneIndexMap* bm = ResolveBoneMapForMesh(cli, fn, mesh, barr.cnt, gr, sc);
    if (!bm || !bm->valid || bm->max_bone_idx >= barr.cnt || bm->max_bone_idx > 400) return;

    std::vector<FTransform48> bones(static_cast<size_t>(bm->max_bone_idx + 1));
    if (!cli.ReadRaw(barr.data, bones.data(), static_cast<uint32_t>(bones.size() * sizeof(FTransform48)))) return;

    // If buffer [0] has collapsed/stale head-pelvis distance, try sibling double-buffer [1] (+0x10)!
    if (bm->head >= 0 && bm->pelvis >= 0) {
        const auto& hb = bones[static_cast<size_t>(bm->head)];
        const auto& pb = bones[static_cast<size_t>(bm->pelvis)];
        const float hp_d = std::sqrt((hb.tx - pb.tx)*(hb.tx - pb.tx) + (hb.ty - pb.ty)*(hb.ty - pb.ty) + (hb.tz - pb.tz)*(hb.tz - pb.tz));
        if (!std::isfinite(hp_d) || hp_d < 15.0f || hp_d > 140.0f) {
            BoneArr alt{};
            if (cli.Read(mesh + alt_off, alt) && IsValidPtr(alt.data) && alt.cnt > bm->max_bone_idx) {
                cli.ReadRaw(byte_mem::Client::UntagUserPtr(alt.data), bones.data(),
                            static_cast<uint32_t>(bones.size() * sizeof(FTransform48)));
            }
        }
    }

    auto bone_w = [&](int idx, byte_mem::Vec3& wout) -> bool {
        if (idx < 0 || idx > bm->max_bone_idx) return false;
        const auto& b = bones[static_cast<size_t>(idx)];
        if (!std::isfinite(b.tx) || !std::isfinite(b.ty) || !std::isfinite(b.tz)) return false;
        wout = TransformBoneToWorld(c2w, use_simd, b);
        if (!std::isfinite(wout.x) || !std::isfinite(wout.y) || !std::isfinite(wout.z)) return false;
        const float dx = wout.x - out.pos.x, dy = wout.y - out.pos.y, dz = wout.z - out.pos.z;
        return (dx*dx + dy*dy + dz*dz) <= (240.0f * 240.0f);
    };

    byte_mem::Vec3 hp{}, lfp{}, rfp{};
    if (bone_w(bm->head, hp)) { out.head_pos = hp; out.has_head_bone = true; }
    const bool lf_ok = bone_w(bm->l_fo, lfp);
    const bool rf_ok = bone_w(bm->r_fo, rfp);
    if (lf_ok && rf_ok) {
        out.foot_pos = { (lfp.x + rfp.x) * 0.5f, (lfp.y + rfp.y) * 0.5f, std::min(lfp.z, rfp.z) };
        out.has_foot_bone = true;
    } else if (lf_ok) { out.foot_pos = lfp; out.has_foot_bone = true; }
    else if (rf_ok)   { out.foot_pos = rfp; out.has_foot_bone = true; }

    // Capture component-space hand & head positions for looting/healing animation liveness (0 extra ioctls!)
    if (out_pose) {
        auto grab_local = [&](int idx, byte_mem::Vec3& dst) -> bool {
            if (idx < 0 || idx > bm->max_bone_idx) return false;
            const auto& b = bones[static_cast<size_t>(idx)];
            if (!std::isfinite(b.tx) || !std::isfinite(b.ty) || !std::isfinite(b.tz)) return false;
            dst = { b.tx, b.ty, b.tz };
            return true;
        };
        const bool lh = grab_local(bm->l_ha, out_pose->l_hand);
        const bool rh = grab_local(bm->r_ha, out_pose->r_hand);
        const bool hd = grab_local(bm->head, out_pose->head);
        out_pose->valid = (lh || rh || hd);
    }

    // Draw ONLY anatomically verified ParentIndex pairs (zero crossed limbs / zero spaghetti!)
    for (int pi = 0; pi < bm->pair_count && out.bone_seg_count < kMaxSkelSegs; ++pi) {
        byte_mem::Vec3 p1{}, p2{};
        if (!bone_w(bm->pairs[pi].child, p1) || !bone_w(bm->pairs[pi].parent, p2)) continue;
        const float d = std::sqrt((p1.x - p2.x)*(p1.x - p2.x) + (p1.y - p2.y)*(p1.y - p2.y) + (p1.z - p2.z)*(p1.z - p2.z));
        if (d < 3.0f || d > 68.0f) continue;
        out.bone_segs[out.bone_seg_count++] = BoneSeg3D{ p1, p2 };
    }
}

// Lightweight 3-bone hand/head probe used ONLY when Skeleton ESP is OFF on motionless decoyed PMCs!
static void ReadRemoteHandPoseSig(const byte_mem::Client& cli, CachedFNamePool& fn,
                                  uint64_t pawn, const CachedClassMeta& cm,
                                  const GlobalReflectionCache& gr, SkeletonCalib& sc,
                                  PoseSig& out_pose) {
    out_pose = PoseSig{};
    if (!sc.offsets_locked || sc.bone_arr_off == 0) return;
    uint64_t mesh = 0;
    if (!cli.Read<uint64_t>(pawn + cm.mesh_off, mesh) || !IsValidPtr(mesh)) return;
    mesh = byte_mem::Client::UntagUserPtr(mesh);

    struct BoneArr { uint64_t data; int32_t cnt; int32_t mx; };
    uint32_t primary_off = sc.bone_arr_off;
    uint32_t alt_off     = sc.bone_arr_off + 0x10U;
    int32_t idxs[2] = { -1, -1 };
    if (cli.ReadRaw(mesh + sc.bone_arr_off + 0x20U, idxs, sizeof(idxs)) &&
        (idxs[1] == 0 || idxs[1] == 1) && (idxs[0] == 1 - idxs[1])) {
        primary_off = sc.bone_arr_off + static_cast<uint32_t>(idxs[1]) * 0x10U;
        alt_off     = sc.bone_arr_off + static_cast<uint32_t>(1 - idxs[1]) * 0x10U;
    }
    BoneArr barr{};
    if (!cli.Read(mesh + primary_off, barr) || !IsValidPtr(barr.data) || barr.cnt < 20 || barr.cnt > 512) {
        if (!cli.Read(mesh + alt_off, barr) || !IsValidPtr(barr.data) || barr.cnt < 20 || barr.cnt > 512) return;
    }
    barr.data = byte_mem::Client::UntagUserPtr(barr.data);

    const BoneIndexMap* bm = ResolveBoneMapForMesh(cli, fn, mesh, barr.cnt, gr, sc);
    if (!bm || !bm->valid || bm->max_bone_idx >= barr.cnt) return;

    auto read_one = [&](int idx, byte_mem::Vec3& dst) -> bool {
        if (idx < 0 || idx >= barr.cnt) return false;
        FTransform48 b{};
        if (!cli.Read(barr.data + static_cast<uint64_t>(idx) * sizeof(FTransform48), b)) return false;
        if (!std::isfinite(b.tx) || !std::isfinite(b.ty) || !std::isfinite(b.tz)) return false;
        dst = { b.tx, b.ty, b.tz };
        return true;
    };
    const bool lh = read_one(bm->l_ha, out_pose.l_hand);
    const bool rh = read_one(bm->r_ha, out_pose.r_hand);
    const bool hd = read_one(bm->head, out_pose.head);
    out_pose.valid = (lh || rh || hd);
}

static inline void BuildUe4CameraAxes(Ue4Camera& cam) {
    const float rad_p = cam.pitch * kDeg2Rad;
    const float rad_y = cam.yaw   * kDeg2Rad;
    const float rad_r = cam.roll  * kDeg2Rad;
    const float sp = std::sin(rad_p), cp = std::cos(rad_p);
    const float sy = std::sin(rad_y), cy = std::cos(rad_y);
    const float sr = std::sin(rad_r), cr = std::cos(rad_r);

    cam.fwd   = { cp * cy, cp * sy, sp };
    cam.right = { sr * sp * cy - cr * sy, sr * sp * sy + cr * cy, -sr * cp };
    cam.up    = { -(cr * sp * cy + sr * sy), cy * sr - cr * sp * sy, cr * cp };
}

static inline bool ProjectUE4(const Ue4Camera& cam, const byte_mem::Vec3& world,
                              float sw, float sh, float& out_sx, float& out_sy, float& out_depth,
                              int aspect_mode = 0) {
    if (!cam.valid) return false;
    const float dx = world.x - cam.loc.x;
    const float dy = world.y - cam.loc.y;
    const float dz = world.z - cam.loc.z;

    const float tz = dx * cam.fwd.x   + dy * cam.fwd.y   + dz * cam.fwd.z;
    const float tx = dx * cam.right.x + dy * cam.right.y + dz * cam.right.z;
    const float ty = dx * cam.up.x    + dy * cam.up.y    + dz * cam.up.z;

    out_depth = tz;
    if (!std::isfinite(tz) || tz < 1.0f) return false;

    const float half_w = sw * 0.5f;
    const float half_h = sh * 0.5f;
    const float tan_hf = std::tan(std::clamp(cam.fov, 2.0f, 140.0f) * 0.5f * kDeg2Rad);
    if (tan_hf < 0.005f) return false;

    // On ultrawide Android displays (e.g. 2712x1220 = 2.223), UE4 MaintainYFOV uses a 16:9 horizontal reference
    const bool use_yfov_169 = (aspect_mode == 2) || (aspect_mode == 0 && (sw / std::max(1.0f, sh)) > 1.85f);
    const float ref_half_w = use_yfov_169 ? (half_h * (16.0f / 9.0f)) : half_w;
    const float focal = ref_half_w / tan_hf;

    out_sx = half_w + (tx * focal) / tz;
    out_sy = half_h - (ty * focal) / tz;
    return std::isfinite(out_sx) && std::isfinite(out_sy);
}

static std::string ReadUe4FString(const byte_mem::Client& cli, uint64_t fstr_addr, size_t max_chars = 32) {
    struct { uint64_t data; int32_t cnt; int32_t max; } fs{};
    if (!cli.Read(fstr_addr, fs) || !IsValidPtr(fs.data) || fs.cnt <= 1 || fs.cnt > 128) return "";
    fs.data = byte_mem::Client::UntagUserPtr(fs.data);
    const size_t n = std::min<size_t>(static_cast<size_t>(fs.cnt - 1), max_chars);
    std::vector<uint16_t> u16(n, 0);
    if (!cli.ReadRaw(fs.data, u16.data(), static_cast<uint32_t>(n * sizeof(uint16_t)))) return "";
    std::string out;
    out.reserve(n);
    for (uint16_t ch : u16) {
        if (ch == 0) break;
        if (ch < 0x80) out.push_back(static_cast<char>(ch));
        else if (ch < 0x800) {
            out.push_back(static_cast<char>(0xC0 | (ch >> 6)));
            out.push_back(static_cast<char>(0x80 | (ch & 0x3F)));
        } else {
            out.push_back(static_cast<char>(0xE0 | (ch >> 12)));
            out.push_back(static_cast<char>(0x80 | ((ch >> 6) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | (ch & 0x3F)));
        }
    }
    return out;
}


// Converts UTF-8 player names to crisp ASCII for our Latin StudioFonts atlas (prevents '??????' boxes!)
static std::string SanitizeDisplayName(const std::string& utf8, const char* fallback) {
    std::string out;
    out.reserve(std::min<size_t>(utf8.size(), 20U));
    size_t non_ascii_bytes = 0;
    size_t alnum_cnt = 0;
    bool prev_space = true;
    for (unsigned char c : utf8) {
        if (c >= 0x20 && c <= 0x7E) {
            if (c == ' ') {
                if (!prev_space && !out.empty()) { out.push_back(' '); prev_space = true; }
            } else {
                out.push_back(static_cast<char>(c));
                if (std::isalnum(c)) alnum_cnt++;
                prev_space = false;
            }
        } else {
            non_ascii_bytes++;
            if (!prev_space && !out.empty()) { out.push_back(' '); prev_space = true; }
        }
        if (out.size() >= 18U) break;
    }
    while (!out.empty() && out.back() == ' ') out.pop_back();
    (void)non_ascii_bytes;
    if (alnum_cnt < 2) {
        return std::string(fallback);
    }
    return out;
}

static std::string CleanClassLabel(const std::string& cls) {
    std::string s = cls;
    if (s.rfind("BP_", 0) == 0) s = s.substr(3);
    else if (s.rfind("BPC_", 0) == 0) s = s.substr(4);
    else if (s.rfind("SG", 0) == 0 && s.size() > 4) s = s.substr(2);
    if (s.size() > 2 && s.substr(s.size() - 2) == "_C") s.resize(s.size() - 2);
    const char* suffixes[] = { "_Uam", "Base", "Template" };
    for (const char* suf : suffixes) {
        const size_t slen = std::strlen(suf);
        if (s.size() > slen + 3 && s.compare(s.size() - slen, slen, suf) == 0) s.resize(s.size() - slen);
    }
    if (s.size() > 22) s.resize(22);
    return s;
}

static std::string SplitCamelCase(const std::string& in) {
    std::string out;
    out.reserve(in.size() + 6);
    for (size_t i = 0; i < in.size(); ++i) {
        const char c = in[i];
        if (c == '_') {
            if (!out.empty() && out.back() != ' ') out.push_back(' ');
            continue;
        }
        if (i > 0 && std::isupper(static_cast<unsigned char>(c))) {
            const char prev = in[i - 1];
            const bool prev_lower = std::islower(static_cast<unsigned char>(prev)) != 0;
            const bool next2_lower = (i + 2 < in.size()) &&
                (std::islower(static_cast<unsigned char>(in[i + 1])) != 0) &&
                (std::islower(static_cast<unsigned char>(in[i + 2])) != 0);
            if ((prev_lower || (std::isupper(static_cast<unsigned char>(prev)) && next2_lower)) &&
                !out.empty() && out.back() != ' ') {
                out.push_back(' ');
            }
        }
        out.push_back(c);
    }
    while (!out.empty() && out.back() == ' ') out.pop_back();
    return out;
}

static std::string FormatCleanLootName(const std::string& raw) {
    std::string s = raw;
    // Strip trailing _C_0, _0, _12, digits
    if (s.size() > 2 && s.substr(s.size() - 2) == "_C") s.resize(s.size() - 2);
    while (!s.empty() && std::isdigit(static_cast<unsigned char>(s.back()))) s.pop_back();
    if (!s.empty() && s.back() == '_') s.pop_back();
    if (s.size() > 2 && s.substr(s.size() - 2) == "_C") s.resize(s.size() - 2);

    // Strip technical prefixes
    const char* prefixes[] = {
        "LootLoose_", "Inventory_", "Loot_", "BP_Bag_", "BP_Vest_", "BP_Helmet_",
        "BP_Armor_", "BP_Weapon_", "BP_Stock_", "BP_Mount_", "BP_Mag_", "BP_Scope_",
        "BP_MuzzleAdapter_", "BP_Muzzle_", "BP_Med_", "BP_Drug_", "BP_Drink_",
        "BP_Food_", "BP_Misc_", "BP_Junk_", "BP_Tool_", "BP_Key_", "BP_Ammo_",
        "BP_", "BPC_", "SG", "UA"
    };
    for (const char* pre : prefixes) {
        const size_t pl = std::strlen(pre);
        if (s.size() > pl + 2 && s.compare(0, pl, pre) == 0) {
            s = s.substr(pl);
            break;
        }
    }

    // Strip leading numeric ID + optional underscore (e.g. "015_SportBag" -> "SportBag", "006_GrenadeBox" -> "GrenadeBox")
    size_t idx = 0;
    while (idx < s.size() && std::isdigit(static_cast<unsigned char>(s[idx]))) idx++;
    if (idx >= 2 && idx < s.size()) {
        if (s[idx] == '_') idx++;
        s = s.substr(idx);
    }

    // Strip trailing _Uam / Base / Template / Piecemeal suffixes (preserve model numbers like AN94 / M4A1 / AK74!)
    const char* suffixes[] = { "_Uam", "Base", "Template", "Piecemeal" };
    for (const char* suf : suffixes) {
        const size_t sl = std::strlen(suf);
        if (s.size() > sl + 2 && s.compare(s.size() - sl, sl, suf) == 0) s.resize(s.size() - sl);
    }

    // Friendly clean labels for Arena Breakout map containers & common loot
    const std::string sl = ToLowerStr(s);
    if (sl.find("sportbag") != std::string::npos || sl.find("gymbag") != std::string::npos) return "Sport Bag";
    if (sl.find("toolbox") != std::string::npos) return "Tool Box";
    if (sl.find("grenadebox") != std::string::npos) return "Grenade Box";
    if (sl.find("contraband") != std::string::npos) return "Contraband";
    if (sl.find("longweaponcase") != std::string::npos || sl.find("longbox") != std::string::npos) return "Long Wpn Case";
    if (sl.find("bigweaponcase") != std::string::npos) return "Big Wpn Case";
    if (sl.find("squareweaponbox") != std::string::npos || sl.find("weaponbox") != std::string::npos) return "Weapon Box";
    if (sl.find("weaponcase") != std::string::npos || sl.find("largebox") != std::string::npos) return "Weapon Case";
    if (sl.find("mediumbox") != std::string::npos) return "Med Crate";
    if (sl.find("bigbox") != std::string::npos) return "Large Box";
    if (sl.find("smallbox") != std::string::npos) return "Small Box";
    if (sl.find("munitionbox") != std::string::npos || sl.find("ammobox") != std::string::npos) return "Ammo Box";
    if (sl.find("supplycanister") != std::string::npos) return "Supply Case";
    if (sl.find("accessoriesbox") != std::string::npos) return "Mod Box";
    if (sl.find("militaryterminal") != std::string::npos) return "Mil Terminal";
    if (sl.find("admedikit") != std::string::npos || sl.find("medikit") != std::string::npos || sl.find("medkit") != std::string::npos) return "Med Kit";
    if (sl.find("medbox") != std::string::npos || sl.find("medical") != std::string::npos) return "Med Box";
    if (sl.find("adcloth") != std::string::npos) return "Adv Jacket";
    if (sl.find("lowcloth") != std::string::npos || sl.find("normalcloth") != std::string::npos ||
        sl.find("jacket") != std::string::npos || sl.find("coat") != std::string::npos) return "Jacket";
    if (sl.find("document") != std::string::npos || sl.find("docbox") != std::string::npos || sl.find("filebox") != std::string::npos) return "Doc Box";
    if (sl.find("suitcase") != std::string::npos || sl.find("briefcase") != std::string::npos) return "Briefcase";
    if (sl.find("locker") != std::string::npos || sl.find("wardrobe") != std::string::npos) return "Locker";
    if (sl.find("register") != std::string::npos) return "Cash Reg";
    if (sl.find("drawer") != std::string::npos || sl.find("cabinet") != std::string::npos) return "Drawer";
    if (sl.find("oldpc") != std::string::npos || sl.find("lowpc") != std::string::npos || sl.find("pcblock") != std::string::npos || sl == "pc") return "PC";
    if (sl.find("trunk") != std::string::npos) return "Trunk";
    if (sl.find("specialdrop") != std::string::npos) return "Special Drop";
    if (sl.find("armor") != std::string::npos && sl.size() <= 10) return "Armor Loot";
    if (sl.find("highvalue") != std::string::npos) return "HIGH LOOT";
    if (sl.find("mediumvalue") != std::string::npos) return "Med Loot";
    if (sl.find("lowvalue") != std::string::npos || sl.find("commonitem") != std::string::npos) return "Low Loot";
    if (sl.find("food") != std::string::npos) return "Food";
    if (sl.find("paper") != std::string::npos) return "Paper";
    if (sl.find("fridge") != std::string::npos) return "Fridge";
    if (sl.find("antichemical") != std::string::npos || sl.find("chemicalcloth") != std::string::npos) return "Hazmat Suit";
    if (sl.find("safe") != std::string::npos) return "SAFE";
    if (sl.find("airdrop") != std::string::npos) return "AIRDROP";

    std::string pretty = SplitCamelCase(s);
    if (pretty.size() > 18) pretty.resize(18);
    return pretty.empty() ? "Loot" : pretty;
}

static bool IsJunkOrPlaceDummyName(const std::string& nm) {
    if (nm.find("_Place") != std::string::npos ||
        nm.find("Place_") != std::string::npos ||
        nm.find("Pocket") != std::string::npos ||
        nm.find("SecureContainer") != std::string::npos ||
        nm.find("HuiLiuContainer") != std::string::npos ||
        nm.find("EmptyHand") != std::string::npos ||
        nm.find("MyContainer") != std::string::npos ||
        nm.find("VestContainer") != std::string::npos ||
        nm.find("SafeBox") != std::string::npos ||
        nm.find("M9_Bayonet") != std::string::npos ||
        nm.find("Throwable") != std::string::npos ||
        nm.find("Key801") != std::string::npos ||
        nm.find("MultiMap") != std::string::npos ||
        nm.find("Dogtag") != std::string::npos) return true;
    const std::string nl = ToLowerStr(nm);
    return nl.find("env_") != std::string::npos ||
           nl.find("_env") != std::string::npos ||
           nl.find("farmland") != std::string::npos ||
           nl.find("valley_") != std::string::npos ||
           nl.find("northridge") != std::string::npos ||
           nl.find("armory_") != std::string::npos ||
           nl.find("terrain") != std::string::npos ||
           nl.find("landscape") != std::string::npos ||
           nl.find("foliage") != std::string::npos ||
           nl.find("grass") != std::string::npos ||
           nl.find("bush_") != std::string::npos ||
           nl.find("tree_") != std::string::npos ||
           nl.find("rock_") != std::string::npos ||
           nl.find("snow_") != std::string::npos ||
           nl.find("decal") != std::string::npos ||
           nl.find("collision") != std::string::npos ||
           nl.find("blocker") != std::string::npos ||
           nl.find("building_") != std::string::npos ||
           nl.find("road_") != std::string::npos;
}

static std::string FormatDummyMeshItemName(const std::string& raw_mesh, LootRarity& out_rarity) {
    std::string s = raw_mesh;
    // Strip UE4 blueprint instance suffixes FIRST: _C_0, _C_2147482100, _C, _0
    {
        const size_t cpos = s.rfind("_C_");
        if (cpos != std::string::npos && cpos + 3 < s.size()) {
            bool all_dig = true;
            for (size_t i = cpos + 3; i < s.size(); ++i) {
                if (!std::isdigit(static_cast<unsigned char>(s[i]))) { all_dig = false; break; }
            }
            if (all_dig) s.resize(cpos);
        }
        if (s.size() > 2 && s.substr(s.size() - 2) == "_C") s.resize(s.size() - 2);
    }

    // Strip common UE4 mesh, blueprint, and Arena Breakout barter/prop prefixes (case-insensitive)
    for (int pass = 0; pass < 5; ++pass) {
        const char* pres[] = {
            "sm_prop_", "sm_item_", "sm_loot_", "sm_misc_", "sm_food_", "sm_med_", "sm_drug_",
            "sm_tool_", "sm_key_", "sm_armor_", "sm_vest_", "sm_helmet_", "sm_weapon_", "sm_bag_",
            "sk_item_", "sk_weapon_", "sk_armor_", "sk_vest_", "sk_helmet_", "sk_bag_",
            "bp_weapon_", "bp_mainweapon_", "bp_meleeweapon_", "bp_bag_", "bp_vest_", "bp_helmet_",
            "bp_armor_", "bp_med_", "bp_drug_", "bp_food_", "bp_drink_", "bp_key_", "bp_ammo_",
            "bp_stock_", "bp_mount_", "bp_mag_", "bp_scope_", "bp_sight_", "bp_muzzle_", "bp_handguard_",
            "barter_bm_", "barter_hm_", "barter_e_", "barter_m_", "barter_c_", "barter_f_", "barter_t_", "barter_",
            "prop_new_", "prop_", "chr_m01_", "chr_", "new_",
            "weapon_", "sm_", "sk_", "mi_", "item_", "loot_", "bp_", "bpc_", "uam_", "sg_", "ua_"
        };
        const std::string sl_cur = ToLowerStr(s);
        bool stripped = false;
        for (const char* pre : pres) {
            const size_t pl = std::strlen(pre);
            if (sl_cur.size() > pl + 1 && sl_cur.compare(0, pl, pre) == 0) {
                s = s.substr(pl);
                stripped = true;
                break;
            }
        }
        if (!stripped) break;
    }

    // Strip trailing _LOD0, _Mesh, _SM, _SK, _Uam, _Base, _Std, _01, _02
    for (int pass = 0; pass < 3; ++pass) {
        const char* sufs[] = { "_LOD0", "_LOD1", "_Mesh", "_SM", "_SK", "_Uam", "_Base", "_Std", "_01", "_02", "_03", "_00" };
        bool stripped = false;
        for (const char* suf : sufs) {
            const size_t sl = std::strlen(suf);
            if (s.size() > sl + 1 && s.compare(s.size() - sl, sl, suf) == 0) {
                s.resize(s.size() - sl);
                stripped = true;
                break;
            }
        }
        if (!stripped) break;
    }

    const std::string sl = ToLowerStr(raw_mesh);
    // Classify true item rarity by asset name keywords
    if (sl.find("gold") != std::string::npos || sl.find("lion") != std::string::npos ||
        sl.find("vase") != std::string::npos || sl.find("teapot") != std::string::npos ||
        sl.find("tiara") != std::string::npos || sl.find("necklace") != std::string::npos ||
        sl.find("secretdoc") != std::string::npos || sl.find("document_secret") != std::string::npos ||
        sl.find("thermal") != std::string::npos || sl.find("diamond") != std::string::npos ||
        sl.find("statue") != std::string::npos || sl.find("penguin") != std::string::npos ||
        sl.find("hotpot") != std::string::npos || sl.find("redpot") != std::string::npos ||
        sl.find("key") != std::string::npos || sl.find("card") != std::string::npos ||
        sl.find("targetmodule") != std::string::npos || sl.find("porcelain") != std::string::npos ||
        sl.find("utopia") != std::string::npos || sl.find("t7_") != std::string::npos ||
        sl.find("cotton") != std::string::npos || sl.find("muffl") != std::string::npos ||
        sl.find("soundproof") != std::string::npos || sl.find("antique") != std::string::npos ||
        sl.find("sculpture") != std::string::npos || sl.find("crown") != std::string::npos ||
        sl.find("chalice") != std::string::npos || sl.find("goblet") != std::string::npos ||
        sl.find("jewel") != std::string::npos || sl.find("glider") != std::string::npos ||
        sl.find("typewriter") != std::string::npos || sl.find("vintage") != std::string::npos ||
        sl.find("gramophone") != std::string::npos || sl.find("phonograph") != std::string::npos ||
        sl.find("trophy") != std::string::npos || sl.find("bullion") != std::string::npos ||
        sl.find("ingot") != std::string::npos || sl.find("relic") != std::string::npos ||
        sl.find("artifact") != std::string::npos || sl.find("figurine") != std::string::npos ||
        sl.find("pocketwatch") != std::string::npos || sl.find("globe") != std::string::npos ||
        sl.find("jade") != std::string::npos || sl.find("emerald") != std::string::npos ||
        sl.find("ruby") != std::string::npos || sl.find("sapphire") != std::string::npos ||
        sl.find("pearl") != std::string::npos || sl.find("crystal") != std::string::npos ||
        sl.find("red_") != std::string::npos || sl.find("mythic") != std::string::npos) {
        out_rarity = RARITY_GOLD;
    } else if (sl.find("badge") != std::string::npos || sl.find("jack") != std::string::npos ||
               sl.find("watch") != std::string::npos || sl.find("ring") != std::string::npos ||
               sl.find("camera") != std::string::npos || sl.find("phone") != std::string::npos ||
               sl.find("ssd") != std::string::npos || sl.find("cpu") != std::string::npos ||
               sl.find("gpu") != std::string::npos || sl.find("radio") != std::string::npos ||
               sl.find("stamp") != std::string::npos || sl.find("module") != std::string::npos ||
               sl.find("armor") != std::string::npos || sl.find("vest") != std::string::npos ||
               sl.find("helmet") != std::string::npos || sl.find("scope") != std::string::npos ||
               sl.find("suppressor") != std::string::npos || sl.find("silencer") != std::string::npos ||
               sl.find("weapon") != std::string::npos || sl.find("rifle") != std::string::npos ||
               sl.find("sniper") != std::string::npos || sl.find("smg") != std::string::npos ||
               sl.find("pistol") != std::string::npos || sl.find("shotgun") != std::string::npos ||
               sl.find("medkit") != std::string::npos || sl.find("firstaid") != std::string::npos ||
               sl.find("surgical") != std::string::npos || sl.find("chemical") != std::string::npos ||
               sl.find("fuel") != std::string::npos || sl.find("battery") != std::string::npos ||
               sl.find("energy") != std::string::npos || sl.find("gas") != std::string::npos ||
               sl.find("rectifier") != std::string::npos || sl.find("radar") != std::string::npos ||
               sl.find("capacitor") != std::string::npos || sl.find("circuit") != std::string::npos) {
        out_rarity = RARITY_PURPLE;
    } else if (sl.find("canned") != std::string::npos || sl.find("stew") != std::string::npos ||
               sl.find("ration") != std::string::npos || sl.find("ribs") != std::string::npos ||
               sl.find("carp") != std::string::npos || sl.find("biscuit") != std::string::npos ||
               sl.find("cracker") != std::string::npos || sl.find("water") != std::string::npos ||
               sl.find("juice") != std::string::npos || sl.find("drink") != std::string::npos ||
               sl.find("soda") != std::string::npos || sl.find("cola") != std::string::npos ||
               sl.find("milk") != std::string::npos || sl.find("food") != std::string::npos ||
               sl.find("tape") != std::string::npos || sl.find("paper") != std::string::npos ||
               sl.find("toilet") != std::string::npos || sl.find("soap") != std::string::npos ||
               sl.find("match") != std::string::npos || sl.find("lighter") != std::string::npos ||
               sl.find("fuse") != std::string::npos || sl.find("screw") != std::string::npos ||
               sl.find("bolt") != std::string::npos || sl.find("nail") != std::string::npos ||
               sl.find("wire") != std::string::npos || sl.find("bottle") != std::string::npos ||
               sl.find("can_") != std::string::npos) {
        out_rarity = RARITY_WHITE;
    } else {
        out_rarity = RARITY_BLUE;
    }

    // Friendly aliases for long/awkward asset names
    if (sl.find("antichemical") != std::string::npos || sl.find("chemicalcloth") != std::string::npos) return "Hazmat Suit";
    if (sl.find("hotpot") != std::string::npos) return "Red Hot Pot";

    std::string pretty = SplitCamelCase(s);
    if (pretty.size() > 20) pretty.resize(20);
    return pretty.empty() ? "Ground Item" : pretty;
}

static std::string CleanInstanceLabel(const std::string& inst) {
    return FormatCleanLootName(inst);
}

// Helper: auto-verify UWorld::Levels (TArray<ULevel*>) by checking Levels[0] == PersistentLevel!
static uint32_t ResolveWorldLevelsOffset(const byte_mem::Client& cli, uint64_t gworld,
                                         uint64_t persistent_lvl, uint64_t hint_off) {
    auto check_off = [&](uint32_t off) -> bool {
        struct { uint64_t data; int32_t cnt; int32_t mx; } arr{};
        if (!cli.Read(gworld + off, arr)) return false;
        if (!IsValidPtr(arr.data) || arr.cnt < 1 || arr.cnt > 512 || arr.mx < arr.cnt || arr.mx > 1024) return false;
        uint64_t lvl0 = 0;
        if (!cli.Read<uint64_t>(byte_mem::Client::UntagUserPtr(arr.data), lvl0)) return false;
        return byte_mem::Client::UntagUserPtr(lvl0) == persistent_lvl;
    };
    if (hint_off >= 0x80ULL && hint_off <= 0x260ULL && check_off(static_cast<uint32_t>(hint_off))) {
        return static_cast<uint32_t>(hint_off);
    }
    for (uint32_t off = 0x100U; off <= 0x220U; off += 8U) {
        if (check_off(off)) return off;
    }
    return 0U;
}

// Heuristic: Scav guards in AB Global have FirstLast names (exactly 2 uppercase letters, pure alpha, e.g. PhilipWiggins),
// whereas AI PMC bot players have gamer tags (single word like Tessergro/Jollydo, digits, underscores, etc.)
static bool LooksLikeScavGuardName(const std::string& nm) {
    if (nm.size() < 6 || nm.size() > 24) return false;
    int uppers = 0;
    if (!std::isupper(static_cast<unsigned char>(nm[0]))) return false;
    for (size_t i = 0; i < nm.size(); ++i) {
        unsigned char c = static_cast<unsigned char>(nm[i]);
        if (!std::isalpha(c)) return false;
        if (std::isupper(c)) {
            if (i > 0 && std::isupper(static_cast<unsigned char>(nm[i - 1]))) return false; // e.g. "AKM"
            uppers++;
        }
    }
    return uppers == 2;
}

static CachedClassMeta InspectClassHierarchyCached(const byte_mem::Client& cli,
                                                   CachedFNamePool& fn,
                                                   uint64_t cls_ptr) {
    CachedClassMeta m{};
    uint32_t cfidx = 0;
    if (cli.Read<uint32_t>(cls_ptr + g_rt_layout.uobj_name, cfidx)) m.name = fn.Get(cli, cfidx);
    const std::string& cls = m.name;
    if (cls.empty() || cls == "None") { m.rejected = true; return m; }

    // Capture DummyInventoryMgr actor directly from PersistentLevel/SubLevels (case-insensitive, before reject filter!)
    const std::string cls_low_pre = ToLowerStr(cls);
    if ((cls_low_pre.find("dummyinv") != std::string::npos ||
         (cls_low_pre.find("dummy") != std::string::npos && cls_low_pre.find("loot") != std::string::npos)) &&
        cls_low_pre.find("corpse") == std::string::npos) {
        m.is_dummy_inv_mgr = true;
        return m;
    }

    if (cls.find("Controller") != std::string::npos ||
        cls.find("PlayerState") != std::string::npos ||
        cls.find("Camera") != std::string::npos ||
        cls.find("ReplayObserver") != std::string::npos ||
        cls.find("Spectator") != std::string::npos ||
        cls.find("Preview") != std::string::npos ||
        cls.find("Proxy") != std::string::npos ||
        cls.find("CaptureActor") != std::string::npos ||
        cls.find("SharedSecure") != std::string::npos ||
        (cls.find("Pooled") != std::string::npos &&
         cls.find("Item") == std::string::npos && cls.find("Loot") == std::string::npos &&
         cls.find("Inventory") == std::string::npos && cls.find("Drop") == std::string::npos &&
         cls.find("PickUp") == std::string::npos && cls.find("Weapon") == std::string::npos) ||
        cls.find("Bullet_") != std::string::npos ||
        cls.find("Effect") != std::string::npos ||
        cls.find("GameMode") != std::string::npos ||
        cls.find("GameState") != std::string::npos ||
        cls.find("HUD") != std::string::npos ||
        cls.find("NavData") != std::string::npos ||
        cls.find("EmptyHand") != std::string::npos ||
        cls.find("Trajectory") != std::string::npos ||
        cls.find("Mgr") != std::string::npos ||
        cls.find("Manager") != std::string::npos ||
        cls.find("Subsystem") != std::string::npos ||
        cls.find("Spawner") != std::string::npos ||
        cls.find("Factory") != std::string::npos ||
        cls.find("DummyInventory") != std::string::npos ||
        cls.find("DummyCorpse") != std::string::npos ||
        cls.find("StaticMesh") != std::string::npos ||
        cls.find("SM_Env") != std::string::npos ||
        cls.find("Env_") != std::string::npos ||
        cls.find("Decal") != std::string::npos ||
        cls.find("Foliage") != std::string::npos ||
        cls.find("Climate") != std::string::npos ||
        cls.find("Sky") != std::string::npos ||
        cls.find("Light") != std::string::npos ||
        cls.find("Audio") != std::string::npos ||
        cls.find("Animal") != std::string::npos ||
        cls.find("Pigeon") != std::string::npos ||
        cls.find("Bird") != std::string::npos ||
        cls.find("Crow") != std::string::npos) {
        m.rejected = true;
        return m;
    }

    if (cls.find("Volume") != std::string::npos ||
        cls.find("_Place") != std::string::npos ||
        cls.find("Place_") != std::string::npos ||
        cls.find("Key801") != std::string::npos ||
        cls.find("MultiMap") != std::string::npos) {
        m.rejected = true;
        return m;
    }

    uint64_t cur = cls_ptr;
    for (int hop = 0; hop < 10 && IsValidPtr(cur); ++hop) {
        uint32_t fi = 0; std::string nm;
        if (cli.Read<uint32_t>(cur + g_rt_layout.uobj_name, fi)) nm = fn.Get(cli, fi);
        if (nm == "Object" || nm == "Actor" || nm.empty()) break;

        const std::string nml = ToLowerStr(nm);
        if (nm == "SGClientDummyInventoryMgr" || (nml.find("dummyinv") != std::string::npos && nml.find("corpse") == std::string::npos)) { m.is_dummy_inv_mgr = true; return m; }
        if (nm == "SGAICharacter" || nml.find("aicharacter") != std::string::npos) { m.is_character = true; m.is_ai_char = true; }
        else if (nm == "SGCharacter" || nm == "Character") { m.is_character = true; }
        else if (nm == "SGInventory" || nm == "SGWeapon" || nml.find("pickup") != std::string::npos) { m.is_inventory = true; }
        else if (nm == "UALockLootContainer" || nml.find("container") != std::string::npos ||
                 nml.find("lootbox") != std::string::npos || nml.find("rewardbox") != std::string::npos ||
                 nml.find("deathbox") != std::string::npos || nml.find("searchable") != std::string::npos) { m.is_container = true; }

        uint64_t sup = 0;
        if (!cli.Read<uint64_t>(cur + g_rt_layout.ref_super, sup)) break;
        cur = byte_mem::Client::UntagUserPtr(sup);
    }

    const bool is_live_grenade =
        (cls.find("Throwable") != std::string::npos || cls.find("SGSmokeActor") != std::string::npos ||
         (cls.find("Grenade") != std::string::npos && cls.find("Box") == std::string::npos &&
          cls.find("Crate") == std::string::npos && cls.rfind("Loot_", 0) != 0 &&
          cls.rfind("Inventory_", 0) != 0));
    if (is_live_grenade) {
        m.is_throwable = true; m.clean_label = CleanClassLabel(cls);
    } else if (m.is_character || cls.find("Character") != std::string::npos || cls.find("TargetDummy") != std::string::npos || cls.find("RangeDummy") != std::string::npos) {
        m.is_character = true;
        if (cls.find("Proxy") != std::string::npos) m.is_char_proxy = true;
        if (cls.find("AI") != std::string::npos || cls.find("Bot") != std::string::npos || cls.find("Scav") != std::string::npos) {
            m.is_ai_char = true;
        }
        m.clean_label = CleanClassLabel(cls);
    } else {
        const std::string clsl = ToLowerStr(cls);
        // Detect static map spawn-point markers FIRST (LootLoose_*, *Piecemeal*, *SpecialDrop*)
        // so empty spawn points NEVER masquerade as real containers or mislabel a Fuse as HIGH LOOT!
        const bool is_loose_spawn = (clsl.find("lootloose") != std::string::npos ||
                                     clsl.find("looseweapon") != std::string::npos ||
                                     clsl.find("loose_weapon") != std::string::npos ||
                                     clsl.find("looseitem") != std::string::npos ||
                                     clsl.find("loose_item") != std::string::npos ||
                                     clsl.find("loose_") != std::string::npos ||
                                     clsl.find("_loose") != std::string::npos ||
                                     clsl.find("piecemeal") != std::string::npos ||
                                     clsl.find("specialdrop") != std::string::npos ||
                                     clsl.find("militarysuppl") != std::string::npos ||
                                     clsl.find("highvalue") != std::string::npos ||
                                     clsl.find("mediumvalue") != std::string::npos ||
                                     clsl.find("lowvalue") != std::string::npos);

        // Real map containers use `Inventory_###*` OR `Loot_###_*` (exact 35cm dedup merges twins!)
        const bool is_map_inv_container  = !is_loose_spawn && (cls.rfind("Inventory_", 0) == 0 && cls.size() > 11 &&
                                            std::isdigit(static_cast<unsigned char>(cls[10])));
        const bool is_map_loot_container = !is_loose_spawn && (cls.rfind("Loot_", 0) == 0 && cls.size() > 6 &&
                                            std::isdigit(static_cast<unsigned char>(cls[5])));
        if (!is_loose_spawn && (m.is_container || is_map_inv_container || is_map_loot_container ||
            clsl.find("safe") != std::string::npos || clsl.find("crate") != std::string::npos ||
            clsl.find("cabinet") != std::string::npos || clsl.find("suitcase") != std::string::npos ||
            clsl.find("briefcase") != std::string::npos || clsl.find("document") != std::string::npos ||
            clsl.find("docbox") != std::string::npos || clsl.find("filebox") != std::string::npos ||
            clsl.find("locker") != std::string::npos || clsl.find("drawer") != std::string::npos ||
            clsl.find("register") != std::string::npos || clsl.find("jacket") != std::string::npos ||
            clsl.find("normalcloth") != std::string::npos || clsl.find("oldpc") != std::string::npos ||
            clsl.find("trunk") != std::string::npos || clsl.find("toolbox") != std::string::npos ||
            clsl.find("weaponcase") != std::string::npos || clsl.find("deadbody") != std::string::npos ||
            clsl.find("corpse") != std::string::npos || clsl.find("airdrop") != std::string::npos)) {
            m.is_container = true;
            if (clsl.find("deathboxpmc") != std::string::npos) {
                m.clean_label = "PMC Box"; m.rarity = RARITY_GOLD; m.category = LCAT_CORPSES;
            } else if (clsl.find("deathboxscav") != std::string::npos) {
                m.clean_label = "Scav Box"; m.rarity = RARITY_BLUE; m.category = LCAT_CORPSES;
            } else if (clsl.find("lockloot") != std::string::npos || clsl.find("safe") != std::string::npos) {
                m.clean_label = "SAFE"; m.rarity = RARITY_GOLD; m.category = LCAT_SAFE_HIGH;
            } else if (clsl.find("airdrop") != std::string::npos) {
                m.clean_label = "AIRDROP"; m.rarity = RARITY_GOLD; m.category = LCAT_SAFE_HIGH;
            } else if (clsl.find("contraband") != std::string::npos) {
                m.clean_label = "Contraband"; m.rarity = RARITY_GOLD; m.category = LCAT_SAFE_HIGH;
            } else if (clsl.find("deadbody") != std::string::npos || clsl.find("corpse") != std::string::npos) {
                m.clean_label = "Corpse"; m.rarity = RARITY_BLUE; m.category = LCAT_CORPSES;
            } else {
                m.clean_label = FormatCleanLootName(cls);
                if (clsl.find("militaryterminal") != std::string::npos) {
                    m.rarity = RARITY_GOLD; m.category = LCAT_PC_CASH;
                } else if (clsl.find("largebox") != std::string::npos || clsl.find("longbox") != std::string::npos ||
                    clsl.find("weaponcase") != std::string::npos || clsl.find("weaponbox") != std::string::npos ||
                    clsl.find("mediumbox") != std::string::npos || clsl.find("grenadebox") != std::string::npos ||
                    clsl.find("ammobox") != std::string::npos || clsl.find("munitionbox") != std::string::npos ||
                    clsl.find("medbox") != std::string::npos || clsl.find("medikit") != std::string::npos ||
                    clsl.find("medkit") != std::string::npos || clsl.find("supplycanister") != std::string::npos) {
                    m.rarity = RARITY_PURPLE; m.category = LCAT_WEAPON_TAC;
                } else if (clsl.find("oldpc") != std::string::npos || clsl.find("lowpc") != std::string::npos ||
                           clsl.find("pcblock") != std::string::npos ||
                           clsl.find("briefcase") != std::string::npos || clsl.find("suitcase") != std::string::npos ||
                           clsl.find("document") != std::string::npos || clsl.find("docbox") != std::string::npos ||
                           clsl.find("filebox") != std::string::npos ||
                           clsl.find("register") != std::string::npos) {
                    m.rarity = RARITY_PURPLE; m.category = LCAT_PC_CASH;
                } else {
                    m.rarity = RARITY_BLUE; m.category = LCAT_BAGS_TOOLS;
                }
            }
        } else if (m.is_inventory || m.is_pickup || is_loose_spawn ||
                   clsl.find("pickup") != std::string::npos || clsl.find("itembase") != std::string::npos ||
                   clsl.find("key_") != std::string::npos || clsl.find("bp_key") != std::string::npos ||
                   clsl.find("bp_med") != std::string::npos || clsl.find("bp_drug") != std::string::npos ||
                   clsl.find("bp_drink") != std::string::npos || clsl.find("bp_food") != std::string::npos ||
                   clsl.find("bp_misc") != std::string::npos || clsl.find("bp_junk") != std::string::npos ||
                   clsl.find("bp_tool") != std::string::npos || clsl.find("bp_consum") != std::string::npos ||
                   clsl.find("bp_elec") != std::string::npos || clsl.find("bp_val") != std::string::npos ||
                   clsl.find("bp_barter") != std::string::npos || clsl.find("bp_spec") != std::string::npos ||
                   clsl.find("bp_collect") != std::string::npos || clsl.find("bp_lux") != std::string::npos ||
                   clsl.find("bp_gold") != std::string::npos || clsl.find("bp_device") != std::string::npos ||
                   clsl.find("bp_thermal") != std::string::npos || clsl.find("bp_helmet") != std::string::npos ||
                   clsl.find("bp_vest") != std::string::npos || clsl.find("bp_armor") != std::string::npos ||
                   clsl.find("bp_chestrig") != std::string::npos || clsl.find("bp_headset") != std::string::npos ||
                   clsl.find("bp_mask") != std::string::npos || clsl.find("bp_ammo") != std::string::npos) {
            m.is_inventory = true;
            m.is_spawn_point = is_loose_spawn;
            m.category = LCAT_GROUND;
            m.clean_label = is_loose_spawn ? ("[Spot] " + FormatCleanLootName(cls)) : FormatCleanLootName(cls);
            if (clsl.find("highvalue") != std::string::npos || clsl.find("specialdrop") != std::string::npos ||
                clsl.find("bp_key") != std::string::npos || clsl.find("key_") != std::string::npos ||
                clsl.find("gold") != std::string::npos || clsl.find("red") != std::string::npos) {
                m.rarity = RARITY_GOLD;
            } else if (clsl.find("mediumvalue") != std::string::npos || clsl.find("armor") != std::string::npos ||
                       clsl.find("helmet") != std::string::npos || clsl.find("vest") != std::string::npos ||
                       clsl.find("weapon") != std::string::npos || clsl.find("scope") != std::string::npos) {
                m.rarity = RARITY_PURPLE;
            } else if (clsl.find("lowvalue") != std::string::npos || clsl.find("food") != std::string::npos ||
                       clsl.find("paper") != std::string::npos || clsl.find("fridge") != std::string::npos ||
                       clsl.find("commonitem") != std::string::npos) {
                m.rarity = RARITY_WHITE;
            } else {
                m.rarity = RARITY_BLUE;
            }
        } else {
            m.rejected = true;
        }
    }
    return m;
}
#if 0
    if (false) {
        m.rejected = true;
    }
#endif


static inline float WrapAngle180(float deg) {
    float r = std::remainder(deg, 360.0f);
    if (r == -180.0f) r = 180.0f;
    return r;
}

static bool ReadValidPov(const byte_mem::Client& cli, uint64_t cam_mgr, uint64_t pov_off, Ue4Camera& out) {
    float raw[7] = {};
    if (!cli.ReadRaw(cam_mgr + pov_off, raw, sizeof(raw))) return false;
    for (float v : raw) if (!std::isfinite(v)) return false;
    const float loc_mag = std::fabs(raw[0]) + std::fabs(raw[1]) + std::fabs(raw[2]);
    if (loc_mag < 5.0f || loc_mag > 5000000.0f) return false;
    // Reject garbage memory outside valid Euler angle ranges, then unwrap UE4 [0, 360) -> [-180, +180]!
    // CRITICAL: When shot/flinching or looking down, UE4 wraps negative Pitch/Roll to ~330..359.9 deg!
    if (std::fabs(raw[3]) > 360.5f || std::fabs(raw[4]) > 360.5f || std::fabs(raw[5]) > 360.5f) return false;
    const float pitch = WrapAngle180(raw[3]);
    const float yaw   = WrapAngle180(raw[4]);
    const float roll  = WrapAngle180(raw[5]);
    if (std::fabs(pitch) > 90.0f || std::fabs(roll) > 65.0f) return false;
    if (raw[6] < 2.0f || raw[6] > 140.0f) return false;

    out.valid = true;
    out.loc   = { raw[0], raw[1], raw[2] };
    out.pitch = pitch;
    out.yaw   = yaw;
    out.roll  = roll;
    out.fov   = raw[6];
    BuildUe4CameraAxes(out);
    return true;
}

// =========================================================================
// 100% Read-Only Kernel Reader Thread (~100 Hz)
// =========================================================================
// Smart world-position reader: handles BOTH root actors (RelativeLocation +0x154)
// AND attached non-character ground items (Bounds.Origin +0x138 / ComponentToWorld +0x320 / AttachParent + RelLoc)!
static bool ReadSceneWorldPos(const byte_mem::Client& cli, uint64_t root,
                              uint32_t loc_off, const GlobalReflectionCache& gr,
                              const RuntimeOffsets& ro, byte_mem::Vec3& out_pos,
                              uint64_t* out_attach_owner = nullptr) {
    if (out_attach_owner) *out_attach_owner = 0ULL;
    if (!IsValidPtr(root)) return false;
    root = byte_mem::Client::UntagUserPtr(root);

    uint64_t att = 0;
    if (gr.has_attach) {
        cli.Read<uint64_t>(root + gr.scene_attach_off, att);
        att = byte_mem::Client::UntagUserPtr(att);
    }

    if (att == 0ULL) {
        byte_mem::Vec3 p{};
        if (cli.Read<byte_mem::Vec3>(root + loc_off, p) &&
            std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z) &&
            (std::fabs(p.x) + std::fabs(p.y) + std::fabs(p.z) >= 1.0f)) {
            out_pos = p;
            return true;
        }
        // Fall through to Bounds.Origin (+0x138) / ComponentToWorld (+0x320) for actors with (0,0,0) RelLoc!
    }

    // Attached component: record AttachParent's owning actor (OuterPrivate +0x20) so we can reject worn character gear!
    if (out_attach_owner && IsValidPtr(att)) {
        uint64_t att_outer = 0;
        if (cli.Read<uint64_t>(att + g_rt_layout.uobj_outer, att_outer) && IsValidPtr(att_outer)) {
            *out_attach_owner = byte_mem::Client::UntagUserPtr(att_outer);
        }
    }

    // 1. Try Bounds.Origin (+0x138 — proven live world coordinates even on attached components!)
    byte_mem::Vec3 bpos{};
    if (cli.Read<byte_mem::Vec3>(root + 0x138ULL, bpos) &&
        std::isfinite(bpos.x) && std::isfinite(bpos.y) && std::isfinite(bpos.z) &&
        (std::fabs(bpos.x) + std::fabs(bpos.y) + std::fabs(bpos.z) >= 5.0f) &&
        (std::fabs(bpos.x) + std::fabs(bpos.y) + std::fabs(bpos.z) < 2000000.0f)) {
        out_pos = bpos;
        return true;
    }

    // 2. Try ComponentToWorld.Translation (+0x310 + 0x10 = +0x320)
    if (ro.mesh_comp_to_world >= 0x80ULL && ro.mesh_comp_to_world <= 0x6F0ULL) {
        byte_mem::Vec3 cpos{};
        if (cli.Read<byte_mem::Vec3>(root + ro.mesh_comp_to_world + 0x10ULL, cpos) &&
            std::isfinite(cpos.x) && std::isfinite(cpos.y) && std::isfinite(cpos.z) &&
            (std::fabs(cpos.x) + std::fabs(cpos.y) + std::fabs(cpos.z) >= 5.0f) &&
            (std::fabs(cpos.x) + std::fabs(cpos.y) + std::fabs(cpos.z) < 2000000.0f)) {
            out_pos = cpos;
            return true;
        }
    }

    // 3. Fallback: AttachParent's RelativeLocation + local RelativeLocation
    if (IsValidPtr(att)) {
        byte_mem::Vec3 ppos{}, rpos{};
        if (cli.Read<byte_mem::Vec3>(att + loc_off, ppos) &&
            std::isfinite(ppos.x) && std::isfinite(ppos.y) && std::isfinite(ppos.z) &&
            (std::fabs(ppos.x) + std::fabs(ppos.y) + std::fabs(ppos.z) >= 5.0f)) {
            if (cli.Read<byte_mem::Vec3>(root + loc_off, rpos) &&
                std::isfinite(rpos.x) && std::isfinite(rpos.y) && std::isfinite(rpos.z) &&
                (std::fabs(rpos.x) + std::fabs(rpos.y) + std::fabs(rpos.z) < 1000.0f)) {
                out_pos = { ppos.x + rpos.x, ppos.y + rpos.y, ppos.z + rpos.z };
            } else {
                out_pos = ppos;
            }
            return true;
        }
    }
    return false;
}


struct DecoyZoneTracker {
    bool valid = false;
    byte_mem::Vec3 pos{};

    void Reset() { valid = false; pos = {}; }
    void Learn(const byte_mem::Vec3& p) {
        if (!std::isfinite(p.x) || !std::isfinite(p.y) || !std::isfinite(p.z)) return;
        if (!valid) { pos = p; valid = true; }
        else {
            pos.x = pos.x * 0.8f + p.x * 0.2f;
            pos.y = pos.y * 0.8f + p.y * 0.2f;
            pos.z = pos.z * 0.8f + p.z * 0.2f;
        }
    }
    bool IsNear(const byte_mem::Vec3& p, float rad_cm = 3000.0f) const {
        if (!valid) return false;
        const float dx = p.x - pos.x, dy = p.y - pos.y, dz = p.z - pos.z;
        return (dx*dx + dy*dy + dz*dz) <= (rad_cm * rad_cm);
    }
};


// PRIORITY #1: RootComponent->ComponentToWorld.Translation (Root + 0x310 + 0x10 = Root + 0x320)!
// Proven live in ab_live_debug_21.txt: Bee_chang037 had Root+0x154 decoyed at (2598.5, 3057.5, -602.8) [335.3m]
// while Root+0x320 held exact live ground world coordinates (29032.6, 23649.1, 449.1) [7.4m]!
static void ReadLiveVelAndRot(const byte_mem::Client& cli, uint64_t pawn,
                              const GlobalReflectionCache& gr,
                              float* out_quat, bool* out_has_quat,
                              byte_mem::Vec3* out_vel, bool* out_has_vel) {
    if (gr.char_move_comp_off != 0 && (gr.move_vel_off != 0 || gr.move_last_rot_off != 0)) {
        uint64_t cm_ptr = 0;
        if (cli.Read<uint64_t>(pawn + gr.char_move_comp_off, cm_ptr) && IsValidPtr(cm_ptr)) {
            cm_ptr = byte_mem::Client::UntagUserPtr(cm_ptr);
            if (gr.move_vel_off != 0 && out_vel && out_has_vel && !(*out_has_vel)) {
                byte_mem::Vec3 mv{};
                if (cli.Read(cm_ptr + gr.move_vel_off, mv) &&
                    std::isfinite(mv.x) && std::isfinite(mv.y) && std::isfinite(mv.z) &&
                    (std::fabs(mv.x) + std::fabs(mv.y) + std::fabs(mv.z)) < 2500.0f) {
                    *out_vel = mv;
                    *out_has_vel = true;
                }
            }
            if (gr.move_last_rot_off != 0 && out_quat && out_has_quat && !(*out_has_quat)) {
                float rq[4] = {};
                if (cli.ReadRaw(cm_ptr + gr.move_last_rot_off, rq, sizeof(rq))) {
                    const float qn = rq[0]*rq[0] + rq[1]*rq[1] + rq[2]*rq[2] + rq[3]*rq[3];
                    if (std::isfinite(qn) && std::fabs(qn - 1.0f) < 0.20f) {
                        for (int k = 0; k < 4; ++k) out_quat[k] = rq[k];
                        *out_has_quat = true;
                    }
                }
            }
        }
    }
    // AActor::ReplicatedMovement (+0x84): +0x0C = LIVE LinearVelocity, +0x24 = LIVE Rotation (never use +0x00 decoy Location!)
    if (gr.actor_rep_move_off != 0) {
        uint8_t rbuf[0x34] = {};
        if (cli.ReadRaw(pawn + gr.actor_rep_move_off, rbuf, sizeof(rbuf))) {
            byte_mem::Vec3 velC{}, rot24{};
            std::memcpy(&velC,  rbuf + 0x0C, sizeof(velC));
            std::memcpy(&rot24, rbuf + 0x24, sizeof(rot24));
            if (out_vel && out_has_vel && !(*out_has_vel) &&
                std::isfinite(velC.x) && std::isfinite(velC.y) && std::isfinite(velC.z) &&
                (velC.x*velC.x + velC.y*velC.y + velC.z*velC.z) < (1600.0f * 1600.0f)) {
                *out_vel = velC;
                *out_has_vel = true;
            }
            if (out_quat && out_has_quat && !(*out_has_quat) &&
                std::isfinite(rot24.x) && std::isfinite(rot24.y) && std::isfinite(rot24.z) &&
                std::fabs(rot24.x) <= 90.0f && std::fabs(rot24.y) <= 360.5f && std::fabs(rot24.z) <= 90.0f &&
                (std::fabs(rot24.y) > 0.01f || std::fabs(rot24.x) > 0.01f)) {
                Ue4RotatorToQuat(rot24.x, rot24.y, rot24.z, out_quat[0], out_quat[1], out_quat[2], out_quat[3]);
                *out_has_quat = true;
            }
        }
    }
}

static bool TryReadLiveMeshWorldPos(const byte_mem::Client& cli, uint64_t pawn, uint64_t root,
                                    uint32_t mesh_off, const GlobalReflectionCache& gr,
                                    const RuntimeOffsets& ro, const SkeletonCalib& sc,
                                    const byte_mem::Vec3& root_pos, const byte_mem::Vec3& local_pos,
                                    byte_mem::Vec3& out_pos, float* out_quat = nullptr, bool* out_has_quat = nullptr,
                                    byte_mem::Vec3* out_vel = nullptr, bool* out_has_vel = nullptr,
                                    const DecoyZoneTracker* decoy = nullptr) {
    (void)mesh_off; (void)sc;
    if (out_has_quat) *out_has_quat = false;
    if (out_has_vel)  *out_has_vel  = false;
    auto valid_world_vec = [&](const byte_mem::Vec3& cand) -> bool {
        if (!std::isfinite(cand.x) || !std::isfinite(cand.y) || !std::isfinite(cand.z)) return false;
        if (std::fabs(cand.x) > 1000000.0f || std::fabs(cand.y) > 1000000.0f || std::fabs(cand.z) > 1000000.0f) return false;
        const float mag = std::fabs(cand.x) + std::fabs(cand.y) + std::fabs(cand.z);
        if (mag < 50.0f || mag > 2000000.0f) return false;
        if (decoy && decoy->IsNear(cand)) return false;
        const float dl = std::sqrt((cand.x - local_pos.x)*(cand.x - local_pos.x) +
                                   (cand.y - local_pos.y)*(cand.y - local_pos.y) +
                                   (cand.z - local_pos.z)*(cand.z - local_pos.z));
        return dl >= 60.0f && dl <= 45000.0f;
    };

    // Always read live Velocity + Facing Yaw (even when Root+0x320 is scrubbed so TryHoldRemotePlayer steps smoothly!)
    ReadLiveVelAndRot(cli, pawn, gr, out_quat, out_has_quat, out_vel, out_has_vel);

    // AUTHORITATIVE LIVE POSITION: RootComponent->ComponentToWorld.Translation (Root + 0x310 + 0x10 = Root + 0x320)
    // All other fallbacks (Pawn+0x534/+0x540, CMov+0x3D4, RepMove+0x00, MeshBounds, RootBounds) were proven decoyed
    // or stale in dc_a_diag_2.txt & dc_a_diag_3.txt — never let them poison RemotePlayerHold!
    if (IsValidPtr(root) && ro.mesh_comp_to_world >= 0x80ULL && ro.mesh_comp_to_world <= 0x6F0ULL) {
        const uint64_t ur = byte_mem::Client::UntagUserPtr(root);
        FTransform48 rt{};
        if (cli.Read(ur + ro.mesh_comp_to_world, rt)) {
            const byte_mem::Vec3 c2w_pos{ rt.tx, rt.ty, rt.tz };
            if (valid_world_vec(c2w_pos)) {
                const float qn = rt.qx*rt.qx + rt.qy*rt.qy + rt.qz*rt.qz + rt.qw*rt.qw;
                const bool q_ok = std::isfinite(qn) && std::fabs(qn - 1.0f) < 0.20f;
                const float dr = std::sqrt((c2w_pos.x - root_pos.x)*(c2w_pos.x - root_pos.x) +
                                           (c2w_pos.y - root_pos.y)*(c2w_pos.y - root_pos.y) +
                                           (c2w_pos.z - root_pos.z)*(c2w_pos.z - root_pos.z));
                // Reject if root_pos is inside decoy cloud and c2w_pos is still stuck within 15m of root_pos
                const bool decoy_r154 = (decoy && decoy->IsNear(root_pos));
                if ((!decoy_r154 || dr >= 1500.0f) && (q_ok || dr >= 1500.0f)) {
                    out_pos = c2w_pos;
                    if (q_ok && out_quat && out_has_quat) {
                        out_quat[0] = rt.qx; out_quat[1] = rt.qy; out_quat[2] = rt.qz; out_quat[3] = rt.qw;
                        *out_has_quat = true;
                    }
                    return true;
                }
            }
        }
    }
    return false;
}


// Per-actor persistence cache that bridges Arena Breakout's transient Root+0x310 (ComponentToWorld) scrub ticks!
// Eliminates remote human PMC blinking AND stray 253m/335m decoy-box flashes.
struct RemotePlayerHold {
    byte_mem::Vec3 pos{};      // last verified live anchor pos
    byte_mem::Vec3 held_pos{}; // live velocity-integrated pos during scrub ticks
    byte_mem::Vec3 vel{};      // live / smoothed cm/s
    float quat[4] = { 0.0f, 0.0f, 0.0f, 1.0f };
    bool has_quat = false;
    bool ever_r320 = false;
    std::chrono::steady_clock::time_point last_live_tp{};
    std::chrono::steady_clock::time_point last_step_tp{};

    // Cached 3D skeleton shifted smoothly during brief scrub windows
    byte_mem::Vec3 skel_base_pos{};
    int bone_seg_count = 0;
    BoneSeg3D bone_segs[kMaxSkelSegs]{};
    bool has_head_bone = false;
    byte_mem::Vec3 head_pos{};
    bool has_foot_bone = false;
    byte_mem::Vec3 foot_pos{};
    std::chrono::steady_clock::time_point last_skel_tp{};
    int flat_ticks = 0; // consecutive stationary <28cm collapsed-skeleton ticks (prone-safe!)

    // 2-frame jump confirmation guard: blocks single-frame ACE scrub/teleport glitches (>12m jump in <2s)!
    bool has_pending_jump = false;
    byte_mem::Vec3 pending_jump_pos{};
    std::chrono::steady_clock::time_point pending_jump_tp{};

    // Liveness / stillness tracking (world motion, facing yaw, velocity, or hand/head bone motion while looting/healing!)
    std::chrono::steady_clock::time_point last_motion_tp{};
    bool has_pose_sig = false;
    byte_mem::Vec3 last_l_hand{};
    byte_mem::Vec3 last_r_hand{};
    byte_mem::Vec3 last_head_local{};
};

static bool UpdateRemoteHoldOnLive(std::unordered_map<uint64_t, RemotePlayerHold>& cache,
                                   uint64_t ap, const byte_mem::Vec3& live_pos,
                                   const float* live_q, bool has_q,
                                   const byte_mem::Vec3* true_vel, bool has_vel,
                                   const std::chrono::steady_clock::time_point& now,
                                   bool force_accept = false) {
    auto& h = cache[ap];
    if (h.ever_r320 && !force_accept) {
        const float dt = std::chrono::duration<float>(now - h.last_live_tp).count();
        const float jx = live_pos.x - h.held_pos.x;
        const float jy = live_pos.y - h.held_pos.y;
        const float jz = live_pos.z - h.held_pos.z;
        const float jump_cm = std::sqrt(jx*jx + jy*jy + jz*jz);
        // Accept real unit-quaternion R320 re-acquisitions immediately up to 35m (prevents dropping mid-range sprints!);
        // only require 2-frame confirmation for physically impossible teleports (>35m in <0.75s, or !has_q && >18m in <1.5s).
        const bool suspect_spike = has_q
            ? (dt >= 0.0f && dt < 0.75f && jump_cm > 3500.0f)
            : (dt >= 0.0f && dt < 1.50f && jump_cm > 1800.0f);
        if (suspect_spike) {
            if (h.has_pending_jump) {
                const float pdt = std::chrono::duration<float>(now - h.pending_jump_tp).count();
                const float px = live_pos.x - h.pending_jump_pos.x;
                const float py = live_pos.y - h.pending_jump_pos.y;
                const float pz = live_pos.z - h.pending_jump_pos.z;
                if (pdt >= 0.0f && pdt <= 1.20f && (px*px + py*py + pz*pz) <= (450.0f * 450.0f)) {
                    h.has_pending_jump = false; // Confirmed real relocation/respawn!
                } else {
                    h.pending_jump_pos = live_pos;
                    h.pending_jump_tp  = now;
                    return false;
                }
            } else {
                h.has_pending_jump = true;
                h.pending_jump_pos = live_pos;
                h.pending_jump_tp  = now;
                return false;
            }
        } else {
            h.has_pending_jump = false;
        }
    }

    if (has_vel && true_vel) {
        h.vel = *true_vel;
    } else if (h.ever_r320) {
        const float dt = std::chrono::duration<float>(now - h.last_live_tp).count();
        const float dx = live_pos.x - h.pos.x;
        const float dy = live_pos.y - h.pos.y;
        const float dz = live_pos.z - h.pos.z;
        const float step = std::sqrt(dx*dx + dy*dy + dz*dz);
        if (dt >= 0.020f && dt <= 1.25f && step < 900.0f) {
            float vx = dx / dt, vy = dy / dt, vz = dz / dt;
            const float spd = std::sqrt(vx*vx + vy*vy + vz*vz);
            if (spd > 680.0f) {
                const float sc = 680.0f / spd;
                vx *= sc; vy *= sc; vz *= sc;
            }
            h.vel.x = h.vel.x * 0.30f + vx * 0.70f;
            h.vel.y = h.vel.y * 0.30f + vy * 0.70f;
            h.vel.z = h.vel.z * 0.30f + vz * 0.70f;
        } else if (step >= 900.0f || dt > 1.25f) {
            h.vel = { 0.0f, 0.0f, 0.0f };
        }
    }
    bool saw_motion = (!h.ever_r320) || force_accept;
    if (!saw_motion) {
        const float mdx = live_pos.x - h.pos.x, mdy = live_pos.y - h.pos.y, mdz = live_pos.z - h.pos.z;
        if ((mdx*mdx + mdy*mdy + mdz*mdz) >= (2.0f * 2.0f)) saw_motion = true;
    }
    if (!saw_motion && has_vel && true_vel) {
        const float vs2 = true_vel->x*true_vel->x + true_vel->y*true_vel->y + true_vel->z*true_vel->z;
        if (vs2 > (15.0f * 15.0f)) saw_motion = true;
    }
    if (!saw_motion && has_q && live_q && h.has_quat) {
        const float qdot = std::fabs(live_q[0]*h.quat[0] + live_q[1]*h.quat[1] + live_q[2]*h.quat[2] + live_q[3]*h.quat[3]);
        if (qdot < 0.99985f) saw_motion = true; // >= ~2 deg look/aim rotation
    }
    if (saw_motion) h.last_motion_tp = now;

    h.pos = live_pos;
    h.held_pos = live_pos;
    if (has_q && live_q) {
        for (int k = 0; k < 4; ++k) h.quat[k] = live_q[k];
        h.has_quat = true;
    }
    if ((h.vel.x*h.vel.x + h.vel.y*h.vel.y) > (45.0f * 45.0f)) h.flat_ticks = 0;
    h.ever_r320 = true;
    h.last_live_tp = now;
    h.last_step_tp = now;
    return true;
}

static void UpdateRemoteHoldPoseLiveness(std::unordered_map<uint64_t, RemotePlayerHold>& cache,
                                         uint64_t ap, const PoseSig& pose,
                                         const std::chrono::steady_clock::time_point& now) {
    if (!pose.valid) return;
    auto it = cache.find(ap);
    if (it == cache.end()) return;
    auto& h = it->second;
    if (!h.has_pose_sig) {
        h.last_l_hand = pose.l_hand;
        h.last_r_hand = pose.r_hand;
        h.last_head_local = pose.head;
        h.has_pose_sig = true;
        if (h.last_motion_tp.time_since_epoch().count() == 0) h.last_motion_tp = now;
        return;
    }
    auto moved_cm2 = [](const byte_mem::Vec3& a, const byte_mem::Vec3& b) -> float {
        const float dx = a.x - b.x, dy = a.y - b.y, dz = a.z - b.z;
        return dx*dx + dy*dy + dz*dz;
    };
    // 0.35 cm (3.5mm) local hand/head animation delta catches looting, healing, mag-packing & ADS even with zero foot speed!
    constexpr float kPoseMoveThresh2 = 0.35f * 0.35f;
    if (moved_cm2(pose.l_hand, h.last_l_hand) >= kPoseMoveThresh2 ||
        moved_cm2(pose.r_hand, h.last_r_hand) >= kPoseMoveThresh2 ||
        moved_cm2(pose.head,   h.last_head_local) >= kPoseMoveThresh2) {
        h.last_l_hand = pose.l_hand;
        h.last_r_hand = pose.r_hand;
        h.last_head_local = pose.head;
        h.last_motion_tp = now;
    }
}

static bool IsRemoteHoldStillStale(const std::unordered_map<uint64_t, RemotePlayerHold>& cache,
                                   uint64_t ap, const std::chrono::steady_clock::time_point& now,
                                   float stale_after_s = 3.0f) {
    auto it = cache.find(ap);
    if (it == cache.end() || !it->second.ever_r320) return false;
    const auto& tp = it->second.last_motion_tp;
    if (tp.time_since_epoch().count() == 0) return false;
    const float still_s = std::chrono::duration<float>(now - tp).count();
    return still_s >= stale_after_s;
}

// Tick-by-tick dead-reckoning bridge powered by live Pawn+0x090 (RepMove+0x0C) velocity & Pawn+0x0A8 yaw!
// Even while Root+0x310 is scrubbed for 0.3s-1.8s, enemies keep moving smoothly at their EXACT real-time velocity!
static bool TryHoldRemotePlayer(std::unordered_map<uint64_t, RemotePlayerHold>& cache,
                                uint64_t ap, const std::chrono::steady_clock::time_point& now,
                                const byte_mem::Vec3* live_vel, bool has_live_vel,
                                const float* live_q, bool has_live_q,
                                byte_mem::Vec3& out_pos, const float*& out_q,
                                const RemotePlayerHold*& out_entry,
                                float max_age_s = 3.50f) {
    out_q = nullptr;
    out_entry = nullptr;
    auto it = cache.find(ap);
    if (it == cache.end() || !it->second.ever_r320) return false;
    auto& h = it->second;
    const float age_s = std::chrono::duration<float>(now - h.last_live_tp).count();
    if (age_s < 0.0f || age_s > max_age_s) return false;

    if (has_live_vel && live_vel) {
        h.vel = *live_vel;
        if ((h.vel.x*h.vel.x + h.vel.y*h.vel.y + h.vel.z*h.vel.z) > (15.0f * 15.0f)) h.last_motion_tp = now;
    }
    if (has_live_q && live_q) {
        if (h.has_quat) {
            const float qdot = std::fabs(live_q[0]*h.quat[0] + live_q[1]*h.quat[1] + live_q[2]*h.quat[2] + live_q[3]*h.quat[3]);
            if (qdot < 0.99985f) h.last_motion_tp = now;
        }
        for (int k = 0; k < 4; ++k) h.quat[k] = live_q[k];
        h.has_quat = true;
    }

    const float step_dt = std::clamp(std::chrono::duration<float>(now - h.last_step_tp).count(), 0.0f, 0.08f);
    h.last_step_tp = now;

    if (has_live_vel) {
        // Short-window real-time velocity bridge (clamped to <= 6.5m drift during 1.5s-2.0s scrub holds)
        byte_mem::Vec3 cand{ h.held_pos.x + h.vel.x * step_dt,
                             h.held_pos.y + h.vel.y * step_dt,
                             h.held_pos.z + h.vel.z * step_dt };
        const float ddx = cand.x - h.pos.x, ddy = cand.y - h.pos.y, ddz = cand.z - h.pos.z;
        const float dlen = std::sqrt(ddx*ddx + ddy*ddy + ddz*ddz);
        if (dlen > 650.0f) {
            const float sc = 650.0f / dlen;
            cand = { h.pos.x + ddx * sc, h.pos.y + ddy * sc, h.pos.z + ddz * sc };
        }
        h.held_pos = cand;
    } else {
        // No live velocity available -> gentle capped extrapolation (<= 0.35s, <= 1.4m)
        const float pred_dt = std::min(age_s, 0.35f);
        float dx = h.vel.x * pred_dt, dy = h.vel.y * pred_dt, dz = h.vel.z * pred_dt;
        const float dlen = std::sqrt(dx*dx + dy*dy + dz*dz);
        if (dlen > 140.0f) {
            const float sc = 140.0f / dlen;
            dx *= sc; dy *= sc; dz *= sc;
        }
        h.held_pos = { h.pos.x + dx, h.pos.y + dy, h.pos.z + dz };
    }

    out_pos = h.held_pos;
    if (h.has_quat) out_q = h.quat;
    out_entry = &h;
    return true;
}

static void SyncOrApplyHeldSkeleton(std::unordered_map<uint64_t, RemotePlayerHold>& cache,
                                    uint64_t ap, bool used_hold, ActorSnap& es,
                                    const std::chrono::steady_clock::time_point& now) {
    auto it = cache.find(ap);
    if (it == cache.end()) return;
    auto& h = it->second;
    if (es.bone_seg_count >= 4) {
        h.skel_base_pos = es.pos;
        h.bone_seg_count = es.bone_seg_count;
        for (int i = 0; i < es.bone_seg_count; ++i) h.bone_segs[i] = es.bone_segs[i];
        h.has_head_bone = es.has_head_bone; h.head_pos = es.head_pos;
        h.has_foot_bone = es.has_foot_bone; h.foot_pos = es.foot_pos;
        h.last_skel_tp = now;
    } else if (h.bone_seg_count >= 4) {
        (void)used_hold;
        const float sk_age = std::chrono::duration<float>(now - h.last_skel_tp).count();
        if (sk_age >= 0.0f && sk_age <= 2.50f) {
            const float ox = es.pos.x - h.skel_base_pos.x;
            const float oy = es.pos.y - h.skel_base_pos.y;
            const float oz = es.pos.z - h.skel_base_pos.z;
            es.bone_seg_count = h.bone_seg_count;
            for (int i = 0; i < h.bone_seg_count; ++i) {
                es.bone_segs[i].a = { h.bone_segs[i].a.x + ox, h.bone_segs[i].a.y + oy, h.bone_segs[i].a.z + oz };
                es.bone_segs[i].b = { h.bone_segs[i].b.x + ox, h.bone_segs[i].b.y + oy, h.bone_segs[i].b.z + oz };
            }
            if (h.has_head_bone) { es.has_head_bone = true; es.head_pos = { h.head_pos.x + ox, h.head_pos.y + oy, h.head_pos.z + oz }; }
            if (h.has_foot_bone) { es.has_foot_bone = true; es.foot_pos = { h.foot_pos.x + ox, h.foot_pos.y + oy, h.foot_pos.z + oz }; }
        }
    }
}


static bool IsConfirmedFlatRagdoll(std::unordered_map<uint64_t, RemotePlayerHold>& cache,
                                   uint64_t ap, const ActorSnap& es) {
    if (!es.has_head_bone || !es.has_foot_bone || es.bone_seg_count < 4) return false;
    const float dz = std::fabs(es.head_pos.z - es.foot_pos.z);
    const float hspd2 = es.vel.x * es.vel.x + es.vel.y * es.vel.y;
    auto it = cache.find(ap);
    if (dz < 28.0f && hspd2 < (40.0f * 40.0f)) {
        if (it != cache.end()) {
            if (++it->second.flat_ticks >= 5) return true;
        }
        return false;
    }
    if (it != cache.end()) it->second.flat_ticks = 0;
    return false;
}

struct FastCatchTarget {
    uint64_t pawn = 0;
    uint64_t root = 0;
    uint64_t char_move = 0;
    byte_mem::Vec3 raw_r154{};
};

// Sub-millisecond (0.8ms) batched catcher for ACE's brief un-wiped Root+0x310 window:
// Issues ONE single BYTE_IOC_BATCH_READ (~0.035ms) reading Root+0x310 + CharMove+0xF4 Vel + RepMove+0x0C Vel.
// 1) Updates hold_cache & patches live g_eng.snap immediately on every R320 hit.
// 2) Continuously steps velocity-held enemies in g_eng.snap even during scrubbed slices (zero sprint lag!).
// 3) Sets out_new_target_caught=true if a brand-new enemy not yet in g_eng.snap wakes up -> immediate full-pass!
static int FastCatchRemoteR320Batch(const byte_mem::Client& cli,
                                    const std::vector<FastCatchTarget>& targets,
                                    uint64_t c2w_off, uint32_t move_vel_off, uint32_t rep_move_off,
                                    const byte_mem::Vec3& local_pos, float max_dist_m,
                                    std::unordered_map<uint64_t, RemotePlayerHold>& hold_cache,
                                    DecoyZoneTracker& decoy,
                                    const std::chrono::steady_clock::time_point& now,
                                    bool& out_new_target_caught) {
    out_new_target_caught = false;
    if (targets.empty() || c2w_off < 0x80ULL || c2w_off > 0x6F0ULL) return 0;
    const size_t n = std::min<size_t>(targets.size(), 16U);
    FTransform48 c2ws[16]{};
    byte_mem::Vec3 cm_vels[16]{};
    byte_mem::Vec3 rep_vels[16]{};
    int cm_idx[16];
    int rep_idx[16];
    int c2w_idx[16];

    std::vector<byte_batch_item> batch;
    batch.reserve(n * 3U);
    for (size_t i = 0; i < n; ++i) {
        c2w_idx[i] = static_cast<int>(batch.size());
        byte_batch_item it{};
        it.target_addr = targets[i].root + c2w_off;
        it.user_buf = reinterpret_cast<uint64_t>(&c2ws[i]);
        it.size = sizeof(FTransform48);
        batch.push_back(it);

        cm_idx[i] = -1;
        if (move_vel_off != 0 && IsValidPtr(targets[i].char_move)) {
            cm_idx[i] = static_cast<int>(batch.size());
            byte_batch_item cv{};
            cv.target_addr = targets[i].char_move + move_vel_off;
            cv.user_buf = reinterpret_cast<uint64_t>(&cm_vels[i]);
            cv.size = sizeof(byte_mem::Vec3);
            batch.push_back(cv);
        }

        rep_idx[i] = -1;
        if (rep_move_off != 0) {
            rep_idx[i] = static_cast<int>(batch.size());
            byte_batch_item rv{};
            rv.target_addr = targets[i].pawn + rep_move_off + 0x0CULL;
            rv.user_buf = reinterpret_cast<uint64_t>(&rep_vels[i]);
            rv.size = sizeof(byte_mem::Vec3);
            batch.push_back(rv);
        }
    }
    if (!cli.BatchRead(batch)) return 0;

    struct LivePatch { uint64_t pawn; byte_mem::Vec3 pos; byte_mem::Vec3 vel; float dist_m; bool from_r320; };
    LivePatch patches[16]{};
    int patch_cnt = 0;
    int r320_hits = 0;

    auto extract_vel = [&](size_t i, byte_mem::Vec3& out_v) -> bool {
        auto ok_v = [&](const byte_mem::Vec3& v, bool require_nz) -> bool {
            if (!std::isfinite(v.x) || !std::isfinite(v.y) || !std::isfinite(v.z)) return false;
            const float s2 = v.x*v.x + v.y*v.y + v.z*v.z;
            if (s2 >= (1600.0f * 1600.0f)) return false;
            return !require_nz || s2 > 4.0f;
        };
        if (cm_idx[i] >= 0 && batch[static_cast<size_t>(cm_idx[i])].status == 0 && ok_v(cm_vels[i], true)) {
            out_v = cm_vels[i]; return true;
        }
        if (rep_idx[i] >= 0 && batch[static_cast<size_t>(rep_idx[i])].status == 0 && ok_v(rep_vels[i], true)) {
            out_v = rep_vels[i]; return true;
        }
        if (cm_idx[i] >= 0 && batch[static_cast<size_t>(cm_idx[i])].status == 0 && ok_v(cm_vels[i], false)) {
            out_v = cm_vels[i]; return true;
        }
        if (rep_idx[i] >= 0 && batch[static_cast<size_t>(rep_idx[i])].status == 0 && ok_v(rep_vels[i], false)) {
            out_v = rep_vels[i]; return true;
        }
        return false;
    };

    for (size_t i = 0; i < n; ++i) {
        byte_mem::Vec3 lv{};
        const bool has_v = extract_vel(i, lv);

        bool caught_r320 = false;
        if (batch[static_cast<size_t>(c2w_idx[i])].status == 0) {
            const FTransform48& rt = c2ws[i];
            if (std::isfinite(rt.tx) && std::isfinite(rt.ty) && std::isfinite(rt.tz) &&
                std::fabs(rt.tx) <= 1000000.0f && std::fabs(rt.ty) <= 1000000.0f && std::fabs(rt.tz) <= 1000000.0f) {
                const float mag = std::fabs(rt.tx) + std::fabs(rt.ty) + std::fabs(rt.tz);
                const byte_mem::Vec3 cp{ rt.tx, rt.ty, rt.tz };
                if (mag >= 50.0f && mag <= 2000000.0f && !decoy.IsNear(cp)) {
                    const float qn = rt.qx*rt.qx + rt.qy*rt.qy + rt.qz*rt.qz + rt.qw*rt.qw;
                    const bool q_ok = std::isfinite(qn) && std::fabs(qn - 1.0f) < 0.20f;
                    const float dr = std::sqrt((cp.x - targets[i].raw_r154.x)*(cp.x - targets[i].raw_r154.x) +
                                               (cp.y - targets[i].raw_r154.y)*(cp.y - targets[i].raw_r154.y) +
                                               (cp.z - targets[i].raw_r154.z)*(cp.z - targets[i].raw_r154.z));
                    const bool decoy_r154 = decoy.IsNear(targets[i].raw_r154);
                    if ((!decoy_r154 || dr >= 1500.0f) && (q_ok || dr >= 1500.0f)) {
                        const float dx = cp.x - local_pos.x, dy = cp.y - local_pos.y, dz = cp.z - local_pos.z;
                        const float dm = std::sqrt(dx*dx + dy*dy + dz*dz) * 0.01f;
                        if (dm >= 0.60f && dm <= max_dist_m) {
                            if (dr > 5000.0f && (std::fabs(targets[i].raw_r154.x) + std::fabs(targets[i].raw_r154.y)) > 50.0f) {
                                decoy.Learn(targets[i].raw_r154);
                            }
                            const float qarr[4] = { rt.qx, rt.qy, rt.qz, rt.qw };
                            if (UpdateRemoteHoldOnLive(hold_cache, targets[i].pawn, cp, qarr, q_ok, &lv, has_v, now)) {
                                patches[patch_cnt++] = LivePatch{ targets[i].pawn, cp, has_v ? lv : hold_cache[targets[i].pawn].vel, dm, true };
                                caught_r320 = true;
                                r320_hits++;
                            }
                        }
                    }
                }
            }
        }

        // While R320 is scrubbed on this 0.8ms slice, step held enemies smoothly with fresh live velocity!
        if (!caught_r320 && has_v) {
            byte_mem::Vec3 hp{}; const float* hq = nullptr; const RemotePlayerHold* hent = nullptr;
            if (TryHoldRemotePlayer(hold_cache, targets[i].pawn, now, &lv, true, nullptr, false, hp, hq, hent, 2.00f)) {
                const float dx = hp.x - local_pos.x, dy = hp.y - local_pos.y, dz = hp.z - local_pos.z;
                const float dm = std::sqrt(dx*dx + dy*dy + dz*dz) * 0.01f;
                if (dm >= 0.60f && dm <= max_dist_m) {
                    patches[patch_cnt++] = LivePatch{ targets[i].pawn, hp, lv, dm, false };
                }
            }
        }
    }

    if (patch_cnt > 0) {
        std::lock_guard<std::mutex> lk(g_eng.snap_mtx);
        for (int pi = 0; pi < patch_cnt; ++pi) {
            bool found_in_snap = false;
            for (auto& e : g_eng.snap.entities) {
                if (e.kind == ACTOR_CHARACTER && e.actor == patches[pi].pawn) {
                    found_in_snap = true;
                    const float ox = patches[pi].pos.x - e.pos.x;
                    const float oy = patches[pi].pos.y - e.pos.y;
                    const float oz = patches[pi].pos.z - e.pos.z;
                    e.pos = patches[pi].pos;
                    e.vel = patches[pi].vel;
                    e.dist_m = patches[pi].dist_m;
                    if ((ox*ox + oy*oy + oz*oz) < (450.0f * 450.0f)) {
                        if (e.has_head_bone) { e.head_pos.x += ox; e.head_pos.y += oy; e.head_pos.z += oz; }
                        if (e.has_foot_bone) { e.foot_pos.x += ox; e.foot_pos.y += oy; e.foot_pos.z += oz; }
                        for (int bi = 0; bi < e.bone_seg_count; ++bi) {
                            e.bone_segs[bi].a.x += ox; e.bone_segs[bi].a.y += oy; e.bone_segs[bi].a.z += oz;
                            e.bone_segs[bi].b.x += ox; e.bone_segs[bi].b.y += oy; e.bone_segs[bi].b.z += oz;
                        }
                    }
                    break;
                }
            }
            if (!found_in_snap && patches[pi].from_r320) {
                out_new_target_caught = true;
            }
        }
        g_eng.snap.snap_tp = now;
    }
    return r320_hits;
}

struct CachedStaticLoot {
    uint64_t actor = 0;
    ActorKind kind = ACTOR_CONTAINER;
    bool is_spawn_point = false;
    LootRarity rarity = RARITY_BLUE;
    LootCategory category = LCAT_GROUND;
    std::string label;
    byte_mem::Vec3 pos{};
};

struct DummyInvMgrCache {
    bool mgr_reflected  = false;
    bool sm_reflected   = false;
    bool lite_reflected = false;
    uint32_t inv_count_off   = 0x0308U;
    uint32_t dummy_items_off = 0x0310U; // MapProperty DummyItems (TMap<Key, FDummyItem>)
    uint32_t reuse_sm_off    = 0x0360U;
    uint32_t reuse_sk_off    = 0x0370U;
    uint32_t rt_to_inv_off   = 0x0380U; // MapProperty RuntimeIDToInventory
    uint32_t inst_comps_off  = 0U;      // Reflected AActor::InstanceComponents (TArray<UActorComponent*>)
    uint32_t bp_comps_off    = 0U;      // Reflected AActor::BlueprintCreatedComponents (TArray<UActorComponent*>)
    uint32_t sm_asset_off    = 0U;      // Reflected UStaticMeshComponent::StaticMesh
    uint32_t sc_vis_off      = 0U;      // Reflected USceneComponent::bVisible
    uint8_t  sc_vis_mask     = 0U;
    uint32_t sc_hid_off      = 0U;      // Reflected USceneComponent::bHiddenInGame
    uint8_t  sc_hid_mask     = 0U;

    // Reflected LiteInventory fields (loose floor/desk items like Film Stock, Gold Lions, Keys!)
    uint64_t lite_cls_ptr        = 0ULL;
    uint32_t lite_owner_off      = 0U;
    uint32_t lite_parent_off     = 0U;
    uint32_t lite_root_off       = 0U;
    uint32_t lite_mesh_comp_off  = 0U;
    uint32_t lite_mesh_asset_off = 0U;
    uint32_t lite_loc_off        = 0U;
    uint32_t lite_name_str_off   = 0U;
    uint32_t lite_name_fn_off    = 0U;
    uint32_t lite_item_id_off    = 0U;
    uint32_t lite_grid_off       = 0U;
    uint32_t lite_hidden_off     = 0U;
    uint8_t  lite_hidden_mask    = 0U;
    uint32_t lite_obj_offs[8]    = {};
    int      lite_obj_cnt        = 0;
    std::string lite_fields_diag;
};

struct Ue4TMapHeader {
    uint64_t data;
    int32_t  num;
    int32_t  max_cap;
    uint32_t inline_bits[4];
    uint64_t secondary_bits;
    int32_t  num_bits;
    int32_t  max_bits;
    int32_t  first_free;
    int32_t  num_free;
};

static void ReflectDummyInvMgrOnce(const byte_mem::Client& cli, CachedFNamePool& fn,
                                   uint64_t dmgr, DummyInvMgrCache& dc) {
    if (dc.mgr_reflected || !IsValidPtr(dmgr)) return;
    uint64_t dcls = 0;
    if (!cli.Read<uint64_t>(dmgr + g_rt_layout.uobj_cls, dcls) || !IsValidPtr(dcls)) return;
    int seen = 0;
    ScanClassFFields(cli, fn, dcls, 6,
        [&](const std::string&, const std::string& pn, const std::string& pt, uint32_t po, uint8_t) {
            seen++;
            if (pn == "InventoryCount" && pt == "IntProperty") dc.inv_count_off = po;
            else if (pn == "DummyItems" && pt == "MapProperty") dc.dummy_items_off = po;
            else if (pn == "ReUseStaticMeshComponents" && pt == "ArrayProperty") dc.reuse_sm_off = po;
            else if (pn == "ReUseSKMeshComponents" && pt == "ArrayProperty") dc.reuse_sk_off = po;
            else if (pn == "RuntimeIDToInventory" && pt == "MapProperty") dc.rt_to_inv_off = po;
            else if (pn == "InstanceComponents" && pt == "ArrayProperty") dc.inst_comps_off = po;
            else if (pn == "BlueprintCreatedComponents" && pt == "ArrayProperty") dc.bp_comps_off = po;
        });
    if (seen >= 3) dc.mgr_reflected = true;
}

static void ReflectStaticMeshCompOnce(const byte_mem::Client& cli, CachedFNamePool& fn,
                                      uint64_t sm_comp, DummyInvMgrCache& dc) {
    if (dc.sm_reflected || !IsValidPtr(sm_comp)) return;
    uint64_t ccls = 0;
    if (!cli.Read<uint64_t>(sm_comp + g_rt_layout.uobj_cls, ccls) || !IsValidPtr(ccls)) return;
    int seen = 0;
    ScanClassFFields(cli, fn, ccls, 8,
        [&](const std::string&, const std::string& pn, const std::string& pt, uint32_t po, uint8_t bmask) {
            seen++;
            if (dc.sm_asset_off == 0 && pn == "StaticMesh" && pt == "ObjectProperty") {
                dc.sm_asset_off = po;
            } else if (pn == "bVisible" && pt == "BoolProperty" && dc.sc_vis_off == 0) {
                dc.sc_vis_off = po; dc.sc_vis_mask = bmask;
            } else if (pn == "bHiddenInGame" && pt == "BoolProperty" && dc.sc_hid_off == 0) {
                dc.sc_hid_off = po; dc.sc_hid_mask = bmask;
            }
        });
    if (seen >= 8 && dc.sm_asset_off != 0) dc.sm_reflected = true;
}

static void ReflectLiteInventoryOnce(const byte_mem::Client& cli, CachedFNamePool& fn,
                                     uint64_t lite_obj, DummyInvMgrCache& dc) {
    if (dc.lite_reflected || !IsValidPtr(lite_obj)) return;
    uint64_t lcls = 0;
    if (!cli.Read<uint64_t>(lite_obj + g_rt_layout.uobj_cls, lcls) || !IsValidPtr(lcls)) return;
    lcls = byte_mem::Client::UntagUserPtr(lcls);
    dc.lite_cls_ptr = lcls;
    dc.lite_obj_cnt = 0;
    dc.lite_fields_diag.clear();
    int seen = 0;
    ScanClassFFields(cli, fn, lcls, 6,
        [&](const std::string&, const std::string& pn, const std::string& pt, uint32_t po, uint8_t bmask) {
            seen++;
            const std::string pnl = ToLowerStr(pn);
            if (dc.lite_fields_diag.size() < 420U) {
                char fb[80];
                std::snprintf(fb, sizeof(fb), "%s(%s)+0x%X ", pn.c_str(), pt.c_str(), po);
                dc.lite_fields_diag += fb;
            }
            if (pt == "ObjectProperty") {
                if (dc.lite_obj_cnt < 8 && po >= 0x28U && po < 0x500U) dc.lite_obj_offs[dc.lite_obj_cnt++] = po;
                if (dc.lite_owner_off == 0 && (pnl == "owner" || pnl == "owneractor" || pnl == "ownercharacter")) dc.lite_owner_off = po;
                else if (dc.lite_parent_off == 0 && (pnl.find("parent") != std::string::npos || pnl.find("container") != std::string::npos)) dc.lite_parent_off = po;
                else if (dc.lite_root_off == 0 && pnl == "rootcomponent") dc.lite_root_off = po;
                else if (dc.lite_mesh_comp_off == 0 && (pnl.find("meshcomp") != std::string::npos || pnl == "mesh" || pnl == "staticmeshcomponent")) dc.lite_mesh_comp_off = po;
                else if (dc.lite_mesh_asset_off == 0 && (pnl == "staticmesh" || pnl == "skeletalmesh" || pnl.find("meshasset") != std::string::npos)) dc.lite_mesh_asset_off = po;
            } else if (pt == "StructProperty") {
                if (dc.lite_loc_off == 0 && (pnl.find("location") != std::string::npos || pnl == "pos" || pnl == "position")) dc.lite_loc_off = po;
                else if (dc.lite_grid_off == 0 && pnl.find("gridinfo") != std::string::npos) dc.lite_grid_off = po;
            } else if (pt == "StrProperty") {
                if (dc.lite_name_str_off == 0 && (pnl.find("name") != std::string::npos || pnl.find("asset") != std::string::npos || pnl.find("res") != std::string::npos)) dc.lite_name_str_off = po;
            } else if (pt == "NameProperty") {
                if (dc.lite_name_fn_off == 0 && (pnl.find("name") != std::string::npos || pnl.find("row") != std::string::npos)) dc.lite_name_fn_off = po;
            } else if (pt == "IntProperty" || pt == "UInt32Property" || pt == "Int64Property" || pt == "UInt64Property") {
                if (dc.lite_item_id_off == 0 && (pnl == "itemid" || pnl == "templateid" || pnl == "cfgid" || pnl == "configid" || pnl == "resid" || pnl == "id")) dc.lite_item_id_off = po;
            } else if (pt == "BoolProperty") {
                if (dc.lite_hidden_off == 0 && (pnl == "bhidden" || pnl == "bispickedup" || pnl == "bincontainer" || pnl == "bdestroyed")) {
                    dc.lite_hidden_off = po; dc.lite_hidden_mask = bmask;
                }
            }
        });
    if (seen >= 1) dc.lite_reflected = true;
}

static std::string LookupDummyItemLabel(uint32_t item_id, LootRarity& out_rarity);

// Reads EVERY live loose ground/desk item (Silver Badge, Canned Carp, Canned Stew, Portable Jack, Gold Lion, Keys!)
// directly from SGClientDummyInventoryMgr::DummyItems (+0x310 TMap) & RuntimeIDToInventory (+0x380 TMap)!
static void ReadClientDummyInventoryLoot(const byte_mem::Client& cli, CachedFNamePool& fn,
                                         uint64_t dmgr, const GlobalReflectionCache& gr,
                                         const RuntimeOffsets& ro, uint32_t loc_off,
                                         const byte_mem::Vec3& local_pos, float max_dist_m,
                                         DummyInvMgrCache& dc, std::vector<ActorSnap>& out_items,
                                         uint64_t local_pawn = 0ULL) {
    if (!IsValidPtr(dmgr)) return;
    dmgr = byte_mem::Client::UntagUserPtr(dmgr);

    ReflectDummyInvMgrOnce(cli, fn, dmgr, dc);

    std::unordered_set<uint64_t> seen_objs;
    seen_objs.reserve(512);

    auto inspect_mesh_comp = [&](uint64_t comp, bool is_skeletal) -> bool {
        if (!is_skeletal && !dc.sm_reflected) ReflectStaticMeshCompOnce(cli, fn, comp, dc);
        const uint32_t asset_off = is_skeletal ? gr.skel_mesh_asset_off : dc.sm_asset_off;
        if (asset_off == 0) return false;

        if (dc.sc_vis_off != 0) {
            uint8_t vb = 0;
            if (cli.Read<uint8_t>(comp + dc.sc_vis_off, vb) && (vb & dc.sc_vis_mask) == 0U) return false;
        }
        if (dc.sc_hid_off != 0) {
            uint8_t hb = 0;
            if (cli.Read<uint8_t>(comp + dc.sc_hid_off, hb) && (hb & dc.sc_hid_mask) != 0U) return false;
        }

        uint64_t asset = 0;
        if (!cli.Read<uint64_t>(comp + asset_off, asset) || !IsValidPtr(asset)) return false;
        asset = byte_mem::Client::UntagUserPtr(asset);

        byte_mem::Vec3 pos{};
        if (!ReadSceneWorldPos(cli, comp, loc_off, gr, ro, pos)) return false;
        const float dx = pos.x - local_pos.x, dy = pos.y - local_pos.y, dz = pos.z - local_pos.z;
        const float dm = std::sqrt(dx*dx + dy*dy + dz*dz) * 0.01f;
        if (dm < 0.15f || dm > max_dist_m) return false;

        uint32_t af = 0;
        std::string raw_nm;
        if (cli.Read<uint32_t>(asset + g_rt_layout.uobj_name, af)) raw_nm = fn.Get(cli, af);
        if (raw_nm.empty() || raw_nm == "None" || IsJunkOrPlaceDummyName(raw_nm)) return false;

        LootRarity rar = RARITY_BLUE;
        std::string lbl = FormatDummyMeshItemName(raw_nm, rar);
        ActorSnap s{};
        s.actor = comp; s.kind = ACTOR_LOOT_ITEM; s.rarity = rar; s.category = LCAT_GROUND;
        s.loot_prio = (rar == RARITY_GOLD) ? 5U : ((rar == RARITY_PURPLE) ? 4U : 2U);
        s.label = std::move(lbl); s.pos = pos; s.dist_m = dm;
        out_items.push_back(std::move(s));
        return true;
    };

    // Exact UE4 TSparseArray/TMap scanner for DummyItems (96B/slot) & RuntimeIDToInventory (24B/slot).
    // Respects hdr.num bounds + AllocationFlags TBitArray + live-key guard -> ZERO heap over-read & ZERO freed-slot leaks!
    auto scan_tmap_objects = [&](uint32_t map_off, size_t elem_stride, size_t max_bytes, bool parse_dummy_96) {
        Ue4TMapHeader hdr{};
        if (!cli.Read(dmgr + map_off, hdr)) return;
        if (!IsValidPtr(hdr.data) || hdr.num <= 0 || hdr.num > 4096) return;
        const uint64_t base = byte_mem::Client::UntagUserPtr(hdr.data);

        const int32_t slot_cnt = std::min<int32_t>(hdr.num, 2048);
        const size_t want_b = std::min<size_t>(static_cast<size_t>(slot_cnt) * elem_stride, max_bytes);
        std::vector<uint8_t> raw(want_b, 0U);
        size_t got = 0;
        while (got < want_b) {
            const uint64_t cur = base + got;
            const size_t page_rem = 0x1000U - static_cast<size_t>(cur & 0xFFFU);
            uint32_t chunk = static_cast<uint32_t>(std::min<size_t>({ 2048U, page_rem, want_b - got }));
            if (cli.ReadRaw(cur, raw.data() + got, chunk)) {
                got += chunk;
            } else {
                bool ok_small = false;
                while (chunk > 64U) {
                    chunk = std::max<uint32_t>(64U, chunk / 2U);
                    if (cli.ReadRaw(cur, raw.data() + got, chunk)) {
                        got += chunk;
                        ok_small = true;
                        break;
                    }
                }
                if (!ok_small) break;
            }
        }
        if (got < elem_stride) return;

        // Read AllocationFlags TBitArray (inline when <=128 bits, else secondary_bits heap buffer)
        std::vector<uint32_t> alloc_words;
        bool has_alloc_bits = false;
        if (hdr.num_bits >= slot_cnt && hdr.num_bits <= 4096 && hdr.max_bits >= hdr.num_bits && hdr.max_bits <= 8192) {
            const size_t nwords = static_cast<size_t>((slot_cnt + 31) / 32);
            if (hdr.max_bits <= 128 && nwords <= 4U) {
                alloc_words.assign(hdr.inline_bits, hdr.inline_bits + nwords);
                has_alloc_bits = true;
            } else if (IsValidPtr(hdr.secondary_bits)) {
                alloc_words.assign(nwords, 0U);
                if (cli.ReadRaw(byte_mem::Client::UntagUserPtr(hdr.secondary_bits),
                                alloc_words.data(), static_cast<uint32_t>(nwords * 4U))) {
                    has_alloc_bits = true;
                }
            }
        }
        auto slot_is_live = [&](int32_t idx, size_t off) -> bool {
            if (has_alloc_bits) {
                const uint32_t w = alloc_words[static_cast<size_t>(idx >> 5)];
                if ((w & (1U << (idx & 31))) == 0U) return false;
            }
            // Double-check TSparseArray free-list link: live RuntimeID keys have high32 == 0 and low32 > 0
            // (freed slots overwrite +0x00..+0x07 with FFreeListLink {int32 Prev, int32 Next} where high32 != 0!)
            uint32_t k_lo = 0, k_hi = 0;
            std::memcpy(&k_lo, raw.data() + off + 0, 4);
            std::memcpy(&k_hi, raw.data() + off + 4, 4);
            return (k_hi == 0U && k_lo != 0U);
        };

        // Collect ONLY pointers from LIVE allocated slots (exact slot layout, zero freed-slot / over-read pollution!)
        std::vector<uint64_t> cand_ptrs;
        std::vector<size_t> cand_offs;
        cand_ptrs.reserve(static_cast<size_t>(slot_cnt));
        cand_offs.reserve(static_cast<size_t>(slot_cnt));
        const int32_t avail_slots = static_cast<int32_t>(got / elem_stride);
        for (int32_t si = 0; si < avail_slots && cand_ptrs.size() < 2560U; ++si) {
            const size_t off = static_cast<size_t>(si) * elem_stride;
            if (!slot_is_live(si, off)) continue;
            if (!parse_dummy_96) {
                // RTToInv (24B exact): +0x00=RuntimeID(8B), +0x08=UObject*(8B), +0x10=HashNext/HashIdx(8B)
                uint64_t p = 0;
                std::memcpy(&p, raw.data() + off + 8U, 8);
                if (IsValidPtr(p)) {
                    p = byte_mem::Client::UntagUserPtr(p);
                    if ((p & 7ULL) == 0ULL && seen_objs.insert(p).second) {
                        cand_ptrs.push_back(p);
                        cand_offs.push_back(off + 8U);
                    }
                }
            } else {
                // DummyItems (96B exact): scan pointer slots +0x38..+0x58 inside this LIVE slot for MeshComponent/Asset
                for (size_t sub = 0x38U; sub + 8U <= 0x58U; sub += 8U) {
                    uint64_t p = 0;
                    std::memcpy(&p, raw.data() + off + sub, 8);
                    if (!IsValidPtr(p)) continue;
                    p = byte_mem::Client::UntagUserPtr(p);
                    if ((p & 7ULL) != 0ULL) continue;
                    if (seen_objs.insert(p).second) {
                        cand_ptrs.push_back(p);
                        cand_offs.push_back(off + sub);
                    }
                }
            }
        }

        if (!cand_ptrs.empty()) {
        // Batch-read ClassPrivate (+0x10) for all candidates in ~1-2 ioctls!
        std::vector<uint64_t> cls_ptrs(cand_ptrs.size(), 0ULL);
        std::vector<byte_batch_item> batch;
        batch.reserve(BYTE_MAX_BATCH_OPS);
        for (size_t b0 = 0; b0 < cand_ptrs.size(); b0 += BYTE_MAX_BATCH_OPS) {
            const size_t n = std::min<size_t>(BYTE_MAX_BATCH_OPS, cand_ptrs.size() - b0);
            batch.clear();
            for (size_t i = 0; i < n; ++i) {
                byte_batch_item it{};
                it.target_addr = cand_ptrs[b0 + i] + g_rt_layout.uobj_cls;
                it.user_buf = reinterpret_cast<uint64_t>(&cls_ptrs[b0 + i]);
                it.size = 8U;
                batch.push_back(it);
            }
            if (cli.BatchRead(batch)) {
                for (size_t i = 0; i < n; ++i) {
                    if (batch[i].status != 0) cls_ptrs[b0 + i] = 0ULL;
                    else cls_ptrs[b0 + i] = byte_mem::Client::UntagUserPtr(cls_ptrs[b0 + i]);
                }
            }
        }

        // Resolve each valid UObject by its Class name
        std::unordered_map<uint64_t, std::string> cls_names;
        for (size_t i = 0; i < cand_ptrs.size(); ++i) {
            const uint64_t cp = cls_ptrs[i];
            if (!IsValidPtr(cp)) continue;
            auto it = cls_names.find(cp);
            if (it == cls_names.end()) {
                uint32_t fi = 0; std::string nm;
                if (cli.Read<uint32_t>(cp + g_rt_layout.uobj_name, fi)) nm = fn.Get(cli, fi);
                it = cls_names.emplace(cp, std::move(nm)).first;
            }
            const std::string& cnm = it->second;
            if (cnm.empty() || cnm == "None") continue;

            const uint64_t obj = cand_ptrs[i];
            if (cnm.find("StaticMeshComponent") != std::string::npos) {
                inspect_mesh_comp(obj, false);
            } else if (cnm.find("SkeletalMeshComponent") != std::string::npos) {
                inspect_mesh_comp(obj, true);
            } else if (cnm == "StaticMesh" || cnm == "SkeletalMesh") {
                // Direct UStaticMesh* inside DummyItem struct -> find nearby world FVector within +/-0x40 bytes!
                const size_t my_off = cand_offs[i];
                const size_t lo = (my_off > 0x40U) ? (my_off - 0x40U) : 0U;
                const size_t hi = std::min<size_t>(got, my_off + 0x40U);
                for (size_t vo = lo; vo + 12U <= hi; vo += 4U) {
                    float v[3] = {}; std::memcpy(v, raw.data() + vo, 12);
                    if (!std::isfinite(v[0]) || !std::isfinite(v[1]) || !std::isfinite(v[2])) continue;
                    const float mag = std::fabs(v[0]) + std::fabs(v[1]) + std::fabs(v[2]);
                    if (mag < 50.0f || mag > 2000000.0f) continue;
                    const float dx = v[0] - local_pos.x, dy = v[1] - local_pos.y, dz = v[2] - local_pos.z;
                    const float dm = std::sqrt(dx*dx + dy*dy + dz*dz) * 0.01f;
                    if (dm < 0.15f || dm > max_dist_m) continue;

                    uint32_t af = 0; std::string raw_nm;
                    if (cli.Read<uint32_t>(obj + g_rt_layout.uobj_name, af)) raw_nm = fn.Get(cli, af);
                    if (raw_nm.empty() || raw_nm == "None" || IsJunkOrPlaceDummyName(raw_nm)) break;
                    LootRarity rar = RARITY_BLUE;
                    std::string lbl = FormatDummyMeshItemName(raw_nm, rar);
                    ActorSnap s{};
                    s.actor = obj; s.kind = ACTOR_LOOT_ITEM; s.rarity = rar; s.category = LCAT_GROUND;
                    s.label = std::move(lbl); s.pos = { v[0], v[1], v[2] }; s.dist_m = dm;
                    out_items.push_back(std::move(s));
                    break;
                }
            } else if (cnm.find("LiteInventory") != std::string::npos) {
                ReflectLiteInventoryOnce(cli, fn, obj, dc);
                // Skip LiteInventory owned by a character or sitting inside a container/backpack
                if (dc.lite_hidden_off != 0) {
                    uint8_t hb = 0;
                    if (cli.Read<uint8_t>(obj + dc.lite_hidden_off, hb) && (hb & dc.lite_hidden_mask) != 0U) continue;
                }
                if (dc.lite_owner_off != 0) {
                    uint64_t own = 0;
                    if (cli.Read<uint64_t>(obj + dc.lite_owner_off, own) && IsValidPtr(own)) continue;
                }
                if (dc.lite_parent_off != 0) {
                    uint64_t par = 0;
                    if (cli.Read<uint64_t>(obj + dc.lite_parent_off, par) && IsValidPtr(par)) continue;
                }
                if (dc.lite_grid_off != 0) {
                    uint64_t g_ptrs[2] = {};
                    if (cli.ReadRaw(obj + dc.lite_grid_off, g_ptrs, sizeof(g_ptrs)) &&
                        (IsValidPtr(g_ptrs[0]) || IsValidPtr(g_ptrs[1]))) {
                        continue; // Sitting inside a Character / Container inventory grid, NOT loose on ground!
                    }
                }

                // 1) Try reflected MeshComp / ObjectProperty pointers first (UStaticMeshComponent / USkeletalMeshComponent)
                bool handled = false;
                auto try_mesh_ptr = [&](uint64_t mp) -> bool {
                    mp = byte_mem::Client::UntagUserPtr(mp);
                    if (!IsValidPtr(mp)) return false;
                    uint64_t mcls = 0; uint32_t mfn = 0;
                    if (!cli.Read<uint64_t>(mp + g_rt_layout.uobj_cls, mcls) || !IsValidPtr(mcls)) return false;
                    if (!cli.Read<uint32_t>(byte_mem::Client::UntagUserPtr(mcls) + g_rt_layout.uobj_name, mfn)) return false;
                    const std::string mcn = fn.Get(cli, mfn);
                    if (mcn.find("StaticMeshComponent") != std::string::npos) return inspect_mesh_comp(mp, false);
                    if (mcn.find("SkeletalMeshComponent") != std::string::npos) return inspect_mesh_comp(mp, true);
                    return false;
                };
                if (dc.lite_mesh_comp_off != 0) {
                    uint64_t mp = 0;
                    if (cli.Read<uint64_t>(obj + dc.lite_mesh_comp_off, mp)) handled = try_mesh_ptr(mp);
                }
                if (!handled) {
                    for (int oi = 0; oi < dc.lite_obj_cnt; ++oi) {
                        const uint32_t oo = dc.lite_obj_offs[oi];
                        if (oo == dc.lite_owner_off || oo == dc.lite_parent_off || oo == dc.lite_mesh_comp_off) continue;
                        uint64_t mp = 0;
                        if (cli.Read<uint64_t>(obj + oo, mp) && try_mesh_ptr(mp)) {
                            dc.lite_mesh_comp_off = oo;
                            handled = true;
                            break;
                        }
                    }
                }
                if (handled) continue;

                // 2) Fallback: read world position from reflected Location or RootComponent + label from MeshAsset/Str/FName/ItemID
                byte_mem::Vec3 lpos{};
                bool has_lpos = false;
                if (dc.lite_loc_off != 0) {
                    byte_mem::Vec3 cand{};
                    if (cli.Read(obj + dc.lite_loc_off, cand) &&
                        std::isfinite(cand.x) && std::isfinite(cand.y) && std::isfinite(cand.z) &&
                        (std::fabs(cand.x) + std::fabs(cand.y) + std::fabs(cand.z)) >= 50.0f &&
                        (std::fabs(cand.x) + std::fabs(cand.y) + std::fabs(cand.z)) < 2000000.0f) {
                        lpos = cand; has_lpos = true;
                    }
                }
                if (!has_lpos && dc.lite_root_off != 0) {
                    uint64_t lrt = 0;
                    if (cli.Read<uint64_t>(obj + dc.lite_root_off, lrt) && IsValidPtr(lrt)) {
                        has_lpos = ReadSceneWorldPos(cli, lrt, loc_off, gr, ro, lpos);
                    }
                }
                if (!has_lpos) continue;
                const float dx = lpos.x - local_pos.x, dy = lpos.y - local_pos.y, dz = lpos.z - local_pos.z;
                const float dm = std::sqrt(dx*dx + dy*dy + dz*dz) * 0.01f;
                if (dm < 0.15f || dm > max_dist_m) continue;

                std::string raw_nm;
                if (dc.lite_mesh_asset_off != 0) {
                    uint64_t ma = 0; uint32_t af = 0;
                    if (cli.Read<uint64_t>(obj + dc.lite_mesh_asset_off, ma) && IsValidPtr(ma) &&
                        cli.Read<uint32_t>(byte_mem::Client::UntagUserPtr(ma) + g_rt_layout.uobj_name, af)) {
                        raw_nm = fn.Get(cli, af);
                    }
                }
                if (raw_nm.empty() && dc.lite_name_str_off != 0) raw_nm = ReadUe4FString(cli, obj + dc.lite_name_str_off, 28);
                if (raw_nm.empty() && dc.lite_name_fn_off != 0) {
                    uint32_t nf = 0;
                    if (cli.Read<uint32_t>(obj + dc.lite_name_fn_off, nf)) raw_nm = fn.Get(cli, nf);
                }
                LootRarity rar = RARITY_BLUE;
                std::string lbl;
                if (!raw_nm.empty() && raw_nm != "None") {
                    if (IsJunkOrPlaceDummyName(raw_nm)) continue;
                    lbl = FormatDummyMeshItemName(raw_nm, rar);
                } else if (dc.lite_item_id_off != 0) {
                    uint32_t iid = 0;
                    if (cli.Read<uint32_t>(obj + dc.lite_item_id_off, iid) && iid != 0U) {
                        lbl = LookupDummyItemLabel(iid, rar);
                    }
                }
                if (lbl.empty()) continue;
                ActorSnap s{};
                s.actor = obj; s.kind = ACTOR_LOOT_ITEM; s.rarity = rar; s.category = LCAT_GROUND;
                s.loot_prio = (rar >= RARITY_PURPLE) ? 3U : 2U;
                s.label = std::move(lbl); s.pos = lpos; s.dist_m = dm;
                out_items.push_back(std::move(s));
            } else if (cnm.find("BP_") == 0 || cnm.find("SGInventory") != std::string::npos || cnm.find("Item") != std::string::npos) {
                // Live AActor* / SGInventory* pointer inside RuntimeIDToInventory (never treat Characters as loose loot!)
                if (cnm.find("Character") != std::string::npos || cnm.find("EmptyHand") != std::string::npos || IsJunkOrPlaceDummyName(cnm)) continue;
                uint64_t own = 0;
                if (gr.has_owner) {
                    cli.Read<uint64_t>(obj + gr.actor_owner_off, own);
                    own = byte_mem::Client::UntagUserPtr(own);
                }
                // Skip items owned by OTHER characters (worn enemy gear); allow local_pawn ONLY if unattached & dropped >= 0.80m!
                if (IsValidPtr(own) && (local_pawn == 0ULL || own != local_pawn)) continue;
                uint64_t rt = 0;
                if (!cli.Read<uint64_t>(obj + ro.actor_root_comp, rt) || !IsValidPtr(rt)) continue;
                byte_mem::Vec3 pos{};
                uint64_t att_own = 0ULL;
                if (!ReadSceneWorldPos(cli, rt, loc_off, gr, ro, pos, &att_own)) continue;
                const float dx = pos.x - local_pos.x, dy = pos.y - local_pos.y, dz = pos.z - local_pos.z;
                const float dm = std::sqrt(dx*dx + dy*dy + dz*dz) * 0.01f;
                if (dm < 0.15f || dm > max_dist_m) continue;
                if (IsValidPtr(own) && (att_own != 0ULL || dm < 0.80f)) continue;
                // Skip weapon attachments still bolted onto a gun (show the gun, not 6 individual parts!)
                const bool is_adapter = (cnm.find("Adapter") != std::string::npos);
                if (is_adapter && att_own != 0ULL) continue;
                if (gr.actor_hidden_off != 0) {
                    uint8_t hb = 0;
                    if (cli.Read<uint8_t>(obj + gr.actor_hidden_off, hb) && (hb & gr.actor_hidden_mask) != 0U) continue;
                }
                uint32_t af = 0; std::string raw_nm;
                if (cli.Read<uint32_t>(obj + g_rt_layout.uobj_name, af)) raw_nm = fn.Get(cli, af);
                if (raw_nm.empty() || raw_nm == "None") raw_nm = cnm;
                if (IsJunkOrPlaceDummyName(raw_nm)) continue;
                LootRarity rar = RARITY_BLUE;
                std::string lbl = FormatDummyMeshItemName(raw_nm, rar);
                const bool is_weapon = (cnm.find("MainWeapon") != std::string::npos || raw_nm.find("BP_Weapon_") == 0);
                ActorSnap s{};
                s.actor = obj; s.kind = ACTOR_LOOT_ITEM; s.rarity = rar; s.category = LCAT_GROUND;
                s.loot_prio = (rar == RARITY_GOLD) ? 5U : ((is_weapon || rar == RARITY_PURPLE) ? 4U : (is_adapter ? 1U : 2U));
                s.label = std::move(lbl); s.pos = pos; s.dist_m = dm;
                out_items.push_back(std::move(s));
            }
        }

        } // end if (!cand_ptrs.empty())

        // Direct 96-byte (0x60) DummyItems struct fallback (verified in dc_a_diag_3, 5, 6!):
        // Uses slot_is_live() so freed slots are skipped and newly dropped Gold/Purple items show even while streaming!
        if (parse_dummy_96) {
            for (int32_t si = 0; si < avail_slots; ++si) {
                const size_t off = static_cast<size_t>(si) * 0x60U;
                if (!slot_is_live(si, off)) continue;
                uint32_t item_id = 0;
                float loc[3] = {};
                std::memcpy(&item_id, raw.data() + off + 0x08, 4);
                std::memcpy(loc,      raw.data() + off + 0x10, 12);
                if (item_id == 0U) continue;
                if (!std::isfinite(loc[0]) || !std::isfinite(loc[1]) || !std::isfinite(loc[2])) continue;
                const float mag = std::fabs(loc[0]) + std::fabs(loc[1]) + std::fabs(loc[2]);
                if (mag < 50.0f || mag > 2000000.0f) continue;
                const float dx = loc[0] - local_pos.x, dy = loc[1] - local_pos.y, dz = loc[2] - local_pos.z;
                const float dm = std::sqrt(dx*dx + dy*dy + dz*dz) * 0.01f;
                if (dm < 0.15f || dm > max_dist_m) continue;
                bool covered = false;
                for (const auto& ex : out_items) {
                    const float exx = loc[0] - ex.pos.x, exy = loc[1] - ex.pos.y, exz = loc[2] - ex.pos.z;
                    if ((exx*exx + exy*exy + exz*exz) < (35.0f * 35.0f)) { covered = true; break; }
                }
                if (covered) continue;
                std::string fstr = ReadUe4FString(cli, base + off + 0x30U, 40);
                LootRarity rar = RARITY_PURPLE;
                std::string lbl;
                if (!fstr.empty() && fstr != "None" && !IsJunkOrPlaceDummyName(fstr)) {
                    lbl = FormatDummyMeshItemName(fstr, rar);
                } else {
                    lbl = LookupDummyItemLabel(item_id, rar);
                }
                ActorSnap s{};
                s.actor = base + off; s.kind = ACTOR_LOOT_ITEM; s.rarity = rar; s.category = LCAT_GROUND;
                s.loot_prio = (rar == RARITY_GOLD) ? 5U : ((rar == RARITY_PURPLE) ? 4U : 2U);
                s.label = std::move(lbl); s.pos = { loc[0], loc[1], loc[2] }; s.dist_m = dm;
                out_items.push_back(std::move(s));
            }
        }
    };

    // 1. Scan active DummyItems TMap (+0x310, 96B exact) & RuntimeIDToInventory TMap (+0x380, 24B exact)
    scan_tmap_objects(dc.dummy_items_off, 0x60U, 196608U, true);
    scan_tmap_objects(dc.rt_to_inv_off,   0x18U, 131072U, false);

    // 2. Also scan ReUseStaticMeshComponents (+0x360) & ReUseSKMeshComponents (+0x370) if non-empty
    auto scan_mesh_array = [&](uint32_t arr_off, bool is_skeletal) {
        struct { uint64_t data; int32_t cnt; int32_t mx; } arr{};
        if (!cli.Read(dmgr + arr_off, arr) || !IsValidPtr(arr.data) || arr.cnt <= 0 || arr.cnt > 2048) return;
        const int32_t n = std::min<int32_t>(arr.cnt, 512);
        std::vector<uint64_t> comps(static_cast<size_t>(n), 0ULL);
        if (!cli.ReadRaw(byte_mem::Client::UntagUserPtr(arr.data), comps.data(),
                         static_cast<uint32_t>(comps.size() * 8U))) return;
        for (uint64_t raw_c : comps) {
            const uint64_t comp = byte_mem::Client::UntagUserPtr(raw_c);
            if (!IsValidPtr(comp) || !seen_objs.insert(comp).second) continue;
            inspect_mesh_comp(comp, is_skeletal);
        }
    };
    scan_mesh_array(dc.reuse_sm_off, false);
    scan_mesh_array(dc.reuse_sk_off, true);

    // 3. Scan AActor::InstanceComponents & BlueprintCreatedComponents on SGClientDummyInventoryMgr!
    //    (UE4 registers dynamically created UStaticMeshComponent/USkeletalMeshComponent floor meshes here!)
    auto scan_actor_comp_array = [&](uint32_t arr_off) {
        if (arr_off == 0) return;
        struct { uint64_t data; int32_t cnt; int32_t mx; } arr{};
        if (!cli.Read(dmgr + arr_off, arr) || !IsValidPtr(arr.data) || arr.cnt <= 0 || arr.cnt > 4096) return;
        const int32_t n = std::min<int32_t>(arr.cnt, 1024);
        std::vector<uint64_t> comps(static_cast<size_t>(n), 0ULL);
        if (!cli.ReadRaw(byte_mem::Client::UntagUserPtr(arr.data), comps.data(),
                         static_cast<uint32_t>(comps.size() * 8U))) return;

        std::vector<uint64_t> uniq;
        uniq.reserve(comps.size());
        for (uint64_t rc : comps) {
            const uint64_t uc = byte_mem::Client::UntagUserPtr(rc);
            if (IsValidPtr(uc) && seen_objs.insert(uc).second) uniq.push_back(uc);
        }
        if (uniq.empty()) return;

        std::vector<uint64_t> ccls(uniq.size(), 0ULL);
        std::vector<byte_batch_item> batch;
        batch.reserve(BYTE_MAX_BATCH_OPS);
        for (size_t b0 = 0; b0 < uniq.size(); b0 += BYTE_MAX_BATCH_OPS) {
            const size_t bn = std::min<size_t>(BYTE_MAX_BATCH_OPS, uniq.size() - b0);
            batch.clear();
            for (size_t i = 0; i < bn; ++i) {
                byte_batch_item it{};
                it.target_addr = uniq[b0 + i] + g_rt_layout.uobj_cls;
                it.user_buf = reinterpret_cast<uint64_t>(&ccls[b0 + i]);
                it.size = 8U;
                batch.push_back(it);
            }
            if (cli.BatchRead(batch)) {
                for (size_t i = 0; i < bn; ++i) {
                    if (batch[i].status != 0) ccls[b0 + i] = 0ULL;
                    else ccls[b0 + i] = byte_mem::Client::UntagUserPtr(ccls[b0 + i]);
                }
            }
        }

        std::unordered_map<uint64_t, std::string> cnames;
        for (size_t i = 0; i < uniq.size(); ++i) {
            if (!IsValidPtr(ccls[i])) continue;
            auto it = cnames.find(ccls[i]);
            if (it == cnames.end()) {
                uint32_t fi = 0; std::string nm;
                if (cli.Read<uint32_t>(ccls[i] + g_rt_layout.uobj_name, fi)) nm = fn.Get(cli, fi);
                it = cnames.emplace(ccls[i], std::move(nm)).first;
            }
            const std::string& cn = it->second;
            if (cn.find("StaticMeshComponent") != std::string::npos) inspect_mesh_comp(uniq[i], false);
            else if (cn.find("SkeletalMeshComponent") != std::string::npos) inspect_mesh_comp(uniq[i], true);
        }
    };
    scan_actor_comp_array(dc.inst_comps_off);
    scan_actor_comp_array(dc.bp_comps_off);
}

static void DumpLiveRaidDebug(const byte_mem::Client& cli, CachedFNamePool& fn,
                              const WorldSnapshot& ws, const RuntimeOffsets& ro,
                              const GlobalReflectionCache& gr, const SkeletonCalib& sc,
                              std::unordered_map<uint64_t, CachedClassMeta>& cm_cache,
                              uint64_t local_ps,
                              uint64_t live_dummy_mgr,
                              uint32_t levels_off,
                              const std::vector<uint64_t>& aptrs,
                              const std::vector<CachedStaticLoot>& sub_loot,
                              bool cfg_loot_items,
                              uint64_t gu_dm_cls,
                              uint32_t gu_passes,
                              uint32_t gu_objs_seen,
                              size_t   gu_non_cnt) {
    const std::string p_dbg = PathDebugDump();
    FILE* f = std::fopen(p_dbg.c_str(), "wb");
    if (!f) { SetToast("Debug write failed"); return; }
    std::fprintf(f, "=== Runtime Diag (UE4) ===\n");
    std::fprintf(f, "LocalPos=(%.1f,%.1f,%.1f) CamLoc=(%.1f,%.1f,%.1f)\n",
                 ws.local_pos.x, ws.local_pos.y, ws.local_pos.z, ws.cam.loc.x, ws.cam.loc.y, ws.cam.loc.z);
    std::fprintf(f, "PID=%d Map=%s INI=%d CamValid=%d FOV=%.1f Aspect=%u RootLoc=+0x%X\n",
                 ws.pid, ws.map_name.c_str(), ro.loaded_ini ? 1 : 0, ws.cam.valid ? 1 : 0, ws.cam.fov, ws.cam.aspect_constraint, ws.root_loc_off);
    std::fprintf(f, "DynLayout : UObj(Cls=+0x%llX Nm=+0x%llX Out=+0x%llX Chk=%u St=%u) Refl(Sup=+0x%llX ChP=+0x%llX FCls=+0x%X Nxt=+0x%X Nm=+0x%X Off=+0x%X BM=+0x%X)\n",
                 static_cast<unsigned long long>(g_rt_layout.uobj_cls),
                 static_cast<unsigned long long>(g_rt_layout.uobj_name),
                 static_cast<unsigned long long>(g_rt_layout.uobj_outer),
                 g_rt_layout.uobj_chunk_size, g_rt_layout.uobj_item_stride,
                 static_cast<unsigned long long>(g_rt_layout.ref_super),
                 static_cast<unsigned long long>(g_rt_layout.ref_child_props),
                 g_rt_layout.ref_ff_class, g_rt_layout.ref_ff_next,
                 g_rt_layout.ref_ff_name, g_rt_layout.ref_fp_offset, g_rt_layout.ref_fp_bool_mask);
    std::fprintf(f, "GlobalRefl: Owner=+0x%X(%d) Hidden=+0x%X(0x%02X) Attach=+0x%X(%d) RelLoc=+0x%X RelRot=+0x%X(%d) Mesh=+0x%X SkelAsset=+0x%X PawnPS=+0x%X PCPS=+0x%X CharMove=+0x%X LastUpdLoc=+0x%X Vel=+0x%X RepMove=+0x%X \n",
                 gr.actor_owner_off, gr.has_owner ? 1 : 0, gr.actor_hidden_off, gr.actor_hidden_mask,
                 gr.scene_attach_off, gr.has_attach ? 1 : 0, gr.scene_rel_loc_off, gr.scene_rel_rot_off, gr.has_scene_rot ? 1 : 0,
                 gr.char_mesh_off, gr.skel_mesh_asset_off,
                 gr.pawn_player_state_off, gr.pc_player_state_off,
                 gr.char_move_comp_off, gr.move_last_loc_off, gr.move_vel_off, gr.actor_rep_move_off);
    std::fprintf(f, "WorldLvls : LevelsOff=+0x%X LoadedLevels=%d TotalActors=%d\n", levels_off, ws.level_count, ws.total_actors);
    std::fprintf(f, "FastCatch : targets=%d total_r320_hits=%llu\n", ws.fast_catch_targets, static_cast<unsigned long long>(ws.fast_catch_hits));
    std::fprintf(f, "Skeleton  : locked=%d C2W=+0x%X(simd=%d) BoneArr=+0x%X RefBones=+0x%X (%s)\n",
                 sc.offsets_locked ? 1 : 0, sc.c2w_off, sc.c2w_is_simd ? 1 : 0, sc.bone_arr_off, sc.ref_bones_off, sc.diag.c_str());
    for (const auto& skv : sc.skel_asset_cache) {
        if (skv.second.valid && !skv.second.summary.empty()) {
            std::fprintf(f, "  BoneMap[0x%llx]: %s\n", static_cast<unsigned long long>(skv.first), skv.second.summary.c_str());
        }
    }

    if (IsValidPtr(local_ps) || IsValidPtr(live_dummy_mgr)) {
        struct { uint64_t d; int32_t c; int32_t m; } di{}, dc{};
        if (IsValidPtr(local_ps)) {
            cli.Read(local_ps + ro.sgps_dummy_items + 0x110ULL, di);
            cli.Read(local_ps + ro.sgps_dummy_corpses + 0x110ULL, dc);
        }
        std::fprintf(f, "DummyNet  : SyncDummyNetItems=%d (max=%d, data=0x%llx) | SyncDummyNetCorpses=%d (max=%d)\n",
                     di.c, di.m, static_cast<unsigned long long>(di.d), dc.c, dc.m);
        if (di.c > 0 && IsValidPtr(di.d)) {
            uint8_t d0[0xC0] = {};
            if (cli.ReadRaw(byte_mem::Client::UntagUserPtr(di.d), d0, sizeof(d0))) {
                std::fprintf(f, "  SyncDummyNetItems[0] raw (+0x00..+0xB8):\n");
                for (size_t o = 0; o < sizeof(d0); o += 16) {
                    float fl[4] = {}; uint64_t q[2] = {};
                    std::memcpy(fl, d0 + o, 16); std::memcpy(q, d0 + o, 16);
                    std::fprintf(f, "    +0x%02zX: %016llx %016llx | f=(%.1f, %.1f, %.1f, %.1f)\n",
                                 o, static_cast<unsigned long long>(q[0]), static_cast<unsigned long long>(q[1]),
                                 std::isfinite(fl[0]) ? fl[0] : 0.0f, std::isfinite(fl[1]) ? fl[1] : 0.0f,
                                 std::isfinite(fl[2]) ? fl[2] : 0.0f, std::isfinite(fl[3]) ? fl[3] : 0.0f);
                }
            }
        }
        uint64_t dmgr = IsValidPtr(live_dummy_mgr) ? byte_mem::Client::UntagUserPtr(live_dummy_mgr) : 0ULL;
        if (dmgr == 0ULL && ro.sgps_dummy_inv_mgr != 0 && IsValidPtr(local_ps)) {
            uint64_t tmp = 0;
            if (cli.Read<uint64_t>(local_ps + ro.sgps_dummy_inv_mgr, tmp) && IsValidPtr(tmp)) {
                dmgr = byte_mem::Client::UntagUserPtr(tmp);
            }
        }
        if (IsValidPtr(dmgr)) {
            DummyInvMgrCache dbg_dc{};
            ReflectDummyInvMgrOnce(cli, fn, dmgr, dbg_dc);
            int32_t inv_cnt = -1;
            struct { uint64_t d; int32_t c; int32_t m; } sm_arr{}, sk_arr{}, ic_arr{}, bp_arr{};
            cli.Read<int32_t>(dmgr + dbg_dc.inv_count_off, inv_cnt);
            cli.Read(dmgr + dbg_dc.reuse_sm_off, sm_arr);
            cli.Read(dmgr + dbg_dc.reuse_sk_off, sk_arr);
            if (dbg_dc.inst_comps_off != 0) cli.Read(dmgr + dbg_dc.inst_comps_off, ic_arr);
            if (dbg_dc.bp_comps_off != 0) cli.Read(dmgr + dbg_dc.bp_comps_off, bp_arr);
            std::vector<ActorSnap> live_mesh_items;
            ReadClientDummyInventoryLoot(cli, fn, dmgr, gr, ro, ws.root_loc_off, ws.local_pos, 40.0f, dbg_dc, live_mesh_items, ws.local_pawn);
            Ue4TMapHeader dm_hdr{}, rt_hdr{};
            cli.Read(dmgr + dbg_dc.dummy_items_off, dm_hdr);
            cli.Read(dmgr + dbg_dc.rt_to_inv_off, rt_hdr);
            std::string dm_cls_nm;
            {
                uint64_t dcp = 0; uint32_t dfi = 0;
                if (cli.Read<uint64_t>(dmgr + g_rt_layout.uobj_cls, dcp) && IsValidPtr(dcp) &&
                    cli.Read<uint32_t>(byte_mem::Client::UntagUserPtr(dcp) + g_rt_layout.uobj_name, dfi)) {
                    dm_cls_nm = fn.Get(cli, dfi);
                }
            }
            std::fprintf(f, "  ClientDummyInventoryMgr=0x%llx Class='%s' InvCnt=%d DummyItems(num=%d,max=%d,free=%d,data=0x%llx) RTToInv(num=%d,max=%d,data=0x%llx) InstComp(+0x%X)=%d BPComp(+0x%X)=%d ReUseSM=%d ReUseSK=%d Active<=40m=%zu\n",
                         static_cast<unsigned long long>(dmgr), dm_cls_nm.c_str(), inv_cnt,
                         dm_hdr.num, dm_hdr.max_cap, dm_hdr.num_free, static_cast<unsigned long long>(dm_hdr.data),
                         rt_hdr.num, rt_hdr.max_cap, static_cast<unsigned long long>(rt_hdr.data),
                         dbg_dc.inst_comps_off, ic_arr.c, dbg_dc.bp_comps_off, bp_arr.c,
                         sm_arr.c, sk_arr.c, live_mesh_items.size());
            auto dump_map_sample = [&](const char* tag, const Ue4TMapHeader& h) {
                if (h.num <= 0 || !IsValidPtr(h.data)) return;
                uint8_t mb[0xA0] = {};
                if (!cli.ReadRaw(byte_mem::Client::UntagUserPtr(h.data), mb, sizeof(mb))) return;
                std::fprintf(f, "  %s sample (+0x00..+0x98):\n", tag);
                for (size_t o = 0; o < sizeof(mb); o += 16) {
                    uint64_t q[2] = {}; float fl[4] = {};
                    std::memcpy(q, mb + o, 16); std::memcpy(fl, mb + o, 16);
                    std::string pnote;
                    for (int k = 0; k < 2; ++k) {
                        if (IsValidPtr(q[k]) && (q[k] & 7ULL) == 0ULL) {
                            uint64_t uc = 0; uint32_t cf = 0, of = 0;
                            if (cli.Read<uint64_t>(byte_mem::Client::UntagUserPtr(q[k]) + g_rt_layout.uobj_cls, uc) && IsValidPtr(uc)) {
                                cli.Read<uint32_t>(byte_mem::Client::UntagUserPtr(uc) + g_rt_layout.uobj_name, cf);
                                cli.Read<uint32_t>(byte_mem::Client::UntagUserPtr(q[k]) + g_rt_layout.uobj_name, of);
                                pnote += " [" + fn.Get(cli, cf) + ":" + fn.Get(cli, of) + "]";
                            }
                        }
                    }
                    std::fprintf(f, "    +0x%02zX: %016llx %016llx | f=(%.1f,%.1f,%.1f,%.1f)%s\n",
                                 o, static_cast<unsigned long long>(q[0]), static_cast<unsigned long long>(q[1]),
                                 std::isfinite(fl[0]) ? fl[0] : 0.0f, std::isfinite(fl[1]) ? fl[1] : 0.0f,
                                 std::isfinite(fl[2]) ? fl[2] : 0.0f, std::isfinite(fl[3]) ? fl[3] : 0.0f,
                                 pnote.c_str());
                }
            };
            dump_map_sample("DummyItems", dm_hdr);
            dump_map_sample("RTToInv", rt_hdr);
            if (!dbg_dc.lite_fields_diag.empty()) {
                std::fprintf(f, "  LiteInventory FFields: %s\n", dbg_dc.lite_fields_diag.c_str());
            }
            if (rt_hdr.num > 0 && IsValidPtr(rt_hdr.data)) {
                uint8_t rtb[0x120] = {};
                if (cli.ReadRaw(byte_mem::Client::UntagUserPtr(rt_hdr.data), rtb, sizeof(rtb))) {
                    for (size_t o = 0; o + 8U <= sizeof(rtb); o += 8U) {
                        uint64_t p = 0; std::memcpy(&p, rtb + o, 8);
                        if (!IsValidPtr(p) || (p & 7ULL) != 0ULL) continue;
                        p = byte_mem::Client::UntagUserPtr(p);
                        uint64_t uc = 0; uint32_t cf = 0;
                        if (cli.Read<uint64_t>(p + g_rt_layout.uobj_cls, uc) && IsValidPtr(uc) &&
                            cli.Read<uint32_t>(byte_mem::Client::UntagUserPtr(uc) + g_rt_layout.uobj_name, cf) &&
                            fn.Get(cli, cf).find("LiteInventory") != std::string::npos) {
                            uint8_t lb[0x120] = {};
                            if (cli.ReadRaw(p, lb, sizeof(lb))) {
                                std::fprintf(f, "  LiteInventory sample @0x%llx (+0x28..+0x118):\n", static_cast<unsigned long long>(p));
                                for (size_t lo = 0x28; lo + 16 <= sizeof(lb); lo += 16) {
                                    uint64_t q[2] = {}; float fl[4] = {};
                                    std::memcpy(q, lb + lo, 16); std::memcpy(fl, lb + lo, 16);
                                    std::fprintf(f, "    +0x%03zX: %016llx %016llx | f=(%.1f,%.1f,%.1f,%.1f)\n",
                                                 lo, static_cast<unsigned long long>(q[0]), static_cast<unsigned long long>(q[1]),
                                                 std::isfinite(fl[0]) ? fl[0] : 0.0f, std::isfinite(fl[1]) ? fl[1] : 0.0f,
                                                 std::isfinite(fl[2]) ? fl[2] : 0.0f, std::isfinite(fl[3]) ? fl[3] : 0.0f);
                                }
                            }
                            break;
                        }
                    }
                }
            }
            std::sort(live_mesh_items.begin(), live_mesh_items.end(),
                      [](const ActorSnap& a, const ActorSnap& b) { return a.dist_m < b.dist_m; });
            for (size_t li = 0; li < std::min<size_t>(live_mesh_items.size(), 15U); ++li) {
                const auto& it = live_mesh_items[li];
                std::fprintf(f, "    %4.1fm Rar=%d Label='%s' Pos=(%.1f,%.1f,%.1f)\n",
                             it.dist_m, static_cast<int>(it.rarity), it.label.c_str(), it.pos.x, it.pos.y, it.pos.z);
            }
        } else {
            std::fprintf(f, "  ClientDummyInventoryMgr=0x%llx (NULL at local_ps=0x%llx + 0x%llX; refl_mgr=+0x%X refl_items=+0x%X)\n",
                         static_cast<unsigned long long>(dmgr),
                         static_cast<unsigned long long>(local_ps),
                         static_cast<unsigned long long>(ro.sgps_dummy_inv_mgr),
                         gr.ps_dummy_mgr_off, gr.ps_dummy_items_off);
            if (ws.ue4_base != 0 && ro.rva_guobject_objs != 0) {
                uint8_t gh[32] = {};
                const bool gok = cli.ReadRaw(ws.ue4_base + ro.rva_guobject_objs, gh, sizeof(gh));
                uint64_t gop = 0; int32_t g0 = 0, g1 = 0, g2 = 0, g3 = 0;
                std::memcpy(&gop, gh + 0, 8);
                std::memcpy(&g0,  gh + 16, 4); std::memcpy(&g1, gh + 20, 4);
                std::memcpy(&g2,  gh + 24, 4); std::memcpy(&g3, gh + 28, 4);
                std::fprintf(f, "  GUObjHdr(rd=%d rva=0x%llX): op=0x%llx me=%d ne=%d mc=%d nc=%d | cfg_items=%d dm_cls=0x%llx passes=%u seen=%u non_cls=%zu\n",
                             gok ? 1 : 0, static_cast<unsigned long long>(ro.rva_guobject_objs),
                             static_cast<unsigned long long>(gop), g0, g1, g2, g3,
                             cfg_loot_items ? 1 : 0, static_cast<unsigned long long>(gu_dm_cls),
                             gu_passes, gu_objs_seen, gu_non_cnt);
                const uint64_t uop = byte_mem::Client::UntagUserPtr(gop);
                if (gok && IsValidPtr(uop) && g1 > 0 && g1 <= 4000000 && g3 > 0 && g3 <= 256) {
                    uint64_t ch0 = 0, o0 = 0, c0p = 0;
                    std::string c0n;
                    if (cli.Read<uint64_t>(uop, ch0) && IsValidPtr(ch0)) {
                        ch0 = byte_mem::Client::UntagUserPtr(ch0);
                        if (cli.Read<uint64_t>(ch0, o0) && IsValidPtr(o0)) {
                            o0 = byte_mem::Client::UntagUserPtr(o0);
                            if (cli.Read<uint64_t>(o0 + g_rt_layout.uobj_cls, c0p) && IsValidPtr(c0p)) {
                                c0p = byte_mem::Client::UntagUserPtr(c0p);
                                uint32_t fi0 = 0;
                                if (cli.Read<uint32_t>(c0p + g_rt_layout.uobj_name, fi0)) c0n = fn.Get(cli, fi0);
                            }
                        }
                    }
                    std::fprintf(f, "  GUObjCh0: ch0=0x%llx o0=0x%llx c0='%s'\n",
                                 static_cast<unsigned long long>(ch0),
                                 static_cast<unsigned long long>(o0), c0n.c_str());

                    // One-shot diagnostic sweep over GUObjectArray for any class matching dummy/inventory-mgr
                    std::unordered_set<uint64_t> seen_c;
                    seen_c.reserve(2048);
                    int hit_printed = 0;
                    const uint32_t csz = g_rt_layout.uobj_chunk_size;
                    const uint32_t strd = g_rt_layout.uobj_item_stride;
                    uint8_t dbuf[4096];
                    for (int32_t ci = 0; ci < g3 && hit_printed < 12; ++ci) {
                        uint64_t cp_ch = 0;
                        if (!cli.Read<uint64_t>(uop + static_cast<uint64_t>(ci) * 8ULL, cp_ch) || !IsValidPtr(cp_ch)) continue;
                        cp_ch = byte_mem::Client::UntagUserPtr(cp_ch);
                        const int32_t lim = std::min<int32_t>(static_cast<int32_t>(csz), g1 - ci * static_cast<int32_t>(csz));
                        for (int32_t off_i = 0; off_i < lim && hit_printed < 12; ) {
                            const uint64_t va = cp_ch + static_cast<uint64_t>(off_i) * strd;
                            const uint32_t prem = static_cast<uint32_t>(0x1000ULL - (va & 0xFFFULL));
                            const int32_t bn = std::min<int32_t>({ 128, lim - off_i, std::max<int32_t>(1, static_cast<int32_t>(prem / strd)) });
                            const uint32_t rb = static_cast<uint32_t>(bn) * strd;
                            if (rb <= sizeof(dbuf) && cli.ReadRaw(va, dbuf, rb)) {
                                for (int32_t k = 0; k < bn && hit_printed < 12; ++k) {
                                    uint64_t ob = 0;
                                    std::memcpy(&ob, dbuf + static_cast<size_t>(k) * strd, 8);
                                    ob = byte_mem::Client::UntagUserPtr(ob);
                                    if (!IsValidPtr(ob)) continue;
                                    uint64_t cl = 0;
                                    if (!cli.Read<uint64_t>(ob + g_rt_layout.uobj_cls, cl) || !IsValidPtr(cl)) continue;
                                    cl = byte_mem::Client::UntagUserPtr(cl);
                                    if (!seen_c.insert(cl).second) continue;
                                    uint32_t cfi = 0;
                                    std::string cn;
                                    if (cli.Read<uint32_t>(cl + g_rt_layout.uobj_name, cfi)) cn = fn.Get(cli, cfi);
                                    const std::string cnl = ToLowerStr(cn);
                                    if (cnl.find("dummy") != std::string::npos ||
                                        (cnl.find("inventory") != std::string::npos &&
                                         (cnl.find("mgr") != std::string::npos || cnl.find("manager") != std::string::npos))) {
                                        std::fprintf(f, "    GUObjMatch[%d]: cls=0x%llx name='%s' sample_obj=0x%llx\n",
                                                     hit_printed, static_cast<unsigned long long>(cl), cn.c_str(),
                                                     static_cast<unsigned long long>(ob));
                                        hit_printed++;
                                    }
                                }
                            }
                            off_i += bn;
                        }
                    }
                    std::fprintf(f, "  GUObjScanDiag: unique_classes=%zu matches=%d\n", seen_c.size(), hit_printed);
                }
            }
        }
    } else {
        std::fprintf(f, "DummyNet  : local_ps=0x0 (PlayerState unresolved)\n");
    }

    // GameState::PlayerArray live player dump
    {
        uint64_t gs = 0;
        if (ws.gworld != 0 && cli.Read<uint64_t>(ws.gworld + ro.world_game_state, gs) && IsValidPtr(gs)) {
            gs = byte_mem::Client::UntagUserPtr(gs);
            struct { uint64_t data; int32_t cnt; int32_t max; } pa{};
            if (cli.Read(gs + ro.gs_player_array, pa)) {
                std::fprintf(f, "\n--- GameState::PlayerArray (cnt=%d, max=%d, local_pawn=0x%llx, local_ps=0x%llx) ---\n",
                             pa.cnt, pa.max, static_cast<unsigned long long>(ws.local_pawn), static_cast<unsigned long long>(local_ps));
                if (IsValidPtr(pa.data) && pa.cnt > 0 && pa.cnt <= 256) {
                    const int32_t pn = std::min<int32_t>(pa.cnt, 20);
                    std::vector<uint64_t> ps_ptrs(static_cast<size_t>(pn), 0ULL);
                    if (cli.ReadRaw(byte_mem::Client::UntagUserPtr(pa.data), ps_ptrs.data(), static_cast<uint32_t>(ps_ptrs.size() * 8U))) {
                        for (int32_t i = 0; i < pn; ++i) {
                            uint64_t ps = byte_mem::Client::UntagUserPtr(ps_ptrs[static_cast<size_t>(i)]);
                            if (!IsValidPtr(ps)) continue;
                            uint64_t pp = 0, sgc = 0; int32_t tm = -1; uint8_t dt = 0, bf = 0;
                            cli.Read<uint64_t>(ps + ro.ps_pawn_private, pp);
                            cli.Read<uint64_t>(ps + ro.sgps_character, sgc);
                            cli.Read<int32_t>(ps + ro.sgps_team_index, tm);
                            cli.Read<uint8_t>(ps + ro.sgps_death_type, dt);
                            cli.Read<uint8_t>(ps + ro.ps_bot_flags, bf);
                            std::string nm = ReadUe4FString(cli, ps + ro.sgps_zone_name, 20);
                            if (nm.empty()) nm = ReadUe4FString(cli, ps + ro.ps_player_name, 20);
                            const uint64_t up = byte_mem::Client::UntagUserPtr(pp);
                            const uint64_t us = byte_mem::Client::UntagUserPtr(sgc);
                            const uint64_t lp = IsValidPtr(up) ? up : us;
                            float pdm = -1.0f, r320m = -1.0f, qn = 0.0f; uint8_t ph = 0;
                            if (IsValidPtr(lp)) {
                                if (gr.actor_hidden_off != 0) {
                                    uint8_t hb = 0;
                                    if (cli.Read<uint8_t>(lp + gr.actor_hidden_off, hb) && (hb & gr.actor_hidden_mask) != 0U) ph = 1;
                                }
                                uint64_t prt = 0; byte_mem::Vec3 pp3{};
                                if (cli.Read<uint64_t>(lp + ro.actor_root_comp, prt) && IsValidPtr(prt)) {
                                    prt = byte_mem::Client::UntagUserPtr(prt);
                                    if (ReadSceneWorldPos(cli, prt, ws.root_loc_off, gr, ro, pp3)) {
                                        const float dx = pp3.x - ws.local_pos.x, dy = pp3.y - ws.local_pos.y, dz = pp3.z - ws.local_pos.z;
                                        pdm = std::sqrt(dx*dx + dy*dy + dz*dz) * 0.01f;
                                    }
                                    FTransform48 c2w{};
                                    if (cli.Read(prt + ro.mesh_comp_to_world, c2w) &&
                                        std::isfinite(c2w.tx) && std::isfinite(c2w.ty) && std::isfinite(c2w.tz) &&
                                        std::fabs(c2w.tx) < 1000000.0f) {
                                        const float dx = c2w.tx - ws.local_pos.x, dy = c2w.ty - ws.local_pos.y, dz = c2w.tz - ws.local_pos.z;
                                        r320m = std::sqrt(dx*dx + dy*dy + dz*dz) * 0.01f;
                                        qn = c2w.qx*c2w.qx + c2w.qy*c2w.qy + c2w.qz*c2w.qz + c2w.qw*c2w.qw;
                                    }
                                }
                            }
                            float cmovm = -1.0f;
                            if (IsValidPtr(lp) && gr.char_move_comp_off != 0 && gr.move_last_loc_off != 0) {
                                uint64_t cm_p = 0; byte_mem::Vec3 cl{};
                                if (cli.Read<uint64_t>(lp + gr.char_move_comp_off, cm_p) && IsValidPtr(cm_p) &&
                                    cli.Read(byte_mem::Client::UntagUserPtr(cm_p) + gr.move_last_loc_off, cl) &&
                                    std::isfinite(cl.x) && std::isfinite(cl.y) && std::isfinite(cl.z) &&
                                    std::fabs(cl.x) < 1000000.0f) {
                                    const float dx = cl.x - ws.local_pos.x, dy = cl.y - ws.local_pos.y, dz = cl.z - ws.local_pos.z;
                                    cmovm = std::sqrt(dx*dx + dy*dy + dz*dz) * 0.01f;
                                }
                            }
                            float repm = -1.0f;
                            if (IsValidPtr(lp) && gr.actor_rep_move_off != 0) {
                                byte_mem::Vec3 rl{};
                                if (cli.Read(lp + gr.actor_rep_move_off, rl) &&
                                    std::isfinite(rl.x) && std::isfinite(rl.y) && std::isfinite(rl.z) &&
                                    (std::fabs(rl.x) + std::fabs(rl.y) + std::fabs(rl.z)) >= 50.0f &&
                                    std::fabs(rl.x) < 1000000.0f) {
                                    const float dx = rl.x - ws.local_pos.x, dy = rl.y - ws.local_pos.y, dz = rl.z - ws.local_pos.z;
                                    repm = std::sqrt(dx*dx + dy*dy + dz*dz) * 0.01f;
                                }
                            }
                            std::fprintf(f, "  [%2d] PS=0x%llx Pawn=0x%llx R154=%.1fm R320=%.1fm(q=%.2f) CMov=%.1fm RepM=%.1fm Hid=%u Team=%d Name='%s'%s\n",
                                         i, static_cast<unsigned long long>(ps), static_cast<unsigned long long>(up),
                                         pdm, r320m, std::isfinite(qn) ? qn : -1.0f, cmovm, repm, ph, tm,
                                         nm.c_str(), (ps == local_ps) ? " <-- LOCAL" : "");
                        }
                    }
                }
            }
        }
    }

    // Per-Class Character Reflection Table
    std::fprintf(f, "\n--- Per-Class Character Reflection ---\n");
    for (const auto& kv : cm_cache) {
        const auto& m = kv.second;
        if (!m.is_character || !m.char_refl_done) continue;
        std::fprintf(f, "  Class=%s (AI=%d): Mesh=+0x%X CorpseComp=+0x%X DeathComp=+0x%X AISound=+0x%X DeadSigs=%zu DeathCompSigs=%zu\n",
                     m.name.c_str(), m.is_ai_char ? 1 : 0, m.mesh_off, m.corpse_comp_off, m.death_comp_off,
                     m.ai_sound_comp_off, m.char_dead_signals.size(), m.death_comp_signals.size());
        for (const auto& s : m.death_comp_signals) {
            std::fprintf(f, "    DeathCompSig: %s @ +0x%X (enum=%d mask=0x%02X)\n", s.name.c_str(), s.off, s.is_enum_or_byte ? 1 : 0, s.mask);
        }
    }

    std::fprintf(f, "\n--- Live Nearby Characters (Skipping SGPooled/Bullet Spam!) ---\n");
    int chars_p = 0, loot_p = 0;
    std::vector<std::string> loot_lines;
    for (uint64_t ap : aptrs) {
        if (!IsValidPtr(ap)) continue;
        ap = byte_mem::Client::UntagUserPtr(ap);
        if (ap == ws.local_pawn) continue;
        uint64_t cls = 0, rt = 0;
        if (!cli.Read<uint64_t>(ap + g_rt_layout.uobj_cls, cls) || !IsValidPtr(cls)) continue;
        cls = byte_mem::Client::UntagUserPtr(cls);
        auto it = cm_cache.find(cls);
        if (it == cm_cache.end() || it->second.rejected) continue;
        const auto& cm = it->second;

        if (!cli.Read<uint64_t>(ap + ro.actor_root_comp, rt) || !IsValidPtr(rt)) continue;
        rt = byte_mem::Client::UntagUserPtr(rt);
        byte_mem::Vec3 p{};
        if (!cli.Read<byte_mem::Vec3>(rt + ws.root_loc_off, p) || !std::isfinite(p.x)) continue;
        const float dm = std::sqrt((p.x - ws.local_pos.x)*(p.x - ws.local_pos.x) +
                                   (p.y - ws.local_pos.y)*(p.y - ws.local_pos.y) +
                                   (p.z - ws.local_pos.z)*(p.z - ws.local_pos.z)) * 0.01f;

        if (cm.is_character && chars_p < 18 && dm <= 120.0f) {
            std::string aname = cm.is_ai_char ? ReadUe4FString(cli, ap + ro.sgai_name, 20) : "";
            std::string stag  = cm.is_ai_char ? ReadUe4FString(cli, ap + 0x2280ULL, 20) : "";
            std::string dname = cm.is_ai_char ? ReadUe4FString(cli, ap + 0x2260ULL, 16) : "";
            uint8_t sqt = 255, b_act = 255, sk = 255, crdy = 255;
            int32_t ailvl = -1;
            if (cm.is_ai_char) {
                cli.Read<uint8_t>(ap + ro.sgai_squad_type, sqt);
                cli.Read<int32_t>(ap + 0x20A0ULL, ailvl);
                cli.Read<uint8_t>(ap + ro.sgai_active, b_act);
                cli.Read<uint8_t>(ap + ro.sgai_safe_keeper, sk);
            }
            if (cm.corpse_comp_off != 0) {
                uint64_t cc = 0;
                if (cli.Read<uint64_t>(ap + cm.corpse_comp_off, cc) && IsValidPtr(cc)) {
                    cli.Read<uint8_t>(byte_mem::Client::UntagUserPtr(cc) + cm.corpse_ready_off, crdy);
                }
            }
            float hhp = -1.0f, chp = -1.0f;
            if (cm.ai_sound_comp_off != 0) {
                uint64_t as = 0;
                if (cli.Read<uint64_t>(ap + cm.ai_sound_comp_off, as) && IsValidPtr(as)) {
                    cli.Read<float>(byte_mem::Client::UntagUserPtr(as) + 0x7E0ULL, hhp);
                    cli.Read<float>(byte_mem::Client::UntagUserPtr(as) + 0x7E4ULL, chp);
                }
            }
            uint64_t dps = 0; int32_t pteam = -1; uint8_t pbot = 255, pdt = 255, phid = 0; std::string pname;
            if (gr.actor_hidden_off != 0) {
                uint8_t hb = 0;
                if (cli.Read<uint8_t>(ap + gr.actor_hidden_off, hb) && (hb & gr.actor_hidden_mask) != 0U) phid = 1;
            }
            if (!cm.is_ai_char && gr.pawn_player_state_off != 0 &&
                cli.Read<uint64_t>(ap + gr.pawn_player_state_off, dps) && IsValidPtr(dps)) {
                dps = byte_mem::Client::UntagUserPtr(dps);
                cli.Read<int32_t>(dps + ro.sgps_team_index, pteam);
                cli.Read<uint8_t>(dps + ro.sgps_death_type, pdt);
                uint8_t bf = 0; cli.Read<uint8_t>(dps + ro.ps_bot_flags, bf);
                pbot = (bf & ro.ps_bot_mask) != 0U ? 1 : 0;
                pname = ReadUe4FString(cli, dps + ro.sgps_zone_name, 20);
                if (pname.empty()) pname = ReadUe4FString(cli, dps + ro.ps_player_name, 20);
            }
            if (!cm.is_ai_char) {
                std::fprintf(f, "  %5.1fm Class=%-28s PS=0x%llx Team=%d Bot=%u DType=%u Hid=%u cRdy=%u Name='%s' Pos=(%.0f,%.0f,%.0f)\n",
                             dm, cm.name.c_str(), static_cast<unsigned long long>(dps), pteam, pbot, pdt, phid, crdy, pname.c_str(), p.x, p.y, p.z);
            } else {
                int32_t dbg_ait = -1;
                cli.Read<int32_t>(ap + ro.sgai_team_index, dbg_ait);
                std::fprintf(f, "  %5.1fm Class=%-26s AITeam=%d AIName='%s' Tag='%s' SqType=%u SK=%u bAct=%u Hid=%u cRdy=%u\n",
                             dm, cm.name.c_str(), dbg_ait, aname.c_str(), stag.c_str(), sqt, sk, b_act, phid, crdy);
            }
            chars_p++;
        } else if ((cm.is_container || cm.is_inventory || cm.is_pickup) && loot_p < 25 && dm <= 60.0f) {
            uint64_t own = 0, att = 0;
            if (gr.has_owner)  cli.Read<uint64_t>(ap + gr.actor_owner_off, own);
            if (gr.has_attach) cli.Read<uint64_t>(rt + gr.scene_attach_off, att);
            uint32_t af = 0; std::string anm;
            if (cli.Read<uint32_t>(ap + g_rt_layout.uobj_name, af)) anm = fn.Get(cli, af);
            char lb[256];
            std::snprintf(lb, sizeof(lb), "  %5.1fm Class=%-28s Inst='%s' Own=%d Att=%d",
                          dm, cm.name.c_str(), anm.c_str(), own != 0 ? 1 : 0, att != 0 ? 1 : 0);
            loot_lines.emplace_back(lb);
            loot_p++;
        }
    }
    // Dump raw Mesh diagnostic on the first alive BP_UamAICharacter_C if skeleton isn't locked yet
    if (!sc.offsets_locked || sc.ref_bones_off == 0 || sc.c2w_off == 0) {
        for (uint64_t ap : aptrs) {
            if (!IsValidPtr(ap)) continue;
            ap = byte_mem::Client::UntagUserPtr(ap);
            if (ap == ws.local_pawn) continue;
            uint64_t cls = 0;
            if (!cli.Read<uint64_t>(ap + g_rt_layout.uobj_cls, cls) || !IsValidPtr(cls)) continue;
            auto it = cm_cache.find(byte_mem::Client::UntagUserPtr(cls));
            if (it == cm_cache.end() || !it->second.is_ai_char) continue;
            uint64_t mesh = 0, rt = 0;
            if (!cli.Read<uint64_t>(ap + it->second.mesh_off, mesh) || !IsValidPtr(mesh)) continue;
            if (!cli.Read<uint64_t>(ap + ro.actor_root_comp, rt) || !IsValidPtr(rt)) continue;
            byte_mem::Vec3 rpos{};
            cli.Read<byte_mem::Vec3>(byte_mem::Client::UntagUserPtr(rt) + ws.root_loc_off, rpos);
            const float d_m = std::sqrt((rpos.x - ws.local_pos.x)*(rpos.x - ws.local_pos.x) +
                                        (rpos.y - ws.local_pos.y)*(rpos.y - ws.local_pos.y) +
                                        (rpos.z - ws.local_pos.z)*(rpos.z - ws.local_pos.z)) * 0.01f;
            if (!std::isfinite(d_m) || d_m < 1.0f || d_m > 85.0f) continue;
            mesh = byte_mem::Client::UntagUserPtr(mesh);
            float dbg_rrot[3] = {}, dbg_mrot[3] = {}, dbg_rq[4] = {}, dbg_mq[4] = {};
            const uint32_t droff = gr.has_scene_rot ? gr.scene_rel_rot_off : static_cast<uint32_t>(ro.scene_rel_rot);
            cli.ReadRaw(byte_mem::Client::UntagUserPtr(rt) + droff, dbg_rrot, sizeof(dbg_rrot));
            cli.ReadRaw(mesh + droff, dbg_mrot, sizeof(dbg_mrot));
            cli.ReadRaw(byte_mem::Client::UntagUserPtr(rt) + ro.mesh_comp_to_world, dbg_rq, sizeof(dbg_rq));
            cli.ReadRaw(mesh + ro.mesh_comp_to_world, dbg_mq, sizeof(dbg_mq));
            std::fprintf(f, "\n--- Live Mesh Diagnostic (Pawn=0x%llx Mesh=0x%llx Root=(%.1f,%.1f,%.1f)) ---\n",
                         static_cast<unsigned long long>(ap), static_cast<unsigned long long>(mesh), rpos.x, rpos.y, rpos.z);
            std::fprintf(f, "  Rot@+0x%X: Root=(%.1f,%.1f,%.1f) Mesh=(%.1f,%.1f,%.1f) | C2W.Q@+0x%llX: Root=(%.2f,%.2f,%.2f,%.2f) Mesh=(%.2f,%.2f,%.2f,%.2f)\n",
                         droff, dbg_rrot[0], dbg_rrot[1], dbg_rrot[2], dbg_mrot[0], dbg_mrot[1], dbg_mrot[2],
                         static_cast<unsigned long long>(ro.mesh_comp_to_world),
                         dbg_rq[0], dbg_rq[1], dbg_rq[2], dbg_rq[3], dbg_mq[0], dbg_mq[1], dbg_mq[2], dbg_mq[3]);
            std::vector<uint8_t> mb(0x1400, 0U);
            for (size_t off = 0; off < mb.size(); off += 0x400) {
                cli.ReadRaw(mesh + off, mb.data() + off, static_cast<uint32_t>(std::min<size_t>(0x400, mb.size() - off)));
            }
            std::fprintf(f, "  Matching RootPos (%.1f,%.1f,%.1f) inside Mesh+0x080..0x400:\n", rpos.x, rpos.y, rpos.z);
            for (uint32_t off = 0x080U; off + 12U <= 0x400U; off += 4U) {
                float p[3] = {}; std::memcpy(p, mb.data() + off, 12);
                if (std::isfinite(p[0]) && std::isfinite(p[1]) && std::isfinite(p[2]) &&
                    std::hypot(p[0] - rpos.x, p[1] - rpos.y) < 260.0f && std::fabs(p[2] - rpos.z) < 260.0f) {
                    float q[4] = {}, s[4] = {};
                    if (off >= 0x10U) std::memcpy(q, mb.data() + off - 0x10U, 16);
                    if (off + 28U <= mb.size()) std::memcpy(s, mb.data() + off + 12U, 16);
                    std::fprintf(f, "    Trans@+0x%03X (C2W@+0x%03X): Q=(%.2f,%.2f,%.2f,%.2f) T=(%.1f,%.1f,%.1f) S_nv=(%.2f,%.2f,%.2f) pad=%.2f\n",
                                 off, off >= 0x10U ? off - 0x10U : 0U, q[0], q[1], q[2], q[3], p[0], p[1], p[2], s[0], s[1], s[2], s[3]);
                }
            }
            std::fprintf(f, "  TArray-like slots in Mesh+0x600..0x1380 (cnt 20..512):\n");
            int tc = 0;
            for (uint32_t off = 0x600U; off + 16U <= static_cast<uint32_t>(mb.size()) && tc < 12; off += 8U) {
                uint64_t d = 0; int32_t c = 0, mx = 0;
                std::memcpy(&d, mb.data() + off, 8); std::memcpy(&c, mb.data() + off + 8, 4); std::memcpy(&mx, mb.data() + off + 12, 4);
                if (IsValidPtr(d) && c >= 20 && c <= 512 && mx >= c && mx <= 1024) {
                    float b0[12] = {};
                    cli.ReadRaw(byte_mem::Client::UntagUserPtr(d), b0, sizeof(b0));
                    std::fprintf(f, "    M+0x%03X: Data=0x%llx Cnt=%d Max=%d | B0 Q=(%.2f,%.2f,%.2f,%.2f) T=(%.1f,%.1f,%.1f) S=(%.2f,%.2f,%.2f)\n",
                                 off, static_cast<unsigned long long>(d), c, mx,
                                 b0[0], b0[1], b0[2], b0[3], b0[4], b0[5], b0[6], b0[8], b0[9], b0[10]);
                    tc++;
                }
            }
            if (gr.skel_mesh_asset_off != 0) {
                uint64_t sa = 0;
                if (cli.Read<uint64_t>(mesh + gr.skel_mesh_asset_off, sa) && IsValidPtr(sa)) {
                    sa = byte_mem::Client::UntagUserPtr(sa);
                    std::fprintf(f, "  USkeletalMesh=0x%llx TArrays (+0x040..+0x580, cnt 20..450):\n",
                                 static_cast<unsigned long long>(sa));
                    std::vector<uint8_t> smb(0x580, 0U);
                    for (size_t o = 0; o < smb.size(); o += 0x400) {
                        cli.ReadRaw(sa + o, smb.data() + o, static_cast<uint32_t>(std::min<size_t>(0x400, smb.size() - o)));
                    }
                    int scnt = 0;
                    for (uint32_t o = 0x040U; o + 16U <= static_cast<uint32_t>(smb.size()) && scnt < 10; o += 8U) {
                        uint64_t d = 0; int32_t c = 0, mx = 0;
                        std::memcpy(&d, smb.data() + o, 8); std::memcpy(&c, smb.data() + o + 8, 4); std::memcpy(&mx, smb.data() + o + 12, 4);
                        if (IsValidPtr(d) && c >= 20 && c <= 450 && mx >= c && mx <= 1024) {
                            uint8_t rb[64] = {};
                            cli.ReadRaw(byte_mem::Client::UntagUserPtr(d), rb, sizeof(rb));
                            uint32_t f0 = 0, f1_12 = 0, f1_16 = 0; int32_t p0 = 0;
                            std::memcpy(&f0, rb, 4); std::memcpy(&p0, rb + 8, 4);
                            std::memcpy(&f1_12, rb + 12, 4); std::memcpy(&f1_16, rb + 16, 4);
                            std::fprintf(f, "    SM+0x%03X: Cnt=%d Max=%d | p0=%d n0='%s' n1(12B)='%s' n1(16B)='%s'\n",
                                         o, c, mx, p0, fn.Get(cli, f0).c_str(), fn.Get(cli, f1_12).c_str(), fn.Get(cli, f1_16).c_str());
                            scnt++;
                        }
                    }
                }
            }
            break;
        }
    }

    // Deep Remote-Player Forensic Probe (proves exact live position source for BP_PersonalBattleCharacter_C / BP_UamCharacter_C!)
    {
        std::fprintf(f, "\n--- Remote Player Position Forensics (Dogtags / Proxies / Pawn+Root+Mesh <110m FVectors) ---\n");
        // 1. Worn Dogtags & MainWeapons (<80m, Own=1) with exact Owner pointer & Class!
        int dg_n = 0;
        for (uint64_t ap : aptrs) {
            if (!IsValidPtr(ap) || dg_n >= 16) continue;
            ap = byte_mem::Client::UntagUserPtr(ap);
            uint64_t cls = 0, rt = 0;
            if (!cli.Read<uint64_t>(ap + g_rt_layout.uobj_cls, cls) || !IsValidPtr(cls)) continue;
            uint32_t cf = 0; std::string cnm;
            if (cli.Read<uint32_t>(byte_mem::Client::UntagUserPtr(cls) + g_rt_layout.uobj_name, cf)) cnm = fn.Get(cli, cf);
            const bool is_proxy = (cnm.find("Proxy") != std::string::npos && cnm.find("Character") != std::string::npos);
            const bool is_gear  = (cnm.find("Dogtag") != std::string::npos || cnm.find("MainWeapon") != std::string::npos);
            if (!is_proxy && !is_gear) continue;
            if (!cli.Read<uint64_t>(ap + ro.actor_root_comp, rt) || !IsValidPtr(rt)) continue;
            byte_mem::Vec3 p{}; uint64_t att_own = 0;
            if (!ReadSceneWorldPos(cli, rt, ws.root_loc_off, gr, ro, p, &att_own)) continue;
            const float dm = std::sqrt((p.x - ws.local_pos.x)*(p.x - ws.local_pos.x) +
                                       (p.y - ws.local_pos.y)*(p.y - ws.local_pos.y) +
                                       (p.z - ws.local_pos.z)*(p.z - ws.local_pos.z)) * 0.01f;
            if (!is_proxy && (dm < 2.0f || dm > 85.0f)) continue;
            uint64_t own = 0;
            if (gr.has_owner) { cli.Read<uint64_t>(ap + gr.actor_owner_off, own); own = byte_mem::Client::UntagUserPtr(own); }
            std::string own_cls = "NULL";
            if (IsValidPtr(own)) {
                uint64_t ocp = 0; uint32_t ocf = 0;
                if (cli.Read<uint64_t>(own + g_rt_layout.uobj_cls, ocp) && IsValidPtr(ocp) &&
                    cli.Read<uint32_t>(byte_mem::Client::UntagUserPtr(ocp) + g_rt_layout.uobj_name, ocf)) {
                    own_cls = fn.Get(cli, ocf);
                }
            }
            int own_in_aptrs = 0, own_tm = -1; uint8_t own_hid = 0, own_crdy = 255; uint64_t own_dps = 0; std::string own_nm;
            if (IsValidPtr(own) && own_cls.find("Character") != std::string::npos) {
                for (uint64_t a2 : aptrs) if (a2 == own) { own_in_aptrs = 1; break; }
                if (gr.actor_hidden_off != 0) {
                    uint8_t hb = 0;
                    if (cli.Read<uint8_t>(own + gr.actor_hidden_off, hb) && (hb & gr.actor_hidden_mask) != 0U) own_hid = 1;
                }
                if (gr.pawn_player_state_off != 0 && cli.Read<uint64_t>(own + gr.pawn_player_state_off, own_dps) && IsValidPtr(own_dps)) {
                    own_dps = byte_mem::Client::UntagUserPtr(own_dps);
                    cli.Read<int32_t>(own_dps + ro.sgps_team_index, own_tm);
                    own_nm = ReadUe4FString(cli, own_dps + ro.sgps_zone_name, 16);
                    if (own_nm.empty()) own_nm = ReadUe4FString(cli, own_dps + ro.ps_player_name, 16);
                }
                const uint32_t cc_off = (own_cls.find("AI") != std::string::npos) ? 0x25F8U : 0x2178U;
                uint64_t cc = 0;
                if (cli.Read<uint64_t>(own + cc_off, cc) && IsValidPtr(cc)) {
                    cli.Read<uint8_t>(byte_mem::Client::UntagUserPtr(cc) + 0x140ULL, own_crdy);
                }
            }
            std::fprintf(f, "  %5.1fm Class=%-22s Owner=0x%llx(%s inA=%d PS=0x%llx Tm=%d Hid=%u cRdy=%u Nm='%s') Pos=(%.0f,%.0f,%.0f)\n",
                         dm, cnm.c_str(),
                         static_cast<unsigned long long>(own), own_cls.c_str(), own_in_aptrs,
                         static_cast<unsigned long long>(own_dps), own_tm, own_hid, own_crdy, own_nm.c_str(),
                         p.x, p.y, p.z);
            dg_n++;
        }

        // 2. Inspect first enemy non-AI PlayerArray pawn's Root, Mesh, Bounds, C2W & any <110m FVector!
        uint64_t gs = 0;
        if (ws.gworld != 0 && cli.Read<uint64_t>(ws.gworld + ro.world_game_state, gs) && IsValidPtr(gs)) {
            struct { uint64_t data; int32_t cnt; int32_t max; } pa{};
            if (cli.Read(byte_mem::Client::UntagUserPtr(gs) + ro.gs_player_array, pa) && IsValidPtr(pa.data) && pa.cnt > 0 && pa.cnt <= 128) {
                std::vector<uint64_t> ps_ptrs(static_cast<size_t>(std::min<int32_t>(pa.cnt, 16)), 0ULL);
                if (cli.ReadRaw(byte_mem::Client::UntagUserPtr(pa.data), ps_ptrs.data(), static_cast<uint32_t>(ps_ptrs.size() * 8U))) {
                    // Log calibrated CharacterMovement offsets & LocalPawn+0x350..0x420 component slots
                    std::fprintf(f, "  CharMoveCalib: comp=+0x%X cnt=%d offs=[+0x%X,+0x%X,+0x%X,+0x%X]\n",
                                 gr.char_move_comp_off, gr.cmov_loc_cnt,
                                 gr.cmov_loc_offs[0], gr.cmov_loc_offs[1], gr.cmov_loc_offs[2], gr.cmov_loc_offs[3]);
                    if (IsValidPtr(ws.local_pawn)) {
                        std::fprintf(f, "  LocalPawn components (+0x350..+0x420):");
                        for (uint32_t co = 0x350U; co <= 0x420U; co += 8U) {
                            uint64_t cp = 0, ccls = 0; uint32_t cfn = 0;
                            if (cli.Read<uint64_t>(ws.local_pawn + co, cp) && IsValidPtr(cp) &&
                                cli.Read<uint64_t>(byte_mem::Client::UntagUserPtr(cp) + g_rt_layout.uobj_cls, ccls) && IsValidPtr(ccls) &&
                                cli.Read<uint32_t>(byte_mem::Client::UntagUserPtr(ccls) + g_rt_layout.uobj_name, cfn)) {
                                std::fprintf(f, " +0x%X=%s", co, fn.Get(cli, cfn).c_str());
                            }
                        }
                        std::fprintf(f, "\n");
                    }
                    int dbg_ep_limit = 0;
                    for (uint64_t raw_ps : ps_ptrs) {
                        uint64_t ps = byte_mem::Client::UntagUserPtr(raw_ps);
                        if (!IsValidPtr(ps) || ps == local_ps) continue;
                        uint64_t ep = 0;
                        cli.Read<uint64_t>(ps + ro.ps_pawn_private, ep);
                        ep = byte_mem::Client::UntagUserPtr(ep);
                        if (!IsValidPtr(ep) || ep == ws.local_pawn) continue;

                        uint64_t ert = 0, emesh = 0;
                        cli.Read<uint64_t>(ep + ro.actor_root_comp, ert); ert = byte_mem::Client::UntagUserPtr(ert);
                        cli.Read<uint64_t>(ep + gr.char_mesh_off, emesh); emesh = byte_mem::Client::UntagUserPtr(emesh);
                        byte_mem::Vec3 r154{}, r138{}, m138{}, m320{};
                        if (IsValidPtr(ert)) { cli.Read(ert + ws.root_loc_off, r154); cli.Read(ert + 0x138ULL, r138); }
                        if (IsValidPtr(emesh)) { cli.Read(emesh + 0x138ULL, m138); cli.Read(emesh + ro.mesh_comp_to_world + 0x10ULL, m320); }
                        std::fprintf(f, "  EnemyPawn=0x%llx Root=0x%llx Mesh=0x%llx\n",
                                     static_cast<unsigned long long>(ep), static_cast<unsigned long long>(ert), static_cast<unsigned long long>(emesh));
                        std::fprintf(f, "    Root+0x%X=(%.1f,%.1f,%.1f) RootBounds+0x138=(%.1f,%.1f,%.1f)\n",
                                     ws.root_loc_off, r154.x, r154.y, r154.z, r138.x, r138.y, r138.z);
                        std::fprintf(f, "    MeshBounds+0x138=(%.1f,%.1f,%.1f) MeshC2W+0x320=(%.1f,%.1f,%.1f)\n",
                                     m138.x, m138.y, m138.z, m320.x, m320.y, m320.z);

                        auto scan_near_vecs = [&](const char* tag, uint64_t base_ptr, size_t len) {
                            if (!IsValidPtr(base_ptr)) return;
                            std::vector<uint8_t> buf(len, 0U);
                            for (size_t o = 0; o < len; o += 0x200) {
                                cli.ReadRaw(base_ptr + o, buf.data() + o, static_cast<uint32_t>(std::min<size_t>(0x200, len - o)));
                            }
                            int hits = 0;
                            for (size_t o = 0x28; o + 12 <= len && hits < 8; o += 4) {
                                float v[3] = {}; std::memcpy(v, buf.data() + o, 12);
                                if (!std::isfinite(v[0]) || !std::isfinite(v[1]) || !std::isfinite(v[2])) continue;
                                const float dm = std::sqrt((v[0]-ws.local_pos.x)*(v[0]-ws.local_pos.x) +
                                                           (v[1]-ws.local_pos.y)*(v[1]-ws.local_pos.y) +
                                                           (v[2]-ws.local_pos.z)*(v[2]-ws.local_pos.z)) * 0.01f;
                                if (dm >= 2.0f && dm <= 115.0f) {
                                    std::fprintf(f, "    %s+0x%03zX: (%.1f,%.1f,%.1f) Dist=%.1fm\n", tag, o, v[0], v[1], v[2], dm);
                                    hits++;
                                }
                            }
                        };
                        if (gr.actor_rep_move_off != 0) {
                            float rf[12] = {};
                            if (cli.ReadRaw(ep + gr.actor_rep_move_off, rf, sizeof(rf))) {
                                std::fprintf(f, "    RepMove(+0x%X): v0=(%.1f,%.1f,%.1f) vC=(%.1f,%.1f,%.1f) v18=(%.1f,%.1f,%.1f) v24=(%.1f,%.1f,%.1f)\n",
                                             gr.actor_rep_move_off,
                                             std::isfinite(rf[0])?rf[0]:0.f, std::isfinite(rf[1])?rf[1]:0.f, std::isfinite(rf[2])?rf[2]:0.f,
                                             std::isfinite(rf[3])?rf[3]:0.f, std::isfinite(rf[4])?rf[4]:0.f, std::isfinite(rf[5])?rf[5]:0.f,
                                             std::isfinite(rf[6])?rf[6]:0.f, std::isfinite(rf[7])?rf[7]:0.f, std::isfinite(rf[8])?rf[8]:0.f,
                                             std::isfinite(rf[9])?rf[9]:0.f, std::isfinite(rf[10])?rf[10]:0.f, std::isfinite(rf[11])?rf[11]:0.f);
                            }
                        }
                        uint64_t ecm = 0;
                        if (gr.char_move_comp_off != 0 && cli.Read<uint64_t>(ep + gr.char_move_comp_off, ecm) && IsValidPtr(ecm)) {
                            ecm = byte_mem::Client::UntagUserPtr(ecm);
                            scan_near_vecs("CharMove", ecm, 0x500);
                        }
                        scan_near_vecs("Pawn", ep, 0x600);
                        scan_near_vecs("Root", ert, 0x380);
                        scan_near_vecs("Mesh", emesh, 0x380);
                        if (++dbg_ep_limit >= 3) break;
                    }
                }
            }
        }
    }

    std::fprintf(f, "\n--- Live Nearby Loot / Containers (<60m) ---\n");
    for (const auto& s : loot_lines) std::fprintf(f, "%s\n", s.c_str());

    // Unfiltered scan of EVERY non-effect actor within 12m (catches desk keys, briefcases, cash registers!)
    std::fprintf(f, "\n--- ALL Unfiltered Non-Effect Actors (<12m — Desk Loot Finder!) ---\n");
    int raw_n = 0;
    for (uint64_t ap : aptrs) {
        if (!IsValidPtr(ap) || raw_n >= 60) continue;
        ap = byte_mem::Client::UntagUserPtr(ap);
        if (ap == ws.local_pawn) continue;
        uint64_t cls = 0, rt = 0;
        if (!cli.Read<uint64_t>(ap + g_rt_layout.uobj_cls, cls) || !IsValidPtr(cls)) continue;
        uint32_t cf = 0; std::string cnm;
        if (cli.Read<uint32_t>(byte_mem::Client::UntagUserPtr(cls) + g_rt_layout.uobj_name, cf)) cnm = fn.Get(cli, cf);
        if (cnm.empty() ||
            (cnm.find("Pooled") != std::string::npos && cnm.find("Item") == std::string::npos &&
             cnm.find("Loot") == std::string::npos && cnm.find("Inventory") == std::string::npos &&
             cnm.find("Drop") == std::string::npos) ||
            cnm.find("Bullet_") != std::string::npos ||
            cnm.find("Effect") != std::string::npos || cnm.find("Volume") != std::string::npos ||
            cnm.find("Light") != std::string::npos || cnm.find("Audio") != std::string::npos) continue;
        if (!cli.Read<uint64_t>(ap + ro.actor_root_comp, rt) || !IsValidPtr(rt)) continue;
        byte_mem::Vec3 p{};
        uint64_t att_own = 0;
        if (!ReadSceneWorldPos(cli, rt, ws.root_loc_off, gr, ro, p, &att_own)) continue;
        const float dm = std::sqrt((p.x - ws.local_pos.x)*(p.x - ws.local_pos.x) +
                                   (p.y - ws.local_pos.y)*(p.y - ws.local_pos.y) +
                                   (p.z - ws.local_pos.z)*(p.z - ws.local_pos.z)) * 0.01f;
        if (dm < 0.75f || dm > 12.0f) continue;
        uint64_t own = 0; uint8_t hid = 0;
        if (gr.has_owner) { cli.Read<uint64_t>(ap + gr.actor_owner_off, own); own = byte_mem::Client::UntagUserPtr(own); }
        if (gr.actor_hidden_off != 0) {
            uint8_t hb = 0;
            if (cli.Read<uint8_t>(ap + gr.actor_hidden_off, hb) && (hb & gr.actor_hidden_mask) != 0U) hid = 1;
        }
        uint32_t af = 0; std::string anm;
        if (cli.Read<uint32_t>(ap + g_rt_layout.uobj_name, af)) anm = fn.Get(cli, af);
        std::fprintf(f, "  %4.1fm Class=%-30s Inst='%-32s' Own=%d(L=%d) Att=%d Hid=%u\n",
                     dm, cnm.c_str(), anm.c_str(), own != 0 ? 1 : 0, (own != 0 && own == ws.local_pawn) ? 1 : 0, att_own != 0 ? 1 : 0, hid);
        raw_n++;
    }

    std::fprintf(f, "\n--- Nearby Streamed Sub-Level Loot (<15m, cached=%zu) ---\n", sub_loot.size());
    int sub_n = 0;
    for (const auto& sl : sub_loot) {
        if (sub_n >= 35) break;
        const float dx = sl.pos.x - ws.local_pos.x, dy = sl.pos.y - ws.local_pos.y, dz = sl.pos.z - ws.local_pos.z;
        const float dm = std::sqrt(dx*dx + dy*dy + dz*dz) * 0.01f;
        if (dm > 15.0f) continue;
        std::fprintf(f, "  %4.1fm Kind=%d Rar=%d Cat=%d Spawn=%d Label='%s'\n",
                     dm, static_cast<int>(sl.kind), static_cast<int>(sl.rarity),
                     static_cast<int>(sl.category), sl.is_spawn_point ? 1 : 0, sl.label.c_str());
        sub_n++;
    }

    std::fclose(f);
    SetToast("Saved diag log");
}

static bool PassesLootFilters(const OverlayConfig& cfg, ActorKind kind, LootRarity r, LootCategory cat) {
    if (kind == ACTOR_THROWABLE) return cfg.loot_throwables;
    // Rarity filter
    if (r == RARITY_GOLD   && !cfg.loot_rarity_gold)   return false;
    if (r == RARITY_PURPLE && !cfg.loot_rarity_purple) return false;
    if (r == RARITY_BLUE   && !cfg.loot_rarity_blue)   return false;
    if (r == RARITY_WHITE  && !cfg.loot_rarity_white)  return false;
    // Category ("What to Open") filter
    const bool radar_loot = cfg.radar_enabled && cfg.radar_show_loot;
    if (kind == ACTOR_CONTAINER) {
        if (cat == LCAT_CORPSES)    return cfg.loot_corpses && (cfg.loot_containers || radar_loot);
        if (!cfg.loot_containers && !radar_loot) return false;
        if (cat == LCAT_SAFE_HIGH)  return cfg.loot_cat_safes;
        if (cat == LCAT_WEAPON_TAC) return cfg.loot_cat_crates;
        if (cat == LCAT_PC_CASH)    return cfg.loot_cat_pc_cash;
        if (cat == LCAT_BAGS_TOOLS) return cfg.loot_cat_bags;
        return true;
    }
    return cfg.loot_items || radar_loot;
}

// Exact verified DummyNetItem layout from ab_live_debug_9.txt (sizeof == 0x38 = 56 bytes):
//   +0x00..+0x0F: FFastArraySerializerItem header (ReplicationID, ReplicationKey, MostRecentKey, pad)
//   +0x10: uint32_t ItemID (e.g. 0x1814db6e = 404020078 -> Portable Jack)
//   +0x14: uint32_t Flags / Count
//   +0x18: FVector  Location (X, Y, Z cm)
//   +0x24: FRotator Rotation (Pitch, Yaw, Roll deg)
//   +0x30: uint64_t TailMeta
struct DummyNetItem56 {
    int32_t  rep_id;
    int32_t  rep_key;
    int32_t  most_recent_key;
    int32_t  pad0;
    uint32_t item_id;
    uint32_t flags;
    float    loc_x, loc_y, loc_z;
    float    rot_p, rot_y, rot_r;
    uint32_t tail0, tail1;
};
static_assert(sizeof(DummyNetItem56) == 0x38, "DummyNetItem56 size");

static std::string LookupDummyItemLabel(uint32_t item_id, LootRarity& out_rarity) {
    out_rarity = RARITY_PURPLE;
    switch (item_id) {
        case 404020078U: return "Portable Jack"; // Verified live in 192811.png + ab_live_debug_9.txt!
        default: break;
    }
    char buf[32];
    if (item_id != 0U) std::snprintf(buf, sizeof(buf), "Item #%u", item_id % 100000U);
    else               std::snprintf(buf, sizeof(buf), "Desk Loot");
    return std::string(buf);
}

static void ReadDummyNetGroundLoot(const byte_mem::Client& cli, uint64_t local_ps,
                                   const RuntimeOffsets& ro, const byte_mem::Vec3& local_pos,
                                   float max_dist_m, std::vector<ActorSnap>& out_items) {
    if (!IsValidPtr(local_ps) || ro.sgps_dummy_items == 0) return;
    struct { uint64_t data; int32_t cnt; int32_t mx; } arr{};
    if (!cli.Read(local_ps + ro.sgps_dummy_items + 0x110ULL, arr)) return;
    if (!IsValidPtr(arr.data) || arr.cnt <= 0 || arr.cnt > 512) return;
    arr.data = byte_mem::Client::UntagUserPtr(arr.data);

    const int32_t n = std::min<int32_t>(arr.cnt, 256);
    std::vector<DummyNetItem56> items(static_cast<size_t>(n));
    // Read element-by-element in safe slices (<= 2048B) so a single unmapped tail page never drops the whole list
    const size_t total_b = items.size() * sizeof(DummyNetItem56);
    uint8_t* dst = reinterpret_cast<uint8_t*>(items.data());
    size_t got = 0;
    while (got < total_b) {
        const uint32_t chunk = static_cast<uint32_t>(std::min<size_t>(2048U, total_b - got));
        if (!cli.ReadRaw(arr.data + got, dst + got, chunk)) break;
        got += chunk;
    }
    const size_t valid_n = got / sizeof(DummyNetItem56);
    for (size_t i = 0; i < valid_n; ++i) {
        const auto& it = items[i];
        if (!std::isfinite(it.loc_x) || !std::isfinite(it.loc_y) || !std::isfinite(it.loc_z)) continue;
        const float mag = std::fabs(it.loc_x) + std::fabs(it.loc_y) + std::fabs(it.loc_z);
        if (mag < 50.0f || mag > 2000000.0f) continue;

        const float dx = it.loc_x - local_pos.x;
        const float dy = it.loc_y - local_pos.y;
        const float dz = it.loc_z - local_pos.z;
        const float dm = std::sqrt(dx*dx + dy*dy + dz*dz) * 0.01f;
        if (dm < 0.25f || dm > max_dist_m) continue;

        LootRarity rar = RARITY_PURPLE;
        std::string lbl = LookupDummyItemLabel(it.item_id, rar);

        ActorSnap s{};
        s.actor = arr.data + static_cast<uint64_t>(i) * sizeof(DummyNetItem56);
        s.kind = ACTOR_LOOT_ITEM;
        s.rarity = rar;
        s.category = LCAT_GROUND;
        s.label = std::move(lbl);
        s.pos = byte_mem::Vec3{ it.loc_x, it.loc_y, it.loc_z };
        s.dist_m = dm;
        out_items.push_back(std::move(s));
    }
}

static void BatchReadClassPtrs(const byte_mem::Client& cli,
                               const std::vector<uint64_t>& aptrs,
                               std::vector<uint64_t>& out_cls) {
    out_cls.assign(aptrs.size(), 0ULL);
    std::vector<byte_batch_item> batch;
    batch.reserve(BYTE_MAX_BATCH_OPS);
    for (size_t base = 0; base < aptrs.size(); base += BYTE_MAX_BATCH_OPS) {
        const size_t n = std::min<size_t>(BYTE_MAX_BATCH_OPS, aptrs.size() - base);
        batch.clear();
        for (size_t i = 0; i < n; ++i) {
            byte_batch_item it{};
            it.target_addr = aptrs[base + i] + g_rt_layout.uobj_cls;
            it.user_buf    = reinterpret_cast<uint64_t>(&out_cls[base + i]);
            it.size        = 8U;
            batch.push_back(it);
        }
        if (cli.BatchRead(batch)) {
            for (size_t i = 0; i < n; ++i) {
                if (batch[i].status != 0) out_cls[base + i] = 0ULL;
                else out_cls[base + i] = byte_mem::Client::UntagUserPtr(out_cls[base + i]);
            }
        }
    }
}



struct GUObjDummyScanner {
    uint64_t objs_ptr = 0;
    int32_t  num_el = 0;
    int32_t  num_ch = 0;
    int32_t  cursor = 0;
    uint64_t cached_objs_ptr = 0;
    int32_t  cached_num_el = 0;
    int32_t  cached_num_ch = 0;
    uint64_t dummy_cls_ptr = 0;
    uint64_t fallback_mgr = 0;
    uint64_t best_mgr = 0;
    int32_t  best_score = -1;
    uint32_t last_objs_seen = 0;
    uint32_t cur_objs_seen = 0;
    uint32_t passes_done = 0;
    bool     last_hdr_ok = false;
    std::unordered_set<uint64_t> non_dummy_cls;
    std::chrono::steady_clock::time_point last_finish_tp{};

    void Reset() {
        objs_ptr = 0; num_el = 0; num_ch = 0; cursor = 0;
        cached_objs_ptr = 0; cached_num_el = 0; cached_num_ch = 0;
        dummy_cls_ptr = 0; fallback_mgr = 0; best_mgr = 0; best_score = -1;
        last_objs_seen = 0; cur_objs_seen = 0; passes_done = 0; last_hdr_ok = false;
        non_dummy_cls.clear();
        last_finish_tp = std::chrono::steady_clock::time_point{};
    }
};

static bool ReadGUObjectArrayHeader(const byte_mem::Client& cli, uint64_t objs_va,
                                    uint64_t& out_op, int32_t& out_nel, int32_t& out_nch) {
    uint8_t hdr[32] = {};
    if (!cli.ReadRaw(objs_va, hdr, sizeof(hdr))) return false;
    uint64_t op = 0;
    std::memcpy(&op, hdr + 0, 8);
    op = byte_mem::Client::UntagUserPtr(op);
    if (!IsValidPtr(op)) return false;

    // 1. Standard UE4 (Max, Num, MaxChunks, NumChunks) or swapped (Num, Max, NumChunks, MaxChunks)
    //    NOTE: MaxElements can be 4,194,304 (64 * 65536 = 0x400000) or up to 16M!
    for (size_t i32_off : {16U, 8U}) {
        int32_t f0 = 0, f1 = 0, f2 = 0, f3 = 0;
        std::memcpy(&f0, hdr + i32_off + 0,  4);
        std::memcpy(&f1, hdr + i32_off + 4,  4);
        std::memcpy(&f2, hdr + i32_off + 8,  4);
        std::memcpy(&f3, hdr + i32_off + 12, 4);
        int32_t me = f0, ne = f1, mc = f2, nc = f3;
        if (!(me >= 4096 && me <= 16777216 && ne > 0 && ne <= me && mc >= 1 && mc <= 2048 && nc >= 1 && nc <= mc)) {
            me = f1; ne = f0; mc = f3; nc = f2;
            if (!(me >= 4096 && me <= 16777216 && ne > 0 && ne <= me && mc >= 1 && mc <= 2048 && nc >= 1 && nc <= mc)) {
                continue;
            }
        }
        out_op = op; out_nel = ne; out_nch = nc;
        return true;
    }

    // 2. Classic Stage 3.25 fallback (+20=NumElements, +28=NumChunks) verified via live chunks[0] pointer
    int32_t nel = 0, nch = 0;
    std::memcpy(&nel, hdr + 20, 4);
    std::memcpy(&nch, hdr + 28, 4);
    if (nel > 0 && nel <= 4000000 && nch > 0 && nch <= 256) {
        uint64_t ch0 = 0;
        if (cli.Read<uint64_t>(op, ch0) && IsValidPtr(ch0)) {
            out_op = op; out_nel = nel; out_nch = nch;
            return true;
        }
    }
    return false;
}

static void ReadGUObjectSlice(const byte_mem::Client& cli, uint64_t objs_ptr,
                              int32_t num_el, int32_t num_ch, int32_t& io_cursor,
                              int32_t slice_cnt, std::vector<uint64_t>& out_objs) {
    out_objs.clear();
    const uint32_t chunk_sz = g_rt_layout.uobj_chunk_size;
    const uint32_t stride   = g_rt_layout.uobj_item_stride;
    const int32_t end_idx   = std::min<int32_t>(io_cursor + slice_cnt, num_el);
    out_objs.reserve(static_cast<size_t>(std::max(0, end_idx - io_cursor)));

    uint8_t sbuf[4096];
    while (io_cursor < end_idx) {
        const int32_t ci = io_cursor / static_cast<int32_t>(chunk_sz);
        const int32_t in_off = io_cursor % static_cast<int32_t>(chunk_sz);
        if (ci >= num_ch) { io_cursor = num_el; break; }
        uint64_t ch_ptr = 0;
        if (!cli.Read<uint64_t>(objs_ptr + static_cast<uint64_t>(ci) * 8ULL, ch_ptr) || !IsValidPtr(ch_ptr)) {
            io_cursor = (ci + 1) * static_cast<int32_t>(chunk_sz);
            continue;
        }
        ch_ptr = byte_mem::Client::UntagUserPtr(ch_ptr);
        const int32_t chunk_rem = static_cast<int32_t>(chunk_sz) - in_off;
        const int32_t want_n = std::min<int32_t>(end_idx - io_cursor, chunk_rem);
        int32_t done = 0;
        while (done < want_n) {
            const uint64_t addr = ch_ptr + static_cast<uint64_t>(in_off + done) * stride;
            const uint32_t pg_rem = static_cast<uint32_t>(0x1000ULL - (addr & 0xFFFULL));
            // Keep reads within a single 4KB page whenever possible so one unmapped page never drops 64 slots!
            int32_t max_in_pg = static_cast<int32_t>(pg_rem / stride);
            int32_t bn = std::min<int32_t>({ 128, want_n - done, std::max<int32_t>(1, max_in_pg) });
            const uint32_t rbytes = static_cast<uint32_t>(bn) * stride;
            if (rbytes <= sizeof(sbuf) && cli.ReadRaw(addr, sbuf, rbytes)) {
                for (int32_t k = 0; k < bn; ++k) {
                    uint64_t o = 0;
                    std::memcpy(&o, sbuf + static_cast<size_t>(k) * stride, 8);
                    o = byte_mem::Client::UntagUserPtr(o);
                    if (IsValidPtr(o)) out_objs.push_back(o);
                }
            }
            done += bn;
        }
        io_cursor += want_n;
    }
}

struct GUObjWorldScanner {
    uint64_t objs_ptr = 0;
    int32_t  num_el = 0;
    int32_t  num_ch = 0;
    int32_t  cursor = 0;
    uint64_t world_cls_ptr = 0;
    uint64_t best_world = 0;
    int      best_score = 0;
    std::unordered_set<uint64_t> non_world_cls;
    std::chrono::steady_clock::time_point last_finish_tp{};

    void Reset() {
        objs_ptr = 0; num_el = 0; num_ch = 0; cursor = 0;
        world_cls_ptr = 0; best_world = 0; best_score = 0;
        non_world_cls.clear();
        last_finish_tp = std::chrono::steady_clock::time_point{};
    }
};

// Non-blocking GUObjectArray UWorld* fallback: if ACE zeroes .bss GWorld when launching mid-raid,
// scans 2048 objects/tick (~0.8ms) to locate the active live UWorld* with PersistentLevel + LocalPlayers[0]!
static uint64_t StepFindWorldInGUObjects(const byte_mem::Client& cli, CachedFNamePool& fn,
                                         uint64_t ue4_base, const RuntimeOffsets& ro,
                                         GUObjWorldScanner& st,
                                         const std::chrono::steady_clock::time_point& now) {
    if (!ue4_base || ro.rva_guobject_objs == 0) return 0ULL;
    if (st.objs_ptr == 0) {
        if (st.last_finish_tp.time_since_epoch().count() != 0 &&
            std::chrono::duration_cast<std::chrono::milliseconds>(now - st.last_finish_tp).count() < 1500) {
            return 0ULL;
        }
        uint64_t op = 0; int32_t nel = 0, nch = 0;
        if (!ReadGUObjectArrayHeader(cli, ue4_base + ro.rva_guobject_objs, op, nel, nch)) {
            st.last_finish_tp = now;
            return 0ULL;
        }
        st.objs_ptr = op; st.num_el = nel; st.num_ch = nch; st.cursor = 0;
        st.best_world = 0; st.best_score = 0;
    }

    std::vector<uint64_t> objs;
    ReadGUObjectSlice(cli, st.objs_ptr, st.num_el, st.num_ch, st.cursor, 2048, objs);

    if (!objs.empty()) {
        std::vector<uint64_t> ccls;
        BatchReadClassPtrs(cli, objs, ccls);
        for (size_t i = 0; i < objs.size(); ++i) {
            const uint64_t cp = ccls[i];
            if (!IsValidPtr(cp)) continue;
            bool is_w = (st.world_cls_ptr != 0ULL && cp == st.world_cls_ptr);
            if (!is_w) {
                if (st.non_world_cls.count(cp)) continue;
                uint32_t fi = 0; std::string cnm;
                if (cli.Read<uint32_t>(cp + g_rt_layout.uobj_name, fi)) cnm = fn.Get(cli, fi);
                if (cnm == "World") {
                    st.world_cls_ptr = cp;
                    is_w = true;
                } else {
                    if (!cnm.empty() && st.non_world_cls.size() < 16384U) st.non_world_cls.insert(cp);
                    continue;
                }
            }
            const uint64_t w = objs[i];
            uint64_t plvl = 0, gi = 0;
            if (!cli.Read<uint64_t>(w + ro.world_persistent_lvl, plvl) || !IsValidPtr(plvl)) continue;
            int sc = 100;
            if (cli.Read<uint64_t>(w + ro.world_owning_gi, gi) && IsValidPtr(gi)) {
                gi = byte_mem::Client::UntagUserPtr(gi);
                sc += 100;
                uint64_t lp_arr = 0, lp0 = 0, pc = 0;
                if (cli.Read<uint64_t>(gi + ro.gi_local_players, lp_arr) && IsValidPtr(lp_arr) &&
                    cli.Read<uint64_t>(byte_mem::Client::UntagUserPtr(lp_arr), lp0) && IsValidPtr(lp0) &&
                    cli.Read<uint64_t>(byte_mem::Client::UntagUserPtr(lp0) + ro.lp_player_controller, pc) && IsValidPtr(pc)) {
                    sc += 200;
                }
            }
            if (sc > st.best_score) {
                st.best_score = sc;
                st.best_world = w;
            }
            if (st.best_score >= 400) {
                const uint64_t found = st.best_world;
                st.objs_ptr = 0; st.last_finish_tp = now;
                return found;
            }
        }
    }

    if (st.cursor >= st.num_el) {
        const uint64_t found = (st.best_score >= 200) ? st.best_world : 0ULL;
        st.objs_ptr = 0;
        st.last_finish_tp = now;
        return found;
    }
    return 0ULL;
}

static uint64_t StepFindDummyMgrInGUObjects(const byte_mem::Client& cli, CachedFNamePool& fn,
                                            uint64_t ue4_base, const RuntimeOffsets& ro,
                                            DummyInvMgrCache& dc, GUObjDummyScanner& st,
                                            const std::chrono::steady_clock::time_point& now) {
    if (!ue4_base || ro.rva_guobject_objs == 0) return 0ULL;
    if (st.objs_ptr == 0) {
        if (st.passes_done >= 2U) return 0ULL;
        const int64_t wait_ms = st.last_hdr_ok ? 4000 : 250;
        if (st.last_finish_tp.time_since_epoch().count() != 0 &&
            std::chrono::duration_cast<std::chrono::milliseconds>(now - st.last_finish_tp).count() < wait_ms) {
            return 0ULL;
        }
        uint64_t op = 0; int32_t nel = 0, nch = 0;
        if (ReadGUObjectArrayHeader(cli, ue4_base + ro.rva_guobject_objs, op, nel, nch)) {
            st.cached_objs_ptr = op;
            st.cached_num_el   = nel;
            st.cached_num_ch   = nch;
            st.last_hdr_ok     = true;
        } else if (IsValidPtr(st.cached_objs_ptr) && st.cached_num_el > 0 && st.cached_num_ch > 0) {
            // ACE transient .bss sweep fallback: reuse already-verified TUObjectArray::Objects heap ptr!
            op = st.cached_objs_ptr; nel = st.cached_num_el; nch = st.cached_num_ch;
            st.last_hdr_ok = true;
        } else {
            st.last_hdr_ok = false;
            st.last_finish_tp = now;
            return 0ULL;
        }
        st.objs_ptr = op; st.num_el = nel; st.num_ch = nch; st.cursor = 0;
        st.fallback_mgr = 0; st.best_mgr = 0; st.best_score = -1;
        st.cur_objs_seen = 0;
    }

    // Time-slice: scan 8192 GUObject slots per tick (~1.8ms, completes full 330k scan in ~0.4s!)
    std::vector<uint64_t> objs;
    ReadGUObjectSlice(cli, st.objs_ptr, st.num_el, st.num_ch, st.cursor, 8192, objs);
    st.cur_objs_seen += static_cast<uint32_t>(objs.size());

    if (!objs.empty()) {
        std::vector<uint64_t> ccls;
        BatchReadClassPtrs(cli, objs, ccls);
        for (size_t i = 0; i < objs.size(); ++i) {
            const uint64_t cp = ccls[i];
            if (!IsValidPtr(cp)) continue;
            bool is_dm = (st.dummy_cls_ptr != 0 && cp == st.dummy_cls_ptr);
            if (!is_dm) {
                if (st.non_dummy_cls.count(cp)) continue;
                uint32_t fi = 0; std::string cnm;
                if (cli.Read<uint32_t>(cp + g_rt_layout.uobj_name, fi)) cnm = fn.Get(cli, fi);
                const std::string cnl = ToLowerStr(cnm);
                const bool name_cand =
                    (cnl.find("corpse") == std::string::npos) &&
                    (cnl.find("dummyinv") != std::string::npos ||
                     (cnl.find("dummy") != std::string::npos &&
                      (cnl.find("mgr") != std::string::npos || cnl.find("manager") != std::string::npos ||
                       cnl.find("item") != std::string::npos || cnl.find("loot") != std::string::npos)) ||
                     (cnl.find("inventory") != std::string::npos &&
                      (cnl.find("mgr") != std::string::npos || cnl.find("manager") != std::string::npos ||
                       cnl.find("subsys") != std::string::npos)));
                if (name_cand) {
                    // Verify via live UE4 FField signature (walks SuperStruct too -> catches Blueprint subclasses!)
                    bool has_dummy_maps = false;
                    ScanClassFFields(cli, fn, cp, 6,
                        [&](const std::string&, const std::string& pn, const std::string& pt, uint32_t, uint8_t) {
                            if (pt == "MapProperty" && (pn == "DummyItems" || pn == "RuntimeIDToInventory")) {
                                has_dummy_maps = true;
                            }
                        });
                    if (has_dummy_maps) {
                        st.dummy_cls_ptr = cp;
                        is_dm = true;
                    } else {
                        if (!cnm.empty() && st.non_dummy_cls.size() < 16384U) st.non_dummy_cls.insert(cp);
                        continue;
                    }
                } else {
                    if (!cnm.empty() && st.non_dummy_cls.size() < 16384U) st.non_dummy_cls.insert(cp);
                    continue;
                }
            }
            // Skip CDO (Default__*) and reflect live offsets BEFORE scoring!
            uint32_t ofi = 0;
            if (cli.Read<uint32_t>(objs[i] + g_rt_layout.uobj_name, ofi)) {
                const std::string onm = fn.Get(cli, ofi);
                if (onm.rfind("Default__", 0) == 0) continue;
            }
            if (!dc.mgr_reflected) ReflectDummyInvMgrOnce(cli, fn, objs[i], dc);
            st.fallback_mgr = objs[i]; // Prefer latest-allocated instance!

            int32_t ic = 0;
            Ue4TMapHeader dmh{}, rth{};
            cli.Read<int32_t>(objs[i] + dc.inv_count_off, ic);
            cli.Read(objs[i] + dc.dummy_items_off, dmh);
            cli.Read(objs[i] + dc.rt_to_inv_off, rth);
            const int32_t score = (ic > 0 && ic < 20000 ? ic : 0) +
                                  (rth.num > 0 && rth.num < 8192 ? rth.num * 2 : 0) +
                                  (dmh.num > 0 && dmh.num < 8192 ? dmh.num * 4 : 0);
            if (score >= st.best_score && score > 0) {
                st.best_score = score;
                st.best_mgr = objs[i];
            }
        }
    }

    if (st.cursor >= st.num_el) {
        const uint64_t pick = (st.best_mgr != 0ULL) ? st.best_mgr : st.fallback_mgr;
        st.last_objs_seen = st.cur_objs_seen;
        st.passes_done++;
        st.objs_ptr = 0;
        st.fallback_mgr = 0;
        st.best_mgr = 0;
        st.best_score = -1;
        st.last_finish_tp = now;
        return pick;
    }
    return 0ULL;
}

static void ReflectPlayerStateDummyOnce(const byte_mem::Client& cli, CachedFNamePool& fn,
                                        uint64_t ps, GlobalReflectionCache& gr) {
    if (gr.ps_dummy_reflected || !IsValidPtr(ps)) return;
    uint64_t pcls = 0;
    if (!cli.Read<uint64_t>(ps + g_rt_layout.uobj_cls, pcls) || !IsValidPtr(pcls)) return;
    int seen = 0;
    ScanClassFFields(cli, fn, byte_mem::Client::UntagUserPtr(pcls), 8,
        [&](const std::string&, const std::string& pnm, const std::string& ptp, uint32_t off, uint8_t) {
            seen++;
            if (gr.ps_dummy_mgr_off == 0 && ptp == "ObjectProperty" &&
                (pnm == "ClientDummyInventoryMgr" || pnm.find("DummyInventoryMgr") != std::string::npos)) {
                gr.ps_dummy_mgr_off = off;
            } else if (gr.ps_dummy_items_off == 0 && ptp == "StructProperty" &&
                       (pnm == "SyncDummyNetItems" || pnm.find("DummyNetItems") != std::string::npos)) {
                gr.ps_dummy_items_off = off;
            }
        });
    (void)seen;
    if (gr.ps_dummy_mgr_off != 0) gr.ps_dummy_reflected = true;
}

static void ReaderThreadMain() {
    prctl(PR_SET_NAME, "Binder:2", 0, 0, 0);
    byte_mem::Client cli;
    if (!cli.Open(g_eng.dev_path)) {
        const std::string fb = DC_STR("/dev/diag_ipc0");
        if (!cli.Open(fb)) {
            WorldSnapshot err_ws{};
            err_ws.map_name = "Sealed / Reboot";
            err_ws.gw_diag  = "NO DRIVER (REBOOT)";
            { std::lock_guard<std::mutex> lk(g_eng.snap_mtx); g_eng.snap = std::move(err_ws); }
            SetToast("Driver sealed/missing — reboot phone", 5000);
            return;
        }
    }
    g_eng.hook_sealable.store(cli.IsSealable(), std::memory_order_relaxed);
    g_eng.hook_sealed.store(cli.IsSealed(), std::memory_order_relaxed);
    {
        int dfd = cli.DupFd();
        if (dfd >= 0) {
            int prev = g_eng.shared_drv_fd.exchange(dfd, std::memory_order_acq_rel);
            if (prev >= 0) ::close(prev);
        }
    }

    RuntimeOffsets ro = LoadRuntimeOffsets();
    if (ro.loaded_ini) SetToast("Profile loaded");

    int32_t cached_pid = -1;
    uint64_t cached_ue4 = 0;
    uint64_t cached_gworld = 0;
    uint64_t cached_cam_mgr = 0;
    uint64_t cached_local_ps = 0;
    uint64_t cached_dummy_mgr = 0;
    Ue4Camera last_good_cam{};
    int cam_miss_ticks = 0;
    int gw_miss_ticks = 0;
    uint32_t tick_cnt = 0;
    uint32_t verified_loc_off = static_cast<uint32_t>(ro.scene_rel_loc);
    uint32_t verified_levels_off = 0;
    bool loc_off_calibrated = false;
    bool ai_bactive_seen_one = false;

    CachedFNamePool fnames;
    GlobalReflectionCache gr{};
    SkeletonCalib skel{};
    DummyInvMgrCache dummy_mgr_cache{};
    GUObjDummyScanner guobj_dummy_scan{};
    GUObjWorldScanner guobj_world_scan{};
    std::unordered_map<uint64_t, RemotePlayerHold> remote_hold_cache;
    struct CharVelTrack {
        byte_mem::Vec3 pos{};
        byte_mem::Vec3 vel{};
        std::chrono::steady_clock::time_point tp{};
        uint32_t last_seen = 0;
    };
    std::unordered_map<uint64_t, CharVelTrack> char_vel_map;
    DecoyZoneTracker decoy_zone{};
    std::unordered_map<uint64_t, CachedClassMeta> class_meta_cache;

    // Time-sliced non-blocking Sub-Level Scanner (3 levels per tick -> ZERO 1.5s hitching!)
    std::vector<CachedStaticLoot> static_loot_cache;
    std::vector<CachedStaticLoot> static_loot_building;
    std::vector<uint64_t> sub_levels_list;
    size_t sub_level_cursor = 0;
    int building_sub_actors = 0;
    int cached_level_count = 1;
    int cached_total_actors = 0;
    uint32_t last_static_scan_tick = 0;
    bool last_spawn_spot_flag = false;
    bool was_true_idle = false;
    auto last_pid_poll_tp   = std::chrono::steady_clock::now() - std::chrono::seconds(5);
    auto last_telem_tp      = std::chrono::steady_clock::now() - std::chrono::seconds(5);
    auto last_dummy_scan_tp = std::chrono::steady_clock::now() - std::chrono::seconds(5);

    // Persistent scratch buffers & caches (zero per-tick heap churn!)
    struct CachedPsName { std::string name; std::chrono::steady_clock::time_point tp{}; };
    std::unordered_map<uint64_t, CachedPsName> ps_name_cache;
    std::vector<ActorSnap> cached_dummy_loot;
    std::vector<uint64_t> raw_ptrs;
    std::vector<uint64_t> aptrs;
    std::vector<uint64_t> cls_ptrs;
    std::unordered_set<uint64_t> all_char_ptrs;
    std::unordered_set<uint64_t> all_weapon_ptrs;
    std::vector<byte_mem::Vec3> char_positions;
    struct OwnerGearPos { byte_mem::Vec3 pos{}; uint8_t prio = 0; };
    std::unordered_map<uint64_t, OwnerGearPos> owner_live_pos_map;
    struct PendingLootItem { ActorSnap snap; uint64_t owner; uint64_t attach_owner; };
    std::vector<PendingLootItem> pending_loot;
    std::vector<ActorSnap> clean_loot;
    std::vector<byte_mem::Vec3> kept_pos;
    struct CharPassEntry { uint64_t ap; uint64_t cls_ptr; };
    std::vector<CharPassEntry> char_pass_list;
    char_pass_list.reserve(64);
    std::vector<FastCatchTarget> fast_catch_targets;
    fast_catch_targets.reserve(16);
    uint64_t fast_catch_total_hits = 0;
    raw_ptrs.reserve(2048); aptrs.reserve(2048); cls_ptrs.reserve(2048);
    pending_loot.reserve(256); clean_loot.reserve(256); kept_pos.reserve(48);

    while (g_eng.running.load(std::memory_order_relaxed)) {
        const auto loop_start = std::chrono::steady_clock::now();
        ++tick_cnt;
        OverlayConfig cfg;
        { std::lock_guard<std::mutex> lk(g_eng.cfg_mtx); cfg = g_eng.cfg; }
        g_eng.streamproof_flag.store(cfg.streamproof, std::memory_order_relaxed);
        g_eng.touch_rot_override.store(cfg.touch_rot_override, std::memory_order_relaxed);

        if (g_eng.seal_hook_req.exchange(false, std::memory_order_acq_rel)) {
            if (cli.SealHandshake()) {
                g_eng.hook_sealed.store(true, std::memory_order_relaxed);
                SetToast("Kernel hook sealed");
            } else {
                SetToast("Seal unsupported");
            }
        }
        if (g_eng.reload_ini_req.exchange(false, std::memory_order_acq_rel)) {
            ro = LoadRuntimeOffsets();
            verified_loc_off = static_cast<uint32_t>(ro.scene_rel_loc);
            cached_gworld = 0; cached_cam_mgr = 0; cached_local_ps = 0; cached_dummy_mgr = 0;
            guobj_dummy_scan.Reset();
            guobj_world_scan.Reset();
            fnames.Reset(cached_ue4, ro);
            class_meta_cache.clear();
            SetToast(ro.loaded_ini ? "Reloaded profile" : "No profile cache (defaults)");
        }
        const bool dump_req        = g_eng.dump_debug_req.load(std::memory_order_relaxed);
        const bool want_radar_loot = cfg.radar_enabled && cfg.radar_show_loot;
        const bool want_chars      = cfg.esp_enabled || cfg.radar_enabled || cfg.esp_threat_warn || dump_req;
        const bool want_containers = cfg.loot_containers || want_radar_loot || dump_req;
        const bool want_ground     = cfg.loot_items || want_radar_loot || dump_req;
        const bool want_throwables = cfg.loot_throwables || dump_req;
        const bool want_any_loot   = want_containers || want_ground;
        const bool want_any_read   = want_chars || want_any_loot || want_throwables;
        const bool want_telemetry  = cfg.menu_open && (cfg.active_page == 0);

        // TRUE ZERO-BACKGROUND IDLE: When ALL features are OFF & not viewing Home telemetry -> 0 ioctls, 0 /proc scans!
        if (!want_any_read && !want_telemetry) {
            if (!was_true_idle) {
                was_true_idle = true;
                remote_hold_cache.clear();
                char_vel_map.clear();
                cached_dummy_loot.clear();
                WorldSnapshot empty_ws{};
                empty_ws.pid = cached_pid;
                empty_ws.ue4_base = cached_ue4;
                empty_ws.map_name = "Idle (All OFF)";
                empty_ws.gw_diag = "IDLE";
                empty_ws.skel_diag = skel.diag;
                { std::lock_guard<std::mutex> lk(g_eng.snap_mtx); g_eng.snap = std::move(empty_ws); }
            }
            // Interruptible 150ms idle sleep (wakes within 15ms the instant user toggles any feature or opens menu!)
            for (int sl = 0; sl < 10 && g_eng.running.load(std::memory_order_relaxed); ++sl) {
                if (g_eng.cfg_dirty.exchange(false, std::memory_order_acq_rel) ||
                    g_eng.seal_hook_req.load(std::memory_order_relaxed) ||
                    g_eng.dump_debug_req.load(std::memory_order_relaxed) ||
                    g_eng.reload_ini_req.load(std::memory_order_relaxed)) break;
                std::this_thread::sleep_for(std::chrono::milliseconds(15));
            }
            continue;
        }
        was_true_idle = false;

        // If ALL features are OFF and user is only looking at Home Telemetry -> throttle to 2 Hz (500ms)!
        if (!want_any_read && want_telemetry) {
            if (std::chrono::duration_cast<std::chrono::milliseconds>(loop_start - last_telem_tp).count() < 500) {
                std::this_thread::sleep_for(std::chrono::milliseconds(25));
                continue;
            }
            last_telem_tp = loop_start;
        }

        // Throttle /proc PID lookup: every 1.0s when waiting for game, every 2.0s once attached (ZERO 125Hz /proc spam!)
        const int64_t pid_age_ms = std::chrono::duration_cast<std::chrono::milliseconds>(loop_start - last_pid_poll_tp).count();
        const bool need_pid_poll = (cached_pid <= 0 || cached_ue4 == 0) ? (pid_age_ms >= 1000) : (pid_age_ms >= 2000);
        if (need_pid_poll) {
            last_pid_poll_tp = loop_start;
            const std::string target_pkg = DC_STR("com.proximabeta.mf.uamo");
            const int32_t pid = byte_mem::Client::FindPidByPackage(target_pkg.c_str());
            if (pid != cached_pid) {
                cached_pid = pid;
                cached_ue4 = 0;
                cached_gworld = 0;
                cached_cam_mgr = 0;
                g_eng.live_cam_mgr.store(0ULL, std::memory_order_release);
                cached_local_ps = 0;
                cached_dummy_mgr = 0;
                last_good_cam = Ue4Camera{};
                cam_miss_ticks = 0;
                gw_miss_ticks = 0;
                loc_off_calibrated = false;
                ai_bactive_seen_one = false;
                verified_loc_off = static_cast<uint32_t>(ro.scene_rel_loc);
                verified_levels_off = 0;
                gr = GlobalReflectionCache{};
                skel = SkeletonCalib{};
                dummy_mgr_cache = DummyInvMgrCache{};
                guobj_dummy_scan.Reset();
                guobj_world_scan.Reset();
                remote_hold_cache.clear();
                char_vel_map.clear();
                decoy_zone.Reset();
                ps_name_cache.clear();
                cached_dummy_loot.clear();
                fnames.Reset(0, ro);
                class_meta_cache.clear();
                static_loot_cache.clear();
                static_loot_building.clear();
                sub_levels_list.clear();
                sub_level_cursor = 0;
                building_sub_actors = 0;
                cached_level_count = 1;
                cached_total_actors = 0;
                last_static_scan_tick = 0;
            }
            if (cached_pid > 0) {
                cli.SetTargetPid(cached_pid);
                if (cached_ue4 == 0) {
                    uint64_t base = 0;
                    if (ResolveRealLibUE4Base(cached_pid, base)) {
                        cached_ue4 = base;
                        fnames.Reset(cached_ue4, ro);
                    }
                }
            }
        }

        g_eng.live_pid.store(cached_pid, std::memory_order_relaxed);
        g_eng.live_cam_pov_primary.store(ro.cam_pov_primary, std::memory_order_relaxed);
        g_eng.live_cam_pov_fallback.store(ro.cam_pov_fallback, std::memory_order_relaxed);
        WorldSnapshot ws{};
        ws.pid = cached_pid;
        ws.ue4_base = cached_ue4;
        ws.root_loc_off = verified_loc_off;
        ws.skel_diag = skel.diag;
        ws.level_count = cached_level_count;

        if (cached_pid > 0 && cached_ue4 != 0) {
            uint64_t raw_gw = 0;
            const bool gw_rd_ok = cli.Read<uint64_t>(cached_ue4 + ro.rva_gworld, raw_gw);
            uint64_t gworld = 0;

            if (gw_rd_ok && IsValidPtr(raw_gw)) {
                gworld = byte_mem::Client::UntagUserPtr(raw_gw);
                if (gworld != cached_gworld) {
                    cached_gworld = gworld;
                    cached_local_ps = 0;
                    cached_dummy_mgr = 0;
                    skel = SkeletonCalib{};
                    dummy_mgr_cache = DummyInvMgrCache{};
                    guobj_dummy_scan.Reset();
                    gr.char_move_comp_off = 0;
                    gr.move_last_loc_off = 0;
                    gr.move_last_rot_off = 0;
                    gr.move_vel_off = 0;
                    gr.cmov_calibrated = false;
                    gr.cmov_loc_cnt = 0;
                    gr.ps_dummy_reflected = false;
                    gr.ps_dummy_mgr_off = 0;
                    gr.ps_dummy_items_off = 0;
                    remote_hold_cache.clear();
                    char_vel_map.clear();
                    decoy_zone.Reset();
                    ps_name_cache.clear();
                    cached_dummy_loot.clear();
                    verified_levels_off = 0;
                    static_loot_cache.clear();
                    static_loot_building.clear();
                    sub_levels_list.clear();
                    sub_level_cursor = 0;
                    last_static_scan_tick = 0;
                }
                gw_miss_ticks = 0;
                ws.gw_diag = "LIVE";
            } else if (cached_gworld != 0) {
                uint64_t chk_lvl = 0;
                if (cli.Read<uint64_t>(cached_gworld + ro.world_persistent_lvl, chk_lvl) && IsValidPtr(chk_lvl)) {
                    gworld = cached_gworld;
                    gw_miss_ticks = 0;
                    ws.gw_diag = gw_rd_ok ? "CACHE(0x0)" : "CACHE(EFAULT)";
                } else if (++gw_miss_ticks > 25) {
                    cached_gworld = 0;
                    cached_cam_mgr = 0;
                    g_eng.live_cam_mgr.store(0ULL, std::memory_order_release);
                cached_local_ps = 0;
                cached_dummy_mgr = 0;
                    last_good_cam = Ue4Camera{};
                    static_loot_cache.clear();
                    ws.gw_diag = "EXPIRED";
                }
            } else {
                // Fallback #2: If ACE zeroes .bss GWorld on mid-raid launch, recover live UWorld* from GUObjectArray!
                uint64_t fb_w = StepFindWorldInGUObjects(cli, fnames, cached_ue4, ro, guobj_world_scan, loop_start);
                if (IsValidPtr(fb_w)) {
                    gworld = byte_mem::Client::UntagUserPtr(fb_w);
                    cached_gworld = gworld;
                    gw_miss_ticks = 0;
                    ws.gw_diag = "GUOBJ";
                } else {
                    ws.gw_diag = (guobj_world_scan.objs_ptr != 0ULL) ? "GUOBJ_SCAN" : (gw_rd_ok ? "SLOT=0x0" : "SLOT=EFAULT");
                }
            }

            if (gworld != 0) {
                ws.gworld = gworld;
                uint32_t wfidx = 0;
                if (cli.Read<uint32_t>(gworld + g_rt_layout.uobj_name, wfidx)) {
                    std::string wn = fnames.Get(cli, wfidx);
                    if (!wn.empty()) ws.map_name = wn;
                }

                // 1. OwningGameInstance -> LocalPlayers[0] -> PlayerController -> LocalPawn & CameraManager
                uint64_t gi = 0, lp_arr = 0, lp0 = 0, pc = 0, cam_mgr = 0;
                uint8_t lp_aspect = 1;
                if (cli.Read<uint64_t>(gworld + ro.world_owning_gi, gi) && IsValidPtr(gi)) {
                    gi = byte_mem::Client::UntagUserPtr(gi);
                    if (cli.Read<uint64_t>(gi + ro.gi_local_players, lp_arr) && IsValidPtr(lp_arr)) {
                        lp_arr = byte_mem::Client::UntagUserPtr(lp_arr);
                        if (cli.Read<uint64_t>(lp_arr, lp0) && IsValidPtr(lp0)) {
                            lp0 = byte_mem::Client::UntagUserPtr(lp0);
                            if (cli.Read<uint8_t>(lp0 + 0x0094ULL, lp_aspect) && lp_aspect <= 2U) {
                                ws.cam.aspect_constraint = lp_aspect;
                            }
                            if (cli.Read<uint64_t>(lp0 + ro.lp_player_controller, pc) && IsValidPtr(pc)) {
                                pc = byte_mem::Client::UntagUserPtr(pc);
                                uint64_t lpawn = 0;
                                if (cli.Read<uint64_t>(pc + ro.pc_ack_pawn, lpawn) && IsValidPtr(lpawn)) {
                                    ws.local_pawn = byte_mem::Client::UntagUserPtr(lpawn);
                                }
                                if (cli.Read<uint64_t>(pc + ro.pc_cam_mgr, cam_mgr) && IsValidPtr(cam_mgr)) {
                                    cached_cam_mgr = byte_mem::Client::UntagUserPtr(cam_mgr);
                                    g_eng.live_cam_mgr.store(cached_cam_mgr, std::memory_order_release);
                                    g_eng.live_cam_aspect.store(ws.cam.aspect_constraint, std::memory_order_relaxed);
                                }
                                if (gr.pc_player_state_off == 0) {
                                    uint64_t pc_cls = 0;
                                    if (cli.Read<uint64_t>(pc + g_rt_layout.uobj_cls, pc_cls) && IsValidPtr(pc_cls)) {
                                        ScanClassFFields(cli, fnames, byte_mem::Client::UntagUserPtr(pc_cls), 10,
                                            [&](const std::string&, const std::string& pnm, const std::string& ptp, uint32_t off, uint8_t) {
                                                if (gr.pc_player_state_off == 0 && pnm == "PlayerState" && ptp == "ObjectProperty") {
                                                    gr.pc_player_state_off = off;
                                                }
                                            });
                                    }
                                }
                            }
                        }
                    }
                }

                auto refresh_cam = [&]() {
                    if (cached_cam_mgr != 0) {
                        Ue4Camera fresh{};
                        fresh.aspect_constraint = ws.cam.aspect_constraint;
                        if (ReadValidPov(cli, cached_cam_mgr, ro.cam_pov_primary, fresh) ||
                            ReadValidPov(cli, cached_cam_mgr, ro.cam_pov_fallback, fresh)) {
                            ws.cam = fresh;
                            last_good_cam = fresh;
                            cam_miss_ticks = 0;
                            return;
                        }
                    }
                    if (last_good_cam.valid && ++cam_miss_ticks <= 15) {
                        ws.cam = last_good_cam;
                    }
                };
                refresh_cam();

                // 2. LocalPawn RootComponent + Global Reflection Calibration
                if (ws.local_pawn != 0 && ws.cam.valid) {
                    uint64_t lroot = 0;
                    if (cli.Read<uint64_t>(ws.local_pawn + ro.actor_root_comp, lroot) && IsValidPtr(lroot)) {
                        lroot = byte_mem::Client::UntagUserPtr(lroot);
                        if (!gr.calibrated) CalibrateGlobalReflection(cli, fnames, ws.local_pawn, lroot, ro, gr);
                        if (!loc_off_calibrated) {
                            uint8_t cbuf[0x200] = {};
                            if (cli.ReadRaw(lroot, cbuf, sizeof(cbuf))) {
                                float best_err = FLT_MAX;
                                uint32_t best_off = verified_loc_off;
                                for (uint32_t cand : {0x154U, 0x148U, 0x138U, 0x11CU, 0x120U, 0x1D0U, 0x1E0U}) {
                                    float v[3] = {}; std::memcpy(v, cbuf + cand, sizeof(v));
                                    if (!std::isfinite(v[0]) || !std::isfinite(v[1]) || !std::isfinite(v[2])) continue;
                                    const float dxy = std::hypot(v[0] - ws.cam.loc.x, v[1] - ws.cam.loc.y);
                                    const float dz  = std::fabs(ws.cam.loc.z - v[2]);
                                    if (dxy < 120.0f && dz < 180.0f && (dxy + dz * 0.5f) < best_err) {
                                        best_err = dxy + dz * 0.5f; best_off = cand;
                                    }
                                }
                                verified_loc_off = best_off;
                                ws.root_loc_off = verified_loc_off;
                                if (best_err < 200.0f) loc_off_calibrated = true;
                            }
                        }
                        byte_mem::Vec3 lpos{};
                        if (cli.Read<byte_mem::Vec3>(lroot + verified_loc_off, lpos) &&
                            std::isfinite(lpos.x) && std::isfinite(lpos.y) && std::isfinite(lpos.z)) {
                            const float cdx = lpos.x - ws.cam.loc.x;
                            const float cdy = lpos.y - ws.cam.loc.y;
                            const float cdz = lpos.z - ws.cam.loc.z;
                            const float cam_err = std::sqrt(cdx*cdx + cdy*cdy + cdz*cdz);
                            // In first-person Arena Breakout, LocalPawn root is always within ~3.5m of camera eye!
                            if (cam_err <= 350.0f) {
                                ws.local_pos = lpos; ws.has_local_pos = true;
                                if (!gr.cmov_calibrated) {
                                    CalibrateCharMoveLiveOffsets(cli, fnames, ws.local_pawn, lpos, gr);
                                }
                            }
                        }
                    }
                }
                if (!ws.has_local_pos && ws.cam.valid) { ws.local_pos = ws.cam.loc; ws.has_local_pos = true; }

                // 2.5 Build Pawn -> SGPlayerState lookup
                struct PsEntry {
                    uint64_t pawn = 0;
                    int32_t team_idx = -1;
                    bool is_dead = false;
                    bool is_bot  = false;
                    std::string name;
                };
                std::unordered_map<uint64_t, PsEntry> pawn_ps_map;
                int32_t local_team_idx = -1;
                int32_t same_team_count = 0;
                int32_t total_ps_pawns = 0;
                uint64_t local_ps = 0;
                uint64_t live_dummy_mgr = 0;
                uint64_t dummy_net_ps = 0;
                const std::string map_low = ToLowerStr(ws.map_name);
                bool is_ffa_mode = (map_low.find("warcity") != std::string::npos ||
                                    map_low.find("personalbattle") != std::string::npos ||
                                    map_low.find("freeforall") != std::string::npos);
                if (want_chars || want_ground) {
                    std::vector<int32_t> ps_teams;
                    uint64_t gs = 0;
                    if (cli.Read<uint64_t>(gworld + ro.world_game_state, gs) && IsValidPtr(gs)) {
                        gs = byte_mem::Client::UntagUserPtr(gs);
                        struct { uint64_t data; int32_t cnt; int32_t max; } pa{};
                        if (cli.Read(gs + ro.gs_player_array, pa) && IsValidPtr(pa.data) && pa.cnt > 0 && pa.cnt <= 256) {
                            pa.data = byte_mem::Client::UntagUserPtr(pa.data);
                            const int32_t pn = std::min<int32_t>(pa.cnt, 128);
                            std::vector<uint64_t> ps_ptrs(static_cast<size_t>(pn), 0ULL);
                            if (cli.ReadRaw(pa.data, ps_ptrs.data(), static_cast<uint32_t>(ps_ptrs.size() * 8U))) {
                                for (uint64_t ps : ps_ptrs) {
                                    if (!IsValidPtr(ps)) continue;
                                    ps = byte_mem::Client::UntagUserPtr(ps);
                                    uint64_t pp = 0, sgc = 0;
                                    cli.Read<uint64_t>(ps + ro.ps_pawn_private, pp);
                                    cli.Read<uint64_t>(ps + ro.sgps_character, sgc);
                                    pp = byte_mem::Client::UntagUserPtr(pp);
                                    sgc = byte_mem::Client::UntagUserPtr(sgc);
                                    // Prefer active PawnPrivate (pp) over SGCharacter (sgc can lag after FFA respawn!)
                                    if (!gr.ps_dummy_reflected) ReflectPlayerStateDummyOnce(cli, fnames, ps, gr);
                                    const uint64_t eff_dm_off = (gr.ps_dummy_mgr_off != 0) ? gr.ps_dummy_mgr_off : ro.sgps_dummy_inv_mgr;
                                    const uint64_t eff_di_off = (gr.ps_dummy_items_off != 0) ? gr.ps_dummy_items_off : ro.sgps_dummy_items;
                                    if (live_dummy_mgr == 0 && eff_dm_off != 0) {
                                        uint64_t cand_dm = 0;
                                        if (cli.Read<uint64_t>(ps + eff_dm_off, cand_dm) && IsValidPtr(cand_dm)) {
                                            live_dummy_mgr = byte_mem::Client::UntagUserPtr(cand_dm);
                                        }
                                    }
                                    if (dummy_net_ps == 0 && eff_di_off != 0) {
                                        struct { uint64_t d; int32_t c; int32_t m; } chk{};
                                        if (cli.Read(ps + eff_di_off + 0x110ULL, chk) && IsValidPtr(chk.d) && chk.c > 0 && chk.c <= 512) {
                                            dummy_net_ps = ps;
                                        }
                                    }
                                    const uint64_t key_pawn = IsValidPtr(pp) ? pp : (IsValidPtr(sgc) ? sgc : 0ULL);
                                    if (key_pawn == 0ULL) continue;

                                    PsEntry pe{};
                                    pe.pawn = key_pawn;
                                    cli.Read<int32_t>(ps + ro.sgps_team_index, pe.team_idx);
                                    uint8_t bot_flags = 0;
                                    cli.Read<uint8_t>(ps + ro.ps_bot_flags, bot_flags);
                                    // CRITICAL FIX: SGPlayerState+0xB50 (DType) is 2/3 on LIVE players (ab_live_debug_19.txt)!
                                    // Never mark players dead from +0xB50 — use real per-pawn CorpseComp/DeathComp checks!
                                    pe.is_dead = false;
                                    pe.is_bot  = (bot_flags & ro.ps_bot_mask) != 0U;
                                    auto nit = ps_name_cache.find(ps);
                                    if (nit != ps_name_cache.end() &&
                                        std::chrono::duration_cast<std::chrono::milliseconds>(loop_start - nit->second.tp).count() < 2000) {
                                        pe.name = nit->second.name;
                                    } else {
                                        std::string raw_nm = ReadUe4FString(cli, ps + ro.sgps_zone_name, 24);
                                        if (raw_nm.empty()) raw_nm = ReadUe4FString(cli, ps + ro.ps_player_name, 24);
                                        pe.name = SanitizeDisplayName(raw_nm, pe.is_bot ? "BOT PMC" : "PMC");
                                        if (ps_name_cache.size() > 256U) ps_name_cache.clear();
                                        ps_name_cache[ps] = CachedPsName{ pe.name, loop_start };
                                    }

                                    if (key_pawn == ws.local_pawn || pp == ws.local_pawn) {
                                        local_team_idx = pe.team_idx;
                                        local_ps = ps;
                                    }
                                    if (live_dummy_mgr == 0 && ro.sgps_dummy_inv_mgr != 0) {
                                        uint64_t cand_dm = 0;
                                        if (cli.Read<uint64_t>(ps + ro.sgps_dummy_inv_mgr, cand_dm) && IsValidPtr(cand_dm)) {
                                            live_dummy_mgr = byte_mem::Client::UntagUserPtr(cand_dm);
                                        }
                                    }
                                    if (dummy_net_ps == 0 && ro.sgps_dummy_items != 0) {
                                        struct { uint64_t d; int32_t c; int32_t m; } chk{};
                                        if (cli.Read(ps + ro.sgps_dummy_items + 0x110ULL, chk) && IsValidPtr(chk.d) && chk.c > 0 && chk.c <= 512) {
                                            dummy_net_ps = ps;
                                        }
                                    }
                                    total_ps_pawns++;
                                    ps_teams.push_back(pe.team_idx);
                                    pawn_ps_map[key_pawn] = pe;
                                    if (IsValidPtr(sgc) && sgc != key_pawn) pawn_ps_map[sgc] = pe;
                                }
                            }
                        }
                    }
                    // Fallback: read PlayerState directly from LocalPawn or LocalPlayerController if GameState lookup missed!
                    if (local_ps == 0 && ws.local_pawn != 0 && gr.pawn_player_state_off != 0) {
                        uint64_t direct_ps = 0;
                        if (cli.Read<uint64_t>(ws.local_pawn + gr.pawn_player_state_off, direct_ps) && IsValidPtr(direct_ps)) {
                            local_ps = byte_mem::Client::UntagUserPtr(direct_ps);
                            if (local_team_idx < 0) cli.Read<int32_t>(local_ps + ro.sgps_team_index, local_team_idx);
                        }
                    }
                    if (local_ps == 0 && pc != 0 && gr.pc_player_state_off != 0) {
                        uint64_t direct_ps = 0;
                        if (cli.Read<uint64_t>(pc + gr.pc_player_state_off, direct_ps) && IsValidPtr(direct_ps)) {
                            local_ps = byte_mem::Client::UntagUserPtr(direct_ps);
                            if (local_team_idx < 0) cli.Read<int32_t>(local_ps + ro.sgps_team_index, local_team_idx);
                        }
                    }
                    if (IsValidPtr(local_ps)) cached_local_ps = local_ps;
                    else if (IsValidPtr(cached_local_ps)) local_ps = cached_local_ps;

                    int32_t other_team_count = 0;
                    for (int32_t t : ps_teams) {
                        if (t == local_team_idx) same_team_count++;
                        else if (t >= 0) other_team_count++;
                    }
                    if (local_team_idx < 0 && ws.local_pawn != 0 && gr.char_team_off != 0) {
                        int32_t ct = -1;
                        if (cli.Read<int32_t>(ws.local_pawn + gr.char_team_off, ct) && ct >= 0) {
                            local_team_idx = ct;
                        }
                    }
                    (void)other_team_count;
                }
                // Teammate filter: supports 4-man raids, solo+AI bot squadmates (same_team_count==1),
                // 7v5/8v8 faction modes (up to 16), and Team 0 vs Team 1 when multiple teams exist!
                bool has_other_team = false;
                for (const auto& kv : pawn_ps_map) {
                    if (kv.second.team_idx >= 0 && kv.second.team_idx != local_team_idx) {
                        has_other_team = true;
                        break;
                    }
                }
                const bool deg_all_same = (total_ps_pawns >= 8 && !has_other_team);
                const bool team_id_usable = (local_team_idx > 0) || (local_team_idx == 0 && has_other_team);
                const bool team_filter_valid = (!is_ffa_mode) && team_id_usable && !deg_all_same &&
                                               (same_team_count <= 16);

                // 3. FAST HOT PASS (~100Hz): Batch-read ONLY PersistentLevel (Characters, Throwables, Dynamic Drops!)
                const bool need_actors = want_any_read;
                bool actors_read_ok = false; (void)actors_read_ok;
                uint64_t persistent_level = 0;
                if (need_actors && cli.Read<uint64_t>(gworld + ro.world_persistent_lvl, persistent_level) && IsValidPtr(persistent_level)) {
                    persistent_level = byte_mem::Client::UntagUserPtr(persistent_level);
                    if (want_any_loot && verified_levels_off == 0) {
                        verified_levels_off = ResolveWorldLevelsOffset(cli, gworld, persistent_level, ro.world_levels);
                    }

                    // 3a. Time-Sliced Non-Blocking Sub-Level Loot Refresh (ONLY when Containers/Ground/RadarLoot is ON!)
                    const bool want_static_loot = want_any_loot;
                    if (want_static_loot && verified_levels_off != 0) {
                        // Kick off a fresh level list every ~3s when idle
                        if (last_spawn_spot_flag != cfg.loot_show_spawn_spots) {
                            last_spawn_spot_flag = cfg.loot_show_spawn_spots;
                            sub_levels_list.clear();
                            last_static_scan_tick = 0;
                        }
                        if (sub_levels_list.empty() && (last_static_scan_tick == 0 || (tick_cnt - last_static_scan_tick) >= 350U)) {
                            struct { uint64_t data; int32_t cnt; int32_t max; } larr{};
                            if (cli.Read(gworld + verified_levels_off, larr) && IsValidPtr(larr.data) && larr.cnt >= 1 && larr.cnt <= 512) {
                                const int32_t ln = std::min<int32_t>(larr.cnt, 96);
                                cached_level_count = ln;
                                std::vector<uint64_t> lptrs(static_cast<size_t>(ln), 0ULL);
                                if (cli.ReadRaw(byte_mem::Client::UntagUserPtr(larr.data), lptrs.data(),
                                                static_cast<uint32_t>(lptrs.size() * 8U))) {
                                    sub_levels_list.clear();
                                    static_loot_building.clear();
                                    sub_level_cursor = 0;
                                    building_sub_actors = 0;
                                    for (uint64_t lv : lptrs) {
                                        lv = byte_mem::Client::UntagUserPtr(lv);
                                        if (IsValidPtr(lv) && lv != persistent_level) sub_levels_list.push_back(lv);
                                    }
                                }
                            }
                        }

                        // Process at most 3 sub-levels per tick (<0.5ms!)
                        if (sub_level_cursor < sub_levels_list.size()) {
                            const size_t end_i = std::min<size_t>(sub_level_cursor + 1U, sub_levels_list.size());
                            std::vector<uint64_t> slice_aptrs;
                            slice_aptrs.reserve(512);
                            for (; sub_level_cursor < end_i; ++sub_level_cursor) {
                                const uint64_t lv = sub_levels_list[sub_level_cursor];
                                struct { uint64_t data; int32_t cnt; int32_t max; } ta{};
                                if (!cli.Read(lv + ro.level_actors, ta) || !IsValidPtr(ta.data) ||
                                    ta.cnt <= 0 || ta.cnt > 16384) continue;
                                building_sub_actors += ta.cnt;
                                const int32_t rn = std::min<int32_t>(ta.cnt, 2048);
                                std::vector<uint64_t> ch(static_cast<size_t>(rn), 0ULL);
                                if (!cli.ReadRaw(byte_mem::Client::UntagUserPtr(ta.data), ch.data(),
                                                 static_cast<uint32_t>(ch.size() * 8U))) continue;
                                for (uint64_t ra : ch) {
                                    const uint64_t ua = byte_mem::Client::UntagUserPtr(ra);
                                    if (IsValidPtr(ua)) slice_aptrs.push_back(ua);
                                }
                            }
                            if (!slice_aptrs.empty()) {
                                std::vector<uint64_t> slice_cls;
                                BatchReadClassPtrs(cli, slice_aptrs, slice_cls);
                                for (size_t i = 0; i < slice_aptrs.size(); ++i) {
                                    const uint64_t cp = slice_cls[i];
                                    if (!IsValidPtr(cp)) continue;
                                    auto cit = class_meta_cache.find(cp);
                                    if (cit == class_meta_cache.end()) {
                                        auto meta = InspectClassHierarchyCached(cli, fnames, cp);
                                        if (class_meta_cache.size() < 8192U) cit = class_meta_cache.emplace(cp, std::move(meta)).first;
                                        else continue;
                                    }
                                    const CachedClassMeta& cm = cit->second;
                                    if (cm.is_dummy_inv_mgr) {
                                        int32_t ic = 0;
                                        cli.Read<int32_t>(slice_aptrs[i] + dummy_mgr_cache.inv_count_off, ic);
                                        if (live_dummy_mgr == 0 || ic > 0) live_dummy_mgr = slice_aptrs[i];
                                        continue;
                                    }
                                    if (cm.rejected || (!cm.is_container && !cm.is_inventory && !cm.is_pickup)) continue;

                                    const uint64_t ap = slice_aptrs[i];
                                    uint64_t root = 0;
                                    if (!cli.Read<uint64_t>(ap + ro.actor_root_comp, root) || !IsValidPtr(root)) continue;
                                    root = byte_mem::Client::UntagUserPtr(root);
                                    byte_mem::Vec3 pos{};
                                    if (!ReadSceneWorldPos(cli, root, verified_loc_off, gr, ro, pos)) continue;

                                    if (gr.actor_hidden_off != 0) {
                                        uint8_t hb = 0;
                                        if (cli.Read<uint8_t>(ap + gr.actor_hidden_off, hb) && (hb & gr.actor_hidden_mask) != 0U) continue;
                                    }

                                    if (cm.is_spawn_point && !cfg.loot_show_spawn_spots) continue;

                                    // Exact 35cm twin dedup (merges Loot_### + Inventory_### twins without deleting nearby desk items!)
                                    bool dup = false;
                                    for (const auto& ex : static_loot_building) {
                                        const float dx = pos.x - ex.pos.x, dy = pos.y - ex.pos.y, dz = pos.z - ex.pos.z;
                                        if ((dx*dx + dy*dy + dz*dz) < (35.0f * 35.0f)) { dup = true; break; }
                                    }
                                    if (dup) continue;

                                    const ActorKind k = cm.is_container ? ACTOR_CONTAINER : ACTOR_LOOT_ITEM;
                                    static_loot_building.push_back(CachedStaticLoot{ ap, k, cm.is_spawn_point, cm.rarity, cm.category, cm.clean_label, pos });
                                    if (static_loot_building.size() >= 2000U) break;
                                }
                            }

                            // Finished sweeping all sub-levels -> atomically swap into live cache!
                            if (sub_level_cursor >= sub_levels_list.size()) {
                                static_loot_cache.swap(static_loot_building);
                                cached_total_actors = building_sub_actors;
                                sub_levels_list.clear();
                                last_static_scan_tick = tick_cnt;
                            }
                        }
                    }

                    // 3b. HOT PASS: PersistentLevel only (~500-900 actors, 100% batched class reads -> <2ms!)
                    struct { uint64_t data; int32_t cnt; int32_t max; } ptarr{};
                    if (cli.Read(persistent_level + ro.level_actors, ptarr) &&
                        IsValidPtr(ptarr.data) && ptarr.cnt > 0 && ptarr.cnt <= 16384) {
                        ws.level_count = cached_level_count;
                        ws.total_actors = ptarr.cnt + cached_total_actors;

                        const int32_t read_n = std::min<int32_t>(ptarr.cnt, 8192);
                        raw_ptrs.assign(static_cast<size_t>(read_n), 0ULL);
                        if (cli.ReadRaw(byte_mem::Client::UntagUserPtr(ptarr.data), raw_ptrs.data(),
                                        static_cast<uint32_t>(raw_ptrs.size() * 8U))) {
                            actors_read_ok = true;
                            aptrs.clear();
                            for (uint64_t ra : raw_ptrs) {
                                const uint64_t ua = byte_mem::Client::UntagUserPtr(ra);
                                if (IsValidPtr(ua) && ua != ws.local_pawn) aptrs.push_back(ua);
                            }

                            BatchReadClassPtrs(cli, aptrs, cls_ptrs);

                            const auto tick_now = loop_start;
                            if ((tick_cnt & 63U) == 0U && char_vel_map.size() > 64U) {
                                for (auto vit = char_vel_map.begin(); vit != char_vel_map.end(); ) {
                                    if (tick_cnt - vit->second.last_seen > 80U) vit = char_vel_map.erase(vit);
                                    else ++vit;
                                }
                            }
                            if ((tick_cnt & 63U) == 0U && !remote_hold_cache.empty()) {
                                for (auto hit = remote_hold_cache.begin(); hit != remote_hold_cache.end(); ) {
                                    const float age = std::chrono::duration<float>(tick_now - hit->second.last_live_tp).count();
                                    if (age > 14.0f || age < 0.0f) hit = remote_hold_cache.erase(hit);
                                    else ++hit;
                                }
                            }
                            all_char_ptrs.clear();
                            all_weapon_ptrs.clear();
                            if (ws.local_pawn != 0) all_char_ptrs.insert(ws.local_pawn);
                            char_positions.clear();
                            owner_live_pos_map.clear();
                            pending_loot.clear();
                            char_pass_list.clear();
                            fast_catch_targets.clear();
                            ws.entities.reserve(128);

                            // PASS 1: Non-Characters (DummyInvMgr, Throwables, Containers, Loot, AND Worn Enemy Gear -> owner_live_pos_map!)
                            // Characters are queued into char_pass_list so owner_live_pos_map is 100% populated BEFORE Pass 2!
                            for (size_t i = 0; i < aptrs.size(); ++i) {
                                const uint64_t ap = aptrs[i];
                                const uint64_t cls_ptr = cls_ptrs[i];
                                if (!IsValidPtr(cls_ptr)) continue;

                                auto cit = class_meta_cache.find(cls_ptr);
                                if (cit == class_meta_cache.end()) {
                                    auto meta = InspectClassHierarchyCached(cli, fnames, cls_ptr);
                                    if (class_meta_cache.size() < 8192U) {
                                        cit = class_meta_cache.emplace(cls_ptr, std::move(meta)).first;
                                    } else {
                                        continue;
                                    }
                                }
                                CachedClassMeta& cm = cit->second;
                                if (cm.rejected) continue;

                                // Direct PersistentLevel SGClientDummyInventoryMgr capture (works even if PlayerState+0xE98 is NULL!)
                                if (cm.is_dummy_inv_mgr) {
                                    int32_t ic = 0;
                                    cli.Read<int32_t>(ap + dummy_mgr_cache.inv_count_off, ic);
                                    if (live_dummy_mgr == 0 || ic > 0) {
                                        live_dummy_mgr = ap;
                                    }
                                    continue;
                                }

                                // Surgical early-skip BEFORE RootComponent + WorldPos ioctls when feature is OFF!
                                if (cm.is_throwable && !want_throwables) continue;
                                if (cm.is_character) {
                                    if (want_chars || want_any_loot) char_pass_list.push_back(CharPassEntry{ ap, cls_ptr });
                                    continue; // Deferred to Pass 2 after owner_live_pos_map is 100% built!
                                }
                                uint64_t pre_owner = 0ULL;
                                bool pre_owner_read = false;
                                if (!cm.is_character && !cm.is_throwable) {
                                    const bool keep_cont = cm.is_container && want_containers;
                                    const bool keep_inv  = (cm.is_inventory || cm.is_pickup) && want_ground;
                                    const bool is_worn_anchor = want_chars && gr.has_owner && (
                                        cm.name.find("Dogtag") != std::string::npos ||
                                        cm.name.find("MainWeapon") != std::string::npos ||
                                        cm.name.find("Vest") != std::string::npos ||
                                        cm.name.find("Helmet") != std::string::npos ||
                                        cm.name.find("Headset") != std::string::npos ||
                                        cm.name.find("Armor") != std::string::npos);
                                    if (!keep_cont && !keep_inv) {
                                        if (!is_worn_anchor) continue;
                                        // Only keep if actively owned by an ENEMY pawn (skips loose floor & local gear!)
                                        if (!cli.Read<uint64_t>(ap + gr.actor_owner_off, pre_owner) || !IsValidPtr(pre_owner)) continue;
                                        pre_owner = byte_mem::Client::UntagUserPtr(pre_owner);
                                        if (pre_owner == ws.local_pawn) continue;
                                        pre_owner_read = true;
                                    }
                                }

                                uint64_t root = 0;
                                if (!cli.Read<uint64_t>(ap + ro.actor_root_comp, root) || !IsValidPtr(root)) continue;
                                root = byte_mem::Client::UntagUserPtr(root);

                                byte_mem::Vec3 pos{};
                                uint64_t attach_owner = 0ULL;
                                if (!ReadSceneWorldPos(cli, root, verified_loc_off, gr, ro, pos, &attach_owner)) continue;

                                float dist_m = 0.0f;
                                if (ws.has_local_pos) {
                                    const float dx = pos.x - ws.local_pos.x;
                                    const float dy = pos.y - ws.local_pos.y;
                                    const float dz = pos.z - ws.local_pos.z;
                                    dist_m = std::sqrt(dx * dx + dy * dy + dz * dz) * 0.01f;
                                }
                                if (dist_m < 0.20f) continue;
                                if (cm.is_character && dist_m < 0.75f) continue;

                                // Record live world position of worn player gear (Dogtag/Weapon/Vest -> Owner pawn!)
                                // Used to recover remote human PMC positions if RootComponent+0x154 is stuck in sky staging!
                                if (!cm.is_character && gr.has_owner) {
                                    uint8_t gprio = 0;
                                    if (cm.name.find("Dogtag") != std::string::npos) gprio = 4;
                                    else if (cm.name.find("MainWeapon") != std::string::npos) gprio = 3;
                                    else if (cm.name.find("Vest") != std::string::npos || cm.name.find("Helmet") != std::string::npos) gprio = 2;
                                    else if (cm.name.find("MeleeWeapon") != std::string::npos) gprio = 1;
                                    if (gprio > 0) {
                                        uint64_t g_own = pre_owner_read ? pre_owner : 0ULL;
                                        if ((pre_owner_read && IsValidPtr(g_own)) ||
                                            (!pre_owner_read && cli.Read<uint64_t>(ap + gr.actor_owner_off, g_own) && IsValidPtr(g_own))) {
                                            g_own = byte_mem::Client::UntagUserPtr(g_own);
                                            const float z_adj = (cm.name.find("Helmet") != std::string::npos) ? -65.0f
                                                              : (gprio >= 3 ? -22.0f : -15.0f);
                                            const byte_mem::Vec3 cpos{ pos.x, pos.y, pos.z + z_adj };
                                            if (g_own != ws.local_pawn) {
                                                auto& slot = owner_live_pos_map[g_own];
                                                if (gprio >= slot.prio) { slot.pos = cpos; slot.prio = gprio; }
                                            }
                                        }
                                        if (attach_owner != 0ULL && attach_owner != ws.local_pawn) {
                                            const float z_adj = (cm.name.find("Helmet") != std::string::npos) ? -65.0f
                                                              : (gprio >= 3 ? -22.0f : -15.0f);
                                            const byte_mem::Vec3 cpos{ pos.x, pos.y, pos.z + z_adj };
                                            auto& slot = owner_live_pos_map[attach_owner];
                                            if (gprio >= slot.prio) { slot.pos = cpos; slot.prio = gprio; }
                                        }
                                    }
                                }

                                // --- 1. Throwables / Grenades ---
                                if (cm.is_throwable) {
                                    if (!cfg.loot_throwables) continue;
                                    ws.count_throwables++;
                                    ActorSnap s{}; s.actor = ap; s.kind = ACTOR_THROWABLE; s.label = cm.clean_label; s.pos = pos; s.dist_m = dist_m;
                                    ws.entities.push_back(std::move(s));
                                    continue;
                                }

                                // --- 3. Dynamic Containers / Death Boxes ---
                                if (cm.is_container) {
                                    if (!PassesLootFilters(cfg, ACTOR_CONTAINER, cm.rarity, cm.category)) continue;
                                    if (dist_m > cfg.loot_max_dist) continue;
                                    // (Attached gear is filtered against all_char_ptrs via attach_owner below!)
                                    if (gr.actor_hidden_off != 0) {
                                        uint8_t hb = 0;
                                        if (cli.Read<uint8_t>(ap + gr.actor_hidden_off, hb) && (hb & gr.actor_hidden_mask) != 0U) continue;
                                    }
                                    uint64_t own = 0;
                                    if (gr.has_owner) {
                                        cli.Read<uint64_t>(ap + gr.actor_owner_off, own);
                                        own = byte_mem::Client::UntagUserPtr(own);
                                    }
                                    std::string clbl = cm.clean_label;
                                    if (clbl == "Container" || clbl == "Loot") {
                                        uint32_t af = 0;
                                        if (cli.Read<uint32_t>(ap + g_rt_layout.uobj_name, af)) {
                                            std::string raw_inst = fnames.Get(cli, af);
                                            if (own != 0ULL &&
                                                (raw_inst.find("VestContainer") != std::string::npos ||
                                                 raw_inst.find("MyContainer") != std::string::npos ||
                                                 raw_inst.find("Pocket") != std::string::npos ||
                                                 raw_inst.find("SafeBox") != std::string::npos)) {
                                                continue;
                                            }
                                            const std::string ril = ToLowerStr(raw_inst);
                                            if (!cfg.loot_show_spawn_spots &&
                                                (ril.find("lootloose") != std::string::npos || ril.find("loose_") != std::string::npos ||
                                                 ril.find("_loose") != std::string::npos || ril.find("piecemeal") != std::string::npos)) {
                                                continue;
                                            }
                                            std::string inst = CleanInstanceLabel(raw_inst);
                                            if (!inst.empty() && inst != "Container") clbl = inst;
                                        }
                                    }
                                    ActorSnap cs{}; cs.actor = ap; cs.kind = ACTOR_CONTAINER; cs.rarity = cm.rarity; cs.category = cm.category; cs.loot_prio = (cm.rarity == RARITY_GOLD) ? 4U : 3U; cs.label = std::move(clbl); cs.pos = pos; cs.dist_m = dist_m;
                                    pending_loot.push_back(PendingLootItem{ std::move(cs), own, attach_owner });
                                    continue;
                                }

                                // --- 4. Dynamic Loose Ground Loot ---
                                if (cm.is_inventory || cm.is_pickup) {
                                    if (cm.is_spawn_point && !cfg.loot_show_spawn_spots) continue;
                                    if (!PassesLootFilters(cfg, ACTOR_LOOT_ITEM, cm.rarity, LCAT_GROUND)) continue;
                                    if (dist_m > cfg.loot_max_dist) continue;
                                    // (Attached gear is filtered against all_char_ptrs via attach_owner below!)
                                    if (gr.actor_hidden_off != 0) {
                                        uint8_t hb = 0;
                                        if (cli.Read<uint8_t>(ap + gr.actor_hidden_off, hb) && (hb & gr.actor_hidden_mask) != 0U) continue;
                                    }
                                    uint64_t own = 0;
                                    if (gr.has_owner) {
                                        cli.Read<uint64_t>(ap + gr.actor_owner_off, own);
                                        own = byte_mem::Client::UntagUserPtr(own);
                                    }
                                    const bool is_main_wpn = (cm.name.find("MainWeapon") != std::string::npos || cm.name.find("SGWeapon") != std::string::npos);
                                    const bool is_adapter  = (cm.name.find("Adapter") != std::string::npos);
                                    if (is_main_wpn) all_weapon_ptrs.insert(ap);
                                    if (is_adapter && attach_owner != 0ULL) continue; // Skip parts bolted onto a gun!
                                    if (cm.name.find("MeleeWeapon") != std::string::npos && (own != 0ULL || attach_owner != 0ULL)) continue;

                                    std::string llbl = cm.clean_label;
                                    LootRarity lrar = cm.rarity;
                                    if (is_main_wpn || llbl == "Adapter" || llbl == "Item" || llbl == "PickUp" ||
                                        llbl == "Loot" || llbl == "LootBox" || llbl == "Med" || llbl == "Food" || llbl == "Misc") {
                                        uint32_t af = 0;
                                        if (cli.Read<uint32_t>(ap + g_rt_layout.uobj_name, af)) {
                                            std::string raw_i = fnames.Get(cli, af);
                                            if (IsJunkOrPlaceDummyName(raw_i)) continue;
                                            std::string inst = FormatDummyMeshItemName(raw_i, lrar);
                                            if (!inst.empty() && inst != "Ground Item") llbl = inst;
                                        }
                                    }
                                    ActorSnap ls{}; ls.actor = ap; ls.kind = ACTOR_LOOT_ITEM; ls.rarity = lrar; ls.category = LCAT_GROUND;
                                    ls.loot_prio = (lrar == RARITY_GOLD) ? 5U : ((is_main_wpn || lrar == RARITY_PURPLE) ? 4U : (is_adapter ? 1U : 2U));
                                    ls.label = std::move(llbl); ls.pos = pos; ls.dist_m = dist_m;
                                    pending_loot.push_back(PendingLootItem{ std::move(ls), own, attach_owner });
                                }
                            }

                            // PASS 2: Characters (owner_live_pos_map is now 100% populated from Pass 1!)
                            for (const auto& ce : char_pass_list) {
                                const uint64_t ap = ce.ap;
                                const uint64_t cls_ptr = ce.cls_ptr;
                                auto cit = class_meta_cache.find(cls_ptr);
                                if (cit == class_meta_cache.end()) continue;
                                CachedClassMeta& cm = cit->second;
                                if (!cm.char_refl_done) {
                                    ReflectCharacterClassOnce(cli, fnames, cls_ptr, ap, gr, ro, cm);
                                }
                                uint64_t root = 0;
                                if (!cli.Read<uint64_t>(ap + ro.actor_root_comp, root) || !IsValidPtr(root)) continue;
                                root = byte_mem::Client::UntagUserPtr(root);
                                byte_mem::Vec3 pos{};
                                uint64_t attach_owner = 0ULL;
                                const bool has_r154 = ReadSceneWorldPos(cli, root, verified_loc_off, gr, ro, pos, &attach_owner);
                                if (!has_r154 && cm.is_ai_char) continue;
                                float dist_m = 0.0f;
                                if (has_r154 && ws.has_local_pos) {
                                    const float dx = pos.x - ws.local_pos.x, dy = pos.y - ws.local_pos.y, dz = pos.z - ws.local_pos.z;
                                    dist_m = std::sqrt(dx*dx + dy*dy + dz*dz) * 0.01f;
                                }
                                if (has_r154 && dist_m < 0.25f) continue;
                                // --- 2. Characters (PMC / BOSS / BOT PMC / SCAV) ---
                                if (cm.is_character) {
                                    if (!want_chars) {
                                        all_char_ptrs.insert(ap);
                                        char_positions.push_back(pos);
                                        continue;
                                    }
                                    bool actor_is_hidden = false;
                                    if (gr.actor_hidden_off != 0) {
                                        uint8_t hb = 0;
                                        if (cli.Read<uint8_t>(ap + gr.actor_hidden_off, hb) && (hb & gr.actor_hidden_mask) != 0U) {
                                            actor_is_hidden = true;
                                            // AI pawns with bHidden=1 are unspawned pool actors; non-AI remote PMCs can be occlusion-culled behind walls!
                                            if (cm.is_ai_char) continue;
                                        }
                                    }
                                    const bool is_personal_battle_pre = (cm.name.find("PersonalBattle") != std::string::npos);
                                    const bool eff_tf_pre = team_filter_valid && !is_personal_battle_pre;
                                    auto pit_pre = pawn_ps_map.find(ap);
                                    const bool known_teammate = (eff_tf_pre && pit_pre != pawn_ps_map.end() && pit_pre->second.team_idx == local_team_idx);

                                    const byte_mem::Vec3 raw_r154 = pos;
                                    bool got_live_r320 = false;
                                    bool used_hold = false;
                                    bool used_gear_anchor = false;
                                    float live_yaw_q[4] = { 0.0f, 0.0f, 0.0f, 1.0f };
                                    bool has_live_yaw_q = false;
                                    const float* hold_quat = nullptr;
                                    const RemotePlayerHold* hold_entry = nullptr;
                                    // Learn decoy zone immediately from teammates too (locks exact decoy cloud on tick 1!)
                                    if (!cm.is_ai_char && known_teammate && !decoy_zone.valid && ws.has_local_pos &&
                                        ro.mesh_comp_to_world >= 0x80ULL && ro.mesh_comp_to_world <= 0x6F0ULL) {
                                        FTransform48 trt{};
                                        if (cli.Read(root + ro.mesh_comp_to_world, trt) &&
                                            std::isfinite(trt.tx) && std::isfinite(trt.ty) && std::isfinite(trt.tz) &&
                                            std::fabs(trt.tx) < 1000000.0f) {
                                            const float dr = std::sqrt((trt.tx - raw_r154.x)*(trt.tx - raw_r154.x) +
                                                                       (trt.ty - raw_r154.y)*(trt.ty - raw_r154.y) +
                                                                       (trt.tz - raw_r154.z)*(trt.tz - raw_r154.z));
                                            if (dr > 5000.0f && (std::fabs(raw_r154.x) + std::fabs(raw_r154.y)) > 50.0f) {
                                                decoy_zone.Learn(raw_r154);
                                            }
                                        }
                                    }
                                    if (!cm.is_ai_char && !known_teammate && ws.has_local_pos) {
                                        const uint32_t m_off = (cm.mesh_off != 0) ? cm.mesh_off : gr.char_mesh_off;
                                        byte_mem::Vec3 live_mp{}, live_v{};
                                        float live_q[4] = {}; bool has_lq = false, has_lv = false;
                                        bool accepted_live = false;
                                        if (TryReadLiveMeshWorldPos(cli, ap, root, m_off, gr, ro, skel, raw_r154, ws.local_pos, live_mp, live_q, &has_lq, &live_v, &has_lv, &decoy_zone)) {
                                            const float dr = std::sqrt((live_mp.x - raw_r154.x)*(live_mp.x - raw_r154.x) +
                                                                       (live_mp.y - raw_r154.y)*(live_mp.y - raw_r154.y) +
                                                                       (live_mp.z - raw_r154.z)*(live_mp.z - raw_r154.z));
                                            if (dr > 5000.0f) decoy_zone.Learn(raw_r154);
                                            if (UpdateRemoteHoldOnLive(remote_hold_cache, ap, live_mp, live_q, has_lq, &live_v, has_lv, tick_now)) {
                                                pos = live_mp;
                                                got_live_r320 = true;
                                                accepted_live = true;
                                                const float dx = pos.x - ws.local_pos.x, dy = pos.y - ws.local_pos.y, dz = pos.z - ws.local_pos.z;
                                                dist_m = std::sqrt(dx*dx + dy*dy + dz*dz) * 0.01f;
                                            }
                                        }
                                        if (!accepted_live && owner_live_pos_map.count(ap) != 0 &&
                                            !decoy_zone.IsNear(owner_live_pos_map[ap].pos)) {
                                            const byte_mem::Vec3& gp = owner_live_pos_map[ap].pos;
                                            UpdateRemoteHoldOnLive(remote_hold_cache, ap, gp, live_q, has_lq, &live_v, has_lv, tick_now, true);
                                            pos = gp;
                                            got_live_r320 = true;
                                            used_gear_anchor = true;
                                            accepted_live = true;
                                            const float dx = pos.x - ws.local_pos.x, dy = pos.y - ws.local_pos.y, dz = pos.z - ws.local_pos.z;
                                            dist_m = std::sqrt(dx*dx + dy*dy + dz*dz) * 0.01f;
                                        }
                                        // Tight 1.5s (Hid=1) / 2.0s (Hid=0) hold: bridges ACE scrub flickers with ZERO 10s scope-bait ghosts!
                                        const float hold_lim = actor_is_hidden ? 1.50f : 2.00f;
                                        if (!accepted_live && TryHoldRemotePlayer(remote_hold_cache, ap, tick_now, &live_v, has_lv, live_q, has_lq, live_mp, hold_quat, hold_entry,
                                                                                  hold_lim)) {
                                            pos = live_mp;
                                            used_hold = true;
                                            const float dx = pos.x - ws.local_pos.x, dy = pos.y - ws.local_pos.y, dz = pos.z - ws.local_pos.z;
                                            dist_m = std::sqrt(dx*dx + dy*dy + dz*dz) * 0.01f;
                                        }
                                        if (has_lq) {
                                            for (int k = 0; k < 4; ++k) live_yaw_q[k] = live_q[k];
                                            has_live_yaw_q = true;
                                        }
                                    }
                                    // Keep live occluded (Hid=1) enemy PMCs queued in FastCatch so the first un-scrubbed
                                    // Root+0x320 frame snaps them back on screen immediately!
                                    if (actor_is_hidden && !got_live_r320 && !used_hold) {
                                        if (!cm.is_ai_char && !known_teammate && fast_catch_targets.size() < 16U &&
                                            !IsCharacterDeadPerClass(cli, ap, cm, ro, ai_bactive_seen_one)) {
                                            bool is_tm_hid = false;
                                            if (eff_tf_pre && gr.pawn_player_state_off != 0) {
                                                uint64_t dps_h = 0; int32_t ptm_h = -1;
                                                if (cli.Read<uint64_t>(ap + gr.pawn_player_state_off, dps_h) && IsValidPtr(dps_h) &&
                                                    cli.Read<int32_t>(byte_mem::Client::UntagUserPtr(dps_h) + ro.sgps_team_index, ptm_h) &&
                                                    ptm_h == local_team_idx) {
                                                    is_tm_hid = true;
                                                }
                                            }
                                            if (!is_tm_hid) {
                                                bool already_fc = false;
                                                for (const auto& ft : fast_catch_targets) if (ft.pawn == ap) { already_fc = true; break; }
                                                if (!already_fc) {
                                                    uint64_t cm_ptr = 0;
                                                    if (gr.char_move_comp_off != 0) {
                                                        cli.Read<uint64_t>(ap + gr.char_move_comp_off, cm_ptr);
                                                        cm_ptr = byte_mem::Client::UntagUserPtr(cm_ptr);
                                                    }
                                                    FastCatchTarget fct{ ap, root, cm_ptr, raw_r154 };
                                                    if (pit_pre != pawn_ps_map.end()) fast_catch_targets.insert(fast_catch_targets.begin(), fct);
                                                    else fast_catch_targets.push_back(fct);
                                                }
                                            }
                                        }
                                        continue;
                                    }
                                    all_char_ptrs.insert(ap);

                                    auto pit = pawn_ps_map.find(ap);
                                    bool is_dead = false;
                                    ActorRole role = ROLE_SCAV;
                                    std::string label = "SCAV";

                                    const bool is_personal_battle = (cm.name.find("PersonalBattle") != std::string::npos);
                                    const bool eff_team_filter = team_filter_valid && !is_personal_battle;

                                    if (pit != pawn_ps_map.end()) {
                                        if (eff_team_filter && pit->second.team_idx == local_team_idx) continue;
                                        is_dead = pit->second.is_dead;
                                        if (!pit->second.is_bot) {
                                            role = ROLE_PMC;
                                            label = pit->second.name.empty() ? "PMC" : pit->second.name;
                                        } else {
                                            role = ROLE_AI_PMC;
                                            label = (cfg.esp_show_ai_names && !pit->second.name.empty()) ? pit->second.name : "BOT PMC";
                                        }
                                    } else if (cm.is_ai_char) {
                                        uint8_t safe_keeper = 0, sq_type = 0, b_act = 0;
                                        cli.Read<uint8_t>(ap + ro.sgai_safe_keeper, safe_keeper);
                                        cli.Read<uint8_t>(ap + ro.sgai_squad_type, sq_type);
                                        if (ro.sgai_active != 0) cli.Read<uint8_t>(ap + ro.sgai_active, b_act);
                                        std::string aname = ReadUe4FString(cli, ap + ro.sgai_name, 22);

                                        // Skip unspawned pooled AI pawns parked in actor-pool holding point!
                                        if (sq_type == 0U || aname.rfind("BP_", 0) == 0 || (b_act == 0U && aname.empty())) {
                                            continue;
                                        }

                                        int32_t ai_team = -1;
                                        cli.Read<int32_t>(ap + ro.sgai_team_index, ai_team);
                                        if (eff_team_filter && ai_team == local_team_idx) continue;
                                        if (eff_team_filter && gr.char_team_off != 0) {
                                            int32_t ct = -1;
                                            if (cli.Read<int32_t>(ap + gr.char_team_off, ct) && ct == local_team_idx) continue;
                                        }

                                        const bool is_boss = (cm.name.find("Boss") != std::string::npos || safe_keeper != 0U);
                                        const bool is_bot_pmc = !is_boss && (
                                            (sq_type != 1U) ||
                                            cm.name.find("PMC") != std::string::npos ||
                                            (!aname.empty() && !LooksLikeScavGuardName(aname)));

                                        if (is_boss) {
                                            role = ROLE_BOSS;
                                            label = "BOSS";
                                        } else if (is_bot_pmc) {
                                            role = ROLE_AI_PMC;
                                            label = (cfg.esp_show_ai_names && !aname.empty()) ? aname : "BOT PMC";
                                        } else {
                                            role = ROLE_SCAV;
                                            label = "SCAV";
                                        }
                                    } else {
                                        // Non-AI real player pawn (BP_UamCharacter_C / BP_PersonalBattleCharacter_C):
                                        // Read APawn::PlayerState DIRECTLY; even if PS is transiently NULL on a live replicated
                                        // player pawn, NEVER drop it here (bHidden + valid Mesh + Holding-Point Pile Guard filter ghosts!)
                                        uint64_t direct_ps = 0;
                                        if (gr.pawn_player_state_off != 0) {
                                            cli.Read<uint64_t>(ap + gr.pawn_player_state_off, direct_ps);
                                            direct_ps = byte_mem::Client::UntagUserPtr(direct_ps);
                                        }
                                        if (IsValidPtr(direct_ps)) {
                                            int32_t p_team = -1;
                                            cli.Read<int32_t>(direct_ps + ro.sgps_team_index, p_team);
                                            if (eff_team_filter && p_team == local_team_idx) continue;
                                            uint8_t b_flags = 0;
                                            cli.Read<uint8_t>(direct_ps + ro.ps_bot_flags, b_flags);
                                            is_dead = false; // Real per-pawn CorpseComp/DeathComp runs right below
                                            const bool is_bot = (b_flags & ro.ps_bot_mask) != 0U;
                                            std::string raw_p = ReadUe4FString(cli, direct_ps + ro.sgps_zone_name, 24);
                                            if (raw_p.empty()) raw_p = ReadUe4FString(cli, direct_ps + ro.ps_player_name, 24);
                                            std::string pname = SanitizeDisplayName(raw_p, is_bot ? "BOT PMC" : "PMC");
                                            if (!is_bot) {
                                                role = ROLE_PMC;
                                                label = pname.empty() ? "PMC" : pname;
                                            } else {
                                                role = ROLE_AI_PMC;
                                                label = (cfg.esp_show_ai_names && !pname.empty()) ? pname : "BOT PMC";
                                            }
                                        } else if (cm.name.find("Range") != std::string::npos ||
                                                   cm.name.find("TargetDummy") != std::string::npos) {
                                            role = ROLE_SCAV;
                                            label = "RangeBot";
                                        } else {
                                            // In Deathmatch (BP_PersonalBattleCharacter_C), PS==0x0 is ALWAYS an old unpossessed dead husk!
                                            if (is_personal_battle || is_ffa_mode) {
                                                remote_hold_cache.erase(ap);
                                                continue;
                                            }
                                            // Require valid SkeletalMeshComponent so dead/uninitialized pool husks stay out
                                            uint64_t pmesh = 0;
                                            const uint32_t m_off = (cm.mesh_off != 0) ? cm.mesh_off : gr.char_mesh_off;
                                            if (m_off == 0 || !cli.Read<uint64_t>(ap + m_off, pmesh) || !IsValidPtr(pmesh)) {
                                                continue;
                                            }
                                            role = ROLE_PMC;
                                            label = "PMC";
                                        }
                                    }

                                    if (!is_dead) {
                                        is_dead = IsCharacterDeadPerClass(cli, ap, cm, ro, ai_bactive_seen_one);
                                    }

                                    if (is_dead) {
                                        remote_hold_cache.erase(ap);
                                        ws.count_dead_filtered++;
                                        if (PassesLootFilters(cfg, ACTOR_CONTAINER, RARITY_BLUE, LCAT_CORPSES) && dist_m <= cfg.loot_max_dist) {
                                            ActorSnap cs{}; cs.actor = ap; cs.kind = ACTOR_CONTAINER; cs.rarity = RARITY_BLUE; cs.category = LCAT_CORPSES; cs.label = "Corpse"; cs.pos = pos; cs.dist_m = dist_m;
                                            pending_loot.push_back(PendingLootItem{ std::move(cs), 0ULL, 0ULL });
                                        }
                                        continue;
                                    }

                                    // Register ONLY live, non-dead, non-teammate enemy players for 800Hz FastCatch!
                                    if (!cm.is_ai_char && fast_catch_targets.size() < 16U) {
                                        bool already_fc = false;
                                        for (const auto& ft : fast_catch_targets) if (ft.pawn == ap) { already_fc = true; break; }
                                        if (!already_fc) {
                                            uint64_t cm_ptr = 0;
                                            if (gr.char_move_comp_off != 0) {
                                                cli.Read<uint64_t>(ap + gr.char_move_comp_off, cm_ptr);
                                                cm_ptr = byte_mem::Client::UntagUserPtr(cm_ptr);
                                            }
                                            FastCatchTarget fct{ ap, root, cm_ptr, raw_r154 };
                                            if (pit != pawn_ps_map.end()) fast_catch_targets.insert(fast_catch_targets.begin(), fct);
                                            else fast_catch_targets.push_back(fct);
                                        }
                                    }

                                    // Suppress unverified remote player sitting on the learned decoy staging spot!
                                    if (!cm.is_ai_char && !got_live_r320 && !used_hold) {
                                        const bool ever_r = (remote_hold_cache.count(ap) != 0);
                                        if (!has_r154 || decoy_zone.IsNear(raw_r154) || (ever_r && dist_m > 180.0f)) {
                                            continue;
                                        }
                                    }

                                    // Only ALIVE characters project the 85cm worn-gear bubble (never hide loot dropped next to dead bodies!)
                                    char_positions.push_back(pos);

                                    if (cfg.esp_hide_ai && role == ROLE_SCAV) continue;
                                    if (dist_m > cfg.player_max_dist) continue;

                                    ActorSnap es{};
                                    es.actor = ap; es.kind = ACTOR_CHARACTER; es.role = role;
                                    es.pos_verified = (cm.is_ai_char || got_live_r320 || used_hold);
                                    if (used_hold && actor_is_hidden && hold_entry != nullptr) {
                                        const float h_age = std::chrono::duration<float>(tick_now - hold_entry->last_live_tp).count();
                                        if (h_age > 0.60f) es.occluded_hold = true;
                                    }
                                    es.label = std::move(label); es.pos = pos; es.dist_m = dist_m;
                                    {
                                        bool got_v = false;
                                        auto hit_v = remote_hold_cache.find(ap);
                                        if (hit_v != remote_hold_cache.end() && hit_v->second.ever_r320) {
                                            es.vel = hit_v->second.vel;
                                            got_v = true;
                                        } else if (gr.char_move_comp_off != 0 && gr.move_vel_off != 0) {
                                            uint64_t cm_ptr = 0;
                                            if (cli.Read<uint64_t>(ap + gr.char_move_comp_off, cm_ptr) && IsValidPtr(cm_ptr)) {
                                                byte_mem::Vec3 mv{};
                                                if (cli.Read(byte_mem::Client::UntagUserPtr(cm_ptr) + gr.move_vel_off, mv) &&
                                                    std::isfinite(mv.x) && std::isfinite(mv.y) && std::isfinite(mv.z) &&
                                                    (mv.x*mv.x + mv.y*mv.y + mv.z*mv.z) < (1200.0f * 1200.0f)) {
                                                    es.vel = mv;
                                                    got_v = true;
                                                }
                                            }
                                        }
                                        auto& vt = char_vel_map[ap];
                                        if (!got_v) {
                                            if (vt.last_seen != 0 && (tick_cnt - vt.last_seen) <= 10U) {
                                                const float dt = std::chrono::duration<float>(tick_now - vt.tp).count();
                                                if (dt >= 0.005f && dt <= 0.16f) {
                                                    const float vx = (pos.x - vt.pos.x) / dt;
                                                    const float vy = (pos.y - vt.pos.y) / dt;
                                                    const float vz = (pos.z - vt.pos.z) / dt;
                                                    const float spd = std::sqrt(vx*vx + vy*vy + vz*vz);
                                                    if (std::isfinite(spd) && spd <= 750.0f) {
                                                        vt.vel.x = vt.vel.x * 0.45f + vx * 0.55f;
                                                        vt.vel.y = vt.vel.y * 0.45f + vy * 0.55f;
                                                        vt.vel.z = vt.vel.z * 0.45f + vz * 0.55f;
                                                    } else {
                                                        vt.vel = {};
                                                    }
                                                }
                                            } else {
                                                vt.vel = {};
                                            }
                                            es.vel = vt.vel;
                                        } else {
                                            vt.vel = es.vel;
                                        }
                                        vt.pos = pos;
                                        vt.tp  = tick_now;
                                        vt.last_seen = tick_cnt;
                                    }

                                    PoseSig pose_sig{};
                                    if (cfg.esp_enabled && cfg.esp_skeleton && dist_m <= 160.0f) {
                                        const float* skel_q = has_live_yaw_q ? live_yaw_q : hold_quat;
                                        ReadCharacterSkeleton(cli, fnames, ap, root, cm, gr, ro, verified_loc_off, skel, es, skel_q, &pose_sig);
                                        if (pose_sig.valid && !cm.is_ai_char) {
                                            UpdateRemoteHoldPoseLiveness(remote_hold_cache, ap, pose_sig, tick_now);
                                        }
                                        // Only fall back to flat-ragdoll heuristic if CorpseComp wasn't reflected (never false-kill prone/LOD mid-range players!)
                                        if (cm.corpse_comp_off == 0 && IsConfirmedFlatRagdoll(remote_hold_cache, ap, es)) {
                                            remote_hold_cache.erase(ap);
                                            ws.count_dead_filtered++;
                                            continue;
                                        }
                                        if (!cm.is_ai_char && (got_live_r320 || used_hold)) {
                                            SyncOrApplyHeldSkeleton(remote_hold_cache, ap, used_hold, es, tick_now);
                                        }
                                    } else if (!cm.is_ai_char && dist_m <= 160.0f &&
                                               IsRemoteHoldStillStale(remote_hold_cache, ap, tick_now, 1.5f)) {
                                        // Skeleton ESP is OFF -> lightweight 3-bone hand/head check so looting/healing players stay LIVE!
                                        ReadRemoteHandPoseSig(cli, fnames, ap, cm, gr, skel, pose_sig);
                                        if (pose_sig.valid) UpdateRemoteHoldPoseLiveness(remote_hold_cache, ap, pose_sig, tick_now);
                                    }
                                    if (!cm.is_ai_char && !used_gear_anchor) {
                                        const bool r154_decoy = decoy_zone.IsNear(raw_r154) ||
                                            (has_r154 && std::hypot(pos.x - raw_r154.x, pos.y - raw_r154.y) > 2500.0f);
                                        const bool has_live_gear = (owner_live_pos_map.count(ap) != 0 && !decoy_zone.IsNear(owner_live_pos_map[ap].pos));
                                        if (r154_decoy && !has_live_gear && IsRemoteHoldStillStale(remote_hold_cache, ap, tick_now, 3.0f)) {
                                            es.still_stale = true;
                                        }
                                    }

                                    ws.count_chars++;
                                    if (role == ROLE_PMC || role == ROLE_AI_PMC) ws.count_pmcs++;
                                    ws.entities.push_back(std::move(es));
                                    continue;
                                }

                            }

                            // 3b-2. Direct GameState::PlayerArray PMC Pass:
                            // Ensures 100% of real enemy human players in PlayerArray are detected even if their Pawn
                            // sits past PersistentLevel index 4096 or inside a streamed sub-level!
                            if (want_chars) for (const auto& kv : pawn_ps_map) {
                                const PsEntry& pe = kv.second;
                                const uint64_t ap = pe.pawn;
                                if (!IsValidPtr(ap) || ap == ws.local_pawn || kv.first != ap) continue;
                                if (all_char_ptrs.count(ap)) continue; // Already processed in PersistentLevel
                                if (team_filter_valid && pe.team_idx == local_team_idx) continue;

                                bool pa_is_hidden = false;
                                if (gr.actor_hidden_off != 0) {
                                    uint8_t hb = 0;
                                    if (cli.Read<uint8_t>(ap + gr.actor_hidden_off, hb) && (hb & gr.actor_hidden_mask) != 0U) pa_is_hidden = true;
                                }

                                uint64_t cp = 0;
                                if (!cli.Read<uint64_t>(ap + g_rt_layout.uobj_cls, cp) || !IsValidPtr(cp)) continue;
                                cp = byte_mem::Client::UntagUserPtr(cp);
                                auto cit = class_meta_cache.find(cp);
                                if (cit == class_meta_cache.end()) {
                                    auto meta = InspectClassHierarchyCached(cli, fnames, cp);
                                    if (class_meta_cache.size() < 8192U) cit = class_meta_cache.emplace(cp, std::move(meta)).first;
                                    else continue;
                                }
                                CachedClassMeta& cm = cit->second;
                                if (!cm.char_refl_done) ReflectCharacterClassOnce(cli, fnames, cp, ap, gr, ro, cm);

                                uint64_t rt = 0;
                                if (!cli.Read<uint64_t>(ap + ro.actor_root_comp, rt) || !IsValidPtr(rt)) continue;
                                rt = byte_mem::Client::UntagUserPtr(rt);
                                byte_mem::Vec3 raw_r154{};
                                const bool has_r154 = ReadSceneWorldPos(cli, rt, verified_loc_off, gr, ro, raw_r154);
                                if (IsCharacterDeadPerClass(cli, ap, cm, ro, ai_bactive_seen_one)) {
                                    remote_hold_cache.erase(ap);
                                    ws.count_dead_filtered++;
                                    continue;
                                }
                                byte_mem::Vec3 pos = raw_r154;
                                bool got_live_r320 = false;
                                bool used_hold = false;
                                bool used_gear_anchor = false;
                                float live_yaw_q[4] = { 0.0f, 0.0f, 0.0f, 1.0f };
                                bool has_live_yaw_q = false;
                                const float* hold_quat = nullptr;
                                const RemotePlayerHold* hold_entry = nullptr;
                                if (ws.has_local_pos) {
                                    const uint32_t m_off = (cm.mesh_off != 0) ? cm.mesh_off : gr.char_mesh_off;
                                    byte_mem::Vec3 live_mp{}, live_v{};
                                    float live_q[4] = {}; bool has_lq = false, has_lv = false;
                                    {
                                        bool already_fc = false;
                                        for (const auto& ft : fast_catch_targets) if (ft.pawn == ap) { already_fc = true; break; }
                                        if (!already_fc && fast_catch_targets.size() < 16U) {
                                            uint64_t cm_ptr = 0;
                                            if (gr.char_move_comp_off != 0) {
                                                cli.Read<uint64_t>(ap + gr.char_move_comp_off, cm_ptr);
                                                cm_ptr = byte_mem::Client::UntagUserPtr(cm_ptr);
                                            }
                                            fast_catch_targets.insert(fast_catch_targets.begin(), FastCatchTarget{ ap, rt, cm_ptr, raw_r154 });
                                        }
                                    }
                                    bool accepted_live = false;
                                    if (TryReadLiveMeshWorldPos(cli, ap, rt, m_off, gr, ro, skel, raw_r154, ws.local_pos, live_mp, live_q, &has_lq, &live_v, &has_lv, &decoy_zone)) {
                                        const float dr = std::sqrt((live_mp.x - raw_r154.x)*(live_mp.x - raw_r154.x) +
                                                                   (live_mp.y - raw_r154.y)*(live_mp.y - raw_r154.y) +
                                                                   (live_mp.z - raw_r154.z)*(live_mp.z - raw_r154.z));
                                        if (dr > 5000.0f) decoy_zone.Learn(raw_r154);
                                        if (UpdateRemoteHoldOnLive(remote_hold_cache, ap, live_mp, live_q, has_lq, &live_v, has_lv, tick_now)) {
                                            pos = live_mp;
                                            got_live_r320 = true;
                                            accepted_live = true;
                                        }
                                    }
                                    if (!accepted_live && owner_live_pos_map.count(ap) != 0 &&
                                        !decoy_zone.IsNear(owner_live_pos_map[ap].pos)) {
                                        const byte_mem::Vec3& gp = owner_live_pos_map[ap].pos;
                                        UpdateRemoteHoldOnLive(remote_hold_cache, ap, gp, live_q, has_lq, &live_v, has_lv, tick_now, true);
                                        pos = gp;
                                        got_live_r320 = true;
                                        used_gear_anchor = true;
                                        accepted_live = true;
                                    }
                                    if (!accepted_live) {
                                        const float pa_hold_lim = pa_is_hidden ? 1.50f : 2.00f;
                                        if (TryHoldRemotePlayer(remote_hold_cache, ap, tick_now, &live_v, has_lv, live_q, has_lq, live_mp, hold_quat, hold_entry,
                                                                pa_hold_lim)) {
                                            pos = live_mp;
                                            used_hold = true;
                                        } else {
                                            const float rdx = raw_r154.x - ws.local_pos.x, rdy = raw_r154.y - ws.local_pos.y, rdz = raw_r154.z - ws.local_pos.z;
                                            const float r_dm = std::sqrt(rdx*rdx + rdy*rdy + rdz*rdz) * 0.01f;
                                            const bool ever_r = (remote_hold_cache.count(ap) != 0);
                                            if (pa_is_hidden || !has_r154 || decoy_zone.IsNear(raw_r154) || (ever_r && r_dm > 180.0f)) {
                                                continue;
                                            }
                                        }
                                    }
                                    if (has_lq) {
                                        for (int k = 0; k < 4; ++k) live_yaw_q[k] = live_q[k];
                                        has_live_yaw_q = true;
                                    }
                                }

                                float dist_m = 0.0f;
                                if (ws.has_local_pos) {
                                    const float dx = pos.x - ws.local_pos.x, dy = pos.y - ws.local_pos.y, dz = pos.z - ws.local_pos.z;
                                    dist_m = std::sqrt(dx*dx + dy*dy + dz*dz) * 0.01f;
                                }
                                if (dist_m < 0.25f || dist_m > cfg.player_max_dist) continue;

                                all_char_ptrs.insert(ap);
                                char_positions.push_back(pos);

                                ActorSnap es{};
                                es.actor = ap;
                                es.kind = ACTOR_CHARACTER;
                                es.role = pe.is_bot ? ROLE_AI_PMC : ROLE_PMC;
                                es.pos_verified = (got_live_r320 || used_hold);
                                if (used_hold && pa_is_hidden && hold_entry != nullptr) {
                                    const float h_age = std::chrono::duration<float>(tick_now - hold_entry->last_live_tp).count();
                                    if (h_age > 0.60f) es.occluded_hold = true;
                                }
                                es.label = pe.is_bot ? (cfg.esp_show_ai_names ? pe.name : "BOT PMC") : pe.name;
                                es.pos = pos;
                                es.dist_m = dist_m;
                                {
                                    auto hit_v = remote_hold_cache.find(ap);
                                    if (hit_v != remote_hold_cache.end() && hit_v->second.ever_r320) {
                                        es.vel = hit_v->second.vel;
                                    }
                                }
                                PoseSig pose_sig{};
                                if (cfg.esp_enabled && cfg.esp_skeleton && dist_m <= 160.0f) {
                                    const float* skel_q = has_live_yaw_q ? live_yaw_q : hold_quat;
                                    ReadCharacterSkeleton(cli, fnames, ap, rt, cm, gr, ro, verified_loc_off, skel, es, skel_q, &pose_sig);
                                    if (pose_sig.valid) UpdateRemoteHoldPoseLiveness(remote_hold_cache, ap, pose_sig, tick_now);
                                    if (cm.corpse_comp_off == 0 && IsConfirmedFlatRagdoll(remote_hold_cache, ap, es)) {
                                        remote_hold_cache.erase(ap);
                                        ws.count_dead_filtered++;
                                        continue;
                                    }
                                    if (got_live_r320 || used_hold) {
                                        SyncOrApplyHeldSkeleton(remote_hold_cache, ap, used_hold, es, tick_now);
                                    }
                                } else if (dist_m <= 160.0f && IsRemoteHoldStillStale(remote_hold_cache, ap, tick_now, 1.5f)) {
                                    ReadRemoteHandPoseSig(cli, fnames, ap, cm, gr, skel, pose_sig);
                                    if (pose_sig.valid) UpdateRemoteHoldPoseLiveness(remote_hold_cache, ap, pose_sig, tick_now);
                                }
                                if (!used_gear_anchor) {
                                    const bool r154_decoy = decoy_zone.IsNear(raw_r154) ||
                                        (has_r154 && std::hypot(pos.x - raw_r154.x, pos.y - raw_r154.y) > 2500.0f);
                                    const bool has_live_gear = (owner_live_pos_map.count(ap) != 0 && !decoy_zone.IsNear(owner_live_pos_map[ap].pos));
                                    if (r154_decoy && !has_live_gear && IsRemoteHoldStillStale(remote_hold_cache, ap, tick_now, 3.0f)) {
                                        es.still_stale = true;
                                    }
                                }
                                ws.count_chars++;
                                ws.count_pmcs++;
                                ws.entities.push_back(std::move(es));
                            }

                            // 3b-3. Direct Worn-Gear Owner PMC Recovery Pass:
                            // Catches live enemy players (e.g. 0x72c501bed0 @ 15.2m in dc_a_diag_4.txt!) whose Dogtag / MainWeapon /
                            // Vest / Helmet are live in PersistentLevel, even if their Pawn is unlinked from PlayerArray (Pawn=0x0)
                            // AND missing from PersistentLevel->Actors!
                            if (want_chars && ws.has_local_pos) for (const auto& okv : owner_live_pos_map) {
                                const uint64_t ap = okv.first;
                                const byte_mem::Vec3& gear_pos = okv.second.pos;
                                if (!IsValidPtr(ap) || ap == ws.local_pawn) continue;
                                if (all_char_ptrs.count(ap)) continue;
                                if (decoy_zone.IsNear(gear_pos)) continue;

                                uint64_t cp = 0;
                                if (!cli.Read<uint64_t>(ap + g_rt_layout.uobj_cls, cp) || !IsValidPtr(cp)) continue;
                                cp = byte_mem::Client::UntagUserPtr(cp);
                                auto cit = class_meta_cache.find(cp);
                                if (cit == class_meta_cache.end()) {
                                    auto meta = InspectClassHierarchyCached(cli, fnames, cp);
                                    if (class_meta_cache.size() < 8192U) cit = class_meta_cache.emplace(cp, std::move(meta)).first;
                                    else continue;
                                }
                                CachedClassMeta& cm = cit->second;
                                if (cm.rejected || !cm.is_character) continue;
                                if (!cm.char_refl_done) ReflectCharacterClassOnce(cli, fnames, cp, ap, gr, ro, cm);

                                const bool is_pb = (cm.name.find("PersonalBattle") != std::string::npos);
                                const bool eff_tf = team_filter_valid && !is_pb;

                                ActorRole role = ROLE_PMC;
                                std::string label = "PMC";
                                if (cm.is_ai_char) {
                                    uint8_t safe_keeper = 0, sq_type = 0, b_act = 0;
                                    cli.Read<uint8_t>(ap + ro.sgai_safe_keeper, safe_keeper);
                                    cli.Read<uint8_t>(ap + ro.sgai_squad_type, sq_type);
                                    if (ro.sgai_active != 0) cli.Read<uint8_t>(ap + ro.sgai_active, b_act);
                                    std::string aname = ReadUe4FString(cli, ap + ro.sgai_name, 22);
                                    if (sq_type == 0U || aname.rfind("BP_", 0) == 0 || (b_act == 0U && aname.empty())) continue;
                                    int32_t ai_team = -1;
                                    cli.Read<int32_t>(ap + ro.sgai_team_index, ai_team);
                                    if (eff_tf && ai_team == local_team_idx) continue;
                                    if (eff_tf && gr.char_team_off != 0) {
                                        int32_t ct = -1;
                                        if (cli.Read<int32_t>(ap + gr.char_team_off, ct) && ct == local_team_idx) continue;
                                    }
                                    const bool is_boss = (cm.name.find("Boss") != std::string::npos || safe_keeper != 0U);
                                    const bool is_bot_pmc = !is_boss && (
                                        (sq_type != 1U) || cm.name.find("PMC") != std::string::npos ||
                                        (!aname.empty() && !LooksLikeScavGuardName(aname)));
                                    if (is_boss) { role = ROLE_BOSS; label = "BOSS"; }
                                    else if (is_bot_pmc) { role = ROLE_AI_PMC; label = (cfg.esp_show_ai_names && !aname.empty()) ? aname : "BOT PMC"; }
                                    else { role = ROLE_SCAV; label = "SCAV"; }
                                } else {
                                    uint64_t direct_ps = 0;
                                    if (gr.pawn_player_state_off != 0) {
                                        cli.Read<uint64_t>(ap + gr.pawn_player_state_off, direct_ps);
                                        direct_ps = byte_mem::Client::UntagUserPtr(direct_ps);
                                    }
                                    if (IsValidPtr(direct_ps)) {
                                        int32_t p_team = -1;
                                        cli.Read<int32_t>(direct_ps + ro.sgps_team_index, p_team);
                                        if (eff_tf && p_team == local_team_idx) continue;
                                        uint8_t b_flags = 0;
                                        cli.Read<uint8_t>(direct_ps + ro.ps_bot_flags, b_flags);
                                        const bool is_bot = (b_flags & ro.ps_bot_mask) != 0U;
                                        std::string raw_p = ReadUe4FString(cli, direct_ps + ro.sgps_zone_name, 24);
                                        if (raw_p.empty()) raw_p = ReadUe4FString(cli, direct_ps + ro.ps_player_name, 24);
                                        std::string pname = SanitizeDisplayName(raw_p, is_bot ? "BOT PMC" : "PMC");
                                        if (!is_bot) { role = ROLE_PMC; label = pname.empty() ? "PMC" : pname; }
                                        else { role = ROLE_AI_PMC; label = (cfg.esp_show_ai_names && !pname.empty()) ? pname : "BOT PMC"; }
                                    } else {
                                        if (is_pb || is_ffa_mode) continue;
                                        if (eff_tf && gr.char_team_off != 0) {
                                            int32_t ct = -1;
                                            if (cli.Read<int32_t>(ap + gr.char_team_off, ct) && ct == local_team_idx) continue;
                                        }
                                        uint64_t pmesh = 0;
                                        const uint32_t m_off = (cm.mesh_off != 0) ? cm.mesh_off : gr.char_mesh_off;
                                        if (m_off == 0 || !cli.Read<uint64_t>(ap + m_off, pmesh) || !IsValidPtr(pmesh)) continue;
                                        role = ROLE_PMC;
                                        label = "PMC";
                                    }
                                }

                                if (IsCharacterDeadPerClass(cli, ap, cm, ro, ai_bactive_seen_one)) {
                                    remote_hold_cache.erase(ap);
                                    ws.count_dead_filtered++;
                                    const float ddx = gear_pos.x - ws.local_pos.x, ddy = gear_pos.y - ws.local_pos.y, ddz = gear_pos.z - ws.local_pos.z;
                                    const float ddm = std::sqrt(ddx*ddx + ddy*ddy + ddz*ddz) * 0.01f;
                                    if (PassesLootFilters(cfg, ACTOR_CONTAINER, RARITY_BLUE, LCAT_CORPSES) && ddm <= cfg.loot_max_dist) {
                                        ActorSnap cs{}; cs.actor = ap; cs.kind = ACTOR_CONTAINER; cs.rarity = RARITY_BLUE; cs.category = LCAT_CORPSES; cs.label = "Corpse"; cs.pos = gear_pos; cs.dist_m = ddm;
                                        pending_loot.push_back(PendingLootItem{ std::move(cs), 0ULL, 0ULL });
                                    }
                                    continue;
                                }

                                uint64_t rt = 0;
                                cli.Read<uint64_t>(ap + ro.actor_root_comp, rt);
                                rt = byte_mem::Client::UntagUserPtr(rt);

                                byte_mem::Vec3 pos = gear_pos;
                                byte_mem::Vec3 live_v{}; float live_q[4] = {}; bool has_lq = false, has_lv = false;
                                if (IsValidPtr(rt)) {
                                    byte_mem::Vec3 raw_r154{}, live_mp{};
                                    ReadSceneWorldPos(cli, rt, verified_loc_off, gr, ro, raw_r154);
                                    const uint32_t m_off = (cm.mesh_off != 0) ? cm.mesh_off : gr.char_mesh_off;
                                    if (TryReadLiveMeshWorldPos(cli, ap, rt, m_off, gr, ro, skel, raw_r154, ws.local_pos, live_mp, live_q, &has_lq, &live_v, &has_lv, &decoy_zone)) {
                                        // Only prefer R320 over gear_pos if it agrees within 6m (avoids stale decoy override)
                                        const float dg = std::sqrt((live_mp.x - gear_pos.x)*(live_mp.x - gear_pos.x) +
                                                                   (live_mp.y - gear_pos.y)*(live_mp.y - gear_pos.y) +
                                                                   (live_mp.z - gear_pos.z)*(live_mp.z - gear_pos.z));
                                        if (dg <= 600.0f) pos = live_mp;
                                    }
                                    if (!cm.is_ai_char && fast_catch_targets.size() < 16U) {
                                        bool already_fc = false;
                                        for (const auto& ft : fast_catch_targets) if (ft.pawn == ap) { already_fc = true; break; }
                                        if (!already_fc) {
                                            uint64_t cm_ptr = 0;
                                            if (gr.char_move_comp_off != 0) {
                                                cli.Read<uint64_t>(ap + gr.char_move_comp_off, cm_ptr);
                                                cm_ptr = byte_mem::Client::UntagUserPtr(cm_ptr);
                                            }
                                            fast_catch_targets.insert(fast_catch_targets.begin(), FastCatchTarget{ ap, rt, cm_ptr, raw_r154 });
                                        }
                                    }
                                } else {
                                    ReadLiveVelAndRot(cli, ap, gr, live_q, &has_lq, &live_v, &has_lv);
                                }

                                UpdateRemoteHoldOnLive(remote_hold_cache, ap, pos, live_q, has_lq, &live_v, has_lv, tick_now, true);
                                const float dx = pos.x - ws.local_pos.x, dy = pos.y - ws.local_pos.y, dz = pos.z - ws.local_pos.z;
                                const float dist_m = std::sqrt(dx*dx + dy*dy + dz*dz) * 0.01f;
                                if (dist_m < 0.25f || dist_m > cfg.player_max_dist) continue;

                                all_char_ptrs.insert(ap);
                                char_positions.push_back(pos);
                                if (cfg.esp_hide_ai && role == ROLE_SCAV) continue;

                                ActorSnap es{};
                                es.actor = ap; es.kind = ACTOR_CHARACTER; es.role = role;
                                es.pos_verified = true;
                                es.label = std::move(label); es.pos = pos; es.dist_m = dist_m;
                                if (has_lv) es.vel = live_v;
                                else if (remote_hold_cache.count(ap)) es.vel = remote_hold_cache[ap].vel;

                                if (cfg.esp_enabled && cfg.esp_skeleton && dist_m <= 160.0f && IsValidPtr(rt)) {
                                    ReadCharacterSkeleton(cli, fnames, ap, rt, cm, gr, ro, verified_loc_off, skel, es, has_lq ? live_q : nullptr);
                                    if (cm.corpse_comp_off == 0 && IsConfirmedFlatRagdoll(remote_hold_cache, ap, es)) {
                                        remote_hold_cache.erase(ap);
                                        ws.count_dead_filtered++;
                                        continue;
                                    }
                                    SyncOrApplyHeldSkeleton(remote_hold_cache, ap, false, es, tick_now);
                                }
                                ws.count_chars++;
                                if (role == ROLE_PMC || role == ROLE_AI_PMC) ws.count_pmcs++;
                                ws.entities.push_back(std::move(es));
                            }

                            // Stamp exact character pose capture time BEFORE loot work so 120Hz extrapolation matches true age!
                            ws.snap_tp = std::chrono::steady_clock::now();

                            // 3c. Merge Cold Static Sub-Level Loot (pure RAM — zero syscalls!)
                            if (want_static_loot && ws.has_local_pos) {
                                for (const auto& sl : static_loot_cache) {
                                    if (sl.is_spawn_point && !cfg.loot_show_spawn_spots) continue;
                                    if (!PassesLootFilters(cfg, sl.kind, sl.rarity, sl.category)) continue;
                                    const float dx = sl.pos.x - ws.local_pos.x;
                                    const float dy = sl.pos.y - ws.local_pos.y;
                                    const float dz = sl.pos.z - ws.local_pos.z;
                                    const float dm = std::sqrt(dx*dx + dy*dy + dz*dz) * 0.01f;
                                    if (dm < 0.20f || dm > cfg.loot_max_dist) continue;
                                    ActorSnap as{}; as.actor = sl.actor; as.kind = sl.kind; as.rarity = sl.rarity; as.category = sl.category;
                                    as.loot_prio = sl.is_spawn_point ? 0U : ((sl.rarity == RARITY_GOLD) ? 4U : 3U);
                                    as.label = sl.label; as.pos = sl.pos; as.dist_m = dm;
                                    pending_loot.push_back(PendingLootItem{ std::move(as), 0ULL, 0ULL });
                                }
                            }

                            // Resolve live SGClientDummyInventoryMgr via Quad-Path:
                            //   1) PersistentLevel/SubLevel actor -> 2) Reflected PlayerState -> 3) gworld cache -> 4) Time-sliced GUObjectArray!
                            const uint64_t eff_dm_off = (gr.ps_dummy_mgr_off != 0) ? gr.ps_dummy_mgr_off : ro.sgps_dummy_inv_mgr;
                            if (live_dummy_mgr == 0 && IsValidPtr(local_ps) && eff_dm_off != 0) {
                                uint64_t tmp = 0;
                                if (cli.Read<uint64_t>(local_ps + eff_dm_off, tmp) && IsValidPtr(tmp)) {
                                    live_dummy_mgr = byte_mem::Client::UntagUserPtr(tmp);
                                }
                            }
                            if (IsValidPtr(live_dummy_mgr)) cached_dummy_mgr = live_dummy_mgr;
                            else if (IsValidPtr(cached_dummy_mgr)) live_dummy_mgr = cached_dummy_mgr;
                            if (live_dummy_mgr == 0 && want_ground) {
                                uint64_t found_dm = StepFindDummyMgrInGUObjects(cli, fnames, cached_ue4, ro, dummy_mgr_cache, guobj_dummy_scan, tick_now);
                                if (IsValidPtr(found_dm)) {
                                    live_dummy_mgr = found_dm;
                                    int32_t fic = 0;
                                    Ue4TMapHeader fdm{}, frt{};
                                    cli.Read<int32_t>(found_dm + dummy_mgr_cache.inv_count_off, fic);
                                    cli.Read(found_dm + dummy_mgr_cache.dummy_items_off, fdm);
                                    cli.Read(found_dm + dummy_mgr_cache.rt_to_inv_off, frt);
                                    if (fic > 0 || fdm.num > 0 || frt.num > 0) cached_dummy_mgr = found_dm;
                                }
                            }

                            const uint64_t active_net_ps = IsValidPtr(dummy_net_ps) ? dummy_net_ps : local_ps;

                            // 3d. Read REAL Spawned Ground & Desk Items (throttled to 4 Hz -> cuts 32 MB/s to ~1 MB/s!)
                            if (want_ground && ws.has_local_pos) {
                                const int64_t dummy_age_ms = std::chrono::duration_cast<std::chrono::milliseconds>(tick_now - last_dummy_scan_tp).count();
                                if (dummy_age_ms >= 250 || dump_req) {
                                    last_dummy_scan_tp = tick_now;
                                    cached_dummy_loot.clear();
                                    if (IsValidPtr(live_dummy_mgr)) {
                                        ReadClientDummyInventoryLoot(cli, fnames, live_dummy_mgr, gr, ro, verified_loc_off,
                                                                     ws.local_pos, std::max(cfg.loot_max_dist + 15.0f, 60.0f),
                                                                     dummy_mgr_cache, cached_dummy_loot, ws.local_pawn);
                                    }
                                    if (IsValidPtr(active_net_ps)) {
                                        std::vector<ActorSnap> dummy_items;
                                        ReadDummyNetGroundLoot(cli, active_net_ps, ro, ws.local_pos,
                                                               std::max(cfg.loot_max_dist + 15.0f, 60.0f), dummy_items);
                                        for (auto& di : dummy_items) {
                                            bool covered = false;
                                            for (const auto& ex : cached_dummy_loot) {
                                                const float dx = di.pos.x - ex.pos.x, dy = di.pos.y - ex.pos.y, dz = di.pos.z - ex.pos.z;
                                                if ((dx*dx + dy*dy + dz*dz) < (18.0f * 18.0f)) { covered = true; break; }
                                            }
                                            if (!covered) cached_dummy_loot.push_back(std::move(di));
                                        }
                                    }
                                }
                                for (const auto& ci : cached_dummy_loot) {
                                    if (!PassesLootFilters(cfg, ci.kind, ci.rarity, ci.category)) continue;
                                    const float dx = ci.pos.x - ws.local_pos.x, dy = ci.pos.y - ws.local_pos.y, dz = ci.pos.z - ws.local_pos.z;
                                    const float dm = std::sqrt(dx*dx + dy*dy + dz*dz) * 0.01f;
                                    if (dm < 0.15f || dm > cfg.loot_max_dist) continue;
                                    ActorSnap cp_item = ci;
                                    cp_item.dist_m = dm;
                                    pending_loot.push_back(PendingLootItem{ std::move(cp_item), 0ULL, 0ULL });
                                }
                            } else if (!cached_dummy_loot.empty()) {
                                cached_dummy_loot.clear();
                            }

                            // Filter & sort loot by distance + spatially deduplicate (1.2m) + cap to closest N!
                            clean_loot.clear();
                            // Sky Staging-Box & Holding-Point Cluster Guard:
                            // 1) Detect >=3 characters packed within 4.0m (>35m away) OR 0.5m anywhere (inactive/staging box!)
                            // 2) For any clustered PMC, recover live ground position from worn Dogtag/Weapon (owner_live_pos_map)!
                            // 3) Drop unrecovered sky-cluster phantoms so 6 fake names never pile up in the sky!
                            if (ws.count_chars >= 2) {
                                std::vector<bool> in_cluster(ws.entities.size(), false);
                                for (size_t i = 0; i < ws.entities.size(); ++i) {
                                    if (ws.entities[i].kind != ACTOR_CHARACTER) continue;
                                    // Never touch live R320 / held players fighting near each other (unless 3 stacked <50cm)
                                    const bool unv = !ws.entities[i].pos_verified;
                                    const float rad = (unv && ws.entities[i].dist_m > 50.0f) ? 1000.0f : 50.0f;
                                    const float rad2 = rad * rad;
                                    int cluster = 1;
                                    for (size_t j = 0; j < ws.entities.size(); ++j) {
                                        if (i == j || ws.entities[j].kind != ACTOR_CHARACTER) continue;
                                        if (unv && ws.entities[j].pos_verified) continue;
                                        const float dx = ws.entities[i].pos.x - ws.entities[j].pos.x;
                                        const float dy = ws.entities[i].pos.y - ws.entities[j].pos.y;
                                        const float dz = ws.entities[i].pos.z - ws.entities[j].pos.z;
                                        if ((dx*dx + dy*dy + dz*dz) < rad2) cluster++;
                                    }
                                    const int min_cl = (unv && ws.entities[i].dist_m > 50.0f) ? 2 : 3;
                                    if (cluster >= min_cl) {
                                        in_cluster[i] = true;
                                        if (unv && ws.entities[i].dist_m > 50.0f) decoy_zone.Learn(ws.entities[i].pos);
                                    }
                                }
                                std::vector<ActorSnap> kept_e;
                                kept_e.reserve(ws.entities.size());
                                ws.count_chars = 0; ws.count_pmcs = 0;
                                for (size_t i = 0; i < ws.entities.size(); ++i) {
                                    auto& ent = ws.entities[i];
                                    if (in_cluster[i]) {
                                        // Attempt live ground-position recovery from worn Dogtag / Weapon owned by this pawn!
                                        auto git = owner_live_pos_map.find(ent.actor);
                                        bool recovered = false;
                                        if (git != owner_live_pos_map.end() && ws.has_local_pos) {
                                            const byte_mem::Vec3& gp = git->second.pos;
                                            const float d_old = std::sqrt((gp.x - ent.pos.x)*(gp.x - ent.pos.x) +
                                                                          (gp.y - ent.pos.y)*(gp.y - ent.pos.y) +
                                                                          (gp.z - ent.pos.z)*(gp.z - ent.pos.z));
                                            const float d_loc = std::sqrt((gp.x - ws.local_pos.x)*(gp.x - ws.local_pos.x) +
                                                                          (gp.y - ws.local_pos.y)*(gp.y - ws.local_pos.y) +
                                                                          (gp.z - ws.local_pos.z)*(gp.z - ws.local_pos.z)) * 0.01f;
                                            if (d_old > 450.0f && d_loc >= 0.75f && d_loc <= cfg.player_max_dist) {
                                                ent.pos = gp;
                                                ent.dist_m = d_loc;
                                                ent.bone_seg_count = 0;
                                                ent.has_head_bone = false;
                                                ent.has_foot_bone = false;
                                                recovered = true;
                                            }
                                        }
                                        if (!recovered) continue;
                                    }
                                    if (ent.kind == ACTOR_CHARACTER) {
                                        ws.count_chars++;
                                        if (ent.role == ROLE_PMC || ent.role == ROLE_AI_PMC) ws.count_pmcs++;
                                    }
                                    kept_e.push_back(std::move(ent));
                                }
                                ws.entities.swap(kept_e);
                            }

                            for (auto& pl : pending_loot) {
                                if (pl.attach_owner != 0ULL && (all_char_ptrs.count(pl.attach_owner) || all_weapon_ptrs.count(pl.attach_owner))) continue;
                                if (pl.owner != 0ULL && all_char_ptrs.count(pl.owner)) {
                                    // Allow items YOU just dropped on the floor (>= 0.80m & unattached), block worn gear!
                                    const bool is_local_drop = (ws.local_pawn != 0ULL && pl.owner == ws.local_pawn &&
                                                                pl.attach_owner == 0ULL && pl.snap.dist_m >= 0.80f &&
                                                                pl.snap.kind == ACTOR_LOOT_ITEM);
                                    if (!is_local_drop) continue;
                                }
                                if (pl.snap.label != "Corpse") {
                                    bool on_body = false;
                                    for (const auto& cp : char_positions) {
                                        const float dx = pl.snap.pos.x - cp.x, dy = pl.snap.pos.y - cp.y, dz = pl.snap.pos.z - cp.z;
                                        if ((dx*dx + dy*dy + dz*dz) < (85.0f * 85.0f)) { on_body = true; break; }
                                    }
                                    if (on_body) continue;
                                }
                                clean_loot.push_back(std::move(pl.snap));
                            }
                            // Strict weak ordering: ALL real items/containers (loot_prio > 0) come BEFORE [Spot] markers (0),
                            // then closest distance first, tie-broken by highest loot_prio!
                            std::sort(clean_loot.begin(), clean_loot.end(),
                                      [](const ActorSnap& a, const ActorSnap& b) {
                                          const bool a_spot = (a.loot_prio == 0U);
                                          const bool b_spot = (b.loot_prio == 0U);
                                          if (a_spot != b_spot) return !a_spot;
                                          if (a.dist_m != b.dist_m) return a.dist_m < b.dist_m;
                                          return a.loot_prio > b.loot_prio;
                                      });

                            const size_t max_keep = static_cast<size_t>(std::clamp(static_cast<int>(cfg.loot_max_shown), 4, 48));
                            kept_pos.clear();
                            std::vector<size_t> kept_ent_idx;
                            kept_ent_idx.reserve(max_keep);
                            for (auto& lt : clean_loot) {
                                int hit_k = -1;
                                for (size_t ki = 0; ki < kept_pos.size(); ++ki) {
                                    const auto& kp = kept_pos[ki];
                                    const auto& prev_e = ws.entities[kept_ent_idx[ki]];
                                    const float dx = lt.pos.x - kp.x, dy = lt.pos.y - kp.y, dz = lt.pos.z - kp.z;
                                    const float d2 = dx*dx + dy*dy + dz*dz;
                                    float r2 = 35.0f * 35.0f;
                                    if (lt.loot_prio == 0U) {
                                        r2 = 75.0f * 75.0f;
                                    } else if (lt.kind == ACTOR_LOOT_ITEM && prev_e.kind == ACTOR_LOOT_ITEM) {
                                        // Two DIFFERENT loose items 20-35cm apart (e.g. GPU + Circuit Board) BOTH show!
                                        r2 = (lt.label == prev_e.label) ? (35.0f * 35.0f) : (12.0f * 12.0f);
                                    }
                                    if (d2 < r2) { hit_k = static_cast<int>(ki); break; }
                                }
                                if (hit_k >= 0) {
                                    auto& prev = ws.entities[kept_ent_idx[static_cast<size_t>(hit_k)]];
                                    if (lt.loot_prio > prev.loot_prio) {
                                        if (prev.kind == ACTOR_CONTAINER) ws.count_containers--;
                                        else ws.count_items--;
                                        if (lt.kind == ACTOR_CONTAINER) ws.count_containers++;
                                        else ws.count_items++;
                                        kept_pos[static_cast<size_t>(hit_k)] = lt.pos;
                                        prev = std::move(lt);
                                    }
                                    continue;
                                }
                                if (kept_pos.size() >= max_keep) continue;
                                kept_pos.push_back(lt.pos);
                                kept_ent_idx.push_back(ws.entities.size());
                                if (lt.kind == ACTOR_CONTAINER) ws.count_containers++;
                                else ws.count_items++;
                                ws.entities.push_back(std::move(lt));
                            }

                            if (g_eng.dump_debug_req.exchange(false)) {
                                ws.fast_catch_hits = fast_catch_total_hits;
                                ws.fast_catch_targets = static_cast<int>(fast_catch_targets.size());
                                DumpLiveRaidDebug(cli, fnames, ws, ro, gr, skel, class_meta_cache, active_net_ps, live_dummy_mgr, verified_levels_off, aptrs, static_loot_cache,
                                                  cfg.loot_items, guobj_dummy_scan.dummy_cls_ptr, guobj_dummy_scan.passes_done, guobj_dummy_scan.last_objs_seen, guobj_dummy_scan.non_dummy_cls.size());
                            }
                        }
                    }
                }

                // 4. LATE CAMERA REFRESH right before commit -> eliminates turn/movement lag!
                refresh_cam();
            }
        }

        ws.skel_diag = skel.diag;
        ws.fast_catch_hits = fast_catch_total_hits;
        ws.fast_catch_targets = static_cast<int>(fast_catch_targets.size());
        if (ws.snap_tp.time_since_epoch().count() == 0) ws.snap_tp = std::chrono::steady_clock::now();
        {
            std::lock_guard<std::mutex> lk(g_eng.snap_mtx);
            // Anti-flicker guard: if Actors read transiently failed on 1 tick during an ACE sweep while in-raid,
            // keep the previous entities for up to 150ms instead of flashing every player OFF for a frame!
            const auto prev_age_ms = std::chrono::duration_cast<std::chrono::milliseconds>(loop_start - g_eng.snap.snap_tp).count();
            if (want_any_read && cached_gworld != 0 && ws.gworld == cached_gworld &&
                ws.entities.empty() && !g_eng.snap.entities.empty() &&
                g_eng.snap.gworld == cached_gworld && prev_age_ms >= 0 && prev_age_ms <= 150) {
                ws.entities         = std::move(g_eng.snap.entities);
                ws.count_chars      = g_eng.snap.count_chars;
                ws.count_pmcs       = g_eng.snap.count_pmcs;
                ws.count_containers = g_eng.snap.count_containers;
                ws.count_items      = g_eng.snap.count_items;
                ws.snap_tp          = g_eng.snap.snap_tp;
            }
            g_eng.snap = std::move(ws);
        }

        const int target_ms = (cached_pid <= 0 || cached_gworld == 0) ? 100 : (want_chars ? 10 : 20);
        const auto wake_tp = loop_start + std::chrono::milliseconds(target_ms);
        bool fast_wake_new = false;
        if (want_chars && cached_pid > 0 && cached_gworld != 0 && !fast_catch_targets.empty()) {
            // 0.8ms batched Root+0x310 + CharMove+0xF4 Velocity catcher (~800Hz enemy polling, >=4 slices/tick):
            // Catches ACE's 1-3ms un-wiped window on every 60FPS frame AND continuously steps held enemies!
            byte_mem::Vec3 cur_lpos{};
            { std::lock_guard<std::mutex> lk(g_eng.snap_mtx); cur_lpos = g_eng.snap.local_pos; }
            int slices = 0;
            while (g_eng.running.load(std::memory_order_relaxed) && slices < 7) {
                const auto sub_now = std::chrono::steady_clock::now();
                if (slices >= 3 && sub_now + std::chrono::microseconds(1200) >= wake_tp) break;
                std::this_thread::sleep_for(std::chrono::microseconds(1200));
                ++slices;
                const auto catch_now = std::chrono::steady_clock::now();
                bool new_caught = false;
                const int hits = FastCatchRemoteR320Batch(
                    cli, fast_catch_targets, ro.mesh_comp_to_world, gr.move_vel_off, gr.actor_rep_move_off,
                    cur_lpos, cfg.player_max_dist, remote_hold_cache, decoy_zone, catch_now, new_caught);
                fast_catch_total_hits += static_cast<uint64_t>(hits);
                if (new_caught) { fast_wake_new = true; break; }
            }
        }
        if (!fast_wake_new && std::chrono::steady_clock::now() < wake_tp) {
            std::this_thread::sleep_until(wake_tp);
        }
    }
}

// =========================================================================
// StudioUI Helpers (Exact LUV / EUN Aesthetic)
// =========================================================================
static inline ImFont* SafeBodyFont() { return g_eng.body_font ? g_eng.body_font : ImGui::GetFont(); }
static inline ImFont* SafeTitleFont() { return g_eng.title_font ? g_eng.title_font : SafeBodyFont(); }

static inline ImVec2 CalcFontSz(const char* text, float px, bool heading = false) {
    ImFont* f = heading ? SafeTitleFont() : SafeBodyFont();
    return f ? f->CalcTextSizeA(px, FLT_MAX, 0.0f, text) : ImGui::CalcTextSize(text);
}

static inline void DrawUiText(ImDrawList* d, ImVec2 pos, float px, ImU32 col, const char* text, bool heading = false) {
    ImFont* f = heading ? SafeTitleFont() : SafeBodyFont();
    d->AddText(f, px, pos, col, text);
}

static inline ImU32 WithAlphaU32(ImU32 col, float a) {
    const uint32_t ua = static_cast<uint32_t>(std::clamp(static_cast<int>(std::lround(a * 255.0f)), 0, 255));
    return (col & 0x00FFFFFFu) | (ua << 24);
}

static inline ImU32 ThemeAccentCol(int theme_id) {
    switch (std::clamp(theme_id, 0, THEME_COUNT - 1)) {
        case THEME_FRIEREN_DAWN:    return IM_COL32(184, 148, 255, 255);
        case THEME_FRIEREN_SKY:     return IM_COL32(62, 158, 255, 255);
        case THEME_FRIEREN_NIGHT:   return IM_COL32(229, 9, 20, 255);
        case THEME_CHRONICLE_AMBER: return IM_COL32(242, 164, 56, 255);
        case THEME_WINTER_SNOW:     return IM_COL32(72, 204, 238, 255);
        case THEME_EMERALD_GLADE:   return IM_COL32(64, 214, 146, 255);
        case THEME_WHITE_SKY:       return IM_COL32(59, 130, 246, 255);
        case THEME_SAKURA:          return IM_COL32(244, 102, 164, 255);
        default:                    return IM_COL32(184, 148, 255, 255);
    }
}

static inline bool IsDarkStudioTheme(int theme_id) { return theme_id != THEME_WHITE_SKY; }

static inline void DrawStudioRect(ImDrawList* d, ImVec2 p0, ImVec2 p1, float r,
                                  ImU32 fill, ImU32 border, float border_th,
                                  bool dark, float ui_alpha, bool shadow = false) {
    if (shadow) {
        const ImU32 sh = WithAlphaU32(dark ? IM_COL32(0, 0, 0, 255) : IM_COL32(20, 24, 38, 255),
                                      (dark ? 0.34f : 0.14f) * ui_alpha);
        d->AddRectFilled(ImVec2(p0.x, p0.y + 3.0f), ImVec2(p1.x, p1.y + 5.0f), sh, r + 1.0f);
    }
    if ((fill >> 24) > 0) d->AddRectFilled(p0, p1, fill, r);
    if ((border >> 24) > 0 && border_th > 0.05f) d->AddRect(p0, p1, border, r, 0, border_th);
}

// =========================================================================
// Arena Breakout UE4 ESP Renderer (100% Read-Only)
// =========================================================================
struct OffscreenCand {
    float dx = 0.0f, dy = 0.0f, dist_m = 0.0f;
    ImU32 col = 0;
};

static void DrawOffscreenArrow(ImDrawList* draw, float sw, float sh, float uiScale,
                               float dx, float dy, float dist_m, ImU32 col) {
    const float len = std::hypot(dx, dy);
    if (!std::isfinite(len) || len < 1e-4f) return;
    const float ux = dx / len, uy = dy / len;
    const float px = -uy, py = ux;
    const float minD = std::min(sw, sh);
    const float rx = std::min(minD * 0.34f, sw * 0.40f);
    const float ry = std::min(minD * 0.31f, sh * 0.38f);
    const float cx = sw * 0.5f + ux * rx;
    const float cy = sh * 0.5f + uy * ry;
    const float tipL = 15.0f * uiScale, wingB = 8.0f * uiScale, wingW = 8.2f * uiScale, notchB = 2.8f * uiScale;
    const ImVec2 tip(cx + ux * tipL, cy + uy * tipL);
    const ImVec2 lft(cx - ux * wingB + px * wingW, cy - uy * wingB + py * wingW);
    const ImVec2 rgt(cx - ux * wingB - px * wingW, cy - uy * wingB - py * wingW);
    const ImVec2 ntc(cx - ux * notchB, cy - uy * notchB);
    ImVec2 poly[4] = { tip, lft, ntc, rgt };
    draw->AddTriangleFilled(tip, lft, ntc, col);
    draw->AddTriangleFilled(tip, ntc, rgt, col);
    draw->AddPolyline(poly, 4, IM_COL32(8, 10, 14, 235), ImDrawFlags_Closed, 1.5f * uiScale);
    if (dist_m <= 140.0f) {
        char db[12];
        std::snprintf(db, sizeof(db), "%.0fm", dist_m);
        const ImVec2 ts = CalcFontSz(db, 13.5f * uiScale, true);
        const float tx = cx - ux * (wingB + 13.0f * uiScale) - ts.x * 0.5f;
        const float ty = cy - uy * (wingB + 13.0f * uiScale) - ts.y * 0.5f;
        DrawUiText(draw, ImVec2(tx + 1.0f, ty + 1.0f), 13.5f * uiScale, IM_COL32(0, 0, 0, 215), db, true);
        DrawUiText(draw, ImVec2(tx, ty), 13.5f * uiScale, IM_COL32(252, 254, 255, 250), db, true);
    }
}

static void RenderArenaBreakoutEsp(const WorldSnapshot& ws, const OverlayConfig& cfg, float sw, float sh) {
    ImDrawList* draw = ImGui::GetBackgroundDrawList();
    const float uiScale = std::clamp(sh / 1080.0f, 0.90f, 1.35f);
    const float boxThick = 1.5f * uiScale;

    if (cfg.esp_enabled && cfg.crosshair_fov && cfg.fov_radius > 1.0f) {
        const ImVec2 c(sw * 0.5f, sh * 0.5f);
        const ImU32 fc = IM_COL32(225, 255, 255, 125);
        draw->AddCircle(c, cfg.fov_radius, fc, 40, 1.5f);
        if (cfg.crosshair_type == 1) {
            const float s = cfg.fov_radius * 0.7071f;
            draw->AddLine(ImVec2(c.x - s, c.y), ImVec2(c.x + s, c.y), fc, 1.5f);
            draw->AddLine(ImVec2(c.x, c.y - s), ImVec2(c.x, c.y + s), fc, 1.5f);
        } else if (cfg.crosshair_type == 2) {
            const float s = cfg.fov_radius * 0.7071f;
            draw->AddLine(ImVec2(c.x - s, c.y - s), ImVec2(c.x + s, c.y + s), fc, 1.5f);
            draw->AddLine(ImVec2(c.x + s, c.y - s), ImVec2(c.x - s, c.y + s), fc, 1.5f);
        }
    }

    OffscreenCand offCands[32];
    int offCount = 0;

    bool hasThreat = false;
    float closestThreatM = FLT_MAX;
    std::string threatName;
    const char* threatDir = "NEAR";
    int threatCount = 0;

    if (ws.cam.valid) {
        const ImU32 colItem      = IM_COL32(66, 224, 178, 255);
        const ImU32 colThrow     = IM_COL32(255, 52, 68, 255);
        auto role_col = [](ActorRole r) -> ImU32 {
            switch (r) {
                case ROLE_PMC:    return IM_COL32(255, 68, 84, 255);  // Real PMC = Crimson Red
                case ROLE_BOSS:   return IM_COL32(255, 198, 56, 255); // Boss = Gold
                case ROLE_AI_PMC: return IM_COL32(255, 152, 64, 255); // AI PMC Bot = Orange
                default:          return IM_COL32(78, 206, 255, 255); // Guard / Scav = Cyan
            }
        };

        struct LootPillRect { float x0, y0, x1, y1; };
        LootPillRect placedLoot[48]{};
        int placedLootCount = 0;
        for (const auto& e : ws.entities) {
            if (e.kind == ACTOR_CHARACTER) {
                const ImU32 colChar = e.still_stale
                    ? WithAlphaU32(role_col(e.role), 0.55f)
                    : (e.occluded_hold ? WithAlphaU32(role_col(e.role), 0.72f) : role_col(e.role));
                if (cfg.esp_threat_warn && ws.has_local_pos && e.dist_m <= cfg.threat_dist_m) {
                    ++threatCount;
                    if (e.dist_m < closestThreatM) {
                        closestThreatM = e.dist_m;
                        threatName = e.label;
                        hasThreat = true;
                        const float dx = e.pos.x - ws.cam.loc.x;
                        const float dy = e.pos.y - ws.cam.loc.y;
                        const float fwdDot   = dx * ws.cam.fwd.x   + dy * ws.cam.fwd.y;
                        const float rightDot = dx * ws.cam.right.x + dy * ws.cam.right.y;
                        if (std::fabs(fwdDot) >= std::fabs(rightDot)) threatDir = (fwdDot >= 0.0f) ? "FRONT" : "BEHIND";
                        else threatDir = (rightDot >= 0.0f) ? "RIGHT" : "LEFT";
                    }
                }
                if (!cfg.esp_enabled) continue;

                // Use exact live Head/Foot bones when Skeleton is calibrated; fall back to capsule ±88 cm
                const byte_mem::Vec3 headW = e.has_head_bone
                    ? byte_mem::Vec3{ e.head_pos.x, e.head_pos.y, e.head_pos.z + 18.0f }
                    : byte_mem::Vec3{ e.pos.x, e.pos.y, e.pos.z + 88.0f };
                const byte_mem::Vec3 feetW = e.has_foot_bone
                    ? byte_mem::Vec3{ e.foot_pos.x, e.foot_pos.y, e.foot_pos.z - 6.0f }
                    : byte_mem::Vec3{ e.pos.x, e.pos.y, e.pos.z - 88.0f };
                float hx = 0, hy = 0, hd = 0, fx = 0, fy = 0, fd = 0, cxp = 0, cyp = 0, cd = 0;
                const bool h_ok = ProjectUE4(ws.cam, headW, sw, sh, hx, hy, hd, cfg.w2s_aspect_mode);
                const bool f_ok = ProjectUE4(ws.cam, feetW, sw, sh, fx, fy, fd, cfg.w2s_aspect_mode);
                const bool c_ok = ProjectUE4(ws.cam, e.pos, sw, sh, cxp, cyp, cd, cfg.w2s_aspect_mode);
                // Project skeleton segments FIRST so close-range enemies stay visible even when feet clip behind near-plane!
                ImVec2 segA[kMaxSkelSegs]{}, segB[kMaxSkelSegs]{};
                int drawnSegs = 0;
                float minSX = FLT_MAX, maxSX = -FLT_MAX, minSY = FLT_MAX, maxSY = -FLT_MAX;
                if (e.bone_seg_count > 0) {
                    for (int bi = 0; bi < e.bone_seg_count; ++bi) {
                        float ax = 0, ay = 0, ad = 0, bx = 0, by = 0, bd = 0;
                        if (ProjectUE4(ws.cam, e.bone_segs[bi].a, sw, sh, ax, ay, ad, cfg.w2s_aspect_mode) &&
                            ProjectUE4(ws.cam, e.bone_segs[bi].b, sw, sh, bx, by, bd, cfg.w2s_aspect_mode) &&
                            ad >= 8.0f && bd >= 8.0f) {
                            segA[drawnSegs] = ImVec2(ax, ay);
                            segB[drawnSegs] = ImVec2(bx, by);
                            drawnSegs++;
                            minSX = std::min({ minSX, ax, bx }); maxSX = std::max({ maxSX, ax, bx });
                            minSY = std::min({ minSY, ay, by }); maxSY = std::max({ maxSY, ay, by });
                        }
                    }
                }

                const bool any_ok = (drawnSegs >= 2) || (h_ok && hd >= 8.0f) || (c_ok && cd >= 8.0f);

                float bH = 0.0f, bW = 0.0f, x = 0.0f, y = 0.0f;
                if (drawnSegs >= 2) {
                    // Tight skeleton-wrapped 2D bounds (hugs standing, crouching, leaning, AND point-blank enemies!)
                    const float topY = (h_ok && hd >= 8.0f) ? std::min(minSY, hy) : minSY;
                    const float botY = (f_ok && fd >= 8.0f) ? std::max(maxSY, fy) : maxSY;
                    bH = std::clamp(botY - topY, 16.0f, sh * 0.94f);
                    const float padX = std::max(4.0f, bH * 0.09f);
                    const float rawW = (maxSX - minSX) + padX * 2.0f;
                    bW = std::clamp(std::max(rawW, bH * 0.34f), 10.0f, sw * 0.65f);
                    x  = (minSX + maxSX) * 0.5f - bW * 0.5f;
                    y  = topY;
                } else if (h_ok && f_ok && hd >= 8.0f && fd >= 8.0f) {
                    bH = std::clamp(std::fabs(fy - hy), 14.0f, sh * 0.94f);
                    bW = std::clamp(bH * 0.48f, 8.0f, sw * 0.65f);
                    x  = (hx + fx) * 0.5f - bW * 0.5f;
                    y  = std::min(hy, fy);
                } else if (c_ok && cd >= 8.0f) {
                    const float tan_hf = std::tan(std::clamp(ws.cam.fov, 2.0f, 140.0f) * 0.5f * kDeg2Rad);
                    const bool use_yfov = (cfg.w2s_aspect_mode == 2) ||
                        (cfg.w2s_aspect_mode == 0 && (sw / std::max(1.0f, sh)) > 1.85f);
                    const float focal = (use_yfov ? (sh * 0.5f * (16.0f / 9.0f)) : (sw * 0.5f)) / std::max(0.01f, tan_hf);
                    bH = std::clamp((176.0f * focal) / cd, 14.0f, sh * 0.94f);
                    bW = std::clamp(bH * 0.48f, 8.0f, sw * 0.65f);
                    x  = cxp - bW * 0.5f;
                    y  = cyp - bH * 0.5f;
                } else if (h_ok && hd >= 8.0f) {
                    const float tan_hf = std::tan(std::clamp(ws.cam.fov, 2.0f, 140.0f) * 0.5f * kDeg2Rad);
                    const bool use_yfov = (cfg.w2s_aspect_mode == 2) ||
                        (cfg.w2s_aspect_mode == 0 && (sw / std::max(1.0f, sh)) > 1.85f);
                    const float focal = (use_yfov ? (sh * 0.5f * (16.0f / 9.0f)) : (sw * 0.5f)) / std::max(0.01f, tan_hf);
                    bH = std::clamp((176.0f * focal) / hd, 14.0f, sh * 0.94f);
                    bW = std::clamp(bH * 0.48f, 8.0f, sw * 0.65f);
                    x  = hx - bW * 0.5f;
                    y  = hy;
                }

                const float boxCenterX = x + bW * 0.5f;
                const bool onScreen = any_ok && (x + bW >= 4.0f) && (x <= sw - 4.0f) && (y + bH >= 4.0f) && (y <= sh - 4.0f);
                if (cfg.esp_alert && !onScreen && e.dist_m <= 160.0f && offCount < 32) {
                    const float dx = e.pos.x - ws.cam.loc.x;
                    const float dy = e.pos.y - ws.cam.loc.y;
                    const float dz = e.pos.z - ws.cam.loc.z;
                    const float rx = dx * ws.cam.right.x + dy * ws.cam.right.y + dz * ws.cam.right.z;
                    const float rz = dx * ws.cam.fwd.x   + dy * ws.cam.fwd.y   + dz * ws.cam.fwd.z;
                    offCands[offCount++] = { rx, -rz, e.dist_m, colChar };
                }
                if (!any_ok || !onScreen) continue;

                if (cfg.esp_line) {
                    ImVec2 start(sw * 0.5f, cfg.esp_line_target == 0 ? (74.0f * uiScale) : (cfg.esp_line_target == 1 ? (sh * 0.5f) : sh));
                    draw->AddLine(start, ImVec2(boxCenterX, y), WithAlphaU32(colChar, 0.50f), 1.2f * uiScale);
                }
                if (cfg.esp_filled_box) {
                    draw->AddRectFilledMultiColor(ImVec2(x, y), ImVec2(x + bW, y + bH),
                                                  WithAlphaU32(colChar, 0.18f), WithAlphaU32(colChar, 0.18f),
                                                  WithAlphaU32(colChar, 0.04f), WithAlphaU32(colChar, 0.04f));
                }
                if (cfg.esp_skeleton && drawnSegs > 0) {
                    const float sth = std::clamp(cfg.skel_thick * uiScale, 1.1f, 3.6f);
                    const ImU32 bcol = WithAlphaU32(colChar, 0.95f);
                    for (int bi = 0; bi < drawnSegs; ++bi) {
                        draw->AddLine(segA[bi], segB[bi], IM_COL32(0, 0, 0, 165), sth + 1.2f);
                        draw->AddLine(segA[bi], segB[bi], bcol, sth);
                    }
                    if (e.has_head_bone) {
                        float hbx = 0, hby = 0, hbd = 0;
                        if (ProjectUE4(ws.cam, e.head_pos, sw, sh, hbx, hby, hbd, cfg.w2s_aspect_mode) && hbd >= 8.0f) {
                            draw->AddCircle(ImVec2(hbx, hby), std::clamp(bH * 0.075f, 2.8f, 6.5f * uiScale), bcol, 14, sth);
                        }
                    }
                }
                if (cfg.esp_box) {
                    const ImU32 shC = IM_COL32(0, 0, 0, 185);
                    bool drew_3d = false;
                    if (cfg.esp_box_style == 2) {
                        // Real 8-corner world-space 3D wireframe bounding box
                        const float halfXY = 34.0f;
                        const float zBot = feetW.z, zTop = headW.z;
                        const byte_mem::Vec3 wc[8] = {
                            { e.pos.x - halfXY, e.pos.y - halfXY, zBot },
                            { e.pos.x + halfXY, e.pos.y - halfXY, zBot },
                            { e.pos.x + halfXY, e.pos.y + halfXY, zBot },
                            { e.pos.x - halfXY, e.pos.y + halfXY, zBot },
                            { e.pos.x - halfXY, e.pos.y - halfXY, zTop },
                            { e.pos.x + halfXY, e.pos.y - halfXY, zTop },
                            { e.pos.x + halfXY, e.pos.y + halfXY, zTop },
                            { e.pos.x - halfXY, e.pos.y + halfXY, zTop }
                        };
                        ImVec2 sc2[8]{};
                        bool all_ok = true;
                        for (int ci = 0; ci < 8; ++ci) {
                            float px2 = 0, py2 = 0, pd2 = 0;
                            if (!ProjectUE4(ws.cam, wc[ci], sw, sh, px2, py2, pd2, cfg.w2s_aspect_mode) || pd2 < 20.0f) {
                                all_ok = false; break;
                            }
                            sc2[ci] = ImVec2(px2, py2);
                        }
                        if (all_ok) {
                            static const int kEdges[12][2] = {
                                {0,1},{1,2},{2,3},{3,0}, {4,5},{5,6},{6,7},{7,4}, {0,4},{1,5},{2,6},{3,7}
                            };
                            for (int ei = 0; ei < 12; ++ei) {
                                draw->AddLine(sc2[kEdges[ei][0]], sc2[kEdges[ei][1]], shC, boxThick + 1.0f);
                                draw->AddLine(sc2[kEdges[ei][0]], sc2[kEdges[ei][1]], colChar, boxThick);
                            }
                            drew_3d = true;
                        }
                    }
                    if (!drew_3d && cfg.esp_box_style == 1) {
                        // Clean Full 2D Box with crisp shadow
                        draw->AddRect(ImVec2(x - 1.0f, y - 1.0f), ImVec2(x + bW + 1.0f, y + bH + 1.0f), shC, 2.0f, 0, boxThick + 1.2f);
                        draw->AddRect(ImVec2(x, y), ImVec2(x + bW, y + bH), colChar, 2.0f, 0, boxThick);
                    } else if (!drew_3d) {
                        // Crisp Corner Bracket Box
                        const float lW = std::max(4.0f, bW * 0.24f);
                        const float lH = std::max(4.0f, bH * 0.19f);
                        const ImVec2 cs[8][2] = {
                            { ImVec2(x, y), ImVec2(x + lW, y) }, { ImVec2(x, y), ImVec2(x, y + lH) },
                            { ImVec2(x + bW, y), ImVec2(x + bW - lW, y) }, { ImVec2(x + bW, y), ImVec2(x + bW, y + lH) },
                            { ImVec2(x, y + bH), ImVec2(x + lW, y + bH) }, { ImVec2(x, y + bH), ImVec2(x, y + bH - lH) },
                            { ImVec2(x + bW, y + bH), ImVec2(x + bW - lW, y + bH) }, { ImVec2(x + bW, y + bH), ImVec2(x + bW, y + bH - lH) }
                        };
                        for (int k = 0; k < 8; ++k) {
                            draw->AddLine(cs[k][0], cs[k][1], shC, boxThick + 1.1f);
                            draw->AddLine(cs[k][0], cs[k][1], colChar, boxThick);
                        }
                    }
                }
                if (cfg.esp_name || cfg.esp_distance) {
                    char buf[64];
                    const char* state_sfx = e.still_stale ? " [STILL]" : (e.occluded_hold ? "~" : "");
                    if (cfg.esp_name && cfg.esp_distance) std::snprintf(buf, sizeof(buf), "%s%s %.0fm", e.label.c_str(), state_sfx, e.dist_m);
                    else if (cfg.esp_name) std::snprintf(buf, sizeof(buf), "%s%s", e.label.c_str(), state_sfx);
                    else std::snprintf(buf, sizeof(buf), "%.0fm%s", e.dist_m, state_sfx);
                    const float px = 13.0f * uiScale;
                    const ImVec2 ts = CalcFontSz(buf, px, true);
                    const float pw = ts.x + 10.0f * uiScale;
                    const float ph = ts.y + 4.0f * uiScale;
                    const float bx = boxCenterX - pw * 0.5f;
                    const float by = y - ph - 4.0f * uiScale;
                    draw->AddRectFilled(ImVec2(bx, by), ImVec2(bx + pw, by + ph), IM_COL32(10, 12, 18, 195), 4.0f * uiScale);
                    draw->AddRect(ImVec2(bx, by), ImVec2(bx + pw, by + ph), WithAlphaU32(colChar, 0.72f), 4.0f * uiScale, 0, 1.0f);
                    DrawUiText(draw, ImVec2(bx + 5.0f * uiScale, by + 2.0f * uiScale), px, IM_COL32(250, 252, 255, 255), buf, true);
                }
            } else {
                // Collect visible Containers / Loot Items / Throwables for 2D anti-overlap pill rendering
                if (e.kind == ACTOR_CONTAINER && !cfg.loot_containers) continue;
                if (e.kind == ACTOR_LOOT_ITEM && !cfg.loot_items) continue;
                if (e.kind == ACTOR_THROWABLE && !cfg.loot_throwables) continue;

                // Auto-hide non-grenade loot while ADS (FOV < 68 deg) so scoped gunfights stay 100% clear
                if (e.kind != ACTOR_THROWABLE && cfg.loot_hide_ads && ws.cam.fov < 73.0f) continue;

                float sx = 0, sy = 0, dep = 0;
                if (!ProjectUE4(ws.cam, e.pos, sw, sh, sx, sy, dep, cfg.w2s_aspect_mode)) continue;
                if (sx < -30.0f || sx > sw + 30.0f || sy < -30.0f || sy > sh + 30.0f) continue;

                ImU32 baseCol = colItem;
                if (e.kind == ACTOR_THROWABLE) {
                    baseCol = colThrow;
                } else {
                    switch (e.rarity) {
                        case RARITY_GOLD:   baseCol = IM_COL32(255, 204, 58, 255); break;  // Gold / High-Value
                        case RARITY_PURPLE: baseCol = IM_COL32(214, 146, 255, 255); break; // Bright Purple / Rare
                        case RARITY_BLUE:   baseCol = IM_COL32(106, 218, 255, 255); break; // Bright Cyan-Blue / Utility
                        default:            baseCol = IM_COL32(226, 232, 242, 255); break; // Crisp White / Common
                    }
                }

                char lbuf[48];
                if (e.kind == ACTOR_THROWABLE) std::snprintf(lbuf, sizeof(lbuf), "! %s %.0fm !", e.label.c_str(), e.dist_m);
                else std::snprintf(lbuf, sizeof(lbuf), "%s %.0fm", e.label.c_str(), e.dist_m);

                const bool isGoldOrDanger = (e.kind == ACTOR_THROWABLE) || (e.rarity == RARITY_GOLD);
                const float basePx = std::clamp(cfg.loot_text_size, 11.0f, 20.0f);
                const float lpx = (isGoldOrDanger ? (basePx + 1.0f) : basePx) * uiScale;
                const ImVec2 ts = CalcFontSz(lbuf, lpx, true);
                const float pw = ts.x + 14.0f * uiScale;
                const float ph = ts.y + 6.0f * uiScale;

                // Track placed pill rects in this frame and nudge upward if colliding -> ZERO overlapping mush!
                if (placedLootCount < 48) {
                    float bx = std::clamp(sx - pw * 0.5f, 4.0f, std::max(4.0f, sw - pw - 4.0f));
                    float by = std::clamp(sy - ph - 5.0f * uiScale, 4.0f, std::max(4.0f, sh - ph - 4.0f));
                    for (int pass = 0; pass < 4; ++pass) {
                        bool hit = false;
                        for (int pi = 0; pi < placedLootCount; ++pi) {
                            const auto& r = placedLoot[pi];
                            if (bx < r.x1 + 3.0f && (bx + pw) > r.x0 - 3.0f &&
                                by < r.y1 + 2.0f && (by + ph) > r.y0 - 2.0f) {
                                by = r.y0 - ph - 3.0f;
                                hit = true;
                            }
                        }
                        if (!hit) break;
                    }
                    by = std::clamp(by, 4.0f, std::max(4.0f, sh - ph - 4.0f));
                    placedLoot[placedLootCount++] = { bx, by, bx + pw, by + ph };

                    // Anchor dot at exact world position + dark crisp pill with rarity color bar & bold text!
                    draw->AddCircleFilled(ImVec2(sx, sy), 2.8f * uiScale, baseCol, 10);
                    draw->AddCircle(ImVec2(sx, sy), 2.8f * uiScale, IM_COL32(0, 0, 0, 220), 10, 1.0f);
                    draw->AddRectFilled(ImVec2(bx, by), ImVec2(bx + pw, by + ph),
                                        IM_COL32(8, 11, 17, isGoldOrDanger ? 232 : 214), 4.5f * uiScale);
                    draw->AddRect(ImVec2(bx, by), ImVec2(bx + pw, by + ph),
                                  WithAlphaU32(baseCol, isGoldOrDanger ? 0.95f : 0.78f), 4.5f * uiScale, 0,
                                  isGoldOrDanger ? 1.35f : 1.0f);
                    // Crisp dark text shadow + bright rarity-tinted text (100% legible on any background!)
                    const float tx = bx + 7.0f * uiScale;
                    const float ty = by + 3.0f * uiScale;
                    DrawUiText(draw, ImVec2(tx + 1.0f, ty + 1.0f), lpx, IM_COL32(0, 0, 0, 225), lbuf, true);
                    DrawUiText(draw, ImVec2(tx, ty), lpx, baseCol, lbuf, true);
                }
            }
        }
    }

    if (cfg.esp_enabled && cfg.esp_alert && offCount > 0) {
        constexpr int kMaxA = 6;
        if (offCount > kMaxA) {
            std::partial_sort(offCands, offCands + kMaxA, offCands + offCount,
                              [](const OffscreenCand& a, const OffscreenCand& b) { return a.dist_m < b.dist_m; });
            offCount = kMaxA;
        }
        for (int i = 0; i < offCount; ++i) {
            DrawOffscreenArrow(draw, sw, sh, uiScale, offCands[i].dx, offCands[i].dy, offCands[i].dist_m, offCands[i].col);
        }
    }

    if (cfg.esp_threat_warn && hasThreat) {
        const bool behind = (std::strcmp(threatDir, "BEHIND") == 0);
        const ImU32 wc = behind ? IM_COL32(255, 62, 78, 245) : IM_COL32(255, 174, 52, 245);
        char wb[96];
        std::snprintf(wb, sizeof(wb), "THREAT (%d) : %s %.0fm [%s]", threatCount, threatName.c_str(), closestThreatM, threatDir);
        const float wpx = 15.5f * uiScale;
        const ImVec2 ws2 = CalcFontSz(wb, wpx, true);
        const float wpW = ws2.x + 26.0f * uiScale, wpH = 32.0f * uiScale;
        const float wx0 = (sw - wpW) * 0.5f, wy0 = (cfg.esp_count ? 122.0f : 74.0f) * uiScale;
        draw->AddRectFilled(ImVec2(wx0, wy0), ImVec2(wx0 + wpW, wy0 + wpH), IM_COL32(24, 10, 14, 232), wpH * 0.5f);
        draw->AddRect(ImVec2(wx0, wy0), ImVec2(wx0 + wpW, wy0 + wpH), wc, wpH * 0.5f, 0, 1.5f);
        DrawUiText(draw, ImVec2(wx0 + 13.0f * uiScale, wy0 + (wpH - ws2.y) * 0.5f), wpx, wc, wb, true);
    }

    if (!cfg.menu_open && (cfg.esp_enabled || cfg.loot_containers || cfg.loot_items) && cfg.esp_count && ws.gworld != 0) {
        char pT[16], lT[16];
        std::snprintf(pT, sizeof(pT), "%d", ws.count_chars);
        std::snprintf(lT, sizeof(lT), "%d", ws.count_containers + ws.count_items);
        const float numPx = 22.0f * uiScale, lblPx = 14.0f * uiScale;
        const ImVec2 pSz = CalcFontSz(pT, numPx, true), lSz = CalcFontSz(lT, numPx, true);
        const ImVec2 plL = CalcFontSz("HOSTILE", lblPx, true), ltL = CalcFontSz("LOOT", lblPx, true);
        const float pillH = 38.0f * uiScale, padX = 16.0f * uiScale, dotAdv = 14.0f * uiScale, gap = 7.0f * uiScale, mid = 22.0f * uiScale;
        const float pillW = padX * 2.0f + dotAdv + plL.x + gap + pSz.x + mid + dotAdv + ltL.x + gap + lSz.x;
        const float px = (sw - pillW) * 0.5f, py = 74.0f * uiScale;
        draw->AddRectFilled(ImVec2(px, py), ImVec2(px + pillW, py + pillH), IM_COL32(12, 14, 20, 226), pillH * 0.5f);
        draw->AddRect(ImVec2(px, py), ImVec2(px + pillW, py + pillH), IM_COL32(255, 255, 255, 72), pillH * 0.5f, 0, 1.25f);
        float cx = px + padX;
        const float cy = py + pillH * 0.5f;
        draw->AddCircleFilled(ImVec2(cx + 4.5f * uiScale, cy), 4.5f * uiScale, IM_COL32(255, 86, 98, 255), 14);
        cx += dotAdv;
        DrawUiText(draw, ImVec2(cx, cy - plL.y * 0.5f), lblPx, IM_COL32(196, 204, 218, 240), "HOSTILE", true);
        cx += plL.x + gap;
        DrawUiText(draw, ImVec2(cx, cy - pSz.y * 0.5f), numPx, IM_COL32(255, 255, 255, 255), pT, true);
        cx += pSz.x + mid * 0.5f;
        draw->AddLine(ImVec2(cx, py + 8.0f * uiScale), ImVec2(cx, py + pillH - 8.0f * uiScale), IM_COL32(255, 255, 255, 58), 1.2f);
        cx += mid * 0.5f;
        draw->AddCircleFilled(ImVec2(cx + 4.5f * uiScale, cy), 4.5f * uiScale, IM_COL32(246, 184, 58, 255), 14);
        cx += dotAdv;
        DrawUiText(draw, ImVec2(cx, cy - ltL.y * 0.5f), lblPx, IM_COL32(196, 204, 218, 240), "LOOT", true);
        cx += ltL.x + gap;
        DrawUiText(draw, ImVec2(cx, cy - lSz.y * 0.5f), numPx, IM_COL32(255, 255, 255, 255), lT, true);
    }
}

// =========================================================================
// Draggable Circular 2D Mini-Radar (UE4 XY Plane + Elevation Chevrons)
// =========================================================================
static void RenderRadar2D(const WorldSnapshot& ws, const OverlayConfig& cfg, float sw, float sh) {
    if (!cfg.radar_enabled) return;
    if (!ws.has_local_pos && !cfg.menu_open) return;

    const float radD = std::clamp(cfg.radar_size, 130.0f, 300.0f);
    const float radRange = std::clamp(cfg.radar_range, 40.0f, 350.0f);
    const float footerH = 26.0f;
    const float winW = radD + 14.0f, winH = radD + footerH + 12.0f;

    static ImVec2 s_pos(-1.0f, -1.0f);
    if (s_pos.x < 0.0f || s_pos.y < 0.0f) s_pos = ImVec2(sw - winW - 28.0f, std::max(36.0f, sh * 0.04f));
    s_pos.x = std::clamp(s_pos.x, 4.0f, std::max(4.0f, sw - winW - 4.0f));
    s_pos.y = std::clamp(s_pos.y, 4.0f, std::max(4.0f, sh - winH - 4.0f));

    ImGui::SetNextWindowPos(s_pos, ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(winW, winH), ImGuiCond_Always);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    if (ImGui::Begin("##dc_r2d", nullptr,
                     ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                     ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBackground)) {
        ImGui::SetCursorScreenPos(s_pos);
        ImGui::InvisibleButton("##dc_r_drag", ImVec2(winW, winH));
        if (ImGui::IsItemActive() && ImGui::IsMouseDragging(0, 4.0f)) {
            s_pos.x += ImGui::GetIO().MouseDelta.x;
            s_pos.y += ImGui::GetIO().MouseDelta.y;
        }
        ImDrawList* rdl = ImGui::GetWindowDrawList();
        const float r = radD * 0.5f;
        const ImVec2 c(s_pos.x + winW * 0.5f, s_pos.y + 6.0f + r);
        const ImU32 acc = ThemeAccentCol(cfg.theme_id);
        const ImU32 gridC = IM_COL32(150, 170, 205, 68);
        rdl->AddCircleFilled(c, r, IM_COL32(10, 13, 20, 224), 48);
        rdl->AddCircle(c, r * 0.33f, gridC, 32, 1.0f);
        rdl->AddCircle(c, r * 0.66f, gridC, 36, 1.0f);
        rdl->AddLine(ImVec2(c.x - r + 4.0f, c.y), ImVec2(c.x + r - 4.0f, c.y), gridC, 1.0f);
        rdl->AddLine(ImVec2(c.x, c.y - r + 4.0f), ImVec2(c.x, c.y + r - 4.0f), gridC, 1.0f);

        const float yaw_rad = ws.cam.yaw * kDeg2Rad;
        const float fx = std::cos(yaw_rad), fy = std::sin(yaw_rad);
        const float rx = -fy, ry = fx; // UE4 left-handed right in XY plane
        const float scale = (r - 8.0f) / radRange;

        // FOV Cone
        {
            const float coneR = r * 0.92f;
            const float baseA = cfg.radar_rotate ? (-kPi * 0.5f) : (yaw_rad - kPi * 0.5f);
            const float halfF = (ws.cam.fov * 0.5f) * kDeg2Rad;
            ImVec2 pts[10]; pts[0] = c;
            for (int k = 0; k < 9; ++k) {
                const float a = baseA - halfF + (halfF * 2.0f) * (static_cast<float>(k) / 8.0f);
                pts[k + 1] = ImVec2(c.x + std::cos(a) * coneR, c.y + std::sin(a) * coneR);
            }
            rdl->AddConvexPolyFilled(pts, 10, WithAlphaU32(acc, 0.18f));
            rdl->AddLine(c, pts[1], WithAlphaU32(acc, 0.50f), 1.0f);
            rdl->AddLine(c, pts[9], WithAlphaU32(acc, 0.50f), 1.0f);
        }

        int plotted_chars = 0, plotted_loot = 0;
        if (ws.has_local_pos) {
            const float maxR = r - 7.0f;
            for (const auto& e : ws.entities) {
                if (e.kind != ACTOR_CHARACTER && e.kind != ACTOR_THROWABLE && !cfg.radar_show_loot) continue;
                const float dx_m = (e.pos.x - ws.local_pos.x) * 0.01f;
                const float dy_m = (e.pos.y - ws.local_pos.y) * 0.01f;
                const float dz_m = (e.pos.z - ws.local_pos.z) * 0.01f;

                float bx = 0.0f, by = 0.0f;
                if (cfg.radar_rotate) {
                    const float localFwd   = dx_m * fx + dy_m * fy;
                    const float localRight = dx_m * rx + dy_m * ry;
                    bx = c.x + localRight * scale;
                    by = c.y - localFwd   * scale;
                } else {
                    bx = c.x + dy_m * scale;
                    by = c.y - dx_m * scale;
                }
                const float ox = bx - c.x, oy = by - c.y;
                const float len = std::hypot(ox, oy);
                const bool clamped = (len > maxR);
                if (clamped && len > 0.001f) { bx = c.x + ox * (maxR / len); by = c.y + oy * (maxR / len); }

                if (e.kind == ACTOR_CHARACTER) {
                    ++plotted_chars;
                    const float dr = clamped ? 4.0f : 5.0f;
                    rdl->AddCircleFilled(ImVec2(bx, by), dr + 1.2f, IM_COL32(10, 12, 16, 235), 12);
                    ImU32 rc = (e.role == ROLE_PMC) ? IM_COL32(255, 68, 84, 255)
                             : ((e.role == ROLE_BOSS) ? IM_COL32(255, 198, 56, 255)
                             : ((e.role == ROLE_AI_PMC) ? IM_COL32(255, 152, 64, 255)
                                                        : IM_COL32(78, 206, 255, 255)));
                    if (e.still_stale) rc = WithAlphaU32(rc, 0.50f);
                    else if (e.occluded_hold) rc = WithAlphaU32(rc, 0.72f);
                    rdl->AddCircleFilled(ImVec2(bx, by), dr, rc, 12);
                    if (!clamped && std::fabs(dz_m) > 3.0f) {
                        const float dir = (dz_m > 0.0f) ? -1.0f : 1.0f;
                        const float cy = by + dir * (dr + 3.5f);
                        rdl->AddTriangleFilled(ImVec2(bx, cy + dir * 3.5f), ImVec2(bx - 3.5f, cy - dir * 1.5f),
                                               ImVec2(bx + 3.5f, cy - dir * 1.5f), IM_COL32(255, 240, 240, 235));
                    }
                } else if (e.kind == ACTOR_THROWABLE) {
                    rdl->AddCircleFilled(ImVec2(bx, by), 4.2f, IM_COL32(255, 36, 48, 255), 10);
                } else {
                    ++plotted_loot;
                    const ImU32 lc = (e.rarity == RARITY_GOLD) ? IM_COL32(255, 196, 56, 245)
                                   : ((e.rarity == RARITY_PURPLE) ? IM_COL32(198, 124, 255, 235)
                                   : ((e.rarity == RARITY_BLUE) ? IM_COL32(82, 206, 255, 215)
                                                                : IM_COL32(184, 192, 206, 185)));
                    rdl->AddCircleFilled(ImVec2(bx, by), 3.0f, lc, 8);
                }
            }
        }

        rdl->AddCircle(c, r, WithAlphaU32(acc, 0.88f), 48, 1.8f);
        rdl->AddCircleFilled(c, 3.2f, IM_COL32(255, 255, 255, 255), 12);

        char foot[48];
        if (!ws.has_local_pos) std::snprintf(foot, sizeof(foot), "%.0fm | WAIT RAID", radRange);
        else std::snprintf(foot, sizeof(foot), "%.0fm | H:%d L:%d", radRange, plotted_chars, plotted_loot);
        const ImVec2 fSz = CalcFontSz(foot, 13.5f, true);
        const float fpW = std::min(winW - 4.0f, fSz.x + 18.0f), fpH = 22.0f;
        const ImVec2 fp0(c.x - fpW * 0.5f, s_pos.y + winH - fpH - 1.0f);
        const ImVec2 fp1(c.x + fpW * 0.5f, s_pos.y + winH - 1.0f);
        rdl->AddRectFilled(fp0, fp1, IM_COL32(12, 15, 22, 232), fpH * 0.5f);
        rdl->AddRect(fp0, fp1, WithAlphaU32(acc, 0.72f), fpH * 0.5f, 0, 1.0f);
        DrawUiText(rdl, ImVec2(c.x - fSz.x * 0.5f, fp0.y + (fpH - fSz.y) * 0.5f), 13.5f, IM_COL32(245, 240, 255, 255), foot, true);
    }
    ImGui::End();
    ImGui::PopStyleVar(2);
}

// =========================================================================
// Big Top-Center Dynamic Island + Dual-Pane Smooth Scroll + Glass UI v3.0
// =========================================================================
static void DrawDynamicIsland(OverlayConfig& cfg, float sw, float sh, float S) {
    // Big, easy-to-tap horizontal top-center pill ("Tap to Close Menu" / "Tap to Open Menu")
    const bool collapsed_stealth = (!cfg.menu_open && cfg.pill_mode == 1);
    const bool collapsed_ghost   = (!cfg.menu_open && cfg.pill_mode == 2);
    const float pillW = 246.0f * S, pillH = 46.0f * S, glow = 8.0f * S;
    const ImVec2 winSz = collapsed_stealth ? ImVec2(120.0f * S, 56.0f * S)
                       : collapsed_ghost   ? ImVec2(180.0f * S, 58.0f * S)
                                           : ImVec2(pillW + glow * 2.0f, pillH + glow * 2.0f);
    static ImVec2 s_off(0.0f, 0.0f);
    static bool s_drag = false;

    const float baseX = (sw - winSz.x) * 0.5f;
    const float baseY = (collapsed_stealth || collapsed_ghost) ? (6.0f * S) : (14.0f * S);
    const ImVec2 winPos(std::clamp(baseX + s_off.x, 4.0f, std::max(4.0f, sw - winSz.x - 4.0f)),
                        std::clamp(baseY + s_off.y, 4.0f, std::max(4.0f, sh - winSz.y - 4.0f)));

    ImGui::SetNextWindowPos(winPos, ImGuiCond_Always);
    ImGui::SetNextWindowSize(winSz, ImGuiCond_Always);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    if (ImGui::Begin("##dc_bar", nullptr,
                     ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                     ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBackground |
                     ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse)) {
        ImGui::SetCursorScreenPos(winPos);
        ImGui::InvisibleButton("##dc_bar_btn", winSz);
        if (ImGui::IsItemActivated()) s_drag = false;
        if (ImGui::IsItemActive() && ImGui::IsMouseDragging(0, 10.0f * S)) {
            s_drag = true;
            s_off.x += ImGui::GetIO().MouseDelta.x;
            s_off.y += ImGui::GetIO().MouseDelta.y;
        }
        if (ImGui::IsItemHovered() && ImGui::IsMouseReleased(0) && !s_drag) {
            cfg.menu_open = !cfg.menu_open;
        }

        const float op = std::clamp(cfg.ui_alpha, 0.55f, 1.0f);
        const ImU32 acc = ThemeAccentCol(cfg.theme_id);
        const ImU32 dotCol = (g_eng.record_pid.load() > 0)
            ? WithAlphaU32(IM_COL32(255, 68, 84, 255), op)
            : (cfg.menu_open ? WithAlphaU32(acc, op) : WithAlphaU32(IM_COL32(74, 222, 128, 255), op));
        ImDrawList* d = ImGui::GetWindowDrawList();

        if (collapsed_ghost) {
            // Ghost Zone: 0 pixels drawn when menu is closed
        } else if (collapsed_stealth) {
            const ImVec2 ctr(winPos.x + winSz.x * 0.5f, winPos.y + 18.0f * S);
            d->AddCircleFilled(ctr, 6.2f * S, IM_COL32(16, 18, 24, 56), 16);
            d->AddCircleFilled(ctr, 3.6f * S, WithAlphaU32(dotCol, 0.28f), 14);
        } else {
            const ImVec2 p(winPos.x + glow, winPos.y + glow);
            const ImVec2 q(p.x + pillW, p.y + pillH);
            const ImU32 fill = WithAlphaU32(IM_COL32(16, 18, 24, 255), 0.95f * op);
            const ImU32 brd  = WithAlphaU32(IM_COL32(255, 255, 255, 255), 0.16f * op);
            const ImU32 ink  = WithAlphaU32(IM_COL32(246, 248, 252, 255), 0.98f * op);
            DrawStudioRect(d, p, q, pillH * 0.5f, fill, brd, 1.25f, true, op, true);

            const char* lbl = cfg.menu_open ? "Tap to Close Menu" : "Tap to Open Menu";
            const float lpx = 15.0f * S;
            const ImVec2 tsz = CalcFontSz(lbl, lpx, true);
            const float dotR = 4.5f * S;
            const float totalW = dotR * 2.0f + 10.0f * S + tsz.x;
            const float sx = p.x + (pillW - totalW) * 0.5f;
            const float cy = p.y + pillH * 0.5f;
            d->AddCircleFilled(ImVec2(sx + dotR, cy), dotR, dotCol, 16);
            DrawUiText(d, ImVec2(sx + dotR * 2.0f + 10.0f * S, cy - tsz.y * 0.5f), lpx, ink, lbl, true);
        }
    }
    ImGui::End();
    ImGui::PopStyleVar(2);
}

static inline bool IsScrollSafeTap(const TouchScrollState& st) {
    return !st.dragging && !st.suppress_clicks &&
           ImGui::IsItemHovered() && ImGui::IsMouseReleased(0);
}

static void UpdateSmoothTouchScroll(TouchScrollState& st, ImVec2 pane_pos, ImVec2 pane_size, float S, int active_page) {
    ImGuiIO& io = ImGui::GetIO();
    if (st.last_page != active_page) {
        st.last_page = active_page;
        st.active = st.dragging = st.suppress_clicks = st.slider_locked = false;
        st.velocity = 0.0f;
        ImGui::SetScrollY(0.0f);
    }
    st.suppress_clicks = false;
    const float maxScroll = ImGui::GetScrollMaxY();
    const bool inside = io.MousePos.x >= pane_pos.x && io.MousePos.x <= pane_pos.x + pane_size.x &&
                        io.MousePos.y >= pane_pos.y && io.MousePos.y <= pane_pos.y + pane_size.y;
    if (ImGui::IsMouseClicked(0)) {
        st.slider_locked = false;
        if (inside && maxScroll > 1.0f) {
            st.active = true; st.dragging = false;
            st.start_pos = st.last_pos = io.MousePos;
            st.velocity = 0.0f;
        } else { st.active = st.dragging = false; }
    }
    if (st.active) {
        if (st.slider_locked) { st.active = st.dragging = false; st.velocity = 0.0f; }
        else if (ImGui::IsMouseDown(0)) {
            const float dyT = std::fabs(io.MousePos.y - st.start_pos.y);
            const float dxT = std::fabs(io.MousePos.x - st.start_pos.x);
            if (!st.dragging && dyT > 10.0f * S && dyT >= dxT * 0.75f) st.dragging = true;
            if (st.dragging) {
                const float dy = st.last_pos.y - io.MousePos.y;
                if (std::fabs(dy) > 0.01f) {
                    ImGui::SetScrollY(std::clamp(ImGui::GetScrollY() + dy, 0.0f, maxScroll));
                    st.velocity = st.velocity * 0.35f + (dy / std::max(io.DeltaTime, 1.0f / 240.0f)) * 0.65f;
                }
            }
            st.last_pos = io.MousePos;
        } else {
            if (st.dragging) st.suppress_clicks = true;
            st.active = st.dragging = false;
        }
    } else if (!ImGui::IsMouseDown(0) && std::fabs(st.velocity) > 8.0f && maxScroll > 1.0f) {
        const float dt = std::clamp(io.DeltaTime, 1.0f / 240.0f, 0.05f);
        const float nextY = ImGui::GetScrollY() + st.velocity * dt;
        if (nextY <= 0.0f || nextY >= maxScroll) { ImGui::SetScrollY(std::clamp(nextY, 0.0f, maxScroll)); st.velocity = 0.0f; }
        else { ImGui::SetScrollY(nextY); st.velocity *= std::exp(-7.5f * dt); }
    } else if (!ImGui::IsMouseDown(0)) { st.velocity = 0.0f; st.slider_locked = false; }
}

// Clean iOS-style flat toggle row ("Player Box · 2D / 3D Box" + right oval switch + hairline divider)
static bool DrawFlatToggleRow(const char* id, const char* title, const char* desc, bool* val,
                              float w, float S, const OverlayConfig& cfg,
                              const TouchScrollState& sc, bool show_divider = true) {
    const bool dark = IsDarkStudioTheme(cfg.theme_id);
    const float op = std::clamp(cfg.ui_alpha, 0.55f, 1.0f);
    const ImU32 acc = ThemeAccentCol(cfg.theme_id);
    const ImU32 ink = WithAlphaU32(dark ? IM_COL32(242, 245, 252, 255) : IM_COL32(28, 33, 46, 255), 0.96f * op);
    const ImU32 mut = WithAlphaU32(dark ? IM_COL32(148, 156, 178, 255) : IM_COL32(126, 134, 152, 255), 0.92f * op);
    const ImU32 divC = WithAlphaU32(dark ? IM_COL32(255, 255, 255, 255) : IM_COL32(24, 34, 58, 255), (dark ? 0.08f : 0.07f) * op);

    const float h = 48.0f * S;
    const ImVec2 p = ImGui::GetCursorScreenPos(), q(p.x + w, p.y + h);
    ImDrawList* d = ImGui::GetWindowDrawList();
    ImGui::InvisibleButton(id, ImVec2(w, h));
    const bool tap = IsScrollSafeTap(sc);
    if (tap) *val = !(*val);

    // Subtle tap highlight
    if (ImGui::IsItemHovered() && ImGui::IsMouseDown(0) && !sc.dragging) {
        d->AddRectFilled(p, q, WithAlphaU32(acc, 0.08f * op), 10.0f * S);
    }

    const float cy = p.y + h * 0.5f;
    const float tpx = 14.5f * S, dpx = 12.6f * S;
    const ImVec2 tsz = CalcFontSz(title, tpx, true);
    DrawUiText(d, ImVec2(p.x + 2.0f * S, cy - tsz.y * 0.5f), tpx, ink, title, true);
    if (desc && desc[0] != '\0') {
        const float dx = p.x + 2.0f * S + tsz.x + 8.0f * S;
        const ImVec2 dsz = CalcFontSz(desc, dpx, false);
        const float swSpace = 56.0f * S;
        if (dx + dsz.x < q.x - swSpace) {
            d->AddCircleFilled(ImVec2(dx - 4.0f * S, cy), 1.7f * S, mut, 8);
            DrawUiText(d, ImVec2(dx + 2.0f * S, cy - dsz.y * 0.5f), dpx, mut, desc, false);
        }
    }

    // Crisp iOS oval switch
    const float swW = 46.0f * S, swH = 26.0f * S;
    const ImVec2 s0(q.x - swW - 2.0f * S, cy - swH * 0.5f), s1(s0.x + swW, s0.y + swH);
    const ImU32 trackOff = WithAlphaU32(dark ? IM_COL32(54, 58, 76, 255) : IM_COL32(218, 224, 236, 255), op);
    d->AddRectFilled(s0, s1, *val ? WithAlphaU32(acc, op) : trackOff, swH * 0.5f);
    if (!(*val)) {
        d->AddRect(s0, s1, WithAlphaU32(dark ? IM_COL32(255, 255, 255, 255) : IM_COL32(160, 170, 192, 255), 0.25f * op), swH * 0.5f, 0, 1.0f);
    }
    const float knR = swH * 0.5f - 3.0f * S;
    const float knX = *val ? (s1.x - swH * 0.5f) : (s0.x + swH * 0.5f);
    d->AddCircleFilled(ImVec2(knX, cy + 1.0f), knR, WithAlphaU32(IM_COL32(0, 0, 0, 255), 0.14f * op), 18);
    d->AddCircleFilled(ImVec2(knX, cy), knR, WithAlphaU32(IM_COL32(255, 255, 255, 255), op), 18);

    if (show_divider) {
        d->AddLine(ImVec2(p.x, q.y), ImVec2(q.x, q.y), divC, 1.0f);
    }
    ImGui::SetCursorScreenPos(ImVec2(p.x, q.y + 1.0f));
    return tap;
}

// Clean segmented pill control ("Corner | Full Box | 3D Box") matching 192887.jpg
static bool DrawPillSegmentedBar(const char* id, int* val, const char* const* items, int count,
                                 float w, float S, const OverlayConfig& cfg, const TouchScrollState& sc) {
    const bool dark = IsDarkStudioTheme(cfg.theme_id);
    const float op = std::clamp(cfg.ui_alpha, 0.55f, 1.0f);
    const ImU32 acc = ThemeAccentCol(cfg.theme_id);
    const ImU32 trackBg = WithAlphaU32(dark ? IM_COL32(34, 38, 52, 255) : IM_COL32(236, 240, 248, 255), 0.98f * op);
    const ImU32 selBg   = WithAlphaU32(dark ? IM_COL32(52, 58, 78, 255) : IM_COL32(255, 255, 255, 255), op);
    const ImU32 ink     = WithAlphaU32(dark ? IM_COL32(220, 226, 242, 255) : IM_COL32(72, 80, 98, 255), 0.95f * op);
    const ImU32 brd     = WithAlphaU32(dark ? IM_COL32(255, 255, 255, 255) : IM_COL32(30, 42, 70, 255), (dark ? 0.10f : 0.08f) * op);

    const float h = 40.0f * S, pad = 4.0f * S;
    const ImVec2 p = ImGui::GetCursorScreenPos(), q(p.x + w, p.y + h);
    ImDrawList* d = ImGui::GetWindowDrawList();
    DrawStudioRect(d, p, q, 12.0f * S, trackBg, brd, 1.0f, dark, op, false);

    bool changed = false;
    const float bw = (w - pad * 2.0f) / static_cast<float>(std::max(1, count));
    const float bh = h - pad * 2.0f;
    for (int i = 0; i < count; ++i) {
        const ImVec2 b0(p.x + pad + static_cast<float>(i) * bw, p.y + pad);
        const ImVec2 b1(b0.x + bw, b0.y + bh);
        char bid[48]; std::snprintf(bid, sizeof(bid), "%s_%d", id, i);
        ImGui::SetCursorScreenPos(b0);
        ImGui::InvisibleButton(bid, ImVec2(bw, bh));
        if (IsScrollSafeTap(sc)) { *val = i; changed = true; }
        const bool sel = (*val == i);
        if (sel) {
            DrawStudioRect(d, b0, b1, 9.0f * S, selBg, WithAlphaU32(acc, 0.25f * op), 1.0f, dark, op, true);
        }
        const float px = 13.0f * S;
        const ImVec2 ts = CalcFontSz(items[i], px, sel);
        DrawUiText(d, ImVec2(b0.x + (bw - ts.x) * 0.5f, b0.y + (bh - ts.y) * 0.5f), px,
                   sel ? WithAlphaU32(acc, op) : ink, items[i], sel);
    }
    ImGui::SetCursorScreenPos(ImVec2(p.x, q.y + 10.0f * S));
    return changed;
}

// Interactive compact status chip ("• Player Box: ON/OFF") — exact 192887.jpg ESP Details style!
static bool DrawStatusChip(const char* id, const char* label, bool* val,
                           float w, float S, const OverlayConfig& cfg, const TouchScrollState& sc) {
    const bool dark = IsDarkStudioTheme(cfg.theme_id);
    const float op = std::clamp(cfg.ui_alpha, 0.55f, 1.0f);
    const ImU32 acc = ThemeAccentCol(cfg.theme_id);
    const bool on = *val;
    const ImU32 bg = on
        ? WithAlphaU32(acc, (dark ? 0.22f : 0.12f) * op)
        : WithAlphaU32(dark ? IM_COL32(34, 38, 52, 255) : IM_COL32(246, 248, 252, 255), 0.96f * op);
    const ImU32 brd = on
        ? WithAlphaU32(acc, 0.45f * op)
        : WithAlphaU32(dark ? IM_COL32(255, 255, 255, 255) : IM_COL32(30, 42, 70, 255), (dark ? 0.10f : 0.09f) * op);
    const ImU32 txtC = on
        ? WithAlphaU32(dark ? IM_COL32(236, 244, 255, 255) : IM_COL32(28, 78, 178, 255), op)
        : WithAlphaU32(dark ? IM_COL32(148, 156, 178, 255) : IM_COL32(118, 126, 144, 255), 0.92f * op);

    const float h = 30.0f * S;
    const ImVec2 p = ImGui::GetCursorScreenPos(), q(p.x + w, p.y + h);
    ImDrawList* d = ImGui::GetWindowDrawList();
    ImGui::InvisibleButton(id, ImVec2(w, h));
    const bool tap = IsScrollSafeTap(sc);
    if (tap) *val = !(*val);

    DrawStudioRect(d, p, q, 8.0f * S, bg, brd, 1.0f, dark, op, false);
    const float cy = p.y + h * 0.5f;
    d->AddCircleFilled(ImVec2(p.x + 10.0f * S, cy), 2.8f * S,
                       on ? WithAlphaU32(acc, op) : WithAlphaU32(IM_COL32(162, 172, 192, 255), op), 10);
    char buf[48];
    std::snprintf(buf, sizeof(buf), "%s: %s", label, on ? "ON" : "OFF");
    const float px = 11.4f * S;
    const ImVec2 ts = CalcFontSz(buf, px, on);
    DrawUiText(d, ImVec2(p.x + 17.0f * S, cy - ts.y * 0.5f), px, txtC, buf, on);
    return tap;
}

static bool DrawGlassSlider(const char* id, const char* label, float* val, float lo, float hi,
                            const char* fmt, float w, float S, const OverlayConfig& cfg, TouchScrollState& sc) {
    const bool dark = IsDarkStudioTheme(cfg.theme_id);
    const float op = std::clamp(cfg.ui_alpha, 0.55f, 1.0f);
    const ImU32 acc = ThemeAccentCol(cfg.theme_id);
    const ImU32 bg = WithAlphaU32(dark ? IM_COL32(34, 38, 52, 255) : IM_COL32(246, 248, 252, 255), 0.96f * op);
    const ImU32 brd = WithAlphaU32(dark ? IM_COL32(255, 255, 255, 255) : IM_COL32(30, 42, 70, 255), (dark ? 0.10f : 0.08f) * op);
    const ImU32 ink = WithAlphaU32(dark ? IM_COL32(236, 240, 250, 255) : IM_COL32(36, 42, 56, 255), 0.96f * op);

    const float h = 50.0f * S;
    const ImVec2 p = ImGui::GetCursorScreenPos(), q(p.x + w, p.y + h);
    ImDrawList* d = ImGui::GetWindowDrawList();
    DrawStudioRect(d, p, q, 11.0f * S, bg, brd, 1.0f, dark, op, false);

    char vb[32]; std::snprintf(vb, sizeof(vb), fmt, *val);
    DrawUiText(d, ImVec2(p.x + 12.0f * S, p.y + 6.0f * S), 12.6f * S, ink, label, true);
    const ImVec2 vsz = CalcFontSz(vb, 12.6f * S, true);
    DrawUiText(d, ImVec2(q.x - vsz.x - 12.0f * S, p.y + 6.0f * S), 12.6f * S, WithAlphaU32(acc, op), vb, true);

    const float tL = p.x + 14.0f * S, tR = q.x - 14.0f * S, tY = p.y + 34.0f * S, tH = 5.5f * S;
    ImGui::SetCursorScreenPos(ImVec2(tL - 8.0f * S, p.y + 19.0f * S));
    ImGui::InvisibleButton(id, ImVec2((tR - tL) + 16.0f * S, 28.0f * S));
    bool changed = false;
    if (ImGui::IsItemActive() && !sc.dragging) {
        const ImVec2 mp = ImGui::GetIO().MousePos;
        const float dx = std::fabs(mp.x - sc.start_pos.x), dy = std::fabs(mp.y - sc.start_pos.y);
        if (dx > 5.0f * S && dx >= dy) sc.slider_locked = true;
        if (sc.slider_locked || (dx < 5.0f * S && dy < 8.0f * S)) {
            *val = lo + std::clamp((mp.x - tL) / std::max(1.0f, tR - tL), 0.0f, 1.0f) * (hi - lo);
            changed = true;
        }
    }
    const float thX = tL + std::clamp((*val - lo) / std::max(0.0001f, hi - lo), 0.0f, 1.0f) * (tR - tL);
    d->AddRectFilled(ImVec2(tL, tY - tH * 0.5f), ImVec2(tR, tY + tH * 0.5f),
                     WithAlphaU32(dark ? IM_COL32(55, 60, 80, 255) : IM_COL32(214, 220, 234, 255), op), tH * 0.5f);
    d->AddRectFilled(ImVec2(tL, tY - tH * 0.5f), ImVec2(thX, tY + tH * 0.5f), WithAlphaU32(acc, op), tH * 0.5f);
    d->AddCircleFilled(ImVec2(thX, tY), 7.6f * S, WithAlphaU32(IM_COL32(255, 255, 255, 255), op), 18);
    d->AddCircle(ImVec2(thX, tY), 7.6f * S, WithAlphaU32(acc, op), 18, 2.0f * S);
    ImGui::SetCursorScreenPos(ImVec2(p.x, q.y + 8.0f * S));
    return changed;
}

static bool DrawActionPill(const char* id, const char* label, float w, float h, float S,
                           ImU32 fill, ImU32 textCol, ImU32 brd, bool dark, float op,
                           const TouchScrollState& sc) {
    const ImVec2 p = ImGui::GetCursorScreenPos(), q(p.x + w, p.y + h);
    ImDrawList* d = ImGui::GetWindowDrawList();
    ImGui::InvisibleButton(id, ImVec2(w, h));
    const bool tap = IsScrollSafeTap(sc);
    DrawStudioRect(d, p, q, 11.0f * S, fill, brd, 1.0f, dark, op, false);
    const float px = 13.0f * S;
    const ImVec2 ts = CalcFontSz(label, px, true);
    DrawUiText(d, ImVec2(p.x + (w - ts.x) * 0.5f, p.y + (h - ts.y) * 0.5f), px, textCol, label, true);
    return tap;
}

static void DrawCardHeader(ImDrawList* d, ImVec2 p, float S, ImU32 ink, ImU32 mut,
                           const char* leftTitle, const char* rightTitle, const char* sub) {
    const float tpx = 16.0f * S, spx = 11.8f * S;
    const ImVec2 lsz = CalcFontSz(leftTitle, tpx, true);
    DrawUiText(d, p, tpx, ink, leftTitle, true);
    if (rightTitle && rightTitle[0] != '\0') {
        const float dx = p.x + lsz.x + 8.0f * S;
        d->AddCircleFilled(ImVec2(dx, p.y + lsz.y * 0.52f), 2.2f * S, mut, 8);
        DrawUiText(d, ImVec2(dx + 8.0f * S, p.y), tpx, ink, rightTitle, true);
    }
    if (sub && sub[0] != '\0') {
        DrawUiText(d, ImVec2(p.x, p.y + 22.0f * S), spx, mut, sub, false);
    }
}

static void RenderControlCenter(const WorldSnapshot& ws, OverlayConfig& cfg, float sw, float sh, float S) {
    if (!cfg.menu_open) return;

    static ImVec2 s_pos(-1.0f, -1.0f);
    static ImVec2 s_sz(0.0f, 0.0f);
    if (s_sz.x <= 0.0f) {
        s_sz = ImVec2(std::min(880.0f * S, sw - 36.0f), std::min(500.0f * S, sh - 108.0f));
    }
    const float minW = std::min(620.0f * S, sw - 16.0f), minH = std::min(360.0f * S, sh - 80.0f);
    s_sz.x = std::clamp(s_sz.x, minW, std::max(minW, sw - 16.0f));
    s_sz.y = std::clamp(s_sz.y, minH, std::max(minH, sh - 80.0f));
    if (s_pos.x < 0.0f) {
        s_pos = ImVec2(std::floor((sw - s_sz.x) * 0.5f), std::floor(std::max(74.0f * S, (sh - s_sz.y) * 0.5f + 16.0f * S)));
    }
    s_pos.x = std::clamp(s_pos.x, 8.0f, std::max(8.0f, sw - s_sz.x - 8.0f));
    s_pos.y = std::clamp(s_pos.y, 8.0f, std::max(8.0f, sh - s_sz.y - 8.0f));

    const ImVec2 pos = s_pos, size = s_sz, end(pos.x + size.x, pos.y + size.y);
    ImGui::SetNextWindowPos(pos, ImGuiCond_Always);
    ImGui::SetNextWindowSize(size, ImGuiCond_Always);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);

    if (ImGui::Begin("##dc_win", nullptr,
                     ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                     ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBackground)) {
        ImDrawList* d = ImGui::GetWindowDrawList();
        const bool dark = IsDarkStudioTheme(cfg.theme_id);
        const float op = std::clamp(cfg.ui_alpha, 0.55f, 1.0f);
        const ImU32 acc     = ThemeAccentCol(cfg.theme_id);
        const ImU32 shellBg = WithAlphaU32(dark ? IM_COL32(20, 22, 31, 255) : IM_COL32(240, 243, 250, 255), 0.97f * op);
        const ImU32 cardBg  = WithAlphaU32(dark ? IM_COL32(28, 31, 43, 255) : IM_COL32(255, 255, 255, 255), 0.99f * op);
        const ImU32 trackBg = WithAlphaU32(dark ? IM_COL32(34, 38, 52, 255) : IM_COL32(228, 233, 244, 255), 0.98f * op);
        const ImU32 border  = WithAlphaU32(dark ? IM_COL32(255, 255, 255, 255) : IM_COL32(30, 44, 76, 255), (dark ? 0.12f : 0.09f) * op);
        const ImU32 ink     = WithAlphaU32(dark ? IM_COL32(244, 246, 252, 255) : IM_COL32(24, 29, 42, 255), 0.98f * op);
        const ImU32 muted   = WithAlphaU32(dark ? IM_COL32(150, 158, 180, 255) : IM_COL32(118, 126, 144, 255), 0.92f * op);
        const ImU32 mintBg  = WithAlphaU32(IM_COL32(168, 240, 192, 255), op);

        // Main outer frosted rounded shell
        DrawStudioRect(d, pos, end, 22.0f * S, shellBg, border, 1.25f, dark, op, true);

        // =================================================================
        // 1. TOP BAR: Centered Clickable Tabs + Non-Overlapping Side Drag Zones
        // =================================================================
        const float topBarH = 58.0f * S;
        const float topMidY = pos.y + topBarH * 0.5f;
        const float navH = 40.0f * S, tabPad = 4.0f * S;
        const float navW = std::min(450.0f * S, size.x - 230.0f * S);
        const ImVec2 n0(pos.x + (size.x - navW) * 0.5f, topMidY - navH * 0.5f);
        const ImVec2 n1(n0.x + navW, n0.y + navH);

        // Left & Right header drag zones — STRICTLY outside [n0.x, n1.x] so tabs NEVER lose clicks!
        {
            const float leftDragW = std::max(24.0f * S, (n0.x - pos.x) - 10.0f * S);
            ImGui::SetCursorScreenPos(ImVec2(pos.x + 6.0f * S, pos.y + 4.0f * S));
            ImGui::InvisibleButton("##dc_drag_l", ImVec2(leftDragW, topBarH - 8.0f * S));
            if (ImGui::IsItemActive() && ImGui::IsMouseDragging(0, 4.0f * S)) {
                s_pos.x += ImGui::GetIO().MouseDelta.x;
                s_pos.y += ImGui::GetIO().MouseDelta.y;
            }
            const float rightDragX = n1.x + 6.0f * S;
            const float rightDragW = std::max(24.0f * S, (end.x - rightDragX) - 6.0f * S);
            ImGui::SetCursorScreenPos(ImVec2(rightDragX, pos.y + 4.0f * S));
            ImGui::InvisibleButton("##dc_drag_r", ImVec2(rightDragW, topBarH - 8.0f * S));
            if (ImGui::IsItemActive() && ImGui::IsMouseDragging(0, 4.0f * S)) {
                s_pos.x += ImGui::GetIO().MouseDelta.x;
                s_pos.y += ImGui::GetIO().MouseDelta.y;
            }
        }

        // Left badge: Live Toast OR 100% RO pill
        {
            std::string toast_now;
            {
                std::lock_guard<std::mutex> lk(g_eng.toast_mtx);
                if (!g_eng.toast_msg.empty() && std::chrono::steady_clock::now() < g_eng.toast_until) {
                    toast_now = g_eng.toast_msg;
                }
            }
            if (!toast_now.empty()) {
                const ImVec2 tsz = CalcFontSz(toast_now.c_str(), 11.4f * S, true);
                const float pw = std::min((n0.x - pos.x) - 24.0f * S, tsz.x + 18.0f * S), ph = 26.0f * S;
                const ImVec2 p0(pos.x + 16.0f * S, topMidY - ph * 0.5f), p1(p0.x + pw, p0.y + ph);
                d->AddRectFilled(p0, p1, mintBg, ph * 0.5f);
                DrawUiText(d, ImVec2(p0.x + 9.0f * S, p0.y + (ph - tsz.y) * 0.5f), 11.4f * S, IM_COL32(18, 42, 26, 255), toast_now.c_str(), true);
            } else {
                const char* roLbl = "100% RO";
                const ImVec2 rsz = CalcFontSz(roLbl, 11.4f * S, true);
                const float pw = rsz.x + 26.0f * S, ph = 26.0f * S;
                const ImVec2 p0(pos.x + 16.0f * S, topMidY - ph * 0.5f), p1(p0.x + pw, p0.y + ph);
                DrawStudioRect(d, p0, p1, ph * 0.5f, cardBg, border, 1.0f, dark, op, false);
                d->AddCircleFilled(ImVec2(p0.x + 11.0f * S, topMidY), 3.4f * S, WithAlphaU32(IM_COL32(52, 211, 153, 255), op), 12);
                DrawUiText(d, ImVec2(p0.x + 19.0f * S, p0.y + (ph - rsz.y) * 0.5f), 11.4f * S, ink, roLbl, true);
            }
        }

        // Center: 5-Tab Horizontal Segmented Nav Bar (100% unobstructed touch targets!)
        static const char* kTabs[5] = { "Home", "Visuals", "Loot", "Radar", "Settings" };
        {
            DrawStudioRect(d, n0, n1, 13.0f * S, trackBg, border, 1.0f, dark, op, false);
            const float tw = (navW - tabPad * 2.0f) / 5.0f;
            const float th = navH - tabPad * 2.0f;
            for (int i = 0; i < 5; ++i) {
                const ImVec2 b0(n0.x + tabPad + static_cast<float>(i) * tw, n0.y + tabPad);
                const ImVec2 b1(b0.x + tw, b0.y + th);
                char tid[24]; std::snprintf(tid, sizeof(tid), "##dc_tab_%d", i);
                ImGui::SetCursorScreenPos(b0);
                if (ImGui::InvisibleButton(tid, ImVec2(tw, th))) cfg.active_page = i;
                const bool sel = (cfg.active_page == i);
                if (sel) {
                    DrawStudioRect(d, b0, b1, 10.0f * S, cardBg, WithAlphaU32(acc, 0.24f * op), 1.0f, dark, op, true);
                }
                const float tpx = 13.4f * S;
                const ImVec2 tsz = CalcFontSz(kTabs[i], tpx, sel);
                DrawUiText(d, ImVec2(b0.x + (tw - tsz.x) * 0.5f, b0.y + (th - tsz.y) * 0.5f), tpx,
                           sel ? WithAlphaU32(acc, op) : muted, kTabs[i], sel);
            }
        }

        // Right: Brand Signature ("STUDIO · 3.33")
        {
            const char* brand = "STUDIO · 3.33";
            const ImVec2 bsz = CalcFontSz(brand, 12.2f * S, true);
            DrawUiText(d, ImVec2(end.x - bsz.x - 18.0f * S, topMidY - bsz.y * 0.5f), 12.2f * S, muted, brand, true);
        }

        // =================================================================
        // 2. TWO-COLUMN SPLIT BODY (50% Left Card | 50% Right Card)
        //    ZERO DUPLICATE FEATURES — Every control lives in ONE tab!
        // =================================================================
        const float outerPad = 16.0f * S;
        const float colGap = 14.0f * S;
        const float footerH = 34.0f * S;
        const float bodyY0 = pos.y + topBarH + 4.0f * S;
        const float bodyY1 = end.y - footerH;
        const float bodyH = std::max(160.0f * S, bodyY1 - bodyY0);
        const float colW = (size.x - outerPad * 2.0f - colGap) * 0.5f;

        const ImVec2 leftBox0(pos.x + outerPad, bodyY0);
        const ImVec2 leftBox1(leftBox0.x + colW, bodyY1);
        const ImVec2 rightBox0(leftBox1.x + colGap, bodyY0);
        const ImVec2 rightBox1(rightBox0.x + colW, bodyY1);

        DrawStudioRect(d, leftBox0, leftBox1, 18.0f * S, cardBg, border, 1.0f, dark, op, true);
        DrawStudioRect(d, rightBox0, rightBox1, 18.0f * S, cardBg, border, 1.0f, dark, op, true);

        const float cardPad = 16.0f * S;
        const ImVec2 lPanePos(leftBox0.x + cardPad, leftBox0.y + cardPad);
        const ImVec2 lPaneSz(std::max(160.0f * S, colW - cardPad * 2.0f), std::max(120.0f * S, bodyH - cardPad * 2.0f));
        const ImVec2 rPanePos(rightBox0.x + cardPad, rightBox0.y + cardPad);
        const ImVec2 rPaneSz(std::max(160.0f * S, colW - cardPad * 2.0f), std::max(120.0f * S, bodyH - cardPad * 2.0f));

        // -----------------------------------------------------------------
        // LEFT COLUMN CHILD
        // -----------------------------------------------------------------
        ImGui::SetCursorScreenPos(lPanePos);
        ImGui::BeginChild("##dc_left", lPaneSz, false, ImGuiWindowFlags_NoBackground);
        {
            UpdateSmoothTouchScroll(g_eng.scroll_l, lPanePos, lPaneSz, S, cfg.active_page);
            ImDrawList* ld = ImGui::GetWindowDrawList();
            const float lw = std::max(140.0f * S, ImGui::GetContentRegionAvail().x - 4.0f * S);
            const ImVec2 lp0 = ImGui::GetCursorScreenPos();

            if (cfg.active_page == 0) {
                // HOME LEFT: Live Raid Telemetry + One-Tap Raid Presets (no duplicated toggles!)
                DrawCardHeader(ld, lp0, S, ink, muted, "Home", "Live Telemetry", "Kernel read-only UE4 raid diagnostics");
                ImGui::SetCursorScreenPos(ImVec2(lp0.x, lp0.y + 44.0f * S));

                const ImVec2 tp0 = ImGui::GetCursorScreenPos();
                const float th = 98.0f * S;
                DrawStudioRect(ld, tp0, ImVec2(tp0.x + lw, tp0.y + th), 13.0f * S,
                               WithAlphaU32(dark ? IM_COL32(34, 38, 52, 255) : IM_COL32(246, 248, 252, 255), 0.96f * op),
                               WithAlphaU32(acc, 0.35f * op), 1.0f, dark, op, false);
                char l1[128], l2[128], l3[128];
                std::snprintf(l1, sizeof(l1), "PID: %d  ·  %s  ·  Lvls: %d", ws.pid, ws.map_name.c_str(), ws.level_count);
                std::snprintf(l2, sizeof(l2), "GW: %s  ·  Cam: %s  ·  Skel: %s",
                              ws.gw_diag.c_str(), ws.cam.valid ? "OK" : "WAIT", ws.skel_diag.c_str());
                std::snprintf(l3, sizeof(l3), "PMC: %d   Scav: %d   Dead: %d   Boxes: %d   Loot: %d",
                              ws.count_pmcs, ws.count_chars - ws.count_pmcs, ws.count_dead_filtered,
                              ws.count_containers, ws.count_items);
                DrawUiText(ld, ImVec2(tp0.x + 12.0f * S, tp0.y + 12.0f * S), 13.2f * S, WithAlphaU32(acc, op), l1, true);
                DrawUiText(ld, ImVec2(tp0.x + 12.0f * S, tp0.y + 40.0f * S), 12.2f * S, ink, l2, false);
                DrawUiText(ld, ImVec2(tp0.x + 12.0f * S, tp0.y + 66.0f * S), 12.0f * S, muted, l3, false);
                ImGui::SetCursorScreenPos(ImVec2(tp0.x, tp0.y + th + 14.0f * S));

                const ImVec2 prLbl = ImGui::GetCursorScreenPos();
                DrawUiText(ld, prLbl, 13.2f * S, ink, "Quick Raid Presets", true);
                ImGui::SetCursorScreenPos(ImVec2(prLbl.x, prLbl.y + 24.0f * S));

                const float pg = 8.0f * S, pw3 = (lw - pg * 2.0f) / 3.0f, ph = 40.0f * S;
                const ImVec2 p0 = ImGui::GetCursorScreenPos();
                const bool is_all_off   = !cfg.esp_enabled && !cfg.radar_enabled && !cfg.loot_containers && !cfg.loot_items;
                const bool is_cbt_loot  = cfg.esp_enabled && (cfg.loot_containers || cfg.loot_items);
                const bool is_cbt_only  = cfg.esp_enabled && !cfg.loot_containers && !cfg.loot_items;
                const ImU32 selFill = WithAlphaU32(acc, op);
                const ImU32 selTxt  = IM_COL32(255, 255, 255, 255);
                if (DrawActionPill("##pr_cbt", "Combat Only", pw3, ph, S,
                                   is_cbt_only ? selFill : trackBg, is_cbt_only ? selTxt : ink,
                                   is_cbt_only ? 0 : border, dark, op, g_eng.scroll_l)) {
                    cfg.esp_enabled = true; cfg.radar_enabled = true;
                    cfg.loot_containers = false; cfg.loot_items = false; cfg.radar_show_loot = false;
                    SetToast("Preset: Combat Only");
                }
                ImGui::SetCursorScreenPos(ImVec2(p0.x + pw3 + pg, p0.y));
                if (DrawActionPill("##pr_all", "Combat + Loot", pw3, ph, S,
                                   is_cbt_loot ? selFill : trackBg, is_cbt_loot ? selTxt : ink,
                                   is_cbt_loot ? 0 : border, dark, op, g_eng.scroll_l)) {
                    cfg.esp_enabled = true; cfg.radar_enabled = true;
                    cfg.loot_containers = true; cfg.loot_items = true; cfg.loot_corpses = true;
                    SetToast("Preset: Combat + Loot");
                }
                ImGui::SetCursorScreenPos(ImVec2(p0.x + (pw3 + pg) * 2.0f, p0.y));
                if (DrawActionPill("##pr_off", "All OFF", pw3, ph, S,
                                   is_all_off ? selFill : trackBg, is_all_off ? selTxt : ink,
                                   is_all_off ? 0 : border, dark, op, g_eng.scroll_l)) {
                    cfg.esp_enabled = false; cfg.radar_enabled = false;
                    cfg.loot_containers = false; cfg.loot_items = false; cfg.radar_show_loot = false;
                    cfg.loot_corpses = false; cfg.loot_throwables = false;
                    cfg.esp_threat_warn = false; cfg.esp_count = false;
                    cfg.crosshair_fov = false; cfg.loot_show_spawn_spots = false;
                    SetToast("All OFF (0% BG)");
                }
                ImGui::SetCursorScreenPos(ImVec2(p0.x, p0.y + ph + 10.0f * S));
            } else if (cfg.active_page == 1) {
                // VISUALS LEFT: Player & AI ESP Toggles ONLY
                DrawCardHeader(ld, lp0, S, ink, muted, "Visuals", "Features", "Spatial player & AI perception rendering");
                ImGui::SetCursorScreenPos(ImVec2(lp0.x, lp0.y + 44.0f * S));
                DrawFlatToggleRow("##v_en", "Enable Player ESP", "Master player switch", &cfg.esp_enabled, lw, S, cfg, g_eng.scroll_l);
                DrawFlatToggleRow("##v_bx", "Player Box", "Corner / Full / 3D", &cfg.esp_box, lw, S, cfg, g_eng.scroll_l);
                DrawFlatToggleRow("##v_sk", "3D Skeleton", "UE4 Bone ESP", &cfg.esp_skeleton, lw, S, cfg, g_eng.scroll_l);
                DrawFlatToggleRow("##v_ln", "Snaplines", "Target guide lines", &cfg.esp_line, lw, S, cfg, g_eng.scroll_l);
                DrawFlatToggleRow("##v_nm", "Player Info", "Top Role & Name", &cfg.esp_name, lw, S, cfg, g_eng.scroll_l);
                DrawFlatToggleRow("##v_ds", "Distance", "Meters (m)", &cfg.esp_distance, lw, S, cfg, g_eng.scroll_l);
                DrawFlatToggleRow("##v_fb", "Filled Box", "Soft translucent tint", &cfg.esp_filled_box, lw, S, cfg, g_eng.scroll_l);
                DrawFlatToggleRow("##v_ha", "Hide Scavs", "PMCs & Boss only", &cfg.esp_hide_ai, lw, S, cfg, g_eng.scroll_l);
                DrawFlatToggleRow("##v_an", "Bot PMC Names", "Show AI PMC tags", &cfg.esp_show_ai_names, lw, S, cfg, g_eng.scroll_l);
                DrawFlatToggleRow("##v_al", "Offscreen Arrows", "6 closest threats", &cfg.esp_alert, lw, S, cfg, g_eng.scroll_l);
                DrawFlatToggleRow("##v_tw", "Threat Warning", "Close / behind alert", &cfg.esp_threat_warn, lw, S, cfg, g_eng.scroll_l);
                DrawFlatToggleRow("##v_ct", "Top Counter Pill", "Hostiles & Loot HUD", &cfg.esp_count, lw, S, cfg, g_eng.scroll_l);
                DrawFlatToggleRow("##v_fv", "Crosshair FOV", "Center aim reticle", &cfg.crosshair_fov, lw, S, cfg, g_eng.scroll_l, false);
            } else if (cfg.active_page == 2) {
                // LOOT LEFT: Sources & Rarity ONLY
                DrawCardHeader(ld, lp0, S, ink, muted, "Loot", "Sources & Rarity", "Filter real containers and loose floor gear");
                ImGui::SetCursorScreenPos(ImVec2(lp0.x, lp0.y + 44.0f * S));
                DrawFlatToggleRow("##l_ct", "Containers / Safes", "Crates, PCs & safes", &cfg.loot_containers, lw, S, cfg, g_eng.scroll_l);
                DrawFlatToggleRow("##l_it", "Ground & Desk Loot", "Real loose items", &cfg.loot_items, lw, S, cfg, g_eng.scroll_l);
                DrawFlatToggleRow("##l_cp", "Corpses / Boxes", "Lootable bodies", &cfg.loot_corpses, lw, S, cfg, g_eng.scroll_l);
                DrawFlatToggleRow("##l_th", "Grenade / Smoke", "Red danger alert", &cfg.loot_throwables, lw, S, cfg, g_eng.scroll_l);
                DrawFlatToggleRow("##lr_g", "Red / Gold Tier", "Safes, Keys, High", &cfg.loot_rarity_gold, lw, S, cfg, g_eng.scroll_l);
                DrawFlatToggleRow("##lr_p", "Purple Tier", "Cases, PCs, Rare", &cfg.loot_rarity_purple, lw, S, cfg, g_eng.scroll_l);
                DrawFlatToggleRow("##lr_b", "Blue Tier", "Bags, Tools, Corpses", &cfg.loot_rarity_blue, lw, S, cfg, g_eng.scroll_l);
                DrawFlatToggleRow("##lr_w", "White / Food", "Bolts, Tape, Canned", &cfg.loot_rarity_white, lw, S, cfg, g_eng.scroll_l, false);
            } else if (cfg.active_page == 3) {
                // RADAR LEFT: Radar Features ONLY
                DrawCardHeader(ld, lp0, S, ink, muted, "Radar", "2D Minimap", "Real-time UE4 XY tactical radar");
                ImGui::SetCursorScreenPos(ImVec2(lp0.x, lp0.y + 44.0f * S));
                DrawFlatToggleRow("##r_en", "Circular 2D Radar", "Draggable anywhere", &cfg.radar_enabled, lw, S, cfg, g_eng.scroll_l);
                DrawFlatToggleRow("##r_rt", "Rotate With View", "UE4 Yaw + FOV cone", &cfg.radar_rotate, lw, S, cfg, g_eng.scroll_l);
                DrawFlatToggleRow("##r_lt", "Plot Loot Blips", "Rarity-colored dots", &cfg.radar_show_loot, lw, S, cfg, g_eng.scroll_l, false);
            } else {
                // SETTINGS LEFT: Display & Touch ONLY
                DrawCardHeader(ld, lp0, S, ink, muted, "Settings", "Display & Touch", "Privacy, opacity & screen calibration");
                ImGui::SetCursorScreenPos(ImVec2(lp0.x, lp0.y + 44.0f * S));
                if (DrawFlatToggleRow("##s_sp", "Protected Layer", "Hide from screencap", &cfg.streamproof, lw, S, cfg, g_eng.scroll_l)) {
                    g_eng.streamproof_flag.store(cfg.streamproof, std::memory_order_relaxed);
                }
                static const char* kPm[3] = { "Full Pill", "Stealth Dot", "Ghost" };
                DrawPillSegmentedBar("##s_pm", &cfg.pill_mode, kPm, 3, lw, S, cfg, g_eng.scroll_l);
                DrawFlatToggleRow("##s_td", "Touch Debug Dot", "Show live tap point", &cfg.show_touch_dot, lw, S, cfg, g_eng.scroll_l);
                if (DrawFlatToggleRow("##s_st", "Stretch Screen", "Aspect preset (auto-resets)", &cfg.stretch_enabled, lw, S, cfg, g_eng.scroll_l, false)) {
                    ApplyStretchScreenState(cfg.stretch_enabled, cfg.stretch_preset);
                }
                ImGui::Dummy(ImVec2(1.0f, 8.0f * S));
                DrawGlassSlider("##s_op", "Menu Opacity", &cfg.ui_alpha, 0.60f, 1.0f, "%.2f", lw, S, cfg, g_eng.scroll_l);
                static const char* kSp[3] = { "16:10 Wide", "4:3 Stretch", "iPad 4:3" };
                if (DrawPillSegmentedBar("##s_sp2", &cfg.stretch_preset, kSp, 3, lw, S, cfg, g_eng.scroll_l)) {
                    if (cfg.stretch_enabled) ApplyStretchScreenState(true, cfg.stretch_preset);
                }
                static const char* kRot[5] = { "Auto", "0°", "90°", "180°", "270°" };
                int ridx = cfg.touch_rot_override + 1;
                if (DrawPillSegmentedBar("##s_rt", &ridx, kRot, 5, lw, S, cfg, g_eng.scroll_l)) {
                    cfg.touch_rot_override = ridx - 1;
                }
            }
            ImGui::Dummy(ImVec2(1.0f, 8.0f * S));
        }
        ImGui::EndChild();

        // -----------------------------------------------------------------
        // RIGHT COLUMN CHILD (100% Unique Controls — ZERO Duplicates!)
        // -----------------------------------------------------------------
        ImGui::SetCursorScreenPos(rPanePos);
        ImGui::BeginChild("##dc_right", rPaneSz, false, ImGuiWindowFlags_NoBackground);
        {
            UpdateSmoothTouchScroll(g_eng.scroll_r, rPanePos, rPaneSz, S, cfg.active_page);
            ImDrawList* rd = ImGui::GetWindowDrawList();
            const float rw = std::max(140.0f * S, ImGui::GetContentRegionAvail().x - 4.0f * S);
            const float chipGap = 8.0f * S;
            const float chipW = (rw - chipGap) * 0.5f;

            auto draw_section_badge = [&](const char* heading, int active_cnt) {
                const ImVec2 hp = ImGui::GetCursorScreenPos();
                DrawUiText(rd, ImVec2(hp.x, hp.y + 3.0f * S), 14.0f * S, ink, heading, true);
                char abuf[24]; std::snprintf(abuf, sizeof(abuf), "%d Active", active_cnt);
                const ImVec2 asz = CalcFontSz(abuf, 11.4f * S, true);
                const float bw = asz.x + 16.0f * S, bh = 22.0f * S;
                const ImVec2 b0(hp.x + rw - bw, hp.y), b1(b0.x + bw, b0.y + bh);
                rd->AddRectFilled(b0, b1, WithAlphaU32(acc, (dark ? 0.24f : 0.14f) * op), bh * 0.5f);
                DrawUiText(rd, ImVec2(b0.x + 8.0f * S, b0.y + (bh - asz.y) * 0.5f), 11.4f * S, WithAlphaU32(acc, op), abuf, true);
                ImGui::SetCursorScreenPos(ImVec2(hp.x, hp.y + 30.0f * S));
            };

            auto chip_row = [&](const char* i1, const char* l1, bool* v1,
                                const char* i2, const char* l2, bool* v2) {
                const ImVec2 r0 = ImGui::GetCursorScreenPos();
                DrawStatusChip(i1, l1, v1, chipW, S, cfg, g_eng.scroll_r);
                if (i2 && v2) {
                    ImGui::SetCursorScreenPos(ImVec2(r0.x + chipW + chipGap, r0.y));
                    DrawStatusChip(i2, l2, v2, chipW, S, cfg, g_eng.scroll_r);
                }
                ImGui::SetCursorScreenPos(ImVec2(r0.x, r0.y + 36.0f * S));
            };

            if (cfg.active_page == 0) {
                // HOME RIGHT: Capture, Save & Debug Tools ONLY (unique to Home!)
                const ImVec2 rp0 = ImGui::GetCursorScreenPos();
                DrawCardHeader(rd, rp0, S, ink, muted, "Tools", "Capture & Config", "Screenshots, recording, config & debug dump");
                ImGui::SetCursorScreenPos(ImVec2(rp0.x, rp0.y + 44.0f * S));

                const float bh = 46.0f * S;
                const ImVec2 a0 = ImGui::GetCursorScreenPos();
                if (DrawActionPill("##h_shot", "Screenshot (PNG)", chipW, bh, S,
                                   WithAlphaU32(acc, op), IM_COL32(255, 255, 255, 255), 0, dark, op, g_eng.scroll_r)) {
                    TriggerRootScreenshot();
                }
                ImGui::SetCursorScreenPos(ImVec2(a0.x + chipW + chipGap, a0.y));
                const bool isRec = (g_eng.record_pid.load() > 0);
                if (DrawActionPill("##h_rec", isRec ? "Stop Record" : "Screen Record", chipW, bh, S,
                                   isRec ? WithAlphaU32(IM_COL32(226, 56, 72, 255), op) : trackBg,
                                   isRec ? IM_COL32(255, 255, 255, 255) : ink, border, dark, op, g_eng.scroll_r)) {
                    ToggleRootScreenRecord();
                }
                ImGui::SetCursorScreenPos(ImVec2(a0.x, a0.y + bh + 10.0f * S));
                const ImVec2 a1 = ImGui::GetCursorScreenPos();
                if (DrawActionPill("##h_sav", "Save Config", chipW, bh, S,
                                   mintBg, IM_COL32(18, 42, 26, 255), 0, dark, op, g_eng.scroll_r)) {
                    SaveConfigToFile(cfg);
                }
                ImGui::SetCursorScreenPos(ImVec2(a1.x + chipW + chipGap, a1.y));
                if (DrawActionPill("##h_dbg", "Save Diag Log", chipW, bh, S,
                                   trackBg, ink, border, dark, op, g_eng.scroll_r)) {
                    g_eng.dump_debug_req.store(true);
                }
                ImGui::SetCursorScreenPos(ImVec2(a1.x, a1.y + bh + 14.0f * S));

                const ImVec2 nt0 = ImGui::GetCursorScreenPos();
                const float nh = 68.0f * S;
                DrawStudioRect(rd, nt0, ImVec2(nt0.x + rw, nt0.y + nh), 12.0f * S,
                               WithAlphaU32(dark ? IM_COL32(34, 38, 52, 255) : IM_COL32(246, 248, 252, 255), 0.96f * op),
                               border, 1.0f, dark, op, false);
                DrawUiText(rd, ImVec2(nt0.x + 12.0f * S, nt0.y + 10.0f * S), 12.4f * S, ink, "Navigation & Shortcuts", true);
                DrawUiText(rd, ImVec2(nt0.x + 12.0f * S, nt0.y + 30.0f * S), 11.4f * S, muted, "Top tabs switch pages · Drag top corners to move", false);
                DrawUiText(rd, ImVec2(nt0.x + 12.0f * S, nt0.y + 46.0f * S), 11.4f * S, muted, "Bottom dots: Red=Close · Yellow=Save · Green=Shot", false);
                ImGui::SetCursorScreenPos(ImVec2(nt0.x, nt0.y + nh + 8.0f * S));
            } else if (cfg.active_page == 1) {
                // VISUALS RIGHT: Box Style Selector + Visuals Tuning ONLY (zero duplicate toggle chips!)
                const int vAct = (cfg.esp_enabled ? 1 : 0) + (cfg.esp_box ? 1 : 0) + (cfg.esp_skeleton ? 1 : 0) +
                                 (cfg.esp_line ? 1 : 0) + (cfg.esp_name ? 1 : 0) + (cfg.esp_distance ? 1 : 0) +
                                 (cfg.esp_filled_box ? 1 : 0) + (cfg.esp_alert ? 1 : 0) + (cfg.esp_threat_warn ? 1 : 0) +
                                 (cfg.crosshair_fov ? 1 : 0);
                draw_section_badge("Box Style & Tuning", vAct);

                static const char* kBoxStyles[3] = { "Corner", "Full Box", "3D Box" };
                DrawPillSegmentedBar("##v_bstyle", &cfg.esp_box_style, kBoxStyles, 3, rw, S, cfg, g_eng.scroll_r);

                DrawGlassSlider("##v_md", "Max Player Distance", &cfg.player_max_dist, 40.0f, 450.0f, "%.0f m", rw, S, cfg, g_eng.scroll_r);
                DrawGlassSlider("##v_st", "Skeleton Thickness",  &cfg.skel_thick, 1.0f, 3.5f, "%.1f px", rw, S, cfg, g_eng.scroll_r);

                {
                    const ImVec2 sp = ImGui::GetCursorScreenPos();
                    DrawUiText(rd, ImVec2(sp.x + 2.0f * S, sp.y), 12.2f * S, muted, "W2S Aspect Projection", true);
                    ImGui::SetCursorScreenPos(ImVec2(sp.x, sp.y + 18.0f * S));
                }
                static const char* kAsp[3] = { "Auto", "XFOV", "YFOV 16:9" };
                DrawPillSegmentedBar("##v_asp", &cfg.w2s_aspect_mode, kAsp, 3, rw, S, cfg, g_eng.scroll_r);

                {
                    const ImVec2 sp = ImGui::GetCursorScreenPos();
                    DrawUiText(rd, ImVec2(sp.x + 2.0f * S, sp.y), 12.2f * S, muted, "Snapline Anchor", true);
                    ImGui::SetCursorScreenPos(ImVec2(sp.x, sp.y + 18.0f * S));
                }
                static const char* kAnc[3] = { "Top", "Center", "Bottom" };
                DrawPillSegmentedBar("##v_anc", &cfg.esp_line_target, kAnc, 3, rw, S, cfg, g_eng.scroll_r);

                if (cfg.esp_threat_warn) {
                    DrawGlassSlider("##v_td", "Threat Alert Distance", &cfg.threat_dist_m, 10.0f, 80.0f, "%.0f m", rw, S, cfg, g_eng.scroll_r);
                }
                if (cfg.crosshair_fov) {
                    static const char* kCr[3] = { "Circle", "Plus (+)", "Ekis (X)" };
                    DrawPillSegmentedBar("##v_cr", &cfg.crosshair_type, kCr, 3, rw, S, cfg, g_eng.scroll_r);
                    DrawGlassSlider("##v_fr", "FOV Radius", &cfg.fov_radius, 40.0f, 400.0f, "%.0f px", rw, S, cfg, g_eng.scroll_r);
                }
            } else if (cfg.active_page == 2) {
                // LOOT RIGHT: Container Categories ("What to Open") + Loot Sliders ONLY (zero overlap with left!)
                const int lAct = (cfg.loot_cat_safes ? 1 : 0) + (cfg.loot_cat_crates ? 1 : 0) +
                                 (cfg.loot_cat_pc_cash ? 1 : 0) + (cfg.loot_cat_bags ? 1 : 0) +
                                 (cfg.loot_hide_ads ? 1 : 0) + (cfg.loot_show_spawn_spots ? 1 : 0);
                draw_section_badge("What to Open", lAct);
                chip_row("##lc_sf", "Safes & Drops", &cfg.loot_cat_safes,        "##lc_cr", "Weapon Boxes", &cfg.loot_cat_crates);
                chip_row("##lc_pc", "PC / Cash",     &cfg.loot_cat_pc_cash,      "##lc_bg", "Bags & Tools", &cfg.loot_cat_bags);
                chip_row("##lc_ad", "Hide in ADS",   &cfg.loot_hide_ads,         "##lc_sp", "Empty Spots",  &cfg.loot_show_spawn_spots);

                ImGui::Dummy(ImVec2(1.0f, 4.0f * S));
                DrawGlassSlider("##l_md", "Max Loot Distance", &cfg.loot_max_dist, 10.0f, 120.0f, "%.0f m", rw, S, cfg, g_eng.scroll_r);
                DrawGlassSlider("##l_mc", "Max Loot Labels",   &cfg.loot_max_shown, 4.0f, 40.0f, "%.0f items", rw, S, cfg, g_eng.scroll_r);
                DrawGlassSlider("##l_ts", "Loot Text Size",    &cfg.loot_text_size, 11.0f, 20.0f, "%.0f px", rw, S, cfg, g_eng.scroll_r);
            } else if (cfg.active_page == 3) {
                // RADAR RIGHT: Sizing & Range ONLY
                const ImVec2 rp0 = ImGui::GetCursorScreenPos();
                DrawCardHeader(rd, rp0, S, ink, muted, "Radar", "Sizing & Range", "Adjust radar coverage and diameter");
                ImGui::SetCursorScreenPos(ImVec2(rp0.x, rp0.y + 44.0f * S));
                DrawGlassSlider("##r_rg", "Radar Range",    &cfg.radar_range, 40.0f, 350.0f, "%.0f m", rw, S, cfg, g_eng.scroll_r);
                DrawGlassSlider("##r_sz", "Radar Diameter", &cfg.radar_size, 130.0f, 300.0f, "%.0f px", rw, S, cfg, g_eng.scroll_r);
            } else {
                // SETTINGS RIGHT: Theme Palette + Reset / Exit ONLY (no Save/Debug duplicates!)
                const ImVec2 rp0 = ImGui::GetCursorScreenPos();
                DrawCardHeader(rd, rp0, S, ink, muted, "Theme", "Palette & System", "Light Glass default or Dark Glass themes");
                ImGui::SetCursorScreenPos(ImVec2(rp0.x, rp0.y + 44.0f * S));

                static const char* kTh[THEME_COUNT] = { "Dawn", "Sky", "Night", "Amber", "Cyan", "Emerald", "Light Glass", "Sakura" };
                const float tGap = 6.0f * S, thW = (rw - tGap) * 0.5f, thH = 32.0f * S;
                for (int ti = 0; ti < THEME_COUNT; ti += 2) {
                    const ImVec2 r0 = ImGui::GetCursorScreenPos();
                    for (int k = 0; k < 2 && (ti + k) < THEME_COUNT; ++k) {
                        const int idx = ti + k;
                        const ImVec2 b0(r0.x + static_cast<float>(k) * (thW + tGap), r0.y);
                        const ImVec2 b1(b0.x + thW, b0.y + thH);
                        char tid[24]; std::snprintf(tid, sizeof(tid), "##s_th_%d", idx);
                        ImGui::SetCursorScreenPos(b0);
                        ImGui::InvisibleButton(tid, ImVec2(thW, thH));
                        if (IsScrollSafeTap(g_eng.scroll_r)) cfg.theme_id = idx;
                        const bool sel = (cfg.theme_id == idx);
                        const ImU32 ta = ThemeAccentCol(idx);
                        DrawStudioRect(rd, b0, b1, 9.0f * S, sel ? WithAlphaU32(ta, op) : trackBg,
                                       sel ? WithAlphaU32(ta, op) : border, 1.0f, dark, op, false);
                        rd->AddCircleFilled(ImVec2(b0.x + 12.0f * S, b0.y + thH * 0.5f), 4.0f * S,
                                            sel ? IM_COL32(255, 255, 255, 255) : ta, 14);
                        const ImVec2 tsz = CalcFontSz(kTh[idx], 11.8f * S, sel);
                        DrawUiText(rd, ImVec2(b0.x + 22.0f * S, b0.y + (thH - tsz.y) * 0.5f), 11.8f * S,
                                   sel ? IM_COL32(255, 255, 255, 255) : ink, kTh[idx], sel);
                    }
                    ImGui::SetCursorScreenPos(ImVec2(r0.x, r0.y + thH + 6.0f * S));
                }

                ImGui::Dummy(ImVec2(1.0f, 10.0f * S));
                const float ah = 42.0f * S;
                const ImVec2 b0ini = ImGui::GetCursorScreenPos();
                if (DrawActionPill("##s_rini", "Reload Profile", chipW, ah, S,
                                   trackBg, ink, border, dark, op, g_eng.scroll_r)) {
                    g_eng.reload_ini_req.store(true, std::memory_order_release);
                    g_eng.cfg_dirty.store(true, std::memory_order_release);
                }
                ImGui::SetCursorScreenPos(ImVec2(b0ini.x + chipW + chipGap, b0ini.y));
                const bool isSealed = g_eng.hook_sealed.load(std::memory_order_relaxed);
                if (DrawActionPill("##s_seal", isSealed ? "Hook Sealed" : "Seal Hook", chipW, ah, S,
                                   isSealed ? mintBg : trackBg,
                                   isSealed ? IM_COL32(18, 42, 26, 255) : ink,
                                   isSealed ? 0 : border, dark, op, g_eng.scroll_r)) {
                    if (!isSealed) {
                        g_eng.seal_hook_req.store(true, std::memory_order_release);
                        g_eng.cfg_dirty.store(true, std::memory_order_release);
                    }
                }
                ImGui::SetCursorScreenPos(ImVec2(b0ini.x, b0ini.y + ah + 8.0f * S));
                const ImVec2 b1 = ImGui::GetCursorScreenPos();
                if (DrawActionPill("##s_rst", "Reset Defaults", chipW, ah, S,
                                   trackBg, ink, border, dark, op, g_eng.scroll_r)) {
                    const int kt = cfg.theme_id, kr = cfg.touch_rot_override;
                    const float ka = cfg.ui_alpha;
                    cfg = OverlayConfig{};
                    cfg.menu_open = true; cfg.active_page = 4;
                    cfg.theme_id = kt; cfg.ui_alpha = ka; cfg.touch_rot_override = kr;
                    ApplyStretchScreenState(false, 0);
                    SetToast("Defaults restored");
                }
                ImGui::SetCursorScreenPos(ImVec2(b1.x + chipW + chipGap, b1.y));
                if (DrawActionPill("##s_exit", "Exit Menu", chipW, ah, S,
                                   WithAlphaU32(IM_COL32(220, 48, 66, 255), op), IM_COL32(255, 255, 255, 255), 0, dark, op, g_eng.scroll_r)) {
                    g_eng.exit_requested.store(true); g_eng.running.store(false);
                }
                ImGui::SetCursorScreenPos(ImVec2(b1.x, b1.y + ah + 8.0f * S));
            }
            ImGui::Dummy(ImVec2(1.0f, 8.0f * S));
        }
        ImGui::EndChild();

        // =================================================================
        // 3. BOTTOM FOOTER BAR (Page Dots | BYTE Signature | Traffic Dots)
        // =================================================================
        const float footMidY = bodyY1 + footerH * 0.5f;

        {
            float dx = pos.x + 22.0f * S;
            for (int i = 0; i < 5; ++i) {
                const bool sel = (cfg.active_page == i);
                const float dw = sel ? (18.0f * S) : (6.0f * S);
                const float dh = 6.0f * S;
                const ImVec2 dp0(dx, footMidY - dh * 0.5f), dp1(dx + dw, footMidY + dh * 0.5f);
                char did[24]; std::snprintf(did, sizeof(did), "##dc_fdot_%d", i);
                ImGui::SetCursorScreenPos(ImVec2(dx - 3.0f * S, footMidY - 10.0f * S));
                if (ImGui::InvisibleButton(did, ImVec2(dw + 6.0f * S, 20.0f * S))) cfg.active_page = i;
                d->AddRectFilled(dp0, dp1, sel ? WithAlphaU32(acc, op) : WithAlphaU32(acc, 0.30f * op), dh * 0.5f);
                dx += dw + 6.0f * S;
            }
        }

        {
            const char* ft = "Studio UI · Read-Only";
            const ImVec2 fsz = CalcFontSz(ft, 11.0f * S, false);
            DrawUiText(d, ImVec2(pos.x + (size.x - fsz.x) * 0.5f, footMidY - fsz.y * 0.5f), 11.0f * S,
                       WithAlphaU32(muted, 0.72f), ft, false);
        }

        {
            const float dotR = 5.5f * S, gap = 16.0f * S;
            const float rx = end.x - 24.0f * S;
            const ImVec2 cGreen(rx, footMidY);
            const ImVec2 cYellow(rx - gap, footMidY);
            const ImVec2 cRed(rx - gap * 2.0f, footMidY);

            ImGui::SetCursorScreenPos(ImVec2(cRed.x - 8.0f * S, footMidY - 10.0f * S));
            if (ImGui::InvisibleButton("##dc_tl_r", ImVec2(16.0f * S, 20.0f * S))) cfg.menu_open = false;
            d->AddCircleFilled(cRed, dotR, WithAlphaU32(IM_COL32(255, 95, 86, 255), op), 14);

            ImGui::SetCursorScreenPos(ImVec2(cYellow.x - 8.0f * S, footMidY - 10.0f * S));
            if (ImGui::InvisibleButton("##dc_tl_y", ImVec2(16.0f * S, 20.0f * S))) SaveConfigToFile(cfg);
            d->AddCircleFilled(cYellow, dotR, WithAlphaU32(IM_COL32(255, 189, 46, 255), op), 14);

            ImGui::SetCursorScreenPos(ImVec2(cGreen.x - 8.0f * S, footMidY - 10.0f * S));
            if (ImGui::InvisibleButton("##dc_tl_g", ImVec2(16.0f * S, 20.0f * S))) TriggerRootScreenshot();
            d->AddCircleFilled(cGreen, dotR, WithAlphaU32(IM_COL32(39, 201, 63, 255), op), 14);
        }
    }
    ImGui::End();
    ImGui::PopStyleVar(2);
}

static void RenderStudioUi(const WorldSnapshot& ws, float sw, float sh) {
    OverlayConfig cfg;
    { std::lock_guard<std::mutex> lk(g_eng.cfg_mtx); cfg = g_eng.cfg; }
    const float S = std::clamp(std::min(sw, sh) / 700.0f, 0.72f, 1.42f);
    RenderRadar2D(ws, cfg, sw, sh);
    RenderControlCenter(ws, cfg, sw, sh, S);
    DrawDynamicIsland(cfg, sw, sh, S);
    if (cfg.show_touch_dot) {
        std::lock_guard<std::mutex> lk(g_eng.touch_mtx);
        if (g_eng.touch_active) {
            ImGui::GetForegroundDrawList()->AddCircleFilled(
                ImVec2(g_eng.last_touch_x, g_eng.last_touch_y), 14.0f, IM_COL32(59, 130, 246, 220), 16);
        }
    }
    {
        std::lock_guard<std::mutex> lk(g_eng.cfg_mtx);
        if (std::memcmp(&g_eng.cfg, &cfg, sizeof(OverlayConfig)) != 0) {
            g_eng.cfg = cfg;
            g_eng.cfg_dirty.store(true, std::memory_order_release);
        }
    }
}

// =========================================================================
// EGL + GLES3 Render Thread
// =========================================================================
static void RenderThreadMain() {
    prctl(PR_SET_NAME, "RenderThread", 0, 0, 0);
    EGLDisplay dpy = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    if (dpy == EGL_NO_DISPLAY || !eglInitialize(dpy, nullptr, nullptr)) { g_eng.running.store(false); return; }

    const EGLint cfg_attr[] = {
        EGL_SURFACE_TYPE, EGL_WINDOW_BIT, EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT,
        EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_ALPHA_SIZE, 8, EGL_NONE
    };
    EGLConfig egl_cfg = nullptr; EGLint num_cfg = 0;
    if (!eglChooseConfig(dpy, cfg_attr, &egl_cfg, 1, &num_cfg) || num_cfg < 1) { eglTerminate(dpy); g_eng.running.store(false); return; }
    const EGLint ctx_attr[] = { EGL_CONTEXT_CLIENT_VERSION, 3, EGL_NONE };
    EGLContext ctx = eglCreateContext(dpy, egl_cfg, EGL_NO_CONTEXT, ctx_attr);
    if (ctx == EGL_NO_CONTEXT) { eglTerminate(dpy); g_eng.running.store(false); return; }

    EGLSurface egl_surf = EGL_NO_SURFACE;
    auto bind_win = [&](ANativeWindow* w) -> bool {
        if (egl_surf != EGL_NO_SURFACE) {
            eglMakeCurrent(dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
            eglDestroySurface(dpy, egl_surf);
            egl_surf = EGL_NO_SURFACE;
        }
        if (!w) return false;
        egl_surf = eglCreateWindowSurface(dpy, egl_cfg, w, nullptr);
        if (egl_surf == EGL_NO_SURFACE || !eglMakeCurrent(dpy, egl_surf, egl_surf, ctx)) return false;
        eglSwapInterval(dpy, 1);
        return true;
    };
    {
        std::lock_guard<std::mutex> lk(g_eng.win_mtx);
        if (!bind_win(g_eng.active_win)) { eglDestroyContext(dpy, ctx); eglTerminate(dpy); g_eng.running.store(false); return; }
    }

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.MouseDragThreshold = 4.0f;

    ImFontConfig fc; fc.FontDataOwnedByAtlas = false; fc.OversampleH = 2; fc.OversampleV = 1;
    g_eng.body_font  = io.Fonts->AddFontFromMemoryTTF(const_cast<unsigned char*>(StudioUI::RegularFontData), StudioUI::RegularFontDataSize, 24.0f, &fc);
    g_eng.title_font = io.Fonts->AddFontFromMemoryTTF(const_cast<unsigned char*>(StudioUI::HeadingFontData), StudioUI::HeadingFontDataSize, 26.0f, &fc);
    if (!g_eng.body_font) g_eng.body_font = io.Fonts->AddFontDefault();
    if (!g_eng.title_font) g_eng.title_font = g_eng.body_font;
    io.FontDefault = g_eng.body_font;
    ImGui::GetStyle().ScrollbarSize = 12.0f;
    ImGui::GetStyle().ScrollbarRounding = 6.0f;
    ImGui_ImplOpenGL3_Init("#version 300 es");

    // Shared read-only fd duplicated from ReaderThreadMain (single kernel handshake -> safe to seal!)
    byte_mem::Client cam_cli;
    auto try_attach_cam_cli = [&]() {
        if (cam_cli.IsOpen()) return;
        int sfd = g_eng.shared_drv_fd.exchange(-1, std::memory_order_acq_rel);
        if (sfd >= 0 && cam_cli.AdoptFd(sfd)) return;
        if (!g_eng.hook_sealed.load(std::memory_order_relaxed)) {
            if (!cam_cli.Open(g_eng.dev_path)) {
                const std::string fb = DC_STR("/dev/diag_ipc0");
                cam_cli.Open(fb);
            }
        }
    };
    try_attach_cam_cli();
    int32_t cam_cli_pid = 0;

    auto prev_tp = std::chrono::steady_clock::now();
    int idle_clean_frames = 0;
    while (g_eng.running.load(std::memory_order_relaxed)) {
        {
            std::lock_guard<std::mutex> lk(g_eng.win_mtx);
            if (g_eng.has_pending_win) {
                ANativeWindow* old = g_eng.active_win;
                g_eng.active_win = g_eng.pending_win;
                g_eng.pending_win = nullptr;
                g_eng.has_pending_win = false;
                bind_win(g_eng.active_win);
                if (old) ANativeWindow_release(old);
            }
        }
        const auto now_tp = std::chrono::steady_clock::now();
        io.DeltaTime = std::clamp(std::chrono::duration<float>(now_tp - prev_tp).count(), 1.0f / 240.0f, 0.1f);
        prev_tp = now_tp;
        const int w = g_eng.screen_w.load(std::memory_order_relaxed);
        const int h = g_eng.screen_h.load(std::memory_order_relaxed);
        io.DisplaySize = ImVec2(static_cast<float>(w), static_cast<float>(h));

        {
            std::vector<TouchEvent> evs;
            { std::lock_guard<std::mutex> lk(g_eng.touch_mtx); evs.swap(g_eng.touch_queue); }
            for (const auto& ev : evs) { io.AddMousePosEvent(ev.x, ev.y); io.AddMouseButtonEvent(0, ev.down); }
        }

        OverlayConfig cfg; { std::lock_guard<std::mutex> lk(g_eng.cfg_mtx); cfg = g_eng.cfg; }
        const bool any_visual_on = cfg.menu_open || cfg.esp_enabled || cfg.radar_enabled ||
                                   cfg.loot_containers || cfg.loot_items || cfg.loot_throwables ||
                                   cfg.esp_threat_warn || cfg.crosshair_fov || cfg.show_touch_dot ||
                                   (g_eng.record_pid.load(std::memory_order_relaxed) > 0);
        const bool had_touch = g_eng.touch_dirty.exchange(false, std::memory_order_acq_rel);
        const bool want_shot = g_eng.shot_requested.load(std::memory_order_relaxed);
        if (!any_visual_on && !had_touch && !want_shot) {
            if (++idle_clean_frames > 3) {
                // Screen is already clean (only static top pill): skip 120FPS GPU redraws, wake <10ms on touch!
                for (int sl = 0; sl < 12 && g_eng.running.load(std::memory_order_relaxed); ++sl) {
                    if (g_eng.touch_dirty.load(std::memory_order_acquire) ||
                        g_eng.shot_requested.load(std::memory_order_relaxed) ||
                        g_eng.cfg_dirty.load(std::memory_order_relaxed)) break;
                    std::this_thread::sleep_for(std::chrono::milliseconds(10));
                }
                continue;
            }
        } else {
            idle_clean_frames = 0;
        }

        WorldSnapshot ws; { std::lock_guard<std::mutex> lk(g_eng.snap_mtx); ws = g_eng.snap; }
        // Refresh live camera right before projection -> eliminates 15-35ms turn/flick delay!
        if (any_visual_on && ws.gworld != 0) {
            const int32_t lpid = g_eng.live_pid.load(std::memory_order_relaxed);
            const uint64_t lcm = g_eng.live_cam_mgr.load(std::memory_order_acquire);
            if (lpid > 0 && IsValidPtr(lcm)) {
                try_attach_cam_cli();
                if (cam_cli.IsOpen()) {
                    if (lpid != cam_cli_pid) { cam_cli.SetTargetPid(lpid); cam_cli_pid = lpid; }
                    Ue4Camera fresh_cam{};
                    fresh_cam.aspect_constraint = g_eng.live_cam_aspect.load(std::memory_order_relaxed);
                    const uint64_t p1 = g_eng.live_cam_pov_primary.load(std::memory_order_relaxed);
                    const uint64_t p2 = g_eng.live_cam_pov_fallback.load(std::memory_order_relaxed);
                    if (ReadValidPov(cam_cli, lcm, p1, fresh_cam) || ReadValidPov(cam_cli, lcm, p2, fresh_cam)) {
                        ws.cam = fresh_cam;
                    }
                    // Render-time micro-extrapolation (bridges Reader pose capture -> EGL swap; capped <= 55cm so stops never overshoot!)
                    const float render_dt = std::clamp(std::chrono::duration<float>(now_tp - ws.snap_tp).count(), 0.0f, 0.075f);
                    if (render_dt > 0.001f) {
                        for (auto& e : ws.entities) {
                            if (e.kind != ACTOR_CHARACTER) continue;
                            const float spd2 = e.vel.x*e.vel.x + e.vel.y*e.vel.y + e.vel.z*e.vel.z;
                            if (spd2 < 25.0f || spd2 > (750.0f * 750.0f)) continue;
                            float dx = e.vel.x * render_dt, dy = e.vel.y * render_dt, dz = e.vel.z * render_dt;
                            const float step = std::sqrt(dx*dx + dy*dy + dz*dz);
                            if (step > 55.0f) { const float s = 55.0f / step; dx *= s; dy *= s; dz *= s; }
                            e.pos.x += dx; e.pos.y += dy; e.pos.z += dz;
                            if (e.has_head_bone) { e.head_pos.x += dx; e.head_pos.y += dy; e.head_pos.z += dz; }
                            if (e.has_foot_bone) { e.foot_pos.x += dx; e.foot_pos.y += dy; e.foot_pos.z += dz; }
                            for (int bi = 0; bi < e.bone_seg_count; ++bi) {
                                e.bone_segs[bi].a.x += dx; e.bone_segs[bi].a.y += dy; e.bone_segs[bi].a.z += dz;
                                e.bone_segs[bi].b.x += dx; e.bone_segs[bi].b.y += dy; e.bone_segs[bi].b.z += dz;
                            }
                        }
                    }
                }
            }
        }

        ImGui_ImplOpenGL3_NewFrame();
        ImGui::NewFrame();
        RenderArenaBreakoutEsp(ws, cfg, static_cast<float>(w), static_cast<float>(h));
        RenderStudioUi(ws, static_cast<float>(w), static_cast<float>(h));
        ImGui::Render();

        glViewport(0, 0, w, h);
        glClearColor(0.0f, 0.0f, 0.0f, 0.0f);
        glClear(GL_COLOR_BUFFER_BIT);
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());

        if (g_eng.shot_requested.exchange(false, std::memory_order_acq_rel)) {
            const bool inc = !cfg.streamproof;
            std::vector<uint8_t> flipped;
            if (inc && w > 0 && h > 0 && w <= 4096 && h <= 4096) {
                const size_t rb = static_cast<size_t>(w) * 4u;
                std::vector<uint8_t> raw(rb * static_cast<size_t>(h));
                glFinish();
                glPixelStorei(GL_PACK_ALIGNMENT, 1);
                glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, raw.data());
                flipped.resize(raw.size());
                for (int row = 0; row < h; ++row) {
                    std::memcpy(flipped.data() + static_cast<size_t>(row) * rb,
                                raw.data() + static_cast<size_t>(h - 1 - row) * rb, rb);
                }
            }
            std::lock_guard<std::mutex> lk(g_eng.shot_mtx);
            g_eng.shot_w = w; g_eng.shot_h = h; g_eng.shot_include_overlay = inc;
            g_eng.shot_rgba.swap(flipped);
            g_eng.shot_ready = true;
        }
        eglSwapBuffers(dpy, egl_surf);
    }

    const pid_t rec = g_eng.record_pid.exchange(-1);
    if (rec > 0) { kill(rec, SIGINT); int st = 0; waitpid(rec, &st, 0); }
    ImGui_ImplOpenGL3_Shutdown();
    ImGui::DestroyContext();
    if (egl_surf != EGL_NO_SURFACE) {
        eglMakeCurrent(dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
        eglDestroySurface(dpy, egl_surf);
    }
    eglDestroyContext(dpy, ctx);
    eglTerminate(dpy);
    std::lock_guard<std::mutex> lk(g_eng.win_mtx);
    if (g_eng.active_win)  { ANativeWindow_release(g_eng.active_win);  g_eng.active_win = nullptr; }
    if (g_eng.pending_win) { ANativeWindow_release(g_eng.pending_win); g_eng.pending_win = nullptr; }
}

} // namespace

extern "C" {

JNIEXPORT jint JNICALL Java_DisplayCompositorHost_nativeStart(
    JNIEnv* env, jclass, jstring jdev, jobject jsurface, jint w, jint h, jint rot) {
    if (g_eng.running.load()) return 0;
    const char* cdev = env->GetStringUTFChars(jdev, nullptr);
    g_eng.dev_path = cdev ? cdev : "";
    if (cdev) env->ReleaseStringUTFChars(jdev, cdev);
    {
        std::lock_guard<std::mutex> lk(g_eng.cfg_mtx);
        LoadConfigFromFile(g_eng.cfg);
        g_eng.streamproof_flag.store(g_eng.cfg.streamproof, std::memory_order_relaxed);
    }
    ANativeWindow* win = ANativeWindow_fromSurface(env, jsurface);
    if (!win) return -1;
    g_eng.screen_w.store(w); g_eng.screen_h.store(h); g_eng.display_rot.store(rot);
    { std::lock_guard<std::mutex> lk(g_eng.win_mtx); g_eng.active_win = win; g_eng.pending_win = nullptr; g_eng.has_pending_win = false; }
    g_eng.exit_requested.store(false);
    g_eng.running.store(true);
    g_eng.touch_thread  = std::thread(TouchThreadMain);
    g_eng.reader_thread = std::thread(ReaderThreadMain);
    g_eng.render_thread = std::thread(RenderThreadMain);
    return 0;
}

JNIEXPORT void JNICALL Java_DisplayCompositorHost_nativeSwapSurface(
    JNIEnv* env, jclass, jobject jsurface, jint w, jint h, jint rot) {
    ANativeWindow* win = ANativeWindow_fromSurface(env, jsurface);
    if (!win) return;
    g_eng.screen_w.store(w); g_eng.screen_h.store(h); g_eng.display_rot.store(rot);
    std::lock_guard<std::mutex> lk(g_eng.win_mtx);
    if (g_eng.pending_win) ANativeWindow_release(g_eng.pending_win);
    g_eng.pending_win = win; g_eng.has_pending_win = true;
}

JNIEXPORT void JNICALL Java_DisplayCompositorHost_nativeStop(JNIEnv*, jclass) {
    g_eng.running.store(false);
    if (g_eng.render_thread.joinable()) g_eng.render_thread.join();
    if (g_eng.reader_thread.joinable()) g_eng.reader_thread.join();
    if (g_eng.touch_thread.joinable())  g_eng.touch_thread.join();
    {
        int rem = g_eng.shared_drv_fd.exchange(-1, std::memory_order_acq_rel);
        if (rem >= 0) ::close(rem);
    }
    g_eng.seal_hook_req.store(false, std::memory_order_relaxed);
    if (g_eng.stretch_applied.exchange(false)) { const std::string c = DC_STR("wm size reset >/dev/null 2>&1"); std::system(c.c_str()); }
}

JNIEXPORT jboolean JNICALL Java_DisplayCompositorHost_nativeIsRunning(JNIEnv*, jclass) {
    return g_eng.running.load() ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jboolean JNICALL Java_DisplayCompositorHost_nativeIsProtected(JNIEnv*, jclass) {
    return g_eng.streamproof_flag.load(std::memory_order_relaxed) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jbyteArray JNICALL Java_DisplayCompositorHost_nativeTakeFrame(
    JNIEnv* env, jclass, jintArray jmeta) {
    std::vector<uint8_t> rgba;
    int w = 0, h = 0; bool inc = true;
    {
        std::lock_guard<std::mutex> lk(g_eng.shot_mtx);
        if (!g_eng.shot_ready) return nullptr;
        g_eng.shot_ready = false;
        w = g_eng.shot_w; h = g_eng.shot_h; inc = g_eng.shot_include_overlay;
        rgba.swap(g_eng.shot_rgba);
    }
    if (jmeta && env->GetArrayLength(jmeta) >= 3) {
        jint meta[3] = { w, h, inc ? 1 : 0 };
        env->SetIntArrayRegion(jmeta, 0, 3, meta);
    }
    const jsize len = static_cast<jsize>(rgba.size());
    jbyteArray out = env->NewByteArray(len);
    if (out && len > 0) env->SetByteArrayRegion(out, 0, len, reinterpret_cast<const jbyte*>(rgba.data()));
    return out;
}

JNIEXPORT void JNICALL Java_DisplayCompositorHost_nativeNotifyToast(
    JNIEnv* env, jclass, jstring jmsg) {
    if (!jmsg) return;
    const char* cmsg = env->GetStringUTFChars(jmsg, nullptr);
    if (cmsg) { SetToast(cmsg, 3000); env->ReleaseStringUTFChars(jmsg, cmsg); }
}

} // extern "C"
