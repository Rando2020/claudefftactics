#include "SFUnitActor.h"

#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Camera/PlayerCameraManager.h"
#include "Kismet/GameplayStatics.h"
#include "SFSplatComponent.h"
#include "UObject/ConstructorHelpers.h"

ASFUnitActor::ASFUnitActor()
{
	PrimaryActorTick.bCanEverTick = true;
	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	RootComponent = Root;
	Visual = CreateDefaultSubobject<USceneComponent>(TEXT("Visual"));
	Visual->SetupAttachment(Root);

	static ConstructorHelpers::FObjectFinder<UStaticMesh> CubeF(TEXT("/Engine/BasicShapes/Cube.Cube"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> SphereF(TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> CylF(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> ConeF(TEXT("/Engine/BasicShapes/Cone.Cone"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> MatF(TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
	Cube = CubeF.Object;
	Sphere = SphereF.Object;
	Cylinder = CylF.Object;
	Cone = ConeF.Object;
	BaseMaterial = MatF.Object;
	static ConstructorHelpers::FObjectFinder<UStaticMesh> PlaneF(TEXT("/Engine/BasicShapes/Plane.Plane"));
	Plane = PlaneF.Object;
}

UStaticMeshComponent* ASFUnitActor::AddPart(UStaticMesh* Mesh, const FVector& Loc, const FVector& Scale, const FLinearColor& Color, const FRotator& Rot)
{
	UStaticMeshComponent* C = NewObject<UStaticMeshComponent>(this);
	C->SetStaticMesh(Mesh);
	C->SetupAttachment(Visual);
	C->SetRelativeLocation(Loc);
	C->SetRelativeRotation(Rot);
	C->SetRelativeScale3D(Scale);
	C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	C->SetCastShadow(true);
	if (BaseMaterial)
	{
		UMaterialInstanceDynamic* M = UMaterialInstanceDynamic::Create(BaseMaterial, this);
		M->SetVectorParameterValue(TEXT("Color"), Color);
		C->SetMaterial(0, M);
		Mids.Add(M);
		BaseColors.Add(Color);
	}
	PartComps.Add(C);
	C->SetRenderCustomDepth(true); // marks the unit for the pixel-sprite pass
	C->SetCustomDepthStencilValue(1);
	C->RegisterComponent();
	AddInstanceComponent(C);
	return C;
}

void ASFUnitActor::Setup(const sf::Unit& U, float InHeight)
{
	Height = InHeight;
	bFloat = U.cls == "hexer";
	bPlayerSide = U.team == sf::Team::Player;
	const FString Cls(U.cls.c_str());

	// 0) an animated sprite sheet
	Sheet = SFArt::Sprites(U.cls);
	if (Sheet && Plane)
	{
		SetupSprite(U);
		return;
	}

	// 1) imported character mesh, if the project has one
	const FString MeshPath = FString::Printf(TEXT("/Game/Splatfall/Characters/SM_%s.SM_%s"), *Cls, *Cls);
	if (UStaticMesh* Imported = LoadObject<UStaticMesh>(nullptr, *MeshPath, nullptr, LOAD_NoWarn | LOAD_Quiet))
	{
		UStaticMeshComponent* C = NewObject<UStaticMeshComponent>(this);
		C->SetStaticMesh(Imported);
		C->SetupAttachment(Visual);
		C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		C->SetRelativeRotation(FRotator(0.f, MeshYawOffset, 0.f));
		C->SetRenderCustomDepth(true); // marks the unit for the pixel-sprite pass
		C->SetCustomDepthStencilValue(1);
		C->RegisterComponent();
		AddInstanceComponent(C);
		PartComps.Add(C);
		BaseColors.Add(bPlayerSide ? FLinearColor(.75f, .8f, 1.f) : FLinearColor(1.f, .7f, .65f));
		return;
	}

	// 2) primitive stand-in with the same silhouette ideas as the web demo
	const float S = Height / 125.f;
	const bool bPlayer = U.team == sf::Team::Player;
	const FLinearColor Skin(.95f, .72f, .55f);
	auto P = [&](UStaticMesh* M, FVector L, FVector Sc, FLinearColor Col, FRotator R = FRotator::ZeroRotator) { return AddPart(M, L * S, Sc * S, Col, R); };
	if (Cls == "knight")
	{
		P(Cylinder, {0, 0, 40}, {.42f, .42f, .8f}, FLinearColor(.55f, .6f, .7f));
		P(Cube, {14, 0, 50}, {.04f, .26f, .4f}, FLinearColor(.15f, .3f, .75f));
		P(Sphere, {0, 0, 95}, {.36f, .36f, .36f}, Skin);
		P(Sphere, {0, 0, 101}, {.4f, .4f, .3f}, FLinearColor(.6f, .65f, .75f));
		P(Cone, {-6, 0, 122}, {.16f, .16f, .3f}, FLinearColor(.8f, .15f, .15f));
		P(Cube, {6, -30, 55}, {.06f, .32f, .4f}, FLinearColor(.2f, .35f, .8f));      // shield
		P(Cube, {8, 26, 75}, {.04f, .03f, .62f}, FLinearColor(.92f, .95f, 1.f));     // sword
	}
	else if (Cls == "mage")
	{
		P(Cone, {0, 0, 40}, {.55f, .55f, .9f}, FLinearColor(.4f, .18f, .62f));
		P(Sphere, {0, 0, 93}, {.34f, .34f, .34f}, Skin);
		P(Cylinder, {0, 0, 107}, {.62f, .62f, .03f}, FLinearColor(.28f, .12f, .45f));
		P(Cone, {0, 0, 130}, {.3f, .3f, .55f}, FLinearColor(.28f, .12f, .45f));
		P(Cylinder, {6, 28, 70}, {.04f, .04f, 1.3f}, FLinearColor(.45f, .28f, .15f)); // staff
		P(Sphere, {6, 28, 138}, {.14f, .14f, .18f}, FLinearColor(.4f, .95f, 1.f));
	}
	else if (Cls == "cleric")
	{
		P(Cone, {0, 0, 40}, {.55f, .55f, .9f}, FLinearColor(.95f, .93f, .88f));
		P(Sphere, {0, 0, 93}, {.34f, .34f, .34f}, Skin);
		P(Sphere, {-3, 0, 99}, {.42f, .42f, .4f}, FLinearColor(.95f, .93f, .88f));
		P(Cylinder, {6, 28, 70}, {.04f, .04f, 1.25f}, FLinearColor(.85f, .65f, .25f));
		P(Sphere, {6, 28, 134}, {.18f, .04f, .18f}, FLinearColor(1.f, .85f, .35f));
	}
	else if (Cls == "goblin")
	{
		P(Cylinder, {0, 0, 32}, {.4f, .4f, .64f}, FLinearColor(.5f, .36f, .2f));
		P(Sphere, {4, 0, 82}, {.46f, .46f, .44f}, FLinearColor(.45f, .7f, .28f));
		P(Cone, {0, -30, 88}, {.1f, .1f, .34f}, FLinearColor(.45f, .7f, .28f), FRotator(0, 0, -70));
		P(Cone, {0, 30, 88}, {.1f, .1f, .34f}, FLinearColor(.45f, .7f, .28f), FRotator(0, 0, 70));
		P(Cube, {10, 24, 50}, {.03f, .02f, .3f}, FLinearColor(.85f, .88f, .92f));
	}
	else if (Cls == "brute")
	{
		P(Cylinder, {0, 0, 44}, {.7f, .7f, .86f}, FLinearColor(.62f, .5f, .38f));
		P(Sphere, {0, 0, 100}, {.36f, .36f, .34f}, FLinearColor(.62f, .5f, .38f));
		P(Sphere, {0, 0, 106}, {.38f, .38f, .26f}, FLinearColor(.3f, .3f, .34f));
		P(Cone, {0, -20, 122}, {.08f, .08f, .25f}, FLinearColor(.95f, .9f, .8f), FRotator(0, 0, -40));
		P(Cone, {0, 20, 122}, {.08f, .08f, .25f}, FLinearColor(.95f, .9f, .8f), FRotator(0, 0, 40));
		P(Cylinder, {10, 44, 70}, {.14f, .14f, .8f}, FLinearColor(.4f, .27f, .15f));
	}
	else // hexer
	{
		P(Cone, {0, 0, 44}, {.6f, .6f, 1.f}, FLinearColor(.18f, .12f, .28f));
		P(Sphere, {0, 0, 98}, {.38f, .38f, .38f}, FLinearColor(.05f, .03f, .08f));
		P(Cone, {-6, 0, 128}, {.36f, .36f, .62f}, FLinearColor(.2f, .13f, .3f));
		P(Sphere, {14, -6, 99}, {.05f, .05f, .05f}, FLinearColor(1.f, .3f, .85f) * 4.f);
		P(Sphere, {14, 6, 99}, {.05f, .05f, .05f}, FLinearColor(1.f, .3f, .85f) * 4.f);
		P(Cylinder, {6, 28, 70}, {.04f, .04f, 1.3f}, FLinearColor(.15f, .1f, .1f));
		P(Sphere, {6, 28, 140}, {.14f, .14f, .14f}, FLinearColor(.7f, .3f, 1.f) * 3.f);
	}
	// a thin team ring at the feet so sides read at a glance
	P(Cylinder, {0, 0, 1}, {.75f, .75f, .02f}, bPlayer ? FLinearColor(.25f, .9f, .55f) : FLinearColor(.95f, .3f, .25f));
}

// ------------------------------------------------------------------ sprites
// Frames in a sheet's front block; the back block is the same, SheetBack later. Must match FRAMES in Tools/bake_sprites.py.
namespace
{
constexpr int32 FIdle = 0, FWalk = 4, FAttack = 10, FCast = 15, FHit = 19, FWeak = 20, FGuard = 22, FCheer = 23;
constexpr float CmPerPx = 1.72f;    // a knight is 88 sprite pixels tall: about a tile and a half
constexpr float CardStretch = 1.22f; // the camera looks down 36 degrees; upright cards are stretched to read at full height
} // namespace

void ASFUnitActor::SetupSprite(const sf::Unit& U)
{
	const float CardW = SFArt::SheetCell * CmPerPx, CardH = CardW * CardStretch;
	Phase = U.id * .37f;
	// how tall the character stands on its card, for the bars and names over its head
	int32 TopRow = SFArt::SheetCell;
	for (int32 y = 0; y < SFArt::SheetCell && TopRow == SFArt::SheetCell; ++y)
		for (int32 x = 0; x < SFArt::SheetCell; ++x)
			if (Sheet->Px[y * SFArt::SheetCell * SFArt::SheetCols + x].A > 128) { TopRow = y; break; }
	SpriteTop = (SFArt::SheetCell - SFArt::SheetFoot - TopRow) * CmPerPx * CardStretch + 14.f;

	Card = NewObject<UStaticMeshComponent>(this);
	Card->SetStaticMesh(Plane);
	Card->SetupAttachment(Root);
	Card->SetUsingAbsoluteRotation(true);
	Card->SetRelativeScale3D(FVector(CardW / 100.f, CardH / 100.f, 1.f));
	Card->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Card->SetCastShadow(true);
	if (UMaterialInterface* Mat = SFMaterials::UnitSprite())
	{
		CardMid = UMaterialInstanceDynamic::Create(Mat, this);
		CardMid->SetTextureParameterValue(TEXT("Sheet"), Sheet->Tex);
		Card->SetMaterial(0, CardMid);
	}
	Card->RegisterComponent();
	AddInstanceComponent(Card);

	Ring = NewObject<UStaticMeshComponent>(this);
	Ring->SetStaticMesh(Plane);
	Ring->SetupAttachment(Root);
	Ring->SetUsingAbsoluteRotation(true);
	Ring->SetRelativeLocation(FVector(0.f, 0.f, 3.4f));
	const float RingW = .84f * FMath::Clamp(Height / 125.f, .9f, 1.12f);
	Ring->SetRelativeScale3D(FVector(RingW, RingW, 1.f));
	Ring->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Ring->SetCastShadow(false);
	Ring->SetTranslucentSortPriority(2);
	if (UMaterialInterface* Mat = SFMaterials::UnitRing())
	{
		RingMid = UMaterialInstanceDynamic::Create(Mat, this);
		RingMid->SetVectorParameterValue(TEXT("Color"), bPlayerSide ? FLinearColor(.12f, .5f, 1.f) : FLinearColor(1.f, .16f, .08f));
		Ring->SetMaterial(0, RingMid);
	}
	Ring->RegisterComponent();
	AddInstanceComponent(Ring);
}

int32 ASFUnitActor::PickFrame() const
{
	if (LeapT >= 0.f) return LeapT < .15f ? FAttack : LeapT < .6f ? FCheer : LeapT < .85f ? FAttack + 1 : FAttack + 3;
	if (SwingT >= 0.f) return FAttack + (SwingT < .1f ? 0 : SwingT < .22f ? 1 : SwingT < .28f ? 2 : SwingT < .46f ? 3 : 4);
	if (Path.Num() > 0) return PathSlide.Num() > 0 && PathSlide[0] ? FGuard : FWalk + FMath::FloorToInt(StepClock * 13.f) % 6;
	if (HurtT > 0.f) return FHit;
	if (CastT > 0.f)
	{
		const float U = 1.f - CastT / CastDuration;
		return U < .25f ? FCast : U < .45f ? FCast + 1 : U < .72f ? FCast + 2 : FCast + 3;
	}
	if (DodgeT > 0.f) return FGuard;
	if (bCheer) return FMath::Fmod(Age + Phase, .9f) < .5f ? FCheer : FIdle;
	if (bWeak) return FWeak + FMath::FloorToInt((Age + Phase) * 1.8f) % 2;
	return FIdle + FMath::FloorToInt((Age + Phase) * 4.2f) % 4;
}

void ASFUnitActor::TickSprite(float DeltaSeconds)
{
	StepClock = Path.Num() > 0 ? StepClock + DeltaSeconds : 0.f;
	if (SwingT >= 0.f)
	{
		SwingT += DeltaSeconds;
		if (SwingT > .62f) SwingT = -1.f;
	}
	HurtT = FMath::Max(0.f, HurtT - DeltaSeconds);
	DodgeT = FMath::Max(0.f, DodgeT - DeltaSeconds * 2.5f);
	RingGlow = FMath::FInterpTo(RingGlow, bActiveTurn ? 1.f : 0.f, DeltaSeconds, 8.f);

	const APlayerCameraManager* Cam = UGameplayStatics::GetPlayerCameraManager(this, 0);
	const float CamYaw = Cam ? static_cast<float>(Cam->GetCameraRotation().Yaw) : -45.f;
	const float C = FMath::Cos(FMath::DegreesToRadians(CamYaw)), S = FMath::Sin(FMath::DegreesToRadians(CamYaw));
	const FVector Right(-S, C, 0.f);

	// which drawing: towards or away from the camera, mirrored when facing left on screen
	const float Rel = FMath::DegreesToRadians(FacingYaw - CamYaw);
	const bool bAway = FMath::Cos(Rel) > .02f;
	if (FMath::Abs(FMath::Sin(Rel)) > .05f) bFlipX = FMath::Sin(Rel) < 0.f;
	Frame = PickFrame() + (bAway ? SFArt::SheetBack : 0);

	FVector At(0.f, 0.f, (SFArt::SheetCell * .5f - SFArt::SheetFoot) * CmPerPx * CardStretch);
	if (LungeT >= 0.f) At += LungeDir * 42.f * FMath::Sin(FMath::Min(LungeT, 1.f) * UE_PI);
	if (HurtT > 0.f) At += Right * FMath::Sin(HurtT * 90.f) * HurtT * 14.f; // a quick shake
	if (DodgeT > 0.f) At += Right * (bFlipX ? 1.f : -1.f) * 26.f * FMath::Sin(DodgeT * UE_PI);
	if (bFloat && Path.Num() == 0 && LeapT < 0.f) At.Z += 5.f + 3.f * FMath::Sin(FMath::FloorToFloat(Age * 12.f) / 12.f * 2.1f);
	Card->SetRelativeLocation(At);
	Card->SetWorldRotation(FRotationMatrix::MakeFromXY(Right, FVector(0.f, 0.f, -1.f)).Rotator());
	if (CardMid)
	{
		CardMid->SetVectorParameterValue(TEXT("Cell"), FLinearColor(Frame % SFArt::SheetCols, Frame / SFArt::SheetCols, 0.f, 0.f));
		CardMid->SetScalarParameterValue(TEXT("Flip"), bFlipX ? 1.f : 0.f);
		const float Grand = CastT > 0.f && bGrandCast ? .22f * FMath::Sin(UE_PI * (1.f - CastT / CastDuration)) : 0.f;
		CardMid->SetVectorParameterValue(TEXT("Flash"), FlashT > 0.f ? FLinearColor(2.2f, 1.9f, 1.5f, FlashT * .85f) : FLinearColor(1.6f, 1.5f, 1.2f, Grand));
	}
	FlashT = FMath::Max(0.f, FlashT - DeltaSeconds * 5.f);
	if (RingMid)
	{
		RingMid->SetScalarParameterValue(TEXT("Active"), RingGlow);
		const float Lift = LeapT >= 0.f ? FMath::Sin(FMath::Min(LeapT, 1.f) * UE_PI) : 0.f;
		RingMid->SetScalarParameterValue(TEXT("Show"), 1.f - .8f * Lift);
	}
}

void ASFUnitActor::PlayPath(const TArray<FVector>& Points, const TArray<bool>& Slides)
{
	Path = Points;
	PathSlide = Slides;
	PathSlide.SetNum(Path.Num());
	SegFrom = GetActorLocation();
	SegT = 0.f;
}

void ASFUnitActor::SetFacing(int32 Fx, int32 Fz)
{
	if (Fx == 0 && Fz == 0) return;
	FacingYaw = FMath::RadiansToDegrees(FMath::Atan2(static_cast<float>(Fz), static_cast<float>(Fx)));
}

void ASFUnitActor::Lunge(const FVector& Toward)
{
	LungeDir = (Toward - GetActorLocation()).GetSafeNormal2D();
	LungeT = 0.f;
	SwingT = 0.f;
	if (!LungeDir.IsNearlyZero()) FacingYaw = static_cast<float>(LungeDir.Rotation().Yaw);
}

void ASFUnitActor::Leap(const FVector& To, float Seconds, float InHeight)
{
	LeapFrom = GetActorLocation();
	LeapTo = To;
	LeapT = 0.f;
	LeapDur = FMath::Max(Seconds, .05f);
	LeapHeight = InHeight;
}

void ASFUnitActor::Die()
{
	DeathT = 0.f;
	SetShown(false);
}

void ASFUnitActor::SetShown(bool bShow)
{
	bShown = bShow;
	Visual->SetVisibility(bShow, true);
	if (Card) Card->SetVisibility(bShow);
	if (Ring) Ring->SetVisibility(bShow);
}

void ASFUnitActor::SplatSamples(TArray<FVector3f>& OutPts, TArray<FLinearColor>& OutCols, int32 Budget) const
{
	OutPts.Reset();
	OutCols.Reset();
	if (Sheet && Card)
	{
		// the sprite's own pixels, in place: characters gather out of, and fall apart into, the colours they're drawn in
		const int32 Row = SFArt::SheetCell * SFArt::SheetCols;
		TArray<FIntPoint> Solid;
		const int32 Cx = Frame % SFArt::SheetCols * SFArt::SheetCell, Cy = Frame / SFArt::SheetCols * SFArt::SheetCell;
		for (int32 y = 0; y < SFArt::SheetCell; ++y)
			for (int32 x = 0; x < SFArt::SheetCell; ++x)
				if (Sheet->Px[(Cy + y) * Row + Cx + x].A > 128) Solid.Add(FIntPoint(x, y));
		if (Solid.Num() == 0) return;
		const FTransform T = Card->GetComponentTransform();
		for (int32 k = 0; k < Budget * 3 / 2; ++k)
		{
			const FIntPoint Q = Solid[FMath::RandHelper(Solid.Num())];
			const float U = (Q.X + .5f) / SFArt::SheetCell - .5f, V = (Q.Y + .5f) / SFArt::SheetCell - .5f;
			OutPts.Add(FVector3f(T.TransformPosition(FVector((bFlipX ? -U : U) * 100.f, V * 100.f, 0.f)) / 100.f));
			const FLinearColor Col = FLinearColor::FromSRGBColor(Sheet->Px[(Cy + Q.Y) * Row + Cx + Q.X]) * 1.5f;
			OutCols.Add(FLinearColor(Col.R, Col.G, Col.B, 1.f));
		}
		return;
	}
	// share the budget by volume, then fill the ellipsoid inscribed in each part's bounds
	float TotalVol = 0.f;
	TArray<FBox> Boxes;
	for (const UStaticMeshComponent* C : PartComps)
	{
		const FBox B = C ? C->Bounds.GetBox() : FBox(ForceInit);
		Boxes.Add(B);
		if (B.IsValid) TotalVol += FMath::Max(static_cast<float>(B.GetVolume()), 1.f);
	}
	if (TotalVol <= 0.f) return;
	for (int32 i = 0; i < Boxes.Num(); ++i)
	{
		const FBox& B = Boxes[i];
		if (!B.IsValid) continue;
		const int32 N = FMath::Clamp(FMath::RoundToInt(Budget * FMath::Max(static_cast<float>(B.GetVolume()), 1.f) / TotalVol), 4, Budget);
		const FVector Ctr = B.GetCenter(), Ext = B.GetExtent();
		const FLinearColor Col = BaseColors.IsValidIndex(i) ? BaseColors[i] * 1.3f : FLinearColor(.8f, .8f, .85f);
		for (int32 k = 0; k < N; ++k)
		{
			FVector P;
			do { P = FVector(FMath::FRandRange(-1.f, 1.f), FMath::FRandRange(-1.f, 1.f), FMath::FRandRange(-1.f, 1.f)); } while (P.SizeSquared() > 1.f);
			OutPts.Add(FVector3f((Ctr + P * Ext) / 100.f));
			OutCols.Add(FLinearColor(Col.R, Col.G, Col.B, 1.f));
		}
	}
}

void ASFUnitActor::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	Age += DeltaSeconds;

	// walk the path, hopping on height changes
	if (Path.Num() > 0)
	{
		const FVector To = Path[0];
		const bool bSlide = PathSlide.Num() > 0 && PathSlide[0];
		const float Dh = FMath::Abs(To.Z - SegFrom.Z);
		const float Dur = bSlide ? .09f : Dh > 1.f ? .26f : .17f;
		SegT += DeltaSeconds / Dur;
		const float K = FMath::Min(SegT, 1.f);
		FVector P = FMath::Lerp(SegFrom, To, K);
		if (!bSlide) P.Z += (Dh > 1.f ? 35.f + Dh * .5f : 6.f) * 4.f * K * (1.f - K);
		SetActorLocation(P);
		const FVector D = (To - SegFrom).GetSafeNormal2D();
		if (!D.IsNearlyZero()) FacingYaw = static_cast<float>(D.Rotation().Yaw);
		if (SegT >= 1.f)
		{
			SegFrom = To;
			SegT = 0.f;
			Path.RemoveAt(0);
			if (PathSlide.Num() > 0) PathSlide.RemoveAt(0);
		}
	}

	FVector Offset = FVector::ZeroVector;
	if (LungeT >= 0.f)
	{
		LungeT += DeltaSeconds / .35f;
		const float K = FMath::Min(LungeT, 1.f);
		Offset = LungeDir * 38.f * FMath::Sin(K * UE_PI) + FVector(0, 0, 10.f * FMath::Sin(K * UE_PI));
		if (LungeT >= 1.f) LungeT = -1.f;
	}
	if (LeapT >= 0.f)
	{
		LeapT += DeltaSeconds / LeapDur;
		const float K = FMath::Min(LeapT, 1.f);
		FVector P = FMath::Lerp(LeapFrom, LeapTo, K);
		P.Z += LeapHeight * 4.f * K * (1.f - K);
		SetActorLocation(P);
		if (LeapT >= 1.f) LeapT = -1.f;
	}

	// idle breathing, hexer hover, casting lift, hit recoil (motion stepped at 12 fps for the "on twos" feel)
	const float T = FMath::FloorToFloat(Age * 12.f) / 12.f;
	const float Breath = 1.f + .02f * FMath::Sin(T * 2.3f);
	if (bFloat) Offset.Z += 8.f + 4.f * FMath::Sin(T * 2.1f);
	float Pitch = 0.f;
	if (CastT > 0.f)
	{
		CastT = FMath::Max(0.f, CastT - DeltaSeconds);
		const float U = 1.f - CastT / CastDuration;
		const float Lift = FMath::Sin(UE_PI * U);
		Offset.Z += Lift * (bGrandCast ? 25.f : 7.f);
		Pitch = (bGrandCast ? 17.f : 6.f) * Lift * (1.f - 2.4f * FMath::SmoothStep(.52f, .76f, U));
	}
	if (FlashT > 0.f) { Pitch = -12.f * FlashT; }
	if (Sheet)
	{
		TickSprite(DeltaSeconds);
		if (DeathT >= 0.f && (DeathT += DeltaSeconds) > .05f) SetActorHiddenInGame(true);
		return;
	}
	const FVector Sc(1.f, 1.f, Breath);
	const int32 PoseStep = FMath::FloorToInt(Age * 12.f);
	if (PoseStep != LastPoseStep)
	{
		LastPoseStep = PoseStep;
		Visual->SetRelativeLocation(Offset);
		Visual->SetRelativeRotation(FRotator(Pitch, FacingYaw, 0.f));
		Visual->SetRelativeScale3D(Sc);
	}

	// hit flash: push the base colour into HDR so bloom catches it
	if (FlashT > 0.f)
	{
		FlashT = FMath::Max(0.f, FlashT - DeltaSeconds * 5.f);
		for (int32 i = 0; i < Mids.Num(); ++i) Mids[i]->SetVectorParameterValue(TEXT("Color"), BaseColors[i] * (1.f + FlashT * 4.f));
	}

	if (DeathT >= 0.f)
	{
		// the body itself is gone at once; the splat dissolve carries it away
		DeathT += DeltaSeconds;
		if (DeathT > .05f) SetActorHiddenInGame(true);
	}
}
