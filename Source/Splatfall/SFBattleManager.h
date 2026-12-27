#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Core/SFCore.h"
#include "SFSpellFX.h"
#include "SFBattleManager.generated.h"

class UNiagaraSystem;
class ASFUnitActor;
class ASFCameraPawn;
class UInstancedStaticMeshComponent;
class UMaterialInterface;
class UStaticMesh;
class UPointLightComponent;
class UProceduralMeshComponent;
class USFSplatComponent;
class USFAudioComponent;
class APostProcessVolume;

UENUM(BlueprintType)
enum class ESFState : uint8
{
	Title,
	StageSelect,
	Story,   // a story beat before or after a battle
	Results, // the score after a battle (or the ending)
	Camp, Roster, Learning,
	Prepare, // the party screen before a battle: check and change equipment
	Intro,
	TurnStart,
	Menu,
	SelectMove,
	SelectTarget,
	SelectFacing,
	Animating,
	EnemyThink,
	Over
};

struct FSFMenuEntry
{
	FString Label, Detail, Action; // Action: move, act, wait, status, attack, skills, ab:<id>
	bool bEnabled = true;
	int32 Lv = 0, MaxLv = 0, Mp = -1; // ability rows only
	FString Desc;
	int32 Known = 0; // highest rank this unit owns; Lv is the rank picked in the row
};

// What the HUD shows between attacker and target before you confirm (Final Fantasy Tactics style).
struct FSFRecipient
{
 int32 Unit = -1, Amount = 0, HpBefore = 0;
 bool bHeal = false, bBuff = false, bMiss = false, bLanded = false, bCritical = false;
 float ImpactAge = 0.f;

 // The rules apply HP immediately. Let each displayed gauge follow its own hit.
 float DisplayHp(int32 Current) const
 {
  if (!bLanded) return static_cast<float>(HpBefore);
  return FMath::Lerp(static_cast<float>(HpBefore), static_cast<float>(Current),
   FMath::SmoothStep(0.f, .42f, ImpactAge));
 }
};

struct FSFPreview
{
	bool bValid = false;
	int32 Target = -1;
	int32 Hit = 100;
	int32 Amount = 0;
	bool bHeal = false, bBuff = false;
	int32 Others = 0; // more units caught in the area
	FString Dir, Ability;
 TArray<FSFRecipient> Recipients;
 bool bCommitted = false;
 int32 ExpEarned = 0, JpEarned = 0, PreviousExp = 0, PreviousLevel = 1;
 float RewardAge = 0.f;
 FString LevelGains;
};

// What walking to the hovered tile will cost: fire on the way, a slide across ice.
struct FSFMovePreview
{
	bool bValid = false;
	int32 X = -1, Z = -1;
	int32 FireDamage = 0;
	bool bSlide = false;
	bool bLethal = false;
};

// Terrain kinds the painted tile material and the tile info window know about.
enum class ESFTerrain : uint8
{
	Lush,
	Grass,
	Earth,
	Rock,
	Stone,
	Sand,
	Water,
	Count
};

// How the last battle went, for the results screen.
struct FSFResults
{
	bool bVictory = false;
	bool bEnding = false; // the last chapter is done
	int32 Turns = 0;      // party turns taken
	int32 Dealt = 0, Taken = 0, Healed = 0;
	int32 Fallen = 0;     // party members knocked out
	TArray<FString> LevelUps;
	TArray<FString> Loot; // item ids found
};

// The status screen: one unit's stats, equipment and skills. Rows 0-3 are equipment slots, then the skills, then
// (before a battle only) the Begin button.
struct FSFStatusScreen
{
	bool bOpen = false;
	int32 Academy = 0, Row = 0, Armed = -1;
	bool bEdit = false; // before a battle: equipment can be changed
	int32 Unit = 0;
	int32 Sel = 0;
	bool bPicker = false; // choosing an item for slot Sel
	int32 PickSel = 0;
	TArray<FString> Picks; // item ids that fit; an empty string is "take it off"
	float Age = 0.f, UnitAge = 0.f; // for the opening and page-turn animations
};

