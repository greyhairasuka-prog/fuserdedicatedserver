#include "FDSBattle.h"
#include "FuserServer.h"
#include "BattleMultiplayerGameplayState.h"
#include "BattlePlayerState.h"
#include "BattleTrackController.h"
#include "HypeGameStateMultiplayerBattle.h"
#include "HypeGameState.h"
#include "HypePlayerState.h"
#include "ResultsState.h"
#include "FDSRegistration.h"
#include "FDSBattleBonus.h"
#include "BattleBonusMgr.h"
#include "Misc/Guid.h"
#include "Dom/JsonObject.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"

// Values: FUSER's DefaultGame.ini [/Script/Hype.HypeMultiplayerSettings].
namespace
{
    constexpr int32 RoundsToWin = 2;              // NumRoundsToWinMatch
    constexpr int32 MaxHitPoints = 185;
    constexpr float WaitForOpponentSeconds = 90.0f;
    constexpr float WaitForDLCSeconds = 45.0f;
    constexpr float WaitForSyncSeconds = 5.0f;
    constexpr int32 RoundStartMinMeasures = 2;
    constexpr float RoundStartMinSeconds = 1.0f;
    constexpr float RoundStartCountInBeats = 4.0f;
    constexpr int32 TicksPerBar = 1920;
    // PerStageRealtimeSeconds for Battle_WaitForPlayers (12) .. Battle_Results_XPPayout (20)
    constexpr float StageSeconds[] = {-1.0f, 8.0f, 3.0f, -1.0f, 2.5f, 3.3f, 8.0f, 5.0f, -1.0f};
    // RoundTempoBeginner / RoundTempoNormal, by round
    constexpr int32 BeginnerBPM[] = {110, 112, 115};
    constexpr int32 NormalMinBPM[] = {110, 115, 125};
    constexpr int32 NormalMaxBPM[] = {120, 125, 130};

    // Power, DefaultGame.ini: PowerFor{Default,Downbeat,Phrase}Drop, staleness, NumMeasuresPerPhrase, BattleAttack*.
    constexpr int32 DefaultPower = 0;
    constexpr int32 DownbeatPower = 3;
    constexpr int32 PhrasePower = 5;
    constexpr int32 PickupPower = 5;              // PowerForPickupDrop
    constexpr int32 SlateMeasures = 8;            // DurationOfBonusSlateMeasures
    constexpr int32 StalenessPenalty = 2;
    constexpr int32 StalenessTicks = 64 * TicksPerBar;
    constexpr int32 MeasuresPerPhrase = 4;
    constexpr int32 MeasuresPerDiscPower = 2;
    constexpr int32 AttackMeasureInterval = 2;
    constexpr int32 AttackBeat = 2;
    constexpr int32 TicksPerBeat = TicksPerBar / 4;
    constexpr float TimingWindowMs = 200.0f;      // TrickSlopMs
    constexpr float TimingOffsetMs = -32.0f;      // TrickTimingOffsetMs
    constexpr float SuperDropPerDamage = 0.002f;  // BattleSuperDrop_GainPerDamagePoint
    constexpr float SuperDropPerDiscLost = 0.08f; // BattleSuperDrop_DiscDefeatedGain
    constexpr int32 SuperDropBonus = 2;           // PowerBonusForSuperDrop
    constexpr int32 NoviceDiscs = 10;             // NumCrownsToLeaveNoviceTier

    TSharedPtr<FJsonObject> ParseJson(const FString& Text)
    {
        TSharedPtr<FJsonObject> Object;
        const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Text);
        FJsonSerializer::Deserialize(Reader, Object);
        return Object;
    }

    constexpr int32 FirstBattleTrack = static_cast<int32>(ETrackType::Deck0A);

    int32 TimingPower(int32 Tick, float TicksPerMs)
    {
        if (Tick <= 0)
        {
            return DefaultPower;
        }
        const auto Near = [Tick, TicksPerMs](int32 Period)
        {
            // How far the drop is from the point the window is centred on, either way round the period.
            const int32 Past = (Tick - FMath::RoundToInt(TimingOffsetMs * TicksPerMs)) % Period;
            return FMath::Min(Past, Period - Past) <= FMath::RoundToInt(TimingWindowMs * TicksPerMs);
        };
        return Near(MeasuresPerPhrase * TicksPerBar) ? PhrasePower : Near(TicksPerBar) ? DownbeatPower : DefaultPower;
    }

    float SecondsFor(EMultiplayerGameplayStage Type)
    {
        const int32 Index = static_cast<int32>(Type) - static_cast<int32>(EMultiplayerGameplayStage::Battle_WaitForPlayers);
        return Index >= 0 && Index < UE_ARRAY_COUNT(StageSeconds) ? StageSeconds[Index] : -1.0f;
    }
}

bool UFDSBattleAuthority::IsEnabled()
{
    static const bool bEnabled = FParse::Param(FCommandLine::Get(), TEXT("FDSBattle")) ||
        FPlatformMisc::GetEnvironmentVariable(TEXT("FDS_BATTLE")) == TEXT("1");
    return bEnabled;
}

void UFDSBattleAuthority::BuildStages()
{
    if (FDSBattleBonus::Load() == 0)
    {
        UE_LOG(LogFDS, Warning, TEXT("FDS: battle: no disc table: no bonus requests or pickup power"));
    }
    UMultiplayerGameplayState* M = Mps();
    TArray<FMultiplayerGameStage>& Stages = M->_gameStages;
    Stages.Reset();
    const auto Add = [&Stages](EMultiplayerGameplayStage Type, EShellScreenType Screen, int32 Round)
    {
        FMultiplayerGameStage S;
        S.Stage = Type;
        S.ShellScreen = Screen;
        S.MainStageSpectatorAltShellScreen = EShellScreenType::None;
        S.RoundRealtimeSeconds = SecondsFor(Type);
        S.ServerHasCompletedStage = false;
        S.ServerWorldTimeStageEnd = -1.0f;
        S.djIndex = -1;
        S.RoundNumber = -1;
        S.DJForStageExistsOnServer = false;
        S.startMeasure = -1;
        S.endMeasure = -1;
        S.StageWinner = EBattlePlayerLabel::None;
        S.BattleRoundIdx = Round;
        S.BattleBPM = 128;
        S.BattleKey = EKey::C;
        S.BattleKeyMode = EKeyMode::Major;
        Stages.Add(S);
    };
    using EStage = EMultiplayerGameplayStage;
    const EShellScreenType Play = EShellScreenType::Gameplay;
    Add(EStage::Battle_WaitForPlayers, EShellScreenType::MultiplayerBattleJoinWait, -1);
    Add(EStage::Battle_MatchIntro, Play, 0);
    for (int32 Round = 0; Round < 3; ++Round)
    {
        Add(EStage::Battle_RoundStart, Play, Round);
        Add(EStage::Battle_Gameplay, Play, Round);
        if (Round < 2) // the last round goes straight to the match end
        {
            Add(EStage::Battle_RoundEnd, Play, Round);
            Add(EStage::Battle_RoundContinue, Play, Round + 1); // carries the next round's music
        }
    }
    Add(EStage::Battle_MatchEnd, Play, -1);
    Add(EStage::Battle_Results, EShellScreenType::MultiplayerBattleResults, -1);
    Add(EStage::Battle_Results_XPPayout, EShellScreenType::MultiplayerBattleResults, -1);
}

