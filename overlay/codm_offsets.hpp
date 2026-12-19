#pragma once
#include <cstdint>

// BYTE Engineering — Locked CODM Garena ARM64 Offsets (Verified Live on Redmi Turbo 3)
namespace codm {
    // 1-IOCTL MatchGame chain: *(libunity + 0xe9d4480) -> +0x0 -> +0x78 -> +0x8
    constexpr uint64_t kRvaMatchGameTypeInfoSlot = 0xE9D4480ULL;
    constexpr uint64_t kIl2CppStaticFieldsOff    = 0x78ULL;
    constexpr uint64_t kMatchGameStaticOff       = 0x8ULL;

    // 1-IOCTL LocalPawn chain: *(libunity + 0xe9d6370) -> +0x0 -> +0x78 -> +0x0 -> +0x70
    constexpr uint64_t kRvaLocalPawnTypeInfoSlot = 0xE9D6370ULL;
    constexpr uint64_t kLocalPawnCtrlFieldOff    = 0x70ULL;

    // Native Unity Camera* global cache & locked COL-major 4x4 View-Projection matrix
    constexpr uint64_t kRvaNativeMainCameraSlot  = 0xF7FAF70ULL;
    constexpr uint64_t kNativeCamVpMatrixOff     = 0x0C0ULL;

    // Locked Unity Native Transform hierarchy layout
    constexpr uint64_t kManagedTrCachedPtrOff    = 0x10ULL;
    constexpr uint64_t kNativeTrAccessOff        = 0x38ULL;
    constexpr uint64_t kTrMatricesOff            = 0x08ULL;
    constexpr uint64_t kTrIndicesOff             = 0x10ULL;
    constexpr uint64_t kTrMatrixStride           = 48ULL;

    // BaseGame pawn lists
    constexpr uint64_t kBaseGameAllPawns         = 0x160ULL;
    constexpr uint64_t kBaseGameEnemyPawns       = 0x178ULL;

    // Pawn fields
    constexpr uint64_t kPawnAttackableInfo       = 0x78ULL;
    constexpr uint64_t kPawnColliderList         = 0xA8ULL;
    constexpr uint64_t kPawnHeadBone             = 0x310ULL;
    constexpr uint64_t kPawnIsAlive              = 0x550ULL;
    constexpr uint64_t kPawnIsBot                = 0x5C1ULL;
    constexpr uint64_t kPawnPlayerInfo           = 0x5C8ULL;

    // Sub-object fields
    constexpr uint64_t kAttackHealth             = 0x34ULL;
    constexpr uint64_t kAttackMaxHealth          = 0x38ULL;
    constexpr uint64_t kInfoTeamId               = 0x120ULL;
    constexpr uint64_t kInfoNickName             = 0x170ULL;

    // Collider entry fields (Pawn + 0xA8 -> List<AttackableCollider>)
    constexpr uint64_t kColliderBoxX             = 0x14ULL; // 3 consecutive floats: X, Y, Z (+0x14..+0x1F)
    constexpr uint64_t kColliderHitGroup         = 0x20ULL; // uint16_t: 1 or 2 = Head, else Body
}
