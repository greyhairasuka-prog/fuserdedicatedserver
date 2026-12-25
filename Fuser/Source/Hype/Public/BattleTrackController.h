// /Script/Hype.BattleTrackController: the game state component holding each deck's power.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "HypeBattleTypes.h"
#include "BattleTrackController.generated.h"

UCLASS()
class HYPE_API UBattleTrackController : public UActorComponent
{
    GENERATED_BODY()

public:
    UBattleTrackController(const FObjectInitializer& ObjectInitializer);

    virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

    UPROPERTY(Transient, ReplicatedUsing=OnRep_DeckPowerLevels)
    FDeckPowerLevels _deckPowerLevels;

    UFUNCTION() void OnRep_DeckPowerLevels() {}
};
