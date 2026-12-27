#include "SFBattleManager.h"
#include "SFVariation.h"
#include "Scalability.h"
#include "Async/ParallelFor.h"
#include "SFArt.h"
#include "Engine/Texture2D.h"
#include "NiagaraSystem.h"
#include "NiagaraFunctionLibrary.h"
#include "SFRidgeAtlas.h"
#include "UnrealClient.h"
#include "DynamicRHI.h"
#include "RenderTimer.h"
#include "ProceduralMeshComponent.h"

#include "Components/DirectionalLightComponent.h"
#include "Components/BoxComponent.h"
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
#include "ImageCore.h"
#include "ImageUtils.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Misc/ScopeExit.h"
#include "SFAudio.h"
#include "SFSpellStyle.h"
#include "SFCameraPawn.h"
#include "SFGameInstance.h"
#include "SFSplatComponent.h"
#include "SFUnitActor.h"
#include "Splatfall.h"
#include "UObject/ConstructorHelpers.h"
#include <algorithm>

#include "SFEnvironment.inl"

namespace
{
FString ToF(const std::string& In) { return FString(UTF8_TO_TCHAR(In.c_str())); }

const FLinearColor DmgColor(1.f, .93f, .78f), HealColor(.55f, 1.f, .65f), BuffColor(1.f, .85f, .45f), MissColor(.7f, .7f, .78f);
const FLinearColor FireTint(1.f, .52f, .2f), IceTint(.6f, .88f, 1.f), HolyTint(1.f, .86f, .45f);
const FLinearColor DebuffTint(1.f, .9f, .4f); // thunder: numb and paralyzed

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
	if (Splats && !Splats->SplatMaterial)
	{
		Splats->SplatMaterial = SFMaterials::Splat();
		Splats->MarkRenderStateDirty();
	}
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
#if !UE_BUILD_SHIPPING
	// The slide regression needs seven level tiles even when a campaign map changes.
	if (FParse::Param(FCommandLine::Get(), TEXT("LandshaperTest")))
	{
		const int32 Row = sf::D / 2;
		for (int32 X = 1; X <= 7; ++X)
		{
			auto& Tile = Battle.tiles[Row][X];
			Tile = sf::Tile{};
			Tile.x = X;
			Tile.z = Row;
		}
	}
	if (GI && GI->bShowTitle && GI->PartyXp.empty() && FParse::Param(FCommandLine::Get(), TEXT("LevelPreview")))
	{
		for (auto& Hero : Battle.units)
			if (Hero.team == sf::Team::Player) Hero.job.exp = 90;
		GI->PartyXpAtStart = GI->PartyXp = Battle.CollectXP();
	}
#endif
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
	if (FParse::Param(FCommandLine::Get(), TEXT("LandshaperTest"))) { TestLandshaper(); return; }
	if (FParse::Param(FCommandLine::Get(), TEXT("WhiteCombatTest"))) { TestCombatWhite(); return; }
	if (FParse::Param(FCommandLine::Get(), TEXT("StormCombatTest"))) { TestCombatStorm(); return; }
	if (FParse::Param(FCommandLine::Get(), TEXT("FireballCombatTest")))
	{
		TestCombatFireball();
		return;
	}
	// Exercise the real preparation controls without entering combat or saving to disk.
	if (FParse::Param(FCommandLine::Get(), TEXT("JobPreview")))
	{
		OpenPrepare();
		auto& Hero = Battle.units[Status.Unit];
		Hero.job.jp = 100;
		auto Choose = [this,&Hero](int32 Tab, const char* Key)
		{
			StatusClick(400+Tab);
			const auto Rows = sf::Training(Battle,Hero,Tab);
			for (int32 I=0; I<int32(Rows.size()); ++I)
			{
				if (Rows[I].id!=Key) continue;
				StatusClick(500+I);
				if (Tab<=2) StatusConfirm();
				return;
			}
		};
		Choose(2,"anchorfall");
		Choose(2,"steadfast");
		Choose(4,"steadfast");
		Choose(1,"mage");
		Choose(2,"stormdebt");
		Choose(1,"cleric");
		Choose(2,"sunthread");
		Choose(3,"anchorfall");
		const bool Passed = Hero.job.jp==20 && Hero.cls=="cleric" && Hero.sureFooted &&
			Hero.job.secondary=="anchorfall" && Battle.SpellLv(Hero,"sunthread")==1 &&
			Battle.SpellLv(Hero,"stormdebt")==1 && Hero.spells.back()=="anchorfall";
		UE_LOG(LogTemp,Display,TEXT("JobPreview loadout=%d balance=%d"),int32(Passed),Hero.job.jp);
		TrainingPage(2);
		After(1.5f, [] { FScreenshotRequest::RequestScreenshot(TEXT("JobTraining.png"),false,true); });
		After(3.f, [Passed] { FPlatformMisc::RequestExitWithStatus(false,Passed?0:1); });
		return;
	}
	// Capture all three beats for selected targeting and status cases, without campaign writes.
	if (FParse::Param(FCommandLine::Get(),TEXT("SFLessonTest")))
	{
		StartStory(false);
		OpenCamp();
		State=ESFState::Roster;
		float At=2.f;
		for (const char* Sample : {"frost","chain","icewall","conduction","shockwave","rebirth","renewal","leap","trinity"})
		{
			After(At,[this,Sample]{
				for (int32 A=0;A<Camp.Allies.Num();++A)
				{
					const auto& Book=Battle.units[Camp.Allies[A]].spells;
					if (std::find(Book.begin(),Book.end(),Sample)==Book.end()) continue;
					Camp.Ally=A;
					OpenStudy();
					for (int32 P=0;P<5;++P)
					{
						const int32 I=Study.Pages[P].IndexOfByPredicate([Sample](const FLesson& R){return R.Id==Sample && R.Rank==3;});
						if (I>=0) { OpenStudy(P,I); return; }
					}
				}
			});
			for (int32 Frame=0;Frame<3;++Frame)
				After(At+.4f+Frame*.8f,[Sample,Frame]{
					FScreenshotRequest::RequestScreenshot(FString::Printf(TEXT("Lesson_%s_%d.png"),UTF8_TO_TCHAR(Sample),Frame),false,false);
				});
			At+=2.55f;
		}
		After(At,[]{ FPlatformMisc::RequestExit(false); });
		return;
	}
	// -SFCampPreview opens the live camp. -SFCampTest checks navigation in a disposable run.
	if (FParse::Param(FCommandLine::Get(), TEXT("SFCampPreview")) || FParse::Param(FCommandLine::Get(), TEXT("SFCampTest")))
	{
		StartStory(false);
		OpenCamp();
		if (FParse::Param(FCommandLine::Get(), TEXT("SFCampTest")) && Camp.Allies.Num() >= 2)
		{
			Battle.units[Camp.Allies[1]].job.jp = 70;
			After(2.f, [] { FScreenshotRequest::RequestScreenshot(TEXT("CampView.png"),false,false); });
			After(3.f, [this] { CampSelect(FCampMenu::Party,true); CampMove(1,0); });
			After(4.f, [] { FScreenshotRequest::RequestScreenshot(TEXT("RosterView.png"),false,false); });
			After(5.f, [this] {
				CampSelect(FCampMenu::Equip,true);
				StatusCancel();
				CampSelect(FCampMenu::Train,true);
			});
			After(5.4f, [] { FScreenshotRequest::RequestScreenshot(TEXT("LearnAim.png"),false,false); });
			After(6.f, [] { FScreenshotRequest::RequestScreenshot(TEXT("LearnView.png"),false,false); });
			After(6.8f, [] { FScreenshotRequest::RequestScreenshot(TEXT("LearnAfter.png"),false,false); });
			After(7.3f, [this] { CampSelect(-1,true); });
			After(8.f, [] { FScreenshotRequest::RequestScreenshot(TEXT("LearnPrompt.png"),false,false); });
			After(9.f, [this] {
				auto& Student = Battle.units[Camp.Allies[1]];
				bool Passed = State == ESFState::Learning && Camp.Ally == 1 && Study.Prompt;
				CampBack();
				Passed &= !Study.Prompt && Student.job.jp == 70;
				CampSelect(-1,true);
				CampSelect(-1,true);
				Passed &= Student.job.jp == 40 && Battle.SpellLv(Student,"fireball")==2;
				CampSelect(4,true);
				CampSelect(-1,true);
				CampSelect(-1,true);
				CampSelect(FStudy::Tab+3,true);
				CampSelect(-1,true);
				CampSelect(-1,true);
				Passed &= Student.job.jp == 0 && Battle.Linked(Student,"fireball");
				CampBack();
				Passed &= State == ESFState::Roster;
				CampBack();
				CampSelect(FCampMenu::Depart,true);
				Passed &= State == ESFState::StageSelect;
    VisitCamp();
				UE_LOG(LogTemp, Display, TEXT("CampTest passed=%d"), int32(Passed && State == ESFState::Camp));
				CampSelect(FCampMenu::Learn,true);
				CampSelect(FCampMenu::Train,true);
				CampSelect(4,true);
			});
			After(10.f, [] { FScreenshotRequest::RequestScreenshot(TEXT("LearnFrost.png"),false,false); });
			After(11.f, [this] {
				CampSelect(FStudy::Next,true);
				CampSelect(FStudy::Tab+3,true);
			});
			After(12.f, [] { FScreenshotRequest::RequestScreenshot(TEXT("LearnLinks.png"),false,false); });
			After(13.f, [this] {
				CampSelect(FStudy::Next,true);
				CampSelect(FStudy::Tab+4,true);
			});
			After(14.f, [] { FScreenshotRequest::RequestScreenshot(TEXT("LearnUltimate.png"),false,false); });
			After(15.f, [] { FPlatformMisc::RequestExit(false); });
		}
		return;
	}
	// Opens Seren's Fireball in Learn, then buys and switches branches on her Skill Tree the way the keys do.
	if (FParse::Param(FCommandLine::Get(), TEXT("TreePreview")))
	{
		for (int32 I=0; I<UnitActors.Num(); ++I)
			if (Battle.units[I].cls == "mage" && Battle.units[I].team == sf::Team::Player) Active = I;
		if (Active >= 0)
		{
			auto& Mage = Battle.units[Active];
			Mage.job = {};
			Mage.job.jp = 180;
			OpenCamp();
			Camp.Ally = Camp.Allies.Find(Active);
			State = ESFState::Roster;
			OpenStudy(0,0);
			After(2.f, [] { FScreenshotRequest::RequestScreenshot(TEXT("TreeLearn.png"),false,true); });
			After(3.f, [this] {
				CampSelect(FStudy::Grow,true);
				for (int32 Node : {0,1,2}) // Forceful, Blast Wave, then Wildfire
				{
					CampSelect(FStudy::Node+Node,true);
					CampSelect(-1,true);
					CampSelect(-1,true);
				}
				const auto& Student = Battle.units[Camp.Allies[Camp.Ally]];
				const auto Twist = Battle.AbFor(Student,"fireball").twist;
				const bool Passed = Student.job.jp==70 && Twist.spread && !Twist.push && Study.Tree=="fireball";
				UE_LOG(LogTemp, Display, TEXT("TreePreview purchases=%d balance=%d"), int32(Passed), Student.job.jp);
			});
			After(4.f, [] { FScreenshotRequest::RequestScreenshot(TEXT("TreeFireball.png"),false,true); });
			After(5.f, [this] { OpenTree("frost"); TreeMove(1,0); });
			After(6.f, [] { FScreenshotRequest::RequestScreenshot(TEXT("TreeFrost.png"),false,true); });
			After(7.f, [this] { OpenTree("chain"); });
			After(8.f, [] { FScreenshotRequest::RequestScreenshot(TEXT("TreeChain.png"),false,true); });
			After(9.f, [] { FPlatformMisc::RequestExit(false); });
			return;
		}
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
			auto& Mage = Battle.units[Active];
			Mage.job = {};
			Mage.job.jp = 100;
			OpenCamp();
			Camp.Ally = Camp.Allies.Find(Active);
			State = ESFState::Roster;
			OpenStudy();
			for (int32 Pick : {1,4,FStudy::Tab+3,FStudy::Tab+4})
			{
				StudySelect(Pick,true);
				if (Study.Page==4)
				{
					const int32 UltimatePick = Study.Pages[4].IndexOfByPredicate([&](const FLesson& R){
						return R.Id==(KnightPreview ? "earthbreaker" : WhitePreview ? "daybreak" : "sunfall");
					});
					if (UltimatePick<0) break;
					StudySelect(UltimatePick,true);
				}
				StudySelect(-1,true);
				StudySelect(-1,true);
			}
			const bool Passed = Mage.job.jp == 0 && Battle.Linked(Mage,KnightPreview ? "shockwave" : WhitePreview ? "renewal" : "fireball") && Battle.SpellLv(Mage,KnightPreview ? "earthbreaker" : WhitePreview ? "daybreak" : "sunfall") == 1;
			UE_LOG(LogTemp, Display, TEXT("MasteryPreview purchases=%d balance=%d"), int32(Passed), Mage.job.jp);
			Hint = KnightPreview ? TEXT("Vanguard and Guardian linked    /    Bulwark learned") : WhitePreview ? TEXT("Restoration and Divine linked    /    Grace learned") : TEXT("Fire and Ice linked    /    Steam learned");
			After(1.2f, [WhitePreview,KnightPreview] { FScreenshotRequest::RequestScreenshot(KnightPreview ? TEXT("KnightMastery.png") : WhitePreview ? TEXT("WhiteMastery.png") : TEXT("MasteryTree.png"),false,true); });
			OpenStudy(3,0);
			Results = FSFResults();
			After(2.f, [] { FPlatformMisc::RequestExit(false); });
			return;
		}
	}
