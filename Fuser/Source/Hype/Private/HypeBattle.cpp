#include "BattleMultiplayerGameplayState.h"
#include "BattlePlayerState.h"
#include "BattleBonusMgr.h"
#include "BattleTrackController.h"
#include "CelData.h"
#include "CelSongSet.h"
#include "InstrumentCelData.h"
#include "HypeGameStateMultiplayerBattle.h"
#include "HypePlayerState.h"
#include "HypeServerAuthority.h"
#include "RequestMgr.h"
#include "Net/UnrealNetwork.h"

UBattleMultiplayerGameplayState::UBattleMultiplayerGameplayState(const FObjectInitializer& ObjectInitializer) : Super(ObjectInitializer)
{
}

void UBattleMultiplayerGameplayState::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
    Super::GetLifetimeReplicatedProps(OutLifetimeProps);
    DOREPLIFETIME(UBattleMultiplayerGameplayState, _waitingForPlayersState);
}

UBattleBonusMgr::UBattleBonusMgr(const FObjectInitializer& ObjectInitializer) : Super(ObjectInitializer)
{
    SetIsReplicatedByDefault(true);
}

void UBattleBonusMgr::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
    Super::GetLifetimeReplicatedProps(OutLifetimeProps);
    DOREPLIFETIME(UBattleBonusMgr, BattleBonusSlates);
    DOREPLIFETIME(UBattleBonusMgr, _measureOfNextBonusSlate);
}

UBattleTrackController::UBattleTrackController(const FObjectInitializer& ObjectInitializer) : Super(ObjectInitializer)
{
    SetIsReplicatedByDefault(true);
}

void UBattleTrackController::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
    Super::GetLifetimeReplicatedProps(OutLifetimeProps);
    DOREPLIFETIME(UBattleTrackController, _deckPowerLevels);
}

void UBattlePlayerState::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
    Super::GetLifetimeReplicatedProps(OutLifetimeProps);
    DOREPLIFETIME(UBattlePlayerState, _battleBonusesCompleted);
    DOREPLIFETIME(UBattlePlayerState, _hitPoints);
    DOREPLIFETIME(UBattlePlayerState, _battleLabel);
    DOREPLIFETIME(UBattlePlayerState, _superDropMeterProgress);
    DOREPLIFETIME(UBattlePlayerState, _battleNumDiscs);
    DOREPLIFETIME(UBattlePlayerState, _battleMatchmakingRating);
    DOREPLIFETIME(UBattlePlayerState, _battleMatchesPlayed);
    DOREPLIFETIME(UBattlePlayerState, _battleMatchesWon);
    DOREPLIFETIME(UBattlePlayerState, _battleMatchesLost);
    DOREPLIFETIME(UBattlePlayerState, _battleShowQuitAsConcede);
}

void UBattlePlayerState::_ServerDeploySuperDrop_Implementation(EBattlePlayerLabel battlePlayerLabel)
{
    AHypePlayerState* Player = Cast<AHypePlayerState>(GetOwner());
    if (IHypeServerAuthority* Authority = Player ? IHypeServerAuthority::Get(Player) : nullptr)
    {
        Authority->OnBattleDeploySuperDrop(Player);
    }
}
bool UBattlePlayerState::_ServerDeploySuperDrop_Validate(EBattlePlayerLabel battlePlayerLabel) { return true; }

// FUSER's debug cheats: accepted so a client cannot be disconnected by one, never acted on.
void UBattlePlayerState::CHEAT_ServerKillPlayer_Implementation(EBattlePlayerLabel battlePlayerLabel) {}
bool UBattlePlayerState::CHEAT_ServerKillPlayer_Validate(EBattlePlayerLabel battlePlayerLabel) { return true; }
void UBattlePlayerState::CHEAT_ServerSuperDropMeterFill_Implementation(EBattlePlayerLabel battlePlayerLabel) {}
bool UBattlePlayerState::CHEAT_ServerSuperDropMeterFill_Validate(EBattlePlayerLabel battlePlayerLabel) { return true; }

AHypeGameStateMultiplayerBattle::AHypeGameStateMultiplayerBattle(const FObjectInitializer& ObjectInitializer) : Super(ObjectInitializer)
{
    MultiplayerGameplayState = CreateDefaultSubobject<UBattleMultiplayerGameplayState>(TEXT("BattleMultiplayerGameplayState"));
    RequestMgr = CreateDefaultSubobject<URequestMgr>(TEXT("RequestMgr"));
    BattleTrackController = CreateDefaultSubobject<UBattleTrackController>(TEXT("BattleTrackController"));
    // FDS_BATTLE_REQUESTS=0 leaves the bonus requests out (pickup power stays): for telling join problems apart.
    if (FPlatformMisc::GetEnvironmentVariable(TEXT("FDS_BATTLE_REQUESTS")) != TEXT("0"))
    {
        BattleBonusMgr = CreateDefaultSubobject<UBattleBonusMgr>(TEXT("BattleBonusMgr"));
    }
}
