// /Script/Hype.BattleBonusMgr: the game state component holding the bonus requests.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "HypeBattleTypes.h"
#include "BattleBonusMgr.generated.h"

UCLASS()
class HYPE_API UBattleBonusMgr : public UActorComponent
{
    GENERATED_BODY()

public:
    UBattleBonusMgr(const FObjectInitializer& ObjectInitializer);

    virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

    UPROPERTY(Transient, ReplicatedUsing=OnRep_BattleBonusSlates)
    TArray<FBattleBonusSlate> BattleBonusSlates;

    UPROPERTY(Transient, ReplicatedUsing=OnRep_MeasureOfNextBonusSlate)
    int32 _measureOfNextBonusSlate = 0;

    UFUNCTION() void OnRep_BattleBonusSlates() {}
    UFUNCTION() void OnRep_MeasureOfNextBonusSlate() {}
};
