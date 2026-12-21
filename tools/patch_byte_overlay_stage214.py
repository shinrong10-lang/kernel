#!/usr/bin/env python3
"""Upgrade overlay/byte_overlay.cpp (Stage 2.13) -> Stage 2.14 (Live codm_offsets.ini + Reload UI + Strict All-OFF Boot)."""
import sys, os, re

path = sys.argv[1] if len(sys.argv) > 1 else "overlay/byte_overlay.cpp"
if not os.path.exists(path):
    sys.exit(f"[ERROR] {path} not found.")

with open(path, "r", encoding="utf-8") as f:
    bov = f.read()

if "kCodmOffsetsIniPath" in bov:
    print(f"[OK] {path} already has Stage 2.14 runtime codm_offsets.ini support.")
    sys.exit(0)

bov = bov.replace(
    "// Stage 2.13 - External LUV/EUN StudioUI (v3.3 COW Native Aim Assist +0x66BD7F0 + Soft Aimlock + BR Skills)",
    "// Stage 2.14 - External LUV/EUN StudioUI (Runtime codm_offsets.ini + Strict All-OFF Boot + v3.3 COW)"
)
bov = bov.replace("=== BYTE Stage 2.13 Live Probe (v3.3 COW) ===", "=== BYTE Stage 2.14 Live Probe (v3.3 COW + Auto-Offsets INI) ===")
bov = bov.replace("Stage 2.13 - v3.3 COW External Engine", "Stage 2.14 - Auto-Offsets (All-OFF Boot)")
bov = bov.replace("static constexpr int kConfigVersion = 33;", "static constexpr int kConfigVersion = 35;")

