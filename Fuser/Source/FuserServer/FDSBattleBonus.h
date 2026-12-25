// Battle bonus requests and pickup drops: what each disc is (FDSBattleCels.txt, made from the game's Meta assets) and
// the request slates FUSER's UBattleBonusMgr offers.

#pragma once

#include "CoreMinimal.h"
#include "HypeBattleTypes.h"

namespace FDSBattleBonus
{
    // Reads the disc table now, so a missing one shows at startup. Returns how many discs are known.
    int32 Load();

    // Whether a disc satisfies a request (FUN_1405894c0: instrument, any of the song's genres, or its decade).
    bool Matches(const FBattleCelFilter& Filter, FName Cel);
    // Whether the tick is on one of the disc's pickup points in its loop.
    bool IsPickup(FName Cel, int32 Tick, int32 WindowTicks);
    // A new set of requests: one of BattleBonusSchedules, filled by BattleBonusWeights(Beginner).
    TArray<FBattleCelFilter> RollSlate(bool bBeginner);
}
