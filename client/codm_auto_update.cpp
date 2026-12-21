// BYTE Engineering — Call of Duty: Mobile (Unity IL2CPP ARM64) Root Auto-Offset Updater v1.2
// 100% READ-ONLY (Zero Memory Writes, Zero .text Patches, Zero Ptrace).
//
// v1.2 Live-Calibrated Fixes (verified against Garena CODM 1.6.59 /proc/<pid>/maps):
//   - Anchors libunity.so base on the lowest file-offset=0 mapping of the executable cluster
//     (cross-checked against kernel BYTE_IOC_MOD_BASE) so guard pages between r--p and r-xp
//     never shift unity_base by +0x307F000.
//   - Captures ALL rw-p/rwxp segments inside [min_u, max_u] across intermediate guard pages
//     and split [anon:.bss] gaps (covering NativeMainCamera @ +0xF7FAF70).
//   - Supports BOTH 2-hop (CODM `{ rva, 0x0, 0x78, 0x8 }` Il2CppClass**) AND 1-hop (Il2CppClass*)
//     TypeInfo slots across default checks and the full .data/.bss scan.
//   - Auto-probes Il2CppClass header layout + emits [DIAG] qword/string dump on live MatchGame
//     if TiMi customizes class metadata offsets.
//   - Disables blind camera .bss scan when LocalPawn position is unavailable (eliminates false positives).

#include <algorithm>
#include <array>
#include <cctype>
#include <cinttypes>
#include <cmath>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <elf.h>
#include <fstream>
#include <iomanip>
#include <sstream>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "byte_mem_client.hpp"
#include "codm_offsets.hpp"

namespace {

static constexpr uint64_t kPageSize  = 4096ULL;
static constexpr size_t   kBatchOps  = BYTE_MAX_BATCH_OPS; // 128 ops per kernel ioctl

struct ReportLog {
    std::string text;
    void Printf(const char* fmt, ...) {
        char buf[1024];
        va_list ap;
        va_start(ap, fmt);
        std::vsnprintf(buf, sizeof(buf), fmt, ap);
        va_end(ap);
        std::fputs(buf, stdout);
        text += buf;
    }
};

struct FieldVal {
    uint64_t val = 0;
    bool verified = false;
    const char* desc = "";
    std::string source = "FALLBACK";
};

struct CodmOffsetTable {
    std::string target_pkg = "com.garena.game.codm";
    std::string game_ver   = "unknown";
    std::string ver_code   = "0";

    FieldVal rva_match_game_slot    { codm::kRvaMatchGameTypeInfoSlot, false, "MatchGame Il2CppClass* slot RVA" };
    FieldVal il2cpp_static_fields   { codm::kIl2CppStaticFieldsOff,    false, "Il2CppClass::static_fields offset" };
    FieldVal match_game_static_off  { codm::kMatchGameStaticOff,       false, "MatchGame singleton static_fields offset" };

    FieldVal rva_local_pawn_slot    { codm::kRvaLocalPawnTypeInfoSlot, false, "LocalPawn controller Il2CppClass* slot RVA" };
    FieldVal local_pawn_ctrl_field  { codm::kLocalPawnCtrlFieldOff,    false, "LocalPawn field offset on controller" };

    FieldVal rva_native_main_cam    { codm::kRvaNativeMainCameraSlot,  false, "Native MainCamera* global slot RVA" };
    FieldVal native_cam_vp_off      { codm::kNativeCamVpMatrixOff,     false, "Native Camera ViewProjection matrix offset" };

    FieldVal tr_access_off          { codm::kTransformAccessOff,       false, "Unity Transform::TransformAccess offset" };
    FieldVal tr_matrices_off        { codm::kTransformMatricesOff,     false, "TransformHierarchy::localTransforms offset" };
    FieldVal tr_indices_off         { codm::kTransformIndicesOff,      false, "TransformHierarchy::parentIndices offset" };
    FieldVal tr_matrix_stride       { codm::kTransformMatrixStride,    false, "UnityMatrix34 stride bytes" };

    FieldVal base_enemy_pawns       { codm::kBaseGameEnemyPawns,       false, "BaseGame::EnemyPawns List offset" };
    FieldVal base_all_vehicles      { codm::kBaseGameAllVehicles,      false, "BaseGame::AllVehicles List offset" };

    FieldVal pawn_attackable_info   { codm::kPawnAttackableInfo,       false, "Pawn::AttackableInfo offset" };
    FieldVal pawn_melee_radius      { codm::kPawnMeleeRadius,          false, "Pawn::MeleeRadius offset" };
    FieldVal pawn_collider_list     { codm::kPawnColliderList,         false, "Pawn::ColliderList offset" };
    FieldVal pawn_bounds_x          { codm::kPawnBoundsX,              false, "Pawn::Bounds.x offset" };
    FieldVal pawn_bounds_y          { codm::kPawnBoundsY,              false, "Pawn::Bounds.y offset" };
    FieldVal pawn_bounds_z          { codm::kPawnBoundsZ,              false, "Pawn::Bounds.z offset" };

    FieldVal pawn_head_bone         { codm::kPawnHeadBone,             false, "Pawn::HeadBone Transform offset" };
    FieldVal pawn_is_alive          { codm::kPawnIsAlive,              false, "Pawn::IsAlive bool offset" };
    FieldVal pawn_is_bot            { codm::kPawnIsBot,                false, "Pawn::IsBot bool offset" };
    FieldVal pawn_player_info       { codm::kPawnPlayerInfo,           false, "Pawn::PlayerInfo offset" };
    FieldVal pawn_mesh              { codm::kPawnMesh,                 false, "Pawn::Mesh Transform offset" };

    FieldVal pawn_spine_bone        { codm::kPawnSpineBone,            false, "Pawn::SpineBone Transform offset" };
    FieldVal pawn_neck_bone         { codm::kPawnNeckBone,             false, "Pawn::NeckBone Transform offset" };
    FieldVal pawn_hips_bone         { codm::kPawnHipsBone,             false, "Pawn::HipsBone Transform offset" };
    FieldVal pawn_left_ankle_bone   { codm::kPawnLeftAnkleBone,        false, "Pawn::LeftAnkleBone Transform offset" };
    FieldVal pawn_right_ankle_bone  { codm::kPawnRightAnkleBone,       false, "Pawn::RightAnkleBone Transform offset" };

    FieldVal attack_health          { codm::kAttackHealth,             false, "AttackableInfo::Health float offset" };
    FieldVal attack_max_health      { codm::kAttackMaxHealth,          false, "AttackableInfo::MaxHealth float offset" };

    FieldVal info_is_dead           { codm::kInfoIsPlayerDead,         false, "PlayerInfo::IsPlayerDead offset" };
    FieldVal info_player_id         { codm::kInfoPlayerId,             false, "PlayerInfo::PlayerId offset" };
    FieldVal info_team_id           { codm::kInfoTeamId,               false, "PlayerInfo::TeamId offset" };
    FieldVal info_nick_name         { codm::kInfoNickName,             false, "PlayerInfo::NickName Il2CppString* offset" };
    FieldVal info_ladder_level      { codm::kInfoLadderLevel,          false, "PlayerInfo::LadderLevel offset" };
    FieldVal info_ult_skill_id      { codm::kInfoUltSkillId,           false, "PlayerInfo::UltSkillId offset" };
    FieldVal info_wildcard_skill_id { codm::kInfoWildCardSkillId,      false, "PlayerInfo::WildCardSkillId offset" };
    FieldVal info_small_skill_id    { codm::kInfoSmallSkillId,         false, "PlayerInfo::SmallSkillId offset" };

    FieldVal rva_get_ult_skill      { codm::kRvaGetUltSkillId,         false, "PlayerInfo::GetUltSkillId RVA" };
    FieldVal rva_get_chip_ult_skill { codm::kRvaGetChipUltSkillId,     false, "PlayerInfo::GetChipUltSkillId RVA" };
    FieldVal rva_get_wildcard_skill { codm::kRvaGetWildCardSkillId,    false, "PlayerInfo::GetWildCardSkillId RVA" };
    FieldVal rva_get_small_skill    { codm::kRvaGetSmallUltSkillId,    false, "PlayerInfo::GetSmallUltSkillId RVA" };

    FieldVal pawn_aim_rot0          { codm::kPawnAimRot0,              false, "Pawn::AimRotation quat #0 offset" };
    FieldVal pawn_aim_rot1          { codm::kPawnAimRot1,              false, "Pawn::AimRotation quat #1 offset" };
    FieldVal pawn_aim_rot2          { codm::kPawnAimRot2,              false, "Pawn::AimRotation quat #2 offset" };
    FieldVal pawn_aim_rot3          { codm::kPawnAimRot3,              false, "Pawn::AimRotation quat #3 offset" };

    FieldVal rva_pawn_cur_weapon    { codm::kRvaPawnGetCurrentWeapon,  false, "Pawn::GetCurrentWeapon RVA" };
    FieldVal rva_pawn_set_aim_rot   { codm::kRvaPawnSetAimRotation,    false, "Pawn::set_AimRotation RVA" };
    FieldVal rva_pawn_is_aiming     { codm::kRvaPawnIsAiming,          false, "Pawn::IsAiming RVA" };
    FieldVal rva_pawn_is_firing     { codm::kRvaPawnGetIsFiring,       false, "Pawn::get_IsFiring RVA" };
    FieldVal rva_get_assit_speed    { codm::kRvaGetAssitAimSpeed,      false, "GetAssitAimSpeed RVA" };
    FieldVal rva_get_assit_impl     { codm::kRvaGetAssitAimSpeedImpl,  false, "GetAssitAimSpeed tail-call impl RVA" };
    FieldVal rva_weapon_firing_impl { codm::kRvaWeaponIsFiringImpl,    false, "Weapon get_IsFiring tail-call impl RVA" };