runtime_codm_struct = r"""static constexpr const char* kCodmOffsetsIniPath = "/data/local/tmp/codm_offsets.ini";

struct RuntimeCodmOffsets {
    bool ini_loaded = false;
    std::string target_pkg;
    std::string game_ver;

    uint64_t rva_match_game_slot    = codm::kRvaMatchGameTypeInfoSlot;
    uint64_t il2cpp_static_fields   = codm::kIl2CppStaticFieldsOff;
    uint64_t match_game_static_off  = codm::kMatchGameStaticOff;
    uint64_t rva_local_pawn_slot    = codm::kRvaLocalPawnTypeInfoSlot;
    uint64_t local_pawn_ctrl_field  = codm::kLocalPawnCtrlFieldOff;
    uint64_t rva_native_main_cam    = codm::kRvaNativeMainCameraSlot;
    uint64_t native_cam_vp_off      = codm::kNativeCamVpMatrixOff;

    uint32_t tr_access_off          = codm::kTransformAccessOff;
    uint32_t tr_matrices_off        = codm::kTransformMatricesOff;
    uint32_t tr_indices_off         = codm::kTransformIndicesOff;
    uint32_t tr_matrix_stride       = codm::kTransformMatrixStride;

    uint64_t base_enemy_pawns       = codm::kBaseGameEnemyPawns;
    uint64_t base_all_vehicles      = codm::kBaseGameAllVehicles;

    uint64_t pawn_attackable_info   = codm::kPawnAttackableInfo;
    uint64_t pawn_melee_radius      = codm::kPawnMeleeRadius;
    uint64_t pawn_collider_list     = codm::kPawnColliderList;
    uint64_t pawn_bounds_x          = codm::kPawnBoundsX;
    uint64_t pawn_bounds_y          = codm::kPawnBoundsY;
    uint64_t pawn_bounds_z          = codm::kPawnBoundsZ;
    uint64_t pawn_head_bone         = codm::kPawnHeadBone;
    uint64_t pawn_is_alive          = codm::kPawnIsAlive;
    uint64_t pawn_is_bot            = codm::kPawnIsBot;
    uint64_t pawn_player_info       = codm::kPawnPlayerInfo;
    uint64_t pawn_mesh              = codm::kPawnMesh;
    uint64_t pawn_spine_bone        = codm::kPawnSpineBone;
    uint64_t pawn_neck_bone         = codm::kPawnNeckBone;
    uint64_t pawn_hips_bone         = codm::kPawnHipsBone;
    uint64_t pawn_left_ankle_bone   = codm::kPawnLeftAnkleBone;
    uint64_t pawn_right_ankle_bone  = codm::kPawnRightAnkleBone;

    uint64_t attack_health          = codm::kAttackHealth;
    uint64_t attack_max_health      = codm::kAttackMaxHealth;

    uint64_t info_is_dead           = codm::kInfoIsPlayerDead;
    uint64_t info_player_id         = codm::kInfoPlayerId;
    uint64_t info_team_id           = codm::kInfoTeamId;
    uint64_t info_nick_name         = codm::kInfoNickName;
    uint64_t info_ladder_level      = codm::kInfoLadderLevel;
    uint64_t info_ult_skill_id      = codm::kInfoUltSkillId;
    uint64_t info_wildcard_skill_id = codm::kInfoWildCardSkillId;
    uint64_t info_small_skill_id    = codm::kInfoSmallSkillId;

    uint64_t rva_get_ult_skill      = codm::kRvaGetUltSkillId;
    uint64_t rva_get_chip_ult_skill = codm::kRvaGetChipUltSkillId;
    uint64_t rva_get_wildcard_skill = codm::kRvaGetWildCardSkillId;
    uint64_t rva_get_small_skill    = codm::kRvaGetSmallUltSkillId;

    uint32_t pawn_aim_rot0          = codm::kPawnAimRot0;
    uint32_t pawn_aim_rot1          = codm::kPawnAimRot1;
    uint32_t pawn_aim_rot2          = codm::kPawnAimRot2;
    uint32_t pawn_aim_rot3          = codm::kPawnAimRot3;

    uint64_t rva_pawn_cur_weapon    = codm::kRvaPawnGetCurrentWeapon;
    uint64_t rva_pawn_set_aim_rot   = codm::kRvaPawnSetAimRotation;
    uint64_t rva_pawn_is_aiming     = codm::kRvaPawnIsAiming;
    uint64_t rva_pawn_is_firing     = codm::kRvaPawnGetIsFiring;
    uint64_t rva_get_assit_speed    = codm::kRvaGetAssitAimSpeed;
    uint64_t rva_get_assit_impl     = codm::kRvaGetAssitAimSpeedImpl;
    uint64_t rva_weapon_firing_impl = codm::kRvaWeaponIsFiringImpl;

    uint64_t collider_box_x         = codm::kColliderBoxX;
    uint64_t collider_box_y         = codm::kColliderBoxY;
    uint64_t collider_box_z         = codm::kColliderBoxZ;
    uint64_t collider_hit_group     = codm::kColliderHitGroup;
};

static RuntimeCodmOffsets g_co{};
static std::atomic<bool> g_reload_codm_ini{false};

static bool LoadCodmOffsetsIni(const char* path, RuntimeCodmOffsets& o) {
    std::ifstream f(path);
    if (!f.is_open()) return false;
    RuntimeCodmOffsets tmp{};
    int loaded = 0;
    std::string line;
    while (std::getline(f, line)) {
        const size_t hash = line.find('#');
        if (hash != std::string::npos) line.resize(hash);
        const size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        auto trim = [](std::string s) {
            while (!s.empty() && (s.front() == ' ' || s.front() == '\t' || s.front() == '\r')) s.erase(s.begin());
            while (!s.empty() && (s.back()  == ' ' || s.back()  == '\t' || s.back()  == '\r')) s.pop_back();
            return s;
        };
        const std::string k = trim(line.substr(0, eq));
        const std::string v = trim(line.substr(eq + 1));
        if (k.empty() || v.empty()) continue;
        if (k == "TargetPackage") { tmp.target_pkg = v; continue; }
        if (k == "GameVersion")   { tmp.game_ver   = v; continue; }
        char* endp = nullptr;
        const uint64_t uv = std::strtoull(v.c_str(), &endp, 0);
        if (endp == v.c_str()) continue;
        if (k == "kRvaMatchGameTypeInfoSlot" && uv) { tmp.rva_match_game_slot = uv; ++loaded; }
        else if (k == "kIl2CppStaticFieldsOff" && uv) { tmp.il2cpp_static_fields = uv; ++loaded; }
        else if (k == "kMatchGameStaticOff") { tmp.match_game_static_off = uv; ++loaded; }
        else if (k == "kRvaLocalPawnTypeInfoSlot" && uv) { tmp.rva_local_pawn_slot = uv; ++loaded; }
        else if (k == "kLocalPawnCtrlFieldOff" && uv) { tmp.local_pawn_ctrl_field = uv; ++loaded; }
        else if (k == "kRvaNativeMainCameraSlot" && uv) { tmp.rva_native_main_cam = uv; ++loaded; }
        else if (k == "kNativeCamVpMatrixOff" && uv) { tmp.native_cam_vp_off = uv; ++loaded; }
        else if (k == "kTransformAccessOff" && uv) { tmp.tr_access_off = static_cast<uint32_t>(uv); ++loaded; }
        else if (k == "kTransformMatricesOff" && uv) { tmp.tr_matrices_off = static_cast<uint32_t>(uv); ++loaded; }
        else if (k == "kTransformIndicesOff" && uv) { tmp.tr_indices_off = static_cast<uint32_t>(uv); ++loaded; }
        else if (k == "kTransformMatrixStride" && uv) { tmp.tr_matrix_stride = static_cast<uint32_t>(uv); ++loaded; }
        else if (k == "kBaseGameEnemyPawns" && uv) { tmp.base_enemy_pawns = uv; ++loaded; }
        else if (k == "kBaseGameAllVehicles" && uv) { tmp.base_all_vehicles = uv; ++loaded; }
        else if (k == "kPawnAttackableInfo" && uv) { tmp.pawn_attackable_info = uv; ++loaded; }
        else if (k == "kPawnMeleeRadius" && uv) { tmp.pawn_melee_radius = uv; ++loaded; }
        else if (k == "kPawnColliderList" && uv) { tmp.pawn_collider_list = uv; ++loaded; }
        else if (k == "kPawnBoundsX" && uv) { tmp.pawn_bounds_x = uv; ++loaded; }
        else if (k == "kPawnBoundsY" && uv) { tmp.pawn_bounds_y = uv; ++loaded; }
        else if (k == "kPawnBoundsZ" && uv) { tmp.pawn_bounds_z = uv; ++loaded; }
        else if (k == "kPawnHeadBone" && uv) { tmp.pawn_head_bone = uv; ++loaded; }
        else if (k == "kPawnIsAlive" && uv) { tmp.pawn_is_alive = uv; ++loaded; }
        else if (k == "kPawnIsBot" && uv) { tmp.pawn_is_bot = uv; ++loaded; }
        else if (k == "kPawnPlayerInfo" && uv) { tmp.pawn_player_info = uv; ++loaded; }
        else if (k == "kPawnMesh" && uv) { tmp.pawn_mesh = uv; ++loaded; }
        else if (k == "kPawnSpineBone" && uv) { tmp.pawn_spine_bone = uv; ++loaded; }
        else if (k == "kPawnNeckBone" && uv) { tmp.pawn_neck_bone = uv; ++loaded; }
        else if (k == "kPawnHipsBone" && uv) { tmp.pawn_hips_bone = uv; ++loaded; }
        else if (k == "kPawnLeftAnkleBone" && uv) { tmp.pawn_left_ankle_bone = uv; ++loaded; }
        else if (k == "kPawnRightAnkleBone" && uv) { tmp.pawn_right_ankle_bone = uv; ++loaded; }
        else if (k == "kAttackHealth" && uv) { tmp.attack_health = uv; ++loaded; }
        else if (k == "kAttackMaxHealth" && uv) { tmp.attack_max_health = uv; ++loaded; }
        else if (k == "kInfoIsPlayerDead" && uv) { tmp.info_is_dead = uv; ++loaded; }
        else if (k == "kInfoPlayerId" && uv) { tmp.info_player_id = uv; ++loaded; }
        else if (k == "kInfoTeamId" && uv) { tmp.info_team_id = uv; ++loaded; }
        else if (k == "kInfoNickName" && uv) { tmp.info_nick_name = uv; ++loaded; }
        else if (k == "kInfoLadderLevel" && uv) { tmp.info_ladder_level = uv; ++loaded; }
        else if (k == "kInfoUltSkillId" && uv) { tmp.info_ult_skill_id = uv; ++loaded; }
        else if (k == "kInfoWildCardSkillId" && uv) { tmp.info_wildcard_skill_id = uv; ++loaded; }
        else if (k == "kInfoSmallSkillId" && uv) { tmp.info_small_skill_id = uv; ++loaded; }
        else if (k == "kRvaGetUltSkillId" && uv) { tmp.rva_get_ult_skill = uv; ++loaded; }
        else if (k == "kRvaGetChipUltSkillId" && uv) { tmp.rva_get_chip_ult_skill = uv; ++loaded; }
        else if (k == "kRvaGetWildCardSkillId" && uv) { tmp.rva_get_wildcard_skill = uv; ++loaded; }
        else if (k == "kRvaGetSmallUltSkillId" && uv) { tmp.rva_get_small_skill = uv; ++loaded; }
        else if (k == "kPawnAimRot0" && uv) { tmp.pawn_aim_rot0 = static_cast<uint32_t>(uv); ++loaded; }
        else if (k == "kPawnAimRot1" && uv) { tmp.pawn_aim_rot1 = static_cast<uint32_t>(uv); ++loaded; }
        else if (k == "kPawnAimRot2" && uv) { tmp.pawn_aim_rot2 = static_cast<uint32_t>(uv); ++loaded; }
        else if (k == "kPawnAimRot3" && uv) { tmp.pawn_aim_rot3 = static_cast<uint32_t>(uv); ++loaded; }
        else if (k == "kRvaPawnGetCurrentWeapon" && uv) { tmp.rva_pawn_cur_weapon = uv; ++loaded; }
        else if (k == "kRvaPawnSetAimRotation" && uv) { tmp.rva_pawn_set_aim_rot = uv; ++loaded; }
        else if (k == "kRvaPawnIsAiming" && uv) { tmp.rva_pawn_is_aiming = uv; ++loaded; }
        else if (k == "kRvaPawnGetIsFiring" && uv) { tmp.rva_pawn_is_firing = uv; ++loaded; }
        else if (k == "kRvaGetAssitAimSpeed" && uv) { tmp.rva_get_assit_speed = uv; ++loaded; }
        else if (k == "kRvaGetAssitAimSpeedImpl" && uv) { tmp.rva_get_assit_impl = uv; ++loaded; }
        else if (k == "kRvaWeaponIsFiringImpl" && uv) { tmp.rva_weapon_firing_impl = uv; ++loaded; }
        else if (k == "kColliderBoxX" && uv) { tmp.collider_box_x = uv; ++loaded; }
        else if (k == "kColliderBoxY" && uv) { tmp.collider_box_y = uv; ++loaded; }
        else if (k == "kColliderBoxZ" && uv) { tmp.collider_box_z = uv; ++loaded; }
        else if (k == "kColliderHitGroup" && uv) { tmp.collider_hit_group = uv; ++loaded; }
    }
    tmp.ini_loaded = (loaded >= 5);
    if (tmp.ini_loaded) {
        o = tmp;
    }
    return tmp.ini_loaded;
}

static int32_t FindCodmPidAuto(const RuntimeCodmOffsets& o) {
    if (!o.target_pkg.empty()) {
        int32_t p = byte_mem::Client::FindPidByPackage(o.target_pkg.c_str());
        if (p > 0) return p;
    }
    static const char* kPkgs[] = {
        "com.garena.game.codm",
        "com.activision.callofduty.shooter",
        "com.vng.codmvn",
        "com.tencent.tmgp.cod"
    };
    for (const char* pkg : kPkgs) {
        int32_t p = byte_mem::Client::FindPidByPackage(pkg);
        if (p > 0) return p;
    }
    return -1;
}
"""