void UFDSBattleAuthority::SetStage(int32 Index)
{
    UMultiplayerGameplayState* M = Mps();
    CurrentStage = Index;
    bStageDone = false;
    StageEnteredAt = Now();
    for (int32 i = 0; i < M->_gameStages.Num(); ++i)
    {
        M->_gameStages[i].ServerHasCompletedStage = i < CurrentStage;
    }
    FMultiplayerGameStage* S = Stage(CurrentStage);
    const EMultiplayerGameplayStage Type = S->Stage;
    // The waiting and count-in stages time themselves.
    if (S->RoundRealtimeSeconds > 0.0f && Type != EMultiplayerGameplayStage::Battle_RoundStart)
    {
        S->ServerWorldTimeStageEnd = Now() + S->RoundRealtimeSeconds;
    }
    switch (Type)
    {
    case EMultiplayerGameplayStage::Battle_WaitForPlayers:
        MaxNumDJs = 2; // NumBattlePlayers
        bForfeit = false;
        bDLCWaitExpired = false;
        bMatchStarted = false;
        bResultsShown = false;
        for (int32 i = 0; i < 2; ++i)
        {
            UserIds[i] = PerfectDownbeats[i] = PerfectPhrases[i] = 0;
            DiscLastUsed[i].Reset();
            RequestsFulfilled[i] = PerfectPickups[i] = 0;
            BestSuperDrop[i] = FBattlePlayerSuperDropData();
        }
        FParse::Value(FCommandLine::Get(), TEXT("FDSBattleTestKO="), TestKnockoutSeconds);
        if (!FPlatformMisc::GetEnvironmentVariable(TEXT("FDS_BATTLE_TEST_KO")).IsEmpty())
        {
            TestKnockoutSeconds = FCString::Atof(*FPlatformMisc::GetEnvironmentVariable(TEXT("FDS_BATTLE_TEST_KO")));
        }
        break;
    case EMultiplayerGameplayStage::Battle_MatchIntro:
        bMatchStarted = true;
        MatchId = FGuid::NewGuid().ToString(EGuidFormats::Digits);
        RollRoundMusic();
        break;
    case EMultiplayerGameplayStage::Battle_RoundStart:
        StartRoundCountIn();
        ClearPower();
        ClearBonuses();
        LastAttackMeasure = -1;
        break;
    case EMultiplayerGameplayStage::Battle_RoundEnd:
        for (FSlot& Slot : Slots)
        {
            if (Slot.State.IsValid())
            {
                Slot.State->_hitPoints = MaxHitPoints;
                Slot.Player->ForceNetUpdate();
            }
        }
        break;
    case EMultiplayerGameplayStage::Battle_MatchEnd:
        UE_LOG(LogFDS, Display, TEXT("FDS: battle: match over, rounds A %d - B %d"), Slots[0].RoundsWon, Slots[1].RoundsWon);
        PublishResults();
        break;
    case EMultiplayerGameplayStage::Battle_Results:
        if (!bResultsShown)
        {
            ShowResults(nullptr); // fuserd has not answered: show the winner rather than leave the screen waiting
        }
        break;
    default:
        break;
    }
    if (GameState.IsValid())
    {
        GameState->ForceNetUpdate();
    }
    UE_LOG(LogFDS, Display, TEXT("FDS: battle: stage %d (type %d, round %d)"), CurrentStage, static_cast<int32>(Type), S->BattleRoundIdx);
}

void UFDSBattleAuthority::RollRoundMusic()
{
    // FUSER takes the beginner tempos when either player is new; new here = no battle discs yet.
    bool bBeginner = false;
    for (const FSlot& Slot : Slots)
    {
        bBeginner |= Slot.State.IsValid() && Slot.State->_battleNumDiscs < NoviceDiscs;
    }
    for (int32 Round = 0; Round < 3; ++Round)
    {
        const int32 Bpm = bBeginner ? BeginnerBPM[Round] : FMath::RandRange(NormalMinBPM[Round], NormalMaxBPM[Round]);
        const EKey Key = static_cast<EKey>(FMath::RandRange(0, 11));
        const EKeyMode Mode = FMath::RandBool() ? EKeyMode::Major : EKeyMode::Minor;
        for (FMultiplayerGameStage& Each : Mps()->_gameStages)
        {
            if (Each.BattleRoundIdx == Round)
            {
                Each.BattleBPM = Bpm;
                Each.BattleKey = Key;
                Each.BattleKeyMode = Mode;
            }
        }
    }
}

// The round starts on a bar line: at least RoundStartMinMeasures on, with room for the count-in beats.
void UFDSBattleAuthority::StartRoundCountIn()
{
    FMultiplayerGameStage* S = Stage(CurrentStage);
    SetClockBpm(S->BattleBPM);
    const float SecondsPerBeat = 60.0f / S->BattleBPM;
    int32 Measure = ClockMeasure() + RoundStartMinMeasures;
    while (SecondsUntilTick(Measure * TicksPerBar) < RoundStartMinSeconds + RoundStartCountInBeats * SecondsPerBeat)
    {
        ++Measure;
    }
    S->endMeasure = Measure;
    // The song anchor moves to the round's first bar, as it does for a turn on the Main Stage (FUN_140636bf0 case 0x0e).
    SyncTick = Measure * TicksPerBar;
    // A game takes its tempo and key from GlobalAudioState actions, as a Main Stage listener gets them from the DJ.
    // Without one it stays at its own tempo, drifts from this clock and is pulled back again and again. Each player is
    // sent one, because a game acts only on what comes from the other.
    MasterKey = S->BattleKey;
    MasterMode = S->BattleKeyMode;
    for (const FSlot& Slot : Slots)
    {
        if (AHypePlayerState* Player = Slot.Player.Get())
        {
            FMultiplayerActionItemEntry Tempo{};
            Tempo.ActionType = EMultiplayerActionType::GlobalAudioState;
            Tempo.MasterTimelineTick = ClockTick();
            Tempo.MasterBpm = S->BattleBPM;
            Tempo.MasterKey = MasterKey;
            Tempo.MasterMode = MasterMode;
            UFDSLobbyAuthority::OnRecordAction(Player, Tempo);
        }
    }
    UE_LOG(LogFDS, Display, TEXT("FDS: battle: round tempo %d BPM sent to the players"), S->BattleBPM);
    S->RoundRealtimeSeconds = SecondsUntilTick(Measure * TicksPerBar);
    S->ServerWorldTimeStageEnd = Now() + S->RoundRealtimeSeconds;
}