    FieldVal collider_box_x         { codm::kColliderBoxX,             false, "Collider::BoxSize.x offset" };
    FieldVal collider_box_y         { codm::kColliderBoxY,             false, "Collider::BoxSize.y offset" };
    FieldVal collider_box_z         { codm::kColliderBoxZ,             false, "Collider::BoxSize.z offset" };
    FieldVal collider_hit_group     { codm::kColliderHitGroup,         false, "Collider::HitGroup offset" };
};

static std::string ToLower(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

static bool IsLikelyPtr(uint64_t p) { return byte_mem::Client::IsLikelyUserPtr(p); }
static uint64_t Untag(uint64_t p) { return byte_mem::Client::UntagUserPtr(p); }

static bool IsPlausibleWorldCoord(const byte_mem::Vec3& v) {
    if (!std::isfinite(v.x) || !std::isfinite(v.y) || !std::isfinite(v.z)) return false;
    if (std::fabs(v.x) > 50000.0f || std::fabs(v.y) > 50000.0f || std::fabs(v.z) > 50000.0f) return false;
    return (std::fabs(v.x) + std::fabs(v.y) + std::fabs(v.z)) > 0.05f;
}

static float Vec3Dist(const byte_mem::Vec3& a, const byte_mem::Vec3& b) {
    const float dx = a.x - b.x, dy = a.y - b.y, dz = a.z - b.z;
    return std::sqrt(dx * dx + dy * dy + dz * dz);
}

static bool ParseCStringFromBuf(const char* buf, size_t max_len, std::string& out) {
    out.clear();
    size_t len = 0;
    while (len < max_len && buf[len] != '\0') {
        const unsigned char ch = static_cast<unsigned char>(buf[len]);
        if (ch < 0x20U || ch > 0x7EU) return false;
        ++len;
    }
    out.assign(buf, len);
    return true;
}

static bool ReadCString(const byte_mem::Client& cli, uint64_t addr, std::string& out, size_t max_len = 80) {
    out.clear();
    addr = Untag(addr);
    if (!IsLikelyPtr(addr)) return false;
    char buf[96]{};
    const size_t n = std::min<size_t>(max_len, sizeof(buf) - 1);
    if (!cli.ReadRaw(addr, buf, static_cast<uint32_t>(n))) return false;
    buf[n] = '\0';
    return ParseCStringFromBuf(buf, n, out);
}

static bool IsValidIdentStr(const std::string& s, bool allow_empty = false, bool allow_dots = true) {
    if (s.empty()) return allow_empty;
    if (s.size() > 72U) return false;
    for (char c : s) {
        const unsigned char u = static_cast<unsigned char>(c);
        const bool ok = std::isalnum(u) || c == '_' || c == '<' || c == '>' || c == '`' || c == '$' ||
                        (allow_dots && (c == '.' || c == '-' || c == '/'));
        if (!ok) return false;
    }
    return true;
}

static bool ReadCodeBytes(const byte_mem::Client& cli, uint64_t va, void* out_buf, uint32_t size) {
    if (cli.ReadRaw(va, out_buf, size)) return true;
    return cli.ReadTextPatch(va, out_buf, size);
}

struct MemRegion {
    uint64_t start   = 0;
    uint64_t end     = 0;
    uint64_t file_off = 0;
    std::string perms;
    std::string path;
};

// v1.2 Fix: Anchor on the true ELF base (lowest file_off==0 mapping of target_path, bridging guard pages
// between r--p and r-xp) and collect ALL rw-p/rwxp mappings across [min_u, max_u] including mid-.bss gaps!
static bool ParseUnityRegionsFromLines(const std::vector<MemRegion>& all,
                                       uint64_t kernel_base_hint,
                                       uint64_t& out_base, uint64_t& out_span,
                                       std::vector<MemRegion>& out_rw_regions) {
    out_base = 0;
    out_span = 0;
    out_rw_regions.clear();

    // 1. Find executable libunity.so mapping (prefer cluster starting at kernel_base_hint if provided)
    int exec_idx = -1;
    for (size_t i = 0; i < all.size(); ++i) {
        if (all[i].path.find("libunity.so") == std::string::npos) continue;
        if (all[i].perms.size() >= 3 && all[i].perms[2] == 'x') {
            if (kernel_base_hint != 0 && all[i].start >= kernel_base_hint &&
                all[i].start - kernel_base_hint <= (128ULL << 20)) {
                exec_idx = static_cast<int>(i);
                break;
            }
            if (exec_idx < 0) exec_idx = static_cast<int>(i);
        }
    }
    if (exec_idx < 0) return false;

    const std::string target_path = all[static_cast<size_t>(exec_idx)].path;

    // 2. Find true ELF base (min_u) and high-water mark (max_u) for this loaded libunity.so cluster.
    //    Bridge guard pages / anonymous .bss gaps between segments of the exact same `target_path`!
    uint64_t min_u = all[static_cast<size_t>(exec_idx)].start;
    uint64_t max_u = all[static_cast<size_t>(exec_idx)].end;

    // Walk backward across guard pages to the lowest mapping of `target_path` (typically file_off == 0, r--p)
    uint64_t back_anchor = min_u;
    for (int i = exec_idx - 1; i >= 0; --i) {
        const auto& r = all[static_cast<size_t>(i)];
        if (r.path != target_path) {
            if (back_anchor > r.end && (back_anchor - r.end) > (64ULL << 20)) break;
            continue;
        }
        if (back_anchor > r.end && (back_anchor - r.end) > (64ULL << 20)) break;
        min_u = r.start;
        back_anchor = r.start;
        if (r.file_off == 0) break; // Found ELF header mapping (offset 0x0)!
    }

    // Walk forward across guard pages & mid-.bss gaps to the highest mapping of `target_path`
    uint64_t fwd_anchor = max_u;
    size_t last_lib_idx = static_cast<size_t>(exec_idx);
    for (size_t i = static_cast<size_t>(exec_idx) + 1; i < all.size(); ++i) {
        const auto& r = all[i];
        if (r.start > fwd_anchor && (r.start - fwd_anchor) > (32ULL << 20)) break;
        if (r.path == target_path) {
            if (r.end > max_u) max_u = r.end;
            fwd_anchor = max_u;
            last_lib_idx = i;
        }
    }

    // Extend max_u across any immediately contiguous [anon:.bss] right after last_lib_idx
    uint64_t tail_end = max_u;
    for (size_t i = last_lib_idx + 1; i < all.size() && i <= last_lib_idx + 8; ++i) {
        const auto& r = all[i];
        const bool is_guard = (r.perms.size() >= 3 && r.perms[0] == '-' && r.perms[1] == '-' &&
                               (r.end - r.start) <= (64ULL << 10));
        const bool is_bss = r.path.empty() || r.path.find("[anon:.bss]") != std::string::npos;
        if (r.start > tail_end && (r.start - tail_end) > (64ULL << 10)) break;
        if (is_guard) { tail_end = r.end; continue; }
        if (is_bss && r.perms.size() >= 2 && r.perms[0] == 'r' && r.perms[1] == 'w' &&
            (r.end - r.start) <= (64ULL << 20)) {
            if (r.end > max_u) max_u = r.end;
            tail_end = r.end;
        } else {
            break;
        }
    }

    // 3. Collect EVERY rw-p / rwxp mapping inside [min_u, max_u] (including mid-.bss between split segments!)
    for (const auto& r : all) {
        if (r.end <= min_u || r.start >= max_u) continue;
        if (r.perms.size() >= 2 && r.perms[0] == 'r' && r.perms[1] == 'w' &&
            (r.end - r.start) <= (64ULL << 20)) {
            out_rw_regions.push_back(r);
        }
    }

    if (max_u <= min_u || out_rw_regions.empty()) return false;
    out_base = min_u;
    out_span = max_u - min_u;
    return true;
}

static bool ParseUnityRegions(int32_t pid, const byte_mem::Client& cli,
                              uint64_t& out_base, uint64_t& out_span,
                              std::vector<MemRegion>& out_rw_regions) {
    uint64_t k_base = 0, k_sz = 0;
    cli.GetModuleBase("libunity.so", k_base, k_sz);

    char path[64];
    std::snprintf(path, sizeof(path), "/proc/%d/maps", pid);
    std::ifstream f(path);
    if (!f.is_open()) return false;

    std::vector<MemRegion> all;
    std::string line;
    while (std::getline(f, line)) {
        uint64_t s = 0, e = 0, foff = 0;
        char perms[8]{};
        char rest[256]{};
        if (std::sscanf(line.c_str(), "%" SCNx64 "-%" SCNx64 " %7s %" SCNx64 " %*x:%*x %*u %255[^\n]",
                        &s, &e, perms, &foff, rest) < 4) continue;
        std::string p = rest;
        while (!p.empty() && (p.front() == ' ' || p.front() == '\t')) p.erase(p.begin());
        all.push_back(MemRegion{ s, e, foff, perms, p });
    }

    if (!ParseUnityRegionsFromLines(all, k_base, out_base, out_span, out_rw_regions)) return false;

    // Cross-check ELF64 magic at out_base (read-only)
    Elf64_Ehdr ehdr{};
    if (ReadCodeBytes(cli, out_base, &ehdr, sizeof(ehdr)) &&
        std::memcmp(ehdr.e_ident, ELFMAG, SELFMAG) == 0 &&
        ehdr.e_ident[EI_CLASS] == ELFCLASS64 && ehdr.e_machine == EM_AARCH64) {
        if (ehdr.e_phnum > 0 && ehdr.e_phnum <= 32 && ehdr.e_phentsize == sizeof(Elf64_Phdr)) {
            std::vector<Elf64_Phdr> phs(ehdr.e_phnum);
            if (ReadCodeBytes(cli, out_base + ehdr.e_phoff, phs.data(),
                              static_cast<uint32_t>(phs.size() * sizeof(Elf64_Phdr)))) {
                uint64_t elf_end = out_base + out_span;
                for (const auto& ph : phs) {
                    if (ph.p_type == PT_LOAD) {
                        const uint64_t seg_end = out_base + ph.p_vaddr + ph.p_memsz;
                        if (seg_end > elf_end) elf_end = seg_end;
                    }
                }
                out_span = elf_end - out_base;
            }
        }
    }
    return true;
}

static bool SolveCameraWorldPosFromVP(const float m[16], byte_mem::Vec3& out_cam) {
    const double a00 = m[0], a01 = m[4], a02 = m[8],  b0 = -static_cast<double>(m[12]);
    const double a10 = m[1], a11 = m[5], a12 = m[9],  b1 = -static_cast<double>(m[13]);
    const double a20 = m[3], a21 = m[7], a22 = m[11], b2 = -static_cast<double>(m[15]);
    const double det =
        a00 * (a11 * a22 - a12 * a21) -
        a01 * (a10 * a22 - a12 * a20) +
        a02 * (a10 * a21 - a11 * a20);
    if (!std::isfinite(det) || std::fabs(det) < 1e-4) return false;

    const double det_x = b0 * (a11 * a22 - a12 * a21) - a01 * (b1 * a22 - a12 * b2) + a02 * (b1 * a21 - a11 * b2);
    const double det_y = a00 * (b1 * a22 - a12 * b2) - b0 * (a10 * a22 - a12 * a20) + a02 * (a10 * b2 - b1 * a20);
    const double det_z = a00 * (a11 * b2 - b1 * a21) - a01 * (a10 * b2 - b1 * a20) + b0 * (a10 * a21 - a11 * a20);

    byte_mem::Vec3 cam{
        static_cast<float>(det_x / det),
        static_cast<float>(det_y / det),
        static_cast<float>(det_z / det)
    };
    if (!IsPlausibleWorldCoord(cam)) return false;
    out_cam = cam;
    return true;
}

static bool IsValidLiveVpMatrix(const float m[16], byte_mem::Vec3& out_cam) {
    for (int i = 0; i < 16; ++i) {
        if (!std::isfinite(m[i]) || std::fabs(m[i]) > 1e6f) return false;
    }
    const float f_len = std::sqrt(m[3]*m[3] + m[7]*m[7] + m[11]*m[11]);
    if (!std::isfinite(f_len) || f_len < 0.90f || f_len > 1.10f) return false;
    const float r0_len = std::sqrt(m[0]*m[0] + m[4]*m[4] + m[8]*m[8]);
    const float r1_len = std::sqrt(m[1]*m[1] + m[5]*m[5] + m[9]*m[9]);
    if (r0_len < 0.25f || r0_len > 12.0f || r1_len < 0.25f || r1_len > 12.0f) return false;
    if (std::fabs(m[15]) < 0.01f && std::fabs(m[12]) < 0.01f && std::fabs(m[13]) < 0.01f) return false;
    return SolveCameraWorldPosFromVP(m, out_cam);
}

static bool ReadLockedTransform(const byte_mem::Client& cli, uint64_t managed_tr,
                                const CodmOffsetTable& tbl, byte_mem::Vec3& out_pos) {
    managed_tr = Untag(managed_tr);
    if (!IsLikelyPtr(managed_tr)) return false;
    uint64_t native_tr = 0;
    if (!cli.Read<uint64_t>(managed_tr + 0x10ULL, native_tr)) return false;
    native_tr = Untag(native_tr);
    if (!IsLikelyPtr(native_tr)) return false;

    uint64_t tr_data = 0;
    int32_t index = -1;
    if (!cli.Read<uint64_t>(native_tr + tbl.tr_access_off.val, tr_data)) return false;
    if (!cli.Read<int32_t>(native_tr + tbl.tr_access_off.val + 8ULL, index)) return false;
    tr_data = Untag(tr_data);
    if (!IsLikelyPtr(tr_data) || index < 0 || index > 65535) return false;

    uint64_t p_matrices = 0, p_indices = 0;
    if (!cli.Read<uint64_t>(tr_data + tbl.tr_matrices_off.val, p_matrices)) return false;
    if (!cli.Read<uint64_t>(tr_data + tbl.tr_indices_off.val, p_indices)) return false;
    p_matrices = Untag(p_matrices);
    p_indices  = Untag(p_indices);
    if (!IsLikelyPtr(p_matrices) || !IsLikelyPtr(p_indices)) return false;

    byte_mem::UnityMatrix34 cur_mat{};
    if (!cli.ReadRaw(p_matrices + static_cast<uint64_t>(index) * tbl.tr_matrix_stride.val,
                     &cur_mat, sizeof(cur_mat))) return false;
    byte_mem::Vec3 result{ cur_mat.vec0.x, cur_mat.vec0.y, cur_mat.vec0.z };
    int32_t parent_idx = -1;
    if (!cli.Read<int32_t>(p_indices + static_cast<uint64_t>(index) * sizeof(int32_t), parent_idx)) return false;

    int hops = 0;
    while (parent_idx >= 0 && parent_idx < 65536 && hops < 64) {
        byte_mem::UnityMatrix34 pm{};
        if (!cli.ReadRaw(p_matrices + static_cast<uint64_t>(parent_idx) * tbl.tr_matrix_stride.val,
                         &pm, sizeof(pm))) return false;
        const float sx = result.x * pm.vec2.x;
        const float sy = result.y * pm.vec2.y;
        const float sz = result.z * pm.vec2.z;
        const float qx = pm.vec1.x, qy = pm.vec1.y, qz = pm.vec1.z, qw = pm.vec1.w;
        const float tx = 2.0f * (qy * sz - qz * sy);
        const float ty = 2.0f * (qz * sx - qx * sz);
        const float tz = 2.0f * (qx * sy - qy * sx);
        result.x = pm.vec0.x + sx + qw * tx + (qy * tz - qz * ty);
        result.y = pm.vec0.y + sy + qw * ty + (qz * tx - qx * tz);
        result.z = pm.vec0.z + sz + qw * tz + (qx * ty - qy * tx);
        int32_t next_idx = -1;
        if (!cli.Read<int32_t>(p_indices + static_cast<uint64_t>(parent_idx) * sizeof(int32_t), next_idx)) return false;
        if (next_idx == parent_idx) break;
        parent_idx = next_idx;
        ++hops;
    }
    if (!IsPlausibleWorldCoord(result)) return false;
    out_pos = result;
    return true;
}

struct Il2CppLayout {
    uint32_t name_off          = 0x10U;
    uint32_t ns_off            = 0x18U;
    uint32_t parent_off        = 0x00U;
    uint32_t fields_off        = 0x00U;
    uint32_t methods_off       = 0x00U;
    uint32_t static_fields_off = static_cast<uint32_t>(codm::kIl2CppStaticFieldsOff);
    uint32_t field_count_off   = 0x00U;
    uint32_t method_count_off  = 0x00U;
    uint32_t field_stride      = 0x20U;
    uint32_t field_offset_off  = 0x18U;
    uint32_t method_name_off   = 0x10U;
    bool calibrated            = false;
};

struct ReflectedField {
    std::string name;
    int32_t offset = -1;
    bool is_static = false;
    uint64_t owner_klass = 0;
    std::string owner_name;
};

struct ReflectedMethod {
    std::string name;
    uint64_t rva = 0;
    uint64_t owner_klass = 0;
    std::string owner_name;
};

struct ClassInfoEntry {
    uint64_t klass = 0;
    uint64_t bss_slot_rva = 0;
    bool is_two_hop = false;
    std::string name;
    std::string ns;
    std::string image;
};

// Flexible Il2CppClass header probe: supports standard (name@+0x10, ns@+0x18) AND custom TiMi layouts
// where Il2CppImage->name may live at +0x00 or +0x08 (or be absent while name+ns are valid)!
static bool ProbeIl2CppClassHeader(const byte_mem::Client& cli, uint64_t klass,
                                   std::string& out_name, std::string& out_ns, std::string& out_img,
                                   uint32_t name_off = 0x10U, uint32_t ns_off = 0x18U) {
    klass = Untag(klass);
    if (!IsLikelyPtr(klass)) return false;
    uint64_t hdr[8]{};
    if (!cli.ReadRaw(klass, hdr, sizeof(hdr))) return false;
    const uint64_t img_ptr  = Untag(hdr[0]);
    const uint64_t name_ptr = Untag(hdr[name_off / 8U]);
    const uint64_t ns_ptr   = Untag(hdr[ns_off / 8U]);
    if (!IsLikelyPtr(name_ptr)) return false;
    if (!ReadCString(cli, name_ptr, out_name, 64) || !IsValidIdentStr(out_name, false, false)) return false;
    out_ns.clear();
    if (IsLikelyPtr(ns_ptr)) {
        if (!ReadCString(cli, ns_ptr, out_ns, 64) || !IsValidIdentStr(out_ns, true, true)) return false;
    }
    out_img.clear();
    if (IsLikelyPtr(img_ptr)) {
        uint64_t img_q[2]{};
        if (cli.ReadRaw(img_ptr, img_q, sizeof(img_q))) {
            for (int k = 0; k < 2; ++k) {
                std::string in;
                if (IsLikelyPtr(img_q[k]) && ReadCString(cli, img_q[k], in, 64) && IsValidIdentStr(in, false, true)) {
                    out_img = in;
                    break;
                }
            }
        }
    }
    // Accept if we found a valid image string OR if both name (+0x10) and valid namespace pointer exist
    return !out_img.empty() || IsLikelyPtr(ns_ptr);
}

static void DumpLiveKlassDiag(const byte_mem::Client& cli, const char* tag, uint64_t klass, ReportLog& log) {
    klass = Untag(klass);
    if (!IsLikelyPtr(klass)) return;
    uint64_t q[16]{};
    if (!cli.ReadRaw(klass, q, sizeof(q))) return;
    log.Printf("[DIAG] %s klass=0x%llx first 16 qwords:\n", tag, static_cast<unsigned long long>(klass));
    for (int i = 0; i < 16; ++i) {
        const uint64_t v = Untag(q[i]);
        std::string s;
        if (IsLikelyPtr(v) && ReadCString(cli, v, s, 48) && !s.empty() && IsValidIdentStr(s, false, true)) {
            log.Printf("       +0x%02X = 0x%llx -> \"%s\"\n", i * 8, static_cast<unsigned long long>(v), s.c_str());
        } else {
            log.Printf("       +0x%02X = 0x%llx\n", i * 8, static_cast<unsigned long long>(q[i]));
        }
    }
}

static void CalibrateIl2CppLayout(const byte_mem::Client& cli, uint64_t sample_klass,
                                  uint64_t unity_base, uint64_t unity_span,
                                  Il2CppLayout& lay, ReportLog& log) {
    if (lay.calibrated || !IsLikelyPtr(sample_klass)) return;
    sample_klass = Untag(sample_klass);
    uint8_t buf[0x140]{};
    if (!cli.ReadRaw(sample_klass, buf, sizeof(buf))) return;

    // Auto-detect name_off / ns_off if +0x10 doesn't hold a valid identifier string
    {
        std::string tn, tns, timg;
        if (!ProbeIl2CppClassHeader(cli, sample_klass, tn, tns, timg, lay.name_off, lay.ns_off)) {
            for (uint32_t no : { 0x10U, 0x08U, 0x18U, 0x20U, 0x28U }) {
                uint64_t np = 0; std::memcpy(&np, buf + no, 8);
                std::string s;
                if (IsLikelyPtr(np) && ReadCString(cli, np, s, 64) && IsValidIdentStr(s, false, false)) {
                    lay.name_off = no;
                    lay.ns_off   = no + 8U;
                    break;
                }
            }
        }
    }

    for (uint32_t off = 0x28U; off <= 0x88U; off += 8U) {
        uint64_t p = 0; std::memcpy(&p, buf + off, 8);
        p = Untag(p);
        if (!IsLikelyPtr(p) || p == sample_klass) continue;
        std::string pn, pns, pimg;
        if (ProbeIl2CppClassHeader(cli, p, pn, pns, pimg, lay.name_off, lay.ns_off)) {
            if (pn == "Object" || pn == "MonoBehaviour" || pn == "BaseGame" ||
                pn == "Behaviour" || pn == "Component" || pn.find("Pawn") != std::string::npos ||
                pn.find("Game") != std::string::npos || pn.find("Controller") != std::string::npos) {
                lay.parent_off = off;
                break;
            }
            if (lay.parent_off == 0) lay.parent_off = off;
        }
    }

    for (uint32_t off = 0x38U; off <= 0xC8U && lay.fields_off == 0; off += 8U) {
        uint64_t p = 0; std::memcpy(&p, buf + off, 8);
        p = Untag(p);
        if (!IsLikelyPtr(p)) continue;
        uint64_t f0[8]{};
        if (!cli.ReadRaw(p, f0, sizeof(f0))) continue;
        const uint64_t fn0 = Untag(f0[0]);
        const uint64_t ft0 = Untag(f0[1]);
        const uint64_t fp0 = Untag(f0[2]);
        const int32_t  fo0 = static_cast<int32_t>(f0[3] & 0xFFFFFFFFULL);
        std::string fname;
        if (fp0 == sample_klass && IsLikelyPtr(ft0) && fo0 >= 0 && fo0 <= 0x8000 &&
            ReadCString(cli, fn0, fname, 64) && IsValidIdentStr(fname, false, false)) {
            lay.fields_off = off;
            if (Untag(f0[6]) == sample_klass) lay.field_stride = 0x20U;
            else {
                uint64_t fp1 = 0;
                if (cli.Read<uint64_t>(p + 0x28ULL + 0x10ULL, fp1) && Untag(fp1) == sample_klass)
                    lay.field_stride = 0x28U;
            }
            break;
        }
    }

    for (uint32_t off = 0x40U; off <= 0xD8U && lay.methods_off == 0; off += 8U) {
        if (off == lay.fields_off || off == lay.parent_off) continue;
        uint64_t p = 0; std::memcpy(&p, buf + off, 8);
        p = Untag(p);
        if (!IsLikelyPtr(p)) continue;
        uint64_t mptrs[4]{};
        if (!cli.ReadRaw(p, mptrs, sizeof(mptrs))) continue;
        int valid_m = 0;
        uint32_t detected_mname_off = 0;
        for (int k = 0; k < 4; ++k) {
            const uint64_t mi = Untag(mptrs[k]);
            if (!IsLikelyPtr(mi)) continue;
            uint64_t mb[6]{};
            if (!cli.ReadRaw(mi, mb, sizeof(mb))) continue;
            const uint64_t mp = Untag(mb[0]);
            if (mp < unity_base || mp >= unity_base + unity_span) continue;
            for (uint32_t noff : { 0x10U, 0x18U, 0x08U }) {
                std::string mnm;
                if (ReadCString(cli, mb[noff / 8U], mnm, 64) && IsValidIdentStr(mnm, false, true)) {
                    detected_mname_off = noff;
                    valid_m++;
                    break;
                }
            }
        }
        if (valid_m >= 2) {
            lay.methods_off = off;
            lay.method_name_off = detected_mname_off;
            break;
        }
    }

    int real_fc = 0;
    if (lay.fields_off != 0) {
        uint64_t farr = 0; std::memcpy(&farr, buf + lay.fields_off, 8);
        farr = Untag(farr);
        for (int i = 0; i < 512; ++i) {
            uint64_t fp = 0;
            if (!cli.Read<uint64_t>(farr + static_cast<uint64_t>(i) * lay.field_stride + 0x10ULL, fp)) break;
            if (Untag(fp) != sample_klass) break;
            real_fc++;
        }
        for (uint32_t off = 0x80U; off + 2U <= sizeof(buf); off += 2U) {
            uint16_t v = 0; std::memcpy(&v, buf + off, 2);
            if (real_fc > 0 && static_cast<int>(v) == real_fc) { lay.field_count_off = off; break; }
        }
    }

    int real_mc = 0;
    if (lay.methods_off != 0) {
        uint64_t marr = 0; std::memcpy(&marr, buf + lay.methods_off, 8);
        marr = Untag(marr);
        for (int i = 0; i < 1024; ++i) {
            uint64_t mi = 0;
            if (!cli.Read<uint64_t>(marr + static_cast<uint64_t>(i) * 8ULL, mi)) break;
            mi = Untag(mi);
            if (!IsLikelyPtr(mi)) break;
            uint64_t mp = 0, np = 0;
            if (!cli.Read<uint64_t>(mi, mp) || !cli.Read<uint64_t>(mi + lay.method_name_off, np)) break;
            std::string mn;
            if (!ReadCString(cli, np, mn, 64) || !IsValidIdentStr(mn, false, true)) break;
            real_mc++;
        }
        for (uint32_t off = 0x80U; off + 2U <= sizeof(buf); off += 2U) {
            if (off == lay.field_count_off) continue;
            uint16_t v = 0; std::memcpy(&v, buf + off, 2);
            if (real_mc > 0 && static_cast<int>(v) == real_mc) { lay.method_count_off = off; break; }
        }
    }

    if (lay.fields_off != 0 || lay.methods_off != 0) {
        lay.calibrated = true;
        log.Printf("[IL2CPP] Layout calibrated: name=+0x%X parent=+0x%X fields=+0x%X(stride=0x%X,cnt@+0x%X=%d) methods=+0x%X(name@+0x%X,cnt@+0x%X=%d) static_fields=+0x%X\n",
                   lay.name_off, lay.parent_off, lay.fields_off, lay.field_stride, lay.field_count_off, real_fc,
                   lay.methods_off, lay.method_name_off, lay.method_count_off, real_mc, lay.static_fields_off);
    }
}

static std::vector<ReflectedField> ReflectClassFields(const byte_mem::Client& cli, uint64_t leaf_klass,
                                                      const Il2CppLayout& lay, int max_depth = 8) {
    std::vector<ReflectedField> out;
    if (lay.fields_off == 0) return out;
    uint64_t cur = Untag(leaf_klass);
    for (int d = 0; d < max_depth && IsLikelyPtr(cur); ++d) {
        std::string cname, cns, cimg;
        if (!ProbeIl2CppClassHeader(cli, cur, cname, cns, cimg, lay.name_off, lay.ns_off)) break;
        if (cname == "Object" || cname == "ValueType") break;

        uint64_t farr = 0;
        if (cli.Read<uint64_t>(cur + lay.fields_off, farr) && IsLikelyPtr(farr)) {
            farr = Untag(farr);
            int fcnt = 0;
            if (lay.field_count_off != 0) {
                uint16_t fc16 = 0;
                if (cli.Read<uint16_t>(cur + lay.field_count_off, fc16) && fc16 <= 512U) fcnt = fc16;
            }
            const int limit = (fcnt > 0) ? fcnt : 256;
            const size_t raw_bytes = static_cast<size_t>(limit) * lay.field_stride;
            std::vector<uint8_t> fraw(raw_bytes, 0);

            bool bulk_ok = cli.ReadRaw(farr, fraw.data(), static_cast<uint32_t>(raw_bytes));
            struct RawFieldItem { uint64_t name_ptr; uint64_t type_ptr; int32_t off; };
            std::vector<RawFieldItem> valid_items;
            valid_items.reserve(static_cast<size_t>(limit));

            for (int i = 0; i < limit; ++i) {
                uint64_t fbuf[4]{};
                if (bulk_ok) {
                    std::memcpy(fbuf, fraw.data() + static_cast<size_t>(i) * lay.field_stride, sizeof(fbuf));
                } else {
                    if (!cli.ReadRaw(farr + static_cast<uint64_t>(i) * lay.field_stride, fbuf, sizeof(fbuf))) break;
                }
                if (Untag(fbuf[2]) != cur) break;
                const int32_t foff = static_cast<int32_t>(fbuf[3] & 0xFFFFFFFFULL);
                if (foff < 0 || foff > 0x10000) continue;
                const uint64_t np = Untag(fbuf[0]);
                if (!IsLikelyPtr(np)) continue;
                valid_items.push_back(RawFieldItem{ np, Untag(fbuf[1]), foff });
            }

            if (!valid_items.empty()) {
                std::vector<std::array<char, 64>> name_bufs(valid_items.size());
                std::vector<uint16_t> attr_vals(valid_items.size(), 0);
                std::vector<byte_batch_item> ops;
                ops.reserve(valid_items.size() * 2U);
                for (size_t i = 0; i < valid_items.size(); ++i) {
                    byte_batch_item itn{};
                    itn.target_addr = valid_items[i].name_ptr;
                    itn.user_buf    = reinterpret_cast<uint64_t>(name_bufs[i].data());
                    itn.size        = 63U;
                    ops.push_back(itn);

                    byte_batch_item ita{};
                    ita.target_addr = IsLikelyPtr(valid_items[i].type_ptr) ? (valid_items[i].type_ptr + 0x08ULL) : 0ULL;
                    ita.user_buf    = reinterpret_cast<uint64_t>(&attr_vals[i]);
                    ita.size        = sizeof(uint16_t);
                    ops.push_back(ita);
                }
                cli.BatchRead(ops);
                for (size_t i = 0; i < valid_items.size(); ++i) {
                    if (ops[i * 2U].status != 0) continue;
                    name_bufs[i][63] = '\0';
                    std::string fname;
                    if (!ParseCStringFromBuf(name_bufs[i].data(), 63, fname) ||
                        !IsValidIdentStr(fname, false, false)) continue;
                    const bool is_stat = (ops[i * 2U + 1U].status == 0) && ((attr_vals[i] & 0x0010U) != 0U);
                    out.push_back(ReflectedField{ fname, valid_items[i].off, is_stat, cur, cname });
                }
            }
        }
        if (lay.parent_off == 0) break;
        uint64_t par = 0;
        if (!cli.Read<uint64_t>(cur + lay.parent_off, par)) break;
        par = Untag(par);
        if (par == cur) break;
        cur = par;
    }
    return out;
}

static std::vector<ReflectedMethod> ReflectClassMethods(const byte_mem::Client& cli, uint64_t leaf_klass,
                                                        uint64_t unity_base, uint64_t unity_span,
                                                        const Il2CppLayout& lay, int max_depth = 8) {
    std::vector<ReflectedMethod> out;
    if (lay.methods_off == 0) return out;
    uint64_t cur = Untag(leaf_klass);
    for (int d = 0; d < max_depth && IsLikelyPtr(cur); ++d) {
        std::string cname, cns, cimg;
        if (!ProbeIl2CppClassHeader(cli, cur, cname, cns, cimg, lay.name_off, lay.ns_off)) break;
        if (cname == "Object" || cname == "ValueType") break;

        uint64_t marr = 0;
        if (cli.Read<uint64_t>(cur + lay.methods_off, marr) && IsLikelyPtr(marr)) {
            marr = Untag(marr);
            int mcnt = 0;
            if (lay.method_count_off != 0) {
                uint16_t mc16 = 0;
                if (cli.Read<uint16_t>(cur + lay.method_count_off, mc16) && mc16 <= 2048U) mcnt = mc16;
            }
            const int limit = (mcnt > 0) ? mcnt : 512;
            std::vector<uint64_t> mptrs(static_cast<size_t>(limit), 0ULL);
            if (cli.ReadRaw(marr, mptrs.data(), static_cast<uint32_t>(mptrs.size() * 8U))) {
                std::vector<uint64_t> valid_mis;
                valid_mis.reserve(static_cast<size_t>(limit));
                for (int i = 0; i < limit; ++i) {
                    const uint64_t mi = Untag(mptrs[static_cast<size_t>(i)]);
                    if (!IsLikelyPtr(mi)) break;
                    valid_mis.push_back(mi);
                }
                if (!valid_mis.empty()) {
                    std::vector<std::array<uint64_t, 4>> mbs(valid_mis.size());
                    std::vector<byte_batch_item> ops;
                    ops.reserve(valid_mis.size());
                    for (size_t i = 0; i < valid_mis.size(); ++i) {
                        byte_batch_item it{};
                        it.target_addr = valid_mis[i];
                        it.user_buf    = reinterpret_cast<uint64_t>(mbs[i].data());
                        it.size        = 32U;
                        ops.push_back(it);
                    }
                    cli.BatchRead(ops);

                    struct CandMethod { uint64_t rva; uint64_t name_ptr; };
                    std::vector<CandMethod> cands;
                    cands.reserve(valid_mis.size());
                    for (size_t i = 0; i < valid_mis.size(); ++i) {
                        if (ops[i].status != 0) continue;
                        const uint64_t mp = Untag(mbs[i][0]);
                        const uint64_t np = Untag(mbs[i][lay.method_name_off / 8U]);
                        if (mp < unity_base || mp >= unity_base + unity_span || !IsLikelyPtr(np)) continue;
                        cands.push_back(CandMethod{ mp - unity_base, np });
                    }
                    if (!cands.empty()) {
                        std::vector<std::array<char, 72>> nbufs(cands.size());
                        ops.clear();
                        ops.reserve(cands.size());
                        for (size_t i = 0; i < cands.size(); ++i) {
                            byte_batch_item it{};
                            it.target_addr = cands[i].name_ptr;
                            it.user_buf    = reinterpret_cast<uint64_t>(nbufs[i].data());
                            it.size        = 71U;
                            ops.push_back(it);
                        }
                        cli.BatchRead(ops);
                        for (size_t i = 0; i < cands.size(); ++i) {
                            if (ops[i].status != 0) continue;
                            nbufs[i][71] = '\0';
                            std::string mname;
                            if (!ParseCStringFromBuf(nbufs[i].data(), 71, mname) ||
                                !IsValidIdentStr(mname, false, true)) continue;
                            out.push_back(ReflectedMethod{ mname, cands[i].rva, cur, cname });
                        }
                    }
                }
            }
        }
        if (lay.parent_off == 0) break;
        uint64_t par = 0;
        if (!cli.Read<uint64_t>(cur + lay.parent_off, par)) break;
        par = Untag(par);
        if (par == cur) break;
        cur = par;
    }
    return out;
}

static bool DecodeArm64TailCallB(const byte_mem::Client& cli, uint64_t unity_base, uint64_t unity_span,
                                 uint64_t fn_rva, uint64_t& out_target_rva) {
    uint32_t insns[16]{};
    const uint64_t va = unity_base + fn_rva;
    if (!ReadCodeBytes(cli, va, insns, sizeof(insns))) return false;
    for (int i = 0; i < 16; ++i) {
        const uint32_t w = insns[i];
        if (w == 0xD65F03C0U) break;
        if ((w & 0xFC000000U) == 0x14000000U) {
            int32_t imm26 = static_cast<int32_t>(w & 0x03FFFFFFU);
            if (imm26 & 0x02000000) imm26 |= ~0x03FFFFFF;
            const uint64_t pc = va + static_cast<uint64_t>(i * 4);
            const uint64_t tgt = static_cast<uint64_t>(static_cast<int64_t>(pc) + static_cast<int64_t>(imm26) * 4LL);
            if (tgt >= unity_base && tgt < unity_base + unity_span) {
                out_target_rva = tgt - unity_base;
                return true;
            }
        }
    }
    return false;
}

static bool DecodeArm64AimRotStore(const byte_mem::Client& cli, uint64_t unity_base,
                                   uint64_t fn_rva, uint32_t& out_rot0_off) {
    uint32_t insns[32]{};
    if (!ReadCodeBytes(cli, unity_base + fn_rva, insns, sizeof(insns))) return false;
    bool is_x0[32]{};
    is_x0[0] = true;
    for (int i = 0; i < 32; ++i) {
        const uint32_t w = insns[i];
        if (w == 0xD65F03C0U) break;
        if ((w & 0xFFE0FFE0U) == 0xAA0003E0U) {
            const uint32_t rd = w & 31U, rm = (w >> 16) & 31U;
            if (rd < 31U && rm < 31U) is_x0[rd] = is_x0[rm];
            continue;
        }
        if ((w & 0xFFC00000U) == 0x3D800000U) {
            const uint32_t rn = (w >> 5) & 31U;
            const uint32_t off = ((w >> 10) & 0xFFFU) * 16U;
            if (rn < 31U && is_x0[rn] && off >= 0x100U && off <= 0x900U) { out_rot0_off = off; return true; }
        }
        if ((w & 0xFFC00000U) == 0x6D000000U) {
            const uint32_t rn = (w >> 5) & 31U;
            int32_t imm7 = static_cast<int32_t>((w >> 15) & 0x7FU);
            if (imm7 & 0x40) imm7 |= ~0x7F;
            const int32_t off = imm7 * 8;
            if (rn < 31U && is_x0[rn] && off >= 0x100 && off <= 0x900) { out_rot0_off = static_cast<uint32_t>(off); return true; }
        }
        if ((w & 0xFFC00000U) == 0xBD000000U) {
            const uint32_t rn = (w >> 5) & 31U;
            const uint32_t off = ((w >> 10) & 0xFFFU) * 4U;
            if (rn < 31U && is_x0[rn] && off >= 0x100U && off <= 0x900U) { out_rot0_off = off; return true; }
        }
    }
    return false;
}

static bool DecodeArm64IntGetterOffset(const byte_mem::Client& cli, uint64_t unity_base, uint64_t unity_span,
                                       uint64_t fn_rva, uint32_t& out_off) {
    uint64_t cur_rva = fn_rva;
    for (int hop = 0; hop < 3; ++hop) {
        uint32_t insns[16]{};
        if (!ReadCodeBytes(cli, unity_base + cur_rva, insns, sizeof(insns))) return false;
        if ((insns[0] & 0xFC000000U) == 0x14000000U) {
            uint64_t next_rva = 0;
            if (!DecodeArm64TailCallB(cli, unity_base, unity_span, cur_rva, next_rva)) return false;
            cur_rva = next_rva;
            continue;
        }
        for (int i = 0; i < 16; ++i) {
            const uint32_t w = insns[i];
            if (w == 0xD65F03C0U) break;
            if ((w & 0xFFC00000U) == 0xB9400000U) {
                const uint32_t rt = w & 31U;
                const uint32_t rn = (w >> 5) & 31U;
                const uint32_t off = ((w >> 10) & 0xFFFU) * 4U;
                if (rt == 0U && rn == 0U && off >= 0x10U && off <= 0x800U) { out_off = off; return true; }
            }
        }
        break;
    }
    return false;
}

static const ReflectedField* FindFieldByNames(const std::vector<ReflectedField>& fields,
                                              const std::vector<std::string>& exact_lower,
                                              const std::vector<std::string>& sub_lower = {},
                                              bool want_static = false) {
    for (const auto& tgt : exact_lower) {
        for (const auto& f : fields) {
            if (f.is_static != want_static) continue;
            if (ToLower(f.name) == tgt) return &f;
        }
    }
    for (const auto& sub : sub_lower) {
        for (const auto& f : fields) {
            if (f.is_static != want_static) continue;
            if (ToLower(f.name).find(sub) != std::string::npos) return &f;
        }
    }
    return nullptr;
}

static const ReflectedMethod* FindMethodByNames(const std::vector<ReflectedMethod>& methods,
                                                const std::vector<std::string>& exact_lower,
                                                const std::vector<std::string>& sub_lower = {}) {
    for (const auto& tgt : exact_lower) {
        for (const auto& m : methods) {
            if (ToLower(m.name) == tgt) return &m;
        }
    }
    for (const auto& sub : sub_lower) {
        for (const auto& m : methods) {
            if (ToLower(m.name).find(sub) != std::string::npos) return &m;
        }
    }
    return nullptr;
}

static bool WriteIniFile(const std::string& path, const CodmOffsetTable& o, int ok_cnt, int tot_cnt, bool core_ok) {
    std::ofstream f(path, std::ios::out | std::ios::trunc);
    if (!f.is_open()) return false;
    auto kv = [&](const char* k, const FieldVal& v) {
        f << k << "=0x" << std::hex << std::uppercase << v.val << std::dec
          << " # " << (v.verified ? "OK" : "FALLBACK") << " (" << v.source << ")\n";
    };
    f << "# BYTE Engineering — CODM Auto-Updated Offsets INI v1.2 (100% Read-Only)\n";
    f << "# LiveVerified=" << ok_cnt << "/" << tot_cnt << " CoreVerified=" << (core_ok ? 1 : 0) << "\n";
    f << "TargetPackage=" << o.target_pkg << "\n";
    f << "GameVersion=" << o.game_ver << "\n";
    f << "VersionCode=" << o.ver_code << "\n";
    kv("kRvaMatchGameTypeInfoSlot", o.rva_match_game_slot);
    kv("kIl2CppStaticFieldsOff",    o.il2cpp_static_fields);
    kv("kMatchGameStaticOff",       o.match_game_static_off);
    kv("kRvaLocalPawnTypeInfoSlot", o.rva_local_pawn_slot);
    kv("kLocalPawnCtrlFieldOff",    o.local_pawn_ctrl_field);
    kv("kRvaNativeMainCameraSlot",  o.rva_native_main_cam);
    kv("kNativeCamVpMatrixOff",     o.native_cam_vp_off);
    kv("kTransformAccessOff",       o.tr_access_off);
    kv("kTransformMatricesOff",     o.tr_matrices_off);
    kv("kTransformIndicesOff",      o.tr_indices_off);
    kv("kTransformMatrixStride",    o.tr_matrix_stride);
    kv("kBaseGameEnemyPawns",       o.base_enemy_pawns);
    kv("kBaseGameAllVehicles",      o.base_all_vehicles);
    kv("kPawnAttackableInfo",       o.pawn_attackable_info);
    kv("kPawnMeleeRadius",          o.pawn_melee_radius);
    kv("kPawnColliderList",         o.pawn_collider_list);
    kv("kPawnBoundsX",              o.pawn_bounds_x);
    kv("kPawnBoundsY",              o.pawn_bounds_y);
    kv("kPawnBoundsZ",              o.pawn_bounds_z);
    kv("kPawnHeadBone",             o.pawn_head_bone);
    kv("kPawnIsAlive",              o.pawn_is_alive);
    kv("kPawnIsBot",                o.pawn_is_bot);
    kv("kPawnPlayerInfo",           o.pawn_player_info);
    kv("kPawnMesh",                 o.pawn_mesh);
    kv("kPawnSpineBone",            o.pawn_spine_bone);
    kv("kPawnNeckBone",             o.pawn_neck_bone);
    kv("kPawnHipsBone",             o.pawn_hips_bone);
    kv("kPawnLeftAnkleBone",        o.pawn_left_ankle_bone);
    kv("kPawnRightAnkleBone",       o.pawn_right_ankle_bone);
    kv("kAttackHealth",             o.attack_health);
    kv("kAttackMaxHealth",          o.attack_max_health);
    kv("kInfoIsPlayerDead",         o.info_is_dead);
    kv("kInfoPlayerId",             o.info_player_id);
    kv("kInfoTeamId",               o.info_team_id);
    kv("kInfoNickName",             o.info_nick_name);
    kv("kInfoLadderLevel",          o.info_ladder_level);
    kv("kInfoUltSkillId",           o.info_ult_skill_id);
    kv("kInfoWildCardSkillId",      o.info_wildcard_skill_id);
    kv("kInfoSmallSkillId",         o.info_small_skill_id);
    kv("kRvaGetUltSkillId",         o.rva_get_ult_skill);
    kv("kRvaGetChipUltSkillId",     o.rva_get_chip_ult_skill);
    kv("kRvaGetWildCardSkillId",    o.rva_get_wildcard_skill);
    kv("kRvaGetSmallUltSkillId",    o.rva_get_small_skill);
    kv("kPawnAimRot0",              o.pawn_aim_rot0);
    kv("kPawnAimRot1",              o.pawn_aim_rot1);
    kv("kPawnAimRot2",              o.pawn_aim_rot2);
    kv("kPawnAimRot3",              o.pawn_aim_rot3);
    kv("kRvaPawnGetCurrentWeapon",  o.rva_pawn_cur_weapon);
    kv("kRvaPawnSetAimRotation",    o.rva_pawn_set_aim_rot);
    kv("kRvaPawnIsAiming",          o.rva_pawn_is_aiming);
    kv("kRvaPawnGetIsFiring",       o.rva_pawn_is_firing);
    kv("kRvaGetAssitAimSpeed",      o.rva_get_assit_speed);
    kv("kRvaGetAssitAimSpeedImpl",  o.rva_get_assit_impl);
    kv("kRvaWeaponIsFiringImpl",    o.rva_weapon_firing_impl);
    kv("kColliderBoxX",             o.collider_box_x);
    kv("kColliderBoxY",             o.collider_box_y);
    kv("kColliderBoxZ",             o.collider_box_z);
    kv("kColliderHitGroup",         o.collider_hit_group);
    return f.good();
}

static bool WriteHppFile(const std::string& path, const CodmOffsetTable& o) {
    std::ofstream f(path, std::ios::out | std::ios::trunc);
    if (!f.is_open()) return false;
    auto e64 = [&](const char* name, const FieldVal& v) {
        f << "inline constexpr uint64_t " << std::left << std::setw(26) << name
          << " = 0x" << std::hex << std::uppercase << v.val << "ULL;" << std::dec
          << " // " << (v.verified ? "OK" : "FALLBACK") << " [" << v.source << "]\n";
    };
    auto e32 = [&](const char* name, const FieldVal& v) {
        f << "inline constexpr uint32_t " << std::left << std::setw(26) << name
          << " = 0x" << std::hex << std::uppercase << v.val << "U;" << std::dec
          << " // " << (v.verified ? "OK" : "FALLBACK") << " [" << v.source << "]\n";
    };
    f << "#pragma once\n#include <cstdint>\n\n";
    f << "// Auto-generated by BYTE codm_auto_update v1.2 (100% Read-Only)\n";
    f << "// Package: " << o.target_pkg << " | Version: " << o.game_ver << " (" << o.ver_code << ")\n\n";
    f << "namespace codm {\n";
    e64("kRvaMatchGameTypeInfoSlot", o.rva_match_game_slot);
    e64("kIl2CppStaticFieldsOff",    o.il2cpp_static_fields);
    e64("kMatchGameStaticOff",       o.match_game_static_off);
    f << "\n";
    e64("kRvaLocalPawnTypeInfoSlot", o.rva_local_pawn_slot);
    e64("kLocalPawnCtrlFieldOff",    o.local_pawn_ctrl_field);
    f << "\n";
    e64("kRvaNativeMainCameraSlot",  o.rva_native_main_cam);
    e64("kNativeCamVpMatrixOff",     o.native_cam_vp_off);
    f << "\n";
    e32("kTransformAccessOff",       o.tr_access_off);
    e32("kTransformMatricesOff",     o.tr_matrices_off);
    e32("kTransformIndicesOff",      o.tr_indices_off);
    f << "inline constexpr uint32_t " << std::left << std::setw(26) << "kTransformMatrixStride"
      << " = " << o.tr_matrix_stride.val << "U;\n\n";
    e64("kBaseGameEnemyPawns",       o.base_enemy_pawns);
    e64("kBaseGameAllVehicles",      o.base_all_vehicles);
    f << "\n";
    e64("kPawnAttackableInfo",       o.pawn_attackable_info);
    e64("kPawnMeleeRadius",          o.pawn_melee_radius);
    e64("kPawnColliderList",         o.pawn_collider_list);
    e64("kPawnBoundsX",              o.pawn_bounds_x);
    e64("kPawnBoundsY",              o.pawn_bounds_y);
    e64("kPawnBoundsZ",              o.pawn_bounds_z);
    f << "\n";
    e64("kPawnHeadBone",             o.pawn_head_bone);
    e64("kPawnIsAlive",              o.pawn_is_alive);
    e64("kPawnIsBot",                o.pawn_is_bot);
    e64("kPawnPlayerInfo",           o.pawn_player_info);
    e64("kPawnMesh",                 o.pawn_mesh);
    f << "\n";
    e64("kPawnSpineBone",            o.pawn_spine_bone);
    e64("kPawnNeckBone",             o.pawn_neck_bone);
    e64("kPawnHipsBone",             o.pawn_hips_bone);
    e64("kPawnLeftAnkleBone",        o.pawn_left_ankle_bone);
    e64("kPawnRightAnkleBone",       o.pawn_right_ankle_bone);
    f << "\n";
    e64("kAttackHealth",             o.attack_health);
    e64("kAttackMaxHealth",          o.attack_max_health);
    f << "\n";
    e64("kInfoIsPlayerDead",         o.info_is_dead);
    e64("kInfoPlayerId",             o.info_player_id);
    e64("kInfoTeamId",               o.info_team_id);
    e64("kInfoNickName",             o.info_nick_name);
    e64("kInfoLadderLevel",          o.info_ladder_level);
    e64("kInfoUltSkillId",           o.info_ult_skill_id);
    e64("kInfoWildCardSkillId",      o.info_wildcard_skill_id);
    e64("kInfoSmallSkillId",         o.info_small_skill_id);
    f << "\n";
    e64("kRvaGetUltSkillId",         o.rva_get_ult_skill);
    e64("kRvaGetChipUltSkillId",     o.rva_get_chip_ult_skill);
    e64("kRvaGetWildCardSkillId",    o.rva_get_wildcard_skill);
    e64("kRvaGetSmallUltSkillId",    o.rva_get_small_skill);
    f << "\n";
    e32("kPawnAimRot0",              o.pawn_aim_rot0);
    e32("kPawnAimRot1",              o.pawn_aim_rot1);
    e32("kPawnAimRot2",              o.pawn_aim_rot2);
    e32("kPawnAimRot3",              o.pawn_aim_rot3);
    f << "\n";
    e64("kRvaPawnGetCurrentWeapon",  o.rva_pawn_cur_weapon);
    e64("kRvaPawnSetAimRotation",    o.rva_pawn_set_aim_rot);
    e64("kRvaPawnIsAiming",          o.rva_pawn_is_aiming);
    e64("kRvaPawnGetIsFiring",       o.rva_pawn_is_firing);
    e64("kRvaGetAssitAimSpeed",      o.rva_get_assit_speed);
    e64("kRvaGetAssitAimSpeedImpl",  o.rva_get_assit_impl);
    e64("kRvaWeaponIsFiringImpl",    o.rva_weapon_firing_impl);
    f << "\n";
    e64("kColliderBoxX",             o.collider_box_x);
    e64("kColliderBoxY",             o.collider_box_y);
    e64("kColliderBoxZ",             o.collider_box_z);
    e64("kColliderHitGroup",         o.collider_hit_group);
    f << R"(
namespace bone_map {
inline constexpr int kLeftToe       = 0;
inline constexpr int kLeftCalf      = 1;
inline constexpr int kLeftThigh     = 2;
inline constexpr int kRightToe      = 3;
inline constexpr int kRightCalf     = 4;
inline constexpr int kRightThigh    = 5;
inline constexpr int kHips          = 6;
inline constexpr int kLeftHand      = 7;
inline constexpr int kLeftArm       = 8;
inline constexpr int kLeftUpperArm  = 9;
inline constexpr int kHead          = 10;
inline constexpr int kRightHand     = 11;
inline constexpr int kRightArm      = 12;
inline constexpr int kRightUpperArm = 13;
inline constexpr int kNeck          = 14;
inline constexpr int kBody          = 15;
inline constexpr int kBoneCount     = 16;
}
}
)";
    return f.good();
}