anchor = 'static constexpr const char* kConfigPath = "/data/local/tmp/.sys_cfg.dat";'
assert anchor in bov, "Expected kConfigPath anchor not found"
bov = bov.replace(anchor, anchor + "\n\n" + runtime_codm_struct, 1)

# Enforce strict All-OFF feature defaults inside CODM struct OverlayConfig (no auto-ON toggles on boot!)
m_cfg = re.search(r"(struct\s+OverlayConfig\s*\{)(.*?)(\};)", bov, flags=re.DOTALL)
if m_cfg:
    cfg_body = m_cfg.group(2)
    # Turn all feature/ESP/Aim/Hitbox/Stretch bool defaults OFF, preserving non-feature UI prefs if any
    keep_true = {"radar_rotate", "esp_show_bots"}
    def force_off(m):
        name = m.group(1)
        if name in keep_true:
            return m.group(0)
        return f"bool {name} = false;"
    cfg_body = re.sub(r"bool\s+(\w+)\s*=\s*true\s*;", force_off, cfg_body)
    bov = bov[:m_cfg.start(2)] + cfg_body + bov[m_cfg.end(2):]

marker = "static int32_t FindCodmPidAuto(const RuntimeCodmOffsets& o)"
idx = bov.index(marker)
head, tail = bov[:idx], bov[idx:]

