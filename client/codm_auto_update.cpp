// BYTE Engineering — Call of Duty: Mobile (TiMi Unity IL2CPP ARM64) Root Auto-Offset Updater v2.1
// 100% READ-ONLY (Zero Memory Writes, Zero .text Patches, Zero Ptrace).
//
// v1.5 Complete TiMi Chain & Reflection Engine (calibrated on Garena CODM 1.6.59):
//   - Eliminates v1.4's bogus `+0xB8=8` field_count truncation: reads FieldInfo[] in 64-entry
//     chunks up to 512 fields per class using the exact `FieldInfo::parent == cur` sentinel.
//   - Walks BOTH `+0x20` (`parent`) AND `+0x44` (`typeHierarchy` u32[]) without ever aborting on
//     an intermediate generic/unnamed class header — guarantees full reflection across `PVEACSPawn`
//     -> `ACSPawn` -> `Pawn` -> `AttackableBase` and `StoryGame` -> `MatchGame` -> `BaseGame`.
//   - Reflects from LocalPawn AND EnemyPawn classes, logs the exact inheritance chain + field/method
//     counts, and emits [FIELD_HINT] / [METHOD_HINT] for any baseline offset whose TiMi name differs.
//   - Prevents `m_VehicleMgr` from hijacking `kBaseGameAllVehicles`.
//   - Keeps 100% Read-Only guarantee (ReadRaw + read-only ReadTextPatch GUP fault-in fallback only).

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
#include <sys/uio.h>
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

static uint64_t Untag(uint64_t p) { return byte_mem::Client::UntagUserPtr(p); }
static bool IsLikelyPtr(uint64_t p) { return byte_mem::Client::IsLikelyUserPtr(p); }
static bool IsValidUserAddr(uint64_t p) {
    const uint64_t u = Untag(p);
    return u >= 0x10000000ULL && u < 0x0001000000000000ULL;
}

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

static bool IsValidIdentStr(const std::string& s, bool allow_empty = false, bool allow_dots = true) {
    if (s.empty()) return allow_empty;
    if (s.size() > 96U) return false;
    for (char c : s) {
        const unsigned char u = static_cast<unsigned char>(c);
        const bool ok = std::isalnum(u) || c == '_' || c == '<' || c == '>' || c == '`' || c == '$' ||
                        c == '[' || c == ']' || c == '+' || c == ',' ||
                        (allow_dots && (c == '.' || c == '-' || c == '/'));
        if (!ok) return false;
    }
    return true;
}

static size_t g_vm_readv_hits = 0;
static int g_drv_has_text_patch = -1;

// 100% Read-Only paged reader:
//   1) Fast kernel page-table walk (ReadRaw)
//   2) Kernel GUP read-only fault-in (ReadTextPatch, requires byte_mem.ko v3.3+)
//   3) Standard Linux process_vm_readv() syscall (faults in zram/cold anonymous pages even on older .ko!)
static bool ReadPagedBytes(const byte_mem::Client& cli, uint64_t va, void* out_buf, uint32_t size) {
    if (size == 0) return false;
    if (cli.ReadRaw(va, out_buf, size)) return true;

    const uint64_t clean_va = Untag(va);
    if (g_drv_has_text_patch < 0) g_drv_has_text_patch = cli.HasTextPatch() ? 1 : 0;
    if (g_drv_has_text_patch == 1) {
        uint8_t* dst = static_cast<uint8_t*>(out_buf);
        uint32_t done = 0;
        bool gup_ok = true;
        while (done < size) {
            const uint32_t chunk = std::min<uint32_t>(static_cast<uint32_t>(kPageSize), size - done);
            if (!cli.ReadTextPatch(clean_va + done, dst + done, chunk)) { gup_ok = false; break; }
            done += chunk;
        }
        if (gup_ok) return true;
    }

    const int32_t pid = cli.TargetPid();
    if (pid > 0) {
        struct iovec local_iov{ out_buf, size };
        struct iovec remote_iov{ reinterpret_cast<void*>(static_cast<uintptr_t>(clean_va)), size };
        const ssize_t n = ::process_vm_readv(static_cast<pid_t>(pid), &local_iov, 1, &remote_iov, 1, 0);
        if (n == static_cast<ssize_t>(size)) {
            ++g_vm_readv_hits;
            return true;
        }
    }
    return false;
}

template <typename T>
static bool ReadPagedVal(const byte_mem::Client& cli, uint64_t va, T& out) {
    return ReadPagedBytes(cli, va, &out, static_cast<uint32_t>(sizeof(T)));
}

// =========================================================================
// TiMi Compressed-Pointer Arena + global-metadata.dat Context
// =========================================================================
struct MemRegion {
    uint64_t start    = 0;
    uint64_t end      = 0;
    uint64_t file_off = 0;
    std::string perms;
    std::string path;
};

struct TimiMetaCtx {
    uint64_t arena_base = 0;
    uint64_t arena_size = 0;
    uint64_t meta_base  = 0;
    uint64_t meta_size  = 0;
    std::string meta_path;
    std::vector<uint8_t> meta_file;
    bool valid = false;

    bool IsInArena(uint64_t va) const {
        return valid && va >= arena_base && va < arena_base + arena_size;
    }
    bool IsInMeta(uint64_t va) const {
        return valid && va >= meta_base && va < meta_base + meta_size;
    }
    uint64_t DecodePtr32(uint32_t raw) const {
        if (!valid || raw == 0U) return 0ULL;
        const uint32_t off = raw & 0x7FFFFFFFU;
        if (raw & 0x80000000U) {
            return (static_cast<uint64_t>(off) < meta_size) ? (meta_base + off) : 0ULL;
        }
        return (static_cast<uint64_t>(off) < arena_size) ? (arena_base + off) : 0ULL;
    }
    bool ReadMetaCString(const byte_mem::Client& cli, uint64_t va, std::string& out, size_t max_len = 80) const {
        out.clear();
        va = Untag(va);
        if (!IsValidUserAddr(va)) return false;
        if (IsInMeta(va) && !meta_file.empty()) {
            const uint64_t off = va - meta_base;
            if (off < meta_file.size()) {
                const size_t avail = std::min<size_t>(max_len, meta_file.size() - static_cast<size_t>(off));
                return ParseCStringFromBuf(reinterpret_cast<const char*>(meta_file.data() + off), avail, out);
            }
        }
        char buf[96]{};
        const size_t n = std::min<size_t>(max_len, sizeof(buf) - 1);
        if (!ReadPagedBytes(cli, va, buf, static_cast<uint32_t>(n))) return false;
        buf[n] = '\0';
        return ParseCStringFromBuf(buf, n, out);
    }
};

static bool ParseProcessMaps(int32_t pid, std::vector<MemRegion>& all) {
    all.clear();
    char path[64];
    std::snprintf(path, sizeof(path), "/proc/%d/maps", pid);
    std::ifstream f(path);
    if (!f.is_open()) return false;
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
    return !all.empty();
}

static bool InitTimiMetaFromMaps(const std::vector<MemRegion>& all, TimiMetaCtx& ctx, ReportLog& log) {
    ctx = TimiMetaCtx{};
    for (size_t i = 0; i < all.size(); ++i) {
        if (all[i].path.find("global-metadata.dat") == std::string::npos) continue;
        if (all[i].perms.empty() || all[i].perms[0] != 'r') continue;
        ctx.meta_base = all[i].start;
        ctx.meta_size = all[i].end - all[i].start;
        ctx.meta_path = all[i].path;
        for (int j = static_cast<int>(i) - 1; j >= 0 && j >= static_cast<int>(i) - 4; --j) {
            const auto& prev = all[static_cast<size_t>(j)];
            if (prev.end == ctx.meta_base && prev.perms.size() >= 2 &&
                prev.perms[0] == 'r' && prev.perms[1] == 'w' &&
                (prev.end - prev.start) >= (16ULL << 20)) {
                ctx.arena_base = prev.start;
                ctx.arena_size = prev.end - prev.start;
                break;
            }
        }
        break;
    }
    if (ctx.meta_base == 0 || ctx.arena_base == 0) return false;
    ctx.valid = true;

    std::ifstream mf(ctx.meta_path, std::ios::binary | std::ios::ate);
    if (mf.is_open()) {
        const std::streamsize fsz = mf.tellg();
        if (fsz > 0 && static_cast<uint64_t>(fsz) <= (256ULL << 20)) {
            mf.seekg(0, std::ios::beg);
            ctx.meta_file.resize(static_cast<size_t>(fsz));
            if (!mf.read(reinterpret_cast<char*>(ctx.meta_file.data()), fsz)) {
                ctx.meta_file.clear();
            }
        }
    }
    uint32_t magic = 0;
    if (ctx.meta_file.size() >= 4) std::memcpy(&magic, ctx.meta_file.data(), 4);
    log.Printf("[TIMI] Arena=0x%llx (size=0x%llx) | Meta=0x%llx (size=0x%llx, local_file=%zuB, magic=0x%08X)\n",
               static_cast<unsigned long long>(ctx.arena_base),
               static_cast<unsigned long long>(ctx.arena_size),
               static_cast<unsigned long long>(ctx.meta_base),
               static_cast<unsigned long long>(ctx.meta_size),
               ctx.meta_file.size(), magic);
    return true;
}

static bool ParseUnityRegionsFromLines(const std::vector<MemRegion>& all,
                                       uint64_t kernel_base_hint,
                                       uint64_t& out_base, uint64_t& out_span,
                                       std::vector<MemRegion>& out_rw_regions) {
    out_base = 0;
    out_span = 0;
    out_rw_regions.clear();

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
    uint64_t min_u = all[static_cast<size_t>(exec_idx)].start;
    uint64_t max_u = all[static_cast<size_t>(exec_idx)].end;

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
        if (r.file_off == 0) break;
    }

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

// =========================================================================
// TiMi Compressed Ptr32 IL2CPP Reflection Engine (v1.5)
// =========================================================================
struct Il2CppLayout {
    bool is_timi_ptr32         = true;
    uint32_t name_off          = 0x0CU;
    uint32_t ns_off            = 0x10U;
    uint32_t parent_off        = 0x20U;
    uint32_t hierarchy_off     = 0x44U; // TiMi u32[] typeHierarchy (verified on GamePlay & PVEACSPawn!)
    uint32_t fields_off        = 0x00U;
    uint32_t methods_off       = 0x00U;
    uint32_t static_fields_off = static_cast<uint32_t>(codm::kIl2CppStaticFieldsOff);

    bool field_is_ptr32        = false;
    uint32_t field_stride      = 0x20U;
    uint32_t field_name_off    = 0x00U;
    uint32_t field_type_off    = 0x08U;
    uint32_t field_parent_off  = 0x10U;
    uint32_t field_offset_off  = 0x18U;

    bool methods_arr_ptr32     = true;
    bool method_name_is_ptr32  = false;
    uint32_t method_name_off   = 0x10U;
    bool method_klass_is_ptr32 = false;
    uint32_t method_klass_off  = 0x00U; // 0 = unknown; calibrated (+0x18 / +0x20) to prevent array bleed!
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
};

// Strict check for scanning unknown arena candidates (requires self_off invariant)
static bool ProbeTimiClassHeaderStrictFromBuf(const byte_mem::Client& cli, const TimiMetaCtx& tm,
                                              uint64_t klass, const uint32_t u[8],
                                              std::string& out_name, std::string& out_ns) {
    if (!tm.IsInArena(klass)) return false;
    const uint32_t self_off = static_cast<uint32_t>(klass - tm.arena_base);
    if (u[5] != self_off || u[6] != self_off) return false;
    const uint64_t name_va = tm.DecodePtr32(u[3]); // +0x0C
    if (!name_va) return false;
    if (!tm.ReadMetaCString(cli, name_va, out_name, 80) || !IsValidIdentStr(out_name, false, true)) return false;
    out_ns.clear();
    if (u[4] != 0U) {
        const uint64_t ns_va = tm.DecodePtr32(u[4]); // +0x10
        if (ns_va) tm.ReadMetaCString(cli, ns_va, out_ns, 80);
    }
    return true;
}

// Permissive name reader for KNOWN live Il2CppClass* (from object->klass, parent, or typeHierarchy)
static bool ReadTimiClassName(const byte_mem::Client& cli, const TimiMetaCtx& tm, uint64_t klass,
                              std::string& out_name, std::string& out_ns) {
    out_name.clear();
    out_ns.clear();
    klass = Untag(klass);
    if (!tm.IsInArena(klass)) return false;
    uint32_t u[8]{};
    if (!ReadPagedBytes(cli, klass, u, sizeof(u))) return false;
    const uint64_t name_va = tm.DecodePtr32(u[3]);
    if (!name_va || !tm.ReadMetaCString(cli, name_va, out_name, 80) || out_name.empty()) return false;
    if (u[4] != 0U) {
        const uint64_t ns_va = tm.DecodePtr32(u[4]);
        if (ns_va) tm.ReadMetaCString(cli, ns_va, out_ns, 80);
    }
    return true;
}