// FUN_14060ff60: who is here and ready, and the countdown that goes with it.
void UFDSBattleAuthority::UpdateWaitingState()
{
    UBattleMultiplayerGameplayState* M = Cast<UBattleMultiplayerGameplayState>(Mps());
    const auto Ready = [](const FSlot& Slot)
    {
        return (static_cast<uint8>(Slot.Player->_isReadyCheck) & static_cast<uint8>(EHypePlayerStateIsReadyFlags::Lobby)) != 0;
    };
    // Hold the countdown after the second player arrives: the first player's game sometimes never showed a newcomer
    // when the match started within a few seconds of them.
    if (!Slots[0].Player.IsValid() || !Slots[1].Player.IsValid())
    {
        BothHereAt = -1.0f;
    }
    else if (BothHereAt < 0.0f)
    {
        BothHereAt = Now();
    }
    const bool bSettled = BothHereAt >= 0.0f && Now() - BothHereAt >= 8.0f;
    EBattleWaitingForPlayersState State;
    if (!Slots[0].bTaken && !Slots[1].bTaken)
    {
        State = EBattleWaitingForPlayersState::WaitingForBothPlayers;
    }
    else if (!Slots[0].bTaken || !Slots[1].bTaken)
    {
        State = EBattleWaitingForPlayersState::WaitingForPlayer;
    }
    else if (!Slots[0].Player.IsValid() || !Slots[1].Player.IsValid())
    {
        State = EBattleWaitingForPlayersState::PlayerLeft;
    }
    else if (!Ready(Slots[0]) || !Ready(Slots[1]))
    {
        State = EBattleWaitingForPlayersState::WaitingForPlayerReadyUp;
    }
    else if (bSettled && (bDLCWaitExpired || (DLCComplete.Contains(Slots[0].Player) && DLCComplete.Contains(Slots[1].Player))))
    {
        State = EBattleWaitingForPlayersState::Ready;
    }
    else
    {
        State = EBattleWaitingForPlayersState::DownloadingDLC;
    }
    if (State == M->_waitingForPlayersState)
    {
        return;
    }
    M->_waitingForPlayersState = State;
    const float Seconds = State == EBattleWaitingForPlayersState::WaitingForPlayer ? WaitForOpponentSeconds
        : State == EBattleWaitingForPlayersState::DownloadingDLC ? WaitForDLCSeconds
        : State == EBattleWaitingForPlayersState::Ready ? WaitForSyncSeconds : -1.0f;
    FMultiplayerGameStage* S = Stage(CurrentStage);
    // States without a timer must not keep the previous one (clients end a stage at its end time too).
    S->RoundRealtimeSeconds = Seconds;
    S->ServerWorldTimeStageEnd = Seconds > 0.0f ? Now() + Seconds : -1.0f;
    GameState->ForceNetUpdate();
    UE_LOG(LogFDS, Display, TEXT("FDS: battle: waiting state %d"), static_cast<int32>(State));
}

void UFDSBattleAuthority::AwardRound(int32 WinnerSlot)
{
    FMultiplayerGameStage* S = Stage(CurrentStage);
    S->StageWinner = LabelOf(WinnerSlot);
    ++Slots[WinnerSlot].RoundsWon;
    bStageDone = true;
    UE_LOG(LogFDS, Display, TEXT("FDS: battle: round %d to player %s"), S->BattleRoundIdx, WinnerSlot == 0 ? TEXT("A") : TEXT("B"));
}

UBattleTrackController* UFDSBattleAuthority::Tracks() const
{
    AHypeGameStateMultiplayerBattle* Battle = Cast<AHypeGameStateMultiplayerBattle>(GameState.Get());
    return Battle ? Battle->BattleTrackController : nullptr;
}

void UFDSBattleAuthority::SetLanePower(int32 Lane, const FDeckPowerLevel& Power)
{
    if (UBattleTrackController* Controller = Tracks())
    {
        FDeckPowerLevel& Held = Controller->_deckPowerLevels.PowerLevels[Lane];
        // The game scores its own drop before this arrives, and only a changed value is replicated: a disc worth
        // what the lane already held (0 on an empty one) would keep the game's own guess, and at a wrong guess its
        // deck never frees. Send one too high first, then the real value.
        const bool bUnchanged = Power.TickOfDrop > 0 && Power.TotalPowerValue == Held.TotalPowerValue;
        Held = Power;
        SettleAt[Lane] = -1.0f;
        if (bUnchanged)
        {
            SettleValue[Lane] = Power.TotalPowerValue;
            SettleAt[Lane] = Now() + 0.25f;
            ++Held.TotalPowerValue;
        }
        DecayedPower[Lane] = 0;
        GameState->ForceNetUpdate();
    }
}

void UFDSBattleAuthority::SettlePower()
{
    UBattleTrackController* Controller = Tracks();
    for (int32 Lane = 0; Controller && Lane < 8; ++Lane)
    {
        if (SettleAt[Lane] >= 0.0f && Now() >= SettleAt[Lane])
        {
            SettleAt[Lane] = -1.0f;
            Controller->_deckPowerLevels.PowerLevels[Lane].TotalPowerValue = SettleValue[Lane];
            GameState->ForceNetUpdate();
        }
    }
}

// A disc wears out: one power every MeasuresPerDiscPower measures from its drop. The game shows what is replicated
// and ejects its own disc at 0; without this, equal discs hold their lanes for the rest of the round.
void UFDSBattleAuthority::DecayPower(int32 Tick)
{
    UBattleTrackController* Controller = Tracks();
    if (!Controller)
    {
        return;
    }
    for (int32 Lane = 0; Lane < 8; ++Lane)
    {
        FDeckPowerLevel& Power = Controller->_deckPowerLevels.PowerLevels[Lane];
        if (Power.TickOfDrop <= 0 || Power.TotalPowerValue <= 0)
        {
            continue;
        }
        const int32 Due = FMath::Max(0, Tick - Power.TickOfDrop) / (MeasuresPerDiscPower * TicksPerBar);
        if (Due > DecayedPower[Lane])
        {
            Power.TotalPowerValue = FMath::Max(0, Power.TotalPowerValue - (Due - DecayedPower[Lane]));
            DecayedPower[Lane] = Due;
            GameState->ForceNetUpdate();
            UE_LOG(LogFDS, Display, TEXT("FDS: battle: lane %d wears down to %d"), Lane, Power.TotalPowerValue);
        }
    }
}