#endif
	#if !UE_BUILD_SHIPPING
 if (FParse::Param(FCommandLine::Get(), TEXT("CampaignCheck")) && GI)
 {
  auto Capture = [this](float Delay,const TCHAR* File) {
   After(Delay,[File] { FScreenshotRequest::RequestScreenshot(FString(File)+TEXT(".png"),true,false); });
  };
  if (GI->bEnterCamp)
  {
   // Use the regular post-victory camp entry below.
   const auto& Hero=Battle.units[1];
   UE_LOG(LogTemp,Display,TEXT("CampaignCheck camp level=%d exp=%d jp=%d growth=%d"),Hero.job.level,Hero.job.exp,Hero.job.jp,Hero.job.growth.hp);
   Capture(1.f,TEXT("CampaignCamp"));
   After(1.6f,[this]{CampSelect(FCampMenu::Party,true);});
   Capture(2.f,TEXT("CampaignRoster"));
   After(2.65f,[this]{CampMove(-1,0); CampSelect(FCampMenu::Inspect,true);});
   Capture(3.f,TEXT("CampaignRowan"));
   After(3.6f,[this]{StatusCancel();CampBack();CampSelect(FCampMenu::Depart,true);});
   Capture(4.f,TEXT("CampaignNext"));
   After(5.f,[]{FPlatformMisc::RequestExit(false);});
  }
  else
  {
   State=ESFState::Title;
   After(1.f,[this]{ Advance(); });
   Capture(1.5f,TEXT("CampaignMap"));
   After(2.1f,[this]{ Advance(); });
   Capture(2.7f,TEXT("CampaignPrep"));
   After(3.4f,[this]{ Status.Sel=StatusRows()-1; StatusConfirm(); });
   Capture(5.8f,TEXT("CampaignStory"));
   After(6.5f,[this,Capture]{
    SkipScene();
    Active=1;
    Battle.units[1].job.exp=90;
    Execute(1,Battle.AbFor(Battle.units[1],"fireball"),8,7);
    AfterAnim=[this,Capture]{ShowResults(true);Capture(1.2f,TEXT("CampaignWin"));After(2.f,[this]{Advance();});};
   });
   Capture(8.5f,TEXT("CampaignLevel"));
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
	else if (GI && GI->bEnterCamp)
 {
  GI->bEnterCamp = false;
  OpenCamp();
 }
 else OpenPrepare();
#if !UE_BUILD_SHIPPING
	if (FParse::Param(FCommandLine::Get(), TEXT("SFTour")))
	{
		StartStory(false);
		RunTour();
	}
	if (FParse::Param(FCommandLine::Get(), TEXT("SFPerf")))
	{
		BeginBattle();
		RunPerf();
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
		else BeginBattle();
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
		SelectedStage = StageIndex;
		State = ESFState::StageSelect;
		SceneAge = 0.f;
		Sfx(TEXT("menu_open"));
	}
	else if (State == ESFState::StageSelect)
	{
		if (GI)
		{
			GI->bShowTitle = false;
			GI->StageIndex = SelectedStage;
		}
		if (GI && SelectedStage != StageIndex) ReloadForNextBattle();
		else OpenPrepare();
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
			else BeginBattle();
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
				GI->StageIndex = (StageIndex+1) % GetStageCount();
    GI->bEnterCamp = true;
    GI->bShowTitle = false;
			}
			else GI->PartyXp = GI->PartyXpAtStart; // a retry starts from what the party knew going in
		}
		ReloadForNextBattle();
	}
}

// ------------------------------------------------------------------ status screen and party preparation
void ASFBattleManager::OpenMap()
{
 if (AtCamp()) SelectedStage = StageIndex;
 SaveGear();
 if (USFGameInstance* GI = Campaign()) GI->PartyXp = Battle.CollectXP();
 Status = {};
 State = ESFState::StageSelect;
 SceneAge = 0.f;
 Sfx(TEXT("menu_open"));
}

void ASFBattleManager::VisitCamp()
{
 if (State == ESFState::StageSelect && !bReloading) OpenCamp();
}

void ASFBattleManager::OpenCamp()
{
	Status = {};
	Camp = {};
	for (const sf::Unit& U : Battle.units)
		if (U.team == sf::Team::Player) Camp.Allies.Add(U.id);
	if (Camp.Allies.IsEmpty()) { OpenPrepare(); return; }
	State = ESFState::Camp;
	SceneAge = 0.f;
}

void ASFBattleManager::CampMove(int32 Horizontal, int32 Vertical)
{
	if (State == ESFState::Learning)
	{
		if (!Study.Tree.empty()) { TreeMove(Horizontal,Vertical); return; }
		if (Study.Prompt) return;
		if (Horizontal)
		{
			int32 Page = Study.Page;
			do { Page = (Page + Horizontal + 5) % 5; } while (Study.Pages[Page].IsEmpty());
			StudySelect(FStudy::Tab + Page,true);
		}
		else
		{
			const TArray<int32> View = StudyView();
			StudySelect(View[(View.Find(Study.Pick) + Vertical + View.Num()) % View.Num()],false);
		}
		return;
	}
	if (Camp.bOverlay)
	{
		if (Camp.Row == FCampMenu::Inventory)
			Camp.Scroll = FMath::Clamp(Camp.Scroll + Vertical, 0, FMath::Max(0, int32(Gear.bag.size()) - 8));
		return;
	}
	if (State == ESFState::Camp)
		Camp.Row = (Camp.Row + Vertical + FCampMenu::Rows) % FCampMenu::Rows;
	else
	{
		Camp.Ally = (Camp.Ally + Horizontal + Camp.Allies.Num()) % Camp.Allies.Num();
		Camp.Action = (Camp.Action + Vertical + FCampMenu::Actions) % FCampMenu::Actions;
	}
	Sfx(TEXT("menu_move"));
}

void ASFBattleManager::CampSelect(int32 Code, bool bConfirm)
{
	if (State == ESFState::Learning) { StudySelect(Code,bConfirm); return; }
	if (Code == FCampMenu::Back) { if (bConfirm) CampBack(); return; }
	if (Camp.bOverlay) { if (bConfirm) CampBack(); return; }
	if (State == ESFState::Camp)
	{
		if (Code >= FCampMenu::Rows) return;
		if (Code >= 0) Camp.Row = Code;
		if (!bConfirm) return;
		Sfx(TEXT("menu_confirm"));
		if (Camp.Row == FCampMenu::Depart) { OpenMap(); return; }
		if (Camp.Row == FCampMenu::Inventory || Camp.Row == FCampMenu::Journal)
		{
			Camp.Scroll = 0;
			Camp.bOverlay = true;
			return;
		}
		Camp.Action = Camp.Row == FCampMenu::Learn ? FCampMenu::Train :
			Camp.Row == FCampMenu::Equipment ? FCampMenu::Equip : FCampMenu::Inspect;
		State = ESFState::Roster;
		return;
	}
	if (Code >= FCampMenu::Card)
	{
		if (!Camp.Allies.IsValidIndex(Code - FCampMenu::Card)) return;
		Camp.Ally = Code - FCampMenu::Card;
	}
	else if (Code >= 0 && Code < FCampMenu::Actions) Camp.Action = Code;
	if (!bConfirm) return;
	Sfx(TEXT("menu_confirm"));
	if (Camp.Action == FCampMenu::Leave) { OpenMap(); return; }
	if (Camp.Action == FCampMenu::Train) { OpenStudy(); return; }
	Status = {};
	Status.Unit = Camp.Allies[Camp.Ally];
	Status.bOpen = true;
	Status.bEdit = Camp.Action != FCampMenu::Inspect;
	Status.Sel = 0;
}

void ASFBattleManager::CampBack()
{
	if (State == ESFState::Learning)
	{
		if (Study.Prompt) Study.Prompt = false;
		else if (!Study.Tree.empty()) Study.Tree.clear();
		else State = ESFState::Roster;
	}
	else if (Camp.bOverlay) Camp.bOverlay = false;
	else if (State == ESFState::Roster) State = ESFState::Camp;
	else Camp.Row = FCampMenu::Depart;
	Sfx(TEXT("menu_cancel"));
}

void ASFBattleManager::OpenPrepare()
{
	State = ESFState::Prepare;
	Hint.Reset();
	Status = FSFStatusScreen();
	Status.bOpen = Status.bEdit = true;
 Status.Sel = StatusRows() - 1;
	Sfx(TEXT("menu_confirm"));
}

int32 ASFBattleManager::StatusRows() const
{
	if (Status.Unit < 0 || Status.Unit >= static_cast<int32>(Battle.units.size())) return 0;
	return sf::SLOTS + static_cast<int32>(Battle.units[Status.Unit].spells.size()) + (Status.bEdit ? 1 : 0);
}

void ASFBattleManager::TrainingPage(int32 Page)
{
	if (State!=ESFState::Prepare || !Status.bEdit || Status.bPicker || Page<0 || Page>4 ||
		Battle.units[Status.Unit].team!=sf::Team::Player) return;
	Status.Academy=Page;
	Status.Row=Status.Sel=0;
	Status.Armed=-1;
	Sfx(TEXT("menu_open"));
}

void ASFBattleManager::StatusMove(int32 Delta)
{
	if (Status.Academy)
	{
		const int32 Count=int32(sf::Training(Battle,Battle.units[Status.Unit],Status.Academy).size());
		if (Count) Status.Row=(Status.Row+Delta+Count)%Count;
		Status.Armed=-1;
		return;
	}
	const int32 N = Status.bPicker ? Status.Picks.Num() : StatusRows();
	if (N <= 0) return;
	int32& S = Status.bPicker ? Status.PickSel : Status.Sel;
	S = (S + Delta + N) % N;
	Sfx(TEXT("menu_move"));
}

void ASFBattleManager::StatusShow(int32 UnitIdx)
{
	const int32 N = static_cast<int32>(Battle.units.size());
	if (AtCamp() && !Camp.Allies.Contains(UnitIdx)) return;
	if (UnitIdx < 0 || UnitIdx >= N || UnitIdx == Status.Unit) return;
	const bool bOnBegin = Status.bEdit && Status.Sel == StatusRows() - 1;
	if (Status.Academy && Battle.units[UnitIdx].team!=sf::Team::Player) return;
	Status.Row=0;
	Status.Armed=-1;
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
		if (Battle.units[i].alive && (!AtCamp() || Camp.Allies.Contains(i)) && (!Status.Academy || Battle.units[i].team==sf::Team::Player)) break;
	}
	StatusShow(i);
}

void ASFBattleManager::StatusHover(int32 Code)
{
	if (Status.Academy)
	{
		if (Code>=500 && Code-500!=Status.Row) { Status.Row=Code-500; Status.Armed=-1; }
		return;
	}
	if (Code>=400) return;
	if (Code >= 200)
	{
		if (Status.bPicker && Status.Picks.IsValidIndex(Code - 200) && Status.PickSel != Code - 200) { Status.PickSel = Code - 200; Sfx(TEXT("menu_move")); }
	}
	else if (Code >= 0 && Code < 100 && !Status.bPicker && Code < StatusRows() && Code != Status.Sel) { Status.Sel = Code; Sfx(TEXT("menu_move")); }
}

void ASFBattleManager::StatusClick(int32 Code)
{
	if (Code>=400 && Code<=404) { TrainingPage(Code-400); return; }
	if (Status.Academy && Code>=500) { StatusHover(Code); StatusConfirm(); return; }
	if (Status.Academy && (Code<100 || Code>=200)) return;
	if (Code >= 200) { StatusHover(Code); StatusConfirm(); }
	else if (Code >= 100) StatusShow(Code - 100);
	else if (Status.bPicker) { Status.bPicker = false; Sfx(TEXT("menu_cancel")); }
	else if (Code >= 0) { StatusHover(Code); StatusConfirm(); }
}

void ASFBattleManager::StatusConfirm()
{
	if (Status.Academy && State==ESFState::Prepare && Status.bEdit)
	{
		auto& Hero=Battle.units[Status.Unit];
		const auto Rows=sf::Training(Battle,Hero,Status.Academy);
		if (Status.Row<0 || Status.Row>=int32(Rows.size()) || !Rows[Status.Row].enabled) { Sfx(TEXT("menu_denied")); return; }
		if (Status.Academy<=2 && Status.Armed!=Status.Row) { Status.Armed=Status.Row; return; }
		Status.Armed=-1;
		if (sf::Train(Battle,Hero,Gear,Status.Academy,Status.Row))
		{
			SaveGear();
			if (auto* GI=Campaign()) GI->PartyXpAtStart=GI->PartyXp=Battle.CollectXP();
			Sfx(TEXT("levelup"));
		}
		return;
	}
	if (Status.bPicker) { ApplyPick(); return; }
	if (!Status.bEdit) return; // in battle it's a page to read; Esc closes it
	if (Status.Sel == StatusRows() - 1)
	{
		if (AtCamp()) { StatusCancel(); return; }
		SaveGear();
		Status.bOpen = false;
		Sfx(TEXT("menu_confirm"));
		if (USFGameInstance* GI = Campaign()) GI->PartyXpAtStart = GI->PartyXp = Battle.CollectXP();
  StartStory(false);
	}
	else if (Status.Sel < sf::SLOTS) OpenPicker();
}

