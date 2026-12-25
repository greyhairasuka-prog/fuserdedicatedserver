// /Script/Hype.BattleMultiplayerGameplayState (parent /Script/Hype.MultiplayerGameplayState)

#pragma once

#include "CoreMinimal.h"
#include "MultiplayerGameplayState.h"
#include "HypeBattleTypes.h"
#include "BattleMultiplayerGameplayState.generated.h"

UCLASS()
class HYPE_API UBattleMultiplayerGameplayState : public UMultiplayerGameplayState
{
    GENERATED_BODY()

public:
    UBattleMultiplayerGameplayState(const FObjectInitializer& ObjectInitializer);

    virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

    UPROPERTY(Transient, ReplicatedUsing=_OnRep_BattleWaitingForPlayersStateChanged)
    EBattleWaitingForPlayersState _waitingForPlayersState = EBattleWaitingForPlayersState::WaitingForBothPlayers;

    UFUNCTION() void _OnRep_BattleWaitingForPlayersStateChanged() {}
};