void UFDSBattleAuthority::ClearPower()
{
    for (int32 Lane = 0; Lane < 8; ++Lane)
    {
        SetLanePower(Lane, FDeckPowerLevel());
    }
}

int32 UFDSBattleAuthority::SideTotal(int32 SlotIndex) const
{
    int32 Total = 0;
    if (const UBattleTrackController* Controller = Tracks())
    {
        for (int32 Deck = 0; Deck < 4; ++Deck)
        {
            Total += Controller->_deckPowerLevels.PowerLevels[SlotIndex * 4 + Deck].TotalPowerValue;
        }
    }
    return Total;
}

// FUN_1405fa8c0: each side takes max(0, the other side's total - its own).
void UFDSBattleAuthority::Attack()
{
    const int32 Totals[2] = {SideTotal(0), SideTotal(1)};
    for (int32 i = 0; i < 2; ++i)
    {
        const int32 Damage = FMath::Max(0, Totals[1 - i] - Totals[i]);
        if (Damage > 0 && Slots[i].State.IsValid() && Slots[i].Player.IsValid())
        {
            Slots[i].State->_hitPoints = FMath::Max(0, Slots[i].State->_hitPoints - Damage);
            ChargeSuperDrop(i, Damage * SuperDropPerDamage); // losing energy charges it
            Slots[i].Player->ForceNetUpdate();
            UE_LOG(LogFDS, Display, TEXT("FDS: battle: attack on %s for %d (power %d - %d), %d HP left"),
                i == 0 ? TEXT("A") : TEXT("B"), Damage, Totals[0], Totals[1], Slots[i].State->_hitPoints);
        }
    }
}

void UFDSBattleAuthority::ChargeSuperDrop(int32 SlotIndex, float Amount)
{
    UBattlePlayerState* State = Slots[SlotIndex].State.Get();
    if (State && Slots[SlotIndex].Player.IsValid())
    {
        State->_superDropMeterProgress = FMath::Min(1.0f, State->_superDropMeterProgress + Amount);
        Slots[SlotIndex].Player->ForceNetUpdate();
    }
}

void UFDSBattleAuthority::ScoreDisc(int32 SlotIndex, const FMultiplayerActionItemEntry& Disc, int32 DropStartTick, int32 DropEndTick)
{
    const int32 Track = static_cast<int32>(Disc.trackType) - FirstBattleTrack;
    if (Track < SlotIndex * 4 || Track >= SlotIndex * 4 + 4)
    {
        UE_LOG(LogFDS, Display, TEXT("FDS: battle: disc on track %d is not one of player %s's decks; no power"),
            static_cast<int32>(Disc.trackType), SlotIndex == 0 ? TEXT("A") : TEXT("B"));
        return;
    }
    FDeckPowerLevel Power;
    Power.TickOfDrop = DropEndTick > 0 ? DropEndTick : ClockTick();
    if (Power.TickOfDrop - DropStartTick > 2 * TicksPerBar)
    {
        DropStartTick = -1; // left over from an earlier drop of this disc
    }
    // A pickup beats a phrase, which beats a downbeat; either end of the drop counts (FUN_14060aa40).
    // FUN_1406256b0: the window is in milliseconds, so its size in ticks follows the round's tempo.
    const float TicksPerMs = ClockBpm * TicksPerBeat / 60000.0f;
    const int32 Offset = FMath::RoundToInt(TimingOffsetMs * TicksPerMs);
    const int32 Window = FMath::RoundToInt(TimingWindowMs * TicksPerMs);
    const bool bPickup = FDSBattleBonus::IsPickup(Disc.celShortName, DropStartTick - Offset, Window) ||
        FDSBattleBonus::IsPickup(Disc.celShortName, Power.TickOfDrop - Offset, Window);
    Power.DropTimingPower = bPickup ? PickupPower : FMath::Max(TimingPower(DropStartTick, TicksPerMs), TimingPower(Power.TickOfDrop, TicksPerMs));
    Power.TickOfTimingReward = Power.DropTimingPower > DefaultPower ? Power.TickOfDrop : -1;
    const int32* Last = DiscLastUsed[SlotIndex].Find(Disc.celShortName);
    if (Last && Power.TickOfDrop - *Last < StalenessTicks)
    {
        Power.StalenessPenaltyPower = -StalenessPenalty;
    }
    DiscLastUsed[SlotIndex].Add(Disc.celShortName, Power.TickOfDrop);
    Power.SuperDropPower = Disc.isBattleSuperDrop ? SuperDropBonus : 0;
    // Each open request the disc matches pays once per player.
    int32 BonusTotal = 0;
    UBattleBonusMgr* Mgr = Bonuses();
    UBattlePlayerState* State = Slots[SlotIndex].State.Get();
    if (Mgr && State)
    {
        const int32 At = DropStartTick > 0 ? DropStartTick : Power.TickOfDrop;
        const int32 Index = Mgr->BattleBonusSlates.FindLastByPredicate([At](const FBattleBonusSlate& Slate) { return Slate.TickOfSlateStart <= At; });
        if (Index != INDEX_NONE)
        {
            const FBattleBonusSlate& Slate = Mgr->BattleBonusSlates[Index];
            for (int32 i = 0; i < Slate.BattleBonusFilters.Num(); ++i)
            {
                const bool bDone = State->_battleBonusesCompleted.ContainsByPredicate([&Slate, i](const FBattleBonusCompletionId& Id)
                    { return Id.TickOfSlateStart == Slate.TickOfSlateStart && Id.IndexOfBonus == i; });
                if (!bDone && FDSBattleBonus::Matches(Slate.BattleBonusFilters[i], Disc.celShortName))
                {
                    FBattleBonusCompletionId Id;
                    Id.TickOfSlateStart = Slate.TickOfSlateStart;
                    Id.IndexOfBonus = i;
                    int32 Where = 0;
                    while (Where < State->_battleBonusesCompleted.Num() &&
                        (State->_battleBonusesCompleted[Where].TickOfSlateStart < Id.TickOfSlateStart ||
                         (State->_battleBonusesCompleted[Where].TickOfSlateStart == Id.TickOfSlateStart &&
                          State->_battleBonusesCompleted[Where].IndexOfBonus < Id.IndexOfBonus)))
                    {
                        ++Where;
                    }
                    State->_battleBonusesCompleted.Insert(Id, Where);
                    Power.BonusPowers.Add(Slate.BattleBonusFilters[i].PowerReward);
                    BonusTotal += Slate.BattleBonusFilters[i].PowerReward;
                    ++RequestsFulfilled[SlotIndex];
                    if (Slots[SlotIndex].Player.IsValid())
                    {
                        Slots[SlotIndex].Player->ForceNetUpdate();
                    }
                }
            }
        }
    }
    Power.TotalPowerValue = FMath::Max(0, Power.DropTimingPower + Power.SuperDropPower + BonusTotal + Power.StalenessPenaltyPower);
    PerfectPickups[SlotIndex] += bPickup ? 1 : 0;
    PerfectDownbeats[SlotIndex] += !bPickup && Power.DropTimingPower == DownbeatPower ? 1 : 0;
    PerfectPhrases[SlotIndex] += !bPickup && Power.DropTimingPower == PhrasePower ? 1 : 0;
    SetLanePower(Track, Power);
    UE_LOG(LogFDS, Display, TEXT("FDS: battle: %s drops %s on track %d: power %d (timing %d%s, bonus %d, ticks %d / %d)"), SlotIndex == 0 ? TEXT("A") : TEXT("B"),
        *Disc.celShortName.ToString(), static_cast<int32>(Disc.trackType), Power.TotalPowerValue, Power.DropTimingPower, bPickup ? TEXT(" pickup") : TEXT(""),
        BonusTotal, DropStartTick, DropEndTick);
}