// Collect the complete ancestor chain (leaf -> base) using BOTH `+0x20` (parent) AND `+0x44` (typeHierarchy)!
// Never aborts on an intermediate unnamed/generic class.
static std::vector<uint64_t> CollectTimiAncestorChain(const byte_mem::Client& cli, const TimiMetaCtx& tm,
                                                      uint64_t leaf_klass, const Il2CppLayout& lay,
                                                      int max_depth = 16, bool include_object = false) {
    std::vector<uint64_t> chain;
    std::unordered_set<uint64_t> seen;
    leaf_klass = Untag(leaf_klass);
    if (!tm.IsInArena(leaf_klass)) return chain;

    // 1. Walk direct parent chain (+0x20) from leaf -> root
    uint64_t cur = leaf_klass;
    for (int d = 0; d < max_depth && tm.IsInArena(cur); ++d) {
        if (!seen.insert(cur).second) break;
        std::string cn, cns;
        ReadTimiClassName(cli, tm, cur, cn, cns);
        if (!include_object && (cn == "Object" || cn == "ValueType")) break;
        chain.push_back(cur);

        uint32_t par32 = 0;
        if (!ReadPagedVal<uint32_t>(cli, cur + lay.parent_off, par32) || par32 == 0U) break;
        const uint64_t par = tm.DecodePtr32(par32);
        if (!tm.IsInArena(par) || par == cur) break;
        cur = par;
    }

    // 2. Supplement from `typeHierarchy` (+0x44 u32[] array) in reverse order (most derived -> base)
    //    in case any intermediate class broke the `+0x20` walk!
    uint32_t hraw = 0;
    if (ReadPagedVal<uint32_t>(cli, leaf_klass + lay.hierarchy_off, hraw) && hraw != 0U && (hraw & 0x80000000U) == 0U) {
        const uint64_t harr = tm.DecodePtr32(hraw);
        if (tm.IsInArena(harr)) {
            uint32_t ents[16]{};
            if (ReadPagedBytes(cli, harr, ents, sizeof(ents))) {
                std::vector<uint64_t> hier;
                for (int i = 0; i < 16; ++i) {
                    if (ents[i] == 0U || (ents[i] & 0x80000000U) != 0U) break;
                    const uint64_t hk = tm.DecodePtr32(ents[i]);
                    if (!tm.IsInArena(hk)) break;
                    std::string hn, hns;
                    if (!ReadTimiClassName(cli, tm, hk, hn, hns) || !IsValidIdentStr(hn, false, true)) break;
                    hier.push_back(hk);
                    if (hk == leaf_klass) break;
                }
                for (int i = static_cast<int>(hier.size()) - 1; i >= 0; --i) {
                    const uint64_t hk = hier[static_cast<size_t>(i)];
                    if (!seen.insert(hk).second) continue;
                    std::string hn, hns;
                    ReadTimiClassName(cli, tm, hk, hn, hns);
                    if (!include_object && (hn == "Object" || hn == "ValueType")) continue;
                    chain.push_back(hk);
                }
            }
        }
    }
    return chain;
}

static void CalibrateTimiLayoutWalk(const byte_mem::Client& cli, const TimiMetaCtx& tm,
                                    uint64_t start_klass, uint64_t unity_base, uint64_t unity_span,
                                    Il2CppLayout& lay, ReportLog& log) {
    auto chain = CollectTimiAncestorChain(cli, tm, start_klass, lay, 10, true);
    for (uint64_t cur : chain) {
        if (lay.fields_off != 0 && lay.methods_off != 0) break;

        uint8_t buf[0x120]{};
        if (!ReadPagedBytes(cli, cur, buf, sizeof(buf))) continue;
        const uint32_t self_off = static_cast<uint32_t>(cur - tm.arena_base);

        // 1. Calibrate `fields_off` (self-terminating via `FieldInfo::parent == cur`, NO fragile count_off!)
        if (lay.fields_off == 0) {
            struct FieldShape { bool is32; uint32_t stride, noff, toff, poff, ooff; };
            const FieldShape shapes[] = {
                { false, 0x20U, 0x00U, 0x08U, 0x10U, 0x18U }, // Proven on CODM 1.6.59 (+0x28, 32B)
                { false, 0x28U, 0x00U, 0x08U, 0x10U, 0x18U },
                { true,  0x18U, 0x00U, 0x08U, 0x10U, 0x14U },
                { true,  0x14U, 0x00U, 0x04U, 0x08U, 0x0CU },
                { true,  0x10U, 0x00U, 0x04U, 0x08U, 0x0CU },
                { true,  0x20U, 0x00U, 0x08U, 0x10U, 0x18U },
            };

            for (uint32_t off : { 0x28U, 0x2CU, 0x30U, 0x34U, 0x38U, 0x3CU, 0x40U }) {
                uint32_t raw = 0; std::memcpy(&raw, buf + off, 4);
                if (raw == 0U || (raw & 0x80000000U) != 0U) continue;
                const uint64_t arr = tm.DecodePtr32(raw);
                if (!arr || arr == cur) continue;
                uint8_t fb[128]{};
                if (!ReadPagedBytes(cli, arr, fb, sizeof(fb))) continue;

                for (const auto& sh : shapes) {
                    if (sh.stride * 2U > sizeof(fb)) continue;
                    int good = 0;
                    for (int idx = 0; idx < 2; ++idx) {
                        const uint8_t* e = fb + idx * sh.stride;
                        bool parent_ok = false;
                        uint64_t name_va = 0;
                        if (sh.is32) {
                            uint32_t np = 0, pp = 0;
                            std::memcpy(&np, e + sh.noff, 4);
                            std::memcpy(&pp, e + sh.poff, 4);
                            parent_ok = (pp == self_off);
                            name_va = tm.DecodePtr32(np);
                        } else {
                            uint64_t np = 0, pp = 0;
                            std::memcpy(&np, e + sh.noff, 8);
                            std::memcpy(&pp, e + sh.poff, 8);
                            parent_ok = (Untag(pp) == cur);
                            name_va = Untag(np);
                        }
                        int32_t foff = -1;
                        std::memcpy(&foff, e + sh.ooff, 4);
                        std::string fn;
                        if (parent_ok && IsValidUserAddr(name_va) && foff >= 0 && foff <= 0x8000 &&
                            tm.ReadMetaCString(cli, name_va, fn, 64) && IsValidIdentStr(fn, false, true)) {
                            ++good;
                        }
                    }
                    if (good >= 2) {
                        lay.fields_off       = off;
                        lay.field_is_ptr32   = sh.is32;
                        lay.field_stride     = sh.stride;
                        lay.field_name_off   = sh.noff;
                        lay.field_type_off   = sh.toff;
                        lay.field_parent_off = sh.poff;
                        lay.field_offset_off = sh.ooff;
                        log.Printf("[TIMI] Fields calibrated: +0x%X (p32=%d, stride=0x%X, off@+0x%X, parent-sentinel)\n",
                                   lay.fields_off, lay.field_is_ptr32 ? 1 : 0, lay.field_stride, lay.field_offset_off);
                        break;
                    }
                }
                if (lay.fields_off != 0) break;
            }
        }

        // 2. Calibrate `methods_off` (self-terminating on invalid MethodInfo* pointer)
        if (lay.methods_off == 0) {
            for (uint32_t off : { 0x34U, 0x30U, 0x38U, 0x3CU, 0x2CU, 0x40U }) {
                if (off == lay.fields_off || off == lay.parent_off) continue;
                uint32_t raw = 0; std::memcpy(&raw, buf + off, 4);
                if (raw == 0U || (raw & 0x80000000U) != 0U) continue;
                const uint64_t arr = tm.DecodePtr32(raw);
                if (!arr || arr == cur) continue;

                uint8_t mbuf[32]{};
                if (!ReadPagedBytes(cli, arr, mbuf, sizeof(mbuf))) continue;

                for (bool arr32 : { true, false }) {
                    int valid_m = 0;
                    bool mname32 = false;
                    uint32_t mname_off = 0;
                    for (int k = 0; k < 4; ++k) {
                        uint64_t mi = 0;
                        if (arr32) {
                            uint32_t r32 = 0; std::memcpy(&r32, mbuf + k * 4, 4);
                            mi = tm.DecodePtr32(r32);
                        } else {
                            std::memcpy(&mi, mbuf + k * 8, 8);
                            mi = Untag(mi);
                        }
                        if (!IsLikelyPtr(mi)) continue;
                        uint8_t mib[48]{};
                        if (!ReadPagedBytes(cli, mi, mib, sizeof(mib))) continue;
                        uint64_t mp = 0; std::memcpy(&mp, mib, 8);
                        mp = Untag(mp);
                        if (mp < unity_base || mp >= unity_base + unity_span) continue;

                        bool found_nm = false;
                        for (uint32_t noff : { 0x10U, 0x18U, 0x08U, 0x20U }) {
                            uint64_t nva = 0; std::memcpy(&nva, mib + noff, 8);
                            nva = Untag(nva);
                            std::string mnm;
                            if (IsValidUserAddr(nva) && tm.ReadMetaCString(cli, nva, mnm, 64) && IsValidIdentStr(mnm, false, true)) {
                                mname32 = false; mname_off = noff; found_nm = true; break;
                            }
                        }
                        if (!found_nm) {
                            for (uint32_t noff : { 0x10U, 0x14U, 0x08U, 0x0CU, 0x18U }) {
                                uint32_t nr = 0; std::memcpy(&nr, mib + noff, 4);
                                if ((nr & 0x80000000U) == 0U) continue;
                                const uint64_t nva = tm.DecodePtr32(nr);
                                std::string mnm;
                                if (nva && tm.ReadMetaCString(cli, nva, mnm, 64) && IsValidIdentStr(mnm, false, true)) {
                                    mname32 = true; mname_off = noff; found_nm = true; break;
                                }
                            }
                        }
                        if (found_nm) ++valid_m;
                    }
                    if (valid_m >= 2) {
                        lay.methods_off          = off;
                        lay.methods_arr_ptr32    = arr32;
                        lay.method_name_is_ptr32 = mname32;
                        lay.method_name_off      = mname_off;

                        // Calibrate MethodInfo::klass offset (+0x18 / +0x20 / +0x28) for exact array termination!
                        uint64_t mi0 = 0;
                        if (arr32) {
                            uint32_t r32 = 0; std::memcpy(&r32, mbuf, 4);
                            mi0 = tm.DecodePtr32(r32);
                        } else {
                            std::memcpy(&mi0, mbuf, 8);
                            mi0 = Untag(mi0);
                        }
                        uint8_t mib0[48]{};
                        if (IsLikelyPtr(mi0) && ReadPagedBytes(cli, mi0, mib0, sizeof(mib0))) {
                            for (uint32_t koff : { 0x18U, 0x20U, 0x28U }) {
                                if (koff == mname_off) continue;
                                uint64_t kv64 = 0; std::memcpy(&kv64, mib0 + koff, 8);
                                if (Untag(kv64) == cur) {
                                    lay.method_klass_off = koff;
                                    lay.method_klass_is_ptr32 = false;
                                    break;
                                }
                            }
                            if (lay.method_klass_off == 0) {
                                for (uint32_t koff : { 0x18U, 0x1CU, 0x20U, 0x24U }) {
                                    uint32_t kv32 = 0; std::memcpy(&kv32, mib0 + koff, 4);
                                    if (kv32 == self_off) {
                                        lay.method_klass_off = koff;
                                        lay.method_klass_is_ptr32 = true;
                                        break;
                                    }
                                }
                            }
                        }

                        log.Printf("[TIMI] Methods calibrated: +0x%X (arr32=%d, nm32=%d, nm@+0x%X, cls@+0x%X/p32=%d)\n",
                                   lay.methods_off, lay.methods_arr_ptr32 ? 1 : 0, lay.method_name_is_ptr32 ? 1 : 0,
                                   lay.method_name_off, lay.method_klass_off, lay.method_klass_is_ptr32 ? 1 : 0);
                        break;
                    }
                }
                if (lay.methods_off != 0) break;
            }
        }
    }
}