struct FSFFloater
{
	FVector World = FVector::ZeroVector;
	FString Text, Sub;
	FLinearColor Color = FLinearColor::White;
	float Age = 0.f;
};

struct FSFFlash
{
	UPointLightComponent* Light = nullptr;
	float Age = 0.f, Life = 1.f, Attack = .03f, Peak = 1000.f;
};

struct FSFTimed
{
	float T = 0.f;
	TFunction<void()> Fn;
};

UCLASS()
class SPLATFALL_API ASFBattleManager : public AActor
{
	GENERATED_BODY()

public:
	ASFBattleManager();
	void DrawCastArt(UCanvas& Surface) const { SpellFX.DrawCastArt(Surface); }
#if !UE_BUILD_SHIPPING
	struct FLab
	{
		ESFLook Look = ESFLook::Hybrid, NextLook = ESFLook::Hybrid;
		int32 StudioPackages = 0;
		TArray<FString> Ids, Names;
		TArray<int32> Ranks;
		TArray<FVector> Homes;
		TSet<int32> Landed;
		TWeakObjectPtr<class UInstancedStaticMeshComponent> SquareTiles;
		TSharedPtr<sf::Battle> SquareBoard;
		TArray<sf::Step> SquareCells;
		TSet<int32> Ignites;
		bool SquareHit = false;
		int32 SquareAge = 0;
		int32 Surface = 0, Formation = 0, Peak = 0, Frames = 0, StageFrame = 0;
		float Clock = 0.f, Duration = 1.f, Rate = 1.f;
		double LastFrame = 0., MaxMs = 0., SumMs = 0.;
		bool Record = false, StepOnce = false;
		FString Session;
		int32 NextPick = 0, NextRank = 1;
		int32 BrowserPage = 0;
		bool Browsing = false;
		int32 Pick = 0, Rank = 1, Hits = 0, Expected = 0, Runs = 0, Failures = 0;
		float Hold = 0.f;
		bool Active = false, Playing = false, Queue = false, Loop = false, Auto = false;
		bool Cinema = true, HideUI = false, Exit = false, Capture = false;
	};
	FLab Lab;
	void OpenLab();
	void TickLab(float Dt);
	void CastLab();
	void DrawSquare(float Peak);
	void AgeSquare();
#endif
	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;

	UPROPERTY(EditAnywhere, Category = "Splatfall")
	bool bSpawnLightingRig = true;

	UPROPERTY(EditAnywhere, Category = "Splatfall")
	float TileSize = 100.f;

	UPROPERTY(EditAnywhere, Category = "Splatfall")
	float LevelHeight = 50.f;

	// Optional post-process material (see Shaders/ToonPostProcess.ush) added to the spawned post-process volume.
	UPROPERTY(EditAnywhere, Category = "Splatfall|FX")
	FString ToonPostProcessMaterial = TEXT("/Game/Splatfall/Materials/PP_Toon.PP_Toon");

	// Scales every spell light. Lumen + ray-traced shadows make these the scene's key lights during casts.
	UPROPERTY(EditAnywhere, Category = "Splatfall|FX")
	float SpellLightScale = 1.f;

	// Every spell, the materialise intro and death dissolves are drawn as Gaussian splats by this component.
	UPROPERTY(VisibleAnywhere, Category = "Splatfall|FX")
	TObjectPtr<USFSplatComponent> Splats;

	// Synthesised music and sound effects (no audio assets needed).
	UPROPERTY(VisibleAnywhere, Category = "Splatfall|Audio")
	TObjectPtr<USFAudioComponent> Audio;

	void ToggleMusic();

