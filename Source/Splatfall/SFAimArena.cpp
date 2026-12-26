#include "SFAimArena.h"

#include "Components/InstancedStaticMeshComponent.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/LightComponent.h"
#include "Components/SkyLightComponent.h"
#include "Engine/Canvas.h"
#include "Engine/DirectionalLight.h"
#include "Engine/Engine.h"
#include "Engine/PostProcessVolume.h"
#include "Engine/SkyLight.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "HAL/PlatformTime.h"
#include "InputCoreTypes.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "NiagaraSystem.h"
#include "SFCameraPawn.h"
#include "Sound/SoundBase.h"
#include "SpellFXComponent.h"
#include "Splatfall.h"
#include "TacticalTimeComponent.h"
#include "UObject/ConstructorHelpers.h"
#include "UnrealClient.h"
#if WITH_EDITOR
#include "ShaderCompiler.h"
#endif

// ------------------------------------------------------------------ arena
ASFAimArena::ASFAimArena()
{
	PrimaryActorTick.bCanEverTick = true;
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	Aim = CreateDefaultSubobject<UTacticalTrajectoryComponent>(TEXT("Aim"));
	Aim->SetupAttachment(RootComponent);
	FX = CreateDefaultSubobject<USpellFXComponent>(TEXT("FX"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> CubeF(TEXT("/Engine/BasicShapes/Cube.Cube"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> CylinderF(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> MaterialF(TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
	CubeMesh = CubeF.Object;
	CylinderMesh = CylinderF.Object;
	BaseMaterial = MaterialF.Object;
}

float ASFAimArena::TopOf(FIntPoint Tile) const
{
	const int32 I = Tile.Y * Side + Tile.X;
	return Board.Tops.IsValidIndex(I) ? Board.Tops[I] : 0.f;
}

FVector ASFAimArena::TileWorld(FIntPoint Tile) const
{
	const float Mid = (Side - 1) * .5f;
	return Board.Origin + FVector((Tile.X - Mid) * Board.TileSize, (Tile.Y - Mid) * Board.TileSize, TopOf(Tile));
}

void ASFAimArena::BeginPlay()
{
	Super::BeginPlay();
	Board.Origin = GetActorLocation();
	Board.Width = Board.Depth = Side;
	Board.TileSize = 100.f;
	Board.Tops.SetNum(Side * Side);
	for (int32 Y = 0; Y < Side; ++Y)
		for (int32 X = 0; X < Side; ++X)
			Board.Tops[Y * Side + X] = 40.f + (X >= 8 && Y >= 7 ? (X >= 9 && Y >= 8 ? 100.f : 50.f) : 0.f);
	for (const FIntPoint& P : Pillars)
		if (OnBoard(P) && P != CasterTile) Board.Tops[P.Y * Side + P.X] = 320.f;

	auto Block = [this](UStaticMesh* Mesh, const FLinearColor& Color, bool bPickable) -> UInstancedStaticMeshComponent* {
		UInstancedStaticMeshComponent* C = NewObject<UInstancedStaticMeshComponent>(this);
		C->SetStaticMesh(Mesh);
		C->SetupAttachment(RootComponent);
		if (BaseMaterial)
			if (UMaterialInstanceDynamic* Paint = UMaterialInstanceDynamic::Create(BaseMaterial, this))
			{
				Paint->SetVectorParameterValue(TEXT("Color"), Color);
				C->SetMaterial(0, Paint);
			}
		C->SetCollisionEnabled(bPickable ? ECollisionEnabled::QueryOnly : ECollisionEnabled::NoCollision);
		C->SetCollisionResponseToAllChannels(ECR_Block);
		C->RegisterComponent();
		Blocks.Add(C);
		return C;
	};
	UInstancedStaticMeshComponent* Light = Block(CubeMesh, FLinearColor(.22f, .27f, .25f), true);
	UInstancedStaticMeshComponent* Dark = Block(CubeMesh, FLinearColor(.13f, .17f, .17f), true);
	UInstancedStaticMeshComponent* Stone = Block(CubeMesh, FLinearColor(.36f, .33f, .30f), true);
	for (int32 Y = 0; Y < Side; ++Y)
		for (int32 X = 0; X < Side; ++X)
		{
			const FIntPoint Tile(X, Y);
			const float Tall = TopOf(Tile) + 40.f;
			UInstancedStaticMeshComponent* Kind = TopOf(Tile) > 300.f ? Stone : (X + Y) % 2 ? Light : Dark;
			Kind->AddInstance(FTransform(FQuat::Identity, TileWorld(Tile) - FVector(0, 0, Tall * .5f), FVector(1., 1., Tall / 100.)), true);
		}

	auto Figure = [this](UInstancedStaticMeshComponent* C, FIntPoint Tile) {
		C->AddInstance(FTransform(FQuat::Identity, TileWorld(Tile) + FVector(0, 0, 60), FVector(.5, .5, 1.2)), true);
	};
	Figure(Block(CylinderMesh, FLinearColor(.12f, .35f, .9f), false), CasterTile);
	UInstancedStaticMeshComponent* Red = Block(CylinderMesh, FLinearColor(.75f, .1f, .08f), false);
	TArray<FSpellBody> Bodies;
	for (int32 I = 0; I < Dummies.Num(); ++I)
	{
		if (!OnBoard(Dummies[I])) continue;
		Figure(Red, Dummies[I]);
		FSpellBody B;
		B.Id = I;
		B.Center = TileWorld(Dummies[I]) + FVector(0, 0, 70);
		B.Radius = 45.f;
		Bodies.Add(B);
	}

	// The shared aiming effects, unless this arena was given its own.
	if (!FX->ArcEffect) FX->ArcEffect = LoadObject<UNiagaraSystem>(nullptr, TEXT("/Game/VFX/Aim/NS_SpellTrajectory_Arc.NS_SpellTrajectory_Arc"), nullptr, LOAD_NoWarn | LOAD_Quiet);
	if (!FX->AimTickSound) FX->AimTickSound = LoadObject<USoundBase>(nullptr, TEXT("/Game/Audio/Aim/MS_SpellAim_Tick.MS_SpellAim_Tick"), nullptr, LOAD_NoWarn | LOAD_Quiet);
	if (!FX->PauseLoopSound) FX->PauseLoopSound = LoadObject<USoundBase>(nullptr, TEXT("/Game/Audio/Aim/MS_TacticalPause_Loop.MS_TacticalPause_Loop"), nullptr, LOAD_NoWarn | LOAD_Quiet);

	Aim->SetBoard(Board);
	Aim->SetBodies(Bodies);
	Aim->OnLanded.AddUniqueDynamic(this, &ASFAimArena::HandleLanded);
	SetSpell(0);
#if !UE_BUILD_SHIPPING
	bTesting = FParse::Param(FCommandLine::Get(), TEXT("AimTest"));
	TestNext = FPlatformTime::Seconds() + 5.0;
#endif
}

void ASFAimArena::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (bTesting) TestStep();
}

void ASFAimArena::SetSpell(int32 Index)
{
	if (Aim->IsFlying()) return;
	Spell = FMath::Clamp(Index, 0, 2);
	Aim->Path = Spell == 1 ? ESpellPath::Bolt : ESpellPath::Lob;
	Aim->MaxBounces = Spell == 1 ? RicochetBounces : 0;
	FX->Params.ElementIndex = Spell;
	Aim->PrimaryColor = Spell == 0 ? FLinearColor(1.f, .42f, .08f) : Spell == 1 ? FLinearColor(.25f, .7f, 1.f) : FLinearColor(.62f, .3f, 1.f);
	Aim->SecondaryColor = Spell == 0 ? FLinearColor(1.f, .86f, .45f) : Spell == 1 ? FLinearColor(.8f, .96f, 1.f) : FLinearColor(.9f, .78f, 1.f);
	Aim->Wells.Reset();
	if (Spell == 2 && OnBoard(WellTile))
	{
		FGravityWell Well;
		Well.Center = TileWorld(WellTile) + FVector(0, 0, 120);
		Aim->Wells.Add(Well);
	}
	AimAgain();
}

void ASFAimArena::CycleBlast()
{
	if (Aim->IsFlying()) return;
	Aim->BlastRadius = (Aim->BlastRadius + 1) % 4;
	AimAgain();
}

void ASFAimArena::Hover(const FVector& World)
{
	const FVector P = World - Board.Origin;
	const FIntPoint Tile(FMath::FloorToInt32(P.X / Board.TileSize + Side * .5), FMath::FloorToInt32(P.Y / Board.TileSize + Side * .5));
	if (bTesting || Tile == Target || Aim->IsFlying() || !OnBoard(Tile)) return;
	Target = Tile;
	AimAgain();
}

void ASFAimArena::AimAgain()
{
	if (!OnBoard(Target) || Target == CasterTile) { Aim->Clear(); return; }
	Aim->AimAt(TileWorld(CasterTile) + FVector(0, 0, 90), TileWorld(Target));
}

void ASFAimArena::Fire()
{
	const FSpellImpact Preview = Aim->GetImpact();
	if (Aim->Launch())
		Report = FString::Printf(TEXT("Preview says tile %d, %d after %d ricochets"), Preview.Tile.X, Preview.Tile.Y, Preview.Bounces);
}

void ASFAimArena::HandleLanded(const FSpellImpact& Impact)
{
	FString Struck;
	for (int32 I = 0; I < Dummies.Num(); ++I)
		if (Impact.Blast.Contains(Dummies[I])) Struck += FString::Printf(TEXT(" dummy %d"), I + 1);
	Report = Impact.End == ESpellPathEnd::Lost ? FString(TEXT("Missed: it left the board"))
		: FString::Printf(TEXT("Landed on tile %d, %d after %d ricochets. Hit:%s"), Impact.Tile.X, Impact.Tile.Y, Impact.Bounces, Struck.IsEmpty() ? TEXT(" nobody") : *Struck);
	UE_LOG(LogSplatfall, Display, TEXT("AimArena %s"), *Report);
	Landed = Impact;
	bShotLanded = true;
	AimAgain();
}

// ------------------------------------------------------------------ self test
void ASFAimArena::Check(bool bOk, const FString& What)
{
	++(bOk ? Passed : Failed);
	UE_LOG(LogSplatfall, Display, TEXT("AimTest %s  %s"), bOk ? TEXT("ok  ") : TEXT("FAIL"), *What);
}

void ASFAimArena::TestStep()
{
	const double Now = FPlatformTime::Seconds();
	UTacticalTimeComponent* Clock = UTacticalTimeComponent::Find(this);
	if (Now < TestNext || !IsValid(Clock)) return;
#if WITH_EDITOR
	if (TestCase < 0 && Target.X < 0)
	{
		// Shows the ring once, so its shader is compiled before the first picture.
		Target = FIntPoint(8, 5);
		AimAgain();
		TestNext = Now + 2.0;
		return;
	}
	if (TestCase < 0 && GShaderCompilingManager && GShaderCompilingManager->IsCompiling()) return;
#endif
	const FIntPoint Aims[] = {FIntPoint(8, 5), FIntPoint(9, 9), FIntPoint(4, 10), FIntPoint(6, 1)};
	const int32 Each = static_cast<int32>(UE_ARRAY_COUNT(Aims)), Total = 3 * Each;
	auto Scale = [this] { return UGameplayStatics::GetGlobalTimeDilation(this); };

	if (TestCase < 0)
	{
		Clock->SetSlow(true);
		Check(FMath::IsNearlyEqual(Scale(), Clock->SlowScale), TEXT("slow motion sets the speed"));
		Clock->HitStop(.05f);
		Check(FMath::IsNearlyEqual(Scale(), Clock->HitStopScale), TEXT("a hit stop beats slow motion"));
		Clock->SetPaused(true);
		Check(Scale() < .001f, TEXT("pause beats a hit stop"));
		Clock->SetPaused(false);
		TestCase = 0;
		TestNext = Now + .5;
		return;
	}
	if (TestCase == 0 && Clock->IsSlow() && !Clock->IsPaused())
	{
		Check(FMath::IsNearlyEqual(Scale(), Clock->SlowScale), TEXT("slow motion returns after a hit stop"));
		Clock->SetSlow(false);
	}
	if (bShotLanded)
	{
		bShotLanded = false;
		Check(Landed.Tile == Expected.Tile && Landed.Bounces == Expected.Bounces && Landed.UnitId == Expected.UnitId,
			FString::Printf(TEXT("spell %d landed on %d,%d after %d ricochets, preview said %d,%d after %d"), Spell + 1, Landed.Tile.X,
				Landed.Tile.Y, Landed.Bounces, Expected.Tile.X, Expected.Tile.Y, Expected.Bounces));
		++TestCase;
	}
	else if (Aim->IsFlying())
	{
		if (Now > TestNext + 20.0)
		{
			Check(false, FString::Printf(TEXT("case %d never landed"), TestCase));
			TestCase = Total;
		}
		else return;
	}
	else if (Clock->IsPaused())
	{
		// The aim has been on screen during a pause for a moment: let go, then fire.
		Clock->SetPaused(false);
		if (!Aim->Launch())
		{
			Check(false, FString::Printf(TEXT("case %d had no path"), TestCase));
			++TestCase;
		}
		else return;
	}
	if (TestCase >= Total)
	{
		UE_LOG(LogSplatfall, Display, TEXT("AimTest assets: arc %d, aim tick %d, pause loop %d"), FX->ArcEffect != nullptr, FX->AimTickSound != nullptr, FX->PauseLoopSound != nullptr);
		UE_LOG(LogSplatfall, Display, TEXT("AimTest done: %d passed, %d failed"), Passed, Failed);
		bTesting = false;
		FPlatformMisc::RequestExit(false);
		return;
	}
	SetSpell(TestCase / Each);
	Target = Aims[TestCase % Each];
	Clock->SetPaused(true);
	AimAgain();
	Expected = Aim->GetImpact();
	FScreenshotRequest::RequestScreenshot(FString::Printf(TEXT("AimTest_%02d.png"), TestCase + 1), true, false);
	TestNext = Now + .8;
}

// ------------------------------------------------------------------ input
ASFAimArena* ASFAimController::Arena()
{
	if (!CachedArena.IsValid())
		for (TActorIterator<ASFAimArena> It(GetWorld()); It; ++It) { CachedArena = *It; break; }
	return CachedArena.Get();
}

void ASFAimController::PlayerTick(float DeltaTime)
{
	Super::PlayerTick(DeltaTime);
	if (!IsValid(Time)) return;
	if (WasInputKeyJustPressed(EKeys::H)) Time->HitStop(.25f);
	if (ASFCameraPawn* Cam = Cast<ASFCameraPawn>(GetPawn()); Cam && !bFramed)
	{
		Cam->Zoom(1.4f); // the whole board, not the battle's closer framing
		bFramed = true;
	}
	ASFAimArena* Range = Arena();
	if (!IsValid(Range)) return;
	const FKey Spells[] = {EKeys::One, EKeys::Two, EKeys::Three};
	for (int32 I = 0; I < 3; ++I)
		if (WasInputKeyJustPressed(Spells[I])) Range->SetSpell(I);
	if (WasInputKeyJustPressed(EKeys::R)) Range->CycleBlast();
	if (WasInputKeyJustPressed(EKeys::B)) Range->Aim->bShowDebug = Range->FX->bShowDebug = Time->bShowDebug = !Time->bShowDebug;
	FHitResult Hit;
	if (GetHitResultUnderCursor(ECC_Visibility, false, Hit)) Range->Hover(Hit.Location - Hit.Normal);
	if (WasInputKeyJustPressed(EKeys::LeftMouseButton)) Range->Fire();
}

// ------------------------------------------------------------------ help text
void ASFAimHUD::DrawHUD()
{
	Super::DrawHUD();
	ASFAimController* Player = Cast<ASFAimController>(GetOwningPlayerController());
	if (!Canvas || !GEngine || !IsValid(Player) || !IsValid(Player->Arena())) return;
	const ASFAimArena* Range = Player->Arena();
	const TCHAR* Names[] = {TEXT("Lob"), TEXT("Ricochet"), TEXT("Lob past a gravity well")};
	UFont* Face = GEngine->GetMediumFont();
	const float K = FMath::Max(1.f, Canvas->ClipY / 900.f);
	float Y = 30.f * K;
	auto Line = [this, Face, K, &Y](const FString& Words, const FLinearColor& Color) {
		DrawText(Words, Color, 30.f * K, Y, Face, 1.3f * K);
		Y += 26.f * K;
	};
	Line(FString::Printf(TEXT("%s    blast radius %d"), Names[FMath::Clamp(Range->GetSpell(), 0, 2)], Range->Aim->BlastRadius), FLinearColor(1.f, .85f, .5f));
	Line(TEXT("1 2 3 spell    R blast    Click fire    P pause    T slow    H hit stop    Q E rotate    Wheel zoom    B debug"), FLinearColor::White);
	Line(Range->GetReport(), FLinearColor(.6f, .9f, 1.f));
	if (!IsValid(Player->Time)) return;
	if (Player->Time->IsPaused()) Line(TEXT("TACTICAL PAUSE"), FLinearColor(1.f, .6f, .2f));
	else if (Player->Time->IsSlow()) Line(TEXT("SLOW MOTION"), FLinearColor(.7f, .8f, 1.f));
}

// ------------------------------------------------------------------ game mode
ASFAimGameMode::ASFAimGameMode()
{
	DefaultPawnClass = ASFCameraPawn::StaticClass();
	PlayerControllerClass = ASFAimController::StaticClass();
	HUDClass = ASFAimHUD::StaticClass();
}

void ASFAimGameMode::StartPlay()
{
	UWorld* World = GetWorld();
	if (IsValid(World))
	{
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		bool bHasArena = false, bHasSun = false;
		for (TActorIterator<ASFAimArena> It(World); It; ++It) bHasArena = true;
		for (TActorIterator<ADirectionalLight> It(World); It; ++It) bHasSun = true;
		if (!bHasArena) World->SpawnActor<ASFAimArena>(ASFAimArena::StaticClass(), FTransform::Identity, Params);
		if (!bHasSun)
		{
			if (ADirectionalLight* Sun = World->SpawnActor<ADirectionalLight>(ADirectionalLight::StaticClass(), FTransform(FRotator(-48.f, -35.f, 0.f)), Params))
			{
				Sun->SetMobility(EComponentMobility::Movable);
				if (UDirectionalLightComponent* Lamp = Cast<UDirectionalLightComponent>(Sun->GetLightComponent()))
				{
					Lamp->SetIntensity(6.f);
					Lamp->ForwardShadingPriority = 1; // the engine warns on screen when the fill light competes with it
					Lamp->MarkRenderStateDirty();
				}
			}
			// a soft fill from the other side, so shadows keep their shape without a sky
			if (ADirectionalLight* Fill = World->SpawnActor<ADirectionalLight>(ADirectionalLight::StaticClass(), FTransform(FRotator(-35.f, 150.f, 0.f)), Params))
			{
				Fill->SetMobility(EComponentMobility::Movable);
				if (ULightComponent* Lamp = Fill->GetLightComponent())
				{
					Lamp->SetIntensity(1.2f);
					Lamp->SetCastShadows(false);
				}
			}
			// Fixed exposure: against the empty backdrop, auto exposure washes every colour out.
			if (APostProcessVolume* Post = World->SpawnActor<APostProcessVolume>(APostProcessVolume::StaticClass(), FTransform::Identity, Params))
			{
				Post->bUnbound = true;
				Post->Settings.bOverride_AutoExposureMinBrightness = true;
				Post->Settings.AutoExposureMinBrightness = 1.6f;
				Post->Settings.bOverride_AutoExposureMaxBrightness = true;
				Post->Settings.AutoExposureMaxBrightness = 1.6f;
			}
			if (ASkyLight* Sky = World->SpawnActor<ASkyLight>(ASkyLight::StaticClass(), FTransform::Identity, Params))
				if (USkyLightComponent* Glow = Sky->GetLightComponent())
				{
					Glow->SetMobility(EComponentMobility::Movable);
					Glow->SetIntensity(1.f);
					Glow->RecaptureSky();
				}
		}
	}
	Super::StartPlay();
}