// Self-terminating chunked FieldInfo reader (64 fields per chunk, up to 512 per class — zero count-offset bugs!)
static std::vector<ReflectedField> ReflectTimiFields(const byte_mem::Client& cli, const TimiMetaCtx& tm,
                                                     uint64_t leaf_klass, const Il2CppLayout& lay,
                                                     int max_depth = 16, std::string* out_chain_log = nullptr,
                                                     ReportLog* diag_log = nullptr) {
    std::vector<ReflectedField> out;
    if (lay.fields_off == 0) return out;
    auto chain = CollectTimiAncestorChain(cli, tm, leaf_klass, lay, max_depth);

    constexpr int kChunkFields = 64;
    constexpr int kMaxFieldsPerClass = 2048;
    std::vector<uint8_t> fchunk(static_cast<size_t>(kChunkFields) * lay.field_stride, 0);

    for (uint64_t cur : chain) {
        std::string cname, cns;
        if (!ReadTimiClassName(cli, tm, cur, cname, cns)) cname = "?";
        const uint32_t self_off = static_cast<uint32_t>(cur - tm.arena_base);
        int class_fcount = 0;

        uint32_t fraw_ptr = 0;
        if (ReadPagedVal<uint32_t>(cli, cur + lay.fields_off, fraw_ptr) &&
            fraw_ptr != 0U && (fraw_ptr & 0x80000000U) == 0U) {
            const uint64_t farr = tm.DecodePtr32(fraw_ptr);
            if (tm.IsInArena(farr)) {
                bool done_class = false;
                for (int base_i = 0; base_i < kMaxFieldsPerClass && !done_class; base_i += kChunkFields) {
                    const uint64_t chunk_va = farr + static_cast<uint64_t>(base_i) * lay.field_stride;
                    const uint32_t chunk_b  = static_cast<uint32_t>(kChunkFields * lay.field_stride);
                    const bool chunk_ok = ReadPagedBytes(cli, chunk_va, fchunk.data(), chunk_b);

                    for (int k = 0; k < kChunkFields; ++k) {
                        uint8_t eb[48]{};
                        if (chunk_ok) {
                            std::memcpy(eb, fchunk.data() + static_cast<size_t>(k) * lay.field_stride, lay.field_stride);
                        } else {
                            if (!ReadPagedBytes(cli, chunk_va + static_cast<uint64_t>(k) * lay.field_stride, eb, lay.field_stride)) {
                                done_class = true;
                                break;
                            }
                        }

                        bool parent_ok = false;
                        uint64_t name_va = 0, type_va = 0;
                        if (lay.field_is_ptr32) {
                            uint32_t np = 0, pp = 0;
                            std::memcpy(&np, eb + lay.field_name_off, 4);
                            std::memcpy(&pp, eb + lay.field_parent_off, 4);
                            parent_ok = (pp == self_off);
                            name_va = tm.DecodePtr32(np);
                            if (lay.field_stride >= 0x18U && lay.field_type_off == 0x08U) {
                                std::memcpy(&type_va, eb + lay.field_type_off, 8);
                                type_va = Untag(type_va);
                            }
                        } else {
                            uint64_t np = 0, pp = 0;
                            std::memcpy(&np, eb + lay.field_name_off, 8);
                            std::memcpy(&pp, eb + lay.field_parent_off, 8);
                            std::memcpy(&type_va, eb + lay.field_type_off, 8);
                            parent_ok = (Untag(pp) == cur);
                            name_va = Untag(np);
                            type_va = Untag(type_va);
                        }
                        if (!parent_ok) { done_class = true; break; }

                        int32_t foff = -1;
                        std::memcpy(&foff, eb + lay.field_offset_off, 4);
                        if (foff < 0 || foff > 0x10000) continue;
                        std::string fname;
                        if (!IsValidUserAddr(name_va) || !tm.ReadMetaCString(cli, name_va, fname, 80) ||
                            !IsValidIdentStr(fname, false, true)) continue;
                        bool is_stat = false;
                        if (IsLikelyPtr(type_va)) {
                            uint16_t attrs = 0;
                            if (ReadPagedVal<uint16_t>(cli, type_va + 0x08ULL, attrs)) is_stat = (attrs & 0x0010U) != 0U;
                        }
                        out.push_back(ReflectedField{ fname, foff, is_stat, cur, cname });
                        ++class_fcount;
                    }
                }
            }
        }
        if (class_fcount == 0 && diag_log && fraw_ptr != 0U) {
            const uint64_t farr = tm.DecodePtr32(fraw_ptr);
            uint64_t hdr0 = 0; ReadPagedVal<uint64_t>(cli, cur, hdr0);
            uint32_t d[8]{};
            const bool r_raw = farr && cli.ReadRaw(farr, d, sizeof(d));
            const bool r_pg  = farr && (r_raw || ReadPagedBytes(cli, farr, d, sizeof(d)));
            if (cname == "Pawn" || cname == "PlayerPawn" || cname == "MatchGame" || cname == "StoryGame" ||
                cname == "PVEACSPawn" || cname == "PlayerInfo" || cname == "AttackableInfo") {
                diag_log->Printf("  [TIMI_DIAG] %s(0x%llx) hdr0=0x%llx +0x%X=0x%X->0x%llx raw=%d pg=%d: %08X %08X %08X %08X | %08X %08X %08X %08X\n",
                                 cname.c_str(), static_cast<unsigned long long>(cur),
                                 static_cast<unsigned long long>(hdr0), lay.fields_off, fraw_ptr,
                                 static_cast<unsigned long long>(farr), r_raw ? 1 : 0, r_pg ? 1 : 0,
                                 d[0], d[1], d[2], d[3], d[4], d[5], d[6], d[7]);
            }
        }
        if (out_chain_log) {
            if (!out_chain_log->empty()) *out_chain_log += " -> ";
            *out_chain_log += cname + "(" + std::to_string(class_fcount) + "f)";
        }
    }
    return out;
}

static std::vector<ReflectedMethod> ReflectTimiMethods(const byte_mem::Client& cli, const TimiMetaCtx& tm,
                                                       uint64_t leaf_klass, uint64_t unity_base, uint64_t unity_span,
                                                       const Il2CppLayout& lay, int max_depth = 16) {
    std::vector<ReflectedMethod> out;
    if (lay.methods_off == 0) return out;
    auto chain = CollectTimiAncestorChain(cli, tm, leaf_klass, lay, max_depth);

    for (uint64_t cur : chain) {
        std::string cname, cns;
        if (!ReadTimiClassName(cli, tm, cur, cname, cns)) cname = "?";
        uint32_t mraw_ptr = 0;
        if (!ReadPagedVal<uint32_t>(cli, cur + lay.methods_off, mraw_ptr) ||
            mraw_ptr == 0U || (mraw_ptr & 0x80000000U) != 0U) continue;
        const uint64_t marr = tm.DecodePtr32(mraw_ptr);
        if (!tm.IsInArena(marr)) continue;

        constexpr int kMaxMethods = 4096;
        std::vector<uint64_t> valid_mis;
        valid_mis.reserve(256);

        if (lay.methods_arr_ptr32) {
            // Read in 128-entry (512B) chunks until null or non-arena entry
            uint32_t m32[128]{};
            bool done = false;
            for (int base_i = 0; base_i < kMaxMethods && !done; base_i += 128) {
                if (!ReadPagedBytes(cli, marr + static_cast<uint64_t>(base_i) * 4ULL, m32, sizeof(m32))) break;
                for (int k = 0; k < 128; ++k) {
                    if (m32[k] == 0U || (m32[k] & 0x80000000U) != 0U) { done = true; break; }
                    const uint64_t mi = tm.DecodePtr32(m32[k]);
                    if (!tm.IsInArena(mi) || (mi & 7ULL) != 0ULL) { done = true; break; }
                    valid_mis.push_back(mi);
                }
            }
        } else {
            uint64_t m64[128]{};
            bool done = false;
            for (int base_i = 0; base_i < kMaxMethods && !done; base_i += 128) {
                if (!ReadPagedBytes(cli, marr + static_cast<uint64_t>(base_i) * 8ULL, m64, sizeof(m64))) break;
                for (int k = 0; k < 128; ++k) {
                    const uint64_t mi = Untag(m64[k]);
                    if (!IsLikelyPtr(mi)) { done = true; break; }
                    valid_mis.push_back(mi);
                }
            }
        }

        if (valid_mis.empty()) continue;
        std::vector<std::array<uint8_t, 48>> mbs(valid_mis.size());
        std::vector<byte_batch_item> ops;
        ops.reserve(valid_mis.size());
        for (size_t i = 0; i < valid_mis.size(); ++i) {
            byte_batch_item it{};
            it.target_addr = valid_mis[i];
            it.user_buf    = reinterpret_cast<uint64_t>(mbs[i].data());
            it.size        = 48U;
            ops.push_back(it);
        }
        cli.BatchRead(ops);

        const uint32_t self_off = static_cast<uint32_t>(cur - tm.arena_base);
        for (size_t i = 0; i < valid_mis.size(); ++i) {
            if (ops[i].status != 0) {
                if (!ReadPagedBytes(cli, valid_mis[i], mbs[i].data(), 48U)) continue;
            }
            // Exact MethodInfo::klass ownership check prevents bleeding into neighbor classes!
            if (lay.method_klass_off != 0) {
                bool owner_ok = false;
                if (lay.method_klass_is_ptr32) {
                    uint32_t kv32 = 0; std::memcpy(&kv32, mbs[i].data() + lay.method_klass_off, 4);
                    owner_ok = (kv32 == self_off);
                } else {
                    uint64_t kv64 = 0; std::memcpy(&kv64, mbs[i].data() + lay.method_klass_off, 8);
                    owner_ok = (Untag(kv64) == cur);
                }
                if (!owner_ok) break;
            }
            uint64_t mp = 0; std::memcpy(&mp, mbs[i].data(), 8);
            mp = Untag(mp);
            uint64_t nva = 0;
            if (lay.method_name_is_ptr32) {
                uint32_t nr = 0; std::memcpy(&nr, mbs[i].data() + lay.method_name_off, 4);
                nva = tm.DecodePtr32(nr);
            } else {
                std::memcpy(&nva, mbs[i].data() + lay.method_name_off, 8);
                nva = Untag(nva);
            }
            std::string mname;
            if (!IsValidUserAddr(nva) || !tm.ReadMetaCString(cli, nva, mname, 80) ||
                !IsValidIdentStr(mname, false, true)) {
                // Stop if we ran past the end of the MethodInfo*[] table into unrelated memory!
                break;
            }
            if (mp < unity_base || mp >= unity_base + unity_span) continue; // skip abstract/generic null mp
            out.push_back(ReflectedMethod{ mname, mp - unity_base, cur, cname });
        }
    }
    return out;
}

// Strictly decodes an ARM64 unconditional tail-call `B #imm26` (0x14000000) jumping to another function.
// NEVER matches `BL #imm26` (0x94000000), which hits IL2CPP's shared runtime metadata-init helper!
static bool DecodeArm64TailCallB(const byte_mem::Client& cli, uint64_t unity_base, uint64_t unity_span,
                                 uint64_t fn_rva, uint64_t& out_target_rva) {
    uint32_t insns[24]{};
    const uint64_t va = unity_base + fn_rva;
    if (!ReadPagedBytes(cli, va, insns, sizeof(insns))) return false;
    for (int i = 0; i < 24; ++i) {
        const uint32_t w = insns[i];
        if (w == 0xD65F03C0U) break; // RET
        if ((w & 0xFC000000U) == 0x14000000U) {
            int32_t imm26 = static_cast<int32_t>(w & 0x03FFFFFFU);
            if (imm26 & 0x02000000) imm26 |= ~0x03FFFFFF;
            const int64_t delta = static_cast<int64_t>(imm26) * 4LL;
            const uint64_t pc = va + static_cast<uint64_t>(i * 4);
            const uint64_t tgt = static_cast<uint64_t>(static_cast<int64_t>(pc) + delta);
            // Ignore tiny intra-function branches (|delta| < 0x80) unless at instruction 0
            if (i > 0 && std::llabs(delta) < 0x80LL) continue;
            if (tgt >= unity_base && tgt < unity_base + unity_span && tgt != va) {
                out_target_rva = tgt - unity_base;
                return true;
            }
        }
    }
    return false;
}

static void LogArm64Prologue(const byte_mem::Client& cli, uint64_t unity_base,
                             const char* label, uint64_t fn_rva, ReportLog& log) {
    uint32_t w[8]{};
    if (!ReadPagedBytes(cli, unity_base + fn_rva, w, sizeof(w))) return;
    log.Printf("  [ARM64_INFO] %s @0x%llx: %08X %08X %08X %08X | %08X %08X %08X %08X\n",
               label, static_cast<unsigned long long>(fn_rva),
               w[0], w[1], w[2], w[3], w[4], w[5], w[6], w[7]);
}

// Fast O(N) local search of global-metadata.dat for exact null-terminated C-strings matching a substring!
static std::vector<std::pair<uint64_t, std::string>> FindMetaStringVAs(
    const TimiMetaCtx& tm, const std::vector<std::string>& lower_subs) {
    std::vector<std::pair<uint64_t, std::string>> hits;
    if (!tm.valid || tm.meta_file.empty()) return hits;
    const uint8_t* data = tm.meta_file.data();
    const size_t sz = tm.meta_file.size();

    size_t i = 0;
    while (i < sz) {
        if (data[i] < 0x20U || data[i] > 0x7EU) { ++i; continue; }
        const size_t start = i;
        while (i < sz && data[i] >= 0x20U && data[i] <= 0x7EU && (i - start) < 96U) ++i;
        if (i < sz && data[i] == 0U && (i - start) >= 6U && (i - start) <= 80U) {
            // Require null boundary before start as well (true C-string start in string pool)
            if (start == 0 || data[start - 1] == 0U) {
                std::string s(reinterpret_cast<const char*>(data + start), i - start);
                std::string ls = ToLower(s);
                for (const auto& sub : lower_subs) {
                    if (ls.find(sub) != std::string::npos) {
                        hits.emplace_back(tm.meta_base + static_cast<uint64_t>(start), std::move(s));
                        break;
                    }
                }
            }
        }
        ++i;
    }
    return hits;
}