void ASFBattleManager::StatusCancel()
{
	if (Status.Academy) { if (Status.Armed>=0) Status.Armed=-1; else TrainingPage(0); return; }
	if (Status.bPicker) { Status.bPicker = false; Sfx(TEXT("menu_cancel")); return; }
	if (AtCamp())
	{
		Camp.Ally = Camp.Allies.IndexOfByKey(Status.Unit);
		Status.bOpen = false;
		Sfx(TEXT("menu_cancel"));
		return;
	}
	if (State == ESFState::Prepare) { OpenMap(); return; }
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

// Dev only: -SFPerf (with -SFChapter=1..3) logs the frame's cost, then again with one feature switched off at a time.
void ASFBattleManager::RunPerf()
{
#if !UE_BUILD_SHIPPING
	struct FCase { const TCHAR* Name; const TCHAR* Off; const TCHAR* On; };
	static const FCase Cases[] = {
		{TEXT("battle opening"), TEXT(""), TEXT("")},
		{TEXT("first turns"), TEXT(""), TEXT("")},
		{TEXT("first turns, later"), TEXT(""), TEXT("")},
		{TEXT("everything on"), TEXT(""), TEXT("")},
		{TEXT("everything on, repeat"), TEXT(""), TEXT("")},
		{TEXT("fast light refresh"), TEXT("r.LumenScene.SurfaceCache.CardCaptureRefreshFraction 0.125"), TEXT("r.LumenScene.SurfaceCache.CardCaptureRefreshFraction 0.02")},
		{TEXT("no characters"), TEXT("SF.Units 0"), TEXT("SF.Units 1")},
		{TEXT("no trees or rocks"), TEXT("SF.Props 0"), TEXT("SF.Props 1")},
		{TEXT("no spells or fire"), TEXT("SF.Fields 0"), TEXT("SF.Fields 1")},
		{TEXT("no HUD"), TEXT("showflag.HUD 0"), TEXT("showflag.HUD 1")},
		{TEXT("no shadows"), TEXT("showflag.DynamicShadows 0"), TEXT("showflag.DynamicShadows 1")},
		{TEXT("no virtual shadow maps"), TEXT("r.Shadow.Virtual.Enable 0"), TEXT("r.Shadow.Virtual.Enable 1")},
		{TEXT("no bounce light"), TEXT("r.DynamicGlobalIlluminationMethod 0"), TEXT("r.DynamicGlobalIlluminationMethod 1")},
		{TEXT("software bounce light"), TEXT("r.Lumen.HardwareRayTracing 0"), TEXT("r.Lumen.HardwareRayTracing 1")},
		{TEXT("bounce light quality 1"), TEXT("SF.Gather 1"), TEXT("SF.Gather 2")},
		{TEXT("no reflections"), TEXT("r.ReflectionMethod 0"), TEXT("r.ReflectionMethod 1")},
		{TEXT("no ray tracing scene"), TEXT("r.RayTracing.Enable 0"), TEXT("r.RayTracing.Enable 1")},
		{TEXT("no depth of field"), TEXT("r.DepthOfFieldQuality 0"), TEXT("r.DepthOfFieldQuality 2")},
		{TEXT("no post materials"), TEXT("showflag.PostProcessMaterial 0"), TEXT("showflag.PostProcessMaterial 1")},
		{TEXT("no live sky capture"), TEXT("SF.Sky 0"), TEXT("SF.Sky 1")},
		{TEXT("75% resolution"), TEXT("r.ScreenPercentage 75"), TEXT("r.ScreenPercentage 0")},
		{TEXT("67% resolution"), TEXT("r.ScreenPercentage 67"), TEXT("r.ScreenPercentage 0")},
		{TEXT("50% resolution"), TEXT("r.ScreenPercentage 50"), TEXT("r.ScreenPercentage 0")},
		{TEXT("everything on again"), TEXT(""), TEXT("")},
	};
	auto Run = [this](const TCHAR* Line) {
		FString Cmd(Line), Key, Val;
		if (Cmd.IsEmpty()) return;
		if (!Cmd.StartsWith(TEXT("SF.")) || !Cmd.Split(TEXT(" "), &Key, &Val)) { GEngine->Exec(GetWorld(), *Cmd); return; }
		const bool bOn = Val != TEXT("0");
		if (Key == TEXT("SF.Units")) { for (ASFUnitActor* A : UnitActors) { A->SetActorHiddenInGame(!bOn); A->SetActorTickEnabled(bOn); } }
		else if (Key == TEXT("SF.Gather")) { if (PostVolume) PostVolume->Settings.LumenFinalGatherQuality = FCString::Atof(*Val); }
		else if (Key == TEXT("SF.Sky"))
		{
			for (TActorIterator<ASkyLight> It(GetWorld()); It; ++It)
				if (USkyLightComponent* L = It->GetLightComponent()) { L->bRealTimeCapture = bOn; L->MarkRenderStateDirty(); }
		}
		else
		{
			const bool bFields = Key == TEXT("SF.Fields");
			TInlineComponentArray<UPrimitiveComponent*> All(this);
			for (UPrimitiveComponent* C : All)
			{
				const UInstancedStaticMeshComponent* Ism = Cast<UInstancedStaticMeshComponent>(C);
				const bool bField = C == FieldDetail || C == Splats || FieldISMs.Contains(Ism);
				if (bField ? bFields : !bFields && !Ism) C->SetVisibility(bOn);
			}
		}
	};
	struct FSums { double Wall = 0., Worst = 0., Last = 0., Game = 0., Render = 0., Rhi = 0., Gpu = 0.; int32 N = 0; };
	for (const TCHAR* Var : {TEXT("t.MaxFPS"), TEXT("r.VSync"), TEXT("r.VSyncEditor"), TEXT("rhi.SyncInterval"), TEXT("t.IdleWhenNotForeground"), TEXT("sg.GlobalIlluminationQuality"), TEXT("sg.ShadowQuality"), TEXT("sg.PostProcessQuality"), TEXT("r.ScreenPercentage")})
		if (const IConsoleVariable* C = IConsoleManager::Get().FindConsoleVariable(Var)) { UE_LOG(LogTemp, Display, TEXT("Perf: setting %s = %s"), Var, *C->GetString()); }
	UE_LOG(LogTemp, Display, TEXT("Perf: setting tick limit = %.1f, smoothing %d"), GEngine->GetMaxTickRate(.01f, false), GEngine->bSmoothFrameRate ? 1 : 0);
	// The battle runs as normal and stops at the player's first menu. -SFPerfQuick keeps only the plain readings.
	const bool bQuick = FParse::Param(FCommandLine::Get(), TEXT("SFPerfQuick"));
	float At = 1.f;
	int32 Done = 0;
	for (const FCase& Case : Cases)
	{
		if (bQuick && ++Done > 5) break;
		const TCHAR *Name = Case.Name, *Off = Case.Off, *On = Case.On;
		After(At, [Run, Off] { Run(Off); });
		TSharedRef<FSums> Sum = MakeShared<FSums>();
		After(At + 1.2f, [this, Sum] {
			Sum->Wall = FPlatformTime::Seconds();
			PerfSample = [Sum] {
				Sum->Game += FPlatformTime::ToMilliseconds(GGameThreadTime);
				Sum->Render += FPlatformTime::ToMilliseconds(GRenderThreadTime);
				Sum->Rhi += FPlatformTime::ToMilliseconds(GRHIThreadTime);
				Sum->Gpu += FPlatformTime::ToMilliseconds(RHIGetGPUFrameCycles());
				const double Now = FPlatformTime::Seconds();
				if (Sum->Last > 0.) Sum->Worst = FMath::Max(Sum->Worst, (Now - Sum->Last) * 1000.);
				Sum->Last = Now;
				++Sum->N;
			};
		});
		After(At + 3.2f, [this, Sum, Name, Run, On] {
			PerfSample = nullptr;
			const double N = FMath::Max(1, Sum->N), Ms = (FPlatformTime::Seconds() - Sum->Wall) * 1000. / N;
			UE_LOG(LogTemp, Display, TEXT("Perf: %-24s %5.1f fps  frame %5.2f  game %5.2f  render %5.2f  rhi %5.2f  gpu %5.2f ms"), Name, 1000. / Ms, Ms, Sum->Game / N, Sum->Render / N, Sum->Rhi / N, Sum->Gpu / N);
			UE_LOG(LogTemp, Display, TEXT("Perf:   slowest frame %.1f ms, screen %d"), Sum->Worst, static_cast<int32>(State));
			Run(On);
		});
		At += 3.6f;
	}
	After(At, [this] { UE_LOG(LogTemp, Display, TEXT("Perf: gpu passes follow")); GEngine->Exec(GetWorld(), TEXT("r.ProfileGPU.ShowUI 0")); GEngine->Exec(GetWorld(), TEXT("ProfileGPU")); });
	After(At + 3.f, [] { UE_LOG(LogTemp, Display, TEXT("Perf: done")); FPlatformMisc::RequestExit(false); });
#endif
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
	After(15.f, [this] {
		const uint64 Frames = GFrameCounter;
		After(2.f, [Frames] { UE_LOG(LogTemp, Display, TEXT("Tour: %.0f frames a second"), (GFrameCounter - Frames) / 2.); });
	});
	After(20.f, [this] { UnitActors[0]->Lunge(UnitActors[0]->GetActorLocation() + FVector(0, 100, 0)); UnitActors[1]->Cast(1.f, true); UnitActors[2]->Cast(1.f, false); });
	Shot(20.2f, TEXT("09_action_a"));
	Shot(20.42f, TEXT("09_action_b"));
	Shot(20.75f, TEXT("09_action_c"));
	After(21.5f, [this, Close] { Close(static_cast<int32>(UnitActors.Num()) - 1, 1.f); });
	After(22.3f, [this] { CutInUnit = TEXT("Aldric"); CutInAge = 0.f; });
	Shot(22.6f, TEXT("09_cutin"));
	Shot(23.5f, TEXT("10_enemy"));
	After(23.6f, [this, Close] { Battle.units[0].hp = 5; Close(0, 1.f); });
	Shot(24.8f, TEXT("10_kneel"));
	After(24.9f, [this, Close] { Close(0, 1.f); if (ASFCameraPawn* Cam = CameraPawn()) Cam->RotateStep(2); });
	Shot(26.f, TEXT("10_behind"));
	After(26.5f, [this] { ShowResults(true); });
	Shot(29.f, TEXT("11_results"));
#endif
}

void ASFBattleManager::SkipScene()
{
	if (bReloading) return;
	if (State == ESFState::StageSelect)
	{
  VisitCamp();
		SceneAge = 0.f;
		return;
	}
	if (State != ESFState::Story) return;
	const std::vector<sf::StoryLine>& Lines = bOutro ? GetStage().outro : GetStage().intro;
	StoryIdx = FMath::Max(0, static_cast<int32>(Lines.size()) - 1);
 SceneAge = 100.f;
 Advance();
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

template<class TPainting>
static UTexture2D* MakeHighlandsTexture(const TPainting& Sheet)
{
	static_assert(static_cast<int32>(ESFTerrain::Count) == SFHighlands::Water + 1);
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

// One transient board texture. Never cache a seeded painting across level loads.
template<typename FRowPainter>
static UTexture2D* Paint4K(FRowPainter PaintRow)
{
	constexpr int32 Size = SFVariation::Atlas::Detail;
	UTexture2D* Tex = UTexture2D::CreateTransient(Size, Size, PF_B8G8R8A8);
	if (!Tex) return nullptr;
	Tex->SRGB = true;
	Tex->NeverStream = true;
	Tex->Filter = TF_Trilinear;
	auto& Levels = Tex->GetPlatformData()->Mips;
	auto* Prev = static_cast<uint32*>(Levels[0].BulkData.Lock(LOCK_READ_WRITE));
	ParallelFor(Size, [&](int32 Y) { PaintRow(Y, Prev + Y*Size); });
	for (int32 Dim = Size/2; Dim >= 1; Dim /= 2)
	{
		auto* Level = new FTexture2DMipMap(Dim, Dim, 1);
		Levels.Add(Level);
		Level->BulkData.Lock(LOCK_READ_WRITE);
		auto* Next = reinterpret_cast<uint32*>(Level->BulkData.Realloc(int64(Dim)*Dim*4));
		ParallelFor(Dim, [=](int32 Y)
		{
			const uint32* Row = Prev + 4*Dim*Y;
			for (int32 X=0; X<Dim; ++X, Row+=2)
			{
				const auto Average = [Row,Dim](int32 Shift)
				{
					return (((Row[0]>>Shift)&255) + ((Row[1]>>Shift)&255) +
						((Row[2*Dim]>>Shift)&255) + ((Row[2*Dim+1]>>Shift)&255) + 2) / 4;
				};
				Next[Y*Dim+X] = 0xff000000u | (Average(16)<<16) | (Average(8)<<8) | Average(0);
			}
		});
		Levels[Levels.Num()-2].BulkData.Unlock();
		Prev = Next;
	}
	Levels.Last().BulkData.Unlock();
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
	int32 TerrainSeed = 0;
	if (!FParse::Value(FCommandLine::Get(), TEXT("TerrainSeed="), TerrainSeed))
		TerrainSeed = FGuid::NewGuid().A & 0x7fffffff;
	const uint32 ArtSeed = SFVariation::Roll(TerrainSeed, StageIndex, 0, 7);
	UE_LOG(LogTemp, Display, TEXT("Board art -TerrainSeed=%d"), TerrainSeed);
	int Kinds[sf::W * sf::D];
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
			if (Battle.IsShore(X, Z)) K = ESFTerrain::Sand;
			if (T.bridge) K = ESFTerrain::Water;
			Terrain[Z * sf::W + X] = K;
			Kinds[Z * sf::W + X] = static_cast<int>(K);
			Battle.tiles[Z][X].grass = K == ESFTerrain::Grass || K == ESFTerrain::Lush;
		}

	UTexture2D* GeneratedTop = nullptr;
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
		I->SetNumCustomDataFloats(3);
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
			M->SetScalarParameterValue(TEXT("HalfBoard"), sf::W * TileSize / 200.f);
			M->SetVectorParameterValue(TEXT("Color"), Hex(Pal[k].TopLight)); // BasicShapeMaterial fallback
			// drop T_<Kind>_Top / T_<Kind>_Side textures into /Game/Splatfall/Tiles to paint tiles with your own art
			UTexture* TopTex = LoadObject<UTexture>(nullptr, *FString::Printf(TEXT("/Game/Splatfall/Tiles/T_%s_Top.T_%s_Top"), KindKey[k], KindKey[k]), nullptr, LOAD_NoWarn | LOAD_Quiet);
			UTexture* SideTex = LoadObject<UTexture>(nullptr, *FString::Printf(TEXT("/Game/Splatfall/Tiles/T_%s_Side.T_%s_Side"), KindKey[k], KindKey[k]), nullptr, LOAD_NoWarn | LOAD_Quiet);
			// Imported art uses one cell. Generated tops cover the board and walls repeat every four cells.
			M->SetScalarParameterValue(TEXT("TopScale"), TopTex ? 1.f : 100.f / (sf::W * TileSize));
			M->SetScalarParameterValue(TEXT("SideScale"), SideTex ? 1.f : .25f);
			const bool bImportedTop = TopTex != nullptr;
			const bool bImportedSide = SideTex != nullptr;
			if (!TopTex)
			{
				if (!GeneratedTop)
				{
					const SFVariation::Atlas BoardArt(Battle, Kinds, Area, ArtSeed);
					GeneratedTop = Paint4K([&](int32 Y, uint32* Dest) { BoardArt.DetailRow(Y,Dest,Kinds,ArtSeed); });
					if (!GeneratedTop) GeneratedTop = MakeHighlandsTexture(BoardArt);
				}
				TopTex = GeneratedTop;
			}
			if (!SideTex) SideTex = MakeHighlandsTexture(SFHighlands::Sheet(k, true, Area));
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

	SFEnvironment::FKit Kit(bFrost, bAbbey);
	// Author scenery in 100-unit cells, scale XY once on the finished mesh.
	const FVector KitScale(TileSize / 100.f, TileSize / 100.f, 1.f);
	// Grass blades and flowers: one instanced component per mesh and colour. As separate objects they cost more than the board.
	TArray<TPair<uint32, UInstancedStaticMeshComponent*>> Tufts;
	auto Prop = [this, &Tufts](UStaticMesh* Mesh, const FVector& At, const FRotator& Rot, const FVector& Scale, const FLinearColor& Color) {
		const uint32 Key = HashCombine(GetTypeHash(Mesh), GetTypeHash(Color));
		UInstancedStaticMeshComponent* C = nullptr;
		for (const TPair<uint32, UInstancedStaticMeshComponent*>& Pair : Tufts)
			if (Pair.Key == Key) C = Pair.Value;
		if (!C)
		{
			C = NewObject<UInstancedStaticMeshComponent>(this);
			C->SetStaticMesh(Mesh);
			C->SetupAttachment(RootComponent);
			C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			C->SetCastShadow(false);
			C->SetCanEverAffectNavigation(false);
			C->bAffectDynamicIndirectLighting = false; // too small to bounce light anyone would notice
			C->SetVisibleInRayTracing(false);
			if (BaseMaterial)
			{
				UMaterialInstanceDynamic* M = UMaterialInstanceDynamic::Create(BaseMaterial, this);
				M->SetVectorParameterValue(TEXT("Color"), Color);
				C->SetMaterial(0, M);
			}
			C->RegisterComponent();
			AddInstanceComponent(C);
			Tufts.Emplace(Key, C);
		}
		C->AddInstance(FTransform(Rot, At, Scale), false);
	};

	const float Base = 700.f; // tall cliff walls, so the board reads as a diorama floating in the haze
	for (int32 Z = 0; Z < sf::D; ++Z)
	{
		for (int32 X = 0; X < sf::W; ++X)
		{
			const sf::Tile& T = Battle.tiles[Z][X];
			const ESFTerrain K = TerrainAt(X, Z);
			const FVector Top = TileTop(X, Z) - FVector(0, 0, T.bridge ? 30.f : T.water ? 12.f : 0.f);
			const float H = Top.Z + Base;
			const FTransform Xf(FRotator::ZeroRotator, FVector(Top.X, Top.Y, (Top.Z - Base) * .5f), FVector(TileSize / 100.f, TileSize / 100.f, H / 100.f));
			UInstancedStaticMeshComponent* I = TileISMs[static_cast<int32>(K)];
			const int32 Idx = I->AddInstance(Xf, false);
			I->SetCustomDataValue(Idx, 0, Top.Z / 100.f, false);
			if (K == ESFTerrain::Water)
			{
				auto Bank = [this](int32 A, int32 B) {
					return sf::Battle::InBounds(A,B) && TerrainAt(A,B) != ESFTerrain::Water;
				};
				const int32 Banks = Bank(X-1,Z) + 2*Bank(X+1,Z) + 4*Bank(X,Z-1) + 8*Bank(X,Z+1);
				I->SetCustomDataValue(Idx, 2, float(Banks), false);
			}
			if (const int32 Faces = SFVariation::Outlets(Battle, X, Z))
			{
				const bool Frozen = Battle.FieldAt(X,Z) == sf::Field::Ice;
				Outlets.Add(FOutlet{X,Z,Idx,Faces,Frozen});
				I->SetCustomDataValue(Idx, 1, Frozen ? -float(Faces) : float(Faces), false);
			}

			const FVector Center = TileTop(X, Z);
			const FVector KitCenter = Center / KitScale;
			if (T.bridge)
			{
				Kit.Bridge(KitCenter, SFVariation::AcrossX(Battle, X, Z));
				// The water cube below the boards is too low for cursor traces.
				auto* Deck = NewObject<UBoxComponent>(this);
				Deck->SetupAttachment(RootComponent);
				Deck->SetRelativeLocation(Center - FVector(0,0,3));
				Deck->SetBoxExtent(FVector(TileSize*.5f,TileSize*.5f,3));
				Deck->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
				Deck->SetCollisionResponseToAllChannels(ECR_Ignore);
				Deck->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
				Deck->SetCanEverAffectNavigation(false);
				Deck->RegisterComponent();
				AddInstanceComponent(Deck);
				continue;
			}
			if (T.water) continue;
			const int32 DX[] = {1, 0, -1, 0}, DZ[] = {0, 1, 0, -1};
			for (int32 Edge = 0; Edge < 4; ++Edge)
			{
				const int32 Ex = X + DX[Edge], Ez = Z + DZ[Edge];
				const bool bOutside = !sf::Battle::InBounds(Ex, Ez);
				const bool bBank = !bOutside && Battle.tiles[Ez][Ex].water;
				const float Drop = bOutside ? 155.f : float(Top.Z - TileTop(Ex, Ez).Z);
				if (Drop < 15.f) continue;
				const bool bSteps = bAbbey && SFVariation::Stair(Battle, X, Z, DX[Edge], DZ[Edge]);
				Kit.Dice.Initialize(SFVariation::Roll(ArtSeed, X, Z, 2 + Edge));
				Kit.Edge(KitCenter, FVector(DX[Edge], DZ[Edge], 0), Drop, bBank, bSteps);
			}
			Kit.Dice.Initialize(SFVariation::Roll(ArtSeed, X, Z, 6));
			FRandomStream R(SFVariation::Roll(ArtSeed, X, Z, 7));
			if (T.tree)
			{
				if (bAbbey) Kit.Pillar(KitCenter, R.FRandRange(78.f, 116.f));
				else Kit.Tree(KitCenter, bFrost || T.h >= 3);
			}
			else if (T.crystal) Kit.Crystal(KitCenter);
			else if (T.blocked) Kit.Rock(KitCenter, 39, 37, 46, SFEnvironment::FKit::Slate);
			else if (T.field == sf::Field::None && R.FRand() < (bAbbey ? .11f : bFrost ? .18f : Battle.CanIgnite(X,Z) ? 0.f : .22f))
			{
				// little set dressing, kept low so it never hides a unit
				const int32 Kind = static_cast<int32>(K);
				if (!bAbbey && Kind <= static_cast<int32>(ESFTerrain::Earth))
				{
					for (int32 t = 0; t < (K == ESFTerrain::Lush ? 3 : 2); ++t)
					{
						const FVector P = Center + KitScale * FVector(R.FRandRange(-38, 38), R.FRandRange(-38, 38), 6);
						for (int32 b = 0; b < 3; ++b)
							Prop(ConeMesh, P + FVector(b * 4 - 4, (b % 2) * 4, 0), FRotator(R.FRandRange(-18, 18), 0, R.FRandRange(-18, 18)), FVector(.05f, .05f, .16f),
								bFrost ? FLinearColor(.18f, .23f, .25f) : FLinearColor(.12f, .4f + b * .06f, .08f));
					}
					if (!bFrost && K == ESFTerrain::Lush)
						for (int32 f = 0; f < 3; ++f)
							Prop(SphereMesh, Center + KitScale * FVector(R.FRandRange(-40, 40), R.FRandRange(-40, 40), 4), FRotator::ZeroRotator, FVector(.06f),
								f % 2 ? FLinearColor(1.f, .92f, .45f) : FLinearColor(1.f, .55f, .7f));
				}
				else
				{
					for (int32 pbl = 0; pbl < 3; ++pbl)
						Kit.Rock(KitCenter + FVector(R.FRandRange(-38,38),R.FRandRange(-38,38),-1),
							7, 6, 7, SFEnvironment::FKit::Shale);
				}
			}
		}
	}

	Kit.Dice.Initialize(SFVariation::Roll(ArtSeed, 0, 0, 8));
	// The arcades sit on narrow plinths beyond the playable rim.
	if (bAbbey)
	{
		for (int32 SideSign : {-1, 1})
		{
			const FVector Seat(SideSign*290, 628, 78);
			Kit.Beam(Seat - FVector(103,0,45), Seat + FVector(103,0,-45), 65, 90, SFEnvironment::FKit::Slate);
			Kit.Ruin(Seat, FVector::ForwardVector);
		}
		for (int32 SideSign : {-1,1})
		{
			const FVector BasePoint(SideSign*621, 180, 35);
			Kit.Beam(BasePoint - FVector(0,128,40), BasePoint + FVector(0,128,-40), 60, 80, SFEnvironment::FKit::Slate);
			Kit.Pillar(BasePoint, 151);
			Kit.Pillar(BasePoint + FVector(0,94,0), 58);
		}
	}
	Kit.Finish(this, BaseMaterial.Get(), KitScale);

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
	DetailSeed = ArtSeed;
	BuildFieldLayers();
}

// ------------------------------------------------------------------ splat terrain on the board
#include "SFFieldDetail.inl"
#include "SFRidge.inl"

void ASFBattleManager::BuildFieldLayers()
{
	FieldStr.Init(0.f, 3 * sf::W * sf::D);
	FieldTarget.Init(0.f, 3 * sf::W * sf::D);
	FieldWaves.Init(FVector3f(0,0,-1), FieldTarget.Num());
	UMaterialInterface* Mat = SFMaterials::TileField();
	for (int32 L = 0; L < 3; ++L)
	{
		UInstancedStaticMeshComponent* I = NewObject<UInstancedStaticMeshComponent>(this);
		I->SetStaticMesh(CubeMesh);
		I->SetupAttachment(RootComponent);
		I->SetNumCustomDataFloats(12);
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
	if (!Mat) return;
	BuildRidge(Mat); // wet ground can be made on any map
	FieldDetail = NewObject<UProceduralMeshComponent>(this);
	FieldDetail->SetupAttachment(RootComponent);
	FieldDetail->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	FieldDetail->SetCanEverAffectNavigation(false);
	FieldDetail->SetCastShadow(false);
	FieldDetail->SetTranslucentSortPriority(1);
	// Shared periodic flow map: red filaments, green fracture lines, blue spray.
	UTexture2D* Flow = Paint4K([](int32 Y, uint32* Dest)
	{
		for (int32 X=0; X<4096; ++X)
		{
			auto Noise = [X,Y](int32 W, int32 H, uint32 Seed)
			{
				auto Sample = [W,H,Seed](int32 I, int32 J)
				{
					return float(SFVariation::Roll(Seed,I%(4096/W),J%(4096/H),7)&255);
				};
				const int32 I=X/W, J=Y/H;
				const float U=float(X%W)/W, V=float(Y%H)/H;
				return FMath::Lerp(FMath::Lerp(Sample(I,J),Sample(I+1,J),U),
					FMath::Lerp(Sample(I,J+1),Sample(I+1,J+1),U),V);
			};
			const float Sweep = Noise(32,256,1)*.58f+Noise(8,128,2)*.31f+Noise(2,32,3)*.11f;
			const float Crack = FMath::Abs(Noise(64,64,4)+Noise(8,16,5)*.13f-144.f);
			const float Spray = Noise(8,8,6)*.65f+Noise(2,2,7)*.35f;
			Dest[X] = 0xff000000u | (uint32(Sweep)<<16) | (uint32(FMath::Max(0.f,255.f-Crack*19.f))<<8) | uint32(Spray);
		}
	});
	if (Flow && Splats && Splats->SplatMaterial)
	{
		auto* FxMat = UMaterialInstanceDynamic::Create(Splats->SplatMaterial, this);
		FxMat->SetTextureParameterValue(TEXT("FlowMap"),Flow);
		Splats->SplatMaterial = FxMat;
		Splats->MarkRenderStateDirty();
	}
	for (int32 Section=0; Section<3; ++Section)
	{
		auto* DetailMat = UMaterialInstanceDynamic::Create(Mat, this);
		DetailMat->SetScalarParameterValue(TEXT("Kind"), Section==2 ? 11.f : 3.f+Section);
		if (Flow) DetailMat->SetTextureParameterValue(TEXT("RidgeSheet"),Flow);
		FieldDetail->SetMaterial(Section, DetailMat);
	}
	FieldDetail->RegisterComponent();
	AddInstanceComponent(FieldDetail);
	for (int32 I=0; I<4; ++I)
	{
		auto* Lamp = NewObject<UPointLightComponent>(this);
		Lamp->SetupAttachment(RootComponent);
		Lamp->SetMobility(EComponentMobility::Movable);
		Lamp->SetCastShadows(false);
		Lamp->SetLightColor(FLinearColor(1.f,.20f,.035f));
		Lamp->SetAttenuationRadius(TileSize*1.32f);
		Lamp->SetIntensityUnits(ELightUnits::Candelas);
		Lamp->SetIntensity(0.f);
		Lamp->RegisterComponent();
		AddInstanceComponent(Lamp);
		HeatLights.Add(Lamp);
	}
}

void ASFBattleManager::PreviewFire(const sf::Battle& Board, const std::vector<sf::Step>& Area)
{
	FireArea.Reset();
	FireNotches.Reset();
	for (const auto& Cell : Area)
	{
		const int32 Key = sf::Battle::Key(Cell.x, Cell.z);
		FireArea.Add(Key);
		if (Board.CanPaint(Cell.x, Cell.z, sf::Field::Fire) && Board.FieldAt(Cell.x, Cell.z) != sf::Field::Ice && Board.FieldAt(Cell.x, Cell.z) != sf::Field::Wet)
			FireNotches.Add(Key);
	}
	DrawFire();
}

void ASFBattleManager::LandFire()
{
	bFireCasting = false;
	FirePeak = .3f;
	DrawFire();
}

void ASFBattleManager::DrawFire()
{
	const sf::Battle* Board = &Battle;
#if !UE_BUILD_SHIPPING
	if (LabFireBoard) Board = LabFireBoard.Get();
#endif
	bLiveCoals = true; // Reconcile fireball residue even when ordinary fields are idle.
	TSet<int32> Visible = FireArea;
	for (int32 Z = 0; Z < sf::D; ++Z)
		for (int32 X = 0; X < sf::W; ++X)
			if (Board->tiles[Z][X].fireball && Board->FieldAt(X,Z) == sf::Field::Fire)
				Visible.Add(sf::Battle::Key(X,Z));

	auto* Mesh = FireTiles.Get();
	if (!Mesh && Visible.Num())
	{
		auto* Mat = LoadObject<UMaterialInterface>(nullptr,TEXT("/Game/Splatfall/VFX/Fireball/M_VFX_FireballTile1.M_VFX_FireballTile1"));
		if (!Mat) return;
		Mesh = NewObject<UInstancedStaticMeshComponent>(this);
		Mesh->SetStaticMesh(LoadObject<UStaticMesh>(nullptr,TEXT("/Engine/BasicShapes/Plane.Plane")));
		Mesh->SetMaterial(0,Mat);
		Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Mesh->SetCastShadow(false);
		Mesh->SetNumCustomDataFloats(4);
		Mesh->RegisterComponent();
		FireTiles = Mesh;
	}
	if (!Mesh) return;
	const bool Reuse = Mesh->GetInstanceCount() == Visible.Num();
	if (!Reuse) Mesh->ClearInstances();
	int32 Index = 0;
	for (int32 Key : Visible)
	{
		const int32 X = Key % sf::W, Z = Key / sf::W;
		const auto& Tile = Board->tiles[Z][X];
		const bool Area = FireArea.Contains(Key);
		const FTransform Pose(FRotator::ZeroRotator,TileTop(X,Z)+FVector(0,0,1),FVector(.98f*TileSize/100.f));
		const int32 I = Index++;
		if (Reuse) Mesh->UpdateInstanceTransform(I,Pose,true,false,true);
		else Mesh->AddInstance(Pose,true);
		Mesh->SetCustomDataValue(I,0,Area && FirePeak <= 0.f ? 1.f : 0.f);
		Mesh->SetCustomDataValue(I,1,FireNotches.Contains(Key) ? 1.f : 0.f);
		Mesh->SetCustomDataValue(I,2,Tile.fireball ? float(Tile.fieldTurns) : 0.f);
		Mesh->SetCustomDataValue(I,3,Area ? FirePeak/.3f : 0.f);
	}
	Mesh->MarkRenderStateDirty();
}

void ASFBattleManager::SyncFields(bool bFromSpell, int32 HitX, int32 HitZ)
{
	DrawFire();
	bRidgeDirty = true;
	RefreshScore(Audio.Get(), Battle);
	if (FieldTarget.Num() != 3 * sf::W * sf::D) return;
	const int32 N = sf::W * sf::D;
	for (int32 Z = 0; Z < sf::D; ++Z)
		for (int32 X = 0; X < sf::W; ++X)
		{
			const sf::Tile& T = Battle.tiles[Z][X];
			const int32 K = sf::Battle::Key(X, Z);
			const int32 Want = T.fireball ? -1 : FieldLayer(T.field);
			// fields thin out over their last couple of turns, so you can see one is about to wear off
			const float Str = T.fieldTurns >= 3 ? 1.f : .5f + .17f * T.fieldTurns;
			for (int32 L = 0; L < 3; ++L)
			{
				float& Tg = FieldTarget[L * N + K];
				const float Next = L == Want ? Str : 0.f;
				// The rules resolve immediately. Only newly gained or lost surfaces ripple.
				if ((Tg > 0.f) != (Next > 0.f))
				{
					FVector3f& Wave = FieldWaves[L * N + K];
					Wave.Z = -1.f;
					if (bFromSpell && L < 2 && sf::Battle::InBounds(HitX, HitZ))
					{
						Wave = FVector3f(X - HitX, Z - HitZ, 0.f);
						if (Next > 0.f) FieldStr[L * N + K] = Next;
						bFieldsDirty = true;
					}
					else if (bFromSpell) FieldBurst(X, Z, L, false);
				}
				Tg = Next;
			}
		}
}

void ASFBattleManager::FieldBurst(int32 X, int32 Z, int32 Layer, bool bSteam)
{
	if (Layer == 0 || bSteam) RidgeBurst(X,Z,bSteam);
	// Flame and frost use mesh terrain, with steam handled by RidgeBurst.
	if (SpellFX.UsesSystems() || !Splats || Layer != 2 || bSteam) return;
	const FVector3f C(TileTop(X, Z) / 100.f);
	const float Tm = TileSize / 100.f;
	for (int32 i = 0; i < 10; ++i)
	{
		const FVector3f P = C + FVector3f(FMath::FRandRange(-.4f, .4f) * Tm, FMath::FRandRange(-.4f, .4f) * Tm, .04f);
		Splats->Add(FSplat(P).Vel(FVector3f(0.f, 0.f, FMath::FRandRange(.3f, .7f))).Lifetime(FMath::FRandRange(.8f, 1.4f)).Rad(.03f, .01f)
							.Color(FLinearColor(2.6f, 2.f, .8f)).Alpha(.85f).Fade(.1f, .6f));
	}
}

// Geometry only changes when a lip freezes or thaws. The material animates
// the falling sheets. Section 0 and 1 belong to fire and frost detail.
void ASFBattleManager::TickFalls()
{
	if (Outlets.IsEmpty() || !FieldDetail) return;
	for (FOutlet& Edge : Outlets)
	{
		const bool Frozen = Battle.FieldAt(Edge.X,Edge.Z) == sf::Field::Ice;
		if (Frozen == Edge.Frozen) continue;
		Edge.Frozen = Frozen;
		TileISMs[int32(ESFTerrain::Water)]->SetCustomDataValue(Edge.Instance, 1,
			Frozen ? -float(Edge.Faces) : float(Edge.Faces), true);
		bFallsDirty = true;
	}
	if (!bFallsDirty) return;
	bFallsDirty = false;
	TArray<FVector> Vertices;
	TArray<FVector2D> UV;
	TArray<int32> Triangles;
	const FVector Directions[] = {{-1,0,0},{1,0,0},{0,-1,0},{0,1,0}};
	for (const FOutlet& Edge : Outlets)
	{
		if (Edge.Frozen) continue;
		FVector Lip = TileTop(Edge.X,Edge.Z);
		Lip.Z -= Battle.tiles[Edge.Z][Edge.X].bridge ? 30. : 12.;
		for (int32 D=0; D<4; ++D)
		{
			if (!(Edge.Faces & (1<<D))) continue;
			const FVector Out = Directions[D], Across(-Out.Y,Out.X,0);
			const int32 First = Vertices.Num();
			for (int32 Row=0; Row<=32; ++Row)
			{
				const float T = Row/32.f;
				for (int32 J=0; J<=8; ++J)
				{
					const FVector Bank = Lip + Across*((J/8.f-.5f)*TileSize);
					const double U = FVector::DotProduct(Bank,Across)/TileSize;
					const double Spread = 46.+8.*FMath::Sin(U*17.)+5.*FMath::Cos(U*33.);
					Vertices.Add(Bank + Out*(TileSize*.5 - 3.+Spread*T) + FVector(0,0,1.2-(Lip.Z+700.)*T*T));
					UV.Emplace(U,T);
					if (J && Row)
					{
						const int32 I = First + Row*9 + J;
						Triangles.Append({I-10,I-9,I,I-10,I,I-1});
					}
				}
			}
		}
	}
	if (Vertices.IsEmpty()) FieldDetail->ClearMeshSection(2);
	else FieldDetail->CreateMeshSection(2,Vertices,Triangles,TArray<FVector>(),UV,TArray<FColor>(),TArray<FProcMeshTangent>(),false);
}

void ASFBattleManager::TickFields(float Dt)
{
	if (FieldStr.Num() != FieldTarget.Num() || FieldStr.Num() == 0) return;
	const int32 N = sf::W * sf::D;
	for (int32 i = 0; i < FieldStr.Num(); ++i)
	{
		float& S = FieldStr[i];
		const float Tg = FieldTarget[i];
		FVector3f& Wave = FieldWaves[i];
		if (Wave.Z >= 0.f)
		{
			const int32 L = i / N, K = i % N;
			const float Distance = FMath::Sqrt(Wave.X*Wave.X + Wave.Y*Wave.Y);
			const float Previous = Wave.Z;
			Wave.Z += Dt * (L == 0 ? 4.8f : 3.9f);
			const float Trigger = FMath::Max(.025f, Distance - .17f);
			// Sprite frames run on the GPU. Only rebuild cards as a wave reaches a tile centre.
			if (Previous < Distance && Wave.Z >= Distance) bRidgeDirty = true;
			if (Previous < Trigger && Wave.Z >= Trigger)
				FieldBurst(K % sf::W, K / sf::W, L, Tg <= 0.f);
			bFieldsDirty = true;
			if (Wave.Z > Distance + 1.15f) { Wave.Z = -1.f; S = Tg; }
			continue;
		}
		if (S == Tg) continue;
		const float Rate = Tg > S ? 2.2f : 1.4f; // paint in quickly, wear off a little slower
		S = Tg > S ? FMath::Min(Tg, S + Rate * Dt) : FMath::Max(Tg, S - Rate * Dt);
		bFieldsDirty = true;
	}
	if (RidgeCards) TickRidge(Dt);
	UpdateFieldDetail(Dt, bFieldsDirty);
	if (bFieldsDirty) RebuildFieldInstances();
	for (int32 L = 0; L < 3; ++L)
		for (int32 K = 0; K < N; ++K)
		{
			const int32 Index = L * N + K;
			if (FieldStr[Index] <= .02f || FieldTarget[Index] <= 0.f) continue;
			const FVector3f& Wave = FieldWaves[Index];
			if (Wave.Z >= 0.f && Wave.Z * Wave.Z < Wave.X*Wave.X + Wave.Y*Wave.Y) continue;
			EmitFieldSplats(L, K % sf::W, K / sf::W, FieldStr[Index], Dt);
		}
}

void ASFBattleManager::RebuildFieldInstances()
{
	bFieldsDirty = false;
	if (FieldISMs.Num() < 3) return;
	const int32 N = sf::W * sf::D;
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
			const bool bLake = L == 1 && Battle.tiles[Z][X].water;
			auto Has = [this, N, Top, L](int32 A, int32 B) {
				return sf::Battle::InBounds(A,B) && TileTop(A,B).Z == Top.Z &&
					FieldStr[L*N + sf::Battle::Key(A,B)] > .05f ? 1.f : 0.f;
			};
			// Give a frozen crossing a visible edge down to the waterline.
			const float Thickness = bLake ? 13.7f : 1.f;
			const int32 Idx = I->AddInstance(FTransform(FRotator::ZeroRotator, Top + FVector(0, 0, 1.7f - Thickness*.5f),
				FVector(TileSize / 100.f, TileSize / 100.f, Thickness/100.f)), false);
			const FVector3f& Wave = FieldWaves[L*N+K];
			const float Data[12] = {S, static_cast<float>(Top.X / 100.f), static_cast<float>(Top.Y / 100.f), Has(X + 1, Z), Has(X - 1, Z), Has(X, Z + 1), Has(X, Z - 1), bLake ? 1.f : 0.f,
				Wave.X, Wave.Y, Wave.Z, FieldTarget[L*N+K] > 0.f ? 1.f : 0.f};
			I->SetCustomData(Idx, TArrayView<const float>(Data, 12), false);
		}
		I->MarkRenderStateDirty();
	}
}

void ASFBattleManager::EmitFieldSplats(int32 Layer, int32 X, int32 Z, float Str, float Dt)
{
	if (SpellFX.UsesSystems() || !Splats || Layer != 2) return;
	const FVector3f C(TileTop(X, Z) / 100.f);
	const float Tm = TileSize / 100.f;
	auto Chance = [Dt, Str](float PerSecond) { return FMath::FRand() < PerSecond * Dt * Str; };
	auto Spot = [&C, Tm](float Lift) { return C + FVector3f(FMath::FRandRange(-.42f, .42f) * Tm, FMath::FRandRange(-.42f, .42f) * Tm, Lift); };
	if (Chance(3.f)) // golden motes rising from holy ground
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
		if (T.water && T.fieldTurns == 1 && Battle.UnitAt(X,Z)) return TEXT("Thin ice: holds until vacated");
		return FString::Printf(TEXT("Ice  \u00B7  slides  \u00B7  %s"), *Turns);
	case sf::Field::Wet:
		Color = FLinearColor(.36f,.84f,1.f);
		return FString::Printf(TEXT("Wet  \u00B7  conducts lightning  \u00B7  %s"), *Turns);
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
	if (U.st.paralyzed)
	{
		// Either side: the turn passes. The planner returns an empty plan, so nothing moves or acts.
		AddFloater(Active, TEXT("PARALYZED"), DebuffTint);
		AddLog(FString::Printf(TEXT("%s is paralyzed and loses the turn."), *ToF(U.name)));
		Hint = FString::Printf(TEXT("%s is paralyzed"), *ToF(U.name));
		State = ESFState::EnemyThink;
		WaitT = 1.2f;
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
	if (Cls == "ranger") return TEXT("Archery");
	if (Cls == "mage") return TEXT("Black Magic");
	if (Cls == "cleric") return TEXT("White Magic");
	if (Cls == "goblin") return TEXT("Goblin Tricks");
	if (Cls == "brute") return TEXT("Brute Force");
	if (Cls == "hexer") return TEXT("Dark Arts");
	if (Cls == "shaper") return TEXT("Landshaping");
	if (Cls == "chrono") return TEXT("Time Magic");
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
	Menu.Add({TEXT("Move"), TEXT(""), TEXT("move"), !bMoved && !U.st.prison && !U.st.paralyzed});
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
	MenuTitle = TEXT("Act");
	Menu.Reset();
	Menu.Add({U.cls == "ranger" ? TEXT("Bow Shot") : TEXT("Attack"), TEXT(""), TEXT("attack"), !bActed});
	if (!U.spells.empty()) Menu.Add({SkillsetName(U.cls), TEXT(""), TEXT("skills"), !bActed});
	if (!U.job.second.empty() && U.job.second != U.cls) Menu.Add({SkillsetName(U.job.second), TEXT(""), TEXT("second"), !bActed});
	if (U.cls == "mage" || U.cls == "cleric" || U.cls == "knight")
	{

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

FString ASFBattleManager::TagLabel(int32 Tag)
{
	for (const auto& Entry : sf::SkillTagNames()) if (Entry.tag == Tag) return UTF8_TO_TCHAR(Entry.name);
	return TEXT("All");
}

TArray<int32> ASFBattleManager::UsefulTags(const std::vector<std::string>& Ids)
{
	TArray<int32> Out;
	for (const auto& Entry : sf::SkillTagNames())
	{
		const int32 Matches = static_cast<int32>(std::count_if(Ids.begin(), Ids.end(),
			[&Entry](const std::string& Id) { return (sf::SkillTags(Id) & Entry.tag) != 0; }));
		if (Matches > 0 && Matches < static_cast<int32>(Ids.size())) Out.Add(Entry.tag);
	}
	if (!Out.IsEmpty()) Out.Insert(0, 0);
	return Out;
}

FSFMenuEntry ASFBattleManager::SkillRow(const std::string& Id, int32 Rank) const
{
	const sf::Unit& U = Battle.units[Active];
	const auto& Ability = sf::Abilities().at(Id);
	const auto& Level = Ability.levels[Rank - 1];
	FString Label = ToF(Ability.name);
	if (Ability.levels.size() > 1) Label += Rank == 3 ? TEXT(" III") : Rank == 2 ? TEXT(" II") : TEXT(" I");
	FSFMenuEntry E{Label, TEXT(""), FString(TEXT("ab:")) + ToF(Id),
		U.mp >= Level.mp && Battle.ReadyFocus(U,Id) && !(Ability.leap && U.st.prison)};
	E.Lv = Rank;
	E.MaxLv = static_cast<int32>(Ability.levels.size());
	E.Known = Battle.SpellLv(U, Id);
	E.Mp = Level.mp;
	E.Desc = ToF(Level.desc);
	if (sf::FocusCost(Id)==3)
		E.Desc = (Id=="trinity" ? FString(TEXT("All meters full. ")) : FString(TEXT("3 charges. "))) + E.Desc;
	const auto School = sf::ElementFX(Id);
	if ((Id=="runeblade" || Id=="prismatic")) E.Desc = ToF(Battle.AbFor(U,Id,Rank).desc);
	if (School=="shockwave" && (Rank>=2 || sf::Ultimate(Id)) && Battle.Concord(U,"chain")) E.Desc += TEXT("   Stormfront slows foes.");
	if (School=="guard" && Battle.Concord(U,"sanctuary")) E.Desc += TEXT("   Lys adds Regen and longer Protect.");
	if (Battle.Concord(U,School))
	{
		if (Id == "renewal") E.Desc += TEXT("   Thaw clears Slow and Prison.");
		if (School == "sunlance") E.Desc += TEXT("   Sunfire gives +30% vs burning foes.");
		if (School == "sanctuary") E.Desc += TEXT("   Stormguard restores 3 MP to allies.");
	}
	if (School=="fireball") E.Desc += TEXT("   Pushes one tile.");
	if (School=="chain") E.Desc += FString::Printf(TEXT("   Move -%d for a turn. Paralyzes on wet ground."), sf::NUMB_MOVE);
	return E;
}

// One row per skill. The row casts its best affordable rank until the player picks another.
void ASFBattleManager::OpenMagic(bool Ultimates)
{
	const sf::Unit& U = Battle.units[Active];
	State = ESFState::Menu;
	bSubMenu = true;
	MenuDepth = 2;
	bUltimates = Ultimates;
	MenuTitle = Ultimates ? TEXT("Ultimates") : SkillsetName(bSecondKit ? U.job.second : U.cls);
	std::vector<std::string> Listed;
	for (const std::string& Id : U.spells)
	{
		if (Ultimates != sf::Ultimate(Id) || Battle.SpellLv(U, Id) <= 0) continue;
		if (!Ultimates && !U.job.second.empty() && (sf::SecondKit(Id) == U.job.second) != bSecondKit) continue;
		Listed.push_back(Id);
	}
	MenuTags = UsefulTags(Listed);
	if (!MenuTags.Contains(MenuTag)) MenuTag = 0;
	Menu.Reset();
	for (const std::string& Id : Listed)
	{
		if (MenuTag && !(sf::SkillTags(Id) & MenuTag)) continue;
		int32 Rank = Battle.SpellLv(U, Id);
		while (Rank > 1 && sf::Abilities().at(Id).levels[Rank - 1].mp > U.mp) --Rank;
		Menu.Add(SkillRow(Id, Rank));
	}
	MenuSel = 0;
	while (MenuSel < Menu.Num() - 1 && !Menu[MenuSel].bEnabled) ++MenuSel;
	RangeSet.Reset();
	AoeSet.Reset();
	Preview = FSFPreview();
	Hint = TEXT("Choose an ability");
	RefreshHighlights();
}

void ASFBattleManager::MenuRank(int32 Index, int32 Rank)
{
	if (!HasRanks() || Status.bOpen || !Menu.IsValidIndex(Index)) return;
	if (Rank < 1 || Rank > Menu[Index].Known) { Sfx(TEXT("menu_denied")); return; }
	const bool bChanged = MenuSel != Index || Menu[Index].Lv != Rank;
	MenuSel = Index;
	Menu[Index] = SkillRow(TCHAR_TO_UTF8(*Menu[Index].Action.Mid(3)), Rank);
	if (bChanged) Sfx(TEXT("menu_move"));
}

void ASFBattleManager::MenuFilter(int32 Tag)
{
	if (!HasRanks() || Status.bOpen || Tag == MenuTag || !MenuTags.Contains(Tag)) return;
	MenuTag = Tag;
	OpenMagic(bUltimates);
	Sfx(TEXT("menu_move"));
}

void ASFBattleManager::MenuFilterNext()
{
	if (MenuTags.IsEmpty()) return;
	MenuFilter(MenuTags[(MenuTags.Find(MenuTag) + 1) % MenuTags.Num()]);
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
	UpdateTargetHint();
	RefreshHighlights();
}

std::vector<int> ASFBattleManager::TurnOrder(int32 Count) const
{
	if (!ForecastsTurns()) return Battle.PredictOrder(Active, Count);
	return std::vector<int>(TurnForecast.begin(), TurnForecast.begin() + FMath::Min(Count, static_cast<int32>(TurnForecast.size())));
}

void ASFBattleManager::UpdateTargetHint()
{
	TurnForecast.clear();
	if (State == ESFState::SelectTarget) { StormRoute.Reset(); WhiteTiles.Reset(); }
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
	if (Targeting.chain || Targeting.pierce || (Targeting.line && Targeting.id!="windpiercer"))
	{
		for (int Id : Aff) AoeSet.Add(sf::Battle::Key(Battle.units[Id].x, Battle.units[Id].z));
		AoeSet.Add(sf::Battle::Key(HoverX, HoverZ));
	}
	else
		for (const sf::Step& St : Battle.AoeTiles(Targeting, HoverX, HoverZ)) AoeSet.Add(sf::Battle::Key(St.x, St.z));
	if (Targeting.id == "frost")
	{
		for (const sf::Step& Cell : Battle.FieldFootprint(Targeting, U, HoverX, HoverZ)) AoeSet.Add(sf::Battle::Key(Cell.x, Cell.z));
		sf::Resolved Flight = Targeting;
		Flight.twist.split = false; // the side tiles are struck, but the lance flies straight
		for (const sf::Step& Cell : Battle.FieldFootprint(Flight, U, HoverX, HoverZ)) StormRoute.Add(FIntPoint(Cell.x,Cell.z));
	}
	if (Targeting.twist.spread)
		for (const sf::Step& Cell : Battle.FieldFootprint(Targeting, U, HoverX, HoverZ)) AoeSet.Add(sf::Battle::Key(Cell.x, Cell.z));
	if (Battle.PaintKind(Targeting) == sf::Field::Ice)
		for (const sf::Step& Cell : Battle.PaintFootprint(Targeting, U, HoverX, HoverZ)) AoeSet.Add(sf::Battle::Key(Cell.x, Cell.z));
	bIceRoute = Targeting.id == "frost";
	if (Targeting.id == "chain")
		for (int Id : Aff) StormRoute.Add(FIntPoint(Battle.units[Id].x,Battle.units[Id].z));
	FillForecast(Preview,U,Targeting,HoverX,HoverZ,Aff);
 FString Line = ToF(Targeting.name) + TEXT(" ->");
	for (size_t i = 0; i < Aff.size(); ++i)
	{
		const sf::Unit& T = Battle.units[Aff[i]];
		const sf::Calc C = Battle.CalcHit(Targeting, U, T, U.x, U.z, static_cast<int>(i));
		if (C.buff) Line += FString::Printf(TEXT("  %s %s"), *ToF(T.name),
			Targeting.id == "haste" ? (T.st.slow > 0 ? TEXT("Slow cleared") : TEXT("Haste")) :
			Targeting.id == "slow" ? (T.st.haste > 0 ? TEXT("Haste cleared") : TEXT("Slow")) : TEXT("Protect"));
		else Line += FString::Printf(TEXT("  %s %s%d%s"), *ToF(T.name), C.heal ? TEXT("+") : TEXT(""), C.amount,
			C.hit < 100 ? *FString::Printf(TEXT(" (%d%% %s)"), C.hit, *ToF(C.dir)) : TEXT(""));
	}
	int32 Reactions = 0;
	for (int Id : Aff)
		if (Battle.ReactsToFire(Targeting,U,Battle.units[Id])) ++Reactions;
	if (Reactions) Line += Targeting.id=="sunlance" ? FString::Printf(TEXT("  consecrates %d"),Reactions) : FString::Printf(TEXT("  quenches %d"),Reactions);
	FSFFxCast Aim;
	Aim.Id = Targeting.id=="sunthread" ? TEXT("sunthread") : ToF(sf::ElementFX(Targeting.id));
	if (Aim.WhiteMagic() && Battle.ValidTarget(Targeting,U,HoverX,HoverZ))
	{
		WhiteColor = Aim.WhiteTint();
		if (Battle.PaintsField(Targeting))
		{
			for (auto Cell : Battle.AoeTiles(Targeting,HoverX,HoverZ))
				if (Battle.CanPaint(Cell.x,Cell.z,sf::Field::Holy)) WhiteTiles.Add(FVector3f(TileTop(Cell.x,Cell.z)/100.));
		}
		for (int Id : Aff)
			WhiteTiles.AddUnique(FVector3f(TileTop(Battle.units[Id].x,Battle.units[Id].z)/100.));
	}
	if (Targeting.id=="sunthread" && !Aff.empty())
		Line += (Reactions || Battle.units[Aff.front()].st.burn) ? TEXT("  Ward 8") : TEXT("  Ward 4");
	const std::vector<sf::Step> Fanned = Battle.FannedTiles(Targeting, U, HoverX, HoverZ);
	for (const sf::Step& Cell : Fanned) AoeSet.Add(sf::Battle::Key(Cell.x, Cell.z));
	if (!Fanned.empty()) Line += FString::Printf(TEXT("  spreads fire to %d"), static_cast<int32>(Fanned.size()));
	if (Targeting.id == "stonepillar") Line = Battle.ValidTarget(Targeting,U,HoverX,HoverZ) ? ToF(Targeting.desc) : FString(TEXT("Stone Pillar needs an empty tile"));
	else if (Aff.empty() && sf::Battlefield(Targeting.id)) Line = ToF(Targeting.desc);
	else if (Aff.empty() && Fanned.empty()) Line += Targeting.leap ? TEXT("  leap here") : TEXT("  no one there");
	if ((Targeting.id == "haste" || Targeting.id == "slow") && !Aff.empty())
	{
		// Cast it on a copy so the turn order can show who moves up and who drops back.
		sf::Battle Trial = Battle;
		Trial.Perform(Trial.units[Active], Targeting, HoverX, HoverZ);
		TurnForecast = Trial.PredictOrder(Active, 9);
	}
	if (Targeting.id == "wildshot")
	{
		const bool bAim = Battle.ValidTarget(Targeting,U,HoverX,HoverZ);
		const sf::Field Charge = Battle.ArrowCharge(U,HoverX,HoverZ);
		if (bAim) for (const sf::Step& Cell : Battle.ArrowBurst(HoverX,HoverZ)) AoeSet.Add(sf::Battle::Key(Cell.x,Cell.z));
		if (Aff.empty()) Line = ToF(Targeting.name) + (bAim ? TEXT(" ->  the ground") : TEXT(" ->  can't land there"));
		if (bAim) Line += Charge == sf::Field::Fire ? TEXT("  carries fire: burns and pushes") : Charge == sf::Field::Ice ? TEXT("  carries ice: slows and freezes")
			: Charge == sf::Field::Wet ? TEXT("  carries water: pushes and soaks") : TEXT("  carries earth: breaks armor, leaves rubble");
	}
	if (Targeting.id == "rewind" && !Aff.empty())
	{
		const sf::Unit& Ally = Battle.units[Aff.front()];
		const sf::Moment& Then = Ally.lastTurn;
		if (Then.hp > 0 && (Then.x != Ally.x || Then.z != Ally.z))
		{
			const bool bFree = !Battle.tiles[Then.z][Then.x].blocked && !Battle.UnitAt(Then.x,Then.z);
			if (bFree) AoeSet.Add(sf::Battle::Key(Then.x,Then.z));
			Line += bFree ? TEXT("  goes back") : TEXT("  stays, the old tile is taken");
		}
		Line += TEXT("  clears and blocks bad statuses");
	}
	if (Targeting.id == "gravwell" && !Aff.empty())
	{
		// Cast it on a copy of the board to show where each foe ends up.
		sf::Battle Trial = Battle;
		const sf::ActionResult Tried = Trial.Perform(Trial.units[Active], Targeting, HoverX, HoverZ);
		for (const sf::Shove& Pull : Tried.shoves)
		{
			for (const sf::Step& Cell : Pull.path) AoeSet.Add(sf::Battle::Key(Cell.x, Cell.z));
			Line += FString::Printf(TEXT("  %s pulled %d"), *ToF(Battle.units[Pull.unit].name), static_cast<int32>(Pull.path.size()));
		}
	}
	if (sf::Battle::Pushes(Targeting) && !Aff.empty())
	{
		// Shove them on a copy of the board to show where each one ends up. No dice are rolled.
		sf::Battle Trial = Battle;
		if (Targeting.id == "thermal")
			for (int Id : Aff) Trial.units[Id].st.prison = 0; // the shatter frees them first
		for (const sf::Shove& Push : Trial.Push(Targeting, Trial.units[Active], HoverX, HoverZ, Aff))
		{
			for (const sf::Step& Cell : Push.path) AoeSet.Add(sf::Battle::Key(Cell.x, Cell.z));
			Line += FString::Printf(TEXT("  %s pushed %d"), *ToF(Battle.units[Push.unit].name), static_cast<int32>(Push.path.size()));
		}
	}
	if (sf::ElementFX(Targeting.id) == "chain")
		for (int Id : Aff)
			Line += Battle.WouldParalyze(Battle.units[Id])
				? FString::Printf(TEXT("  paralyzes %s"), *ToF(Battle.units[Id].name))
				: FString::Printf(TEXT("  %s Move -%d"), *ToF(Battle.units[Id].name), sf::NUMB_MOVE);
	if (Battle.PaintsField(Targeting))
	{
		const sf::Field Kind = Battle.PaintKind(Targeting);
		const bool bFire = Kind == sf::Field::Fire, bIce = Kind == sf::Field::Ice, bWet = Kind == sf::Field::Wet;
		int32 Dries = 0, Melts = 0, Painted = 0, Crossings = 0, Held = 0;
		for (const sf::Step& Cell : Battle.PaintFootprint(Targeting, U, HoverX, HoverZ))
		{
			if (!Battle.CanPaint(Cell.x, Cell.z, Kind)) continue;
			const sf::Tile& Ground = Battle.tiles[Cell.z][Cell.x];
			if (bFire && Ground.field == sf::Field::Wet) ++Dries;
			else if (bFire && Ground.field == sf::Field::Ice && Ground.water && Battle.UnitAt(Cell.x,Cell.z)) ++Held;
			else if ((bFire && Ground.field == sf::Field::Ice) || (bIce && Ground.field == sf::Field::Fire)) ++Melts;
			else if (bIce && Ground.water) ++Crossings;
			else ++Painted;
		}
		if (Painted && Targeting.id == "fireball") Line += TEXT("  3x3 / 2 unit turns");
		if (Painted) Line += FString::Printf(TEXT("  %s %d"), bFire ? TEXT("ignites") : bIce ? TEXT("freezes") : bWet ? TEXT("soaks") : TEXT("blesses"), Painted);
		if (Crossings) Line += FString::Printf(TEXT("  freezes %d water"), Crossings);
		if (Dries) Line += FString::Printf(TEXT("  dries %d"), Dries);
		if (Melts) Line += FString::Printf(TEXT("  %s %d"), bFire ? TEXT("melts") : TEXT("extinguishes"), Melts);
		if (Held) Line += TEXT("  ice holds until vacated");
		if (!Painted && !Crossings && !Dries && !Melts && !Held) Line += TEXT("  no terrain change");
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

void ASFBattleManager::FillForecast(FSFPreview& Out, const sf::Unit& Caster, const sf::Resolved& Skill, int32 X, int32 Z, const std::vector<int>& Affected)
{
 Out = FSFPreview();
 Out.Ability = ToF(Skill.name);
 for (int32 Id : Affected)
 {
  const auto& Recipient = Battle.units[Id];
  const sf::Calc Cl = Battle.CalcHit(Skill, Caster, Recipient, Caster.x, Caster.z, Out.Recipients.Num());
  Out.Recipients.Add(FSFRecipient{Id, Cl.amount, Recipient.hp, Cl.heal, Cl.buff});
  if (!Out.bValid || (Recipient.x == X && Recipient.z == Z))
  {
   Out.bValid = true;
   Out.Target = Id;
   Out.Hit = Cl.hit;
   Out.Amount = Cl.amount;
   Out.bHeal = Cl.heal;
   Out.bBuff = Cl.buff;
   Out.Dir = ToF(Cl.dir);
  }
 }
 Out.Others = FMath::Max(0, Out.Recipients.Num()-1);
}

void ASFBattleManager::Execute(int32 CasterIdx, const sf::Resolved& Ab, int32 Tx, int32 Tz)
{
	const sf::Unit& C = Battle.units[CasterIdx];
	Preview = FSFPreview();
 FillForecast(Intent,C,Ab,Tx,Tz,Battle.Affected(Ab,C,Tx,Tz));
 Intent.bCommitted = true;
 Intent.PreviousExp = C.job.exp;
 Intent.PreviousLevel = C.job.level;
 ImpactReadTime = 0.f;
 if (Battle.ShouldCutIn(Ab, C, Tx, Tz))
	{
		CutInUnit = sf::FocusCost(Ab.id) == 3 && Ab.id != "trinity" ? ToF(Ab.id) : ToF(C.name);
		if (SFArt::Panel(TEXT("CutIns/") + CutInUnit))
		{
			State = ESFState::Animating;
			CutInAge = 0.f;
			After(CutInDuration, [this, CasterIdx, Ab, Tx, Tz]()
			{
				CutInAge = 99.f;
				ExecuteAttack(CasterIdx, Ab, Tx, Tz);
			});
			return;
		}
	}
	ExecuteAttack(CasterIdx, Ab, Tx, Tz);
}

// Rain falling on every tile the cast covers.
float ASFBattleManager::RainOver(const FSFFxCast& Fx, TFunction<void(int32)> Land)
{
	ShowerCells = Fx.AoeTiles;
	ShowerAge = 0.f;
	After(.45f, [Land, N = Fx.Hits.Num()] { for (int32 I = 0; I < N; ++I) Land(I); });
	return 1.1f;
}

void ASFBattleManager::ExecuteAttack(int32 CasterIdx, const sf::Resolved& Ab, int32 Tx, int32 Tz)
{
	sf::Unit& C = Battle.units[CasterIdx];
	ASFUnitActor* CA = UnitActors[CasterIdx];
	const FVector Target = TileTop(Tx, Tz);

	// the spell's view of the board, taken before the rules move anyone (Skybreaker relocates the caster)
	FSFFxCast Fx;
	Fx.Id = ToF(sf::ElementFX(Ab.id));
	if (Ab.id=="anchorfall" || Ab.id=="stormdebt" || Ab.id=="sunthread") Fx.Id=ToF(Ab.id);
	// Landshaping borrows the ice, line and ground impact effects. Downpour has its own rain below.
	const bool bRain = Ab.id == "downpour", bGround = Ab.id == "rockfall" || Ab.id == "landswrath" || Ab.id == "stonepillar";
	if (Ab.id == "flashfreeze") Fx.Id = TEXT("frost");
	if (Ab.id == "gale") Fx.Id = TEXT("shockwave");
	if (bGround) Fx.Id = TEXT("slam");
	// Time magic borrows the ward and the void effects until it has its own.
	const bool bWell = Ab.id == "gravwell";
	if (Ab.id == "haste") Fx.Id = TEXT("guard");
	if (Ab.id == "slow") Fx.Id = TEXT("hex");
	if (bWell) Fx.Id = TEXT("voidbolt");
	// Resonance borrows the pinning arrow, which strikes the ground, and the ward.
	const bool bArrow = Ab.id == "wildshot";
	if (bArrow) Fx.Id = TEXT("pinshot");
	if (Ab.id == "rewind") Fx.Id = TEXT("guard");
	if (Fx.WhiteMagic() || sf::Battlefield(Ab.id) || sf::Ultimate(Ab.id)) Fx.Art = ToF(Ab.id);
	Fx.Lv = Ab.lv; // Ultimates use their learned rank for the seal, cast and impact too.
	Fx.Aoe = Ab.aoe;
	Fx.CasterClass = ToF(C.cls);
	Fx.CasterFeet = bGround ? FVector3f(Target / 100.f) : FVector3f(CA->GetActorLocation() / 100.f);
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
	if (Ab.id == "fireball" || !Fx.Art.IsEmpty())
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
	const bool Storm = Ab.id == "frost" || Ab.id == "chain";
	StormRoute.Reset();
	bIceRoute = Ab.id == "frost";
	sf::Resolved Flight = Ab;
	Flight.twist.split = false; // the side tiles are struck, but the lance flies straight
	if (bIceRoute)
		for (const auto& Cell : Battle.FieldFootprint(Flight,C,Tx,Tz))
		{
			Fx.LineTiles.Add(FVector3f(TileTop(Cell.x,Cell.z)/100.));
			Fx.LineCoords.Add(FIntPoint(Cell.x,Cell.z));
		}
	const bool Fireball = Ab.id == "fireball";
	if (Fireball)
	{
		bFireCasting = true;
		PreviewFire(Battle, Battle.AoeTiles(Ab,Tx,Tz));
	}
	// Perform mutates HP immediately. Reveal it on each recipient's impact instead.
 TArray<int32> PriorHp;
 for (const auto& Unit : Battle.units) PriorHp.Add(Unit.hp);
 const sf::ActionResult R = Battle.Perform(C, Ab, Tx, Tz);
 const auto Forecast = MoveTemp(Intent.Recipients);
 Intent.Recipients.Reset();
 for (const auto& H : R.hits)
 {
  const auto* Predicted = Forecast.FindByPredicate([&](const FSFRecipient& P){return P.Unit == H.unit;});
  FSFRecipient Entry = Predicted ? *Predicted : FSFRecipient{};
  Entry.Unit = H.unit;
  Entry.HpBefore = PriorHp[H.unit];
  Intent.Recipients.Add(Entry);
 }
 Intent.bValid = !Intent.Recipients.IsEmpty();
 if (Intent.bValid && !Intent.Recipients.ContainsByPredicate([this](const FSFRecipient& P){return P.Unit == Intent.Target;}))
  Intent.Target = Intent.Recipients[0].Unit;
 Intent.Others = FMath::Max(0,Intent.Recipients.Num()-1);
	if (R.leveled)
 {
  Intent.LevelGains = FString::Printf(TEXT("HP +%d     MP +%d     %s +1"), R.gains.hp,R.gains.mp,R.gains.ma ? TEXT("MAG") : TEXT("ATK"));
  Results.LevelUps.Add(FString::Printf(TEXT("%s   Lv %d     %s"),*ToF(C.name),C.job.level,*Intent.LevelGains));
 }
 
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
		for (const sf::Shove& Push : R.shoves)
			if (Push.unit == H.unit) { Fh.Tx = Push.from.x; Fh.Tz = Push.from.z; }
		Fh.bHeal = H.heal;
		Fh.bMiss = H.miss;
		Fx.Hits.Add(Fh);
	}
	if (bArrow && Fx.Hits.IsEmpty())
	{
		// Shot into the ground: give the arrow somewhere to land. Its index matches no real hit.
		FSFFxHit Ground;
		Ground.Feet = Fx.Target;
		Ground.H = .2f;
		Ground.Tx = Tx;
		Ground.Tz = Tz;
		Fx.Hits.Add(Ground);
	}
	if (bWell && !Fx.Hits.IsEmpty())
	{
		// The well opens over the chosen tile, not on the first foe it catches.
		FSFFxHit Center = Fx.Hits[0];
		Center.Feet = Fx.Target;
		Center.Tx = Tx;
		Center.Tz = Tz;
		Center.bMiss = false;
		Fx.Hits = {Center};
	}

	// caster body language, timed to the splat timelines
	if (Ab.id=="rush") CA->Leap(TileTop(C.x,C.z),.32f,24.f);
	else if (Ab.leap) CA->Leap(Target);
	else if (Ab.id == "slam") CA->Leap(CA->GetActorLocation(), .35f, 55.f);
	else if (Ab.kind == sf::Kind::Phys || Ab.kind == sf::Kind::Thrown) CA->Lunge(Target);
	else CA->Cast(.8f, Fx.Lv >= 3);


	// the element's impact sound, played once when the first hit connects
	const FString SpellId = ToF(Ab.id);
	SpellFX.RankSeal(Fx,SpellId);
	const bool Ranked = sf::StyleFor(Ab.id,C.cls)!=nullptr;
	auto ImpactOnce = [this, SpellId, Job=Fx.CasterClass, Rank=Fx.Lv, Played=MakeShared<bool>(false)] {
		if (*Played || !Audio) return;
		*Played=true;
		if (SpellId==TEXT("bomb")) Sfx(TEXT("boom"));
		else if (SpellId==TEXT("slam")) Sfx(TEXT("quake"));
		else Audio->SpellImpact(SpellId,Job,Rank);
	};

	// each hit's number pops the moment its splats connect
	const TArray<sf::Hit> Hits(R.hits.data(), static_cast<int32>(R.hits.size()));
	TSet<int32> Deaths;
	for (int Id : R.deaths) Deaths.Add(Id);
	TSharedPtr<TSet<int32>> LandedHits = MakeShared<TSet<int32>>();
	const auto Shoves = R.shoves;
	const FString BuffLabel = ToF(Ab.name).ToUpper();
	TSet<int32> Stunned, Numbed;
	for (int Id : R.paralyzed) Stunned.Add(Id);
	for (int Id : R.numbed) Numbed.Add(Id);
	auto Land = [this, Hits, Deaths, LandedHits, ImpactOnce, Ranked, Shoves, BuffLabel, Stunned, Numbed, Exp = R.expEarned, Jp = R.jpEarned](int32 I) {
		if (!Hits.IsValidIndex(I) || LandedHits->Contains(I)) return;
		LandedHits->Add(I);
		ImpactOnce();
		const sf::Hit& H = Hits[I];
  if (Intent.Recipients.IsValidIndex(I))
  {
   auto& P = Intent.Recipients[I];
   P.bLanded = true;
   P.Amount = H.amount;
   P.bHeal = H.heal;
   P.bBuff = H.buff;
   P.bMiss = H.miss;
   P.bCritical = H.critical;
   ImpactReadTime = FMath::Max(.9f, ImpactReadTime);
   if (!H.miss && Exp && !Intent.ExpEarned)
   {
    Intent.ExpEarned = Exp;
    Intent.JpEarned = Jp;
    ImpactReadTime = Intent.LevelGains.IsEmpty() ? 1.15f : 2.65f;
    if (!Intent.LevelGains.IsEmpty()) After(.58f,[this]{ Sfx(TEXT("levelup")); });
   }
  }
		if (!H.miss && !H.buff)
		{
			const bool bAlly = Battle.units[H.unit].team == sf::Team::Player;
			if (H.heal) { if (bAlly) Results.Healed += H.amount; }
			else (bAlly ? Results.Taken : Results.Dealt) += H.amount;
		}
		if (H.miss) { UnitActors[H.unit]->Dodge(); AddFloater(H.unit, TEXT("MISS"), MissColor); Sfx(TEXT("miss"), .8f); }
		else if (H.buff) { AddFloater(H.unit, BuffLabel, BuffColor); Sfx(TEXT("buff")); }
		else if (H.heal)
		{
			AddFloater(H.unit, H.amount > 0 ? FString::Printf(TEXT("+%d"), H.amount) : BuffLabel, HealColor);
			Sfx(TEXT("heal"));
			for (const sf::Shove& Back : Shoves) // Rewind walks them back to where they were
				if (Back.unit == H.unit) UnitActors[H.unit]->PlayPath(PathWorld(Back.path), TArray<bool>{true});
		}
		else
		{
			AddFloater(H.unit, FString::FromInt(H.amount), DmgColor, H.critical ? FString(TEXT("CRITICAL")) : H.dir == "front" || H.dir.empty() ? FString() : ToF(H.dir).ToUpper());
			UnitActors[H.unit]->Flash();
			const sf::Unit& Struck = Battle.units[H.unit];
			if (Stunned.Contains(H.unit) || Numbed.Contains(H.unit))
				After(.45f, [this, Id = H.unit, bStun = Stunned.Contains(H.unit)]() {
					AddFloater(Id, bStun ? FString(TEXT("PARALYZED")) : FString::Printf(TEXT("MOVE -%d"), sf::NUMB_MOVE), DebuffTint);
				});
			for (const sf::Shove& Push : Shoves)
				if (Push.unit == H.unit)
				{
					TArray<bool> Glide;
					Glide.Init(true, static_cast<int32>(Push.path.size()));
					UnitActors[H.unit]->PlayPath(PathWorld(Push.path), Glide);
				}
			const FName MaterialCue = Struck.st.protect > 0 ? TEXT("shield") : Struck.cls == "knight" ? TEXT("armor") : TEXT("flesh");
			Sfx(MaterialCue, Ranked ? .48f : 1.f);
			if (H.amount >= 14 || Deaths.Contains(H.unit)) Sfx(TEXT("hit_heavy"), .46f);
		}
		if (Deaths.Contains(H.unit)) After(.12f, [this, U = H.unit]() { DissolveUnit(U); });
	};
	TFunction<void(int32)> LandAll = Land;
	if (bWell || Ab.id == "slow") // one pulse reaches everyone in it
		LandAll = [Land, N = Hits.Num()](int32) { for (int32 I = 0; I < N; ++I) Land(I); };
	const bool White = Fx.WhiteMagic();
	if (White)
	{
		WhiteColor = Fx.WhiteTint();
		WhiteTiles.Reset();
		for (const auto& Cell : R.fields) WhiteTiles.AddUnique(FVector3f(TileTop(Cell.x,Cell.z)/100.));
		for (const auto& H : Fx.Hits) WhiteTiles.AddUnique(FVector3f(TileTop(H.Tx,H.Tz)/100.));
		Fx.AoeTiles = WhiteTiles;
	}
	SpellFX.PrepareCastEffects(Fx,SpellId,TileSize);
	const float Duration = Fireball ? SpellFX.SquareFire(Fx, TileSize, Land,
		[this, Tx, Tz, ImpactOnce, GroundOnly = Hits.IsEmpty(), Changes = R.fields] {
			LandFire();
			const bool Changed = !Changes.empty();
			for (const auto& Change : Changes)
				if (Change.before==sf::Field::Wet && Change.after==sf::Field::None)
					FieldBurst(Change.x,Change.z,0,true);
			if (Changed) SyncFields(true, Tx, Tz);
			if (Changed) Sfx(TEXT("terrain"), GroundOnly ? .85f : .44f);
			if (GroundOnly) ImpactOnce();
			return true;
		}) : Storm ? SpellFX.Storm(Fx,TileSize,Land,[this,Tx,Tz,Changed=!R.fields.empty()] {
			StormRoute.Reset();
			if (Changed) SyncFields(true,Tx,Tz);
		}) : White ? SpellFX.White(Fx,TileSize,Land,[this,Tx,Tz,Changed=!R.fields.empty()] {
			WhiteTiles.Reset();
			if (Changed) SyncFields(true,Tx,Tz);
		}) : bRain ? RainOver(Fx, Land) : SpellFX.Play(Fx, LandAll);
	// Each family keeps its attack as higher ranks gain glass and weight.
	if (Audio) Audio->CastCue(SpellId, Fx.CasterClass, Fx.Lv, Ab.leap || Ab.kind == sf::Kind::Phys || Ab.kind == sf::Kind::Thrown,
		Ab.kind == sf::Kind::Heal || Ab.kind == sf::Kind::Buff, SpellFX.LastChargeSeconds());
	if (Storm)
	{
		StormRoute = Fx.LineCoords;
		if (!bIceRoute)
			for (const auto& H : Fx.Hits) StormRoute.Add(FIntPoint(H.Tx,H.Tz));
	}
	if (!White && !Storm && !Fireball && Fx.Lv >= 3)
		if (ASFCameraPawn* Cam = CameraPawn())
			Cam->FrameSkill(FVector(Fx.CasterChest()) * 100., FVector(Fx.Target) * 100. + FVector(0,0,55), Duration);
	// the ground takes the paint as the spell lands
	if (!White && !Storm && !Fireball && !R.fields.empty()) After(Duration * .5f, [this, Tx, Tz, Changes = R.fields, bGroundOnly = Hits.IsEmpty()]() {
		SyncFields(true, Tx, Tz);
		for (const auto& Change : Changes)
			if (Change.before==sf::Field::Wet && Change.after==sf::Field::None)
				FieldBurst(Change.x,Change.z,0,true);
		Sfx(TEXT("terrain"), bGroundOnly ? .85f : .44f);
	});
	// Placement casts can have neither a victim nor a field delta (Ice Wall, Storm Beacon).
	if (Hits.IsEmpty() && Ranked)
		After(sf::Battlefield(Ab.id) ? .4f : Duration*.5f, ImpactOnce);
	// a shoved unit that took no hit of its own (someone covered it) still has to travel
	for (const sf::Shove& Push : Shoves)
		if (!Hits.ContainsByPredicate([&Push](const sf::Hit& H) { return H.unit == Push.unit && !H.miss; }))
			After(Duration * .6f, [this, Push]() {
				TArray<bool> Glide;
				Glide.Init(true, static_cast<int32>(Push.path.size()));
				UnitActors[Push.unit]->PlayPath(PathWorld(Push.path), Glide);
			});
	// safety net: anything a timeline didn't land, lands at the end
	After(Duration, [Land, N = Hits.Num()]() { for (int32 i = 0; i < N; ++i) Land(i); });
	for (int Id : R.deaths) if (!Hits.ContainsByPredicate([Id](const sf::Hit& H) { return H.unit == Id; })) After(Duration * .6f, [this, Id]() { DissolveUnit(Id); });

	FString Line = FString::Printf(TEXT("%s: %s%s."), *ToF(C.name), *ToF(Ab.name), Ab.maxLv > 1 ? *FString::Printf(TEXT(" Lv%d"), Ab.lv) : TEXT(""));
	for (const sf::Hit& H : R.hits)
		Line += H.miss ? FString::Printf(TEXT(" %s dodges"), *ToF(Battle.units[H.unit].name))
			: H.buff   ? FString::Printf(TEXT(" %s %s"), *ToF(Battle.units[H.unit].name),
				Ab.id == "haste" ? TEXT("quickens") : Ab.id == "slow" ? TEXT("slows") : TEXT("protected"))
					   : FString::Printf(TEXT(" %s %s%d"), *ToF(Battle.units[H.unit].name), H.heal ? TEXT("+") : TEXT("-"), H.amount);
	if (R.mpReturned) Line += FString::Printf(TEXT("  +%d MP"),R.mpReturned);
	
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
				Strike.Lv = Battle.tiles[Z][X].beaconRank;
				Strike.Target = FVector3f(TileTop(X,Z) / 100.f);
				SpellFX.Play(Strike, [](int32){});
				if (Audio) Audio->SpellImpact(TEXT("beacon"),TEXT("mage"),Strike.Lv);
			}
	const int32 ManaBefore = U.mp;
	const auto Bolts = Battle.EndTurn(U, bMoved, bActed);
	if (U.alive && U.mp > ManaBefore) AddFloater(Active, FString::Printf(TEXT("+%d MP"), U.mp - ManaBefore), HealColor);
	for (const auto& Bolt : Bolts)
	{
		const auto& Victim = Battle.units[Bolt.unit];
		(Victim.team == sf::Team::Player ? Results.Taken : Results.Dealt) += Bolt.amount;
		AddFloater(Bolt.unit, FString::FromInt(Bolt.amount), DmgColor, TEXT("STORM"));
		UnitActors[Bolt.unit]->Flash();
		AddLog(FString::Printf(TEXT("Storm Beacon hit %s for %d."), *ToF(Victim.name), Bolt.amount));
		if (!Victim.alive) DissolveUnit(Bolt.unit);
		else if (Victim.st.paralyzed) AddLog(FString::Printf(TEXT("%s is paralyzed."), *ToF(Victim.name)));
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
		if (MenuDepth >= 2 || Menu[MenuSel].bEnabled) break;
	}
	if (MenuSel != Was) Sfx(TEXT("menu_move"));
}

void ASFBattleManager::MenuHover(int32 Index)
{
	if (State == ESFState::Menu && !Status.bOpen && Menu.IsValidIndex(Index) && (MenuDepth >= 2 || Menu[Index].bEnabled) && Index != MenuSel)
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
	if (!A.StartsWith(TEXT("ab:"))) bSecondKit = A == TEXT("second");
	const bool bOpensPanel = A == TEXT("act") || A == TEXT("second") || A == TEXT("skills") || A == TEXT("status");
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
	else if (A == TEXT("skills") || A == TEXT("second")) OpenMagic();
	else if (A == TEXT("ultimate")) OpenMagic(true);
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
		StormRoute.Reset();
		const std::string& Second = Battle.units[Active].job.second;
		bSecondKit = !Second.empty() && sf::SecondKit(Targeting.id) == Second;
		WhiteTiles.Reset();
		if (Targeting.id == "attack") OpenAct();
		else
		{
			// back to the row and rank being aimed
			OpenMagic(sf::Ultimate(Targeting.id));
			const FString Aimed = FString(TEXT("ab:")) + ToF(Targeting.id);
			const int32 Row = Menu.IndexOfByPredicate([&Aimed](const FSFMenuEntry& E) { return E.Action == Aimed; });
			if (Row != INDEX_NONE)
			{
				MenuSel = Row;
				if (Targeting.lv >= 1 && Targeting.lv <= Menu[Row].Known) Menu[Row] = SkillRow(Targeting.id, Targeting.lv);
			}
		}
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
	const bool AimFire = State == ESFState::SelectTarget && Targeting.id == "fireball" && !AoeSet.IsEmpty();
	if (!bFireCasting && FirePeak <= 0.f)
	{
		if (AimFire) PreviewFire(Battle, Battle.AoeTiles(Targeting,HoverX,HoverZ));
		else if (!FireArea.IsEmpty()) PreviewFire(Battle, {});
	}
	if (!AimFire || !FireTiles.IsValid())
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
	if (PerfSample) PerfSample();
	ReactionAge += DeltaSeconds;
	CutInAge += DeltaSeconds;
	BannerAge += DeltaSeconds;
	if (FirePeak > 0.f)
	{
		FirePeak = FMath::Max(0.f, FirePeak - DeltaSeconds);
		if (FirePeak == 0.f) { FireArea.Reset(); FireNotches.Reset(); }
		DrawFire();
	}
	if (Intent.ExpEarned) Intent.RewardAge += DeltaSeconds;
 for (auto& Recipient : Intent.Recipients) if (Recipient.bLanded) Recipient.ImpactAge += DeltaSeconds;
 ImpactReadTime -= DeltaSeconds;
 SpellFX.Tick(DeltaSeconds);
	TickFields(DeltaSeconds);
	TickFalls();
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
		bool bBusy = WaitT > 0.f || Timers.Num() > 0 || ImpactReadTime > 0.f;
		for (ASFUnitActor* A : UnitActors) if (A && A->IsBusy()) bBusy = true;
		if (!bBusy && AfterAnim)
		{
			Intent = FSFPreview();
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
