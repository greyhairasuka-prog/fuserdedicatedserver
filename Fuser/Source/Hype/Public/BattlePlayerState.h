// /Script/Hype.BattlePlayerState: the per-player Battle component, created by the server on each PlayerState (as
// DJPlayerState is). Replicated member order is FUSER's.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "HypeBattleTypes.h"
#include "HypeEnums.h"
#include "BattlePlayerState.generated.h"

UCLASS()
class HYPE_API UBattlePlayerState : public UActorComponent
{
    GENERATED_BODY()

public:
    virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

    UPROPERTY(Transient, ReplicatedUsing=OnRep_BattleBonusesCompleted)
    TArray<FBattleBonusCompletionId> _battleBonusesCompleted;

    UPROPERTY(Transient, ReplicatedUsing=OnRep_HitPoints)
    int32 _hitPoints = 0;

    UPROPERTY(Transient, ReplicatedUsing=OnRep_BattleLabel)
    EBattlePlayerLabel _battleLabel = EBattlePlayerLabel::None;

    UPROPERTY(Transient, ReplicatedUsing=OnRep_SuperDropMeterProgress)
    float _superDropMeterProgress = 0.0f;

    UPROPERTY(Transient, ReplicatedUsing=OnRep_BattleNumDiscs)
    int32 _battleNumDiscs = 0;

    UPROPERTY(Transient, ReplicatedUsing=OnRep_BattleMatchmakingRating)
    int32 _battleMatchmakingRating = 0;

    UPROPERTY(Transient, ReplicatedUsing=OnRep_BattleMatchesPlayed)
    int32 _battleMatchesPlayed = 0;

    UPROPERTY(Transient, ReplicatedUsing=OnRep_BattleMatchesWon)
    int32 _battleMatchesWon = 0;

    UPROPERTY(Transient, ReplicatedUsing=OnRep_BattleMatchesLost)
    int32 _battleMatchesLost = 0;

    UPROPERTY(Transient, ReplicatedUsing=OnRep_BattleShowQuitAsConcede)
    bool _battleShowQuitAsConcede = false;

    UFUNCTION(Server, Reliable, WithValidation)
    void _ServerDeploySuperDrop(EBattlePlayerLabel battlePlayerLabel);

    UFUNCTION(Server, Reliable, WithValidation)
    void CHEAT_ServerKillPlayer(EBattlePlayerLabel battlePlayerLabel);

    UFUNCTION(Server, Reliable, WithValidation)
    void CHEAT_ServerSuperDropMeterFill(EBattlePlayerLabel battlePlayerLabel);

    UFUNCTION() void OnRep_BattleBonusesCompleted() {}
    UFUNCTION() void OnRep_HitPoints() {}
    UFUNCTION() void OnRep_BattleLabel() {}
    UFUNCTION() void OnRep_SuperDropMeterProgress() {}
    UFUNCTION() void OnRep_BattleNumDiscs() {}
    UFUNCTION() void OnRep_BattleMatchmakingRating() {}
    UFUNCTION() void OnRep_BattleMatchesPlayed() {}
    UFUNCTION() void OnRep_BattleMatchesWon() {}
    UFUNCTION() void OnRep_BattleMatchesLost() {}
    UFUNCTION() void OnRep_BattleShowQuitAsConcede() {}
};