void UFDSBattleAuthority::OnRecordAction(AHypePlayerState* Player, FMultiplayerActionItemEntry& Item)
{
    const int32 SlotIndex = Slots[0].Player.Get() == Player ? 0 : Slots[1].Player.Get() == Player ? 1 : -1;
    const uint8 Track = static_cast<uint8>(Item.trackType);
    // The queued discs, before the base class moves them into the mix.
    TArray<FMultiplayerActionItemEntry> Dropped;
    if (Item.ActionType == EMultiplayerActionType::HotSwapOnDeck)
    {
        if (const FMultiplayerActionItemEntry* Cued = Mix.Cued.Find(Track))
        {
            Dropped.Add(*Cued);
        }
    }
    else if (Item.ActionType == EMultiplayerActionType::DoDropQueue)
    {
        for (const TPair<uint8, FMultiplayerActionItemEntry>& Cued : Mix.Cued)
        {
            const int32 Lane = Cued.Key - FirstBattleTrack;
            if (SlotIndex >= 0 && Lane >= SlotIndex * 4 && Lane < SlotIndex * 4 + 4)
            {
                Dropped.Add(Cued.Value);
            }
        }
    }
    else if (Item.ActionType == EMultiplayerActionType::SpawnDisc && Item.actionAfterDiscSpawn == EActionAfterDiscSpawn::Play)
    {
        Dropped.Add(Item);
    }

    TMap<uint8, FMultiplayerActionItemEntry> OtherQueues;
    if (Item.ActionType == EMultiplayerActionType::DoDropQueue && SlotIndex >= 0)
    {
        for (auto It = Mix.Cued.CreateIterator(); It; ++It)
        {
            const int32 Lane = It.Key() - FirstBattleTrack;
            if (Lane < SlotIndex * 4 || Lane >= SlotIndex * 4 + 4)
            {
                OtherQueues.Add(It.Key(), It.Value());
                It.RemoveCurrent();
            }
        }
    }
    UE_LOG(LogFDS, Display, TEXT("FDS: battle: action %d from side %d: track %d, after spawn %d, drop ticks %d / %d, master tick %d, stage type %d"),
        static_cast<int32>(Item.ActionType), SlotIndex, static_cast<int32>(Track), static_cast<int32>(Item.actionAfterDiscSpawn),
        Item.dropStartTick, Item.dropEndTick, Item.MasterTimelineTick, static_cast<int32>(CurrentStageType()));

    Super::OnRecordAction(Player, Item);
    Mix.Cued.Append(OtherQueues);

    if (SlotIndex < 0 || CurrentStageType() != EMultiplayerGameplayStage::Battle_Gameplay)
    {
        return;
    }
    if (Item.ActionType == EMultiplayerActionType::EjectDisc)
    {
        const int32 Lane = Track - FirstBattleTrack;
        if (Lane >= SlotIndex * 4 && Lane < SlotIndex * 4 + 4)
        {
            // The game ejects a beaten disc itself; losing one charges the super drop.
            if (const UBattleTrackController* Controller = Tracks())
            {
                const int32 Own = Controller->_deckPowerLevels.PowerLevels[Lane].TotalPowerValue;
                if (Controller->_deckPowerLevels.PowerLevels[Lane].TickOfDrop > 0 && Own < Controller->_deckPowerLevels.PowerLevels[(Lane + 4) % 8].TotalPowerValue)
                {
                    ChargeSuperDrop(SlotIndex, SuperDropPerDiscLost);
                }
            }
            SetLanePower(Lane, FDeckPowerLevel());
        }
    }
    for (const FMultiplayerActionItemEntry& Disc : Dropped)
    {
        // A queued disc is dropped by this action, so its timing is this action's.
        ScoreDisc(SlotIndex, Disc, Item.dropStartTick, Item.dropEndTick > 0 ? Item.dropEndTick : Item.MasterTimelineTick);
    }
    // The strongest super drop goes on the results screen.
    FBattlePlayerSuperDropData Super;
    int32 SuperTotal = 0, BestTotal = 0;
    for (const FMultiplayerActionItemEntry& Disc : Dropped)
    {
        const int32 Lane = static_cast<int32>(Disc.trackType) - FirstBattleTrack;
        if (Disc.isBattleSuperDrop && Tracks() && Lane >= SlotIndex * 4 && Lane < SlotIndex * 4 + 4)
        {
            Super.CelShortNames.Add(Disc.celShortName);
            Super.PowerLevels.Add(Tracks()->_deckPowerLevels.PowerLevels[Lane].TotalPowerValue);
            SuperTotal += Super.PowerLevels.Last();
        }
    }
    for (const int32 Level : BestSuperDrop[SlotIndex].PowerLevels)
    {
        BestTotal += Level;
    }
    if (SuperTotal > BestTotal)
    {
        BestSuperDrop[SlotIndex] = Super;
    }
}

