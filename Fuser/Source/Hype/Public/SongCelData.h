// /Script/Hype.SongCelData: a disc of a song. Its name is part of the bonus request's replicated type: the game compares
// that and leaves the server when it differs.

#pragma once

#include "CoreMinimal.h"
#include "CelData.h"
#include "SongCelData.generated.h"

UCLASS()
class HYPE_API USongCelData : public UCelData
{
    GENERATED_BODY()

public:
    USongCelData(const FObjectInitializer& ObjectInitializer) : Super(ObjectInitializer) {}
};
