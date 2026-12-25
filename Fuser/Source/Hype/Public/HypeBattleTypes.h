// /Script/Hype Battle types. Names, types and member order are FUSER's (EGS v1.4.2 reflection data): replication
// depends on them.

#pragma once

#include "CoreMinimal.h"
#include "HypeEnums.h"
#include "HypeBattleTypes.generated.h"

UENUM()
enum class EBattleWaitingForPlayersState : uint8
{
    WaitingForBothPlayers = 0,
    WaitingForPlayer = 1,
    PlayerLeft = 2,
    DownloadingDLC = 3,
    WaitingForPlayerReadyUp = 4,
    Ready = 5
};

USTRUCT()
struct FDeckPowerLevel
{
    GENERATED_BODY()

    UPROPERTY()
    int32 TotalPowerValue = 0;

    UPROPERTY()
    int32 TickOfDrop = 0;

    UPROPERTY()
    int32 TickOfTimingReward = -1;

    UPROPERTY()
    TArray<int32> BonusPowers;

    UPROPERTY()
    int32 DropTimingPower = 0;

    UPROPERTY()
    int32 SuperDropPower = 0;

    UPROPERTY()
    int32 StalenessPenaltyPower = 0;
};

USTRUCT()
struct FDeckPowerLevels
{
    GENERATED_BODY()

    UPROPERTY()
    FDeckPowerLevel PowerLevels[8];
};

USTRUCT()
struct FBattleBonusCompletionId
{
    GENERATED_BODY()

    UPROPERTY()
    int32 TickOfSlateStart = -1;

    UPROPERTY()
    int32 IndexOfBonus = -1;
};

UENUM()
enum class EInstrument : uint8
{
    None = 0,
    Guitar = 1,
    Bass = 2,
    Drums = 3,
    Vocal = 4,
    Synth = 5,
    Sampler = 6,
    Horns = 7,
    Strings = 8,
    FemaleVocals = 9,
    MaleVocals = 10,
    BassGuitar = 11,
    AcousticGuitar = 12,
    ElectricGuitar = 13,
    AcousticDrums = 14,
    ElectricDrums = 15,
    SteelDrums = 16,
    Piano = 17,
    Organ = 18,
    Saxophone = 19,
    Trumpet = 20,
    Didgeridoo = 21,
    Fiddle = 22,
    Violin = 23,
    Dogs = 24,
    kNumInstrument = 25
};

UENUM()
enum class ECelType : uint8
{
    Beat = 0,
    Bass = 1,
    Loop = 2,
    Lead = 3,
    Num = 4
};

UENUM()
enum class ECelFilterType : uint8
{
    CelsOfLoopType = 0,
    CelsOfInstrumentType = 1,
    CelsOfGenre = 2,
    CelsOfYear = 3,
    CustomInstrumentCels = 4,
    SpecificSongs = 5,
    SpecificCels = 6
};

// /Script/Hype.CelFilter (size 0x38)
USTRUCT()
struct FCelFilter
{
    GENERATED_BODY()

    UPROPERTY()
    ECelFilterType FilterTo = ECelFilterType::CelsOfLoopType;

    UPROPERTY()
    ECelType LoopType = ECelType::Num;

    UPROPERTY()
    EInstrument Instrument = EInstrument::None;

    UPROPERTY()
    EGenre Genre = EGenre::None;

    UPROPERTY()
    EYearRange YearRange = EYearRange::None;

    UPROPERTY()
    bool UseCustomInstruments = false;

    UPROPERTY()
    TArray<class UInstrumentCelData*> InstrumentCels;

    UPROPERTY()
    TArray<class UCelSongSet*> Songs;

    UPROPERTY()
    TArray<class USongCelData*> Cels;
};

// /Script/Hype.BattleCelFilter (size 0x40): a bonus request
USTRUCT()
struct FBattleCelFilter : public FCelFilter
{
    GENERATED_BODY()

    UPROPERTY()
    int32 PowerReward = 0;
};

// /Script/Hype.BattleBonusSlate: the requests on offer from TickOfSlateStart
USTRUCT()
struct FBattleBonusSlate
{
    GENERATED_BODY()

    UPROPERTY()
    TArray<FBattleCelFilter> BattleBonusFilters;

    UPROPERTY()
    int32 TickOfSlateStart = -1;
};
