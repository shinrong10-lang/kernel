#pragma once
#include <cstdint>

// =========================================================================
// BYTE Engineering — Arena Breakout Global Auto-Generated Offsets Header
// Package      : com.proximabeta.mf.uamo (libUE4.so)
// Game Version : 1.0.516.516 (versionCode=516)
// Map Verified : SelfTest_v1.1
// Generated At : 2026-12-20 04:41:49 UTC (100% Read-Only Auto-Updater v1.6)
// Drop directly into: overlay/ab_offsets.hpp
// =========================================================================

namespace ab {

inline constexpr const char* kTargetPackage = "com.proximabeta.mf.uamo";
inline constexpr const char* kTargetModule  = "libUE4.so";
inline constexpr const char* kGameVersion   = "1.0.516.516";

// Static RVAs inside REAL libUE4.so (.bss vault)
inline constexpr uint64_t kRvaFNamePoolCurBlock    = 0x10E233C0ULL; // [FALLBACK] FNamePool Entries.CurrentBlock
inline constexpr uint64_t kRvaFNamePoolBlocks      = 0x10E233C8ULL; // [FALLBACK] FNamePool Entries.Blocks[0]
inline constexpr uint64_t kRvaGUObjectArrayObjs    = 0x10E43330ULL; // [FALLBACK] TUObjectArray::Objects
inline constexpr uint64_t kRvaGWorld               = 0x1108BCB8ULL; // [FALLBACK] UWorld*

// FNamePool & GUObjectArray decoding parameters
inline constexpr uint32_t kFNameHeaderBytes        = 2U;
inline constexpr uint32_t kFNameLenShift           = 6U;
inline constexpr uint32_t kFNameStride             = 2U;
inline constexpr uint8_t  kFNameXorKey             = 0x00U;
inline constexpr uint32_t kUObjectChunkSize        = 65536U;
inline constexpr uint32_t kUObjectItemStride       = 24U;

// UObject Header
inline constexpr uint64_t kUObjectClassPrivate     = 0x00000010ULL; // [VERIFIED LIVE] UObject::ClassPrivate
inline constexpr uint64_t kUObjectNamePrivate      = 0x00000018ULL; // [VERIFIED LIVE] UObject::NamePrivate
inline constexpr uint64_t kUObjectOuterPrivate     = 0x00000020ULL; // [VERIFIED LIVE] UObject::OuterPrivate

// World / Level / GameInstance / Controller / Camera
inline constexpr uint64_t kWorldPersistentLevel    = 0x00000030ULL; // [FALLBACK] UWorld::PersistentLevel
inline constexpr uint64_t kWorldLevels             = 0x00000138ULL; // [FALLBACK] UWorld::Levels (TArray<ULevel*>)
inline constexpr uint64_t kWorldGameState          = 0x00000120ULL; // [FALLBACK] UWorld::GameState
inline constexpr uint64_t kWorldOwningGameInst     = 0x00000180ULL; // [FALLBACK] UWorld::OwningGameInstance
inline constexpr uint64_t kLevelActorsArray        = 0x00000098ULL; // [FALLBACK] ULevel::Actors (TArray<AActor*>)
inline constexpr uint64_t kGameInstLocalPlayers    = 0x00000038ULL; // [FALLBACK] UGameInstance::LocalPlayers
inline constexpr uint64_t kLocalPlayerController   = 0x00000030ULL; // [FALLBACK] ULocalPlayer::PlayerController
inline constexpr uint64_t kControllerAckPawn       = 0x00000330ULL; // [FALLBACK] APlayerController::AcknowledgedPawn
inline constexpr uint64_t kControllerCamManager    = 0x00000398ULL; // [FALLBACK] APlayerController::PlayerCameraManager
inline constexpr uint64_t kCamMgrPovPrimary        = 0x00001ED0ULL; // [FALLBACK] PlayerCameraManager::CameraCachePrivate.POV
inline constexpr uint64_t kCamMgrPovFallback       = 0x00001100ULL; // [FALLBACK] PlayerCameraManager secondary POV
inline constexpr uint64_t kPovLocationOff          = 0x00000000ULL; // [VERIFIED LIVE] FMinimalViewInfo::Location
inline constexpr uint64_t kPovRotationOff          = 0x0000000CULL; // [VERIFIED LIVE] FMinimalViewInfo::Rotation
inline constexpr uint64_t kPovFovOff               = 0x00000018ULL; // [FALLBACK] FMinimalViewInfo::FOV

// Actor / SceneComponent / Character
inline constexpr uint64_t kActorOwner              = 0x00000120ULL; // [FALLBACK] AActor::Owner
inline constexpr uint64_t kActorRootComponent      = 0x00000158ULL; // [FALLBACK] AActor::RootComponent
inline constexpr uint64_t kSceneAttachParent       = 0x00000120ULL; // [FALLBACK] USceneComponent::AttachParent
inline constexpr uint64_t kSceneRelLocation        = 0x00000154ULL; // [FALLBACK] USceneComponent::RelativeLocation
inline constexpr uint64_t kSceneRelRotation        = 0x00000160ULL; // [FALLBACK] USceneComponent::RelativeRotation
inline constexpr uint64_t kCharacterMesh           = 0x00000370ULL; // [FALLBACK] ACharacter::Mesh

// GameState / PlayerState / SGPlayerState / SGAICharacter / Corpse
inline constexpr uint64_t kGameStatePlayerArray    = 0x00000318ULL; // [FALLBACK] AGameStateBase::PlayerArray
inline constexpr uint64_t kPlayerStateBotFlags     = 0x0000030AULL; // [FALLBACK] APlayerState::bIsABot byte
inline constexpr uint8_t  kPlayerStateBotMask      = 0x08U;
inline constexpr uint64_t kPlayerStatePawn         = 0x00000360ULL; // [FALLBACK] APlayerState::PawnPrivate
inline constexpr uint64_t kPlayerStateName         = 0x00000440ULL; // [FALLBACK] APlayerState::PlayerNamePrivate
inline constexpr uint64_t kSGPSCharacter           = 0x000005E0ULL; // [FALLBACK] SGPlayerState::SGCharacter
inline constexpr uint64_t kSGPSTeamIndex           = 0x00000620ULL; // [FALLBACK] SGPlayerState::TeamIndex
inline constexpr uint64_t kSGPSZonePlayerName      = 0x00000720ULL; // [FALLBACK] SGPlayerState::ZonePlayerName
inline constexpr uint64_t kSGPSDeathType           = 0x00000B50ULL; // [FALLBACK] SGPlayerState::DeathType
inline constexpr uint64_t kSGPSDummyNetItems       = 0x00000D70ULL; // [FALLBACK] SGPlayerState::SyncDummyNetItems
inline constexpr uint64_t kSGPSDummyInvMgr         = 0x00000E98ULL; // [FALLBACK] SGPlayerState::ClientDummyInventoryMgr
inline constexpr uint64_t kSGPSDummyNetCorpses     = 0x00000EB0ULL; // [FALLBACK] SGPlayerState::SyncDummyNetCorpses
inline constexpr uint64_t kSGPSDummyCorpseMgr      = 0x00000FD8ULL; // [FALLBACK] SGPlayerState::ClientDummyCorpseMgr
inline constexpr uint64_t kSGAISquadType           = 0x00002098ULL; // [FALLBACK] SGAICharacter::AISquadType
inline constexpr uint64_t kSGAITeamIndex           = 0x00002074ULL; // [FALLBACK] SGAICharacter::AITeamIndex
inline constexpr uint64_t kSGAIActive              = 0x000021D0ULL; // [FALLBACK] SGAICharacter::bActive
inline constexpr uint64_t kSGAISafeKeeper          = 0x000021E8ULL; // [FALLBACK] SGAICharacter::IsSafeKeeper
inline constexpr uint64_t kSGAIName                = 0x00002250ULL; // [FALLBACK] SGAICharacter::AIName
inline constexpr uint64_t kCorpseReadyForLoot      = 0x00000140ULL; // [FALLBACK] SGCharacterBeUsedCorpseComponent::bIsReadyForLoot
inline constexpr uint64_t kSGCharCorpseComp        = 0x000025F8ULL; // [FALLBACK] BP_UamAICharacter_C::BeUsedCorpseComponent
inline constexpr uint64_t kSGCharIsDead            = 0x00000000ULL; // [FALLBACK] SGCharacter::bIsDead / bDead (auto-reflected)
inline constexpr uint8_t  kSGCharIsDeadMask        = 0xFFU;

// Live Skeleton Offsets (USkeletalMeshComponent)
inline constexpr uint64_t kMeshSkeletalMesh        = 0x000006D0ULL; // [FALLBACK] USkinnedMeshComponent::SkeletalMesh
inline constexpr uint64_t kMeshComponentToWorld    = 0x00000000ULL; // [FALLBACK] USceneComponent::ComponentToWorld (FTransform)
inline constexpr uint64_t kMeshBoneArray           = 0x00000700ULL; // [FALLBACK] USkinnedMeshComponent::BoneArray (TArray<FTransform>)

} // namespace ab