	// ---- campaign flow: title, story beats, results
	bool InScene() const { return State == ESFState::Title || State == ESFState::StageSelect || State == ESFState::Story || State == ESFState::Results; }
	void Advance();   // click / Enter on a scene
	void SkipScene(); // Esc: skip the rest of a story beat
	const sf::Stage& GetStage() const;
	int32 SelectedStage = 0;
 void OpenMap();
 void VisitCamp();
	int32 GetStageIndex() const { return StageIndex; }
	int32 GetStageCount() const;
	bool StoryIsOutro() const { return bOutro; }
	const sf::StoryLine* GetStoryLine() const;
	int32 GetStoryIndex() const { return StoryIdx; }
	float GetSceneAge() const { return SceneAge; }
	int32 SpeakerUnit() const; // unit index of the current line's speaker, -1 for narration
	const FSFResults& GetResults() const { return Results; }

	// ---- input (from ASFPlayerController)
	void HoverTile(int32 X, int32 Z);
	void ClickTile(int32 X, int32 Z);
	void MenuSelect(int32 Index);
	void MenuMove(int32 Delta);
	void MenuHover(int32 Index);
	void MenuRank(int32 Index, int32 Rank); // pick the rank a spell row casts
	void MenuFilter(int32 Tag);
	void MenuFilterNext();
	bool HasRanks() const { return State == ESFState::Menu && MenuDepth == 2; }
	const TArray<int32>& GetMenuTags() const { return MenuTags; }
	int32 GetMenuTag() const { return MenuTag; }
	static FString TagLabel(int32 Tag);
	// The filters that split this list, 0 (all) first. Empty when no filter would help.
	static TArray<int32> UsefulTags(const std::vector<std::string>& Ids);
	void MenuConfirm();
	void MenuWait();
	void Cancel();
	void FacingRotate(int32 Delta);
	void FaceToward(const FVector2D& WorldDir); // pick the grid facing closest to a world direction
	bool IsFacing() const { return State == ESFState::SelectFacing; }
	bool WorldToTile(const FVector& World, int32& OutX, int32& OutZ) const;
	FVector TileTop(int32 X, int32 Z) const;