// A match decided without being played out: the winner takes every round (FUN_14060f9a0).
void UFDSBattleAuthority::AwardMatch(int32 WinnerSlot, const TCHAR* Why)
{
    for (FMultiplayerGameStage& Each : Mps()->_gameStages)
    {
        if (Each.Stage == EMultiplayerGameplayStage::Battle_Gameplay)
        {
            Each.StageWinner = LabelOf(WinnerSlot);
        }
    }
    Slots[WinnerSlot].RoundsWon = 3;
    bForfeit = true;
    UE_LOG(LogFDS, Display, TEXT("FDS: battle: match to player %s (%s)"), WinnerSlot == 0 ? TEXT("A") : TEXT("B"), Why);
}

void UFDSBattleAuthority::FetchRecord(int32 SlotIndex)
{
    FFDSRegistration& Fuserd = FFDSRegistration::Get();
    if (!Fuserd.IsEnabled())
    {
        return;
    }
    const int32 User = UserIds[SlotIndex];
    TWeakObjectPtr<UFDSBattleAuthority> Self(this);
    Fuserd.Post(TEXT("battle/player"), FString::Printf(TEXT("{\"slot_id\":\"%s\",\"user_id\":%d}"), *Fuserd.Slot(), User),
        [Self, SlotIndex, User](int32 Code, const FString& Body)
        {
            const TSharedPtr<FJsonObject> Record = Code == 200 ? ParseJson(Body) : nullptr;
            UBattlePlayerState* State = Self.IsValid() && Self->UserIds[SlotIndex] == User ? Self->Slots[SlotIndex].State.Get() : nullptr;
            if (!Record.IsValid() || !State)
            {
                UE_LOG(LogFDS, Warning, TEXT("FDS: battle: no record for user %d (HTTP %d)"), User, Code);
                return;
            }
            State->_battleNumDiscs = Record->GetIntegerField(TEXT("num_discs"));
            State->_battleMatchmakingRating = Record->GetIntegerField(TEXT("mmr"));
            State->_battleMatchesWon = Record->GetIntegerField(TEXT("wins"));
            State->_battleMatchesLost = Record->GetIntegerField(TEXT("losses"));
            State->_battleMatchesPlayed = State->_battleMatchesWon + State->_battleMatchesLost;
            Self->Slots[SlotIndex].Player->ForceNetUpdate();
            UE_LOG(LogFDS, Display, TEXT("FDS: battle: user %d has %d disc(s), %d win(s), %d loss(es)"), User,
                State->_battleNumDiscs, State->_battleMatchesWon, State->_battleMatchesLost);
        });
}

void UFDSBattleAuthority::PublishResults()
{
    // A match that never started (no opponent) is not recorded.
    SendResults(bMatchStarted && UserIds[0] > 0 && UserIds[1] > 0 && FFDSRegistration::Get().IsEnabled());
}

void UFDSBattleAuthority::SendResults(bool bRecord)
{
    if (!bRecord)
    {
        ShowResults(nullptr);
        return;
    }
    FFDSRegistration& Fuserd = FFDSRegistration::Get();
    const int32 Winner = Slots[0].RoundsWon > Slots[1].RoundsWon ? 0 : 1;
    TWeakObjectPtr<UFDSBattleAuthority> Self(this);
    Fuserd.Post(TEXT("battle/result"), FString::Printf(TEXT("{\"slot_id\":\"%s\",\"match_id\":\"%s\",\"winner\":%d,\"loser\":%d}"),
        *Fuserd.Slot(), *MatchId, UserIds[Winner], UserIds[1 - Winner]),
        [Self](int32 Code, const FString& Body)
        {
            UE_LOG(LogFDS, Display, TEXT("FDS: battle: result recorded: HTTP %d"), Code);
            if (Self.IsValid())
            {
                Self->ShowResults(Code == 200 ? ParseJson(Body) : nullptr);
            }
        });
}

// The client stays on the Results screen until HasReceivedBattleResults arrives.
void UFDSBattleAuthority::ShowResults(const TSharedPtr<FJsonObject>& Reply)
{
    bResultsShown = true;
    for (int32 i = 0; i < 2; ++i)
    {
        AHypePlayerState* Player = Slots[i].Player.Get();
        if (!Player || !Player->_resultsState)
        {
            continue;
        }
        FBattleResults& R = Player->_resultsState->_results.BattleResults;
        R.IsWinner = Slots[i].RoundsWon > Slots[1 - i].RoundsWon;
        R.TotalPerfectDownbeatDrops = PerfectDownbeats[i];
        R.TotalPerfectPhraseDrops = PerfectPhrases[i];
        R.TotalPerfectPickupDrops = PerfectPickups[i];
        R.TotalRequestsFulfilled = RequestsFulfilled[i];
        R.BestSuperDrop = BestSuperDrop[i];
        const TArray<TSharedPtr<FJsonValue>>* Players = nullptr;
        if (Reply.IsValid() && Reply->TryGetArrayField(TEXT("players"), Players))
        {
            R.IsRankedMatch = Reply->GetBoolField(TEXT("ranked"));
            for (const TSharedPtr<FJsonValue>& Value : *Players)
            {
                const TSharedPtr<FJsonObject> P = Value->AsObject();
                if (P->GetIntegerField(TEXT("user_id")) != UserIds[i])
                {
                    continue;
                }
                const TSharedPtr<FJsonObject> Was = P->GetObjectField(TEXT("previous"));
                const TSharedPtr<FJsonObject> Now = P->GetObjectField(TEXT("now"));
                R.PreviousNumDiscs = P->GetIntegerField(TEXT("previous_discs"));
                R.NewNumDiscs = P->GetIntegerField(TEXT("num_discs"));
                R.DiscDelta = R.NewNumDiscs - R.PreviousNumDiscs;
                R.PreviousNumDiscsInRank = Was->GetIntegerField(TEXT("discs_in_rank"));
                R.NewNumDiscsInRank = Now->GetIntegerField(TEXT("discs_in_rank"));
                R.OldMMR = R.UpdatedMMR = P->GetIntegerField(TEXT("mmr"));
                R.StreakWinCount = P->GetIntegerField(TEXT("streak_win"));
                R.StreakLossCount = P->GetIntegerField(TEXT("streak_loss"));
                R.TotalBattleWins = P->GetIntegerField(TEXT("wins"));
                R.TotalBattleLosses = P->GetIntegerField(TEXT("losses"));
                R.PreviousTier = static_cast<EBattleRankingTier>(Was->GetIntegerField(TEXT("tier")));
                R.NewTier = static_cast<EBattleRankingTier>(Now->GetIntegerField(TEXT("tier")));
                R.TierDelta = static_cast<int32>(R.NewTier) - static_cast<int32>(R.PreviousTier);
                R.PreviousRank = Was->GetIntegerField(TEXT("rank"));
                R.NewRank = Now->GetIntegerField(TEXT("rank"));
                // Ranks count down (10 is the first), so positions on the ladder give the direction.
                R.RankDelta = (R.TierDelta * 10) + (R.PreviousRank - R.NewRank);
                if (UBattlePlayerState* State = Slots[i].State.Get())
                {
                    State->_battleNumDiscs = R.NewNumDiscs;
                }
            }
        }
        R.HasReceivedBattleResults = true;
        Player->ForceNetUpdate();
    }
}