for old_k, new_k in [
    ("codm::kRvaMatchGameTypeInfoSlot", "g_co.rva_match_game_slot"),
    ("codm::kIl2CppStaticFieldsOff",    "g_co.il2cpp_static_fields"),
    ("codm::kMatchGameStaticOff",       "g_co.match_game_static_off"),
    ("codm::kRvaLocalPawnTypeInfoSlot", "g_co.rva_local_pawn_slot"),
    ("codm::kLocalPawnCtrlFieldOff",    "g_co.local_pawn_ctrl_field"),
    ("codm::kRvaNativeMainCameraSlot",  "g_co.rva_native_main_cam"),
    ("codm::kNativeCamVpMatrixOff",     "g_co.native_cam_vp_off"),
    ("codm::kTransformAccessOff",       "g_co.tr_access_off"),
    ("codm::kTransformMatricesOff",     "g_co.tr_matrices_off"),
    ("codm::kTransformIndicesOff",      "g_co.tr_indices_off"),
    ("codm::kTransformMatrixStride",    "g_co.tr_matrix_stride"),
    ("codm::kBaseGameEnemyPawns",       "g_co.base_enemy_pawns"),
    ("codm::kBaseGameAllVehicles",      "g_co.base_all_vehicles"),
    ("codm::kPawnAttackableInfo",       "g_co.pawn_attackable_info"),
    ("codm::kPawnMeleeRadius",          "g_co.pawn_melee_radius"),
    ("codm::kPawnColliderList",         "g_co.pawn_collider_list"),
    ("codm::kPawnBoundsX",              "g_co.pawn_bounds_x"),
    ("codm::kPawnBoundsY",              "g_co.pawn_bounds_y"),
    ("codm::kPawnBoundsZ",              "g_co.pawn_bounds_z"),
    ("codm::kPawnHeadBone",             "g_co.pawn_head_bone"),
    ("codm::kPawnIsAlive",              "g_co.pawn_is_alive"),
    ("codm::kPawnIsBot",                "g_co.pawn_is_bot"),
    ("codm::kPawnPlayerInfo",           "g_co.pawn_player_info"),
    ("codm::kPawnMesh",                 "g_co.pawn_mesh"),
    ("codm::kPawnSpineBone",            "g_co.pawn_spine_bone"),
    ("codm::kPawnNeckBone",             "g_co.pawn_neck_bone"),
    ("codm::kPawnHipsBone",             "g_co.pawn_hips_bone"),
    ("codm::kPawnLeftAnkleBone",        "g_co.pawn_left_ankle_bone"),
    ("codm::kPawnRightAnkleBone",       "g_co.pawn_right_ankle_bone"),
    ("codm::kAttackHealth",             "g_co.attack_health"),
    ("codm::kAttackMaxHealth",          "g_co.attack_max_health"),
    ("codm::kInfoIsPlayerDead",         "g_co.info_is_dead"),
    ("codm::kInfoPlayerId",             "g_co.info_player_id"),
    ("codm::kInfoTeamId",               "g_co.info_team_id"),
    ("codm::kInfoNickName",             "g_co.info_nick_name"),
    ("codm::kInfoLadderLevel",          "g_co.info_ladder_level"),
    ("codm::kInfoUltSkillId",           "g_co.info_ult_skill_id"),
    ("codm::kInfoWildCardSkillId",      "g_co.info_wildcard_skill_id"),
    ("codm::kInfoSmallSkillId",         "g_co.info_small_skill_id"),
    ("codm::kRvaGetUltSkillId",         "g_co.rva_get_ult_skill"),
    ("codm::kRvaGetChipUltSkillId",     "g_co.rva_get_chip_ult_skill"),
    ("codm::kRvaGetWildCardSkillId",    "g_co.rva_get_wildcard_skill"),
    ("codm::kRvaGetSmallUltSkillId",    "g_co.rva_get_small_skill"),
    ("codm::kPawnAimRot0",              "g_co.pawn_aim_rot0"),
    ("codm::kPawnAimRot1",              "g_co.pawn_aim_rot1"),
    ("codm::kPawnAimRot2",              "g_co.pawn_aim_rot2"),
    ("codm::kPawnAimRot3",              "g_co.pawn_aim_rot3"),
    ("codm::kRvaPawnGetCurrentWeapon",  "g_co.rva_pawn_cur_weapon"),
    ("codm::kRvaPawnSetAimRotation",    "g_co.rva_pawn_set_aim_rot"),
    ("codm::kRvaPawnIsAiming",          "g_co.rva_pawn_is_aiming"),
    ("codm::kRvaPawnGetIsFiring",       "g_co.rva_pawn_is_firing"),
    ("codm::kRvaGetAssitAimSpeedImpl",  "g_co.rva_get_assit_impl"),
    ("codm::kRvaGetAssitAimSpeed",      "g_co.rva_get_assit_speed"),
    ("codm::kRvaWeaponIsFiringImpl",    "g_co.rva_weapon_firing_impl"),
    ("codm::kColliderBoxX",             "g_co.collider_box_x"),
    ("codm::kColliderBoxY",             "g_co.collider_box_y"),
    ("codm::kColliderBoxZ",             "g_co.collider_box_z"),
    ("codm::kColliderHitGroup",         "g_co.collider_hit_group"),
]:
    tail = tail.replace(old_k, new_k)