// Fast read-only TiMi Arena scan for any inflated MethodInfo whose +name_off matches a target metadata string VA!
static bool FindMethodInTimiArenaByNameVAs(const byte_mem::Client& cli, const TimiMetaCtx& tm,
                                           uint64_t unity_base, uint64_t unity_span,
                                           const Il2CppLayout& lay,
                                           const std::unordered_map<uint64_t, std::string>& target_vas,
                                           uint64_t& out_rva, std::string& out_owner, std::string& out_mname) {
    if (!tm.valid || target_vas.empty() || lay.method_name_is_ptr32) return false;
    const int32_t pid = cli.TargetPid();
    if (pid <= 0) return false;

    const size_t kChunk = 256U * 1024U;
    std::vector<uint8_t> buf(kChunk);
    const uint32_t noff = lay.method_name_off;
    if (noff < 0x10U || noff > 0x20U) return false;

    constexpr size_t kStep = kChunk - 64U;
    for (uint64_t off = 0; off < tm.arena_size; off += kStep) {
        const size_t want = static_cast<size_t>(std::min<uint64_t>(kChunk, tm.arena_size - off));
        struct iovec li{ buf.data(), want };
        struct iovec ri{ reinterpret_cast<void*>(static_cast<uintptr_t>(tm.arena_base + off)), want };
        const ssize_t n = ::process_vm_readv(static_cast<pid_t>(pid), &li, 1, &ri, 1, 0);
        if (n <= static_cast<ssize_t>(noff + 8U)) continue;
        const size_t lim = static_cast<size_t>(n);

        for (size_t pos = noff; pos + 8U <= lim; pos += 8U) {
            uint64_t v = 0;
            std::memcpy(&v, buf.data() + pos, 8);
            const uint64_t uv = Untag(v);
            auto it = target_vas.find(uv);
            if (it == target_vas.end()) continue;

            const size_t mi_off = pos - noff;
            uint64_t mp = 0, inv = 0;
            std::memcpy(&mp,  buf.data() + mi_off,     8);
            std::memcpy(&inv, buf.data() + mi_off + 8, 8);
            mp  = Untag(mp);
            inv = Untag(inv);
            if (mp < unity_base || mp >= unity_base + unity_span || (mp & 3ULL) != 0ULL) continue;
            if (inv != 0ULL && (inv < unity_base || inv >= unity_base + unity_span || (inv & 3ULL) != 0ULL)) continue;

            out_rva = mp - unity_base;
            out_mname = it->second;
            out_owner = "ArenaMethod";
            if (lay.method_klass_off != 0 && mi_off + lay.method_klass_off + 8U <= lim) {
                uint64_t kva = 0;
                if (lay.method_klass_is_ptr32) {
                    uint32_t k32 = 0; std::memcpy(&k32, buf.data() + mi_off + lay.method_klass_off, 4);
                    kva = tm.DecodePtr32(k32);
                } else {
                    std::memcpy(&kva, buf.data() + mi_off + lay.method_klass_off, 8);
                    kva = Untag(kva);
                }
                std::string cn, cns;
                if (tm.IsInArena(kva) && ReadTimiClassName(cli, tm, kva, cn, cns) && !cn.empty()) {
                    out_owner = cn;
                }
            }
            return true;
        }
    }
    return false;
}

