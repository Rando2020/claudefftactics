#include "SFBattleManager.h"
#include "SFHighlands.h"
#include <algorithm>
#include "Engine/Texture2D.h"
#include "UnrealClient.h"

#include "Components/DirectionalLightComponent.h"
#include "Components/ExponentialHeightFogComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/SkyAtmosphereComponent.h"
#include "Components/SkyLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/DirectionalLight.h"
#include "Engine/ExponentialHeightFog.h"
#include "Engine/PostProcessVolume.h"
#include "Engine/SkyLight.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/StaticMesh.h"
#include "EngineUtils.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Misc/ScopeExit.h"
#include "SFAudio.h"
#include "SFCameraPawn.h"
#include "SFGameInstance.h"
#include "SFSplatComponent.h"
#include "SFUnitActor.h"
#include "Splatfall.h"
#include "UObject/ConstructorHelpers.h"
#include <algorithm>

namespace
{
FString ToF(const std::string& In) { return FString(UTF8_TO_TCHAR(In.c_str())); }

const FLinearColor DmgColor(1.f, .93f, .78f), HealColor(.55f, 1.f, .65f), BuffColor(1.f, .85f, .45f), MissColor(.7f, .7f, .78f);
const FLinearColor FireTint(1.f, .52f, .2f), IceTint(.6f, .88f, 1.f), HolyTint(1.f, .86f, .45f);

// colour ramps for the splats that live on painted terrain (HDR, so bloom picks the hot ones up)
struct FFieldRamps
{
	FSplatRamp Ember, Smoke, Steam;
};
const FFieldRamps& FieldRamps()
{
	static FFieldRamps R = [] {
		FFieldRamps X;
		struct FStopC
		{
			float T;
			FLinearColor C;
		};
		auto Set = [](FSplatRamp& Rp, std::initializer_list<FStopC> Stops) {
			for (const FStopC& St : Stops)
			{
				Rp.T[Rp.Num] = St.T;
				Rp.C[Rp.Num] = St.C;
				++Rp.Num;
			}
		};
		Set(X.Ember, {{0.f, FLinearColor(5.f, 3.4f, 1.4f)}, {.3f, FLinearColor(3.6f, 1.2f, .25f)}, {.7f, FLinearColor(1.2f, .25f, .06f)}, {1.f, FLinearColor(.12f, .05f, .04f)}});
		Set(X.Smoke, {{0.f, FLinearColor(.2f, .16f, .13f)}, {1.f, FLinearColor(.06f, .05f, .05f)}});
		Set(X.Steam, {{0.f, FLinearColor(1.4f, 1.5f, 1.6f)}, {1.f, FLinearColor(.5f, .55f, .62f)}});
		return X;
	}();
	return R;
}
int32 FieldLayer(sf::Field F) { return F == sf::Field::Fire ? 0 : F == sf::Field::Ice ? 1 : F == sf::Field::Holy ? 2 : -1; }
} // namespace

