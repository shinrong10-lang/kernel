#pragma once
#include <cstdint>

namespace codm {
// Verified on Redmi Turbo 3 (HyperOS / Android 14-15 GKI 6.1) via byte_mem.ko v3.2

// 1-ioctl MatchGame chain:
// *(libunity + 0xE9D4480) -> +0x0 -> +0x78 -> +0x8
inline constexpr uint64_t kRvaMatchGameTypeInfoSlot = 0xE9D4480ULL;
inline constexpr uint64_t kIl2CppStaticFieldsOff    = 0x78ULL;
inline constexpr uint64_t kMatchGameStaticOff       = 0x8ULL;

// 1-ioctl LocalPawn chain:
// *(libunity + 0xE9D6370) -> +0x0 -> +0x78 -> +0x0 -> +0x70
inline constexpr uint64_t kRvaLocalPawnTypeInfoSlot = 0xE9D6370ULL;
inline constexpr uint64_t kLocalPawnCtrlFieldOff    = 0x70ULL;

// Native Unity Camera* global slot + locked COL-major VP matrix offset
inline constexpr uint64_t kRvaNativeMainCameraSlot  = 0xF7FAF70ULL;
inline constexpr uint64_t kNativeCamVpMatrixOff     = 0x0C0ULL;

// Locked Unity native Transform layout
inline constexpr uint32_t kTransformAccessOff       = 0x38U;
inline constexpr uint32_t kTransformMatricesOff     = 0x08U;
inline constexpr uint32_t kTransformIndicesOff      = 0x10U;
inline constexpr uint32_t kTransformMatrixStride    = 48U;

// BaseGame pawn lists
inline constexpr uint64_t kBaseGameAllPawns         = 0x160ULL;
inline constexpr uint64_t kBaseGameEnemyPawns       = 0x178ULL;

// Pawn fields
inline constexpr uint64_t kPawnAttackableInfo       = 0x78ULL;
inline constexpr uint64_t kPawnMeleeRadius          = 0x90ULL;
inline constexpr uint64_t kPawnColliderList         = 0xA8ULL;
inline constexpr uint64_t kPawnBoundsX              = 0xB4ULL;
inline constexpr uint64_t kPawnBoundsY              = 0xB8ULL;
inline constexpr uint64_t kPawnBoundsZ              = 0xBCULL;

inline constexpr uint64_t kPawnHeadBone             = 0x310ULL;
inline constexpr uint64_t kPawnIsAlive              = 0x550ULL;
inline constexpr uint64_t kPawnIsBot                = 0x5C1ULL;
inline constexpr uint64_t kPawnPlayerInfo           = 0x5C8ULL;

// AttackableInfo & PlayerInfo fields
inline constexpr uint64_t kAttackHealth             = 0x34ULL;
inline constexpr uint64_t kAttackMaxHealth          = 0x38ULL;
inline constexpr uint64_t kInfoTeamId               = 0x120ULL;
inline constexpr uint64_t kInfoNickName             = 0x170ULL;

// ColliderList element (Pawn + 0xA8 -> List<AttackableCollider>)
inline constexpr uint64_t kColliderBoxX             = 0x14ULL;
inline constexpr uint64_t kColliderBoxY             = 0x18ULL;
inline constexpr uint64_t kColliderBoxZ             = 0x1CULL;
inline constexpr uint64_t kColliderHitGroup         = 0x20ULL;
} // namespace codm