tail = tail.replace("static constexpr uint32_t kQuatOffs[4] = {", "const uint32_t kQuatOffs[4] = {")
tail = tail.replace("static constexpr uint32_t kForced[4] = {", "const uint32_t kForced[4] = {")
tail = tail.replace('int32_t pid = byte_mem::Client::FindPidByPackage("com.garena.game.codm");', 'int32_t pid = FindCodmPidAuto(g_co);', 1)
tail = tail.replace(
    "        LoadConfigFromFile(g_eng.cfg);",
    "        LoadConfigFromFile(g_eng.cfg);\n        if (LoadCodmOffsetsIni(kCodmOffsetsIniPath, g_co)) SetToast(\"Loaded codm_offsets.ini!\");",
    1
)
# Also hook Reload byte_skills.ini button to reload codm_offsets.ini at the same time!
tail = tail.replace(
    "        ++g_eng.reader_tick;",
    "        ++g_eng.reader_tick;\n"
    "        if (g_reload_codm_ini.exchange(false, std::memory_order_acq_rel)) {\n"
    "            if (LoadCodmOffsetsIni(kCodmOffsetsIniPath, g_co)) {\n"
    "                g_eng.skills_decoded = false;\n"
    "                SetToast(\"Reloaded Skills + codm_offsets.ini!\");\n"
    "            } else {\n"
    "                SetToast(\"Reloaded Skills (no codm_offsets.ini)\");\n"
    "            }\n"
    "        }",
    1
)
tail = tail.replace(
    'const char* rlt = "Reload byte_skills.ini";',
    'const char* rlt = "Reload Skills + Offsets INI";',
    1
)
tail = tail.replace(
    "LoadSkillMapFromFile();",
    "LoadSkillMapFromFile(); g_reload_codm_ini.store(true, std::memory_order_release);",
    1
)
tail = tail.replace(
    'std::fprintf(f, "=== BYTE Stage 2.14 Live Probe (v3.3 COW + Auto-Offsets INI) ===\\n");',
    'std::fprintf(f, "=== BYTE Stage 2.14 Live Probe (v3.3 COW + Auto-Offsets INI=%d Ver=%s) ===\\n", g_co.ini_loaded ? 1 : 0, g_co.game_ver.empty() ? "default" : g_co.game_ver.c_str());',
    1
)

with open(path, "w", encoding="utf-8", newline="\n") as f:
    f.write(head + tail)
print(f"[OK] Patched {path} -> Stage 2.14 (live codm_offsets.ini + hot-reload + strict All-OFF boot).")