	// ---- read by ASFHUD
	TArray<FVector3f> WhiteTiles;
	FLinearColor WhiteColor = FLinearColor::White;
	TArray<FIntPoint> StormRoute;
	bool bIceRoute = false;
	const sf::Battle& GetBattle() const { return Battle; }
	ESFState GetState() const { return State; }
	int32 GetActive() const { return Active; }
	const TArray<FSFMenuEntry>& GetMenu() const { return Menu; }
	int32 GetMenuSel() const { return MenuSel; }
	bool InSubMenu() const { return bSubMenu; }
	int32 GetMenuDepth() const { return MenuDepth; }
	const FString& GetMenuTitle() const { return MenuTitle; }
	bool IsStatusOpen() const { return Status.bOpen; }
	const FSFStatusScreen& GetStatus() const { return Status; }
	const sf::PartyGear& GetGear() const { return Gear; }
	bool AtCamp() const { return State == ESFState::Camp || State == ESFState::Roster || State == ESFState::Learning; }
	struct FCampMenu
	{
		enum { Party, Learn, Equipment, Inventory, Journal, Depart, Rows };
		enum { Inspect, Equip, Train, Leave, Actions };
		static constexpr int32 Card = 100, Back = 500;
		int32 Row = Party, Ally = 0, Action = Inspect, Scroll = 0;
		bool bOverlay = false;
		TArray<int32> Allies;
	};
	FCampMenu Camp;
	void CampMove(int32 Horizontal, int32 Vertical);
	struct FLesson
	{
		std::string Id;
		int32 Rank = 1, Cost = 0;
		bool Owned = false;
		bool Secret = false; // Resonance: the pair isn't worn, or the skill isn't made yet. No picture or numbers.
		bool Passive = false, Worn = false; // no spell behind it; Buy on an owned one puts it on or takes it off
		FString Title, Requirement, Description;
		sf::Resolved Ability;
	};
	struct FStudy
	{
		enum { Tab = 100, Prev = 200, Next, Buy, Accept, Cycle, Filter = 300, Rank = 400, Node = 500, TreeTab = 520, Grow = 600 };
		// 0 every spell, 3 mastery links, 2 Resonance, 4 ultimates, 1 passives.
		TArray<FLesson> Pages[5];
		int32 Page = 0, Pick = 0, First = 0; // Pick is a lesson; First is the first row on screen
		int32 Tag = 0; // sf::SkillTag the spell list is filtered by, 0 for all
		TArray<int32> Tags; // the filters worth showing, 0 (all) first
		bool Prompt = false;
		std::string Tree; // the skill whose upgrade page is open, or empty
		int32 Branch = 0, Step = 0;
	} Study;
	void OpenStudy(int32 Page = 0, int32 Pick = -1);
	void StudySelect(int32 Code, bool bConfirm);
	// Skill Tree page (SFSkillTree.cpp), opened from a skill in Learn
	std::vector<std::string> TreeSkills() const; // the owned skills of the shown ally that have a tree
	bool HasTree(const std::string& Id) const;
	void OpenTree(const std::string& Id);
	void TreeMove(int32 Horizontal, int32 Vertical);
	void TreeSelect(int32 Code, bool bConfirm);
	TArray<int32> StudyView() const; // one lesson per spell: the picked rank, or the next one to learn
	int32 StudyRows() const { return Study.Page == 0 ? 6 : 7; }
	bool CanStudy(const sf::Unit& U) const;
	void CampSelect(int32 Code, bool bConfirm);
	void CampBack();
	int32 StatusRows() const;
	void TrainingPage(int32 Page);
	void StatusMove(int32 Delta);     // up and down the rows (or the item list)
	void StatusTurn(int32 Delta);     // previous / next unit
	void StatusShow(int32 UnitIdx);
	void StatusHover(int32 Code);     // Code: a row, 100 + unit, 200 + item in the picker
	void StatusClick(int32 Code);
	void StatusConfirm();
	void StatusCancel();
	const FSFPreview& GetPreview() const { return Intent.bValid ? Intent : Preview; }
	// The next turns. While a clock spell is being aimed these are the turns the cast would leave.
	std::vector<int> TurnOrder(int32 Count) const;
	bool ForecastsTurns() const { return State == ESFState::SelectTarget && !TurnForecast.empty(); }
	const FSFMovePreview& GetMovePreview() const { return MovePreview; }
	// short description of the splat terrain on a tile ("Burning, 4 turns"), empty if none; Color gets its tint
	FString FieldLabel(int32 X, int32 Z, FLinearColor& Color) const;
	int32 GetHoverX() const { return HoverX; }
	int32 GetHoverZ() const { return HoverZ; }
	int32 GetFacingIndex() const { return FacingIdx; }
	static FIntPoint FacingDir(int32 Index);
	class ASFUnitActor* GetUnitActor(int32 Idx) const { return UnitActors.IsValidIndex(Idx) ? UnitActors[Idx].Get() : nullptr; }
	ESFTerrain TerrainAt(int32 X, int32 Z) const;
	static const TCHAR* TerrainName(ESFTerrain T);
	FString SkillsetName(const std::string& Cls) const;
	const FString& GetHint() const { return Hint; }
	const TArray<FSFFloater>& GetFloaters() const { return Floaters; }
	const FString& GetBanner() const { return Banner; }
	const FString& GetBannerSub() const { return BannerSub; }
	FString CutInUnit;
	FString ReactionIcon, ReactionName;
	float ReactionAge=99.f;
	static constexpr float CutInDuration = .55f;
	float CutInAge = 99.f;
	float GetBannerAge() const { return BannerAge; }
	const TArray<FString>& GetLog() const { return LogLines; }
	FVector UnitWorld(int32 Idx) const;
	FVector UnitHead(int32 Idx) const;
	bool UnitVisible(int32 Idx) const;

private:
	void StartStory(bool bInOutro);
	void BeginBattle();
	void ShowResults(bool bVictory);
	void ReloadForNextBattle();
	class USFGameInstance* Campaign() const;

