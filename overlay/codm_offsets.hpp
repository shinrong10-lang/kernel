#pragma once
#include <cstdint>

namespace codm {
// Verified live on Redmi Turbo 3 (HyperOS / Android 14-15 GKI 6.1) + jni/Hacks/StructGame/Defines.h

// 1-ioctl MatchGame chain: *(libunity + 0xE9D4480) -> +0x0 -> +0x78 -> +0x8
inline constexpr uint64_t kRvaMatchGameTypeInfoSlot = 0xE9D4480ULL;
inline constexpr uint64_t kIl2CppStaticFieldsOff    = 0x78ULL;
inline constexpr uint64_t kMatchGameStaticOff       = 0x8ULL;

// 1-ioctl LocalPawn chain: *(libunity + 0xE9D6370) -> +0x0 -> +0x78 -> +0x0 -> +0x70
inline constexpr uint64_t kRvaLocalPawnTypeInfoSlot = 0xE9D6370ULL;
inline constexpr uint64_t kLocalPawnCtrlFieldOff    = 0x70ULL;

// Native Unity Camera* global slot + locked COL-major 4x4 VP matrix offset
inline constexpr uint64_t kRvaNativeMainCameraSlot  = 0xF7FAF70ULL;
inline constexpr uint64_t kNativeCamVpMatrixOff     = 0x0C0ULL;

// Locked Unity native Transform layout
inline constexpr uint32_t kTransformAccessOff       = 0x38U;
inline constexpr uint32_t kTransformMatricesOff     = 0x08U;
inline constexpr uint32_t kTransformIndicesOff      = 0x10U;
inline constexpr uint32_t kTransformMatrixStride    = 48U;

// BaseGame pawn list (strict EnemyPawns — matches DrawESP.h, never boxes yourself/teammates)
inline constexpr uint64_t kBaseGameEnemyPawns       = 0x178ULL;

// Pawn core fields (Defines.h)
inline constexpr uint64_t kPawnAttackableInfo       = 0x78ULL;
inline constexpr uint64_t kPawnMeleeRadius          = 0x90ULL;
inline constexpr uint64_t kPawnColliderList         = 0xA8ULL;  // m_BoneMappings / AttackableColliders
inline constexpr uint64_t kPawnBoundsX              = 0xB4ULL;
inline constexpr uint64_t kPawnBoundsY              = 0xB8ULL;
inline constexpr uint64_t kPawnBoundsZ              = 0xBCULL;

inline constexpr uint64_t kPawnHeadBone             = 0x310ULL;
inline constexpr uint64_t kPawnIsAlive              = 0x550ULL;
inline constexpr uint64_t kPawnIsBot                = 0x5C1ULL;
inline constexpr uint64_t kPawnPlayerInfo           = 0x5C8ULL;
inline constexpr uint64_t kPawnMesh                 = 0x630ULL; // Root feet Transform

// Direct PlayerPawn Skeleton bones (Defines.h)
inline constexpr uint64_t kPawnSpineBone            = 0x1E18ULL;
inline constexpr uint64_t kPawnNeckBone             = 0x1E20ULL;
inline constexpr uint64_t kPawnHipsBone             = 0x1E28ULL;
inline constexpr uint64_t kPawnLeftAnkleBone        = 0x1E30ULL;
inline constexpr uint64_t kPawnRightAnkleBone       = 0x1E38ULL;

// AttackableInfo & PlayerInfo fields (Defines.h)
inline constexpr uint64_t kAttackHealth             = 0x34ULL;
inline constexpr uint64_t kAttackMaxHealth          = 0x38ULL;
inline constexpr uint64_t kInfoIsPlayerDead         = 0x108ULL;
inline constexpr uint64_t kInfoPlayerId             = 0x110ULL;
inline constexpr uint64_t kInfoTeamId               = 0x120ULL;
inline constexpr uint64_t kInfoNickName             = 0x170ULL;

// AttackableCollider fields (Pawn + 0xA8 -> List<AttackableCollider>)
inline constexpr uint64_t kColliderBoxX             = 0x14ULL;
inline constexpr uint64_t kColliderBoxY             = 0x18ULL;
inline constexpr uint64_t kColliderBoxZ             = 0x1CULL;
inline constexpr uint64_t kColliderHitGroup         = 0x20ULL;

// Full 16-Bone AttackableColliders Layout (DrawESP.h EspBoneMap)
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
} // namespace bone_map
} // namespace codm