static bool DecodeArm64AimRotStore(const byte_mem::Client& cli, uint64_t unity_base,
                                   uint64_t fn_rva, uint32_t& out_rot0_off) {
    uint32_t insns[32]{};
    if (!ReadPagedBytes(cli, unity_base + fn_rva, insns, sizeof(insns))) return false;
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
        if (!ReadPagedBytes(cli, unity_base + cur_rva, insns, sizeof(insns))) return false;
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

static void LogFieldSampleIfMissing(const char* tag, const std::vector<ReflectedField>& fields,
                                    const std::vector<uint64_t>& target_offs, ReportLog& log) {
    for (uint64_t toff : target_offs) {
        for (const auto& f : fields) {
            if (!f.is_static && static_cast<uint64_t>(f.offset) == toff) {
                log.Printf("  [FIELD_HINT] %s +0x%llx -> %s::%s\n", tag,
                           static_cast<unsigned long long>(toff), f.owner_name.c_str(), f.name.c_str());
                break;
            }
        }
    }
}

static void LogMethodSampleIfMissing(const char* tag, const std::vector<ReflectedMethod>& methods,
                                     const std::vector<uint64_t>& target_rvas, ReportLog& log) {
    for (uint64_t rva : target_rvas) {
        for (const auto& m : methods) {
            if (m.rva == rva) {
                log.Printf("  [METHOD_HINT] %s RVA=0x%llx -> %s::%s\n", tag,
                           static_cast<unsigned long long>(rva), m.owner_name.c_str(), m.name.c_str());
                break;
            }
        }
    }
}

static bool WriteIniFile(const std::string& path, const CodmOffsetTable& o, int ok_cnt, int tot_cnt, bool core_ok) {
    std::ofstream f(path, std::ios::out | std::ios::trunc);
    if (!f.is_open()) return false;
    auto kv = [&](const char* k, const FieldVal& v) {
        f << k << "=0x" << std::hex << std::uppercase << v.val << std::dec
          << " # " << (v.verified ? "OK" : "FALLBACK") << " (" << v.source << ")\n";
    };
    f << "# BYTE Engineering — CODM Auto-Updated Offsets INI v2.1 (100% Read-Only, Full TiMi Reflection)\n";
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
    f << "// Auto-generated by BYTE codm_auto_update v2.1 (100% Read-Only, Full TiMi Reflection)\n";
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
    f << "// Auto-generated by BYTE codm_auto_update v2.1 (" << o.target_pkg << " " << o.game_ver << ")\n";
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
    log.Printf("=== BYTE Engineering — CODM Auto-Offset Updater v2.1 (100%% Read-Only, Full TiMi Reflection) ===\n");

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

    std::vector<MemRegion> all_maps;
    if (!ParseProcessMaps(pid, all_maps)) {
        log.Printf("[ERROR] Failed to read /proc/%d/maps\n", pid);
        return 3;
    }

    uint64_t k_base = 0, k_sz = 0;
    cli.GetModuleBase("libunity.so", k_base, k_sz);

    uint64_t unity_base = 0, unity_span = 0;
    std::vector<MemRegion> rw_regions;
    if (!ParseUnityRegionsFromLines(all_maps, k_base, unity_base, unity_span, rw_regions)) {
        if (k_base == 0) {
            log.Printf("[ERROR] Failed to locate libunity.so in PID %d\n", pid);
            return 3;
        }
        unity_base = k_base;
        unity_span = (k_sz > 0) ? k_sz : (260ULL << 20);
    }

    TimiMetaCtx tm{};
    InitTimiMetaFromMaps(all_maps, tm, log);

    CodmOffsetTable out{};
    out.target_pkg = chosen_pkg.empty() ? "com.garena.game.codm" : chosen_pkg;
    out.game_ver   = ver_name;
    out.ver_code   = ver_code;
    out.tr_access_off.verified    = true; out.tr_access_off.source    = "UNITY_CORE";
    out.tr_matrices_off.verified  = true; out.tr_matrices_off.source  = "UNITY_CORE";
    out.tr_indices_off.verified   = true; out.tr_indices_off.source   = "UNITY_CORE";
    out.tr_matrix_stride.verified = true; out.tr_matrix_stride.source = "UNITY_CORE";

    log.Printf("[INFO] PID=%d Package=%s Version=%s(%s)\n", pid, out.target_pkg.c_str(), ver_name.c_str(), ver_code.c_str());
    log.Printf("[INFO] Driver HasTextPatch=%d | libunity.so base=0x%llx span=0x%llx rw_segments=%zu\n",
               cli.HasTextPatch() ? 1 : 0,
               static_cast<unsigned long long>(unity_base),
               static_cast<unsigned long long>(unity_span),
               rw_regions.size());

    // =========================================================================
    // PHASE 1: Page-safe scan of libunity.so .data/.bss
    // =========================================================================
    struct RawCand { uint64_t slot_rva; uint64_t ptr; };
    std::vector<RawCand> direct_arena_cands;
    std::vector<RawCand> indirect_cands;
    std::vector<RawCand> cam_heap_cands;
    direct_arena_cands.reserve(4096);
    indirect_cands.reserve(32768);
    cam_heap_cands.reserve(8192);

    auto is_in_unity_rw = [&](uint64_t va) -> bool {
        for (const auto& r : rw_regions) {
            if (va >= r.start && va < r.end) return true;
        }
        return false;
    };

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
                    if (!IsLikelyPtr(uv)) continue;
                    const uint64_t slot_va = pg_va + i;
                    if (slot_va < unity_base) continue;
                    const uint64_t slot_rva = slot_va - unity_base;

                    if (tm.IsInArena(uv)) {
                        direct_arena_cands.push_back(RawCand{ slot_rva, uv });
                        indirect_cands.push_back(RawCand{ slot_rva, uv });
                    } else if (uv >= unity_base && uv < unity_base + unity_span) {
                        if (is_in_unity_rw(uv)) {
                            indirect_cands.push_back(RawCand{ slot_rva, uv });
                        }
                    } else if (!tm.IsInMeta(uv)) {
                        indirect_cands.push_back(RawCand{ slot_rva, uv });
                        cam_heap_cands.push_back(RawCand{ slot_rva, uv });
                    }
                }
            }
        }
    }
    log.Printf("[SCAN] Mapped %zu/%zu pages | direct_arena=%zu indirect_2hop=%zu cam_heap=%zu\n",
               pages_mapped, pages_total, direct_arena_cands.size(), indirect_cands.size(), cam_heap_cands.size());

    // =========================================================================
    // PHASE 2: Resolve ALL TiMi Compressed Il2CppClass* entries in [arena_base, arena_end)
    // =========================================================================
    std::unordered_map<std::string, std::vector<ClassInfoEntry>> classes_by_lower;
    std::unordered_map<uint64_t, ClassInfoEntry> klass_by_ptr;

    if (tm.valid) {
        std::vector<uint64_t> uniq_p1;
        uniq_p1.reserve(indirect_cands.size());
        {
            std::unordered_set<uint64_t> seen;
            for (const auto& rc : indirect_cands) {
                if (seen.insert(rc.ptr).second) uniq_p1.push_back(rc.ptr);
            }
        }
        std::unordered_map<uint64_t, uint64_t> p1_to_arena_p2;
        std::vector<uint64_t> p1_vals(kBatchOps, 0ULL);
        for (size_t b = 0; b < uniq_p1.size(); b += kBatchOps) {
            const size_t n = std::min<size_t>(kBatchOps, uniq_p1.size() - b);
            batch_ops.clear();
            for (size_t k = 0; k < n; ++k) {
                byte_batch_item it{};
                it.target_addr = uniq_p1[b + k];
                it.user_buf    = reinterpret_cast<uint64_t>(&p1_vals[k]);
                it.size        = 8U;
                batch_ops.push_back(it);
            }
            if (!cli.BatchRead(batch_ops)) continue;
            for (size_t k = 0; k < n; ++k) {
                if (batch_ops[k].status != 0) continue;
                const uint64_t p2 = Untag(p1_vals[k]);
                if ((p2 & 7ULL) == 0ULL && tm.IsInArena(p2)) {
                    p1_to_arena_p2.emplace(uniq_p1[b + k], p2);
                }
            }
        }

        std::vector<uint64_t> arena_cands;
        {
            std::unordered_set<uint64_t> seen_a;
            for (const auto& rc : direct_arena_cands) {
                if (seen_a.insert(rc.ptr).second) arena_cands.push_back(rc.ptr);
            }
            for (const auto& kv : p1_to_arena_p2) {
                if (seen_a.insert(kv.second).second) arena_cands.push_back(kv.second);
            }
        }

        std::vector<std::array<uint32_t, 8>> thdrs(kBatchOps);
        for (size_t b = 0; b < arena_cands.size(); b += kBatchOps) {
            const size_t n = std::min<size_t>(kBatchOps, arena_cands.size() - b);
            batch_ops.clear();
            for (size_t k = 0; k < n; ++k) {
                byte_batch_item it{};
                it.target_addr = arena_cands[b + k];
                it.user_buf    = reinterpret_cast<uint64_t>(thdrs[k].data());
                it.size        = 32U;
                batch_ops.push_back(it);
            }
            if (!cli.BatchRead(batch_ops)) continue;
            for (size_t k = 0; k < n; ++k) {
                if (batch_ops[k].status != 0) continue;
                const uint64_t kp = arena_cands[b + k];
                std::string cn, cns;
                if (ProbeTimiClassHeaderStrictFromBuf(cli, tm, kp, thdrs[k].data(), cn, cns)) {
                    klass_by_ptr.emplace(kp, ClassInfoEntry{ kp, 0ULL, false, cn, cns });
                }
            }
        }

        for (const auto& rc : indirect_cands) {
            auto it2 = p1_to_arena_p2.find(rc.ptr);
            if (it2 == p1_to_arena_p2.end()) continue;
            auto kit = klass_by_ptr.find(it2->second);
            if (kit == klass_by_ptr.end()) continue;
            ClassInfoEntry ce = kit->second;
            ce.bss_slot_rva = rc.slot_rva;
            ce.is_two_hop   = true;
            if (kit->second.bss_slot_rva == 0ULL) {
                kit->second.bss_slot_rva = rc.slot_rva;
                kit->second.is_two_hop   = true;
            }
            classes_by_lower[ToLower(ce.name)].push_back(ce);
        }
        for (const auto& rc : direct_arena_cands) {
            auto kit = klass_by_ptr.find(rc.ptr);
            if (kit == klass_by_ptr.end()) continue;
            ClassInfoEntry ce = kit->second;
            ce.bss_slot_rva = rc.slot_rva;
            ce.is_two_hop   = false;
            if (kit->second.bss_slot_rva == 0ULL) kit->second.bss_slot_rva = rc.slot_rva;
            classes_by_lower[ToLower(ce.name)].push_back(ce);
        }
        log.Printf("[TIMI] Identified %zu unique TiMi Il2CppClass* entries across %zu arena candidates!\n",
                   klass_by_ptr.size(), arena_cands.size());
    }

    // =========================================================================
    // PHASE 3: Live GamePlay/MatchGame + LocalCtrl + EnemyPawns + TiMi Layout Calibration
    // =========================================================================
    Il2CppLayout lay{};
    uint64_t match_game_klass = 0;
    uint64_t match_game_obj   = 0;
    uint64_t local_ctrl_obj   = 0;
    uint64_t local_pawn_obj   = 0;
    uint64_t enemy_pawn_obj   = 0;
    uint64_t enemy_pawn_klass = 0;
    uint64_t local_pawn_klass = 0;

    auto obj_matches_timi = [&](uint64_t obj, uint64_t target_k, const char* name_sub) -> bool {
        obj = Untag(obj);
        if (!IsLikelyPtr(obj)) return false;
        uint64_t k = 0;
        if (!ReadPagedVal<uint64_t>(cli, obj, k) || !tm.IsInArena(Untag(k))) return false;
        auto chain = CollectTimiAncestorChain(cli, tm, Untag(k), lay, 14);
        for (uint64_t ck : chain) {
            if (target_k != 0 && ck == target_k) return true;
            std::string cn, cns;
            if (ReadTimiClassName(cli, tm, ck, cn, cns)) {
                if (name_sub && ToLower(cn).find(name_sub) != std::string::npos) return true;
            }
        }
        return false;
    };

    auto probe_match_game_candidate = [&](uint64_t slot_rva, uint64_t klass, const char* src_tag) -> bool {
        CalibrateTimiLayoutWalk(cli, tm, klass, unity_base, unity_span, lay, log);
        uint32_t preferred_ioff = static_cast<uint32_t>(codm::kMatchGameStaticOff);
        std::string field_src = "TIMI_SINGLETON";
        if (lay.fields_off != 0) {
            auto gfields = ReflectTimiFields(cli, tm, klass, lay, 4);
            if (const auto* f = FindFieldByNames(gfields, { "s_matchgame", "matchgame", "instance" }, { "matchgame" }, true)) {
                preferred_ioff = static_cast<uint32_t>(f->offset);
                field_src = "TIMI_STATIC:" + f->name;
            }
        }
        std::vector<uint32_t> ioffs = { preferred_ioff };
        for (uint32_t o : { 0x8U, 0x0U, 0x10U, 0x18U, 0x20U, 0x28U, 0x30U, 0x38U }) {
            if (std::find(ioffs.begin(), ioffs.end(), o) == ioffs.end()) ioffs.push_back(o);
        }

        for (uint32_t sfo : { static_cast<uint32_t>(codm::kIl2CppStaticFieldsOff), 0x70U, 0x80U, 0x88U, 0x90U }) {
            uint64_t sf = 0;
            if (!ReadPagedVal<uint64_t>(cli, klass + sfo, sf) || !IsLikelyPtr(sf)) continue;
            sf = Untag(sf);
            for (uint32_t ioff : ioffs) {
                uint64_t inst = 0;
                if (!ReadPagedVal<uint64_t>(cli, sf + ioff, inst) || !IsLikelyPtr(inst)) continue;
                inst = Untag(inst);
                if (obj_matches_timi(inst, klass, "game")) {
                    lay.static_fields_off     = sfo;
                    out.il2cpp_static_fields  = { sfo,      true, out.il2cpp_static_fields.desc,  "TIMI_SINGLETON" };
                    out.rva_match_game_slot   = { slot_rva, true, out.rva_match_game_slot.desc,   src_tag };
                    out.match_game_static_off = { ioff,     true, out.match_game_static_off.desc, (ioff == preferred_ioff) ? field_src : "TIMI_SINGLETON" };
                    match_game_klass = klass;
                    match_game_obj   = inst;
                    return true;
                }
            }
        }
        return false;
    };

    {
        uint64_t p1 = 0, p2 = 0;
        if (ReadPagedVal<uint64_t>(cli, unity_base + codm::kRvaMatchGameTypeInfoSlot, p1) && IsLikelyPtr(p1)) {
            p1 = Untag(p1);
            if (ReadPagedVal<uint64_t>(cli, p1, p2) && tm.IsInArena(Untag(p2))) {
                probe_match_game_candidate(codm::kRvaMatchGameTypeInfoSlot, Untag(p2), "TIMI_DEFAULT_2HOP");
            }
            if (!out.rva_match_game_slot.verified && tm.IsInArena(p1)) {
                probe_match_game_candidate(codm::kRvaMatchGameTypeInfoSlot, p1, "TIMI_DEFAULT_1HOP");
            }
        }
    }
    if (!out.rva_match_game_slot.verified) {
        for (const char* cname : { "gameplay", "matchgame", "basegame", "battleroyalegame", "mpgame" }) {
            auto it = classes_by_lower.find(cname);
            if (it == classes_by_lower.end()) continue;
            for (int pass = 0; pass < 2 && !out.rva_match_game_slot.verified; ++pass) {
                const bool want_2hop = (pass == 0);
                for (const auto& ce : it->second) {
                    if (ce.bss_slot_rva == 0 || ce.is_two_hop != want_2hop) continue;
                    if (probe_match_game_candidate(ce.bss_slot_rva, ce.klass, want_2hop ? "TIMI_SCAN_2HOP" : "TIMI_SCAN_1HOP")) break;
                }
            }
            if (out.rva_match_game_slot.verified) break;
        }
    }

    if (match_game_obj != 0) {
        uint64_t ok = 0; ReadPagedVal<uint64_t>(cli, match_game_obj, ok); ok = Untag(ok);
        std::string gpn, gpns, cn, cns;
        ReadTimiClassName(cli, tm, match_game_klass, gpn, gpns);
        ReadTimiClassName(cli, tm, ok, cn, cns);
        log.Printf("[MATCH] %s slot=0x%llx static_fields=+0x%llx inst_off=+0x%llx obj=0x%llx (%s)\n",
                   gpn.empty() ? "MatchGame" : gpn.c_str(),
                   static_cast<unsigned long long>(out.rva_match_game_slot.val),
                   static_cast<unsigned long long>(out.il2cpp_static_fields.val),
                   static_cast<unsigned long long>(out.match_game_static_off.val),
                   static_cast<unsigned long long>(match_game_obj), cn.c_str());
        CalibrateTimiLayoutWalk(cli, tm, ok, unity_base, unity_span, lay, log);
    } else {
        log.Printf("[WARN] Live MatchGame singleton not active (enter Practice Range or a Match for full live verification).\n");
    }

    // BaseGame fields (`EnemyPawns`, `AllVehicles`)
    if (match_game_obj != 0 && lay.fields_off != 0) {
        uint64_t rt_k = 0;
        if (ReadPagedVal<uint64_t>(cli, match_game_obj, rt_k) && tm.IsInArena(Untag(rt_k))) rt_k = Untag(rt_k);
        else rt_k = match_game_klass;
        std::string bg_chain;
        auto bg_fields = ReflectTimiFields(cli, tm, rt_k, lay, 14, &bg_chain, &log);
        log.Printf("[CHAIN] BaseGame: %s (total=%zu fields)\n", bg_chain.c_str(), bg_fields.size());

        if (const auto* f = FindFieldByNames(bg_fields,
                { "enemypawns", "m_enemypawns", "m_allenemypawns", "allenemypawns" },
                { "enemypawn", "allenemypawn" })) {
            out.base_enemy_pawns = { static_cast<uint64_t>(f->offset), true, out.base_enemy_pawns.desc, "TIMI_FIELD:" + f->name };
        }
        // Avoid matching `m_VehicleMgr`! Require exact list name or `allvehicle` substring!
        if (const auto* f = FindFieldByNames(bg_fields,
                { "allvehicles", "m_allvehicles", "vehicles", "m_vehicles", "vehiclelist", "m_vehiclelist" },
                { "allvehicle", "vehiclelist" })) {
            out.base_all_vehicles = { static_cast<uint64_t>(f->offset), true, out.base_all_vehicles.desc, "TIMI_FIELD:" + f->name };
        }
        if (!out.base_enemy_pawns.verified || !out.base_all_vehicles.verified) {
            LogFieldSampleIfMissing("BaseGame", bg_fields, { codm::kBaseGameEnemyPawns, codm::kBaseGameAllVehicles }, log);
        }
    }

    if (match_game_obj != 0) {
        uint64_t list_ptr = 0;
        if (ReadPagedVal<uint64_t>(cli, match_game_obj + out.base_enemy_pawns.val, list_ptr) && IsLikelyPtr(list_ptr)) {
            list_ptr = Untag(list_ptr);
            uint64_t items = 0; int32_t cnt = 0;
            ReadPagedVal<uint64_t>(cli, list_ptr + 0x10ULL, items);
            ReadPagedVal<int32_t>(cli, list_ptr + 0x18ULL, cnt);
            items = Untag(items);
            if (IsLikelyPtr(items) && cnt > 0 && cnt <= 256) {
                for (int i = 0; i < std::min(cnt, 16); ++i) {
                    uint64_t ep = 0;
                    if (ReadPagedVal<uint64_t>(cli, items + 0x20ULL + static_cast<uint64_t>(i) * 8ULL, ep) && IsLikelyPtr(ep)) {
                        enemy_pawn_obj = Untag(ep);
                        uint64_t pk = 0;
                        if (ReadPagedVal<uint64_t>(cli, enemy_pawn_obj, pk) && tm.IsInArena(Untag(pk))) enemy_pawn_klass = Untag(pk);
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

    // LocalCtrl + LocalPawn discovery
    auto probe_local_ctrl_candidate = [&](uint64_t slot_rva, uint64_t klass, const char* src_tag) -> bool {
        uint64_t sf = 0;
        if (!ReadPagedVal<uint64_t>(cli, klass + lay.static_fields_off, sf) || !IsLikelyPtr(sf)) return false;
        sf = Untag(sf);
        for (uint32_t ioff = 0; ioff <= 0x38U; ioff += 8U) {
            uint64_t ctrl = 0;
            if (!ReadPagedVal<uint64_t>(cli, sf + ioff, ctrl) || !IsLikelyPtr(ctrl)) continue;
            ctrl = Untag(ctrl);
            if (!obj_matches_timi(ctrl, klass, nullptr)) continue;
            uint64_t ctrl_k = 0;
            if (!ReadPagedVal<uint64_t>(cli, ctrl, ctrl_k) || !tm.IsInArena(Untag(ctrl_k))) continue;
            ctrl_k = Untag(ctrl_k);

            auto is_pawn_or_ctrl = [&](uint64_t cand) -> bool {
                if (obj_matches_timi(cand, enemy_pawn_klass, "pawn")) return true;
                if (obj_matches_timi(cand, 0, "controller")) {
                    uint64_t inner = 0;
                    if (ReadPagedVal<uint64_t>(cli, cand + 0x78ULL, inner) && IsLikelyPtr(inner) &&
                        obj_matches_timi(Untag(inner), 0, "pawn")) return true;
                    for (uint32_t uo = 0x18U; uo <= 0x120U; uo += 8U) {
                        if (ReadPagedVal<uint64_t>(cli, cand + uo, inner) && IsLikelyPtr(inner) &&
                            obj_matches_timi(Untag(inner), 0, "pawn")) return true;
                    }
                }
                return false;
            };

            if (lay.fields_off != 0) {
                auto cfields = ReflectTimiFields(cli, tm, ctrl_k, lay, 8);
                for (const auto& f : cfields) {
                    if (f.is_static || f.offset < 0x10 || f.offset > 0x300) continue;
                    const std::string ln = ToLower(f.name);
                    if (ln.find("pawn") == std::string::npos && ln.find("controller") == std::string::npos &&
                        ln.find("player") == std::string::npos) continue;
                    uint64_t cand_p = 0;
                    if (ReadPagedVal<uint64_t>(cli, ctrl + static_cast<uint64_t>(f.offset), cand_p) && IsLikelyPtr(cand_p)) {
                        cand_p = Untag(cand_p);
                        if (is_pawn_or_ctrl(cand_p)) {
                            out.rva_local_pawn_slot   = { slot_rva, true, out.rva_local_pawn_slot.desc, src_tag };
                            out.local_pawn_ctrl_field = { static_cast<uint64_t>(f.offset), true, out.local_pawn_ctrl_field.desc, "TIMI_FIELD:" + f.name };
                            local_ctrl_obj = ctrl;
                            local_pawn_obj = cand_p;
                            uint64_t lpk = 0;
                            if (ReadPagedVal<uint64_t>(cli, cand_p, lpk) && tm.IsInArena(Untag(lpk))) local_pawn_klass = Untag(lpk);
                            return true;
                        }
                    }
                }
            }
            for (uint32_t fo = 0x18U; fo <= 0x180U; fo += 8U) {
                uint64_t cand_p = 0;
                if (!ReadPagedVal<uint64_t>(cli, ctrl + fo, cand_p) || !IsLikelyPtr(cand_p)) continue;
                cand_p = Untag(cand_p);
                if (is_pawn_or_ctrl(cand_p)) {
                    out.rva_local_pawn_slot   = { slot_rva, true, out.rva_local_pawn_slot.desc, src_tag };
                    out.local_pawn_ctrl_field = { fo, true, out.local_pawn_ctrl_field.desc, "LIVE_PAWN_PTR" };
                    local_ctrl_obj = ctrl;
                    local_pawn_obj = cand_p;
                    uint64_t lpk = 0;
                    if (ReadPagedVal<uint64_t>(cli, cand_p, lpk) && tm.IsInArena(Untag(lpk))) local_pawn_klass = Untag(lpk);
                    return true;
                }
            }
        }
        return false;
    };

    {
        uint64_t p1 = 0, p2 = 0;
        if (ReadPagedVal<uint64_t>(cli, unity_base + codm::kRvaLocalPawnTypeInfoSlot, p1) && IsLikelyPtr(p1)) {
            p1 = Untag(p1);
            if (ReadPagedVal<uint64_t>(cli, p1, p2) && tm.IsInArena(Untag(p2))) {
                p2 = Untag(p2);
                if (!probe_local_ctrl_candidate(codm::kRvaLocalPawnTypeInfoSlot, p2, "TIMI_DEFAULT_2HOP")) {
                    uint64_t sf = 0, ctrl = 0, lp = 0;
                    if (ReadPagedVal<uint64_t>(cli, p2 + lay.static_fields_off, sf) && IsLikelyPtr(sf) &&
                        ReadPagedVal<uint64_t>(cli, Untag(sf) + 0x0ULL, ctrl) && IsLikelyPtr(ctrl) &&
                        ReadPagedVal<uint64_t>(cli, Untag(ctrl) + codm::kLocalPawnCtrlFieldOff, lp) && IsLikelyPtr(lp)) {
                        local_ctrl_obj = Untag(ctrl);
                        local_pawn_obj = Untag(lp);
                        out.rva_local_pawn_slot   = { codm::kRvaLocalPawnTypeInfoSlot, true, out.rva_local_pawn_slot.desc, "LIVE_CHAIN_2HOP" };
                        out.local_pawn_ctrl_field = { codm::kLocalPawnCtrlFieldOff,    true, out.local_pawn_ctrl_field.desc, "LIVE_CHAIN_2HOP" };
                        uint64_t lpk = 0;
                        if (ReadPagedVal<uint64_t>(cli, local_pawn_obj, lpk) && tm.IsInArena(Untag(lpk))) local_pawn_klass = Untag(lpk);
                    }
                }
            }
            if (!out.rva_local_pawn_slot.verified && tm.IsInArena(p1)) {
                probe_local_ctrl_candidate(codm::kRvaLocalPawnTypeInfoSlot, p1, "TIMI_DEFAULT_1HOP");
            }
        }
    }
    if (!out.rva_local_pawn_slot.verified) {
        auto it_lp = classes_by_lower.find("localplayer");
        if (it_lp != classes_by_lower.end()) {
            for (int pass = 0; pass < 2 && !out.rva_local_pawn_slot.verified; ++pass) {
                const bool want_2hop = (pass == 0);
                for (const auto& ce : it_lp->second) {
                    if (ce.bss_slot_rva == 0 || ce.is_two_hop != want_2hop) continue;
                    if (probe_local_ctrl_candidate(ce.bss_slot_rva, ce.klass, want_2hop ? "TIMI_SCAN_2HOP" : "TIMI_SCAN_1HOP")) break;
                }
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
                    if (probe_local_ctrl_candidate(ce.bss_slot_rva, ce.klass, want_2hop ? "TIMI_SCAN_2HOP" : "TIMI_SCAN_1HOP")) break;
                }
            }
            if (out.rva_local_pawn_slot.verified) break;
        }
    }
    if (local_pawn_obj != 0) {
        std::string lcn, lcns, lpn, lpns;
        uint64_t lck = 0;
        if (ReadPagedVal<uint64_t>(cli, local_ctrl_obj, lck)) ReadTimiClassName(cli, tm, Untag(lck), lcn, lcns);
        if (local_pawn_klass) ReadTimiClassName(cli, tm, local_pawn_klass, lpn, lpns);
        log.Printf("[LOCAL] LocalCtrl(%s) slot=0x%llx ctrl=0x%llx +0x%llx -> LocalPawn=0x%llx (%s)\n",
                   lcn.empty() ? "?" : lcn.c_str(),
                   static_cast<unsigned long long>(out.rva_local_pawn_slot.val),
                   static_cast<unsigned long long>(local_ctrl_obj),
                   static_cast<unsigned long long>(out.local_pawn_ctrl_field.val),
                   static_cast<unsigned long long>(local_pawn_obj),
                   lpn.empty() ? "?" : lpn.c_str());
    }

    // Fix v1.6: In PVE/Story mode, LocalCtrl+0x70 can point to a PlayerController (whose +0x78 is the real PlayerPawn)!
    // Always verify that `real_pawn_obj` / `pawn_klass` actually inherits from Pawn (never Controller)!
    uint64_t real_local_pawn_obj = 0;
    uint64_t real_local_pawn_klass = 0;
    if (local_pawn_obj != 0) {
        if (obj_matches_timi(local_pawn_obj, 0, "pawn")) {
            real_local_pawn_obj   = local_pawn_obj;
            real_local_pawn_klass = local_pawn_klass;
        } else {
            // Check +0x78 first (verified StoryPlayerPawn on PVEPlayerController), then scan +0x18..+0x140
            std::vector<uint32_t> p_offs = { 0x78U };
            for (uint32_t o = 0x18U; o <= 0x140U; o += 8U) if (o != 0x78U) p_offs.push_back(o);
            for (uint32_t o : p_offs) {
                uint64_t cand = 0;
                if (ReadPagedVal<uint64_t>(cli, local_pawn_obj + o, cand) && IsLikelyPtr(cand)) {
                    cand = Untag(cand);
                    if (obj_matches_timi(cand, 0, "pawn")) {
                        real_local_pawn_obj = cand;
                        uint64_t rk = 0;
                        if (ReadPagedVal<uint64_t>(cli, cand, rk) && tm.IsInArena(Untag(rk))) real_local_pawn_klass = Untag(rk);
                        std::string rpn, rpns;
                        if (real_local_pawn_klass) ReadTimiClassName(cli, tm, real_local_pawn_klass, rpn, rpns);
                        log.Printf("[LOCAL] Unwrapped Controller+0x%X -> RealLocalPawn=0x%llx (%s)\n",
                                   o, static_cast<unsigned long long>(real_local_pawn_obj), rpn.c_str());
                        break;
                    }
                }
            }
        }
    }

    uint64_t pawn_klass = (real_local_pawn_klass != 0) ? real_local_pawn_klass : enemy_pawn_klass;
    if (pawn_klass == 0) {
        auto it = classes_by_lower.find("pawn");
        if (it != classes_by_lower.end() && !it->second.empty()) pawn_klass = it->second[0].klass;
    }

    const uint64_t sample_pawn = (real_local_pawn_obj != 0) ? real_local_pawn_obj : enemy_pawn_obj;
    if (pawn_klass != 0 && (lay.fields_off == 0 || lay.methods_off == 0)) {
        CalibrateTimiLayoutWalk(cli, tm, pawn_klass, unity_base, unity_span, lay, log);
    }
    // Apply proven TiMi 1.6.59 defaults if calibration still missed methods_off or fields_off
    if (tm.valid && lay.fields_off == 0) {
        lay.fields_off = 0x28U; lay.field_is_ptr32 = false; lay.field_stride = 0x20U;
        lay.field_name_off = 0x00U; lay.field_type_off = 0x08U; lay.field_parent_off = 0x10U; lay.field_offset_off = 0x18U;
        log.Printf("[TIMI] Using verified TiMi default Fields layout (+0x28, 32B)\n");
    }
    if (tm.valid && lay.methods_off == 0) {
        lay.methods_off = 0x34U; lay.methods_arr_ptr32 = true; lay.method_name_is_ptr32 = false; lay.method_name_off = 0x10U;
        log.Printf("[TIMI] Using verified TiMi default Methods layout (+0x34, arr32=1, nm@+0x10)\n");
    }

    // =========================================================================
    // PHASE 4: Full TiMi Field & Method Reflection (Pawn, AttackableInfo, PlayerInfo, Collider)
    // =========================================================================
    std::vector<ReflectedField> pawn_fields_saved;
    if (pawn_klass != 0 && lay.fields_off != 0) {
        std::string pchain;
        pawn_fields_saved = ReflectTimiFields(cli, tm, pawn_klass, lay, 16, &pchain, &log);
        const auto& pfields = pawn_fields_saved;
        log.Printf("[CHAIN] Pawn: %s (total=%zu fields)\n", pchain.c_str(), pfields.size());

        auto set_pf = [&](FieldVal& dst, const std::vector<std::string>& ex, const std::vector<std::string>& sub = {}) {
            if (const auto* f = FindFieldByNames(pfields, ex, sub)) {
                dst = { static_cast<uint64_t>(f->offset), true, dst.desc, "TIMI_FIELD:" + f->name };
            }
        };
        set_pf(out.pawn_attackable_info, { "m_attackableinfo", "attackableinfo", "m_attackinfo", "m_pattackableinfo" }, { "attackableinfo" });
        set_pf(out.pawn_melee_radius,    { "m_meleeattackradius", "m_meleeradius", "meleeradius", "meleeattackradius" }, { "meleeattackradius", "meleeradius" });
        // Prefer m_BoneMappings / m_AttackableColliders (+0xA8, 16-bone hitbox list), NEVER m_ColliderList (+0xD0 ColliderInfo)!
        set_pf(out.pawn_collider_list,   { "m_avatarcolliderlist", "avatarcolliderlist", "m_bonemappings", "bonemappings", "m_attackablecolliders", "attackablecolliders", "m_attackcolliders", "m_allattackcolliders", "m_attackcolliderlist", "m_hitboxlist" }, { "bonemapping", "attackablecollider", "attackcollider", "hitboxlist" });
        set_pf(out.pawn_head_bone,       { "m_headbone", "headbone", "headtransform", "m_head", "m_headbonetransform" }, { "headbone" });
        set_pf(out.pawn_is_alive,        { "m_isalive", "isalive", "m_bisalive", "bisalive" }, { "isalive" });
        set_pf(out.pawn_is_bot,          { "m_isbot", "isbot", "m_isai", "isai", "m_isrobot" }, { "isbot", "isrobot" });
        set_pf(out.pawn_player_info,     { "m_playerinfo", "playerinfo", "m_pplayerinfo" }, { "playerinfo" });
        set_pf(out.pawn_mesh,            { "m_mesh", "mesh", "m_meshtransform", "meshtransform" }, { "meshtransform" });
        set_pf(out.pawn_spine_bone,      { "m_spinebone", "spinebone", "m_chestbone", "chestbone" }, { "spinebone" });
        set_pf(out.pawn_neck_bone,       { "m_neckbone", "neckbone" }, { "neckbone" });
        set_pf(out.pawn_hips_bone,       { "m_hipsbone", "hipsbone", "m_pelvisbone" }, { "hipsbone", "pelvisbone" });
        set_pf(out.pawn_left_ankle_bone, { "m_leftanklebone", "leftanklebone", "m_lanklebone" }, { "leftankle" });
        set_pf(out.pawn_right_ankle_bone,{ "m_rightanklebone", "rightanklebone", "m_ranklebone" }, { "rightankle" });
        if (const auto* f = FindFieldByNames(pfields, { "m_fireboundingcollider", "m_bounds", "bounds", "m_boundssize" }, { "firebounding", "bounds" })) {
            out.pawn_bounds_x = { static_cast<uint64_t>(f->offset),      true, out.pawn_bounds_x.desc, "TIMI_FIELD:" + f->name };
            out.pawn_bounds_y = { static_cast<uint64_t>(f->offset + 4),  true, out.pawn_bounds_y.desc, "TIMI_FIELD:" + f->name + "+4" };
            out.pawn_bounds_z = { static_cast<uint64_t>(f->offset + 8),  true, out.pawn_bounds_z.desc, "TIMI_FIELD:" + f->name + "+8" };
        }
        std::vector<uint64_t> missed_pawn_offs;
        if (!out.pawn_attackable_info.verified) missed_pawn_offs.push_back(codm::kPawnAttackableInfo);
        if (!out.pawn_melee_radius.verified)    missed_pawn_offs.push_back(codm::kPawnMeleeRadius);
        if (!out.pawn_collider_list.verified)   missed_pawn_offs.push_back(codm::kPawnColliderList);
        if (!out.pawn_bounds_x.verified)        missed_pawn_offs.push_back(codm::kPawnBoundsX);
        if (!out.pawn_head_bone.verified)       missed_pawn_offs.push_back(codm::kPawnHeadBone);
        if (!out.pawn_is_alive.verified)        missed_pawn_offs.push_back(codm::kPawnIsAlive);
        if (!out.pawn_is_bot.verified)          missed_pawn_offs.push_back(codm::kPawnIsBot);
        if (!out.pawn_player_info.verified)     missed_pawn_offs.push_back(codm::kPawnPlayerInfo);
        if (!out.pawn_mesh.verified)            missed_pawn_offs.push_back(codm::kPawnMesh);
        if (!out.pawn_spine_bone.verified)      missed_pawn_offs.push_back(codm::kPawnSpineBone);
        if (!out.pawn_neck_bone.verified)       missed_pawn_offs.push_back(codm::kPawnNeckBone);
        if (!out.pawn_hips_bone.verified)       missed_pawn_offs.push_back(codm::kPawnHipsBone);
        if (!out.pawn_left_ankle_bone.verified) missed_pawn_offs.push_back(codm::kPawnLeftAnkleBone);
        if (!out.pawn_right_ankle_bone.verified)missed_pawn_offs.push_back(codm::kPawnRightAnkleBone);
        if (!missed_pawn_offs.empty()) LogFieldSampleIfMissing("Pawn", pfields, missed_pawn_offs, log);
    }

    if (enemy_pawn_klass != 0 && enemy_pawn_klass != pawn_klass && lay.fields_off != 0 && !out.pawn_head_bone.verified) {
        std::string echain;
        auto efields = ReflectTimiFields(cli, tm, enemy_pawn_klass, lay, 16, &echain, &log);
        log.Printf("[CHAIN] EnemyPawn: %s (total=%zu fields)\n", echain.c_str(), efields.size());
    }

    if (pawn_klass != 0 && lay.methods_off != 0) {
        auto pm = ReflectTimiMethods(cli, tm, pawn_klass, unity_base, unity_span, lay, 16);
        log.Printf("[PAWN] Reflected %zu methods on Pawn chain\n", pm.size());
        if (const auto* m = FindMethodByNames(pm, { "getcurrentweapon", "get_currentweapon" }, { "currentweapon" })) {
            out.rva_pawn_cur_weapon = { m->rva, true, out.rva_pawn_cur_weapon.desc, "TIMI_METHOD:" + m->name };
        }
        if (const auto* m = FindMethodByNames(pm, { "set_aimrotation", "setaimrotation" }, { "set_aimrot" })) {
            out.rva_pawn_set_aim_rot = { m->rva, true, out.rva_pawn_set_aim_rot.desc, "TIMI_METHOD:" + m->name };
            uint32_t rot0 = 0;
            if (DecodeArm64AimRotStore(cli, unity_base, m->rva, rot0)) {
                out.pawn_aim_rot0 = { rot0,        true, out.pawn_aim_rot0.desc, "ARM64_DECODE:set_AimRotation" };
                out.pawn_aim_rot1 = { rot0 + 0x10, true, out.pawn_aim_rot1.desc, "ARM64_DECODE:rot0+0x10" };
                out.pawn_aim_rot2 = { rot0 + 0x20, true, out.pawn_aim_rot2.desc, "ARM64_DECODE:rot0+0x20" };
                out.pawn_aim_rot3 = { rot0 + 0x30, true, out.pawn_aim_rot3.desc, "ARM64_DECODE:rot0+0x30" };
            }
        }
        if (const auto* m = FindMethodByNames(pm, { "isaiming", "get_isaiming", "getisaiming" })) {
            out.rva_pawn_is_aiming = { m->rva, true, out.rva_pawn_is_aiming.desc, "TIMI_METHOD:" + m->name };
        }
        if (const auto* m = FindMethodByNames(pm, { "get_isfiring", "isfiring" }, { "isfiring" })) {
            out.rva_pawn_is_firing = { m->rva, true, out.rva_pawn_is_firing.desc, "TIMI_METHOD:" + m->name };
            uint64_t impl_rva = 0;
            if (DecodeArm64TailCallB(cli, unity_base, unity_span, m->rva, impl_rva)) {
                out.rva_weapon_firing_impl = { impl_rva, true, out.rva_weapon_firing_impl.desc, "ARM64_TAILCALL:get_IsFiring" };
            }
        }
        std::vector<uint64_t> missed_pm;
        if (!out.rva_pawn_cur_weapon.verified)  missed_pm.push_back(codm::kRvaPawnGetCurrentWeapon);
        if (!out.rva_pawn_set_aim_rot.verified) missed_pm.push_back(codm::kRvaPawnSetAimRotation);
        if (!out.rva_pawn_is_aiming.verified)   missed_pm.push_back(codm::kRvaPawnIsAiming);
        if (!out.rva_pawn_is_firing.verified)   missed_pm.push_back(codm::kRvaPawnGetIsFiring);
        if (!missed_pm.empty()) LogMethodSampleIfMissing("Pawn", pm, missed_pm, log);
    }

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

    // AttackableInfo reflection
    if (sample_pawn != 0 && lay.fields_off != 0) {
        uint64_t ainfo = 0;
        if (ReadPagedVal<uint64_t>(cli, sample_pawn + out.pawn_attackable_info.val, ainfo) && IsLikelyPtr(ainfo)) {
            uint64_t ak = 0;
            if (ReadPagedVal<uint64_t>(cli, Untag(ainfo), ak) && tm.IsInArena(Untag(ak))) {
                std::string achain;
                auto af = ReflectTimiFields(cli, tm, Untag(ak), lay, 8, &achain);
                log.Printf("[CHAIN] AttackableInfo: %s (total=%zu fields)\n", achain.c_str(), af.size());
                if (const auto* f = FindFieldByNames(af, { "m_health", "health", "m_curhealth", "curhealth", "hp" }, { "health" })) {
                    out.attack_health = { static_cast<uint64_t>(f->offset), true, out.attack_health.desc, "TIMI_FIELD:" + f->name };
                }
                if (const auto* f = FindFieldByNames(af, { "m_maxhealth", "maxhealth", "maxhp" }, { "maxhealth" })) {
                    out.attack_max_health = { static_cast<uint64_t>(f->offset), true, out.attack_max_health.desc, "TIMI_FIELD:" + f->name };
                }
                if (!out.attack_health.verified || !out.attack_max_health.verified) {
                    LogFieldSampleIfMissing("AttackableInfo", af, { codm::kAttackHealth, codm::kAttackMaxHealth }, log);
                }
            }
        }
    }

    // PlayerInfo reflection (fields + skill getters)
    uint64_t pinfo_klass = 0;
    if (sample_pawn != 0) {
        uint64_t pinfo = 0;
        if (ReadPagedVal<uint64_t>(cli, sample_pawn + out.pawn_player_info.val, pinfo) && IsLikelyPtr(pinfo)) {
            uint64_t pk = 0;
            if (ReadPagedVal<uint64_t>(cli, Untag(pinfo), pk) && tm.IsInArena(Untag(pk))) pinfo_klass = Untag(pk);
        }
    }
    if (pinfo_klass == 0) {
        auto it = classes_by_lower.find("playerinfo");
        if (it != classes_by_lower.end() && !it->second.empty()) pinfo_klass = it->second[0].klass;
    }
    if (pinfo_klass != 0 && lay.fields_off != 0) {
        std::string ichain;
        auto ifields = ReflectTimiFields(cli, tm, pinfo_klass, lay, 8, &ichain);
        log.Printf("[CHAIN] PlayerInfo: %s (total=%zu fields)\n", ichain.c_str(), ifields.size());

        auto set_if = [&](FieldVal& dst, const std::vector<std::string>& ex, const std::vector<std::string>& sub = {}) {
            if (const auto* f = FindFieldByNames(ifields, ex, sub)) {
                dst = { static_cast<uint64_t>(f->offset), true, dst.desc, "TIMI_FIELD:" + f->name };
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
            auto im = ReflectTimiMethods(cli, tm, pinfo_klass, unity_base, unity_span, lay, 8);
            log.Printf("[INFO] Reflected %zu methods on PlayerInfo chain\n", im.size());
            if (const auto* m = FindMethodByNames(im, { "getultskillid", "get_ultskillid" }, { "ultskillid" })) {
                out.rva_get_ult_skill = { m->rva, true, out.rva_get_ult_skill.desc, "TIMI_METHOD:" + m->name };
                if (!out.info_ult_skill_id.verified) {
                    uint32_t goff = 0;
                    if (DecodeArm64IntGetterOffset(cli, unity_base, unity_span, m->rva, goff))
                        out.info_ult_skill_id = { goff, true, out.info_ult_skill_id.desc, "ARM64_GETTER:" + m->name };
                }
            }
            if (const auto* m = FindMethodByNames(im, { "getchipultskillid", "get_chipultskillid" }, { "chipult" })) {
                out.rva_get_chip_ult_skill = { m->rva, true, out.rva_get_chip_ult_skill.desc, "TIMI_METHOD:" + m->name };
            }
            if (const auto* m = FindMethodByNames(im, { "getwildcardskillid", "get_wildcardskillid" }, { "wildcard" })) {
                out.rva_get_wildcard_skill = { m->rva, true, out.rva_get_wildcard_skill.desc, "TIMI_METHOD:" + m->name };
                if (!out.info_wildcard_skill_id.verified) {
                    uint32_t goff = 0;
                    if (DecodeArm64IntGetterOffset(cli, unity_base, unity_span, m->rva, goff))
                        out.info_wildcard_skill_id = { goff, true, out.info_wildcard_skill_id.desc, "ARM64_GETTER:" + m->name };
                }
            }
            if (const auto* m = FindMethodByNames(im, { "getsmallultskillid", "get_smallultskillid", "getsmallskillid" }, { "smallult", "smallskill" })) {
                out.rva_get_small_skill = { m->rva, true, out.rva_get_small_skill.desc, "TIMI_METHOD:" + m->name };
                if (!out.info_small_skill_id.verified) {
                    uint32_t goff = 0;
                    if (DecodeArm64IntGetterOffset(cli, unity_base, unity_span, m->rva, goff))
                        out.info_small_skill_id = { goff, true, out.info_small_skill_id.desc, "ARM64_GETTER:" + m->name };
                }
            }
            std::vector<uint64_t> missed_im;
            if (!out.rva_get_ult_skill.verified)      missed_im.push_back(codm::kRvaGetUltSkillId);
            if (!out.rva_get_chip_ult_skill.verified) missed_im.push_back(codm::kRvaGetChipUltSkillId);
            if (!out.rva_get_wildcard_skill.verified) missed_im.push_back(codm::kRvaGetWildCardSkillId);
            if (!out.rva_get_small_skill.verified)    missed_im.push_back(codm::kRvaGetSmallUltSkillId);
            if (!missed_im.empty()) LogMethodSampleIfMissing("PlayerInfo", im, missed_im, log);
        }
        std::vector<uint64_t> missed_info;
        if (!out.info_is_dead.verified) missed_info.push_back(codm::kInfoIsPlayerDead);
        if (!out.info_player_id.verified) missed_info.push_back(codm::kInfoPlayerId);
        if (!out.info_team_id.verified) missed_info.push_back(codm::kInfoTeamId);
        if (!out.info_nick_name.verified) missed_info.push_back(codm::kInfoNickName);
        if (!out.info_ladder_level.verified) missed_info.push_back(codm::kInfoLadderLevel);
        if (!out.info_ult_skill_id.verified) missed_info.push_back(codm::kInfoUltSkillId);
        if (!out.info_wildcard_skill_id.verified) missed_info.push_back(codm::kInfoWildCardSkillId);
        if (!out.info_small_skill_id.verified) missed_info.push_back(codm::kInfoSmallSkillId);
        if (!missed_info.empty()) LogFieldSampleIfMissing("PlayerInfo", ifields, missed_info, log);
    }

    // Collider list structural verification + AttackableCollider reflection (prefer EnemyPawn if LocalPawn lacks hitboxes!)
    if ((enemy_pawn_obj != 0 || sample_pawn != 0) && lay.fields_off != 0) {
        const uint64_t col_probe_pawns[2] = { enemy_pawn_obj, sample_pawn };

        // Build ordered candidate offsets: reflected field first, then baseline 0xA8, then all Pawn list-like fields!
        struct ColCand { uint64_t off; std::string name; };
        std::vector<ColCand> col_cands;
        std::unordered_set<uint64_t> seen_col_offs;
        auto push_cc = [&](uint64_t off, const std::string& nm) {
            if (off >= 0x40ULL && off <= 0x400ULL && (off & 7ULL) == 0ULL && seen_col_offs.insert(off).second) {
                col_cands.push_back(ColCand{ off, nm });
            }
        };
        if (out.pawn_collider_list.verified) push_cc(out.pawn_collider_list.val, out.pawn_collider_list.source);
        {
            std::string n_a8 = "BASELINE_0xA8";
            for (const auto& f : pawn_fields_saved) {
                if (!f.is_static && static_cast<uint64_t>(f.offset) == codm::kPawnColliderList) {
                    n_a8 = "TIMI_FIELD:" + f.name;
                    break;
                }
            }
            push_cc(codm::kPawnColliderList, n_a8);
        }
        for (const auto& f : pawn_fields_saved) {
            if (f.is_static || f.offset < 0x50 || f.offset > 0x300) continue;
            const std::string ln = ToLower(f.name);
            if (ln.find("bone") != std::string::npos || ln.find("collider") != std::string::npos ||
                ln.find("hitbox") != std::string::npos || ln.find("attack") != std::string::npos ||
                ln.find("hit") != std::string::npos) {
                push_cc(static_cast<uint64_t>(f.offset), "TIMI_FIELD:" + f.name);
            }
        }

        bool locked_hitbox_col = false;
        for (const auto& cc : col_cands) {
            if (locked_hitbox_col) break;
            for (uint64_t cpawn : col_probe_pawns) {
                if (!IsLikelyPtr(cpawn)) continue;
                uint64_t col_list = 0;
                if (!ReadPagedVal<uint64_t>(cli, cpawn + cc.off, col_list) || !IsLikelyPtr(col_list)) continue;
                uint64_t items = 0; int32_t cnt = 0;
                ReadPagedVal<uint64_t>(cli, Untag(col_list) + 0x10ULL, items);
                ReadPagedVal<int32_t>(cli, Untag(col_list) + 0x18ULL, cnt);
                items = Untag(items);
                if (!IsLikelyPtr(items) || cnt < 8 || cnt > 64) continue;
                uint64_t c0 = 0, ck = 0;
                if (!ReadPagedVal<uint64_t>(cli, items + 0x20ULL, c0) || !IsLikelyPtr(c0)) continue;
                if (!ReadPagedVal<uint64_t>(cli, Untag(c0), ck) || !tm.IsInArena(Untag(ck))) continue;

                std::string cchain;
                auto cf = ReflectTimiFields(cli, tm, Untag(ck), lay, 8, &cchain);
                if (cf.size() < 3U) continue; // skip 2-field ColliderInfo wrapper!

                const ReflectedField* fbox = FindFieldByNames(cf,
                    { "boxsize", "m_boxsize", "size", "m_size", "m_box", "box", "extents", "m_extents", "halfextents", "boxx", "m_boxx", "width", "m_width" },
                    { "boxsize", "extents", "size" });
                // Patch-proof AvatarCollider X / Y(+4) / Z(+8) triad check (verified on CODM 1.6.59!)
                if (!fbox) {
                    for (const auto& fx : cf) {
                        if (fx.is_static || ToLower(fx.name) != "x") continue;
                        bool has_y = false, has_z = false;
                        for (const auto& fo : cf) {
                            if (fo.is_static) continue;
                            const std::string ln = ToLower(fo.name);
                            if (ln == "y" && fo.offset == fx.offset + 4) has_y = true;
                            if (ln == "z" && fo.offset == fx.offset + 8) has_z = true;
                        }
                        if (has_y && has_z) { fbox = &fx; break; }
                    }
                }
                const ReflectedField* fhg = FindFieldByNames(cf,
                    { "hitgroup", "m_hitgroup", "bodypart", "m_bodypart", "hitboxtype", "m_hitboxtype", "parttype", "m_parttype", "damagetype", "m_damagetype" },
                    { "hitgroup", "bodypart", "hitboxtype", "parttype" });

                // Also accept exact verified offsets (+0x14 BoxSize, +0x20 HitGroup) if field names are custom!
                if (!fbox) {
                    for (const auto& f : cf) {
                        if (!f.is_static && static_cast<uint64_t>(f.offset) == codm::kColliderBoxX) { fbox = &f; break; }
                    }
                }
                if (!fhg) {
                    for (const auto& f : cf) {
                        if (!f.is_static && static_cast<uint64_t>(f.offset) == codm::kColliderHitGroup) { fhg = &f; break; }
                    }
                }

                out.pawn_collider_list = { cc.off, true, out.pawn_collider_list.desc, cc.name + "(n=" + std::to_string(cnt) + ")" };
                log.Printf("[CHAIN] Collider(@+0x%llx, count=%d): %s (total=%zu fields)\n",
                           static_cast<unsigned long long>(cc.off), cnt, cchain.c_str(), cf.size());
                if (fbox) {
                    out.collider_box_x = { static_cast<uint64_t>(fbox->offset),     true, out.collider_box_x.desc, "TIMI_FIELD:" + fbox->name };
                    out.collider_box_y = { static_cast<uint64_t>(fbox->offset + 4), true, out.collider_box_y.desc, "TIMI_FIELD:" + fbox->name + "+4" };
                    out.collider_box_z = { static_cast<uint64_t>(fbox->offset + 8), true, out.collider_box_z.desc, "TIMI_FIELD:" + fbox->name + "+8" };
                }
                if (fhg) {
                    out.collider_hit_group = { static_cast<uint64_t>(fhg->offset), true, out.collider_hit_group.desc, "TIMI_FIELD:" + fhg->name };
                }
                if (!out.collider_box_x.verified || !out.collider_hit_group.verified) {
                    size_t shown = 0;
                    for (const auto& f : cf) {
                        if (f.is_static) continue;
                        log.Printf("  [COL_FIELD] +0x%X -> %s::%s\n", f.offset, f.owner_name.c_str(), f.name.c_str());
                        if (++shown >= 20U) break;
                    }
                }
                locked_hitbox_col = true;
                break;
            }
        }
    }

    // Fast + Complete GetAssitAimSpeed Discovery:
    //   1) Exact local global-metadata.dat string lookup (< 5ms)
    //   2) Filtered klass_by_ptr reflection (fast — avoids scanning 17,000 unrelated UI classes!)
    //   3) Full TiMi Arena MethodInfo scan by exact name VA (< 60ms — finds it even without a .bss slot!)
    if (lay.methods_off != 0) {
        auto meta_hits = FindMetaStringVAs(tm, { "getassitaimspeed", "getassistaimspeed" });
        std::unordered_map<uint64_t, std::string> target_name_vas;
        for (const auto& mh : meta_hits) {
            const std::string lnm = ToLower(mh.second);
            if (lnm != "getassitaimspeed" && lnm != "getassistaimspeed") continue;
            log.Printf("[META_MATCH] 0x%llx -> \"%s\"\n",
                       static_cast<unsigned long long>(mh.first), mh.second.c_str());
            target_name_vas.emplace(mh.first, mh.second);
        }

        // Step 2: Filtered klass_by_ptr check
        for (const auto& kv : klass_by_ptr) {
            const std::string ln = ToLower(kv.second.name);
            if (ln.find("aim") == std::string::npos && ln.find("assit") == std::string::npos &&
                ln.find("assist") == std::string::npos && ln.find("weapon") == std::string::npos &&
                ln.find("pawn") == std::string::npos && ln.find("camera") == std::string::npos &&
                ln.find("shoot") == std::string::npos && ln.find("fire") == std::string::npos &&
                ln.find("gun") == std::string::npos && ln.find("player") == std::string::npos &&
                ln.find("control") == std::string::npos && ln.find("input") == std::string::npos) continue;
            auto ms = ReflectTimiMethods(cli, tm, kv.first, unity_base, unity_span, lay, 2);
            if (const auto* m = FindMethodByNames(ms, { "getassitaimspeed", "getassistaimspeed" })) {
                out.rva_get_assit_speed = { m->rva, true, out.rva_get_assit_speed.desc, "TIMI_METHOD:" + kv.second.name + "::" + m->name };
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

        // Step 3: Fast TiMi Arena MethodInfo scan by exact metadata string VA!
        if (!out.rva_get_assit_speed.verified && !target_name_vas.empty()) {
            uint64_t found_rva = 0;
            std::string owner_nm, meth_nm;
            if (FindMethodInTimiArenaByNameVAs(cli, tm, unity_base, unity_span, lay, target_name_vas,
                                               found_rva, owner_nm, meth_nm)) {
                out.rva_get_assit_speed = { found_rva, true, out.rva_get_assit_speed.desc, "ARENA_METHOD:" + owner_nm + "::" + meth_nm };
                uint64_t impl_rva = 0;
                if (DecodeArm64TailCallB(cli, unity_base, unity_span, found_rva, impl_rva)) {
                    out.rva_get_assit_impl = { impl_rva, true, out.rva_get_assit_impl.desc, "ARM64_TAILCALL:" + meth_nm };
                } else {
                    // Direct body (not a B thunk) — set impl to found_rva safely!
                    out.rva_get_assit_impl = { found_rva, true, out.rva_get_assit_impl.desc, "DIRECT_BODY:" + meth_nm };
                    LogArm64Prologue(cli, unity_base, "GetAssitAimSpeed", found_rva, log);
                }
                log.Printf("[AIM] Arena-Resolved %s::%s RVA=0x%llx -> Impl=0x%llx\n",
                           owner_nm.c_str(), meth_nm.c_str(),
                           static_cast<unsigned long long>(out.rva_get_assit_speed.val),
                           static_cast<unsigned long long>(out.rva_get_assit_impl.val));
            }
        }
    }

    // Diagnostic ARM64 prologue log if GetAssitAimSpeedImpl or WeaponIsFiringImpl had no tail-call B
    if (!out.rva_get_assit_impl.verified) {
        LogArm64Prologue(cli, unity_base, "GetAssitAimSpeed", out.rva_get_assit_speed.val, log);
    }
    if (!out.rva_weapon_firing_impl.verified) {
        LogArm64Prologue(cli, unity_base, "get_IsFiring", out.rva_pawn_is_firing.val, log);
    }

    // =========================================================================
    // PHASE 5: Native MainCamera VP Matrix Verification
    // =========================================================================
    byte_mem::Vec3 ref_local_pos{};
    bool has_ref_local = false;
    const uint64_t pos_pawn = (real_local_pawn_obj != 0) ? real_local_pawn_obj : local_pawn_obj;
    if (pos_pawn != 0) {
        uint64_t tr = 0;
        if (ReadPagedVal<uint64_t>(cli, pos_pawn + out.pawn_mesh.val, tr) && ReadLockedTransform(cli, tr, out, ref_local_pos)) {
            has_ref_local = true;
            if (!out.pawn_mesh.verified) { out.pawn_mesh.verified = true; out.pawn_mesh.source = "LIVE_TRANSFORM"; }
        } else if (ReadPagedVal<uint64_t>(cli, pos_pawn + out.pawn_head_bone.val, tr) && ReadLockedTransform(cli, tr, out, ref_local_pos)) {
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
        if (ReadPagedVal<uint64_t>(cli, unity_base + codm::kRvaNativeMainCameraSlot, def_cam) &&
            test_cam_slot(def_cam, vpo, cerr)) {
            out.rva_native_main_cam = { codm::kRvaNativeMainCameraSlot, true, out.rva_native_main_cam.desc, "LIVE_VP_DEFAULT" };
            out.native_cam_vp_off   = { vpo, true, out.native_cam_vp_off.desc, "LIVE_VP_DEFAULT" };
            log.Printf("[CAM] Verified NativeMainCamera slot=0x%llx vp=+0x%X (dist_to_local=%.2fm)\n",
                       static_cast<unsigned long long>(out.rva_native_main_cam.val), vpo, cerr);
        }
    }

    if (!out.rva_native_main_cam.verified && has_ref_local) {
        std::vector<RawCand> cam_cands;
        std::unordered_set<uint64_t> seen_cam_ptrs;
        cam_cands.reserve(4096);
        for (const auto& rc : cam_heap_cands) {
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
    log.Printf("\n[SUMMARY] Live-Verified: %d / %d offsets | CORE_VERIFIED=%d | zram_fault_reads=%zu\n",
               ok_cnt, tot_cnt, core_ok ? 1 : 0, g_vm_readv_hits);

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
