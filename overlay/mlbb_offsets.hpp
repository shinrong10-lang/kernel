#pragma once
#include <cstdint>

// ============================================================================
// MLBB Global (64-bit ARM64) External Kernel Offset Definitions
// Target Process: com.mobile.legends:UnityKillsMe (fallback: com.mobile.legends)
// Modules: liblogic.so, libcsharp.so, libunity.so
// Stage 2.1 Offset Table (Read-Only in PvP; Bot-Match-Only BotTools Offsets from jni/MLBB_Offsets.h)
// ============================================================================

namespace mlbb {

enum class WildType : int32_t {
    UNKNOWN   = -1,
    OTHER     = 0,
    SISHEN    = 1,  // Orange / Red Buff
    ZHUMO     = 2,  // Purple / Blue Buff
    SHENGUI   = 3,  // Turtle
    LINGZHU   = 4,  // Lord
    MONEYBOX  = 5,  // Gold Crab
    XUEBAO    = 6,
    WALK      = 7,
    TIMENODE1 = 8,
    TIMENODE2 = 9,
    QIGUAN    = 10
};

namespace Il2Cpp {
    // Verified by ARM64 disassembly of liblogic.so
    inline constexpr uint64_t kClassNameOff        = 0x10ULL;      // const char* name
    inline constexpr uint64_t kClassNamespaceOff   = 0x18ULL;      // const char* namespaze
    inline constexpr uint64_t kStaticFieldsDefault = 0xA8ULL;      // LDR X22, [X8, #0xA8]
    inline constexpr uint64_t kRvaSplitMetaTable   = 0x1A974C0ULL; // *(liblogic + 0x1A974C0) -> split slot array
    inline constexpr uint64_t kRvaAssembliesVec    = 0x1784208ULL; // *(liblogic + 0x1784208) -> std::vector<Il2CppAssembly*>*
    inline constexpr uint64_t kSplitSlotStride     = 0xC0ULL;      // 192 bytes per slot (0..7)
    inline constexpr uint64_t kSplitTableNegOff    = 0x80ULL;      // LDUR X23, [slot_ptr, #-0x80] -> Il2CppClass**
    inline constexpr uint64_t kImageTypeStartOff   = 0x18ULL;      // uint32_t (bits 24..26 = slot, bits 0..23 = local start)
    inline constexpr uint64_t kImageTypeCountOff   = 0x1CULL;      // uint32_t class count in image
}

namespace UnityObj {
    inline constexpr uint64_t kCachedPtr           = 0x10ULL; // Native C++ Object* (UnityEngine.Object.m_CachedPtr)
}

namespace MonoList {
    inline constexpr uint64_t kItems               = 0x10ULL;
    inline constexpr uint64_t kSize                = 0x18ULL;
    inline constexpr uint64_t kArrayFirstElement   = 0x20ULL;
}

namespace MonoString {
    inline constexpr uint64_t kLength              = 0x10ULL;
    inline constexpr uint64_t kFirstChar           = 0x14ULL;
}

namespace BattleManager {
    inline constexpr uint64_t kStaticInstance      = 0x00ULL;
    inline constexpr uint64_t kLocalPlayerShow     = 0x48ULL;
    inline constexpr uint64_t kLocalShowPlayers    = 0x50ULL;
    inline constexpr uint64_t kDicPlayerShow       = 0x60ULL;
    inline constexpr uint64_t kDicMonsterShow      = 0x68ULL;
    inline constexpr uint64_t kShowPlayers         = 0x70ULL;
    inline constexpr uint64_t kShowMonsters        = 0x78ULL;
    inline constexpr uint64_t kCampAFountain       = 0x90ULL;
    inline constexpr uint64_t kCampBFountain       = 0x98ULL;
}

namespace LogicBattleManager {
    inline constexpr uint64_t kStaticInstance      = 0x38ULL;
    inline constexpr uint64_t kCampAPlayerList     = 0xA0ULL;
    inline constexpr uint64_t kCampBPlayerList     = 0xA8ULL;
    inline constexpr uint64_t kRealPlayerCount     = 0x19CULL;
    inline constexpr uint64_t kRealSelfPlayer      = 0x1A0ULL;
}

namespace ShowBattleCamera {
    inline constexpr uint64_t kStaticInstance      = 0x00ULL;
    inline constexpr uint64_t kStaticFOV           = 0x8CULL;
    inline constexpr uint64_t kStaticCameraDepth   = 0xA4ULL;
}

namespace UIBattleMgr {
    inline constexpr uint64_t kBridge              = 0x10ULL;
}

namespace BattleBridge {
    inline constexpr uint64_t kUiJoyStick          = 0x38ULL;
    inline constexpr uint64_t kUiKeySkill          = 0x40ULL;
    inline constexpr uint64_t kUiMiniMap           = 0x48ULL;
}

namespace UIKeySkill {
    inline constexpr uint64_t kKeySkillAtk         = 0x300ULL;
}

namespace ShowEntity {
    inline constexpr uint64_t kIsSoldier           = 0x60ULL;
    inline constexpr uint64_t kIsBuilding          = 0x61ULL;
    inline constexpr uint64_t kIsTower             = 0x62ULL;
    inline constexpr uint64_t kIsCatapult          = 0x63ULL;
    inline constexpr uint64_t kIsWildMonster       = 0x64ULL;
    inline constexpr uint64_t kIsPlayer            = 0x8BULL;
    inline constexpr uint64_t kIsPlayerSummons     = 0x8CULL;
    inline constexpr uint64_t kIsBoss              = 0x8EULL;
    inline constexpr uint64_t kIsSmallBoss         = 0x8FULL;
    inline constexpr uint64_t kIsSummons           = 0x91ULL;
    inline constexpr uint64_t kIsMainTower         = 0x96ULL;
    inline constexpr uint64_t kIsMonster           = 0x97ULL;
    inline constexpr uint64_t kDeath               = 0xCDULL;
    inline constexpr uint64_t kEntityCampType      = 0xD8ULL;
    inline constexpr uint64_t kSkillComp           = 0xF0ULL;
    inline constexpr uint64_t kShowCoolDownComp    = 0x108ULL;
    inline constexpr uint64_t kOwnSkillComp        = 0x118ULL;
    inline constexpr uint64_t kDontBeAtk           = 0x18EULL;
    inline constexpr uint64_t kGuid                = 0x198ULL;
    inline constexpr uint64_t kID                  = 0x19CULL;
    inline constexpr uint64_t kLevel               = 0x1A0ULL;
    inline constexpr uint64_t kHp                  = 0x1B4ULL;
    inline constexpr uint64_t kHpMax               = 0x1B8ULL;
    inline constexpr uint64_t kEnergyPoint         = 0x208ULL;
    inline constexpr uint64_t kEnergyPointMax      = 0x20CULL;
    inline constexpr uint64_t kMoveSpeed           = 0x238ULL;
    inline constexpr uint64_t kCachePosition       = 0x29CULL;
    inline constexpr uint64_t kUnityCachePosition  = 0x2A8ULL;
    inline constexpr uint64_t kMoveDir             = 0x2DCULL;
    inline constexpr uint64_t kFaceDir             = 0x2E8ULL;
    inline constexpr uint64_t kEntityObjPos        = 0x318ULL;
    inline constexpr uint64_t kCanSight            = 0x35AULL;
    inline constexpr uint64_t kFogSight            = 0x373ULL;
    inline constexpr uint64_t kOwner               = 0x428ULL;
    inline constexpr uint64_t kRendererVisible     = 0x55CULL;
}

namespace ShowPlayer {
    inline constexpr uint64_t kConfig              = 0x900ULL;
    inline constexpr uint64_t kOriginHeroId        = 0x908ULL;
    inline constexpr uint64_t kHeroName            = 0x928ULL;
    inline constexpr uint64_t kSummonSkillId       = 0x9BCULL;
    inline constexpr uint64_t kKillNum             = 0xA48ULL;
    inline constexpr uint64_t kDeadNum             = 0xA50ULL;
}

namespace ShowMonster {
    inline constexpr uint64_t kConfig              = 0x8F0ULL;
    inline constexpr uint64_t kMonsterType         = 0x900ULL;
}

namespace ShowWildMonster {
    inline constexpr uint64_t kWildType            = 0x938ULL;
    inline constexpr uint64_t kShowBlood           = 0x961ULL;
    inline constexpr uint64_t kShowMap             = 0x962ULL;
}

namespace MonsterConfig {
    inline constexpr uint64_t kID                  = 0x14ULL;
    inline constexpr uint64_t kMonsterName         = 0x20ULL;
    inline constexpr uint64_t kType                = 0x38ULL;
    inline constexpr uint64_t kIsPerformance       = 0x138ULL;
}

namespace AttrKind {
    inline constexpr int32_t  kPhyThrough          = 12;
    inline constexpr int32_t  kMagThrough          = 13;
    inline constexpr int32_t  kPhyAtt              = 102;
    inline constexpr int32_t  kMagAtt              = 103;
    inline constexpr int32_t  kAttSpeed            = 104;
    inline constexpr int32_t  kMovSpeed            = 105;
}

namespace AttrIndex {
    inline constexpr int32_t  kBase                = 0;
    inline constexpr int32_t  kAdd                 = 2;
}

namespace LogicFighter {
    inline constexpr uint64_t kAttrComp            = 0x510ULL;
    inline constexpr uint64_t kSkillComp           = 0x518ULL;
    inline constexpr uint64_t kCantBeHurt          = 0x760ULL;
}

namespace LogicSkillComp {
    inline constexpr uint64_t kCoolDownComp        = 0xD8ULL;
}

namespace LogicPlayer {
    inline constexpr uint64_t kIsRobotPlayer       = 0xC8AULL;
    inline constexpr uint64_t kHuntDamageCache     = 0xCC0ULL;
    inline constexpr uint64_t kSynFightData        = 0xCF0ULL;
    inline constexpr uint64_t kPlayerData          = 0xD90ULL;
    inline constexpr uint64_t kHuntSkill           = 0xDF9ULL;
}

namespace PlayerData {
    inline constexpr uint64_t kGold                = 0x60ULL;
}

namespace FightPlayerData {
    inline constexpr uint64_t kIsRobotPlayer       = 0x12CULL;
    inline constexpr uint64_t kWarmBattleAIRobot   = 0x1B8ULL;
    inline constexpr uint64_t kFakeRole            = 0x1F8ULL;
}

namespace VirtualButton {
    inline constexpr uint64_t kSkillUseType        = 0x40ULL;
    inline constexpr uint64_t kSkillData           = 0x48ULL;
    inline constexpr uint64_t kOwnerPlayer         = 0x190ULL;
}

namespace KeySkillExtraShowValue {
    inline constexpr uint64_t kKillValueLabel      = 0x1F0ULL;
    inline constexpr uint64_t kLastKillValue       = 0x1FCULL;
}

namespace UILabel {
    inline constexpr uint64_t kText                = 0x210ULL;
}

} // namespace mlbb