static bool WriteCppFile(const std::string& path, const CodmOffsetTable& o) {
    std::ofstream f(path, std::ios::out | std::ios::trunc);
    if (!f.is_open()) return false;
    auto d64 = [&](const char* name, const FieldVal& v) {
        f << "extern const uint64_t " << std::left << std::setw(26) << name
          << " = 0x" << std::hex << std::uppercase << v.val << "ULL;" << std::dec << "\n";
    };
    f << "// Auto-generated by BYTE codm_auto_update v1.2 (" << o.target_pkg << " " << o.game_ver << ")\n";
    f << "#include <cstdint>\n\nnamespace codm_runtime {\n";
    d64("kRvaMatchGameTypeInfoSlot", o.rva_match_game_slot);
    d64("kIl2CppStaticFieldsOff",    o.il2cpp_static_fields);
    d64("kMatchGameStaticOff",       o.match_game_static_off);
    d64("kRvaLocalPawnTypeInfoSlot", o.rva_local_pawn_slot);
    d64("kLocalPawnCtrlFieldOff",    o.local_pawn_ctrl_field);
    d64("kRvaNativeMainCameraSlot",  o.rva_native_main_cam);
    d64("kNativeCamVpMatrixOff",     o.native_cam_vp_off);
    d64("kBaseGameEnemyPawns",       o.base_enemy_pawns);
    d64("kBaseGameAllVehicles",      o.base_all_vehicles);
    d64("kPawnAttackableInfo",       o.pawn_attackable_info);
    d64("kPawnMeleeRadius",          o.pawn_melee_radius);
    d64("kPawnColliderList",         o.pawn_collider_list);
    d64("kPawnBoundsX",              o.pawn_bounds_x);
    d64("kPawnBoundsY",              o.pawn_bounds_y);
    d64("kPawnBoundsZ",              o.pawn_bounds_z);
    d64("kPawnHeadBone",             o.pawn_head_bone);
    d64("kPawnIsAlive",              o.pawn_is_alive);
    d64("kPawnIsBot",                o.pawn_is_bot);
    d64("kPawnPlayerInfo",           o.pawn_player_info);
    d64("kPawnMesh",                 o.pawn_mesh);
    d64("kPawnSpineBone",            o.pawn_spine_bone);
    d64("kPawnNeckBone",             o.pawn_neck_bone);
    d64("kPawnHipsBone",             o.pawn_hips_bone);
    d64("kPawnLeftAnkleBone",        o.pawn_left_ankle_bone);
    d64("kPawnRightAnkleBone",       o.pawn_right_ankle_bone);
    d64("kAttackHealth",             o.attack_health);
    d64("kAttackMaxHealth",          o.attack_max_health);
    d64("kInfoIsPlayerDead",         o.info_is_dead);
    d64("kInfoPlayerId",             o.info_player_id);
    d64("kInfoTeamId",               o.info_team_id);
    d64("kInfoNickName",             o.info_nick_name);
    d64("kInfoLadderLevel",          o.info_ladder_level);
    d64("kInfoUltSkillId",           o.info_ult_skill_id);
    d64("kInfoWildCardSkillId",      o.info_wildcard_skill_id);
    d64("kInfoSmallSkillId",         o.info_small_skill_id);
    d64("kRvaGetUltSkillId",         o.rva_get_ult_skill);
    d64("kRvaGetChipUltSkillId",     o.rva_get_chip_ult_skill);
    d64("kRvaGetWildCardSkillId",    o.rva_get_wildcard_skill);
    d64("kRvaGetSmallUltSkillId",    o.rva_get_small_skill);
    d64("kPawnAimRot0",              o.pawn_aim_rot0);
    d64("kPawnAimRot1",              o.pawn_aim_rot1);
    d64("kPawnAimRot2",              o.pawn_aim_rot2);
    d64("kPawnAimRot3",              o.pawn_aim_rot3);
    d64("kRvaPawnGetCurrentWeapon",  o.rva_pawn_cur_weapon);
    d64("kRvaPawnSetAimRotation",    o.rva_pawn_set_aim_rot);
    d64("kRvaPawnIsAiming",          o.rva_pawn_is_aiming);
    d64("kRvaPawnGetIsFiring",       o.rva_pawn_is_firing);
    d64("kRvaGetAssitAimSpeed",      o.rva_get_assit_speed);
    d64("kRvaGetAssitAimSpeedImpl",  o.rva_get_assit_impl);
    d64("kRvaWeaponIsFiringImpl",    o.rva_weapon_firing_impl);
    d64("kColliderBoxX",             o.collider_box_x);
    d64("kColliderBoxY",             o.collider_box_y);
    d64("kColliderBoxZ",             o.collider_box_z);
    d64("kColliderHitGroup",         o.collider_hit_group);
    f << "} // namespace codm_runtime\n";
    return f.good();
}

} // namespace

