#pragma once
#include <cstdint>

namespace codm {
inline constexpr uint64_t kRvaMatchGameTypeInfoSlot = 0xE9D4480ULL;
inline constexpr uint64_t kIl2CppStaticFieldsOff    = 0x78ULL;
inline constexpr uint64_t kMatchGameStaticOff       = 0x8ULL;

inline constexpr uint64_t kRvaLocalPawnTypeInfoSlot = 0xE9D6370ULL;
inline constexpr uint64_t kLocalPawnCtrlFieldOff    = 0x70ULL;

inline constexpr uint64_t kRvaNativeMainCameraSlot  = 0xF7FAF70ULL;
inline constexpr uint64_t kNativeCamVpMatrixOff     = 0x0C0ULL;

inline constexpr uint32_t kTransformAccessOff       = 0x38U;
inline constexpr uint32_t kTransformMatricesOff     = 0x08U;
inline constexpr uint32_t kTransformIndicesOff      = 0x10U;
inline constexpr uint32_t kTransformMatrixStride    = 48U;

inline constexpr uint64_t kBaseGameEnemyPawns       = 0x178ULL;
inline constexpr uint64_t kBaseGameAllVehicles      = 0x1A0ULL;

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
inline constexpr uint64_t kPawnMesh                 = 0x630ULL;

inline constexpr uint64_t kPawnSpineBone            = 0x1E18ULL;
inline constexpr uint64_t kPawnNeckBone             = 0x1E20ULL;
inline constexpr uint64_t kPawnHipsBone             = 0x1E28ULL;
inline constexpr uint64_t kPawnLeftAnkleBone        = 0x1E30ULL;
inline constexpr uint64_t kPawnRightAnkleBone       = 0x1E38ULL;

inline constexpr uint64_t kAttackHealth             = 0x34ULL;
inline constexpr uint64_t kAttackMaxHealth          = 0x38ULL;

inline constexpr uint64_t kInfoIsPlayerDead         = 0x108ULL;
inline constexpr uint64_t kInfoPlayerId             = 0x110ULL;
inline constexpr uint64_t kInfoTeamId               = 0x120ULL;
inline constexpr uint64_t kInfoNickName             = 0x170ULL;
inline constexpr uint64_t kInfoLadderLevel          = 0x1C4ULL;
inline constexpr uint64_t kInfoUltSkillId           = 0x230ULL;
inline constexpr uint64_t kInfoWildCardSkillId      = 0x234ULL;
inline constexpr uint64_t kInfoSmallSkillId         = 0x280ULL;

// Verified PlayerInfo skill getter RVAs (decoded read-only at runtime)
inline constexpr uint64_t kRvaGetUltSkillId         = 0xA0B712CULL;
inline constexpr uint64_t kRvaGetChipUltSkillId     = 0xA0B72D4ULL;
inline constexpr uint64_t kRvaGetWildCardSkillId    = 0xA0B72DCULL;
inline constexpr uint64_t kRvaGetSmallUltSkillId    = 0xA0B9A18ULL;

// Verified Pawn aim rotation quaternions extracted directly from set_AimRotation (0x5386048) dump!
inline constexpr uint32_t kPawnAimRot0              = 0x388U; // set_AimRotation primary store (x,y,z,w)
inline constexpr uint32_t kPawnAimRot1              = 0x398U; // neighbor quaternion #1
inline constexpr uint32_t kPawnAimRot2              = 0x3A8U; // neighbor quaternion #2
inline constexpr uint32_t kPawnAimRot3              = 0x3B8U; // neighbor quaternion #3

// Verified Pawn aim/weapon/assist RVAs (for runtime decode + native Aim Assist data probe)
inline constexpr uint64_t kRvaPawnGetCurrentWeapon  = 0x535BE4CULL;
inline constexpr uint64_t kRvaPawnSetAimRotation    = 0x5386048ULL;
inline constexpr uint64_t kRvaPawnIsAiming          = 0x536BAE0ULL;
inline constexpr uint64_t kRvaPawnGetIsFiring       = 0x5379778ULL;
inline constexpr uint64_t kRvaGetAssitAimSpeed      = 0x66BD7F0ULL;
inline constexpr uint64_t kRvaGetAssitAimSpeedImpl  = 0x66BD7F0ULL; // Direct function body on 1.6.59 (verified prologue)
inline constexpr uint64_t kRvaWeaponIsFiringImpl    = 0x5473DC8ULL; // Tail-call target of get_IsFiring

inline constexpr uint64_t kColliderBoxX             = 0x14ULL;
inline constexpr uint64_t kColliderBoxY             = 0x18ULL;
inline constexpr uint64_t kColliderBoxZ             = 0x1CULL;
inline constexpr uint64_t kColliderHitGroup         = 0x20ULL;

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
