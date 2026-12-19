#pragma once
#include <cstdint>

// BYTE Engineering — Arena Breakout Global (com.proximabeta.mf.uamo)
// Verified live via ab_probe v1.1 on Global 1.0.516.516 (arm64-v8a, libUE4.so)
// Mode: 100% READ-ONLY (Zero Memory Writes, Zero .text Patches)

namespace ab {

inline constexpr const char* kTargetPackage = "com.proximabeta.mf.uamo";
inline constexpr const char* kTargetModule  = "libUE4.so";

// -------------------------------------------------------------------------
// Locked Static RVAs inside REAL libUE4.so (.bss vault, -w-p bypassed via byte_mem.ko)
// -------------------------------------------------------------------------
inline constexpr uint64_t kRvaFNamePoolCurBlock   = 0x10E233C0ULL; // Entries.CurrentBlock (u32) + Cursor (u32)
inline constexpr uint64_t kRvaFNamePoolBlocks     = 0x10E233C8ULL; // Entries.Blocks[0] (PLAINTEXT, hdr=2B, len=hdr>>6, stride=2)
inline constexpr uint64_t kRvaGUObjectArrayObjs   = 0x10E43330ULL; // TUObjectArray::Objects (ChunkSz=65536, ItemStride=24)
inline constexpr uint64_t kRvaGWorld              = 0x1108BCB8ULL; // UWorld*

// FNamePool decoding parameters (verified plaintext in ab_probe_2.txt)
inline constexpr uint32_t kFNameHeaderBytes       = 2U;
inline constexpr uint32_t kFNameLenShift          = 6U;
inline constexpr uint32_t kFNameStride            = 2U;

// GUObjectArray parameters (verified in ab_probe_2.txt)
inline constexpr uint32_t kUObjectChunkSize       = 65536U;
inline constexpr uint32_t kUObjectItemStride      = 24U;

// -------------------------------------------------------------------------
// Standard UE4 UObject Header (verified on World/Level/Actor/Controller)
// -------------------------------------------------------------------------
inline constexpr uint64_t kUObjectClassPrivate    = 0x010ULL;
inline constexpr uint64_t kUObjectNamePrivate     = 0x018ULL; // FName ComparisonIndex (u32)
inline constexpr uint64_t kUObjectOuterPrivate    = 0x020ULL;

// -------------------------------------------------------------------------
// World / Level / GameInstance / Controller / Camera (verified live)
// -------------------------------------------------------------------------
inline constexpr uint64_t kWorldPersistentLevel   = 0x030ULL; // ULevel*
inline constexpr uint64_t kWorldGameState         = 0x120ULL; // AGameStateBase*
inline constexpr uint64_t kWorldOwningGameInst    = 0x180ULL; // UGameInstance*

inline constexpr uint64_t kLevelActorsArray       = 0x098ULL; // TArray<AActor*> { Data, Count, Max }

inline constexpr uint64_t kGameInstLocalPlayers   = 0x038ULL; // TArray<ULocalPlayer*>
inline constexpr uint64_t kLocalPlayerController  = 0x030ULL; // APlayerController*

inline constexpr uint64_t kControllerAckPawn      = 0x330ULL; // APawn* (AcknowledgedPawn)
inline constexpr uint64_t kControllerCamManager   = 0x398ULL; // APlayerCameraManager*

// PlayerCameraManager::CameraCachePrivate.POV (FMinimalViewInfo { Loc[3], Rot[3], FOV })
inline constexpr uint64_t kCamMgrPovPrimary       = 0x1ED0ULL;
inline constexpr uint64_t kCamMgrPovFallback      = 0x1100ULL;
inline constexpr uint64_t kPovLocationOff         = 0x000ULL; // FVector (3x float, cm)
inline constexpr uint64_t kPovRotationOff         = 0x00CULL; // FRotator (Pitch, Yaw, Roll deg)
inline constexpr uint64_t kPovFovOff              = 0x018ULL; // float (horizontal FOV deg)

// -------------------------------------------------------------------------
// Actor / SceneComponent / Character (verified live)
// -------------------------------------------------------------------------
inline constexpr uint64_t kActorRootComponent     = 0x158ULL; // USceneComponent* (CollisionCylinder)
inline constexpr uint64_t kSceneRelLocation       = 0x154ULL; // FVector (X, Y, Z cm; auto-verified at runtime)
inline constexpr uint64_t kSceneRelRotation       = 0x160ULL; // FRotator (Pitch, Yaw, Roll)
inline constexpr uint64_t kCharacterMesh          = 0x370ULL; // USkeletalMeshComponent* (CharacterMesh0)

} // namespace ab
