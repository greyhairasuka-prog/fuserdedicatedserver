// /Script/Hype.HypeGameStateMultiplayerBattle (parent /Script/Hype.HypeGameStateVenue). Only the subobjects the
// server replicates are declared; the client creates its others (game flow, tricks, bonuses) itself.

#pragma once

#include "CoreMinimal.h"
#include "HypeGameStateVenue.h"
#include "HypeGameStateMultiplayerBattle.generated.h"

class UBattleMultiplayerGameplayState;
class UBattleTrackController;
class UBattleBonusMgr;
class URequestMgr;

UCLASS()
class HYPE_API AHypeGameStateMultiplayerBattle : public AHypeGameStateVenue
{
    GENERATED_BODY()

public:
    AHypeGameStateMultiplayerBattle(const FObjectInitializer& ObjectInitializer);

    // default subobject "BattleMultiplayerGameplayState"
    UPROPERTY(VisibleAnywhere)
    UBattleMultiplayerGameplayState* MultiplayerGameplayState;

    // default subobject "RequestMgr"
    UPROPERTY(VisibleAnywhere)
    URequestMgr* RequestMgr;

    // default subobject "BattleTrackController"
    UPROPERTY(VisibleAnywhere)
    UBattleTrackController* BattleTrackController;

    // default subobject "BattleBonusMgr"
    UPROPERTY(VisibleAnywhere)
    UBattleBonusMgr* BattleBonusMgr;
};
