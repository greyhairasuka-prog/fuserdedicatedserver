#include "FDSBattleBonus.h"

#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "FuserServer.h"

namespace
{
    struct FCel
    {
        EInstrument Instrument = EInstrument::None;
        TArray<EGenre> Genres;
        EYearRange YearRange = EYearRange::None;
        int32 LoopTicks = 0;
        TArray<int32> Pickups;
    };

    const TCHAR* const InstrumentNames[] = {TEXT("None"), TEXT("Guitar"), TEXT("Bass"), TEXT("Drums"), TEXT("Vocal"), TEXT("Synth"), TEXT("Sampler"), TEXT("Horns"), TEXT("Strings")};
    const TCHAR* const GenreNames[] = {TEXT("None"), TEXT("Classical"), TEXT("Country"), TEXT("Dance"), TEXT("HipHop"), TEXT("LatinAndCaribbean"), TEXT("Pop"), TEXT("RnB"), TEXT("Rock")};

    template <int32 N>
    int32 IndexOfName(const TCHAR* const (&Names)[N], const FString& Name)
    {
        for (int32 i = 0; i < N; ++i)
        {
            if (Name == Names[i])
            {
                return i;
            }
        }
        return 0;
    }

    const TMap<FName, FCel>& Cels()
    {
        static TMap<FName, FCel> Table;
        static bool bLoaded = false;
        if (bLoaded)
        {
            return Table;
        }
        bLoaded = true;
        TArray<FString> Lines;
        const FString Path = FPaths::ProjectConfigDir() / TEXT("FDSBattleCels.txt");
        FFileHelper::LoadFileToStringArray(Lines, *Path);
        for (const FString& Line : Lines)
        {
            TArray<FString> Field;
            if (Line.StartsWith(TEXT("#")) || Line.ParseIntoArray(Field, TEXT("|"), false) < 7)
            {
                continue;
            }
            FCel Cel;
            Cel.Instrument = static_cast<EInstrument>(IndexOfName(InstrumentNames, Field[2]));
            TArray<FString> Parts;
            Field[3].ParseIntoArray(Parts, TEXT(","));
            for (const FString& Genre : Parts)
            {
                Cel.Genres.Add(static_cast<EGenre>(IndexOfName(GenreNames, Genre)));
            }
            const int32 Year = FCString::Atoi(*Field[4]);
            if (Year >= 1900)
            {
                Cel.YearRange = static_cast<EYearRange>(FMath::Min(static_cast<int32>(EYearRange::Decade1900) + (Year - 1900) / 10, static_cast<int32>(EYearRange::Decade2020)));
            }
            Cel.LoopTicks = FMath::RoundToInt(FCString::Atoi(*Field[5]) / 1920.0f) * 1920; // whole bars
            Field[6].ParseIntoArray(Parts, TEXT(","));
            for (const FString& Beat : Parts)
            {
                Cel.Pickups.Add(FMath::RoundToInt(FCString::Atof(*Beat) * 480.0f));
            }
            Table.Add(FName(*Field[0]), MoveTemp(Cel));
        }
        UE_LOG(LogFDS, Display, TEXT("FDS: battle: %d discs known from %s"), Table.Num(), *Path);
        return Table;
    }

    struct FWeight
    {
        ECelFilterType Type;
        int32 Value;
        float Normal;
        float Beginner; // 0: not offered while a player is a beginner
    };

    template <class T> constexpr FWeight Instrument(T V, float N, float B) { return {ECelFilterType::CelsOfInstrumentType, static_cast<int32>(V), N, B}; }
    template <class T> constexpr FWeight Genre(T V, float N, float B) { return {ECelFilterType::CelsOfGenre, static_cast<int32>(V), N, B}; }
    template <class T> constexpr FWeight Decade(T V, float N, float B) { return {ECelFilterType::CelsOfYear, static_cast<int32>(V), N, B}; }