	void BuildBoard();
	void SpawnUnits();
	void SpawnLightingRig();
	void RefreshHighlights();
	void StartNextTurn();
	void OpenMenu();
	void OpenCamp();
	void OpenPrepare();
	void OpenPicker();
	void ApplyPick();
	void SaveGear();
	void UpdateMoods();
	TFunction<void()> PerfSample;
	void RunPerf(); // -SFPerf: times the frame, then again with one feature off at a time
	void RunTour(); // -SFTour: plays itself through the screens and saves screenshots
	void OpenAct();
	void OpenMagic(bool Ultimates = false);
	FSFMenuEntry SkillRow(const std::string& Id, int32 Rank) const;
	void BeginFacing();
	void ConfirmFacing();
	void Sfx(FName Id, float Volume = 1.f);
	void BeginMove();
	void BeginTarget(const std::string& AbilityId, int32 Rank = 1);
	void UpdateTargetHint();
	void Execute(int32 CasterIdx, const sf::Resolved& Ab, int32 Tx, int32 Tz);
	float RainOver(const FSFFxCast& Fx, TFunction<void(int32)> Land);
	void ExecuteAttack(int32 CasterIdx, const sf::Resolved& Ab, int32 Tx, int32 Tz);
	void AfterPlayerAction();
	void EnemyAct();
	void FinishTurn();
	void AddFloater(int32 UnitIdx, const FString& Text, const FLinearColor& Color, const FString& Sub = FString());
	void AddLog(const FString& Line);
	void SetBanner(const FString& Big, const FString& Sub);
	void After(float Seconds, TFunction<void()> Fn) { Timers.Add({Seconds, MoveTemp(Fn)}); }
	void FlashLight(const FVector& Where, const FLinearColor& Color, float Peak, float Life, bool bShadows);
	void DissolveUnit(int32 Idx);
	FSFFxHit FxHit(int32 Idx) const;
	ASFCameraPawn* CameraPawn() const;
	TArray<FVector> PathWorld(const std::vector<sf::Step>& Path) const;
	TArray<bool> PathSlides(const sf::Unit& U, const std::vector<sf::Step>& Path) const;
	void MoveWithTerrain(int32 Idx, const std::vector<sf::Step>& Path); // animate, apply, report fire and ice
	void UpdateMovePreview();

	// splat terrain on the board: painted slabs plus living splats (embers, frost glints, holy motes)
	void BuildFieldLayers();
	void SyncFields(bool bFromSpell, int32 HitX = -1, int32 HitZ = -1);
	void TickFields(float Dt);
	void RebuildFieldInstances();
	void EmitFieldSplats(int32 Layer, int32 X, int32 Z, float Str, float Dt);
	void FieldBurst(int32 X, int32 Z, int32 Layer, bool bSteam);

	sf::Battle Battle;