ASFBattleManager::ASFBattleManager()
{
	PrimaryActorTick.bCanEverTick = true;
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	Splats = CreateDefaultSubobject<USFSplatComponent>(TEXT("Splats"));
	Splats->SetupAttachment(RootComponent);
	Audio = CreateDefaultSubobject<USFAudioComponent>(TEXT("Audio"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> CubeF(TEXT("/Engine/BasicShapes/Cube.Cube"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> SphereF(TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> CylF(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> ConeF(TEXT("/Engine/BasicShapes/Cone.Cone"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> MatF(TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
	CubeMesh = CubeF.Object;
	SphereMesh = SphereF.Object;
	CylinderMesh = CylF.Object;
	ConeMesh = ConeF.Object;
	BaseMaterial = MatF.Object;
}

// ------------------------------------------------------------------ setup
namespace
{
void RefreshScore(USFAudioComponent* Bank, const sf::Battle& Board)
{
	if (!Bank) return;
	int32 Fire = 0, Ice = 0, Holy = 0, Enemies = 0;
	bool bFallen = false;
	for (const auto& Row : Board.tiles)
		for (const auto& Tile : Row)
		{
			Fire += Tile.field == sf::Field::Fire;
			Ice += Tile.field == sf::Field::Ice;
			Holy += Tile.field == sf::Field::Holy;
		}
	for (const auto& Unit : Board.units)
	{
		if (Unit.team == sf::Team::Player && !Unit.alive) bFallen = true;
		if (Unit.team == sf::Team::Enemy && Unit.alive) ++Enemies;
	}
	Bank->UpdateScore(Fire, Ice, Holy, bFallen, Enemies == 1);
}
}

void ASFBattleManager::BeginPlay()
{
	Super::BeginPlay();
	USFGameInstance* GI = Campaign();
	StageIndex = GI ? FMath::Clamp(GI->StageIndex, 0, GetStageCount() - 1) : 0;
#if !UE_BUILD_SHIPPING
	if (FParse::Param(FCommandLine::Get(), TEXT("FXLab")) || FParse::Param(FCommandLine::Get(), TEXT("FXSuite")))
	{
		int32 BoardNumber = 1;
		FParse::Value(FCommandLine::Get(), TEXT("FXBoard="), BoardNumber);
		StageIndex = FMath::Clamp(BoardNumber, 1, GetStageCount()) - 1;
	}
#endif
#if !UE_BUILD_SHIPPING
	int32 TourChapter = 0;
	if (FParse::Value(FCommandLine::Get(), TEXT("SFChapter="), TourChapter)) StageIndex = FMath::Clamp(TourChapter, 1, GetStageCount()) - 1;
#endif
	if (GI) GI->PartyXpAtStart = GI->PartyXp;
	Gear = GI ? GI->Gear : sf::StartingGear();
	Battle = sf::Battle::FromStage(GetStage(), static_cast<uint32_t>(FMath::Rand()), GI ? &GI->PartyXp : nullptr, GI ? &GI->Gear : nullptr);
	if (bSpawnLightingRig) SpawnLightingRig();
	BuildBoard();
	SpawnUnits();
	SyncFields(false);
	FieldStr = FieldTarget;
	bFieldsDirty = true;
	SpellFX.Init(this, Splats, PostVolume, [this](float A) { if (ASFCameraPawn* Cam = CameraPawn()) Cam->Shake(A); });

	for (int32 i = 0; i < UnitActors.Num(); ++i) UnitActors[i]->SetShown(false);
	bool bSkillPreview = false;
#if !UE_BUILD_SHIPPING
	bSkillPreview = FParse::Param(FCommandLine::Get(), TEXT("SkillPreview")); // spell showcase: straight to the board
#endif
#if !UE_BUILD_SHIPPING
	if (FParse::Param(FCommandLine::Get(), TEXT("FXLab")) || FParse::Param(FCommandLine::Get(), TEXT("FXSuite")))
	{
		OpenLab();
		if (Lab.Active) return;
	}
	// Isolated menu smoke test. No writes to the campaign or live combat.
	const bool KnightPreview = FParse::Param(FCommandLine::Get(), TEXT("KnightMasteryPreview"));
	const bool WhitePreview = FParse::Param(FCommandLine::Get(), TEXT("WhiteMasteryPreview"));
	if (KnightPreview || WhitePreview || FParse::Param(FCommandLine::Get(), TEXT("MasteryPreview")))
	{
		for (int32 I=0; I<UnitActors.Num(); ++I)
			if (Battle.units[I].cls == (KnightPreview ? "knight" : WhitePreview ? "cleric" : "mage") && Battle.units[I].team == sf::Team::Player) Active = I;
		if (Active >= 0)
		{
			const auto Original = Battle.units[Active].job;
			auto& Mage = Battle.units[Active];
			Mage.job = {};
			Mage.job.jp = 100;
			OpenAct();
			OpenTree();
			for (int32 Pick : {0,1,6,9}) MenuSelect(Pick);
			const bool Passed = Mage.job.jp == 0 && Battle.Linked(Mage,KnightPreview ? "shockwave" : WhitePreview ? "renewal" : "fireball") && Battle.SpellLv(Mage,KnightPreview ? "earthbreaker" : WhitePreview ? "daybreak" : "sunfall") == 1;
			UE_LOG(LogTemp, Display, TEXT("MasteryPreview purchases=%d balance=%d"), int32(Passed), Mage.job.jp);
			Hint = KnightPreview ? TEXT("Vanguard and Guardian linked    /    Bulwark learned") : WhitePreview ? TEXT("Restoration and Divine linked    /    Grace learned") : TEXT("Fire and Ice linked    /    Steam learned");
			After(1.2f, [WhitePreview,KnightPreview] { FScreenshotRequest::RequestScreenshot(KnightPreview ? TEXT("KnightMastery.png") : WhitePreview ? TEXT("WhiteMastery.png") : TEXT("MasteryTree.png"),false,true); });
			Mage.job = Original;
			Results = FSFResults();
			After(2.f, [] { FPlatformMisc::RequestExit(false); });
			return;
		}
	}
#endif
	if (bSkillPreview)
	{
		StartStory(false); // materialises the cast
		BeginBattle();
	}
	else if (GI && GI->bShowTitle)
	{
		State = ESFState::Title;
		SceneAge = 0.f;
	}
	else StartStory(false);
#if !UE_BUILD_SHIPPING
	if (FParse::Param(FCommandLine::Get(), TEXT("SFTour")))
	{
		StartStory(false);
		RunTour();
	}
	if (State == ESFState::Title && Audio && FParse::Param(FCommandLine::Get(), TEXT("SoundLab"))) Audio->ToggleLab();
#endif
}

// ------------------------------------------------------------------ campaign flow
USFGameInstance* ASFBattleManager::Campaign() const { return Cast<USFGameInstance>(UGameplayStatics::GetGameInstance(this)); }
const sf::Stage& ASFBattleManager::GetStage() const { return sf::Stages()[FMath::Clamp(StageIndex, 0, GetStageCount() - 1)]; }
int32 ASFBattleManager::GetStageCount() const { return static_cast<int32>(sf::Stages().size()); }

const sf::StoryLine* ASFBattleManager::GetStoryLine() const
{
	const std::vector<sf::StoryLine>& Lines = bOutro ? GetStage().outro : GetStage().intro;
	return State == ESFState::Story && StoryIdx >= 0 && StoryIdx < static_cast<int32>(Lines.size()) ? &Lines[StoryIdx] : nullptr;
}

int32 ASFBattleManager::SpeakerUnit() const
{
	const sf::StoryLine* L = GetStoryLine();
	if (!L || !L->speaker[0]) return -1;
	for (int32 i = 0; i < static_cast<int32>(Battle.units.size()); ++i)
		if (Battle.units[i].name == L->speaker) return i;
	return -1;
}

void ASFBattleManager::StartStory(bool bInOutro)
{
	bOutro = bInOutro;
	StoryIdx = 0;
	SceneAge = 0.f;
	State = ESFState::Story;
	Hint.Reset();
	if (!bInOutro)
	{
		// the cast materialises out of splats while the story plays, so the speakers are on the board
		for (int32 i = 0; i < UnitActors.Num(); ++i)
			After(.35f + i * .14f, [this, i]() {
			TArray<FVector3f> Pts;
			TArray<FLinearColor> Cols;
			UnitActors[i]->SplatSamples(Pts, Cols);
			SpellFX.Materialize(Pts, Cols, .045f, FVector3f(UnitActors[i]->GetActorLocation() / 100.f), UnitActors[i]->IsPlayerSide());
				After(.86f, [this, i]() { UnitActors[i]->SetShown(true); });
			});
	}
	const std::vector<sf::StoryLine>& Lines = bOutro ? GetStage().outro : GetStage().intro;
	if (Lines.empty())
	{
		if (bOutro) ShowResults(true);
		else OpenPrepare();
		return;
	}
	const int32 Sp = SpeakerUnit();
	if (Sp >= 0)
		if (ASFCameraPawn* Cam = CameraPawn()) Cam->FocusOn(UnitWorld(Sp));
}

void ASFBattleManager::BeginBattle()
{
	if (Audio) Audio->EnterCombatMusic();
	const sf::Stage& St = GetStage();
	SetBanner(FString(UTF8_TO_TCHAR(St.title)).ToUpper(), FString(UTF8_TO_TCHAR(St.goal)));
	Results = FSFResults();
	State = ESFState::Intro;
	WaitT = 2.4f;
#if !UE_BUILD_SHIPPING
	// Opt-in showcase. Uses the live timeline without resolving damage or spending turns.
	if (FParse::Param(FCommandLine::Get(), TEXT("SkillPreview")) && UnitActors.Num() >= 4)
	{
		const TArray<FString> Spells = {TEXT("fireball"), TEXT("frost"), TEXT("chain"),
			TEXT("renewal"), TEXT("sanctuary"), TEXT("sunlance")};
		auto Count = MakeShared<int32>(0);
		for (int32 I = 0; I < Spells.Num(); ++I)
		{
			After(WaitT + I * 4.f, [this, I, Id = Spells[I], Count]()
			{
				const int32 Source = I < 3 ? 1 : 2;
				auto* CasterActor = UnitActors[Source].Get();
				FSFFxCast Demo;
				Demo.Id = Id;
				Demo.Lv = 3;
				Demo.CasterFeet = FVector3f(CasterActor->GetActorLocation() / 100.);
				Demo.CasterH = CasterActor->GetHeight() / 100.f;
				Demo.CasterClass = ToF(Battle.units[Source].cls);
				const int32 First = I == 3 || I == 4 ? 0 : 3;
				const int32 N = I == 2 ? FMath::Min(3, UnitActors.Num() - First) : 1;
				for (int32 J = First; J < First + N; ++J)
				{
					auto& H = Demo.Hits.AddDefaulted_GetRef();
					H.Unit = J;
					H.Feet = FVector3f(UnitActors[J]->GetActorLocation() / 100.);
					H.H = UnitActors[J]->GetHeight() / 100.f;
				}
				Demo.Target = Demo.Hits[0].Feet;
				Demo.AoeTiles.Add(Demo.Target);
				CasterActor->Cast(.8f, true);
				const float Length = SpellFX.Play(Demo, [this, Id, Count](int32 Hit)
				{
					++*Count;
					if (Hit == 0 && FParse::Param(FCommandLine::Get(), TEXT("CaptureSkillPreview")))
						After(Id == TEXT("chain") ? .075f : .28f, [Id] { FScreenshotRequest::RequestScreenshot(TEXT("Skill_") + Id + TEXT(".png"), false, true); });
					UE_LOG(LogTemp, Display, TEXT("SkillPreview %s impact %d"), *Id, Hit);
				});
				if (auto* Cam = CameraPawn())
					Cam->FrameSkill(FVector(Demo.CasterChest()) * 100., FVector(Demo.Target) * 100. + FVector(0,0,55), Length);
			});
		}
		WaitT += Spells.Num() * 4.f + 1.f;
		After(WaitT - .2f, [this, Count]()
		{
			UE_LOG(LogTemp, Display, TEXT("SkillPreview finished: %d hits, idle=%d"), *Count, int32(SpellFX.IsIdle()));
			if (FParse::Param(FCommandLine::Get(), TEXT("ExitAfterPreview"))) FPlatformMisc::RequestExit(false);
		});
	}
#endif
}

void ASFBattleManager::ShowResults(bool bVictory)
{
	Results.bVictory = bVictory;
	Results.bEnding = bVictory && StageIndex >= GetStageCount() - 1;
	Results.Fallen = 0;
	for (const sf::Unit& U : Battle.units)
		if (U.team == sf::Team::Player && !U.alive) ++Results.Fallen;
	CutInAge = 99.f;
	if (bVictory)
		for (const std::string& Id : GetStage().loot) Results.Loot.Add(ToF(Id));
	BannerAge = 99.f;
	State = ESFState::Results;
	SceneAge = 0.f;
	Hint.Reset();
}

void ASFBattleManager::Advance()
{
	if (bReloading) return;
	USFGameInstance* GI = Campaign();
	if (State == ESFState::Title)
	{
		if (SceneAge < .6f) return;
		if (GI) GI->bShowTitle = false;
		Sfx(TEXT("menu_open"));
		StartStory(false);
	}
	else if (State == ESFState::Story)
	{
		const sf::StoryLine* L = GetStoryLine();
		const float Typed = SceneAge * 48.f;
		if (L && Typed < static_cast<float>(FCString::Strlen(UTF8_TO_TCHAR(L->text)))) { SceneAge = 100.f; return; } // finish the line first
		Sfx(TEXT("menu_move"), .7f);
		++StoryIdx;
		SceneAge = 0.f;
		const std::vector<sf::StoryLine>& Lines = bOutro ? GetStage().outro : GetStage().intro;
		if (StoryIdx >= static_cast<int32>(Lines.size()))
		{
			if (bOutro) ShowResults(true);
			else OpenPrepare();
			return;
		}
		const int32 Sp = SpeakerUnit();
		if (Sp >= 0 && UnitVisible(Sp))
			if (ASFCameraPawn* Cam = CameraPawn()) Cam->FocusOn(UnitWorld(Sp));
	}
	else if (State == ESFState::Results)
	{
		if (SceneAge < .8f) return;
		Sfx(TEXT("menu_confirm"));
		if (GI)
		{
			if (Results.bVictory)
			{
				GI->PartyXp = Battle.CollectXP();
				Battle.CollectGear(GI->Gear);
				for (const std::string& Id : GetStage().loot) GI->Gear.bag.push_back(Id);
				if (Results.bEnding) GI->ResetRun();
				else ++GI->StageIndex;
			}
			else GI->PartyXp = GI->PartyXpAtStart; // a retry starts from what the party knew going in
		}
		ReloadForNextBattle();
	}
}

// ------------------------------------------------------------------ status screen and party preparation
void ASFBattleManager::OpenPrepare()
{
	State = ESFState::Prepare;
	Hint.Reset();
	Status = FSFStatusScreen();
	Status.bOpen = Status.bEdit = true;
	Sfx(TEXT("menu_confirm"));
}

int32 ASFBattleManager::StatusRows() const
{
	if (Status.Unit < 0 || Status.Unit >= static_cast<int32>(Battle.units.size())) return 0;
	return sf::SLOTS + static_cast<int32>(Battle.units[Status.Unit].spells.size()) + (Status.bEdit ? 1 : 0);
}

void ASFBattleManager::StatusMove(int32 Delta)
{
	const int32 N = Status.bPicker ? Status.Picks.Num() : StatusRows();
	if (N <= 0) return;
	int32& S = Status.bPicker ? Status.PickSel : Status.Sel;
	S = (S + Delta + N) % N;
	Sfx(TEXT("menu_move"));
}

void ASFBattleManager::StatusShow(int32 UnitIdx)
{
	const int32 N = static_cast<int32>(Battle.units.size());
	if (UnitIdx < 0 || UnitIdx >= N || UnitIdx == Status.Unit) return;
	const bool bOnBegin = Status.bEdit && Status.Sel == StatusRows() - 1;
	Status.Unit = UnitIdx;
	Status.bPicker = false;
	Status.UnitAge = 0.f;
	Status.Sel = bOnBegin ? StatusRows() - 1 : FMath::Min(Status.Sel, StatusRows() - (Status.bEdit ? 2 : 1));
	Sfx(TEXT("menu_move"));
}

void ASFBattleManager::StatusTurn(int32 Delta)
{
	const int32 N = static_cast<int32>(Battle.units.size());
	int32 i = Status.Unit;
	for (int32 k = 0; k < N; ++k)
	{
		i = (i + Delta + N) % N;
		if (Battle.units[i].alive) break;
	}
	StatusShow(i);
}

void ASFBattleManager::StatusHover(int32 Code)
{
	if (Code >= 200)
	{
		if (Status.bPicker && Status.Picks.IsValidIndex(Code - 200) && Status.PickSel != Code - 200) { Status.PickSel = Code - 200; Sfx(TEXT("menu_move")); }
	}
	else if (Code >= 0 && Code < 100 && !Status.bPicker && Code < StatusRows() && Code != Status.Sel) { Status.Sel = Code; Sfx(TEXT("menu_move")); }
}

void ASFBattleManager::StatusClick(int32 Code)
{
	if (Code >= 200) { StatusHover(Code); StatusConfirm(); }
	else if (Code >= 100) StatusShow(Code - 100);
	else if (Status.bPicker) { Status.bPicker = false; Sfx(TEXT("menu_cancel")); }
	else if (Code >= 0) { StatusHover(Code); StatusConfirm(); }
}

void ASFBattleManager::StatusConfirm()
{
	if (Status.bPicker) { ApplyPick(); return; }
	if (!Status.bEdit) return; // in battle it's a page to read; Esc closes it
	if (Status.Sel == StatusRows() - 1)
	{
		SaveGear();
		Status.bOpen = false;
		Sfx(TEXT("menu_confirm"));
		BeginBattle();
	}
	else if (Status.Sel < sf::SLOTS) OpenPicker();
}

void ASFBattleManager::StatusCancel()
{
	if (Status.bPicker) { Status.bPicker = false; Sfx(TEXT("menu_cancel")); return; }
	if (Status.bEdit) { Status.Sel = StatusRows() - 1; Sfx(TEXT("menu_move")); return; } // Esc goes to Begin, it doesn't press it
	Status.bOpen = false;
	Sfx(TEXT("menu_cancel"));
}

void ASFBattleManager::OpenPicker()
{
	const sf::Unit& U = Battle.units[Status.Unit];
	if (U.team != sf::Team::Player) { Sfx(TEXT("menu_denied")); return; }
	Status.Picks.Reset();
	for (const std::string& Id : Gear.bag)
		if (const sf::Item* It = sf::FindItem(Id))
			if (static_cast<int32>(It->slot) == Status.Sel && sf::Battle::CanEquip(U, *It)) Status.Picks.Add(ToF(Id));
	if (!U.gear[Status.Sel].empty()) Status.Picks.Add(FString());
	if (Status.Picks.Num() == 0) { Sfx(TEXT("menu_denied")); return; }
	Status.bPicker = true;
	Status.PickSel = 0;
	Sfx(TEXT("menu_confirm"));
}

void ASFBattleManager::ApplyPick()
{
	if (!Status.Picks.IsValidIndex(Status.PickSel)) return;
	sf::Unit& U = Battle.units[Status.Unit];
	const std::string Id(TCHAR_TO_UTF8(*Status.Picks[Status.PickSel]));
	std::string Old;
	if (sf::Battle::Equip(U, Status.Sel, Id, &Old))
	{
		const auto It = std::find(Gear.bag.begin(), Gear.bag.end(), Id);
		if (!Id.empty() && It != Gear.bag.end()) Gear.bag.erase(It);
		if (!Old.empty()) Gear.bag.push_back(Old);
		U.hp = U.hpMax; // everyone starts the battle fresh
		U.mp = U.mpMax;
		SaveGear();
		Sfx(TEXT("buff"), .7f);
	}
	Status.bPicker = false;
}

void ASFBattleManager::SaveGear()
{
	Battle.CollectGear(Gear);
	if (USFGameInstance* GI = Campaign()) GI->Gear = Gear;
}

// the sprites show how a fight is going: kneeling when badly hurt, cheering after a win, a bright ring on their turn
void ASFBattleManager::UpdateMoods()
{
	sf::Team Winner = sf::Team::Player;
	const bool bWon = (State == ESFState::Over || State == ESFState::Results || (State == ESFState::Story && bOutro)) && Battle.Over(&Winner);
	const bool bTurn = State == ESFState::Menu || State == ESFState::SelectMove || State == ESFState::SelectTarget || State == ESFState::SelectFacing
		|| State == ESFState::EnemyThink || State == ESFState::Animating;
	for (int32 i = 0; i < UnitActors.Num(); ++i)
	{
		const sf::Unit& U = Battle.units[i];
		UnitActors[i]->SetMood(U.hp * 4 <= U.hpMax, bWon && U.team == Winner);
		UnitActors[i]->SetActiveTurn(bTurn && i == Active);
	}
}

// Dev only: -SFTour (with -SFChapter=1..3) walks through the screens on its own and saves a screenshot of each to Saved/Screenshots.
void ASFBattleManager::RunTour()
{
#if !UE_BUILD_SHIPPING
	auto Shot = [this](float At, const TCHAR* Name) { After(At, [Name] { FScreenshotRequest::RequestScreenshot(FString(TEXT("Tour_")) + Name + TEXT(".png"), true, false); }); };
	Shot(4.5f, TEXT("01_story"));
	After(5.f, [this] { OpenPrepare(); });
	Shot(6.5f, TEXT("02_prepare"));
	After(7.f, [this] { StatusTurn(1); Status.Sel = sf::SLOTS; });
	Shot(7.8f, TEXT("03_skill"));
	After(8.f, [this] { Status.Sel = sf::SLOTS + 17; });
	Shot(8.4f, TEXT("03_skill_locked"));
	After(8.6f, [this] { StatusTurn(-1); Status.Sel = 3; OpenPicker(); });
	Shot(9.8f, TEXT("04_picker"));
	After(10.2f, [this] { Status.PickSel = 0; ApplyPick(); });
	Shot(11.f, TEXT("05_equipped"));
	After(11.4f, [this] { StatusShow(static_cast<int32>(Battle.units.size()) - 1); Status.Sel = sf::SLOTS; });
	Shot(12.6f, TEXT("06_enemy"));
	After(13.f, [this] { Status.Sel = StatusRows() - 1; StatusConfirm(); });
	Shot(17.5f, TEXT("07_battle"));
	auto Close = [this](int32 Idx, float Zoom) {
		if (ASFCameraPawn* Cam = CameraPawn()) { Cam->Zoom(Zoom); Cam->FocusOn(UnitWorld(Idx) + FVector(0.f, 0.f, 60.f)); }
	};
	After(18.f, [this, Close] { for (int32 i = 0; i < UnitActors.Num(); ++i) UnitActors[i]->SetFacing(i % 2, 1 - i % 2); Close(0, .42f); });
	Shot(19.5f, TEXT("08_close"));
	After(20.f, [this] { UnitActors[0]->Lunge(UnitActors[0]->GetActorLocation() + FVector(0, 100, 0)); UnitActors[1]->Cast(1.f, true); UnitActors[2]->Cast(1.f, false); CutInUnit = TEXT("Aldric"); CutInAge = 0.f; });
	Shot(20.2f, TEXT("09_action_a"));
	Shot(20.42f, TEXT("09_action_b"));
	Shot(20.75f, TEXT("09_action_c"));
	After(21.5f, [this, Close] { Close(static_cast<int32>(UnitActors.Num()) - 1, 1.f); });
	Shot(23.5f, TEXT("10_enemy"));
	After(24.f, [this, Close] { UnitActors[0]->SetMood(true, false); Close(0, 1.f); if (ASFCameraPawn* Cam = CameraPawn()) Cam->RotateStep(2); });
	Shot(26.f, TEXT("10_behind"));
	After(26.5f, [this] { ShowResults(true); });
	Shot(29.f, TEXT("11_results"));
#endif
}

void ASFBattleManager::SkipScene()
{
	if (State != ESFState::Story) return;
	const std::vector<sf::StoryLine>& Lines = bOutro ? GetStage().outro : GetStage().intro;
	StoryIdx = FMath::Max(0, static_cast<int32>(Lines.size()) - 1);
	SceneAge = 100.f;
}

void ASFBattleManager::ReloadForNextBattle()
{
	bReloading = true;
	if (APlayerController* PC = UGameplayStatics::GetPlayerController(this, 0))
		if (PC->PlayerCameraManager) PC->PlayerCameraManager->StartCameraFade(0.f, 1.f, .6f, FLinearColor::Black, false, true);
	if (Audio) Audio->DuckMusic(.2f, 1.f);
	After(.7f, [this]() { UGameplayStatics::OpenLevel(this, FName(*UGameplayStatics::GetCurrentLevelName(this, true))); });
}

FVector ASFBattleManager::TileTop(int32 X, int32 Z) const
{
	const sf::Tile& T = Battle.tiles[Z][X];
	const float Top = T.water ? 22.f : 40.f + T.h * LevelHeight;
	return FVector((X - (sf::W - 1) * .5f) * TileSize, (Z - (sf::D - 1) * .5f) * TileSize, Top);
}

bool ASFBattleManager::WorldToTile(const FVector& World, int32& OutX, int32& OutZ) const
{
	OutX = FMath::RoundToInt(World.X / TileSize + (sf::W - 1) * .5f);
	OutZ = FMath::RoundToInt(World.Y / TileSize + (sf::D - 1) * .5f);
	return sf::Battle::InBounds(OutX, OutZ);
}

ESFTerrain ASFBattleManager::TerrainAt(int32 X, int32 Z) const
{
	if (!sf::Battle::InBounds(X, Z) || Terrain.Num() != sf::W * sf::D) return ESFTerrain::Grass;
	return Terrain[Z * sf::W + X];
}

const TCHAR* ASFBattleManager::TerrainName(ESFTerrain T)
{
	switch (T)
	{
	case ESFTerrain::Lush: return TEXT("Meadow");
	case ESFTerrain::Grass: return TEXT("Grass");
	case ESFTerrain::Earth: return TEXT("Earth");
	case ESFTerrain::Rock: return TEXT("Rocky Ground");
	case ESFTerrain::Stone: return TEXT("Stone");
	case ESFTerrain::Sand: return TEXT("Sand");
	case ESFTerrain::Water: return TEXT("Water");
	default: return TEXT("");
	}
}

static UTexture2D* MakeHighlandsTexture(int32 Kind, bool bWall, SFHighlands::Region Region)
{
	static_assert(static_cast<int32>(ESFTerrain::Count) == SFHighlands::Water + 1);
	const SFHighlands::Sheet Sheet(Kind, bWall, Region);
	UTexture2D* Tex = UTexture2D::CreateTransient(Sheet.Width, Sheet.Height, PF_B8G8R8A8);
	if (!Tex) return nullptr;
	Tex->SRGB = true;
	Tex->Filter = TF_Bilinear;
	auto& Data = Tex->GetPlatformData()->Mips[0].BulkData;
	void* Dest = Data.Lock(LOCK_READ_WRITE);
	FMemory::Memcpy(Dest, Sheet.Pixels.data(), Sheet.Pixels.size() * sizeof(uint32));
	Data.Unlock();
	Tex->UpdateResource();
	return Tex;
}

void ASFBattleManager::BuildBoard()
{
	using SFHighlands::Region;
	const char* StageId = GetStage().id;
	const Region Area = FCStringAnsi::Strcmp(StageId, "frozen_mere") == 0 ? Region::Mere
		: FCStringAnsi::Strcmp(StageId, "sunken_chapel") == 0 ? Region::Chapel : Region::Ridge;
	const bool bFrost = Area == Region::Mere;
	const bool bAbbey = Area == Region::Chapel;
	// terrain kinds: height decides the band, shores turn to sand
	Terrain.SetNum(sf::W * sf::D);
	for (int32 Z = 0; Z < sf::D; ++Z)
		for (int32 X = 0; X < sf::W; ++X)
		{
			const sf::Tile& T = Battle.tiles[Z][X];
			ESFTerrain K = T.water ? ESFTerrain::Water
				: T.h <= 0         ? ESFTerrain::Lush
				: T.h == 1         ? ESFTerrain::Grass
				: T.h == 2         ? ESFTerrain::Earth
				: T.h == 3         ? ESFTerrain::Rock
								   : ESFTerrain::Stone;
			if (!T.water && T.h <= 1)
			{
				const int32 Nx[4] = {1, -1, 0, 0}, Nz[4] = {0, 0, 1, -1};
				for (int32 n = 0; n < 4; ++n)
					if (sf::Battle::InBounds(X + Nx[n], Z + Nz[n]) && Battle.tiles[Z + Nz[n]][X + Nx[n]].water) K = ESFTerrain::Sand;
			}
			Terrain[Z * sf::W + X] = K;
			Battle.tiles[Z][X].grass = K == ESFTerrain::Grass || K == ESFTerrain::Lush;
		}

	// one painted-tile instance set per terrain kind; your own isometric art can replace the painting
	if (!TileMaterial) TileMaterial = SFMaterials::PaintedTile();
	struct FPal
	{
		const TCHAR *TopLight, *TopDark, *Side, *SideDark, *Accent;
		float AccentAmt;
	};
	// muted olive and warm stone, after the Final Fantasy Tactics remaster
	const FPal Pal[static_cast<int32>(ESFTerrain::Count)] = {
		{TEXT("#7f9a3a"), TEXT("#46591f"), TEXT("#958264"), TEXT("#4a3f30"), TEXT("#c9bf98"), .15f}, // Lush
		{TEXT("#8a9a40"), TEXT("#506024"), TEXT("#928062"), TEXT("#4a3f30"), TEXT("#c6bb94"), .25f}, // Grass
		{TEXT("#9d9a4e"), TEXT("#63612e"), TEXT("#8f7c5e"), TEXT("#483d2f"), TEXT("#c2b58e"), .45f}, // Earth
		{TEXT("#8f9150"), TEXT("#5b5d33"), TEXT("#8a7d66"), TEXT("#463f34"), TEXT("#bdb394"), .7f},  // Rock
		{TEXT("#9a9873"), TEXT("#666449"), TEXT("#8e8572"), TEXT("#4a453b"), TEXT("#c4bca0"), .9f},  // Stone
		{TEXT("#cdb985"), TEXT("#a08a5c"), TEXT("#9a8462"), TEXT("#5a4a36"), TEXT("#e2d4aa"), .3f},  // Sand
		{TEXT("#6d9aa4"), TEXT("#2a5060"), TEXT("#5e6e68"), TEXT("#2c3430"), TEXT("#ffffff"), .0f},  // Water
	};
	const TCHAR* KindKey[static_cast<int32>(ESFTerrain::Count)] = {TEXT("Lush"), TEXT("Grass"), TEXT("Earth"), TEXT("Rock"), TEXT("Stone"), TEXT("Sand"), TEXT("Water")};
	auto Hex = [](const TCHAR* H) { return FLinearColor::FromSRGBColor(FColor::FromHex(H)); };

	for (int32 k = 0; k < static_cast<int32>(ESFTerrain::Count); ++k)
	{
		UInstancedStaticMeshComponent* I = NewObject<UInstancedStaticMeshComponent>(this);
		I->SetStaticMesh(CubeMesh);
		I->SetupAttachment(RootComponent);
		I->SetNumCustomDataFloats(1);
		if (UMaterialInterface* Mat = TileMaterial ? TileMaterial.Get() : BaseMaterial.Get())
		{
			UMaterialInstanceDynamic* M = UMaterialInstanceDynamic::Create(Mat, this);
			M->SetVectorParameterValue(TEXT("TopLight"), bFrost ? Hex(TEXT("#abb9bd")) : bAbbey ? Hex(TEXT("#829072")) : Hex(Pal[k].TopLight));
			M->SetVectorParameterValue(TEXT("TopDark"), bFrost ? Hex(TEXT("#536278")) : bAbbey ? Hex(TEXT("#45584e")) : Hex(Pal[k].TopDark));
			M->SetVectorParameterValue(TEXT("Side"), Hex(Pal[k].Side));
			M->SetVectorParameterValue(TEXT("SideDark"), Hex(Pal[k].SideDark));
			M->SetVectorParameterValue(TEXT("Accent"), Hex(Pal[k].Accent));
			M->SetScalarParameterValue(TEXT("AccentAmt"), Pal[k].AccentAmt);
			M->SetScalarParameterValue(TEXT("Water"), k == static_cast<int32>(ESFTerrain::Water) ? 1.f : 0.f);
			M->SetScalarParameterValue(TEXT("Rims"), 1.f);
			M->SetVectorParameterValue(TEXT("Color"), Hex(Pal[k].TopLight)); // BasicShapeMaterial fallback
			// drop T_<Kind>_Top / T_<Kind>_Side textures into /Game/Splatfall/Tiles to paint tiles with your own art
			UTexture* TopTex = LoadObject<UTexture>(nullptr, *FString::Printf(TEXT("/Game/Splatfall/Tiles/T_%s_Top.T_%s_Top"), KindKey[k], KindKey[k]), nullptr, LOAD_NoWarn | LOAD_Quiet);
			UTexture* SideTex = LoadObject<UTexture>(nullptr, *FString::Printf(TEXT("/Game/Splatfall/Tiles/T_%s_Side.T_%s_Side"), KindKey[k], KindKey[k]), nullptr, LOAD_NoWarn | LOAD_Quiet);
			// Imported art uses one cell. Fallback sheets span four cells without seams.
			M->SetScalarParameterValue(TEXT("TopScale"), TopTex ? 1.f : .25f);
			M->SetScalarParameterValue(TEXT("SideScale"), SideTex ? 1.f : .25f);
			const bool bImportedTop = TopTex != nullptr;
			const bool bImportedSide = SideTex != nullptr;
			if (!TopTex) TopTex = MakeHighlandsTexture(k, false, Area);
			if (!SideTex) SideTex = MakeHighlandsTexture(k, true, Area);
			if (TopTex) M->SetTextureParameterValue(TEXT("TopTex"), TopTex);
			if (SideTex) M->SetTextureParameterValue(TEXT("SideTex"), SideTex);
			M->SetScalarParameterValue(TEXT("TopTexMix"), TopTex ? (bImportedTop ? 1.f : (Area == Region::Ridge ? .76f : .93f)) : 0.f);
			M->SetScalarParameterValue(TEXT("SideTexMix"), SideTex ? (bImportedSide ? 1.f : (Area == Region::Ridge ? .72f : .9f)) : 0.f);
			I->SetMaterial(0, M);
		}
		I->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
		I->SetCollisionResponseToAllChannels(ECR_Block);
		I->RegisterComponent();
		AddInstanceComponent(I);
		TileISMs.Add(I);
	}

	// rocks share the painted stone material (no tile grid on them)
	RockISM = NewObject<UInstancedStaticMeshComponent>(this);
	RockISM->SetStaticMesh(CubeMesh);
	RockISM->SetupAttachment(RootComponent);
	RockISM->SetNumCustomDataFloats(1);
	RockISM->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	RockISM->SetRenderCustomDepth(true);
	RockISM->SetCustomDepthStencilValue(1);
	if (TileMaterial)
	{
		const int32 k = static_cast<int32>(ESFTerrain::Stone);
		UMaterialInstanceDynamic* M = UMaterialInstanceDynamic::Create(TileMaterial, this);
		M->SetVectorParameterValue(TEXT("TopLight"), Hex(Pal[k].Accent));
		M->SetVectorParameterValue(TEXT("TopDark"), Hex(Pal[k].Side));
		M->SetVectorParameterValue(TEXT("Side"), Hex(Pal[k].Side));
		M->SetVectorParameterValue(TEXT("SideDark"), Hex(Pal[k].SideDark));
		M->SetVectorParameterValue(TEXT("Accent"), Hex(Pal[k].Accent));
		M->SetScalarParameterValue(TEXT("AccentAmt"), 1.f);
		M->SetScalarParameterValue(TEXT("Rims"), 0.f);
		RockISM->SetMaterial(0, M);
	}
	RockISM->RegisterComponent();
	AddInstanceComponent(RockISM);

	auto Prop = [this](UStaticMesh* Mesh, const FVector& At, const FRotator& Rot, const FVector& Scale, const FLinearColor& Color, bool bShadow = true) {
		UStaticMeshComponent* C = NewObject<UStaticMeshComponent>(this);
		C->SetStaticMesh(Mesh);
		C->SetupAttachment(RootComponent);
		C->SetRelativeLocation(At);
		C->SetRelativeRotation(Rot);
		C->SetRelativeScale3D(Scale);
		C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		C->SetCastShadow(bShadow);
		C->SetRenderCustomDepth(bShadow); // pixel-sprite pass; grass tufts and pebbles are too small for an outline
		C->SetCustomDepthStencilValue(1);
		if (BaseMaterial)
		{
			UMaterialInstanceDynamic* M = UMaterialInstanceDynamic::Create(BaseMaterial, this);
			M->SetVectorParameterValue(TEXT("Color"), Color);
			C->SetMaterial(0, M);
		}
		C->RegisterComponent();
		AddInstanceComponent(C);
	};

	const float Base = 700.f; // tall cliff walls, so the board reads as a diorama floating in the haze
	for (int32 Z = 0; Z < sf::D; ++Z)
	{
		for (int32 X = 0; X < sf::W; ++X)
		{
			const sf::Tile& T = Battle.tiles[Z][X];
			const ESFTerrain K = TerrainAt(X, Z);
			const FVector Top = TileTop(X, Z) - FVector(0, 0, T.water ? 12.f : 0.f);
			const float H = Top.Z + Base;
			const FTransform Xf(FRotator::ZeroRotator, FVector(Top.X, Top.Y, (Top.Z - Base) * .5f), FVector(TileSize / 100.f, TileSize / 100.f, H / 100.f));
			UInstancedStaticMeshComponent* I = TileISMs[static_cast<int32>(K)];
			const int32 Idx = I->AddInstance(Xf, false);
			I->SetCustomDataValue(Idx, 0, Top.Z / 100.f, false);

			// Only decorate exposed faces. Reuse the non-colliding rock batch
			// so ledges cannot intercept a click or alter the walkable surface.
			if (!T.water)
			{
				FRandomStream Faces(93 + X * 1619 + Z * 3571);
				const int32 DX[] = {1, 0, -1, 0}, DZ[] = {0, 1, 0, -1};
				for (int32 Edge = 0; Edge < 4; ++Edge)
				{
					const int32 Ex = X + DX[Edge], Ez = Z + DZ[Edge];
					const bool bOutside = !sf::Battle::InBounds(Ex, Ez);
					const bool bBank = !bOutside && Battle.tiles[Ez][Ex].water;
					const float Drop = bOutside ? 165.f : float(Top.Z - TileTop(Ex, Ez).Z);
					if (Drop < 15.f) continue;
					const FVector Out(DX[Edge], DZ[Edge], 0);
					const FVector Across(-Out.Y, Out.X, 0);
					const int32 Courses = FMath::Clamp(int32(Drop / 42.f), 1, 4);
					for (int32 Row = 0; Row < Courses; ++Row)
					{
						const int32 Count = bBank ? 3 : 2;
						const float Span = TileSize / Count;
						for (int32 Piece = 0; Piece < Count; ++Piece)
						{
							if (Faces.FRand() < .24f) continue;
							const float Thick = FMath::Min(Drop / Courses * .55f, Faces.FRandRange(12.f, 26.f));
							const float Offset = (Piece + .5f) * Span - .5f * TileSize;
							const FVector Pos = Top + Out * (TileSize * .5f - 2.f) + Across * Offset
								- FVector(0, 0, (Row + .55f) * Drop / Courses);
							const FVector Dim(Faces.FRandRange(.12f, .25f), Span * .0095f, Thick * .01f);
							const FRotator Tilt(0, Edge * 90.f + Faces.FRandRange(-6.f, 6.f), bBank ? 0.f : Faces.FRandRange(-5.f, 5.f));
							const int32 FaceId = RockISM->AddInstance(FTransform(Tilt, Pos, Dim), false);
							RockISM->SetCustomDataValue(FaceId, 0, float(Pos.Z + Thick * .5f) / 100.f, false);
						}
					}
				}
			}

			FRandomStream R(X * 7919 + Z * 104729 + 17);
			const FVector Center = TileTop(X, Z);
			if (T.tree)
			{
				const bool bPine = bFrost || T.h >= 3;
				const FLinearColor Trunk(.16f, .08f, .04f);
				Prop(CylinderMesh, Center + FVector(0, 0, 35), FRotator::ZeroRotator, FVector(.13f, .13f, .7f), Trunk);
				if (bPine)
				{
					for (int32 L = 0; L < 3; ++L)
						Prop(ConeMesh, Center + FVector(0, 0, 75 + L * 38), FRotator(0, R.FRandRange(0, 90), 0), FVector(.95f - L * .25f, .95f - L * .25f, .75f),
							bFrost ? FLinearColor(.1f + L * .12f, .2f + L * .13f, .22f + L * .14f) : FLinearColor(.05f + L * .02f, .22f + L * .05f, .1f));
				}
				else
				{
					const FLinearColor Leaf[3] = {FLinearColor(.06f, .26f, .05f), FLinearColor(.1f, .38f, .07f), FLinearColor(.2f, .5f, .1f)};
					Prop(SphereMesh, Center + FVector(0, 0, 108), FRotator::ZeroRotator, FVector(1.f, 1.f, .72f) * R.FRandRange(.9f, 1.08f), Leaf[0]);
					Prop(SphereMesh, Center + FVector(R.FRandRange(-18, -8), R.FRandRange(6, 16), 132), FRotator::ZeroRotator, FVector(.74f, .74f, .6f), Leaf[1]);
					Prop(SphereMesh, Center + FVector(R.FRandRange(6, 16), R.FRandRange(-14, -4), 150), FRotator::ZeroRotator, FVector(.5f, .5f, .44f), Leaf[2]);
				}
			}
			else if (T.crystal)
			{
				// faceted crystal cluster: stretched cubes turned on their edges, glowing past 1 so bloom catches them
				const FLinearColor Glow(.35f, 1.4f, 3.2f);
				Prop(CubeMesh, Center + FVector(0, 0, 42), FRotator(8, 45, 45), FVector(.16f, .16f, .85f), Glow);
				Prop(CubeMesh, Center + FVector(20, 10, 26), FRotator(-24, 20, 45), FVector(.11f, .11f, .55f), Glow * .8f);
				Prop(CubeMesh, Center + FVector(-16, -12, 22), FRotator(28, 70, 45), FVector(.09f, .09f, .45f), Glow * .7f);
			}
			else if (T.blocked)
			{
				// a couple of weathered stones in the same painted material as the cliffs, kept low
				auto Stone = [&](const FVector& At, const FVector& Size, float Yaw) {
					const FTransform Sx(FRotator(R.FRandRange(-8, 8), Yaw, R.FRandRange(-8, 8)), At + FVector(0, 0, Size.Z * 50.f), Size);
					const int32 Si = RockISM->AddInstance(Sx, false);
					RockISM->SetCustomDataValue(Si, 0, (At.Z + Size.Z * 100.f) / 100.f, false);
				};
				Stone(Center + FVector(R.FRandRange(-10, 10), R.FRandRange(-10, 10), -4), FVector(.5f, .42f, .34f), R.FRandRange(0, 90));
				Stone(Center + FVector(26, -22, -4), FVector(.24f, .22f, .18f), R.FRandRange(0, 90));
				if (R.FRand() < .5f) Stone(Center + FVector(-28, 20, -4), FVector(.18f, .2f, .13f), R.FRandRange(0, 90));
			}
			else if (!T.water && T.field == sf::Field::None && R.FRand() < (bAbbey ? .11f : bFrost ? .18f : .45f))
			{
				// little set dressing, kept low so it never hides a unit
				const int32 Kind = static_cast<int32>(K);
				if (!bAbbey && Kind <= static_cast<int32>(ESFTerrain::Earth))
				{
					for (int32 t = 0; t < 3; ++t)
					{
						const FVector P = Center + FVector(R.FRandRange(-38, 38), R.FRandRange(-38, 38), 6);
						for (int32 b = 0; b < 3; ++b)
							Prop(ConeMesh, P + FVector(b * 4 - 4, (b % 2) * 4, 0), FRotator(R.FRandRange(-18, 18), 0, R.FRandRange(-18, 18)), FVector(.05f, .05f, .16f),
								bFrost ? FLinearColor(.18f, .23f, .25f) : FLinearColor(.12f, .4f + b * .06f, .08f), false);
					}
					if (!bFrost && K == ESFTerrain::Lush)
						for (int32 f = 0; f < 3; ++f)
							Prop(SphereMesh, Center + FVector(R.FRandRange(-40, 40), R.FRandRange(-40, 40), 4), FRotator::ZeroRotator, FVector(.06f),
								f % 2 ? FLinearColor(1.f, .92f, .45f) : FLinearColor(1.f, .55f, .7f), false);
				}
				else
				{
					for (int32 pbl = 0; pbl < 3; ++pbl)
						Prop(CubeMesh, Center + FVector(R.FRandRange(-38, 38), R.FRandRange(-38, 38), 3), FRotator(R.FRandRange(-20, 20), R.FRandRange(0, 90), R.FRandRange(-20, 20)),
							FVector(R.FRandRange(.06f, .12f)), FLinearColor(.4f, .39f, .35f), false);
				}
			}
		}
	}

	// highlight slabs: move (blue), range (red), area (orange), cursor (white)
	UMaterialInterface* Glow = SFMaterials::TileHighlight();
	auto MakeHighlight = [this, Glow](const FLinearColor& Color) {
		UInstancedStaticMeshComponent* I = NewObject<UInstancedStaticMeshComponent>(this);
		I->SetStaticMesh(CubeMesh);
		I->SetupAttachment(RootComponent);
		if (UMaterialInterface* Mat = Glow ? Glow : BaseMaterial.Get())
		{
			UMaterialInstanceDynamic* M = UMaterialInstanceDynamic::Create(Mat, this);
			M->SetVectorParameterValue(TEXT("Color"), Color);
			M->SetScalarParameterValue(TEXT("Gain"), .7f); // a clean outline, not a wash over the ground
			I->SetMaterial(0, M);
		}
		I->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		I->SetCastShadow(false);
		I->RegisterComponent();
		AddInstanceComponent(I);
		return I;
	};
	// move (cool blue), range (yellow-green, like the remaster), area (orange), cursor (warm white)
	HighlightISMs.Add(MakeHighlight(FLinearColor(.25f, .62f, 1.f)));
	HighlightISMs.Add(MakeHighlight(FLinearColor(.62f, .9f, .1f)));
	HighlightISMs.Add(MakeHighlight(FLinearColor(1.f, .55f, .12f)));
	HighlightISMs.Add(MakeHighlight(FLinearColor(1.f, .9f, .62f)));
	// move preview: the route as a trail of dots, red where it crosses fire
	HighlightISMs.Add(MakeHighlight(FLinearColor(.9f, .95f, 1.f)));
	HighlightISMs.Add(MakeHighlight(FLinearColor(1.f, .3f, .1f)));
	BuildFieldLayers();
}

// ------------------------------------------------------------------ splat terrain on the board
void ASFBattleManager::BuildFieldLayers()
{
	FieldStr.Init(0.f, 3 * sf::W * sf::D);
	FieldTarget.Init(0.f, 3 * sf::W * sf::D);
	UMaterialInterface* Mat = SFMaterials::TileField();
	for (int32 L = 0; L < 3; ++L)
	{
		UInstancedStaticMeshComponent* I = NewObject<UInstancedStaticMeshComponent>(this);
		I->SetStaticMesh(CubeMesh);
		I->SetupAttachment(RootComponent);
		I->SetNumCustomDataFloats(7);
		if (Mat)
		{
			UMaterialInstanceDynamic* M = UMaterialInstanceDynamic::Create(Mat, this);
			M->SetScalarParameterValue(TEXT("Kind"), static_cast<float>(L));
			M->SetScalarParameterValue(TEXT("TileM"), TileSize / 100.f);
			I->SetMaterial(0, M);
		}
		I->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		I->SetCastShadow(false);
		I->RegisterComponent();
		AddInstanceComponent(I);
		FieldISMs.Add(I);
	}
}

void ASFBattleManager::SyncFields(bool bFromSpell)
{
	RefreshScore(Audio.Get(), Battle);
	if (FieldTarget.Num() != 3 * sf::W * sf::D) return;
	const int32 N = sf::W * sf::D;
	for (int32 Z = 0; Z < sf::D; ++Z)
		for (int32 X = 0; X < sf::W; ++X)
		{
			const sf::Tile& T = Battle.tiles[Z][X];
			const int32 K = sf::Battle::Key(X, Z);
			const int32 Want = FieldLayer(T.field);
			// fields thin out over their last couple of turns, so you can see one is about to wear off
			const float Str = T.fieldTurns >= 3 ? 1.f : .5f + .17f * T.fieldTurns;
			for (int32 L = 0; L < 3; ++L)
			{
				float& Tg = FieldTarget[L * N + K];
				const float Next = L == Want ? Str : 0.f;
				// a spell that wipes a field (fire meeting ice) bursts into steam
				if (bFromSpell && Tg > 0.f && Next <= 0.f) FieldBurst(X, Z, L);
				if (bFromSpell && Tg <= 0.f && Next > 0.f) FieldBurst(X, Z, L);
				Tg = Next;
			}
		}
}

void ASFBattleManager::FieldBurst(int32 X, int32 Z, int32 Layer)
{
	if (!Splats) return;
	const FVector3f C(TileTop(X, Z) / 100.f);
	const float Tm = TileSize / 100.f;
	const FFieldRamps& R = FieldRamps();
	const bool bSteam = Layer < 2 && FieldTarget[Layer * sf::W * sf::D + sf::Battle::Key(X, Z)] > 0.f; // field going away
	for (int32 i = 0; i < 10; ++i)
	{
		const FVector3f P = C + FVector3f(FMath::FRandRange(-.4f, .4f) * Tm, FMath::FRandRange(-.4f, .4f) * Tm, .04f);
		if (bSteam)
			Splats->Add(FSplat(P).Vel(FVector3f(FMath::FRandRange(-.15f, .15f), FMath::FRandRange(-.15f, .15f), FMath::FRandRange(.5f, 1.f))).Damp(1.2f)
							.Lifetime(FMath::FRandRange(.9f, 1.5f)).Rad(.08f, .3f).WithRamp(R.Steam).Alpha(.3f).Fade(.1f, .6f));
		else if (Layer == 0)
			Splats->Add(FSplat(P).Vel(FVector3f(FMath::FRandRange(-.3f, .3f), FMath::FRandRange(-.3f, .3f), FMath::FRandRange(.6f, 1.4f))).Grav(-.6f)
							.Lifetime(FMath::FRandRange(.4f, .8f)).Rad(.03f, .015f).WithRamp(R.Ember).Flicker(.4f).Fade(.02f, .5f));
		else if (Layer == 1)
			Splats->Add(FSplat(P).Lifetime(FMath::FRandRange(.3f, .6f)).Delay(FMath::FRandRange(0.f, .3f)).Rad(.035f, 0.f)
							.Color(FLinearColor(2.6f, 3.2f, 3.8f)).Alpha(.9f).Fade(.15f, .6f));
		else
			Splats->Add(FSplat(P).Vel(FVector3f(0.f, 0.f, FMath::FRandRange(.3f, .7f))).Lifetime(FMath::FRandRange(.8f, 1.4f)).Rad(.03f, .01f)
							.Color(FLinearColor(2.6f, 2.f, .8f)).Alpha(.85f).Fade(.1f, .6f));
	}
}

void ASFBattleManager::TickFields(float Dt)
{
	if (FieldStr.Num() != FieldTarget.Num() || FieldStr.Num() == 0) return;
	const int32 N = sf::W * sf::D;
	for (int32 i = 0; i < FieldStr.Num(); ++i)
	{
		float& S = FieldStr[i];
		const float Tg = FieldTarget[i];
		if (S == Tg) continue;
		const float Rate = Tg > S ? 2.2f : 1.4f; // paint in quickly, wear off a little slower
		S = Tg > S ? FMath::Min(Tg, S + Rate * Dt) : FMath::Max(Tg, S - Rate * Dt);
		bFieldsDirty = true;
	}
	if (bFieldsDirty) RebuildFieldInstances();
	for (int32 L = 0; L < 3; ++L)
		for (int32 K = 0; K < N; ++K)
			if (FieldStr[L * N + K] > .02f) EmitFieldSplats(L, K % sf::W, K / sf::W, FieldStr[L * N + K], Dt);
}

void ASFBattleManager::RebuildFieldInstances()
{
	bFieldsDirty = false;
	if (FieldISMs.Num() < 3) return;
	const int32 N = sf::W * sf::D;
	auto Has = [this, N](int32 L, int32 X, int32 Z) {
		return sf::Battle::InBounds(X, Z) && FieldStr[L * N + sf::Battle::Key(X, Z)] > .05f ? 1.f : 0.f;
	};
	for (int32 L = 0; L < 3; ++L)
	{
		UInstancedStaticMeshComponent* I = FieldISMs[L];
		I->ClearInstances();
		for (int32 K = 0; K < N; ++K)
		{
			const float S = FieldStr[L * N + K];
			if (S <= .004f) continue;
			const int32 X = K % sf::W, Z = K / sf::W;
			const FVector Top = TileTop(X, Z);
			const int32 Idx = I->AddInstance(FTransform(FRotator::ZeroRotator, Top + FVector(0, 0, 1.2f), FVector(TileSize / 100.f, TileSize / 100.f, .01f)), false);
			const float Data[7] = {S, static_cast<float>(Top.X / 100.f), static_cast<float>(Top.Y / 100.f), Has(L, X + 1, Z), Has(L, X - 1, Z), Has(L, X, Z + 1), Has(L, X, Z - 1)};
			I->SetCustomData(Idx, TArrayView<const float>(Data, 7), false);
		}
		I->MarkRenderStateDirty();
	}
}

void ASFBattleManager::EmitFieldSplats(int32 Layer, int32 X, int32 Z, float Str, float Dt)
{
	if (!Splats) return;
	const FVector3f C(TileTop(X, Z) / 100.f);
	const float Tm = TileSize / 100.f;
	const FFieldRamps& R = FieldRamps();
	auto Chance = [Dt, Str](float PerSecond) { return FMath::FRand() < PerSecond * Dt * Str; };
	auto Spot = [&C, Tm](float Lift) { return C + FVector3f(FMath::FRandRange(-.42f, .42f) * Tm, FMath::FRandRange(-.42f, .42f) * Tm, Lift); };
	if (Layer == 0)
	{
		if (Chance(9.f)) // embers drifting up off the scorch
			Splats->Add(FSplat(Spot(.03f)).Vel(FVector3f(FMath::FRandRange(-.08f, .08f), FMath::FRandRange(-.08f, .08f), FMath::FRandRange(.45f, 1.f)))
							.Lifetime(FMath::FRandRange(.6f, 1.1f)).Rad(.02f, .01f).WithRamp(R.Ember).Flicker(.5f).Fade(.05f, .5f));
		if (Chance(4.f)) // low flame licks
			Splats->Add(FSplat(Spot(.02f)).Vel(FVector3f(0.f, 0.f, FMath::FRandRange(.5f, .8f))).Damp(1.5f)
							.Lifetime(FMath::FRandRange(.35f, .55f)).Rad(.055f, .02f).Stretch(2.2f, 1).WithRamp(R.Ember).Alpha(.7f).Flicker(.3f).Fade(.08f, .5f));
		if (Chance(1.2f)) // a thin smoke
			Splats->Add(FSplat(Spot(.15f)).Vel(FVector3f(FMath::FRandRange(-.05f, .05f), FMath::FRandRange(-.05f, .05f), .32f))
							.Lifetime(FMath::FRandRange(1.4f, 2.f)).Rad(.06f, .2f).WithRamp(R.Smoke).Alpha(.22f).Fade(.2f, .6f));
	}
	else if (Layer == 1)
	{
		if (Chance(2.5f)) // frost glints
			Splats->Add(FSplat(Spot(.02f)).Lifetime(FMath::FRandRange(.25f, .45f)).Rad(.018f, 0.f).Color(FLinearColor(2.5f, 3.f, 3.6f)).Alpha(.9f).Fade(.3f, .6f));
		if (Chance(1.3f)) // cold mist hugging the ice
			Splats->Add(FSplat(Spot(.06f)).Vel(FVector3f(FMath::FRandRange(-.06f, .06f), FMath::FRandRange(-.06f, .06f), .03f))
							.Lifetime(FMath::FRandRange(1.8f, 2.6f)).Rad(.12f, .24f).Color(FLinearColor(.6f, .8f, 1.f)).Alpha(.1f).Fade(.3f, .6f));
	}
	else if (Chance(3.f)) // golden motes rising from holy ground
		Splats->Add(FSplat(Spot(.03f)).Vel(FVector3f(0.f, 0.f, FMath::FRandRange(.18f, .35f)))
						.Lifetime(FMath::FRandRange(1.4f, 2.2f)).Rad(.024f, .01f).Color(FLinearColor(2.4f, 1.9f, .8f)).Alpha(.85f).Fade(.15f, .55f)
						.Motion(ESplatFn::Sway).Param(0, FMath::FRandRange(0.f, 6.28f)).Param(1, 1.6f).Param(2, .07f));
}

FString ASFBattleManager::FieldLabel(int32 X, int32 Z, FLinearColor& Color) const
{
	if (!sf::Battle::InBounds(X, Z)) return FString();
	const sf::Tile& T = Battle.tiles[Z][X];
	const FString Turns = T.fieldTurns > 200 ? FString(TEXT("lasting")) : FString::Printf(TEXT("%d turn%s"), T.fieldTurns, T.fieldTurns == 1 ? TEXT("") : TEXT("s"));
	switch (T.field)
	{
	case sf::Field::Fire:
		Color = FireTint;
		return FString::Printf(TEXT("Fire  \u00B7  burns %d  \u00B7  %s"), T.fieldPower, *Turns);
	case sf::Field::Ice:
		Color = IceTint;
		return FString::Printf(TEXT("Ice  \u00B7  slides  \u00B7  %s"), *Turns);
	case sf::Field::Holy:
		Color = HolyTint;
		return FString::Printf(TEXT("Holy ground  \u00B7  +%d %s  \u00B7  %s"), T.fieldPower, T.fieldTeam == sf::Team::Player ? TEXT("allies") : TEXT("foes"), *Turns);
	default:
		return FString();
	}
}

TArray<bool> ASFBattleManager::PathSlides(const sf::Unit& U, const std::vector<sf::Step>& Path) const
{
	TArray<bool> Out;
	Out.Init(false, static_cast<int32>(Path.size()));
	for (size_t i = 1; i < Path.size(); ++i)
	{
		const sf::Step& A = Path[i - 1];
		const sf::Step B0 = i >= 2 ? Path[i - 2] : sf::Step{U.x, U.z};
		const bool bSameDir = Path[i].x - A.x == A.x - B0.x && Path[i].z - A.z == A.z - B0.z;
		Out[static_cast<int32>(i)] = !U.sureFooted && Battle.tiles[A.z][A.x].field == sf::Field::Ice && bSameDir;
	}
	return Out;
}

void ASFBattleManager::MoveWithTerrain(int32 Idx, const std::vector<sf::Step>& Path)
{
	sf::Unit& U = Battle.units[Idx];
	const TArray<bool> Slides = PathSlides(U, Path);
	float Travel = 0.f;
	for (bool b : Slides) Travel += b ? .09f : .2f;
	UnitActors[Idx]->PlayPath(PathWorld(Path), Slides);
	const sf::MoveResult R = Battle.MoveUnit(U, Path);
	bMoved = true;
	if (R.counter)
	{
		(U.team==sf::Team::Player ? Results.Taken : Results.Dealt)+=R.counter;
		After(Travel,[this,Idx,Dmg=R.counter,Fell=R.died && !R.fireDamage] {
			AddFloater(Idx,FString::FromInt(Dmg),DmgColor,TEXT("SENTINEL"));
			Sfx(TEXT("hit"));
			if (Fell) DissolveUnit(Idx);
		});
	}
	if (R.slid) After(FMath::Max(.1f, Travel * .5f), [this, Idx]() { AddFloater(Idx, TEXT("SLIDE"), IceTint); Sfx(TEXT("ice"), .45f); });
	if (R.fireDamage > 0) (U.team == sf::Team::Player ? Results.Taken : Results.Dealt) += R.fireDamage;
	if (R.fireDamage > 0)
		After(Travel, [this, Idx, Dmg = R.fireDamage, bDied = R.died, Who = ToF(U.name)]() {
			AddFloater(Idx, FString::FromInt(Dmg), DmgColor, TEXT("FIRE"));
			UnitActors[Idx]->Flash();
			Sfx(TEXT("hit"), .7f);
			AddLog(FString::Printf(TEXT("%s walks through fire, -%d."), *Who, Dmg));
			if (bDied)
			{
				AddLog(FString::Printf(TEXT("%s is consumed by the flames."), *Who));
				After(.15f, [this, Idx]() { DissolveUnit(Idx); });
			}
		});
}

void ASFBattleManager::UpdateMovePreview()
{
	MovePreview = FSFMovePreview();
	PathKeys.Reset();
	PathFireKeys.Reset();
	if (State != ESFState::SelectMove || Active < 0) return;
	Hint = TEXT("Click a blue tile to move. Right-click or Esc to go back.");
	if (!MoveSet.Contains(sf::Battle::Key(HoverX, HoverZ))) return;
	const sf::Unit& U = Battle.units[Active];
	const std::vector<sf::Step> Path = Battle.PathTo(U, HoverX, HoverZ);
	if (Path.empty()) return;
	int32 FirePower = 0;
	for (const sf::Step& St : Path)
	{
		const sf::Tile& T = Battle.tiles[St.z][St.x];
		const int32 K = sf::Battle::Key(St.x, St.z);
		if (T.field == sf::Field::Fire && !U.fireproof)
		{
			PathFireKeys.Add(K);
			if (FirePower == 0) FirePower = T.fieldPower;
		}
		else PathKeys.Add(K);
	}
	for (bool b : PathSlides(U, Path)) MovePreview.bSlide |= b;
	MovePreview.bValid = true;
	MovePreview.X = HoverX;
	MovePreview.Z = HoverZ;
	MovePreview.FireDamage = FirePower > 0 ? (U.st.protect > 0 ? FMath::Max(1, FMath::RoundToInt(FirePower * .6f)) : FirePower) : 0;
	MovePreview.bLethal = MovePreview.FireDamage >= U.hp;
	FString Line = TEXT("Click to move here.");
	if (MovePreview.bSlide) Line += TEXT("  You'll slide across the ice.");
	if (MovePreview.FireDamage > 0) Line += FString::Printf(TEXT("  The path crosses fire: -%d HP%s."), MovePreview.FireDamage, MovePreview.bLethal ? TEXT(", enough to kill") : TEXT(""));
	Hint = Line;
}

void ASFBattleManager::SpawnUnits()
{
	UWorld* World = GetWorld();
	for (const sf::Unit& U : Battle.units)
	{
		FActorSpawnParameters P;
		P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		ASFUnitActor* A = World->SpawnActor<ASFUnitActor>(ASFUnitActor::StaticClass(), FTransform(TileTop(U.x, U.z)), P);
		A->Setup(U, 125.f * U.scale);
		A->SetFacing(U.fx, U.fz);
		UnitActors.Add(A);
	}
}

void ASFBattleManager::SpawnLightingRig()
{
	UWorld* World = GetWorld();
	bool bHasSun = false;
	for (TActorIterator<ADirectionalLight> It(World); It; ++It) bHasSun = true;
	FActorSpawnParameters P;
	P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	if (!bHasSun)
	{
		// late-afternoon sun; warm key light with a cool sky so spells read against it
		if (ADirectionalLight* Sun = World->SpawnActor<ADirectionalLight>(ADirectionalLight::StaticClass(), FTransform(FRotator(-32.f, -35.f, 0.f)), P))
		{
			Sun->SetMobility(EComponentMobility::Movable);
			if (UDirectionalLightComponent* L = Cast<UDirectionalLightComponent>(Sun->GetLightComponent()))
			{
				L->SetIntensity(7.f);
				L->SetLightColor(FLinearColor(1.f, .86f, .7f));
				L->SetAtmosphereSunLight(true);
				L->SetCastShadows(true);
			}
		}
		if (ASkyLight* Sky = World->SpawnActor<ASkyLight>(ASkyLight::StaticClass(), FTransform::Identity, P))
		{
			if (USkyLightComponent* SL = Sky->GetLightComponent())
			{
				SL->SetMobility(EComponentMobility::Movable);
				SL->bRealTimeCapture = true;
				SL->SetIntensity(1.f);
				SL->RecaptureSky();
			}
		}
		World->SpawnActor<ASkyAtmosphere>(ASkyAtmosphere::StaticClass(), FTransform::Identity, P);
	}
	{
		bool bHasFog = false;
		for (TActorIterator<AExponentialHeightFog> It(World); It; ++It) bHasFog = true;
		if (!bHasFog) World->SpawnActor<AExponentialHeightFog>(AExponentialHeightFog::StaticClass(), FTransform(FVector(0, 0, -200)), P);
	}
	// warm grey haze that swallows the sky and anything below the board, like the remaster's backdrop
	for (TActorIterator<AExponentialHeightFog> It(World); It; ++It)
	{
		if (UExponentialHeightFogComponent* F = It->GetComponent())
		{
			F->SetFogDensity(.14f);
			F->SetFogHeightFalloff(.0004f);
			F->SetFogInscatteringColor(FLinearColor(.34f, .31f, .26f));
			F->SetDirectionalInscatteringColor(FLinearColor(.25f, .2f, .14f));
			F->SetStartDistance(2900.f);
			F->SetFogMaxOpacity(1.f);
			F->SetVolumetricFog(false);
		}
	}
	// any big ground plane in the level would show through the haze under the cliffs
	for (TActorIterator<AStaticMeshActor> It(World); It; ++It)
	{
		FVector Origin, Extent;
		It->GetActorBounds(false, Origin, Extent);
		if (Extent.X > 3000.f || Extent.Y > 3000.f) It->SetActorHiddenInGame(true);
	}
	// the level's landscape too (the checkered ground): hide it and keep it out of the mouse traces
	for (TActorIterator<AActor> It(World); It; ++It)
	{
		if (It->GetClass()->GetName().Contains(TEXT("Landscape")))
		{
			It->SetActorHiddenInGame(true);
			It->SetActorEnableCollision(false);
		}
	}
	if (APostProcessVolume* PPV = World->SpawnActor<APostProcessVolume>(APostProcessVolume::StaticClass(), FTransform::Identity, P))
	{
		PostVolume = PPV;
		PPV->bUnbound = true;
		FPostProcessSettings& PS = PPV->Settings;
		PS.bOverride_DynamicGlobalIlluminationMethod = true;
		PS.DynamicGlobalIlluminationMethod = EDynamicGlobalIlluminationMethod::Lumen;
		PS.bOverride_ReflectionMethod = true;
		PS.ReflectionMethod = EReflectionMethod::Lumen;
		PS.bOverride_LumenFinalGatherQuality = true;
		PS.LumenFinalGatherQuality = 2.f;
		PS.bOverride_BloomIntensity = true;
		PS.BloomIntensity = .9f;
		PS.bOverride_AutoExposureBias = true;
		PS.AutoExposureBias = -.35f;
		// muted and warm, with a little grain, like a painted print
		PS.bOverride_ColorSaturation = true;
		PS.ColorSaturation = FVector4(.92f, .92f, .92f, 1.f);
		PS.bOverride_ColorContrast = true;
		PS.ColorContrast = FVector4(1.06f, 1.06f, 1.06f, 1.f);
		PS.bOverride_WhiteTemp = true;
		PS.WhiteTemp = 7000.f;
		PS.bOverride_VignetteIntensity = true;
		PS.VignetteIntensity = .55f;
		PS.bOverride_FilmGrainIntensity = true;
		PS.FilmGrainIntensity = .22f;
		if (UMaterialInterface* Toon = LoadObject<UMaterialInterface>(nullptr, *ToonPostProcessMaterial, nullptr, LOAD_NoWarn | LOAD_Quiet))
			PS.WeightedBlendables.Array.Add(FWeightedBlendable(1.f, Toon));
		// trees, rocks and crystals get an ink outline, to sit with the painted characters
		if (UMaterialInterface* Pixel = SFMaterials::PixelUnits())
		{
			PS.WeightedBlendables.Array.Add(FWeightedBlendable(1.f, Pixel));
		}
	}
}

// ------------------------------------------------------------------ helpers
FVector ASFBattleManager::UnitWorld(int32 Idx) const { return UnitActors.IsValidIndex(Idx) ? UnitActors[Idx]->GetActorLocation() : FVector::ZeroVector; }
FVector ASFBattleManager::UnitHead(int32 Idx) const { return UnitActors.IsValidIndex(Idx) ? UnitActors[Idx]->HeadTop() : FVector::ZeroVector; }
bool ASFBattleManager::UnitVisible(int32 Idx) const { return UnitActors.IsValidIndex(Idx) && !UnitActors[Idx]->IsHidden(); }

ASFCameraPawn* ASFBattleManager::CameraPawn() const { return Cast<ASFCameraPawn>(UGameplayStatics::GetPlayerPawn(this, 0)); }

TArray<FVector> ASFBattleManager::PathWorld(const std::vector<sf::Step>& Path) const
{
	TArray<FVector> Out;
	for (const sf::Step& St : Path) Out.Add(TileTop(St.x, St.z));
	return Out;
}

void ASFBattleManager::AddFloater(int32 UnitIdx, const FString& Text, const FLinearColor& Color, const FString& Sub)
{
	FSFFloater F;
	F.World = UnitHead(UnitIdx);
	F.Text = Text;
	F.Sub = Sub;
	F.Color = Color;
	Floaters.Add(F);
}

void ASFBattleManager::AddLog(const FString& Line)
{
	LogLines.Add(Line);
	while (LogLines.Num() > 7) LogLines.RemoveAt(0);
	UE_LOG(LogSplatfall, Log, TEXT("%s"), *Line);
}

void ASFBattleManager::SetBanner(const FString& Big, const FString& Sub)
{
	Banner = Big;
	BannerSub = Sub;
	BannerAge = 0.f;
}

void ASFBattleManager::FlashLight(const FVector& Where, const FLinearColor& Color, float Peak, float Life, bool bShadows)
{
	UPointLightComponent* L = NewObject<UPointLightComponent>(this);
	L->SetMobility(EComponentMobility::Movable);
	L->SetupAttachment(RootComponent);
	L->SetIntensityUnits(ELightUnits::Candelas);
	L->SetIntensity(0.f);
	L->SetAttenuationRadius(1100.f);
	L->SetLightColor(Color);
	L->SetCastShadows(bShadows);
	L->RegisterComponent();
	L->SetWorldLocation(Where);
	FSFFlash F;
	F.Light = L;
	F.Life = Life;
	F.Peak = Peak * SpellLightScale;
	Flashes.Add(F);
}

// ------------------------------------------------------------------ turn flow
void ASFBattleManager::StartNextTurn()
{
	sf::Team Winner = sf::Team::Player;
	if (Battle.Over(&Winner))
	{
		State = ESFState::Over;
		SetBanner(Winner == sf::Team::Player ? TEXT("VICTORY") : TEXT("DEFEAT"), Winner == sf::Team::Player ? TEXT("The field is yours") : TEXT("Your party has fallen"));
		Hint.Reset();
		const bool bWin = Winner == sf::Team::Player;
		After(2.6f, [this, bWin]() { if (bWin) StartStory(true); else ShowResults(false); });
		Sfx(Winner == sf::Team::Player ? FName(TEXT("victory")) : FName(TEXT("defeat")));
		if (Audio) Audio->FinishCombatMusic();
		return;
	}
	Active = Battle.NextTurn();
	sf::Unit& U = Battle.units[Active];
	if (U.team == sf::Team::Player) ++Results.Turns;
	Battle.BeginTurn(U);
	bMoved = bActed = false;
	bFacingChosen = false;
	Status.bOpen = false;
	Preview = FSFPreview();
	if (ASFCameraPawn* Cam = CameraPawn()) Cam->FocusOn(UnitWorld(Active));

	Sfx(U.team == sf::Team::Player ? FName(TEXT("turn_ally")) : FName(TEXT("turn_enemy")), .8f);
	const sf::TickResult TickRes = Battle.TickStatus(U);
	if (TickRes.burnDamage > 0) { AddFloater(Active, FString::FromInt(TickRes.burnDamage), DmgColor, TEXT("BURN")); UnitActors[Active]->Flash(); Sfx(TEXT("hit"), .7f); }
	if (TickRes.regenHeal > 0) { AddFloater(Active, FString::Printf(TEXT("+%d"), TickRes.regenHeal), HealColor, TEXT("REGEN")); Sfx(TEXT("heal"), .7f); }
	// standing on splat terrain: fire scorches, holy ground heals and washes Burn away
	if (TickRes.holyHeal > 0 || TickRes.cleansed)
	{
		AddFloater(Active, TickRes.holyHeal > 0 ? FString::Printf(TEXT("+%d"), TickRes.holyHeal) : TEXT("CLEANSED"), HolyTint, TickRes.cleansed && TickRes.holyHeal > 0 ? TEXT("HOLY  \u00B7  CLEANSED") : TEXT("HOLY"));
		Sfx(TEXT("heal"), .7f);
	}
	if (TickRes.fireDamage > 0) (U.team == sf::Team::Player ? Results.Taken : Results.Dealt) += TickRes.fireDamage;
	if (TickRes.holyHeal > 0 && U.team == sf::Team::Player) Results.Healed += TickRes.holyHeal;
	if (TickRes.fireDamage > 0)
	{
		After(TickRes.holyHeal > 0 ? .45f : 0.f, [this, Idx = Active, Dmg = TickRes.fireDamage]() {
			AddFloater(Idx, FString::FromInt(Dmg), DmgColor, TEXT("FIRE"));
			UnitActors[Idx]->Flash();
			Sfx(TEXT("hit"), .7f);
		});
	}
	const bool bGroundTick = TickRes.fireDamage > 0 || TickRes.holyHeal > 0 || TickRes.cleansed;
	if (TickRes.died)
	{
		DissolveUnit(Active);
		AddLog(FString::Printf(TEXT("%s burns away."), *ToF(U.name)));
		State = ESFState::TurnStart;
		WaitT = 1.f;
		return;
	}
	if (U.team == sf::Team::Player) OpenMenu();
	else
	{
		State = ESFState::EnemyThink;
		Hint = FString::Printf(TEXT("%s is thinking..."), *ToF(U.name));
		WaitT = (TickRes.burnDamage || TickRes.regenHeal || bGroundTick) ? 1.f : .5f;
	}
}

FString ASFBattleManager::SkillsetName(const std::string& Cls) const
{
	if (Cls == "knight") return TEXT("Arts of War");
	if (Cls == "mage") return TEXT("Black Magic");
	if (Cls == "cleric") return TEXT("White Magic");
	if (Cls == "goblin") return TEXT("Goblin Tricks");
	if (Cls == "brute") return TEXT("Brute Force");
	if (Cls == "hexer") return TEXT("Dark Arts");
	return TEXT("Skills");
}

// Final Fantasy Tactics order: Move, Act, Wait, Status. Act opens Attack and the job's skillset.
void ASFBattleManager::OpenMenu()
{
	const sf::Unit& U = Battle.units[Active];
	State = ESFState::Menu;
	bSubMenu = false;
	MenuDepth = 0;
	Status.bOpen = false;
	MenuTitle = ToF(U.name);
	Menu.Reset();
	Menu.Add({TEXT("Move"), TEXT(""), TEXT("move"), !bMoved && !Battle.units[Active].st.prison});
	Menu.Add({TEXT("Act"), TEXT(""), TEXT("act"), !bActed});
	Menu.Add({TEXT("Wait"), TEXT(""), TEXT("wait"), true});
	Menu.Add({TEXT("Status"), TEXT(""), TEXT("status"), true});
	MenuSel = 0;
	while (MenuSel < Menu.Num() - 1 && !Menu[MenuSel].bEnabled) ++MenuSel;
	MoveSet.Reset();
	RangeSet.Reset();
	AoeSet.Reset();
	Preview = FSFPreview();
	MovePreview = FSFMovePreview();
	PathKeys.Reset();
	PathFireKeys.Reset();
	Hint = FString::Printf(TEXT("%s's turn"), *ToF(U.name));
	RefreshHighlights();
}

void ASFBattleManager::OpenAct()
{
	const sf::Unit& U = Battle.units[Active];
	State = ESFState::Menu;
	bSubMenu = true;
	MenuDepth = 1;
	MenuTitle = FString::Printf(TEXT("Act    %d JP"), U.job.jp);
	Menu.Reset();
	Menu.Add({TEXT("Attack"), TEXT(""), TEXT("attack"), !bActed});
	if (!U.spells.empty()) Menu.Add({SkillsetName(U.cls), TEXT(""), TEXT("skills"), !bActed});
	for (const auto& Id : U.spells)
		if (!sf::Ultimate(Id) && !sf::Battlefield(Id) && sf::ElementFX(Id) != Id && Battle.SpellLv(U, Id)) { Menu.Add({TEXT("Variants"), TEXT(""), TEXT("variants"), !bActed}); break; }
	for (const auto& Id : U.spells)
		if ((!sf::Ultimate(Id) || sf::FocusCost(Id)==3) && !sf::Battlefield(Id) && Battle.LearnCost(U, Id)) { Menu.Add({TEXT("Learn"), TEXT(""), TEXT("learn"), !bActed}); break; }
	for (const auto& Id : U.spells)
		if (sf::Battlefield(Id) && Battle.SpellLv(U, Id)) { Menu.Add({TEXT("Field Arts"), TEXT(""), TEXT("arts"), !bActed}); break; }
	for (const auto& Id : U.spells)
		if (sf::Battlefield(Id) && Battle.LearnCost(U, Id)) { Menu.Add({TEXT("Learn Arts"), TEXT(""), TEXT("learnarts"), !bActed}); break; }
	if (U.cls == "mage" || U.cls == "cleric" || U.cls == "knight")
	{
		Menu.Add({TEXT("Skill Tree"), TEXT(""), TEXT("tree"), !bActed});
		for (const auto& Id : U.spells)
			if (sf::Ultimate(Id) && Battle.SpellLv(U,Id)) { Menu.Add({TEXT("Ultimates"), TEXT(""), TEXT("ultimate"), !bActed}); break; }
	}
	MenuSel = 0;
	RangeSet.Reset();
	AoeSet.Reset();
	Preview = FSFPreview();
	Hint = TEXT("Choose an action");
	RefreshHighlights();
}

void ASFBattleManager::OpenTree(int32 Selected)
{
	const auto& U = Battle.units[Active];
	MenuDepth = 3;
	const bool Knight = U.cls == "knight";
	const bool White = U.cls == "cleric";
	const char* KnightIds[] = {"shockwave","guard","runeblade","shockwave","guard","runeblade",
		"bulwark","aegis","onslaught","earthbreaker","bastion","prismatic"};
	const TCHAR* KnightPairs[] = {TEXT("Vanguard + Guardian"),TEXT("Guardian + Spellblade"),TEXT("Spellblade + Vanguard")};
	const TCHAR* KnightLinks[] = {TEXT("Bulwark"),TEXT("Aegis"),TEXT("Onslaught")};
	MenuTitle = FString::Printf(TEXT("%s    /    %d JP"),*SkillsetName(U.cls),U.job.jp);
	Menu.Reset();
	// Columns are elements. The third row links each column to its neighbour.
	const char* WhiteIds[] = {"renewal","sunlance","sanctuary","renewal","sunlance","sanctuary",
		"grace","vigil","refuge","daybreak","judgment","haven"};
	const TCHAR* WhitePairs[] = {TEXT("Restoration + Divine"),TEXT("Divine + Protection"),TEXT("Protection + Restoration")};
	const TCHAR* WhiteLinks[] = {TEXT("Grace"),TEXT("Vigil"),TEXT("Refuge")};
	const char* Ids[] = {"fireball","frost","chain","fireball","frost","chain",
		"steam","sleet","plasma","sunfall","winterhold","thundercrown"};
	const TCHAR* Pairs[] = {TEXT("Fire + Ice"),TEXT("Ice + Lightning"),TEXT("Lightning + Fire")};
	const TCHAR* Links[] = {TEXT("Steam"),TEXT("Sleet"),TEXT("Plasma")};
	for (int32 I=0; I<12; ++I)
	{
		const std::string Id = Knight ? KnightIds[I] : White ? WhiteIds[I] : Ids[I];
		const int32 Known = Battle.SpellLv(U,Id);
		const int32 Rank = I < 3 ? 2 : I < 6 ? 3 : 1;
		const bool Owned = Known >= Rank;
		const bool Ready = Known + 1 == Rank && Battle.Prerequisite(U,Id);
		const int32 Cost = Owned ? 0 : !Ready && Rank == 3 ? 50 : Battle.LearnCost(U,Id);
		FSFMenuEntry E;
		E.Action = FString(TEXT("buy:")) + ToF(Id);
		E.Lv = Rank;
		E.Mp = Cost;
		E.bEnabled = !Owned && Ready && U.job.jp >= Cost;
		E.Detail = Owned ? TEXT("Learned") : FString::Printf(TEXT("%s%d JP"),Ready ? TEXT("") : TEXT("Locked   "),Cost);
		if (sf::Mastery(Id))
		{
			E.Label = Knight ? KnightLinks[I-6] : White ? WhiteLinks[I-6] : Links[I-6];
			E.Desc = FString::Printf(TEXT("%s at II. Recover 2 MP per linked cast. Does not stack."),Knight ? KnightPairs[I-6] : White ? WhitePairs[I-6] : Pairs[I-6]);
		}
		else
		{
			const auto& Ability = sf::Abilities().at(Id);
			const auto& Level = Ability.levels[Rank-1];
			E.Label = ToF(Ability.name);
			if (Rank > 1) E.Label += Rank == 2 ? TEXT(" II") : TEXT(" III");
			E.Desc = FString::Printf(TEXT("%d MP    %s"),Level.mp,*ToF(Level.desc));
			if (!Owned && !Ready && Rank == 3) E.Desc = TEXT("Learn rank II first.    ") + E.Desc;
		}
		Menu.Add(E);
	}
	MenuSel = Selected;
	Hint = TEXT("Inspect a node, then click or press Enter to spend JP. Esc returns to Act.");
}

void ASFBattleManager::OpenMagic(bool Learn, bool Variants, bool Arts, bool Ultimates)
{
	const sf::Unit& U = Battle.units[Active];
	State = ESFState::Menu;
	bSubMenu = true;
	MenuDepth = 2;
	MenuTitle = FString::Printf(TEXT("%s    %d JP"), Ultimates ? TEXT("Ultimates") : Arts ? (Learn ? TEXT("Learn Arts") : TEXT("Field Arts")) : Learn ? TEXT("Learn") : Variants ? TEXT("Variants") : *SkillsetName(U.cls), U.job.jp);
	Menu.Reset();
	for (const std::string& Id : U.spells)
	{
		const auto& Ability = sf::Abilities().at(Id);
		const int32 Known = Battle.SpellLv(U, Id);
		const int32 Cost = Battle.LearnCost(U, Id);
		if (Ultimates != sf::Ultimate(Id) && !(Learn && sf::FocusCost(Id)==3)) continue;
		if (Arts != sf::Battlefield(Id) || (Learn && !Cost)) continue;
		if (!Ultimates && !Learn && !Arts && Variants != (sf::ElementFX(Id) != Id)) continue;
		for (int32 Rank = Learn ? Known + 1 : 1; Rank <= (Learn ? Known + 1 : Known); ++Rank)
		{
			const auto& Level = Ability.levels[Rank - 1];
			FString Label = ToF(Ability.name);
			if (Ability.levels.size() > 1) Label += Rank == 3 ? TEXT(" III") : Rank == 2 ? TEXT(" II") : TEXT(" I");
			FSFMenuEntry E{Label, TEXT(""), FString(Learn ? TEXT("buy:") : TEXT("ab:")) + ToF(Id),
				Learn ? U.job.jp >= Cost && Battle.Prerequisite(U,Id) : U.mp >= Level.mp && Battle.ReadyFocus(U,Id) && !(Ability.leap && U.st.prison)};
			E.Lv = Rank;
			E.MaxLv = static_cast<int32>(Ability.levels.size());
			E.Mp = Learn ? Cost : Level.mp;
			E.Desc = Learn ? FString::Printf(TEXT("%d MP   %s"), Level.mp, *ToF(Level.desc)) : ToF(Level.desc);
			if (Learn && !Battle.Prerequisite(U,Id))
				E.Desc = Id=="trinity" ? TEXT("Learn Prismatic Execution or Judgment first.") :
					FString::Printf(TEXT("Requires %s III or II with a mastery link."),*ToF(sf::Abilities().at(sf::ElementFX(Id)).name));
			else if (sf::FocusCost(Id)==3)
				E.Desc = (Id=="trinity" ? FString(TEXT("All meters full. ")) : FString(TEXT("3 charges. "))) + E.Desc;
			const auto School = sf::ElementFX(Id);
			if (!Learn && (Id=="runeblade" || Id=="prismatic")) E.Desc = ToF(Battle.AbFor(U,Id,Rank).desc);
			if (!Learn && School=="shockwave" && (Rank>=2 || Ultimates) && Battle.Concord(U,"chain")) E.Desc += TEXT("   Stormfront slows foes.");
			if (!Learn && School=="guard" && Battle.Concord(U,"sanctuary")) E.Desc += TEXT("   Lys adds Regen and longer Protect.");
			if (!Learn && Battle.Concord(U,School))
			{
				if (Id == "renewal") E.Desc += TEXT("   Thaw clears Slow and Prison.");
				if (School == "sunlance") E.Desc += TEXT("   Sunfire gives +30% vs burning foes.");
				if (School == "sanctuary") E.Desc += TEXT("   Stormguard restores 3 MP to allies.");
			}
			Menu.Add(E);
		}
	}
	MenuSel = 0;
	while (MenuSel < Menu.Num() - 1 && !Menu[MenuSel].bEnabled) ++MenuSel;
	RangeSet.Reset();
	AoeSet.Reset();
	Preview = FSFPreview();
	Hint = Learn ? TEXT("Spend JP to learn. No action required.") : TEXT("Choose an ability");
	RefreshHighlights();
}

FIntPoint ASFBattleManager::FacingDir(int32 Index)
{
	static const FIntPoint Dirs[4] = {FIntPoint(0, 1), FIntPoint(1, 0), FIntPoint(0, -1), FIntPoint(-1, 0)};
	return Dirs[((Index % 4) + 4) % 4];
}

void ASFBattleManager::BeginFacing()
{
	const sf::Unit& U = Battle.units[Active];
	State = ESFState::SelectFacing;
	bSubMenu = false;
	Status.bOpen = false;
	Menu.Reset();
	MoveSet.Reset();
	RangeSet.Reset();
	AoeSet.Reset();
	Preview = FSFPreview();
	FacingIdx = 0;
	for (int32 i = 0; i < 4; ++i)
		if (FacingDir(i) == FIntPoint(U.fx, U.fz)) FacingIdx = i;
	Hint = TEXT("Select direction to face");
	RefreshHighlights();
}

void ASFBattleManager::FaceToward(const FVector2D& WorldDir)
{
	if (State != ESFState::SelectFacing) return;
	// grid x runs along world X and grid z along world Y (see TileTop)
	int32 Best = FacingIdx;
	float BestDot = -2.f;
	for (int32 i = 0; i < 4; ++i)
	{
		const FIntPoint D = FacingDir(i);
		const float Dot = FVector2D(D.X, D.Y) | WorldDir.GetSafeNormal();
		if (Dot > BestDot) { BestDot = Dot; Best = i; }
	}
	if (Best != FacingIdx) Sfx(TEXT("menu_move"), .75f);
	FacingIdx = Best;
	const FIntPoint D = FacingDir(FacingIdx);
	UnitActors[Active]->SetFacing(D.X, D.Y);
}

void ASFBattleManager::FacingRotate(int32 Delta)
{
	if (State != ESFState::SelectFacing) return;
	Sfx(TEXT("menu_move"), .75f);
	FacingIdx = ((FacingIdx + Delta) % 4 + 4) % 4;
	const FIntPoint D = FacingDir(FacingIdx);
	UnitActors[Active]->SetFacing(D.X, D.Y);
}

void ASFBattleManager::ConfirmFacing()
{
	if (State != ESFState::SelectFacing) return;
	Sfx(TEXT("menu_confirm"));
	bFacingChosen = true;
	FinishTurn();
}

void ASFBattleManager::BeginMove()
{
	State = ESFState::SelectMove;
	MoveSet.Reset();
	for (const sf::Step& St : Battle.Reachable(Battle.units[Active])) MoveSet.Add(sf::Battle::Key(St.x, St.z));
	Hint = TEXT("Click a blue tile to move. Right-click or Esc to go back.");
	UpdateMovePreview();
	RefreshHighlights();
}

void ASFBattleManager::BeginTarget(const std::string& AbilityId, int32 Rank)
{
	const sf::Unit& U = Battle.units[Active];
	Targeting = Battle.AbFor(U, AbilityId, Rank);
	State = ESFState::SelectTarget;
	RangeSet.Reset();
	AoeSet.Reset();
	for (const sf::Step& St : Battle.RangeTiles(Targeting, U.x, U.z))
		if (AbilityId!="rebirth" || Battle.ValidTarget(Targeting,U,St.x,St.z)) RangeSet.Add(sf::Battle::Key(St.x, St.z));
	Hint = FString::Printf(TEXT("%s: %s"), *ToF(Targeting.name), *ToF(Targeting.desc));
	RefreshHighlights();
}

void ASFBattleManager::UpdateTargetHint()
{
	AoeSet.Reset();
	Preview = FSFPreview();
	if (State != ESFState::SelectTarget) return;
	if (!sf::Battle::InBounds(HoverX, HoverZ) || !RangeSet.Contains(sf::Battle::Key(HoverX, HoverZ)))
	{
		Hint = FString::Printf(TEXT("%s: %s"), *ToF(Targeting.name), *ToF(Targeting.desc));
		return;
	}
	const sf::Unit& U = Battle.units[Active];
	if (sf::Battlefield(Targeting.id) && !Battle.ValidTarget(Targeting,U,HoverX,HoverZ))
	{
		Hint = ToF(Targeting.desc);
		return;
	}
	const std::vector<int> Aff = Battle.Affected(Targeting, U, HoverX, HoverZ);
	if (Targeting.chain || Targeting.pierce || Targeting.line)
	{
		for (int Id : Aff) AoeSet.Add(sf::Battle::Key(Battle.units[Id].x, Battle.units[Id].z));
		AoeSet.Add(sf::Battle::Key(HoverX, HoverZ));
	}
	else
		for (const sf::Step& St : Battle.AoeTiles(Targeting, HoverX, HoverZ)) AoeSet.Add(sf::Battle::Key(St.x, St.z));
	if (!Aff.empty())
	{
		// preview the unit under the cursor if it's caught, else the first one hit
		size_t Pick = 0;
		for (size_t i = 0; i < Aff.size(); ++i)
			if (Battle.units[Aff[i]].x == HoverX && Battle.units[Aff[i]].z == HoverZ) Pick = i;
		const sf::Unit& T = Battle.units[Aff[Pick]];
		const sf::Calc Cl = Battle.CalcHit(Targeting, U, T, U.x, U.z, static_cast<int>(Pick));
		Preview.bValid = true;
		Preview.Target = Aff[Pick];
		Preview.Hit = Cl.hit;
		Preview.Amount = Cl.amount;
		Preview.bHeal = Cl.heal;
		Preview.bBuff = Cl.buff;
		Preview.Dir = ToF(Cl.dir);
		Preview.Ability = ToF(Targeting.name);
		Preview.Others = static_cast<int32>(Aff.size()) - 1;
	}
	FString Line = ToF(Targeting.name) + TEXT(" ->");
	for (size_t i = 0; i < Aff.size(); ++i)
	{
		const sf::Unit& T = Battle.units[Aff[i]];
		const sf::Calc C = Battle.CalcHit(Targeting, U, T, U.x, U.z, static_cast<int>(i));
		if (C.buff) Line += FString::Printf(TEXT("  %s Protect"), *ToF(T.name));
		else Line += FString::Printf(TEXT("  %s %s%d%s"), *ToF(T.name), C.heal ? TEXT("+") : TEXT(""), C.amount,
			C.hit < 100 ? *FString::Printf(TEXT(" (%d%% %s)"), C.hit, *ToF(C.dir)) : TEXT(""));
	}
	if (Aff.empty() && sf::Battlefield(Targeting.id)) Line = ToF(Targeting.desc);
	else if (Aff.empty()) Line += Targeting.leap ? TEXT("  leap here") : TEXT("  no one there");
	if (Battle.PaintsField(Targeting))
	{
		const bool bFire = Targeting.id == "fireball" || Targeting.id == "bomb" || Targeting.id == "firewall" || Targeting.id == "sunfall", bIce = Targeting.id == "frost" || Targeting.id == "tempest" || Targeting.id == "winterhold";
		int32 Melts = 0, Blessed = 0;
		for (int32 K : AoeSet)
		{
			const sf::Field F = Battle.tiles[K / sf::W][K % sf::W].field;
			if ((bFire && F == sf::Field::Ice) || (bIce && F == sf::Field::Fire)) ++Melts;
			if (sf::ElementFX(Targeting.id) != "sanctuary" && F == sf::Field::Holy) ++Blessed;
		}
		Line += bFire ? TEXT("   \u00B7  sets the ground alight") : bIce ? TEXT("   \u00B7  freezes the ground") : TEXT("   \u00B7  consecrates the ground");
		if (Melts > 0) Line += bFire ? FString::Printf(TEXT(", melts %d ice"), Melts) : FString::Printf(TEXT(", puts out %d fire"), Melts);
		if (Blessed > 0) Line += TEXT(", holy ground resists");
	}
	if (Targeting.id=="runeblade" || Targeting.id=="prismatic")
		Line += Targeting.burn ? TEXT("   Absorb fire") : Targeting.slow ? TEXT("   Absorb ice") : TEXT("   Uninfused");
	Hint = Line + TEXT("   [click to confirm]");
}

FSFFxHit ASFBattleManager::FxHit(int32 Idx) const
{
	FSFFxHit H;
	H.Unit = Idx;
	if (UnitActors.IsValidIndex(Idx))
	{
		H.Feet = FVector3f(UnitActors[Idx]->GetActorLocation() / 100.f);
		H.H = UnitActors[Idx]->GetHeight() / 100.f;
	}
	if (Idx >= 0 && Idx < static_cast<int32>(Battle.units.size()))
	{
		H.Tx = Battle.units[Idx].x;
		H.Tz = Battle.units[Idx].z;
	}
	return H;
}

void ASFBattleManager::DissolveUnit(int32 Idx)
{
	RefreshScore(Audio.Get(), Battle);
	if (!UnitActors.IsValidIndex(Idx) || Dissolved.Contains(Idx)) return;
	Dissolved.Add(Idx);
	TArray<FVector3f> Pts;
	TArray<FLinearColor> Cols;
	UnitActors[Idx]->SplatSamples(Pts, Cols);
	SpellFX.Dissolve(Pts, Cols, .045f, FVector3f(UnitActors[Idx]->GetActorLocation() / 100.f));
	UnitActors[Idx]->Die();
	Sfx(TEXT("death"));
}

void ASFBattleManager::Sfx(FName Id, float Volume)
{
	if (Audio) Audio->Play(Id, Volume);
}

void ASFBattleManager::ToggleMusic()
{
	if (Audio) Audio->ToggleMusic();
}

void ASFBattleManager::Execute(int32 CasterIdx, const sf::Resolved& Ab, int32 Tx, int32 Tz)
{
	sf::Unit& C = Battle.units[CasterIdx];
	ASFUnitActor* CA = UnitActors[CasterIdx];
	const FVector Target = TileTop(Tx, Tz);

	// the spell's view of the board, taken before the rules move anyone (Skybreaker relocates the caster)
	FSFFxCast Fx;
	Fx.Id = ToF(sf::ElementFX(Ab.id));
	if (sf::Battlefield(Ab.id) || sf::Ultimate(Ab.id)) Fx.Art = ToF(Ab.id);
	Fx.Lv = sf::Ultimate(Ab.id) ? 3 : Ab.lv;
	Fx.Aoe = Ab.aoe;
	Fx.CasterClass = ToF(C.cls);
	// No extra turn delay. Reserve the overlay for finishers and signature moves.
	if (Fx.Lv >= 3 || Ab.id == "leap" || Ab.id == "chain" || Ab.id == "sanctuary" ||
		Ab.id == "bomb" || Ab.id == "slam" || Ab.id == "hex")
	{
		CutInUnit = sf::FocusCost(Ab.id)==3 && Ab.id!="trinity" ? ToF(Ab.id) : ToF(C.name);
		CutInAge = 0.f;
	}
	Fx.CasterFeet = FVector3f(CA->GetActorLocation() / 100.f);
	Fx.CasterH = CA->GetHeight() / 100.f;
	Fx.Cx = C.x;
	Fx.Cz = C.z;
	Fx.Target = FVector3f(Target / 100.f);
	Fx.Tx = Tx;
	Fx.Tz = Tz;
	{
		const int32 AoeR = Ab.id == "slam" || Ab.leap ? 1 : Ab.aoe;
		Fx.AoeTiles.Add(Fx.Target);
		for (int32 Z = 0; Z < sf::D; ++Z)
			for (int32 X = 0; X < sf::W; ++X)
			{
				const int32 M = FMath::Abs(X - Tx) + FMath::Abs(Z - Tz);
				if (M > 0 && M <= AoeR) Fx.AoeTiles.Add(FVector3f(TileTop(X, Z) / 100.f));
			}
	}
	if (!Fx.Art.IsEmpty())
	{
		Fx.AoeTiles.Reset();
		for (const sf::Step& Cell : Battle.AoeTiles(Ab,Tx,Tz))
			Fx.AoeTiles.Add(FVector3f(TileTop(Cell.x,Cell.z) / 100.f));
	}
	if (Ab.line)
	{
		const int32 Dx = FMath::Sign(Tx - C.x), Dz = FMath::Sign(Tz - C.z);
		const int32 N = FMath::Max(FMath::Abs(Tx - C.x) + FMath::Abs(Tz - C.z), 1);
		for (int32 K = 1; K <= N; ++K)
		{
			const int32 X = C.x + Dx * K, Z = C.z + Dz * K;
			if (!sf::Battle::InBounds(X, Z)) break;
			Fx.LineTiles.Add(FVector3f(TileTop(X, Z) / 100.f));
			Fx.LineCoords.Add(FIntPoint(X, Z));
		}
	}
	if (Fx.Id == TEXT("sunlance") && Fx.Lv >= 3)
	{
		for (int32 Z = 0; Z < sf::D; ++Z)
			for (int32 X = 0; X < sf::W; ++X)
			{
				const int32 M = FMath::Abs(X - Tx) + FMath::Abs(Z - Tz);
				if (M > 0 && M <= 2 && !Battle.tiles[Z][X].water && !Battle.UnitAt(X, Z)) Fx.PillarTiles.Add(FVector3f(TileTop(X, Z) / 100.f));
			}
	}

	if (Fx.Id==TEXT("runeblade"))
		Fx.Art = Ab.burn ? TEXT("flameedge") : Ab.slow ? TEXT("frostedge") : TEXT("edge");
	const sf::ActionResult R = Battle.Perform(C, Ab, Tx, Tz);
	if (!R.combo.empty())
	{
		ReactionIcon=ToF(R.combo);
		ReactionName=ReactionIcon.ToUpper();
		if (R.combo=="impact") ReactionName=TEXT("HOLY IMPACT");
		if (R.combo=="sacred") ReactionName=TEXT("SACRED FLAME");
		if (R.combo=="cathedral") ReactionName=TEXT("CRYSTAL CATHEDRAL");
		if (R.combo=="execution") ReactionName=TEXT("DIVINE EXECUTION");
		if (R.combo=="trinity") ReactionName=TEXT("TRINITY ASCENSION");
		ReactionAge=0.f;
		AddLog(ReactionName);
		Sfx(TEXT("levelup"),.6f);
	}
	if (Ab.id=="rebirth" && !R.hits.empty()) UnitActors[R.hits.front().unit]->Revive();
	if (R.intercepted >= 0)
	{
		AddFloater(R.intercepted,TEXT("COVERED"),BuffColor);
		Sfx(TEXT("shield"));
	}
	CA->SetFacing(C.fx, C.fz);
	bActed = true;
	for (const sf::Hit& H : R.hits)
	{
		FSFFxHit Fh = FxHit(H.unit);
		if (std::find(R.pushed.begin(),R.pushed.end(),H.unit)!=R.pushed.end())
		{
			Fh.Tx -= FMath::Sign(Tx-C.x);
			Fh.Tz -= FMath::Sign(Tz-C.z);
		}
		Fh.bMiss = H.miss;
		Fx.Hits.Add(Fh);
	}

	// caster body language, timed to the splat timelines
	if (Ab.id=="rush") CA->Leap(TileTop(C.x,C.z),.32f,24.f);
	else if (Ab.leap) CA->Leap(Target);
	else if (Ab.id == "slam") CA->Leap(CA->GetActorLocation(), .35f, 55.f);
	else if (Ab.kind == sf::Kind::Phys || Ab.kind == sf::Kind::Thrown) CA->Lunge(Target);
	else CA->Cast(.8f, Fx.Lv >= 3);

	// Each family keeps its attack as higher ranks gain glass and weight.
	if (Audio) Audio->CastCue(Fx.Lv, Ab.leap || Ab.kind == sf::Kind::Phys || Ab.kind == sf::Kind::Thrown,
		Ab.kind == sf::Kind::Heal || Ab.kind == sf::Kind::Buff);

	// the element's impact sound, played once when the first hit connects
	FName Impact = NAME_None;
	if (Fx.Id == TEXT("fireball") || Ab.id == "bomb") Impact = TEXT("boom");
	else if (Fx.Id == TEXT("frost")) Impact = TEXT("ice");
	else if (Fx.Id == TEXT("chain")) Impact = TEXT("zap");
	else if (Fx.Id == TEXT("sunlance") || Fx.Id == TEXT("sanctuary")) Impact = TEXT("holy");
	else if (Ab.id == "voidbolt" || Ab.id == "hex") Impact = TEXT("void");
	else if (Fx.Id==TEXT("guard")) Impact = TEXT("shield");
	else if (Fx.Id == TEXT("shockwave") || Ab.id == "slam" || Ab.leap) Impact = TEXT("quake");
	TSharedPtr<bool> bImpactPlayed = MakeShared<bool>(false);

	// each hit's number pops the moment its splats connect
	const TArray<sf::Hit> Hits(R.hits.data(), static_cast<int32>(R.hits.size()));
	TSet<int32> Deaths;
	for (int Id : R.deaths) Deaths.Add(Id);
	TSharedPtr<TSet<int32>> LandedHits = MakeShared<TSet<int32>>();
	const auto Pushed = R.pushed;
	const FString BuffLabel = ToF(Ab.name).ToUpper();
	auto Land = [this, Hits, Deaths, LandedHits, Impact, bImpactPlayed, Pushed, BuffLabel](int32 I) {
		if (!Hits.IsValidIndex(I) || LandedHits->Contains(I)) return;
		LandedHits->Add(I);
		if (!*bImpactPlayed && !Impact.IsNone()) { *bImpactPlayed = true; Sfx(Impact); }
		const sf::Hit& H = Hits[I];
		if (!H.miss && !H.buff)
		{
			const bool bAlly = Battle.units[H.unit].team == sf::Team::Player;
			if (H.heal) { if (bAlly) Results.Healed += H.amount; }
			else (bAlly ? Results.Taken : Results.Dealt) += H.amount;
		}
		if (H.miss) { UnitActors[H.unit]->Dodge(); AddFloater(H.unit, TEXT("MISS"), MissColor); Sfx(TEXT("miss"), .8f); }
		else if (H.buff) { AddFloater(H.unit, BuffLabel, BuffColor); Sfx(TEXT("buff")); }
		else if (H.heal) { AddFloater(H.unit, FString::Printf(TEXT("+%d"), H.amount), HealColor); Sfx(TEXT("heal")); }
		else
		{
			AddFloater(H.unit, FString::FromInt(H.amount), DmgColor, H.dir == "front" || H.dir.empty() ? FString() : ToF(H.dir).ToUpper());
			UnitActors[H.unit]->Flash();
			const sf::Unit& Struck = Battle.units[H.unit];
			if (std::find(Pushed.begin(),Pushed.end(),H.unit)!=Pushed.end())
				UnitActors[H.unit]->PlayPath(PathWorld({sf::Step{Struck.x,Struck.z}}), TArray<bool>{true});
			const FName MaterialCue = Struck.st.protect > 0 ? TEXT("shield") : Struck.cls == "knight" ? TEXT("armor") : TEXT("flesh");
			Sfx(MaterialCue, Impact.IsNone() ? 1.f : .68f);
			if (H.amount >= 14 || Deaths.Contains(H.unit)) Sfx(TEXT("hit_heavy"), .46f);
		}
		if (Deaths.Contains(H.unit)) After(.12f, [this, U = H.unit]() { DissolveUnit(U); });
	};
	const float Duration = SpellFX.Play(Fx, Land);
	if (Fx.Lv >= 3)
		if (ASFCameraPawn* Cam = CameraPawn())
			Cam->FrameSkill(FVector(Fx.CasterChest()) * 100., FVector(Fx.Target) * 100. + FVector(0,0,55), Duration);
	// the ground takes the paint as the spell lands
	if (!R.fields.empty()) After(Duration * .5f, [this, Impact, bGroundOnly = Hits.IsEmpty()]() {
		SyncFields(true);
		Sfx(TEXT("terrain"), bGroundOnly ? .85f : .44f);
		if (bGroundOnly && !Impact.IsNone()) Sfx(Impact, .78f);
	});
	// safety net: anything a timeline didn't land, lands at the end
	After(Duration, [Land, N = Hits.Num()]() { for (int32 i = 0; i < N; ++i) Land(i); });
	for (int Id : R.deaths) if (!Hits.ContainsByPredicate([Id](const sf::Hit& H) { return H.unit == Id; })) After(Duration * .6f, [this, Id]() { DissolveUnit(Id); });

	FString Line = FString::Printf(TEXT("%s: %s%s."), *ToF(C.name), *ToF(Ab.name), Ab.maxLv > 1 ? *FString::Printf(TEXT(" Lv%d"), Ab.lv) : TEXT(""));
	for (const sf::Hit& H : R.hits)
		Line += H.miss ? FString::Printf(TEXT(" %s dodges"), *ToF(Battle.units[H.unit].name))
			: H.buff   ? FString::Printf(TEXT(" %s protected"), *ToF(Battle.units[H.unit].name))
					   : FString::Printf(TEXT(" %s %s%d"), *ToF(Battle.units[H.unit].name), H.heal ? TEXT("+") : TEXT("-"), H.amount);
	if (R.mpReturned) Line += FString::Printf(TEXT("  +%d MP"),R.mpReturned);
	if (R.jpEarned) Line += FString::Printf(TEXT("  +%d JP"), R.jpEarned);
	AddLog(Line);
	for (int Id : R.deaths) AddLog(FString::Printf(TEXT("%s is defeated."), *ToF(Battle.units[Id].name)));
	State = ESFState::Animating;
	WaitT = Duration;
}

void ASFBattleManager::AfterPlayerAction()
{
	if (Battle.Over(nullptr) || !Battle.units[Active].alive) { FinishTurn(); return; }
	if (bMoved && bActed) BeginFacing();
	else OpenMenu();
}

void ASFBattleManager::EnemyAct()
{
	if (Plan.act && Battle.units[Active].alive)
	{
		const sf::Resolved Ab = Battle.AbFor(Battle.units[Active], Plan.abilityId);
		Execute(Active, Ab, Plan.tx, Plan.tz);
		AfterAnim = [this]() { FinishTurn(); };
	}
	else FinishTurn();
}

void ASFBattleManager::FinishTurn()
{
	sf::Unit& U = Battle.units[Active];
	// The countdown belongs to the tile. Resolve against its current occupant.
	for (int32 Z = 0; Z < sf::D; ++Z)
		for (int32 X = 0; X < sf::W; ++X)
			if (Battle.tiles[Z][X].beacon == 1)
			{
				FSFFxCast Strike;
				Strike.Id = TEXT("chain");
				Strike.Art = TEXT("strike");
				Strike.Target = FVector3f(TileTop(X,Z) / 100.f);
				SpellFX.Play(Strike, [](int32){});
				Sfx(TEXT("zap"));
			}
	const auto Bolts = Battle.EndTurn(U, bMoved, bActed);
	for (const auto& Bolt : Bolts)
	{
		const auto& Victim = Battle.units[Bolt.unit];
		(Victim.team == sf::Team::Player ? Results.Taken : Results.Dealt) += Bolt.amount;
		AddFloater(Bolt.unit, FString::FromInt(Bolt.amount), DmgColor, TEXT("STORM"));
		UnitActors[Bolt.unit]->Flash();
		AddLog(FString::Printf(TEXT("Storm Beacon hit %s for %d."), *ToF(Victim.name), Bolt.amount));
		if (!Victim.alive) DissolveUnit(Bolt.unit);
	}
	SyncFields(false); // a unit turn passed: fields age and wear off
	if (bFacingChosen && U.alive)
	{
		// the player picked a facing: keep it instead of the AI's "face the nearest foe"
		const FIntPoint D = FacingDir(FacingIdx);
		U.fx = D.X;
		U.fz = D.Y;
	}
	bFacingChosen = false;
	if (U.alive) UnitActors[Active]->SetFacing(U.fx, U.fz);
	Preview = FSFPreview();
	Status.bOpen = false;
	MoveSet.Reset();
	RangeSet.Reset();
	AoeSet.Reset();
	MovePreview = FSFMovePreview();
	PathKeys.Reset();
	PathFireKeys.Reset();
	Menu.Reset();
	Hint.Reset();
	RefreshHighlights();
	State = ESFState::TurnStart;
	WaitT = Bolts.empty() ? .3f : .85f;
}

// ------------------------------------------------------------------ input
void ASFBattleManager::HoverTile(int32 X, int32 Z)
{
	if (X == HoverX && Z == HoverZ) return;
	HoverX = X;
	HoverZ = Z;
	if (State == ESFState::SelectFacing && sf::Battle::InBounds(X, Z))
	{
		// point at a tile to face it
		const sf::Unit& U = Battle.units[Active];
		const int32 Dx = X - U.x, Dz = Z - U.z;
		if (Dx || Dz)
		{
			const FIntPoint Want = FMath::Abs(Dx) >= FMath::Abs(Dz) ? FIntPoint(FMath::Sign(Dx), 0) : FIntPoint(0, FMath::Sign(Dz));
			for (int32 i = 0; i < 4; ++i)
				if (FacingDir(i) == Want && i != FacingIdx) { FacingIdx = i; UnitActors[Active]->SetFacing(Want.X, Want.Y); }
		}
	}
	UpdateTargetHint();
	UpdateMovePreview();
	RefreshHighlights();
}

void ASFBattleManager::ClickTile(int32 X, int32 Z)
{
	if (InScene()) { Advance(); return; }
	if (Active < 0) return;
	sf::Unit& U = Battle.units[Active];
	if (State == ESFState::SelectFacing) { ConfirmFacing(); return; }
	if (State == ESFState::SelectMove && MoveSet.Contains(sf::Battle::Key(X, Z)))
	{
		const std::vector<sf::Step> Path = Battle.PathTo(U, X, Z);
		if (Path.empty()) return;
		Sfx(TEXT("menu_confirm"), .8f);
		MoveWithTerrain(Active, Path);
		MoveSet.Reset();
		MovePreview = FSFMovePreview();
		PathKeys.Reset();
		PathFireKeys.Reset();
		RefreshHighlights();
		State = ESFState::Animating;
		WaitT = .1f;
		AfterAnim = [this]() { AfterPlayerAction(); };
		if (ASFCameraPawn* Cam = CameraPawn()) Cam->FocusOn(TileTop(X, Z));
	}
	else if (State == ESFState::SelectTarget && RangeSet.Contains(sf::Battle::Key(X, Z)) && Battle.ValidTarget(Targeting, U, X, Z))
	{
		RangeSet.Reset();
		AoeSet.Reset();
		RefreshHighlights();
		Hint.Reset();
		Execute(Active, Targeting, X, Z);
		AfterAnim = [this]() { AfterPlayerAction(); };
		if (ASFCameraPawn* Cam = CameraPawn()) Cam->FocusOn(TileTop(X, Z));
	}
	else if (State == ESFState::SelectMove || State == ESFState::SelectTarget) Sfx(TEXT("menu_denied"));
}

void ASFBattleManager::MenuSelect(int32 Index)
{
	if (State != ESFState::Menu || !Menu.IsValidIndex(Index)) return;
	if (!Menu[Index].bEnabled) { Sfx(TEXT("menu_denied")); return; }
	MenuSel = Index;
	MenuConfirm();
}

void ASFBattleManager::MenuMove(int32 Delta)
{
	if (State == ESFState::SelectFacing) { FacingRotate(Delta); return; }
	if (State != ESFState::Menu || Menu.Num() == 0 || Status.bOpen) return;
	const int32 Was = MenuSel;
	for (int32 n = 0; n < Menu.Num(); ++n)
	{
		MenuSel = (MenuSel + Delta + Menu.Num()) % Menu.Num();
		if (MenuDepth == 3 || Menu[MenuSel].bEnabled) break;
	}
	if (MenuSel != Was) Sfx(TEXT("menu_move"));
}

void ASFBattleManager::MenuHover(int32 Index)
{
	if (State == ESFState::Menu && !Status.bOpen && Menu.IsValidIndex(Index) && (MenuDepth == 3 || Menu[Index].bEnabled) && Index != MenuSel)
	{
		MenuSel = Index;
		Sfx(TEXT("menu_move"));
	}
}

void ASFBattleManager::MenuConfirm()
{
	if (State == ESFState::SelectFacing) { ConfirmFacing(); return; }
	if (State != ESFState::Menu || !Menu.IsValidIndex(MenuSel)) return;
	if (!Menu[MenuSel].bEnabled) { Sfx(TEXT("menu_denied")); return; }
	const FString A = Menu[MenuSel].Action;
	const bool bOpensPanel = A == TEXT("act") || A == TEXT("skills") || A == TEXT("status");
	Sfx(bOpensPanel ? FName(TEXT("menu_open")) : FName(TEXT("menu_confirm")));
	if (A == TEXT("move")) BeginMove();
	else if (A == TEXT("act")) OpenAct();
	else if (A == TEXT("wait")) BeginFacing();
	else if (A == TEXT("status"))
	{
		Status = FSFStatusScreen();
		Status.bOpen = true;
		Status.Unit = Active;
	}
	else if (A == TEXT("attack")) BeginTarget("attack");
	else if (A == TEXT("skills")) OpenMagic();
	else if (A == TEXT("tree")) OpenTree();
	else if (A == TEXT("ultimate")) OpenMagic(false,false,false,true);
	else if (A == TEXT("arts")) OpenMagic(false, false, true);
	else if (A == TEXT("learnarts")) OpenMagic(true, false, true);
	else if (A == TEXT("variants")) OpenMagic(false, true);
	else if (A == TEXT("learn")) OpenMagic(true);
	else if (A.StartsWith(TEXT("buy:")))
	{
		auto& U = Battle.units[Active];
		if (Battle.Learn(U, std::string(TCHAR_TO_UTF8(*A.Mid(4)))))
		{
			const FString Msg = ToF(U.name) + TEXT(" learned ") + Menu[MenuSel].Label;
			Results.LevelUps.Add(Msg);
			AddLog(Msg);
			Sfx(TEXT("levelup"));
			SpellFX.LevelUp(FVector3f(UnitActors[Active]->GetActorLocation() / 100.f));
			if (MenuDepth == 3) OpenTree(MenuSel); else OpenAct();
			Hint = Msg;
		}
	}
	else if (A.StartsWith(TEXT("ab:"))) BeginTarget(std::string(TCHAR_TO_UTF8(*A.Mid(3))), Menu[MenuSel].Lv);
}

void ASFBattleManager::MenuWait()
{
	if (State == ESFState::Menu) { Sfx(TEXT("menu_confirm")); BeginFacing(); }
	else if (State == ESFState::SelectFacing) ConfirmFacing();
}

void ASFBattleManager::Cancel()
{
	// one cancel blip whenever backing out actually changed something
	const ESFState WasState = State;
	const int32 WasDepth = MenuDepth;
	ON_SCOPE_EXIT
	{
		if (State != WasState || MenuDepth != WasDepth) Sfx(TEXT("menu_cancel"));
	};
	if (State == ESFState::SelectMove) OpenMenu();
	else if (State == ESFState::SelectTarget)
	{
		if (Targeting.id == "attack") OpenAct();
		else OpenMagic(false, sf::ElementFX(Targeting.id) != Targeting.id, sf::Battlefield(Targeting.id), sf::Ultimate(Targeting.id));
	}
	else if (State == ESFState::Menu && MenuDepth >= 2) OpenAct();
	else if (State == ESFState::Menu && MenuDepth == 1) OpenMenu();
	else if (State == ESFState::SelectFacing && !(bMoved && bActed)) OpenMenu();
}

// ------------------------------------------------------------------ highlights
void ASFBattleManager::RefreshHighlights()
{
	for (UInstancedStaticMeshComponent* I : HighlightISMs) I->ClearInstances();
	if (HighlightISMs.Num() < 6) return;
	auto Slab = [this](int32 Layer, int32 K, float Lift) {
		const int32 X = K % sf::W, Z = K / sf::W;
		const FVector Top = TileTop(X, Z);
		HighlightISMs[Layer]->AddInstance(FTransform(FRotator::ZeroRotator, Top + FVector(0, 0, Lift), FVector(TileSize / 100.f * .97f, TileSize / 100.f * .97f, .01f)), false);
	};
	for (int32 K : MoveSet) Slab(0, K, 2.f);
	for (int32 K : RangeSet) if (!AoeSet.Contains(K)) Slab(1, K, 2.f);
	for (int32 K : AoeSet) Slab(2, K, 2.5f);
	if (sf::Battle::InBounds(HoverX, HoverZ) && State != ESFState::Animating) Slab(3, sf::Battle::Key(HoverX, HoverZ), 3.f);
	auto Dot = [this](int32 Layer, int32 K) {
		const FVector Top = TileTop(K % sf::W, K / sf::W);
		HighlightISMs[Layer]->AddInstance(FTransform(FRotator(0.f, 45.f, 0.f), Top + FVector(0, 0, 2.8f), FVector(TileSize / 100.f * .26f, TileSize / 100.f * .26f, .01f)), false);
	};
	for (int32 K : PathKeys) Dot(4, K);
	for (int32 K : PathFireKeys) Dot(5, K);
}

// ------------------------------------------------------------------ tick
void ASFBattleManager::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	ReactionAge += DeltaSeconds;
	CutInAge += DeltaSeconds;
	BannerAge += DeltaSeconds;
	SpellFX.Tick(DeltaSeconds);
	TickFields(DeltaSeconds);
	SceneAge += DeltaSeconds;
	Status.Age += DeltaSeconds;
	Status.UnitAge += DeltaSeconds;
	UpdateMoods();

	for (int32 i = Timers.Num() - 1; i >= 0; --i)
	{
		if (!Timers.IsValidIndex(i)) continue;
		Timers[i].T -= DeltaSeconds;
		if (Timers[i].T <= 0.f)
		{
			TFunction<void()> Fn = MoveTemp(Timers[i].Fn);
			Timers.RemoveAt(i);
			if (Fn) Fn();
		}
	}
	for (int32 i = Floaters.Num() - 1; i >= 0; --i)
	{
		Floaters[i].Age += DeltaSeconds;
		if (Floaters[i].Age > 1.3f) Floaters.RemoveAt(i);
	}
	for (int32 i = Flashes.Num() - 1; i >= 0; --i)
	{
		FSFFlash& F = Flashes[i];
		F.Age += DeltaSeconds;
		const float U = F.Age / F.Life;
		if (U >= 1.f || !F.Light)
		{
			if (F.Light) F.Light->DestroyComponent();
			Flashes.RemoveAt(i);
			continue;
		}
		const float Env = FMath::Min(1.f, F.Age / F.Attack) * FMath::Square(1.f - U);
		F.Light->SetIntensity(F.Peak * Env);
	}

#if !UE_BUILD_SHIPPING
	if (Lab.Active) { TickLab(DeltaSeconds); return; }
#endif
	WaitT -= DeltaSeconds;
	switch (State)
	{
	case ESFState::Intro:
		if (WaitT <= 0.f) StartNextTurn();
		break;
	case ESFState::TurnStart:
		if (WaitT <= 0.f) StartNextTurn();
		break;
	case ESFState::EnemyThink:
		if (WaitT <= 0.f)
		{
			Hint.Reset();
			Plan = Battle.PlanAI(Active);
			if (Plan.move && !Plan.path.empty())
			{
				MoveWithTerrain(Active, Plan.path);
				State = ESFState::Animating;
				WaitT = .1f;
				AfterAnim = [this]() { EnemyAct(); };
			}
			else EnemyAct();
		}
		break;
	case ESFState::Animating:
	{
		bool bBusy = WaitT > 0.f || Timers.Num() > 0;
		for (ASFUnitActor* A : UnitActors) if (A && A->IsBusy()) bBusy = true;
		if (!bBusy && AfterAnim)
		{
			TFunction<void()> Fn = MoveTemp(AfterAnim);
			AfterAnim = nullptr;
			Fn();
		}
		break;
	}
	default:
		break;
	}
}

#if !UE_BUILD_SHIPPING
#include "SFFXLab.inl"
#endif