int32 UFDSBattleAuthority::NextStage() const
{
    const FMultiplayerGameStage* S = Stage(CurrentStage);
    const EMultiplayerGameplayStage Type = S->Stage;
    const int32 MatchEnd = Mps()->_gameStages.IndexOfByPredicate([](const FMultiplayerGameStage& Each)
    {
        return Each.Stage == EMultiplayerGameplayStage::Battle_MatchEnd;
    });
    if (CurrentStage < MatchEnd)
    {
        const UBattleMultiplayerGameplayState* M = Cast<UBattleMultiplayerGameplayState>(Mps());
        const bool bNeverStarted = Type == EMultiplayerGameplayStage::Battle_WaitForPlayers && M->_waitingForPlayersState != EBattleWaitingForPlayersState::Ready;
        const bool bDecided = Type == EMultiplayerGameplayStage::Battle_Gameplay && S->BattleRoundIdx == 1 &&
            (Slots[0].RoundsWon >= RoundsToWin || Slots[1].RoundsWon >= RoundsToWin);
        if (bForfeit || bNeverStarted || bDecided)
        {
            return MatchEnd;
        }
    }
    return Stage(CurrentStage + 1) ? CurrentStage + 1 : CurrentStage;
}

// The game learns which side it is on from a change to _battleLabel, and only deck widgets that already exist hear it.
// The opponent's decks are part of the player's own desk, so a side given at join arrives too early: they never listen
// for power changes and read 0. A player's own decks are set up once both sides are known, and any later change would
// flip them to the opponent. So each side is given once, a little after joining (within the 8 s countdown hold).
void UFDSBattleAuthority::GiveSides()
{
    for (int32 i = 0; i < 2; ++i)
    {
        if (SideAt[i] < 0.0f || Now() < SideAt[i])
        {
            continue;
        }
        SideAt[i] = -1.0f;
        AHypePlayerState* Player = Slots[i].Player.Get();
        if (Player && Slots[i].State.IsValid())
        {
            Slots[i].State->_battleLabel = LabelOf(i);
            Player->ForceNetUpdate();
            UE_LOG(LogFDS, Display, TEXT("FDS: battle: player %d told side %s"), Player->PlayerId, i == 0 ? TEXT("A") : TEXT("B"));
        }
    }
}

void UFDSBattleAuthority::DriveStages()
{
    const FMultiplayerGameStage* S = Stage(CurrentStage);
    if (!S || !bClockRunning)
    {
        return;
    }
    GiveSides();
    const EMultiplayerGameplayStage Type = S->Stage;
    const bool bTimeUp = S->ServerWorldTimeStageEnd != -1.0f && Now() >= S->ServerWorldTimeStageEnd;
    if (Type == EMultiplayerGameplayStage::Battle_WaitForPlayers)
    {
        UpdateWaitingState();
        for (int32 i = 0; i < 2; ++i)
        {
            const AHypePlayerState* Player = Slots[i].Player.Get();
            if (Player && UserIds[i] == 0 && Player->_hypeUserId > 0)
            {
                UserIds[i] = Player->_hypeUserId;
                FetchRecord(i);
            }
        }
        const EBattleWaitingForPlayersState State = Cast<UBattleMultiplayerGameplayState>(Mps())->_waitingForPlayersState;
        if (State == EBattleWaitingForPlayersState::PlayerLeft)
        {
            bStageDone = true;
        }
        else if (S->ServerWorldTimeStageEnd != -1.0f && Now() >= S->ServerWorldTimeStageEnd)
        {
            if (State == EBattleWaitingForPlayersState::DownloadingDLC)
            {
                bDLCWaitExpired = true;
            }
            else if (State == EBattleWaitingForPlayersState::Ready)
            {
                bStageDone = true;
            }
            else if (State == EBattleWaitingForPlayersState::WaitingForPlayer)
            {
                AwardMatch(Slots[0].bTaken ? 0 : 1, TEXT("no opponent"));
                bStageDone = true;
            }
        }
    }
    else if (Type == EMultiplayerGameplayStage::Battle_Gameplay)
    {
        if (TestKnockoutSeconds >= 0.0f && Now() >= StageEnteredAt + TestKnockoutSeconds && Slots[1].State.IsValid())
        {
            Slots[1].State->_hitPoints = 0;
            Slots[1].Player->ForceNetUpdate();
        }
        const int32 Tick = ClockTick();
        const int32 Measure = ClockMeasure();
        if (!bStageDone && Tick >= 0)
        {
            DriveBonuses(Measure);
            SettlePower();
            DecayPower(Tick);
        }
        if (!bStageDone && Tick >= 0 && Measure % AttackMeasureInterval == 0 && Measure != LastAttackMeasure &&
            (Tick % TicksPerBar) / TicksPerBeat >= AttackBeat)
        {
            LastAttackMeasure = Measure;
            Attack();
        }
        for (int32 i = 0; i < 2; ++i)
        {
            if (Slots[i].State.IsValid() && Slots[i].State->_hitPoints <= 0 && !bStageDone)
            {
                AwardRound(1 - i);
            }
        }
    }
    else
    {
        bStageDone |= bTimeUp;
    }
    // A forfeit only skips ahead to the match end; the win screens then run at their own pace.
    if (bStageDone || (bForfeit && Type < EMultiplayerGameplayStage::Battle_MatchEnd))
    {
        const int32 Next = NextStage();
        if (Next != CurrentStage && (bStageDone || Next > CurrentStage))
        {
            SetStage(Next);
        }
    }
}