int main(int argc, char** argv) {
    std::string dev_path = "/dev/diag_ipc0";
    std::string pkg_arg;
    std::string ver_name = "unknown";
    std::string ver_code = "0";
    std::string out_hpp, out_cpp, out_ini, out_report;

    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        auto next = [&]() -> std::string { return (i + 1 < argc) ? argv[++i] : ""; };
        if (a == "--dev") dev_path = next();
        else if (a == "--pkg") pkg_arg = next();
        else if (a == "--ver") ver_name = next();
        else if (a == "--vcode") ver_code = next();
        else if (a == "--out-hpp") out_hpp = next();
        else if (a == "--out-cpp") out_cpp = next();
        else if (a == "--out-ini") out_ini = next();
        else if (a == "--out-report") out_report = next();
    }

    ReportLog log;
    log.Printf("=== BYTE Engineering — CODM Auto-Offset Updater v1.2 (100%% Read-Only, 2-Hop IL2CPP) ===\n");

    int32_t pid = -1;
    std::string chosen_pkg = pkg_arg;
    if (!pkg_arg.empty() && pkg_arg != "auto") {
        pid = byte_mem::Client::FindPidByPackage(pkg_arg.c_str());
    } else {
        static const char* kPkgs[] = {
            "com.garena.game.codm",
            "com.activision.callofduty.shooter",
            "com.vng.codmvn",
            "com.tencent.tmgp.cod"
        };
        for (const char* p : kPkgs) {
            pid = byte_mem::Client::FindPidByPackage(p);
            if (pid > 0) { chosen_pkg = p; break; }
        }
    }
    if (pid <= 0) {
        log.Printf("[ERROR] CODM process not running. Launch CODM and enter Practice Range or a Match first.\n");
        return 1;
    }

    byte_mem::Client cli;
    if (!cli.Open(dev_path)) {
        log.Printf("[ERROR] Failed to open kernel driver node: %s\n", dev_path.c_str());
        return 2;
    }
    cli.SetTargetPid(pid);

    uint64_t unity_base = 0, unity_span = 0;
    std::vector<MemRegion> rw_regions;
    if (!ParseUnityRegions(pid, cli, unity_base, unity_span, rw_regions)) {
        uint64_t sz = 0;
        if (!cli.GetModuleBase("libunity.so", unity_base, sz) || unity_base == 0) {
            log.Printf("[ERROR] Failed to locate libunity.so in PID %d\n", pid);
            return 3;
        }
        unity_span = (sz > 0) ? sz : (260ULL << 20);
    }

    CodmOffsetTable out{};
    out.target_pkg = chosen_pkg.empty() ? "com.garena.game.codm" : chosen_pkg;
    out.game_ver   = ver_name;
    out.ver_code   = ver_code;
    out.tr_access_off.verified    = true; out.tr_access_off.source    = "UNITY_CORE";
    out.tr_matrices_off.verified  = true; out.tr_matrices_off.source  = "UNITY_CORE";
    out.tr_indices_off.verified   = true; out.tr_indices_off.source   = "UNITY_CORE";
    out.tr_matrix_stride.verified = true; out.tr_matrix_stride.source = "UNITY_CORE";

    log.Printf("[INFO] PID=%d Package=%s Version=%s(%s)\n", pid, out.target_pkg.c_str(), ver_name.c_str(), ver_code.c_str());
    log.Printf("[INFO] libunity.so base=0x%llx span=0x%llx rw_segments=%zu\n",
               static_cast<unsigned long long>(unity_base),
               static_cast<unsigned long long>(unity_span),
               rw_regions.size());

    // =========================================================================
    // PHASE 1: Page-by-page (4 KiB) batched .data/.bss scanner across full [min_u, max_u]
    // =========================================================================
    struct RawCand { uint64_t slot_rva; uint64_t ptr; };
    std::vector<RawCand> ptr_cands;
    ptr_cands.reserve(65536);

    size_t pages_total = 0, pages_mapped = 0;
    std::vector<uint8_t> page_slab(kBatchOps * kPageSize, 0);
    std::vector<byte_batch_item> batch_ops;
    batch_ops.reserve(kBatchOps);

    for (const auto& reg : rw_regions) {
        const uint64_t reg_sz = reg.end - reg.start;
        if (reg_sz == 0 || reg_sz > (64ULL << 20)) continue;
        const uint64_t num_pages = (reg_sz + kPageSize - 1ULL) / kPageSize;
        for (uint64_t p0 = 0; p0 < num_pages; p0 += kBatchOps) {
            const size_t n = static_cast<size_t>(std::min<uint64_t>(kBatchOps, num_pages - p0));
            batch_ops.clear();
            for (size_t k = 0; k < n; ++k) {
                const uint64_t pg_va = reg.start + (p0 + k) * kPageSize;
                const uint32_t sz = static_cast<uint32_t>(std::min<uint64_t>(kPageSize, reg.end - pg_va));
                byte_batch_item it{};
                it.target_addr = pg_va;
                it.user_buf    = reinterpret_cast<uint64_t>(page_slab.data() + k * kPageSize);
                it.size        = sz;
                batch_ops.push_back(it);
            }
            pages_total += n;
            if (!cli.BatchRead(batch_ops)) continue;
            for (size_t k = 0; k < n; ++k) {
                if (batch_ops[k].status != 0) continue;
                ++pages_mapped;
                const uint8_t* pbuf = page_slab.data() + k * kPageSize;
                const uint32_t sz = batch_ops[k].size;
                const uint64_t pg_va = batch_ops[k].target_addr;
                for (uint32_t i = 0; i + 8U <= sz; i += 8U) {
                    uint64_t v = 0; std::memcpy(&v, pbuf + i, 8);
                    const uint64_t uv = Untag(v);
                    if (!IsLikelyPtr(uv) || (uv & 7ULL) != 0ULL) continue;
                    if (uv >= unity_base && uv < unity_base + unity_span) continue;
                    const uint64_t slot_va = pg_va + i;
                    if (slot_va < unity_base) continue;
                    ptr_cands.push_back(RawCand{ slot_va - unity_base, uv });
                }
            }
        }
    }
    log.Printf("[SCAN] Page-safe scan: %zu/%zu 4KiB pages mapped, %zu heap pointers collected\n",
               pages_mapped, pages_total, ptr_cands.size());

    // =========================================================================
    // PHASE 2: Batched 1-Hop (Il2CppClass*) AND 2-Hop (Il2CppClass**, CODM standard) discovery!
    // =========================================================================
    std::unordered_map<uint64_t, std::array<uint64_t, 4>> hop1_hdrs;
    std::vector<uint64_t> uniq_p1;
    uniq_p1.reserve(ptr_cands.size());
    {
        std::unordered_set<uint64_t> seen_u;
        for (const auto& rc : ptr_cands) {
            if (seen_u.insert(rc.ptr).second) uniq_p1.push_back(rc.ptr);
        }
    }

    std::vector<std::array<uint64_t, 4>> batch_hdrs(kBatchOps);
    for (size_t base_i = 0; base_i < uniq_p1.size(); base_i += kBatchOps) {
        const size_t n = std::min<size_t>(kBatchOps, uniq_p1.size() - base_i);
        batch_ops.clear();
        for (size_t k = 0; k < n; ++k) {
            byte_batch_item it{};
            it.target_addr = uniq_p1[base_i + k];
            it.user_buf    = reinterpret_cast<uint64_t>(batch_hdrs[k].data());
            it.size        = 32U;
            batch_ops.push_back(it);
        }
        if (!cli.BatchRead(batch_ops)) continue;
        for (size_t k = 0; k < n; ++k) {
            if (batch_ops[k].status != 0) continue;
            hop1_hdrs.emplace(uniq_p1[base_i + k], batch_hdrs[k]);
        }
    }

    // Collect 2-hop target pointers (`p2 = *(u64*)p1`) — CODM stores `Il2CppClass**` in .data slots!
    std::unordered_map<uint64_t, uint64_t> p1_to_p2;
    std::vector<uint64_t> uniq_p2;
    uniq_p2.reserve(hop1_hdrs.size());
    {
        std::unordered_set<uint64_t> seen_p2;
        for (const auto& kv : hop1_hdrs) {
            const uint64_t p2 = Untag(kv.second[0]);
            if (!IsLikelyPtr(p2) || (p2 & 7ULL) != 0ULL) continue;
            if (p2 >= unity_base && p2 < unity_base + unity_span) continue;
            p1_to_p2.emplace(kv.first, p2);
            if (!hop1_hdrs.count(p2) && seen_p2.insert(p2).second) {
                uniq_p2.push_back(p2);
            }
        }
    }

    std::unordered_map<uint64_t, std::array<uint64_t, 4>> klass_cand_hdrs;
    for (const auto& kv : hop1_hdrs) {
        if (IsLikelyPtr(Untag(kv.second[2]))) klass_cand_hdrs.emplace(kv.first, kv.second);
    }
    for (size_t base_i = 0; base_i < uniq_p2.size(); base_i += kBatchOps) {
        const size_t n = std::min<size_t>(kBatchOps, uniq_p2.size() - base_i);
        batch_ops.clear();
        for (size_t k = 0; k < n; ++k) {
            byte_batch_item it{};
            it.target_addr = uniq_p2[base_i + k];
            it.user_buf    = reinterpret_cast<uint64_t>(batch_hdrs[k].data());
            it.size        = 32U;
            batch_ops.push_back(it);
        }
        if (!cli.BatchRead(batch_ops)) continue;
        for (size_t k = 0; k < n; ++k) {
            if (batch_ops[k].status != 0) continue;
            if (IsLikelyPtr(Untag(batch_hdrs[k][2]))) {
                klass_cand_hdrs.emplace(uniq_p2[base_i + k], batch_hdrs[k]);
            }
        }
    }

    // Batch-validate candidate Il2CppClass* name strings (+0x10) and namespace (+0x18) / image (+0x00)
    std::unordered_map<std::string, std::vector<ClassInfoEntry>> classes_by_lower;
    std::unordered_map<uint64_t, ClassInfoEntry> klass_by_ptr;
    std::unordered_set<uint64_t> failed_klass_ptrs;

    {
        std::vector<uint64_t> cand_ks;
        cand_ks.reserve(klass_cand_hdrs.size());
        for (const auto& kv : klass_cand_hdrs) cand_ks.push_back(kv.first);

        std::vector<std::array<char, 64>> name_bufs(kBatchOps);
        std::vector<std::array<char, 64>> ns_bufs(kBatchOps);
        for (size_t b = 0; b < cand_ks.size(); b += kBatchOps) {
            const size_t n = std::min<size_t>(kBatchOps, cand_ks.size() - b);
            batch_ops.clear();
            for (size_t k = 0; k < n; ++k) {
                const auto& h = klass_cand_hdrs[cand_ks[b + k]];
                byte_batch_item itn{};
                itn.target_addr = Untag(h[2]);
                itn.user_buf    = reinterpret_cast<uint64_t>(name_bufs[k].data());
                itn.size        = 63U;
                batch_ops.push_back(itn);

                byte_batch_item itns{};
                const uint64_t nsp = Untag(h[3]);
                itns.target_addr = IsLikelyPtr(nsp) ? nsp : 0ULL;
                itns.user_buf    = reinterpret_cast<uint64_t>(ns_bufs[k].data());
                itns.size        = 63U;
                batch_ops.push_back(itns);
            }
            cli.BatchRead(batch_ops);
            for (size_t k = 0; k < n; ++k) {
                const uint64_t kp = cand_ks[b + k];
                if (batch_ops[k * 2U].status != 0) { failed_klass_ptrs.insert(kp); continue; }
                name_bufs[k][63] = '\0';
                std::string cn;
                if (!ParseCStringFromBuf(name_bufs[k].data(), 63, cn) || !IsValidIdentStr(cn, false, false)) {
                    failed_klass_ptrs.insert(kp);
                    continue;
                }
                std::string cns;
                const bool has_ns_ptr = IsLikelyPtr(Untag(klass_cand_hdrs[kp][3]));
                if (has_ns_ptr) {
                    if (batch_ops[k * 2U + 1U].status != 0) { failed_klass_ptrs.insert(kp); continue; }
                    ns_bufs[k][63] = '\0';
                    if (!ParseCStringFromBuf(ns_bufs[k].data(), 63, cns) || !IsValidIdentStr(cns, true, true)) {
                        failed_klass_ptrs.insert(kp);
                        continue;
                    }
                }
                // Optional Il2CppImage* name read (+0x00 or +0x08 on image)
                std::string cimg;
                const uint64_t img_p = Untag(klass_cand_hdrs[kp][0]);
                if (IsLikelyPtr(img_p)) {
                    uint64_t iq[2]{};
                    if (cli.ReadRaw(img_p, iq, sizeof(iq))) {
                        for (int j = 0; j < 2; ++j) {
                            std::string in;
                            if (IsLikelyPtr(iq[j]) && ReadCString(cli, iq[j], in, 64) && IsValidIdentStr(in, false, true)) {
                                cimg = in;
                                break;
                            }
                        }
                    }
                }
                if (cimg.empty() && !has_ns_ptr) { failed_klass_ptrs.insert(kp); continue; }
                klass_by_ptr.emplace(kp, ClassInfoEntry{ kp, 0ULL, false, cn, cns, cimg });
            }
        }
    }

    // Bind validated Il2CppClass* entries back to their .data/.bss slot RVAs (preferring 2-hop CODM slots!)
    for (const auto& rc : ptr_cands) {
        auto it2 = p1_to_p2.find(rc.ptr);
        if (it2 != p1_to_p2.end()) {
            auto kit = klass_by_ptr.find(it2->second);
            if (kit != klass_by_ptr.end()) {
                ClassInfoEntry ce = kit->second;
                ce.bss_slot_rva = rc.slot_rva;
                ce.is_two_hop   = true;
                if (kit->second.bss_slot_rva == 0ULL) {
                    kit->second.bss_slot_rva = rc.slot_rva;
                    kit->second.is_two_hop   = true;
                }
                classes_by_lower[ToLower(ce.name)].push_back(ce);
                continue;
            }
        }
        auto kit = klass_by_ptr.find(rc.ptr);
        if (kit != klass_by_ptr.end()) {
            ClassInfoEntry ce = kit->second;
            ce.bss_slot_rva = rc.slot_rva;
            ce.is_two_hop   = false;
            if (kit->second.bss_slot_rva == 0ULL) kit->second.bss_slot_rva = rc.slot_rva;
            classes_by_lower[ToLower(ce.name)].push_back(ce);
        }
    }
    log.Printf("[SCAN] Identified %zu unique Il2CppClass* entries (1-hop + 2-hop, %zu non-class cached/skipped)\n",
               klass_by_ptr.size(), failed_klass_ptrs.size());

    // =========================================================================
    // PHASE 3: Calibrate Il2CppClass Layout + Find Live MatchGame & LocalPawn Singletons
    // =========================================================================
    Il2CppLayout lay{};
    uint64_t match_game_klass = 0;
    uint64_t match_game_obj   = 0;
    uint64_t local_ctrl_obj   = 0;
    uint64_t local_pawn_obj   = 0;
    uint64_t enemy_pawn_obj   = 0;
    uint64_t pawn_klass       = 0;

    auto try_cal_from_name = [&](const std::string& nm) {
        if (lay.calibrated) return;
        auto it = classes_by_lower.find(ToLower(nm));
        if (it != classes_by_lower.end() && !it->second.empty()) {
            CalibrateIl2CppLayout(cli, it->second[0].klass, unity_base, unity_span, lay, log);
        }
    };
    try_cal_from_name("MatchGame");
    try_cal_from_name("BaseGame");
    try_cal_from_name("Pawn");
    try_cal_from_name("PlayerInfo");
    if (!lay.calibrated) {
        for (const auto& kv : klass_by_ptr) {
            if (kv.second.image.find("Assembly-CSharp") != std::string::npos ||
                kv.second.image.find("Game") != std::string::npos) {
                CalibrateIl2CppLayout(cli, kv.first, unity_base, unity_span, lay, log);
                if (lay.calibrated) break;
            }
        }
    }

    auto obj_matches_class = [&](uint64_t obj, uint64_t target_k, const char* name_sub) -> bool {
        obj = Untag(obj);
        if (!IsLikelyPtr(obj)) return false;
        uint64_t k = 0;
        if (!cli.Read<uint64_t>(obj, k) || !IsLikelyPtr(k)) return false;
        k = Untag(k);
        for (int d = 0; d < 8 && IsLikelyPtr(k); ++d) {
            if (target_k != 0 && k == target_k) return true;
            std::string cn, cns, cimg;
            if (ProbeIl2CppClassHeader(cli, k, cn, cns, cimg, lay.name_off, lay.ns_off)) {
                if (name_sub && ToLower(cn).find(name_sub) != std::string::npos) return true;
            }
            if (lay.parent_off == 0) break;
            uint64_t p = 0;
            if (!cli.Read<uint64_t>(k + lay.parent_off, p)) break;
            p = Untag(p);
            if (p == k) break;
            k = p;
        }
        return false;
    };

    auto build_sf_offsets = [&]() {
        std::vector<uint32_t> offs = { lay.static_fields_off };
        if (offs[0] != static_cast<uint32_t>(codm::kIl2CppStaticFieldsOff)) {
            offs.push_back(static_cast<uint32_t>(codm::kIl2CppStaticFieldsOff));
        }
        for (uint32_t o = 0x58U; o <= 0xD0U; o += 8U) {
            if (std::find(offs.begin(), offs.end(), o) == offs.end()) offs.push_back(o);
        }
        return offs;
    };

    auto probe_match_game_candidate = [&](uint64_t slot_rva, uint64_t klass, const char* src_tag) -> bool {
        for (uint32_t sfo : build_sf_offsets()) {
            uint64_t sf = 0;
            if (!cli.Read<uint64_t>(klass + sfo, sf) || !IsLikelyPtr(sf)) continue;
            sf = Untag(sf);
            for (uint32_t ioff = 0; ioff <= 0x38U; ioff += 8U) {
                uint64_t inst = 0;
                if (!cli.Read<uint64_t>(sf + ioff, inst) || !IsLikelyPtr(inst)) continue;
                inst = Untag(inst);
                if (obj_matches_class(inst, klass, "game")) {
                    lay.static_fields_off = sfo;
                    out.il2cpp_static_fields = { sfo, true, out.il2cpp_static_fields.desc, "LIVE_SINGLETON" };
                    out.rva_match_game_slot  = { slot_rva, true, out.rva_match_game_slot.desc, src_tag };
                    out.match_game_static_off= { ioff, true, out.match_game_static_off.desc, "LIVE_SINGLETON" };
                    match_game_klass = klass;
                    match_game_obj   = inst;
                    return true;
                }
            }
        }
        return false;
    };

    // Step 3A: Probe default baseline MatchGame slot — BOTH 2-hop (CODM `{ rva, 0x0, 0x78, 0x8 }`) AND 1-hop!
    {
        uint64_t p1 = 0, p2 = 0;
        if (cli.Read<uint64_t>(unity_base + codm::kRvaMatchGameTypeInfoSlot, p1) && IsLikelyPtr(p1)) {
            p1 = Untag(p1);
            if (cli.Read<uint64_t>(p1, p2) && IsLikelyPtr(p2)) {
                p2 = Untag(p2);
                if (!lay.calibrated) CalibrateIl2CppLayout(cli, p2, unity_base, unity_span, lay, log);
                if (!probe_match_game_candidate(codm::kRvaMatchGameTypeInfoSlot, p2, "BSS_DEFAULT_2HOP")) {
                    // Direct live check via overlay's exact chain `{ rva, 0x0, 0x78, 0x8 }` (works even if names are obfuscated!)
                    uint64_t sf = 0, inst = 0;
                    if (cli.Read<uint64_t>(p2 + codm::kIl2CppStaticFieldsOff, sf) && IsLikelyPtr(sf) &&
                        cli.Read<uint64_t>(Untag(sf) + codm::kMatchGameStaticOff, inst) && IsLikelyPtr(inst)) {
                        inst = Untag(inst);
                        uint64_t ok = 0;
                        if (cli.Read<uint64_t>(inst, ok) && IsLikelyPtr(ok)) {
                            ok = Untag(ok);
                            if (!lay.calibrated) CalibrateIl2CppLayout(cli, ok, unity_base, unity_span, lay, log);
                            match_game_klass = p2;
                            match_game_obj   = inst;
                            out.rva_match_game_slot   = { codm::kRvaMatchGameTypeInfoSlot, true, out.rva_match_game_slot.desc, "LIVE_CHAIN_2HOP" };
                            out.il2cpp_static_fields  = { codm::kIl2CppStaticFieldsOff,    true, out.il2cpp_static_fields.desc, "LIVE_CHAIN_2HOP" };
                            out.match_game_static_off = { codm::kMatchGameStaticOff,       true, out.match_game_static_off.desc, "LIVE_CHAIN_2HOP" };
                            if (!lay.calibrated) {
                                DumpLiveKlassDiag(cli, "MatchGame_Slot_p2", p2, log);
                                DumpLiveKlassDiag(cli, "MatchGame_Obj_klass", ok, log);
                            }
                        }
                    }
                }
            }
            if (!out.rva_match_game_slot.verified) {
                if (!lay.calibrated) CalibrateIl2CppLayout(cli, p1, unity_base, unity_span, lay, log);
                probe_match_game_candidate(codm::kRvaMatchGameTypeInfoSlot, p1, "BSS_DEFAULT_1HOP");
            }
        }
    }

    // Step 3B: Fallback scan across all discovered .data/.bss Il2CppClass* entries (preferring 2-hop slots!)
    if (!out.rva_match_game_slot.verified) {
        for (const char* cname : { "matchgame", "basegame", "battleroyalegame", "mpgame" }) {
            auto it = classes_by_lower.find(cname);
            if (it == classes_by_lower.end()) continue;
            for (int pass = 0; pass < 2 && !out.rva_match_game_slot.verified; ++pass) {
                const bool want_2hop = (pass == 0);
                for (const auto& ce : it->second) {
                    if (ce.bss_slot_rva == 0 || ce.is_two_hop != want_2hop) continue;
                    if (!lay.calibrated) CalibrateIl2CppLayout(cli, ce.klass, unity_base, unity_span, lay, log);
                    if (probe_match_game_candidate(ce.bss_slot_rva, ce.klass, want_2hop ? "BSS_TYPEINFO_2HOP" : "BSS_TYPEINFO_1HOP")) break;
                }
            }
            if (out.rva_match_game_slot.verified) break;
        }
    }

    if (match_game_obj != 0) {
        std::string cn, cns, cimg;
        uint64_t ok = 0; cli.Read<uint64_t>(match_game_obj, ok);
        ProbeIl2CppClassHeader(cli, ok, cn, cns, cimg, lay.name_off, lay.ns_off);
        log.Printf("[MATCH] MatchGame slot=0x%llx static_fields=+0x%llx inst_off=+0x%llx obj=0x%llx (%s)\n",
                   static_cast<unsigned long long>(out.rva_match_game_slot.val),
                   static_cast<unsigned long long>(out.il2cpp_static_fields.val),
                   static_cast<unsigned long long>(out.match_game_static_off.val),
                   static_cast<unsigned long long>(match_game_obj),
                   cn.empty() ? "unknown" : cn.c_str());
    } else {
        log.Printf("[WARN] Live MatchGame singleton not active (enter Practice Range or a Match for full live verification).\n");
    }

    if (match_game_klass != 0 && lay.fields_off != 0) {
        uint64_t rt_k = 0;
        if (match_game_obj != 0 && cli.Read<uint64_t>(match_game_obj, rt_k) && IsLikelyPtr(rt_k)) rt_k = Untag(rt_k);
        else rt_k = match_game_klass;
        auto bg_fields = ReflectClassFields(cli, rt_k, lay, 8);
        if (const auto* f = FindFieldByNames(bg_fields,
                { "enemypawns", "m_enemypawns", "m_allenemypawns", "allenemypawns" }, { "enemypawn" })) {
            out.base_enemy_pawns = { static_cast<uint64_t>(f->offset), true, out.base_enemy_pawns.desc, "IL2CPP_FIELD:" + f->name };
        }
        if (const auto* f = FindFieldByNames(bg_fields,
                { "allvehicles", "m_allvehicles", "vehicles", "m_vehicles" }, { "vehicle" })) {
            out.base_all_vehicles = { static_cast<uint64_t>(f->offset), true, out.base_all_vehicles.desc, "IL2CPP_FIELD:" + f->name };
        }
    }

    // Even if EnemyPawns wasn't reflected by name, live-verify MatchGame->EnemyPawns list!
    if (match_game_obj != 0) {
        uint64_t list_ptr = 0;
        if (cli.Read<uint64_t>(match_game_obj + out.base_enemy_pawns.val, list_ptr) && IsLikelyPtr(list_ptr)) {
            list_ptr = Untag(list_ptr);
            uint64_t items = 0; int32_t cnt = 0;
            cli.Read<uint64_t>(list_ptr + 0x10ULL, items);
            cli.Read<int32_t>(list_ptr + 0x18ULL, cnt);
            items = Untag(items);
            if (IsLikelyPtr(items) && cnt > 0 && cnt <= 256) {
                for (int i = 0; i < std::min(cnt, 16); ++i) {
                    uint64_t ep = 0;
                    if (cli.Read<uint64_t>(items + 0x20ULL + static_cast<uint64_t>(i) * 8ULL, ep) && IsLikelyPtr(ep)) {
                        enemy_pawn_obj = Untag(ep);
                        uint64_t pk = 0;
                        if (cli.Read<uint64_t>(enemy_pawn_obj, pk) && IsLikelyPtr(pk)) pawn_klass = Untag(pk);
                        break;
                    }
                }
                if (!out.base_enemy_pawns.verified && enemy_pawn_obj != 0) {
                    out.base_enemy_pawns.verified = true;
                    out.base_enemy_pawns.source   = "LIVE_ENEMY_LIST";
                }
                log.Printf("[MATCH] EnemyPawns list=0x%llx count=%d sample_pawn=0x%llx\n",
                           static_cast<unsigned long long>(list_ptr), cnt,
                           static_cast<unsigned long long>(enemy_pawn_obj));
            }
        }
    }

    // Probe LocalCtrl (supports BOTH 2-hop and 1-hop slots + independent static_fields calibration!)
    auto probe_local_ctrl_candidate = [&](uint64_t slot_rva, uint64_t klass, const char* src_tag) -> bool {
        const auto sf_list = out.il2cpp_static_fields.verified
            ? std::vector<uint32_t>{ lay.static_fields_off }
            : build_sf_offsets();

        for (uint32_t sfo : sf_list) {
            uint64_t sf = 0;
            if (!cli.Read<uint64_t>(klass + sfo, sf) || !IsLikelyPtr(sf)) continue;
            sf = Untag(sf);
            for (uint32_t ioff = 0; ioff <= 0x38U; ioff += 8U) {
                uint64_t ctrl = 0;
                if (!cli.Read<uint64_t>(sf + ioff, ctrl) || !IsLikelyPtr(ctrl)) continue;
                ctrl = Untag(ctrl);
                if (!obj_matches_class(ctrl, klass, nullptr)) continue;

                uint64_t ctrl_k = 0;
                if (!cli.Read<uint64_t>(ctrl, ctrl_k) || !IsLikelyPtr(ctrl_k)) continue;
                ctrl_k = Untag(ctrl_k);

                if (lay.fields_off != 0) {
                    auto cfields = ReflectClassFields(cli, ctrl_k, lay, 6);
                    for (const auto& f : cfields) {
                        if (f.is_static || f.offset < 0x10 || f.offset > 0x300) continue;
                        const std::string ln = ToLower(f.name);
                        if (ln.find("pawn") == std::string::npos && ln.find("player") == std::string::npos) continue;
                        uint64_t cand_p = 0;
                        if (cli.Read<uint64_t>(ctrl + static_cast<uint64_t>(f.offset), cand_p) && IsLikelyPtr(cand_p)) {
                            cand_p = Untag(cand_p);
                            if (obj_matches_class(cand_p, pawn_klass, "pawn")) {
                                lay.static_fields_off = sfo;
                                if (!out.il2cpp_static_fields.verified) {
                                    out.il2cpp_static_fields = { sfo, true, out.il2cpp_static_fields.desc, "LIVE_LOCAL_CTRL" };
                                }
                                out.rva_local_pawn_slot   = { slot_rva, true, out.rva_local_pawn_slot.desc, src_tag };
                                out.local_pawn_ctrl_field = { static_cast<uint64_t>(f.offset), true, out.local_pawn_ctrl_field.desc, "IL2CPP_FIELD:" + f.name };
                                local_ctrl_obj   = ctrl;
                                local_pawn_obj   = cand_p;
                                if (pawn_klass == 0) { cli.Read<uint64_t>(cand_p, pawn_klass); pawn_klass = Untag(pawn_klass); }
                                return true;
                            }
                        }
                    }
                }
                for (uint32_t fo = 0x18U; fo <= 0x180U; fo += 8U) {
                    uint64_t cand_p = 0;
                    if (!cli.Read<uint64_t>(ctrl + fo, cand_p) || !IsLikelyPtr(cand_p)) continue;
                    cand_p = Untag(cand_p);
                    if (obj_matches_class(cand_p, pawn_klass, "pawn")) {
                        lay.static_fields_off = sfo;
                        if (!out.il2cpp_static_fields.verified) {
                            out.il2cpp_static_fields = { sfo, true, out.il2cpp_static_fields.desc, "LIVE_LOCAL_CTRL" };
                        }
                        out.rva_local_pawn_slot   = { slot_rva, true, out.rva_local_pawn_slot.desc, src_tag };
                        out.local_pawn_ctrl_field = { fo, true, out.local_pawn_ctrl_field.desc, "LIVE_PAWN_PTR" };
                        local_ctrl_obj   = ctrl;
                        local_pawn_obj   = cand_p;
                        if (pawn_klass == 0) { cli.Read<uint64_t>(cand_p, pawn_klass); pawn_klass = Untag(pawn_klass); }
                        return true;
                    }
                }
            }
        }
        return false;
    };

    {
        uint64_t p1 = 0, p2 = 0;
        if (cli.Read<uint64_t>(unity_base + codm::kRvaLocalPawnTypeInfoSlot, p1) && IsLikelyPtr(p1)) {
            p1 = Untag(p1);
            if (cli.Read<uint64_t>(p1, p2) && IsLikelyPtr(p2)) {
                p2 = Untag(p2);
                if (!probe_local_ctrl_candidate(codm::kRvaLocalPawnTypeInfoSlot, p2, "BSS_DEFAULT_2HOP")) {
                    // Direct live check via overlay's exact chain `{ rva, 0x0, 0x78, 0x0 } -> +0x70`
                    uint64_t sf = 0, ctrl = 0, lp = 0;
                    if (cli.Read<uint64_t>(p2 + lay.static_fields_off, sf) && IsLikelyPtr(sf) &&
                        cli.Read<uint64_t>(Untag(sf) + 0x0ULL, ctrl) && IsLikelyPtr(ctrl) &&
                        cli.Read<uint64_t>(Untag(ctrl) + codm::kLocalPawnCtrlFieldOff, lp) && IsLikelyPtr(lp)) {
                        local_ctrl_obj = Untag(ctrl);
                        local_pawn_obj = Untag(lp);
                        out.rva_local_pawn_slot   = { codm::kRvaLocalPawnTypeInfoSlot, true, out.rva_local_pawn_slot.desc, "LIVE_CHAIN_2HOP" };
                        out.local_pawn_ctrl_field = { codm::kLocalPawnCtrlFieldOff,    true, out.local_pawn_ctrl_field.desc, "LIVE_CHAIN_2HOP" };
                        if (pawn_klass == 0) { cli.Read<uint64_t>(local_pawn_obj, pawn_klass); pawn_klass = Untag(pawn_klass); }
                    }
                }
            }
            if (!out.rva_local_pawn_slot.verified) {
                probe_local_ctrl_candidate(codm::kRvaLocalPawnTypeInfoSlot, p1, "BSS_DEFAULT_1HOP");
            }
        }
    }
    if (!out.rva_local_pawn_slot.verified) {
        for (const auto& kv : classes_by_lower) {
            const std::string& nm = kv.first;
            if (nm.find("local") == std::string::npos && nm.find("playercontroller") == std::string::npos &&
                nm.find("gameplay") == std::string::npos && nm.find("battle") == std::string::npos &&
                nm.find("pawn") == std::string::npos) continue;
            for (int pass = 0; pass < 2 && !out.rva_local_pawn_slot.verified; ++pass) {
                const bool want_2hop = (pass == 0);
                for (const auto& ce : kv.second) {
                    if (ce.bss_slot_rva == 0 || ce.is_two_hop != want_2hop) continue;
                    if (probe_local_ctrl_candidate(ce.bss_slot_rva, ce.klass, want_2hop ? "BSS_TYPEINFO_2HOP" : "BSS_TYPEINFO_1HOP")) break;
                }
            }
            if (out.rva_local_pawn_slot.verified) break;
        }
    }
    if (local_pawn_obj != 0) {
        log.Printf("[LOCAL] LocalCtrl slot=0x%llx ctrl=0x%llx +0x%llx -> LocalPawn=0x%llx\n",
                   static_cast<unsigned long long>(out.rva_local_pawn_slot.val),
                   static_cast<unsigned long long>(local_ctrl_obj),
                   static_cast<unsigned long long>(out.local_pawn_ctrl_field.val),
                   static_cast<unsigned long long>(local_pawn_obj));
    }

    if (pawn_klass == 0) {
        auto it = classes_by_lower.find("pawn");
        if (it != classes_by_lower.end() && !it->second.empty()) pawn_klass = it->second[0].klass;
    }

    const uint64_t sample_pawn = (local_pawn_obj != 0) ? local_pawn_obj : enemy_pawn_obj;
    if (pawn_klass != 0 && !lay.calibrated) {
        CalibrateIl2CppLayout(cli, pawn_klass, unity_base, unity_span, lay, log);
        if (!lay.calibrated) DumpLiveKlassDiag(cli, "Pawn_klass", pawn_klass, log);
    }

    // =========================================================================
    // PHASE 4: Bulk Field & Method Reflection (Pawn, AttackableInfo, PlayerInfo, Collider)
    // =========================================================================
    if (pawn_klass != 0 && lay.fields_off != 0) {
        auto pfields = ReflectClassFields(cli, pawn_klass, lay, 10);
        auto set_pf = [&](FieldVal& dst, const std::vector<std::string>& ex, const std::vector<std::string>& sub = {}) {
            if (const auto* f = FindFieldByNames(pfields, ex, sub)) {
                dst = { static_cast<uint64_t>(f->offset), true, dst.desc, "IL2CPP_FIELD:" + f->name };
            }
        };
        set_pf(out.pawn_attackable_info, { "m_attackableinfo", "attackableinfo", "m_attackinfo" }, { "attackableinfo" });
        set_pf(out.pawn_melee_radius,    { "m_meleeradius", "meleeradius", "meleeattackradius" }, { "meleeradius" });
        set_pf(out.pawn_collider_list,   { "m_colliderlist", "colliderlist", "m_allcolliders", "m_hitboxlist" }, { "colliderlist", "hitboxlist" });
        set_pf(out.pawn_head_bone,       { "m_headbone", "headbone", "headtransform", "m_head" }, { "headbone" });
        set_pf(out.pawn_is_alive,        { "m_isalive", "isalive", "m_bisalive", "bisalive" }, { "isalive" });
        set_pf(out.pawn_is_bot,          { "m_isbot", "isbot", "m_isai", "isai" }, { "isbot" });
        set_pf(out.pawn_player_info,     { "m_playerinfo", "playerinfo", "m_pplayerinfo" }, { "playerinfo" });
        set_pf(out.pawn_mesh,            { "m_mesh", "mesh", "m_meshtransform", "meshtransform" }, { "meshtransform" });
        set_pf(out.pawn_spine_bone,      { "m_spinebone", "spinebone", "m_chestbone", "chestbone" }, { "spinebone" });
        set_pf(out.pawn_neck_bone,       { "m_neckbone", "neckbone" }, { "neckbone" });
        set_pf(out.pawn_hips_bone,       { "m_hipsbone", "hipsbone", "m_pelvisbone" }, { "hipsbone" });
        set_pf(out.pawn_left_ankle_bone, { "m_leftanklebone", "leftanklebone", "m_lanklebone" }, { "leftankle" });
        set_pf(out.pawn_right_ankle_bone,{ "m_rightanklebone", "rightanklebone", "m_ranklebone" }, { "rightankle" });
        if (const auto* f = FindFieldByNames(pfields, { "m_bounds", "bounds", "m_boundssize" }, { "bounds" })) {
            out.pawn_bounds_x = { static_cast<uint64_t>(f->offset),      true, out.pawn_bounds_x.desc, "IL2CPP_FIELD:" + f->name };
            out.pawn_bounds_y = { static_cast<uint64_t>(f->offset + 4),  true, out.pawn_bounds_y.desc, "IL2CPP_FIELD:" + f->name + "+4" };
            out.pawn_bounds_z = { static_cast<uint64_t>(f->offset + 8),  true, out.pawn_bounds_z.desc, "IL2CPP_FIELD:" + f->name + "+8" };
        }
        log.Printf("[PAWN] Reflected %zu fields on Pawn chain (Head=+0x%llx PlayerInfo=+0x%llx AttackInfo=+0x%llx Mesh=+0x%llx)\n",
                   pfields.size(),
                   static_cast<unsigned long long>(out.pawn_head_bone.val),
                   static_cast<unsigned long long>(out.pawn_player_info.val),
                   static_cast<unsigned long long>(out.pawn_attackable_info.val),
                   static_cast<unsigned long long>(out.pawn_mesh.val));
    }

    if (pawn_klass != 0 && lay.methods_off != 0) {
        auto pm = ReflectClassMethods(cli, pawn_klass, unity_base, unity_span, lay, 10);
        if (const auto* m = FindMethodByNames(pm, { "getcurrentweapon", "get_currentweapon" }, { "currentweapon" })) {
            out.rva_pawn_cur_weapon = { m->rva, true, out.rva_pawn_cur_weapon.desc, "IL2CPP_METHOD:" + m->name };
        }
        if (const auto* m = FindMethodByNames(pm, { "set_aimrotation", "setaimrotation" }, { "set_aimrot" })) {
            out.rva_pawn_set_aim_rot = { m->rva, true, out.rva_pawn_set_aim_rot.desc, "IL2CPP_METHOD:" + m->name };
            uint32_t rot0 = 0;
            if (DecodeArm64AimRotStore(cli, unity_base, m->rva, rot0)) {
                out.pawn_aim_rot0 = { rot0,        true, out.pawn_aim_rot0.desc, "ARM64_DECODE:set_AimRotation" };
                out.pawn_aim_rot1 = { rot0 + 0x10, true, out.pawn_aim_rot1.desc, "ARM64_DECODE:rot0+0x10" };
                out.pawn_aim_rot2 = { rot0 + 0x20, true, out.pawn_aim_rot2.desc, "ARM64_DECODE:rot0+0x20" };
                out.pawn_aim_rot3 = { rot0 + 0x30, true, out.pawn_aim_rot3.desc, "ARM64_DECODE:rot0+0x30" };
            }
        }
        if (const auto* m = FindMethodByNames(pm, { "get_isaiming", "isaiming" }, { "isaiming" })) {
            out.rva_pawn_is_aiming = { m->rva, true, out.rva_pawn_is_aiming.desc, "IL2CPP_METHOD:" + m->name };
        }
        if (const auto* m = FindMethodByNames(pm, { "get_isfiring", "isfiring" }, { "isfiring" })) {
            out.rva_pawn_is_firing = { m->rva, true, out.rva_pawn_is_firing.desc, "IL2CPP_METHOD:" + m->name };
            uint64_t impl_rva = 0;
            if (DecodeArm64TailCallB(cli, unity_base, unity_span, m->rva, impl_rva)) {
                out.rva_weapon_firing_impl = { impl_rva, true, out.rva_weapon_firing_impl.desc, "ARM64_TAILCALL:get_IsFiring" };
            }
        }
    }

    // Fallback ARM64 code decode directly from baseline RVAs if method reflection was stripped!
    if (!out.pawn_aim_rot0.verified) {
        uint32_t rot0 = 0;
        if (DecodeArm64AimRotStore(cli, unity_base, out.rva_pawn_set_aim_rot.val, rot0)) {
            out.pawn_aim_rot0 = { rot0,        true, out.pawn_aim_rot0.desc, "ARM64_DECODE:default_set_AimRotation" };
            out.pawn_aim_rot1 = { rot0 + 0x10, true, out.pawn_aim_rot1.desc, "ARM64_DECODE:rot0+0x10" };
            out.pawn_aim_rot2 = { rot0 + 0x20, true, out.pawn_aim_rot2.desc, "ARM64_DECODE:rot0+0x20" };
            out.pawn_aim_rot3 = { rot0 + 0x30, true, out.pawn_aim_rot3.desc, "ARM64_DECODE:rot0+0x30" };
        }
    }
    if (!out.rva_get_assit_impl.verified) {
        uint64_t impl_rva = 0;
        if (DecodeArm64TailCallB(cli, unity_base, unity_span, out.rva_get_assit_speed.val, impl_rva)) {
            out.rva_get_assit_impl = { impl_rva, true, out.rva_get_assit_impl.desc, "ARM64_TAILCALL:default_GetAssitAimSpeed" };
        }
    }
    if (!out.rva_weapon_firing_impl.verified) {
        uint64_t impl_rva = 0;
        if (DecodeArm64TailCallB(cli, unity_base, unity_span, out.rva_pawn_is_firing.val, impl_rva)) {
            out.rva_weapon_firing_impl = { impl_rva, true, out.rva_weapon_firing_impl.desc, "ARM64_TAILCALL:default_get_IsFiring" };
        }
    }

    if (sample_pawn != 0) {
        uint64_t ainfo = 0;
        if (cli.Read<uint64_t>(sample_pawn + out.pawn_attackable_info.val, ainfo) && IsLikelyPtr(ainfo)) {
            ainfo = Untag(ainfo);
            uint64_t ak = 0;
            if (cli.Read<uint64_t>(ainfo, ak) && IsLikelyPtr(ak)) {
                auto af = ReflectClassFields(cli, Untag(ak), lay, 6);
                if (const auto* f = FindFieldByNames(af, { "m_health", "health", "m_curhealth", "curhealth", "hp" }, { "health" })) {
                    out.attack_health = { static_cast<uint64_t>(f->offset), true, out.attack_health.desc, "IL2CPP_FIELD:" + f->name };
                }
                if (const auto* f = FindFieldByNames(af, { "m_maxhealth", "maxhealth", "maxhp" }, { "maxhealth" })) {
                    out.attack_max_health = { static_cast<uint64_t>(f->offset), true, out.attack_max_health.desc, "IL2CPP_FIELD:" + f->name };
                }
            }
        }
    }

    uint64_t pinfo_klass = 0;
    if (sample_pawn != 0) {
        uint64_t pinfo = 0;
        if (cli.Read<uint64_t>(sample_pawn + out.pawn_player_info.val, pinfo) && IsLikelyPtr(pinfo)) {
            uint64_t pk = 0;
            if (cli.Read<uint64_t>(Untag(pinfo), pk) && IsLikelyPtr(pk)) pinfo_klass = Untag(pk);
        }
    }
    if (pinfo_klass == 0) {
        auto it = classes_by_lower.find("playerinfo");
        if (it != classes_by_lower.end() && !it->second.empty()) pinfo_klass = it->second[0].klass;
    }
    if (pinfo_klass != 0 && lay.fields_off != 0) {
        auto ifields = ReflectClassFields(cli, pinfo_klass, lay, 6);
        auto set_if = [&](FieldVal& dst, const std::vector<std::string>& ex, const std::vector<std::string>& sub = {}) {
            if (const auto* f = FindFieldByNames(ifields, ex, sub)) {
                dst = { static_cast<uint64_t>(f->offset), true, dst.desc, "IL2CPP_FIELD:" + f->name };
            }
        };
        set_if(out.info_is_dead,           { "m_isplayerdead", "isplayerdead", "m_isdead", "isdead" }, { "isplayerdead", "isdead" });
        set_if(out.info_player_id,         { "m_playerid", "playerid", "m_uid", "uid" }, { "playerid" });
        set_if(out.info_team_id,           { "m_teamid", "teamid", "m_campid", "campid" }, { "teamid", "campid" });
        set_if(out.info_nick_name,         { "m_nickname", "nickname", "m_playername", "playername" }, { "nickname" });
        set_if(out.info_ladder_level,      { "m_ladderlevel", "ladderlevel", "m_ranklevel" }, { "ladderlevel" });
        set_if(out.info_ult_skill_id,      { "m_ultskillid", "ultskillid", "m_ultimateskillid" }, { "ultskillid" });
        set_if(out.info_wildcard_skill_id, { "m_wildcardskillid", "wildcardskillid" }, { "wildcard" });
        set_if(out.info_small_skill_id,    { "m_smallskillid", "smallskillid", "m_smallultskillid" }, { "smallskill", "smallult" });

        if (lay.methods_off != 0) {
            auto im = ReflectClassMethods(cli, pinfo_klass, unity_base, unity_span, lay, 6);
            if (const auto* m = FindMethodByNames(im, { "getultskillid", "get_ultskillid" }, { "ultskillid" })) {
                out.rva_get_ult_skill = { m->rva, true, out.rva_get_ult_skill.desc, "IL2CPP_METHOD:" + m->name };
                if (!out.info_ult_skill_id.verified) {
                    uint32_t goff = 0;
                    if (DecodeArm64IntGetterOffset(cli, unity_base, unity_span, m->rva, goff))
                        out.info_ult_skill_id = { goff, true, out.info_ult_skill_id.desc, "ARM64_GETTER:" + m->name };
                }
            }
            if (const auto* m = FindMethodByNames(im, { "getchipultskillid", "get_chipultskillid" }, { "chipult" })) {
                out.rva_get_chip_ult_skill = { m->rva, true, out.rva_get_chip_ult_skill.desc, "IL2CPP_METHOD:" + m->name };
            }
            if (const auto* m = FindMethodByNames(im, { "getwildcardskillid", "get_wildcardskillid" }, { "wildcard" })) {
                out.rva_get_wildcard_skill = { m->rva, true, out.rva_get_wildcard_skill.desc, "IL2CPP_METHOD:" + m->name };
                if (!out.info_wildcard_skill_id.verified) {
                    uint32_t goff = 0;
                    if (DecodeArm64IntGetterOffset(cli, unity_base, unity_span, m->rva, goff))
                        out.info_wildcard_skill_id = { goff, true, out.info_wildcard_skill_id.desc, "ARM64_GETTER:" + m->name };
                }
            }
            if (const auto* m = FindMethodByNames(im, { "getsmallultskillid", "get_smallultskillid", "getsmallskillid" }, { "smallult", "smallskill" })) {
                out.rva_get_small_skill = { m->rva, true, out.rva_get_small_skill.desc, "IL2CPP_METHOD:" + m->name };
                if (!out.info_small_skill_id.verified) {
                    uint32_t goff = 0;
                    if (DecodeArm64IntGetterOffset(cli, unity_base, unity_span, m->rva, goff))
                        out.info_small_skill_id = { goff, true, out.info_small_skill_id.desc, "ARM64_GETTER:" + m->name };
                }
            }
        }
    }

    if (sample_pawn != 0 && lay.fields_off != 0) {
        uint64_t col_list = 0;
        if (cli.Read<uint64_t>(sample_pawn + out.pawn_collider_list.val, col_list) && IsLikelyPtr(col_list)) {
            uint64_t items = 0; int32_t cnt = 0;
            cli.Read<uint64_t>(Untag(col_list) + 0x10ULL, items);
            cli.Read<int32_t>(Untag(col_list) + 0x18ULL, cnt);
            if (IsLikelyPtr(items) && cnt > 0 && cnt <= 64) {
                uint64_t c0 = 0, ck = 0;
                if (cli.Read<uint64_t>(Untag(items) + 0x20ULL, c0) && IsLikelyPtr(c0) &&
                    cli.Read<uint64_t>(Untag(c0), ck) && IsLikelyPtr(ck)) {
                    auto cf = ReflectClassFields(cli, Untag(ck), lay, 6);
                    if (const auto* f = FindFieldByNames(cf, { "boxsize", "m_boxsize", "size", "m_size", "boxx" }, { "boxsize", "size" })) {
                        out.collider_box_x = { static_cast<uint64_t>(f->offset),     true, out.collider_box_x.desc, "IL2CPP_FIELD:" + f->name };
                        out.collider_box_y = { static_cast<uint64_t>(f->offset + 4), true, out.collider_box_y.desc, "IL2CPP_FIELD:" + f->name + "+4" };
                        out.collider_box_z = { static_cast<uint64_t>(f->offset + 8), true, out.collider_box_z.desc, "IL2CPP_FIELD:" + f->name + "+8" };
                    }
                    if (const auto* f = FindFieldByNames(cf, { "hitgroup", "m_hitgroup", "bodypart", "m_bodypart" }, { "hitgroup" })) {
                        out.collider_hit_group = { static_cast<uint64_t>(f->offset), true, out.collider_hit_group.desc, "IL2CPP_FIELD:" + f->name };
                    }
                }
            }
        }
    }

    if (lay.methods_off != 0) {
        for (const auto& kv : klass_by_ptr) {
            const std::string ln = ToLower(kv.second.name);
            if (ln.find("aim") == std::string::npos && ln.find("assit") == std::string::npos &&
                ln.find("assist") == std::string::npos && ln.find("weapon") == std::string::npos &&
                ln.find("pawn") == std::string::npos && ln.find("camera") == std::string::npos) continue;
            auto ms = ReflectClassMethods(cli, kv.first, unity_base, unity_span, lay, 2);
            if (const auto* m = FindMethodByNames(ms, { "getassitaimspeed", "getassistaimspeed" }, { "assitaimspeed", "assistaimspeed" })) {
                out.rva_get_assit_speed = { m->rva, true, out.rva_get_assit_speed.desc, "IL2CPP_METHOD:" + kv.second.name + "::" + m->name };
                uint64_t impl_rva = 0;
                if (DecodeArm64TailCallB(cli, unity_base, unity_span, m->rva, impl_rva)) {
                    out.rva_get_assit_impl = { impl_rva, true, out.rva_get_assit_impl.desc, "ARM64_TAILCALL:" + m->name };
                }
                log.Printf("[AIM] Resolved %s::%s RVA=0x%llx -> Impl=0x%llx\n",
                           kv.second.name.c_str(), m->name.c_str(),
                           static_cast<unsigned long long>(out.rva_get_assit_speed.val),
                           static_cast<unsigned long long>(out.rva_get_assit_impl.val));
                break;
            }
        }
    }

    // =========================================================================
    // PHASE 5: Native MainCamera VP Matrix Verification (Zero False Positives!)
    // =========================================================================
    byte_mem::Vec3 ref_local_pos{};
    bool has_ref_local = false;
    if (local_pawn_obj != 0) {
        uint64_t tr = 0;
        if (cli.Read<uint64_t>(local_pawn_obj + out.pawn_mesh.val, tr) && ReadLockedTransform(cli, tr, out, ref_local_pos)) {
            has_ref_local = true;
            if (!out.pawn_mesh.verified) { out.pawn_mesh.verified = true; out.pawn_mesh.source = "LIVE_TRANSFORM"; }
        } else if (cli.Read<uint64_t>(local_pawn_obj + out.pawn_head_bone.val, tr) && ReadLockedTransform(cli, tr, out, ref_local_pos)) {
            has_ref_local = true;
            if (!out.pawn_head_bone.verified) { out.pawn_head_bone.verified = true; out.pawn_head_bone.source = "LIVE_TRANSFORM"; }
        }
    }

    auto test_cam_slot = [&](uint64_t ncam, uint32_t& out_vp_off, float& out_err) -> bool {
        ncam = Untag(ncam);
        if (!IsLikelyPtr(ncam)) return false;
        std::vector<uint32_t> offs = { static_cast<uint32_t>(codm::kNativeCamVpMatrixOff) };
        if (has_ref_local) {
            for (uint32_t o = 0x080U; o <= 0x200U; o += 0x10U) {
                if (o != offs[0]) offs.push_back(o);
            }
        }
        for (uint32_t o : offs) {
            float m[16]{};
            byte_mem::Vec3 cpos{};
            if (!cli.ReadRaw(ncam + o, m, sizeof(m))) continue;
            if (!IsValidLiveVpMatrix(m, cpos)) continue;
            const float err = has_ref_local ? Vec3Dist(cpos, ref_local_pos) : 0.0f;
            if (!has_ref_local || err <= 35.0f) { out_vp_off = o; out_err = err; return true; }
        }
        return false;
    };

    {
        uint64_t def_cam = 0;
        uint32_t vpo = 0; float cerr = 999.0f;
        if (cli.Read<uint64_t>(unity_base + codm::kRvaNativeMainCameraSlot, def_cam) &&
            test_cam_slot(def_cam, vpo, cerr)) {
            out.rva_native_main_cam = { codm::kRvaNativeMainCameraSlot, true, out.rva_native_main_cam.desc, "LIVE_VP_DEFAULT" };
            out.native_cam_vp_off   = { vpo, true, out.native_cam_vp_off.desc, "LIVE_VP_DEFAULT" };
            log.Printf("[CAM] Verified NativeMainCamera slot=0x%llx vp=+0x%X (dist_to_local=%.2fm)\n",
                       static_cast<unsigned long long>(out.rva_native_main_cam.val), vpo, cerr);
        }
    }

    // ONLY run .data/.bss camera scan when we have a verified LocalPawn world coordinate (zero false positives!)
    if (!out.rva_native_main_cam.verified && has_ref_local) {
        std::vector<RawCand> cam_cands;
        std::unordered_set<uint64_t> seen_cam_ptrs;
        cam_cands.reserve(4096);
        for (const auto& rc : ptr_cands) {
            if (klass_by_ptr.count(rc.ptr)) continue;
            if (!seen_cam_ptrs.insert(rc.ptr).second) continue;
            cam_cands.push_back(rc);
        }

        std::vector<uint32_t> probe_offs = { static_cast<uint32_t>(codm::kNativeCamVpMatrixOff) };
        for (uint32_t o = 0x080U; o <= 0x200U; o += 0x10U) {
            if (o != probe_offs[0]) probe_offs.push_back(o);
        }

        float best_err = 9999.0f;
        uint64_t best_slot = 0;
        uint32_t best_vpo = static_cast<uint32_t>(codm::kNativeCamVpMatrixOff);
        std::vector<std::array<float, 16>> vps(kBatchOps);

        for (uint32_t vpo : probe_offs) {
            for (size_t base_i = 0; base_i < cam_cands.size(); base_i += kBatchOps) {
                const size_t n = std::min<size_t>(kBatchOps, cam_cands.size() - base_i);
                batch_ops.clear();
                for (size_t k = 0; k < n; ++k) {
                    byte_batch_item it{};
                    it.target_addr = cam_cands[base_i + k].ptr + vpo;
                    it.user_buf    = reinterpret_cast<uint64_t>(vps[k].data());
                    it.size        = 64U;
                    batch_ops.push_back(it);
                }
                if (!cli.BatchRead(batch_ops)) continue;
                for (size_t k = 0; k < n; ++k) {
                    if (batch_ops[k].status != 0) continue;
                    byte_mem::Vec3 cpos{};
                    if (!IsValidLiveVpMatrix(vps[k].data(), cpos)) continue;
                    const float err = Vec3Dist(cpos, ref_local_pos);
                    if (err <= 35.0f && err < best_err) {
                        best_err  = err;
                        best_slot = cam_cands[base_i + k].slot_rva;
                        best_vpo  = vpo;
                    }
                }
            }
            if (best_slot != 0) break;
        }

        if (best_slot != 0) {
            out.rva_native_main_cam = { best_slot, true, out.rva_native_main_cam.desc, "LIVE_VP_BSS_SCAN" };
            out.native_cam_vp_off   = { best_vpo,  true, out.native_cam_vp_off.desc,   "LIVE_VP_BSS_SCAN" };
            log.Printf("[CAM] Locked NativeMainCamera slot=0x%llx vp=+0x%X (dist_to_local=%.2fm)\n",
                       static_cast<unsigned long long>(best_slot), best_vpo, best_err);
        }
    } else if (!out.rva_native_main_cam.verified) {
        log.Printf("[WARN] Skipped blind camera .bss scan (LocalPawn world pos unavailable — keeping safe default).\n");
    }

    const FieldVal* all_fields[] = {
        &out.rva_match_game_slot, &out.il2cpp_static_fields, &out.match_game_static_off,
        &out.rva_local_pawn_slot, &out.local_pawn_ctrl_field, &out.rva_native_main_cam, &out.native_cam_vp_off,
        &out.base_enemy_pawns, &out.base_all_vehicles,
        &out.pawn_attackable_info, &out.pawn_melee_radius, &out.pawn_collider_list,
        &out.pawn_bounds_x, &out.pawn_bounds_y, &out.pawn_bounds_z,
        &out.pawn_head_bone, &out.pawn_is_alive, &out.pawn_is_bot, &out.pawn_player_info, &out.pawn_mesh,
        &out.pawn_spine_bone, &out.pawn_neck_bone, &out.pawn_hips_bone, &out.pawn_left_ankle_bone, &out.pawn_right_ankle_bone,
        &out.attack_health, &out.attack_max_health,
        &out.info_is_dead, &out.info_player_id, &out.info_team_id, &out.info_nick_name,
        &out.info_ladder_level, &out.info_ult_skill_id, &out.info_wildcard_skill_id, &out.info_small_skill_id,
        &out.rva_get_ult_skill, &out.rva_get_chip_ult_skill, &out.rva_get_wildcard_skill, &out.rva_get_small_skill,
        &out.pawn_aim_rot0, &out.pawn_aim_rot1, &out.pawn_aim_rot2, &out.pawn_aim_rot3,
        &out.rva_pawn_cur_weapon, &out.rva_pawn_set_aim_rot, &out.rva_pawn_is_aiming, &out.rva_pawn_is_firing,
        &out.rva_get_assit_speed, &out.rva_get_assit_impl, &out.rva_weapon_firing_impl,
        &out.collider_box_x, &out.collider_box_y, &out.collider_box_z, &out.collider_hit_group
    };
    int ok_cnt = 0, tot_cnt = 0;
    for (const FieldVal* fv : all_fields) { ++tot_cnt; if (fv->verified) ++ok_cnt; }
    const bool core_ok = out.rva_match_game_slot.verified && out.rva_native_main_cam.verified;
    log.Printf("\n[SUMMARY] Live-Verified: %d / %d offsets | CORE_VERIFIED=%d\n",
               ok_cnt, tot_cnt, core_ok ? 1 : 0);

    if (!out_ini.empty()) {
        if (WriteIniFile(out_ini, out, ok_cnt, tot_cnt, core_ok)) log.Printf("[WRITE] INI  -> %s\n", out_ini.c_str());
        else log.Printf("[ERROR] Failed writing INI: %s\n", out_ini.c_str());
    }
    if (!out_hpp.empty()) {
        if (WriteHppFile(out_hpp, out)) log.Printf("[WRITE] HPP  -> %s\n", out_hpp.c_str());
        else log.Printf("[ERROR] Failed writing HPP: %s\n", out_hpp.c_str());
    }
    if (!out_cpp.empty()) {
        if (WriteCppFile(out_cpp, out)) log.Printf("[WRITE] CPP  -> %s\n", out_cpp.c_str());
        else log.Printf("[ERROR] Failed writing CPP: %s\n", out_cpp.c_str());
    }
    if (!out_report.empty()) {
        std::ofstream rf(out_report, std::ios::out | std::ios::trunc);
        if (rf.is_open()) rf << log.text;
    }
    return 0;
}
