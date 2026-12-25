// The Battle mode session authority: FUSER's UBattleMultiplayerGameplayState server rules (EGS v1.4.2), on top of the
// lobby authority's clock, players and disc actions.

#pragma once

#include "CoreMinimal.h"
#include "FDSLobbyAuthority.h"
#include "HypeBattleTypes.h"
#include "HypeEnums.h"
#include "HypeNetTypes.h"
#include "FDSBattle.generated.h"

class UBattlePlayerState;

UCLASS()
class FUSERSERVER_API UFDSBattleAuthority : public UFDSLobbyAuthority
{
    GENERATED_BODY()

public:
    // FDS_BATTLE=1 (environment, set by fuserd) or -FDSBattle.
    static bool IsEnabled();

    virtual void OnPlayerJoined(AHypePlayerState* Player) override;
    virtual void OnPlayerLeft(AHypePlayerState* Player) override;
    virtual void OnSetDLCDownloadState(AHypePlayerState* Player, EDLCDownloadState State) override;
    virtual void OnBattleDeploySuperDrop(AHypePlayerState* Player) override;

protected:
    virtual void BuildStages() override;          // FUN_1406080a0
    virtual void SetStage(int32 Index) override;  // FUN_14060f140
    virtual void DriveStages() override;          // FUN_140604430 and FUN_14060b1e0

private:
    struct FSlot
    {
        TWeakObjectPtr<AHypePlayerState> Player;
        TWeakObjectPtr<UBattlePlayerState> State;
        bool bTaken = false; // a player joined this side; stays set if they leave
        int32 RoundsWon = 0;
    };
    FSlot Slots[2]; // PlayerA, PlayerB

    TSet<TWeakObjectPtr<AHypePlayerState>> DLCComplete;
    bool bDLCWaitExpired = false;
    float BothHereAt = -1.0f; // when the second player arrived
    void GiveSides();
    float SideAt[2] = { -1.0f, -1.0f }; // when each new player is told their side; see GiveSides
    bool bStageDone = false;
    bool bForfeit = false;
    float StageEnteredAt = 0.0f;
    float TestKnockoutSeconds = -1.0f; // FDS_BATTLE_TEST_KO: knock player B out this long into each round

    static EBattlePlayerLabel LabelOf(int32 Slot) { return Slot == 0 ? EBattlePlayerLabel::PlayerA : EBattlePlayerLabel::PlayerB; }
    void UpdateWaitingState();
    void StartRoundCountIn();
    void RollRoundMusic();
    void AwardRound(int32 WinnerSlot);
    void AwardMatch(int32 WinnerSlot, const TCHAR* Why);
    void PublishResults();
    // fuserd keeps the records (/fds/v1/battle/*). The ids and drop counts outlive a player who leaves.
    void FetchRecord(int32 SlotIndex);
    void SendResults(bool bRecord);
    void ShowResults(const TSharedPtr<class FJsonObject>& Reply);
    int32 UserIds[2] = {0, 0};
    int32 PerfectDownbeats[2] = {0, 0};
    int32 PerfectPhrases[2] = {0, 0};
    bool bMatchStarted = false;
    bool bResultsShown = false;

    // Damage. Deck tracks Deck0A..Deck3B (17..24) are power lanes 0..7: A's four decks, then B's.
    void ScoreDisc(int32 SlotIndex, const FMultiplayerActionItemEntry& Disc, int32 DropStartTick, int32 DropEndTick);
    void SetLanePower(int32 Lane, const struct FDeckPowerLevel& Power);
    void ClearPower();
    void DecayPower(int32 Tick);
    void SettlePower();
    void Attack();
    void ChargeSuperDrop(int32 SlotIndex, float Amount);
    int32 SideTotal(int32 SlotIndex) const;
    class UBattleTrackController* Tracks() const;
    TMap<FName, int32> DiscLastUsed[2]; // tick each disc last scored, for the staleness penalty
    int32 LastAttackMeasure = -1;
    int32 DecayedPower[8] = {}; // taken off each lane's disc since it landed
    int32 SettleValue[8] = {};  // the real power of a lane sent one too high, to be sent at SettleAt
    float SettleAt[8] = {-1.0f, -1.0f, -1.0f, -1.0f, -1.0f, -1.0f, -1.0f, -1.0f};

    // Bonus requests (UBattleBonusMgr) and the totals the results screen shows.
    class UBattleBonusMgr* Bonuses() const;
    void ClearBonuses();
    void DriveBonuses(int32 Measure);
    int32 NextSlateMeasure = -1; // the bar the next set of requests starts
    int32 SentSlateMeasure = -1; // the start bar of the last set sent
    int32 RequestsFulfilled[2] = {0, 0};
    int32 PerfectPickups[2] = {0, 0};
    FBattlePlayerSuperDropData BestSuperDrop[2];
    FString MatchId; // a new one per match, so fuserd counts each once

public:
    virtual void OnRecordAction(AHypePlayerState* Player, FMultiplayerActionItemEntry& Item) override;

protected:
    int32 NextStage() const;
};