void UFDSBattleAuthority::OnPlayerJoined(AHypePlayerState* Player)
{
    Super::OnPlayerJoined(Player);
    if (CurrentStageType() != EMultiplayerGameplayStage::Battle_WaitForPlayers || (Slots[0].bTaken && Slots[1].bTaken))
    {
        UE_LOG(LogFDS, Warning, TEXT("FDS: battle: player %d joined too late; no side given"), Player->PlayerId);
        return;
    }
    const int32 Index = Slots[0].bTaken ? 1 : Slots[1].bTaken ? 0 : FMath::RandRange(0, 1);
    UBattlePlayerState* State = Player->_battleState;
    SideAt[Index] = Now() + 5.0f; // see GiveSides
    State->_hitPoints = MaxHitPoints;
    State->SetIsReplicated(true);
    Slots[Index].Player = Player;
    Slots[Index].State = State;
    Slots[Index].bTaken = true;
    Player->ForceNetUpdate();
    UE_LOG(LogFDS, Display, TEXT("FDS: battle: player %d is side %s"), Player->PlayerId, Index == 0 ? TEXT("A") : TEXT("B"));
}

void UFDSBattleAuthority::OnPlayerLeft(AHypePlayerState* Player)
{
    const EMultiplayerGameplayStage Type = CurrentStageType();
    for (int32 i = 0; i < 2; ++i)
    {
        if (Slots[i].Player.Get() != Player)
        {
            continue;
        }
        Slots[i].Player.Reset();
        Slots[i].State.Reset();
        // FUN_14060d160: leaving while waiting counts too.
        const bool bMidMatch = Type >= EMultiplayerGameplayStage::Battle_WaitForPlayers && Type <= EMultiplayerGameplayStage::Battle_RoundContinue;
        if (bMidMatch && Slots[1 - i].Player.IsValid())
        {
            AwardMatch(1 - i, TEXT("opponent left"));
        }
    }
    DLCComplete.Remove(Player);
    Super::OnPlayerLeft(Player);
}

void UFDSBattleAuthority::OnSetDLCDownloadState(AHypePlayerState* Player, EDLCDownloadState State)
{
    UE_LOG(LogFDS, Display, TEXT("FDS: battle: player %d DLC state %d"), Player->PlayerId, static_cast<int32>(State));
    if (State == EDLCDownloadState::Complete)
    {
        DLCComplete.Add(Player);
    }
    else
    {
        DLCComplete.Remove(Player);
    }
}

// The client drops its four discs as a super drop once the server says it may.
void UFDSBattleAuthority::OnBattleDeploySuperDrop(AHypePlayerState* Player)
{
    for (int32 i = 0; i < 2; ++i)
    {
        UBattlePlayerState* State = Slots[i].State.Get();
        if (Slots[i].Player.Get() != Player || !State)
        {
            continue;
        }
        const bool bAllowed = CurrentStageType() == EMultiplayerGameplayStage::Battle_Gameplay &&
            State->_superDropMeterProgress >= 1.0f - KINDA_SMALL_NUMBER && GameState.IsValid();
        UE_LOG(LogFDS, Display, TEXT("FDS: battle: player %d super drop %s (meter %.2f)"), Player->PlayerId,
            bAllowed ? TEXT("performed") : TEXT("refused"), State->_superDropMeterProgress);
        if (bAllowed)
        {
            State->_superDropMeterProgress = 0.0f;
            Player->ForceNetUpdate();
            GameState->NetMulticastSuperDropPerformed(State->_battleLabel);
        }
    }
}

UBattleBonusMgr* UFDSBattleAuthority::Bonuses() const
{
    AHypeGameStateMultiplayerBattle* Battle = Cast<AHypeGameStateMultiplayerBattle>(GameState.Get());
    return Battle ? Battle->BattleBonusMgr : nullptr;
}

void UFDSBattleAuthority::ClearBonuses()
{
    NextSlateMeasure = -1;
    SentSlateMeasure = -1;
    if (UBattleBonusMgr* Mgr = Bonuses())
    {
        Mgr->BattleBonusSlates.Reset();
        Mgr->_measureOfNextBonusSlate = 0;
    }
    for (FSlot& Slot : Slots)
    {
        if (Slot.State.IsValid() && Slot.Player.IsValid())
        {
            Slot.State->_battleBonusesCompleted.Reset();
            Slot.Player->ForceNetUpdate();
        }
    }
}

void UFDSBattleAuthority::DriveBonuses(int32 Measure)
{
    UBattleBonusMgr* Mgr = Bonuses();
    if (!Mgr)
    {
        return;
    }
    // Once the game has shown a set, an update from the server no longer changes it (FUN_140607590 locks that out); it
    // only switches on the downbeat where the new set starts (FUN_14060c760). So each set is sent two bars early,
    // which also covers the game counting downbeats one bar apart from us.
    if (NextSlateMeasure >= 0 && Measure >= NextSlateMeasure)
    {
        // The set has started: count down to the next one.
        if (Mgr->_measureOfNextBonusSlate == NextSlateMeasure && SentSlateMeasure == NextSlateMeasure)
        {
            NextSlateMeasure += SlateMeasures;
            Mgr->_measureOfNextBonusSlate = NextSlateMeasure;
            GameState->ForceNetUpdate();
        }
    }
    if (NextSlateMeasure >= 0 && (SentSlateMeasure == NextSlateMeasure || Measure < NextSlateMeasure - 2))
    {
        return;
    }
    if (NextSlateMeasure < 0)
    {
        NextSlateMeasure = Measure + 2;
    }
    const bool bBeginner = (Slots[0].State.IsValid() && Slots[0].State->_battleNumDiscs < NoviceDiscs) ||
        (Slots[1].State.IsValid() && Slots[1].State->_battleNumDiscs < NoviceDiscs);
    FBattleBonusSlate Slate;
    Slate.TickOfSlateStart = NextSlateMeasure * TicksPerBar;
    Slate.BattleBonusFilters = FDSBattleBonus::RollSlate(bBeginner);
    Mgr->BattleBonusSlates.Add(Slate);
    if (Mgr->BattleBonusSlates.Num() > 3)
    {
        Mgr->BattleBonusSlates.RemoveAt(0);
    }
    SentSlateMeasure = NextSlateMeasure;
    Mgr->_measureOfNextBonusSlate = NextSlateMeasure;
    GameState->ForceNetUpdate();
    for (const FBattleCelFilter& Filter : Slate.BattleBonusFilters)
    {
        UE_LOG(LogFDS, Display, TEXT("FDS: battle: bar %d request: type %d, instrument %d, genre %d, years %d, +%d"), NextSlateMeasure,
            static_cast<int32>(Filter.FilterTo), static_cast<int32>(Filter.Instrument), static_cast<int32>(Filter.Genre),
            static_cast<int32>(Filter.YearRange), Filter.PowerReward);
    }
}