    // DefaultGame.ini BattleBonusWeights and BattleBonusWeightsBeginner.
    const FWeight Weights[] = {
        Instrument(EInstrument::Guitar, 0.12f, 0.12f), Instrument(EInstrument::Drums, 0.12f, 0.12f),
        Instrument(EInstrument::Vocal, 0.12f, 0.12f), Instrument(EInstrument::Synth, 0.12f, 0.12f),
        Instrument(EInstrument::Sampler, 0.07f, 0.0f), Instrument(EInstrument::Horns, 0.02f, 0.0f),
        Instrument(EInstrument::Strings, 0.01f, 0.0f),
        Genre(EGenre::Country, 0.04f, 0.0f), Genre(EGenre::Dance, 0.15f, 0.15f), Genre(EGenre::HipHop, 0.15f, 0.15f),
        Genre(EGenre::LatinAndCaribbean, 0.05f, 0.0f), Genre(EGenre::Pop, 0.15f, 0.15f), Genre(EGenre::RnB, 0.05f, 0.0f),
        Genre(EGenre::Rock, 0.11f, 0.11f),
        Decade(EYearRange::Decade1970, 0.04f, 0.0f), Decade(EYearRange::Decade1980, 0.08f, 0.0f),
        Decade(EYearRange::Decade1990, 0.10f, 0.10f), Decade(EYearRange::Decade2000, 0.12f, 0.12f),
        Decade(EYearRange::Decade2010, 0.12f, 0.12f), Decade(EYearRange::Decade2020, 0.10f, 0.0f),
    };
}

int32 FDSBattleBonus::Load()
{
    return Cels().Num();
}

bool FDSBattleBonus::Matches(const FBattleCelFilter& Filter, FName Name)
{
    const FCel* Cel = Cels().Find(Name);
    if (!Cel)
    {
        return false;
    }
    switch (Filter.FilterTo)
    {
    case ECelFilterType::CelsOfInstrumentType:
        return Filter.Instrument != EInstrument::None && Cel->Instrument == Filter.Instrument;
    case ECelFilterType::CelsOfGenre:
        return Filter.Genre != EGenre::None && Cel->Genres.Contains(Filter.Genre);
    case ECelFilterType::CelsOfYear:
        return Filter.YearRange != EYearRange::None && Cel->YearRange == Filter.YearRange;
    default:
        return false;
    }
}

bool FDSBattleBonus::IsPickup(FName Name, int32 Tick, int32 WindowTicks)
{
    const FCel* Cel = Cels().Find(Name);
    if (!Cel || Tick <= 0 || Cel->LoopTicks <= 0)
    {
        return false;
    }
    const int32 Position = Tick % Cel->LoopTicks;
    for (const int32 Pickup : Cel->Pickups)
    {
        const int32 Away = FMath::Abs(Position - Pickup);
        if (FMath::Min(Away, Cel->LoopTicks - Away) <= WindowTicks)
        {
            return true;
        }
    }
    return false;
}

TArray<FBattleCelFilter> FDSBattleBonus::RollSlate(bool bBeginner)
{
    // BattleBonusSchedules: one request of 5, two of 4, or three of 3.
    const int32 Schedule = FMath::RandHelper(7);
    const int32 Count = Schedule < 3 ? 1 : Schedule < 5 ? 2 : 3;
    const int32 Reward = Count == 1 ? 5 : Count == 2 ? 4 : 3;
    TArray<FBattleCelFilter> Slate;
    TSet<int32> Used;
    while (Slate.Num() < Count)
    {
        float Total = 0.0f;
        for (int32 i = 0; i < UE_ARRAY_COUNT(Weights); ++i)
        {
            Total += Used.Contains(i) ? 0.0f : bBeginner ? Weights[i].Beginner : Weights[i].Normal;
        }
        float Pick = FMath::FRand() * Total;
        int32 Chosen = 0;
        for (int32 i = 0; i < UE_ARRAY_COUNT(Weights); ++i)
        {
            const float Weight = Used.Contains(i) ? 0.0f : bBeginner ? Weights[i].Beginner : Weights[i].Normal;
            if (Weight > 0.0f)
            {
                Chosen = i;
                Pick -= Weight;
                if (Pick <= 0.0f)
                {
                    break;
                }
            }
        }
        Used.Add(Chosen);
        const FWeight& W = Weights[Chosen];
        FBattleCelFilter Filter;
        Filter.FilterTo = W.Type;
        Filter.PowerReward = Reward;
        if (W.Type == ECelFilterType::CelsOfInstrumentType)
        {
            Filter.Instrument = static_cast<EInstrument>(W.Value);
        }
        else if (W.Type == ECelFilterType::CelsOfGenre)
        {
            Filter.Genre = static_cast<EGenre>(W.Value);
        }
        else
        {
            Filter.YearRange = static_cast<EYearRange>(W.Value);
        }
        Slate.Add(Filter);
    }
    return Slate;
}