	// One instance per cell for targeting, landing and residual fire.
	TWeakObjectPtr<UInstancedStaticMeshComponent> FireTiles;
	TSet<int32> FireArea, FireNotches;
	bool bFireCasting = false;
	float FirePeak = 0.f;
	void PreviewFire(const sf::Battle& Board, const std::vector<sf::Step>& Area);
	void DrawFire();
	void LandFire();
#if !UE_BUILD_SHIPPING
	TSharedPtr<sf::Battle> LabFireBoard;
	int32 LabFireAge = 0;
	void TestCombatWhite();
	void TestCombatStorm();
	void TestCombatFireball();
	void TestLandshaper();
#endif
	ESFState State = ESFState::Intro;
	int32 Active = -1;
	bool bMoved = false, bActed = false;
	TArray<FSFMenuEntry> Menu;
	int32 MenuSel = 0;
	bool bSubMenu = false;
	int32 MenuDepth = 0;
	bool bSecondKit = false; // the ability list shows the second class's skills
	FString MenuTitle;
	bool bUltimates = false;
	TArray<int32> MenuTags;
	int32 MenuTag = 0;
	FSFStatusScreen Status;
	sf::PartyGear Gear;
	int32 FacingIdx = 0;
	bool bFacingChosen = false;
	FSFPreview Preview, Intent;
	std::vector<int> TurnForecast; // turn order if the aimed Haste or Slow is cast, empty otherwise
 float ImpactReadTime = 0.f;
 void FillForecast(FSFPreview& Out, const sf::Unit& Caster, const sf::Resolved& Skill, int32 X, int32 Z, const std::vector<int>& Affected);
		FSFMovePreview MovePreview;
	int32 StageIndex = 0;
	bool bOutro = false;
	int32 StoryIdx = 0;
	float SceneAge = 0.f;   // time on the current scene / line (typewriter)
	bool bReloading = false;
	FSFResults Results;
	TArray<int32> PathKeys, PathFireKeys; // move preview dots
	TArray<float> FieldStr, FieldTarget;   // 3 layers (fire, ice, holy) x W x D, what the board shows
	// XY is the tile offset from the impact. Z is radius in tiles, negative when idle.
	UPROPERTY(Transient) TObjectPtr<UProceduralMeshComponent> RidgeCards;
	UPROPERTY(Transient) TArray<TObjectPtr<UNiagaraSystem>> RidgeBursts;
	void BuildRidge(UMaterialInterface* Mat);
	void TickRidge(float Dt);
	void RidgeBurst(int32 X, int32 Z, bool bSteam);
	float RidgeYaw = 999.f, ShowerAge = 0.f;
	TArray<FVector3f> ShowerCells;
	int32 BurstBudget = 4;
	bool bRidgeDirty = true;
	TArray<FVector3f> FieldWaves;
	bool bFieldsDirty = false;
	void UpdateFieldDetail(float Dt, bool bChanged);
	UPROPERTY(Transient)
	TObjectPtr<UProceduralMeshComponent> FieldDetail;
	UPROPERTY(Transient)
	TArray<TObjectPtr<UPointLightComponent>> HeatLights;
	float DetailTime = 0.f;
	uint32 DetailSeed = 0;
	bool bLiveCoals = false;
	TArray<ESFTerrain> Terrain;
	sf::Resolved Targeting;
	sf::AIPlan Plan;
	FString Hint, Banner, BannerSub;
	float BannerAge = 99.f;
	float WaitT = 0.f;
	TFunction<void()> AfterAnim;
	TArray<FSFTimed> Timers;
	TArray<FSFFloater> Floaters;
	TArray<FSFFlash> Flashes;
	TArray<FString> LogLines;
	int32 HoverX = -1, HoverZ = -1;
	TSet<int32> MoveSet, RangeSet, AoeSet;

	struct FOutlet { int32 X, Z, Instance, Faces; bool Frozen; };
	TArray<FOutlet> Outlets;
	bool bFallsDirty = true;
	void TickFalls();

	UPROPERTY()
	TArray<TObjectPtr<UInstancedStaticMeshComponent>> TileISMs;

	UPROPERTY()
	TArray<TObjectPtr<UInstancedStaticMeshComponent>> HighlightISMs; // move, range, aoe, cursor

	UPROPERTY()
	TArray<TObjectPtr<UInstancedStaticMeshComponent>> FieldISMs; // fire, ice, holy

	UPROPERTY()
	TArray<TObjectPtr<ASFUnitActor>> UnitActors;

	UPROPERTY()
	TObjectPtr<UStaticMesh> CubeMesh;
	UPROPERTY()
	TObjectPtr<UStaticMesh> SphereMesh;
	UPROPERTY()
	TObjectPtr<UStaticMesh> CylinderMesh;
	UPROPERTY()
	TObjectPtr<UStaticMesh> ConeMesh;
	UPROPERTY()
	TObjectPtr<UMaterialInterface> TileMaterial;
	UPROPERTY()
	TObjectPtr<UInstancedStaticMeshComponent> RockISM;
	UPROPERTY()
	TObjectPtr<UMaterialInterface> BaseMaterial;

	UPROPERTY()
	TObjectPtr<APostProcessVolume> PostVolume;

	FSFSpellFX SpellFX;
	TSet<int32> Dissolved;
};
