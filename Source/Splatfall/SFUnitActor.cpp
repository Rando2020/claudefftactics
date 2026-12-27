#include "SFUnitActor.h"

#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Camera/PlayerCameraManager.h"
#include "DrawDebugHelpers.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/CommandLine.h"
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
	Reaction.mass = U.cls == "brute" ? 1.6f : U.cls == "knight" ? 1.25f : U.cls == "goblin" ? .8f : 1.f;
	const FString Cls(U.cls.c_str());

	// 0) the character in 3D, or its own drawing, rigged
	const bool bPainted = FParse::Param(FCommandLine::Get(), TEXT("SFPainted")); // everyone as drawings, to compare
	Solid = bPainted ? nullptr : FSFModelData::Get(U.name=="Grub" && U.cls=="goblin" ? std::string("grub") : U.cls);
	Rig = Solid ? nullptr : FSFPuppetData::Get(U.cls);
	if ((Solid || Rig) && Plane)
	{
		SetupPuppet(U);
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

// ------------------------------------------------------------------ the rigged drawing
namespace
{
constexpr float KnightCm = 154.f;    // a knight stands about a tile and a half
constexpr float CardStretch = 1.2f;  // the camera looks down 36 degrees; upright figures are stretched to read at full height
constexpr float ModelCm = 161.f;     // the same height as the painted cast, whose heads are drawn larger
constexpr float InkCm = .75f;
} // namespace

void ASFUnitActor::SetupPuppet(const sf::Unit& U)
{
	Phase = U.id * 1.37f;
	if (Solid)
	{
		const float CastCm = U.cls=="goblin" ? 128.f : U.cls=="brute" ? 192.f : ModelCm;
  CmPerPx = CastCm / FMath::Max(.1f, Solid->Tall); // a metre of the model
		SpriteTop = CastCm * CardStretch - 28.f;
		SampleModel(ESFAct::Idle, Phase, Bones);
	}
	else
	{
		CmPerPx = KnightCm * Rig->Size / FMath::Max(1.f, Rig->Tall);
		SpriteTop = (Rig->Neck.Y + (Rig->Tall - Rig->Neck.Y) * 1.2f) * CmPerPx * CardStretch - 28.f;
		Pose = SFPuppet::Pose(*Rig, ESFAct::Idle, Phase);
	}

	Body = NewObject<UProceduralMeshComponent>(this);
	Body->SetupAttachment(Root);
	Body->SetUsingAbsoluteRotation(true);
	Body->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Body->SetCastShadow(true);
	Body->bAffectDynamicIndirectLighting = false; // unlit art shouldn't light the grass
	Body->RegisterComponent();
	AddInstanceComponent(Body);
	if (Solid) SFModel::Build(*Solid, Bones, 26.f, CmPerPx, CardStretch, InkCm, false, Shape);
	else SFPuppet::Build(*Rig, Pose, 26.f, CmPerPx, CardStretch, InkCm, Shape);
	Body->CreateMeshSection(0, Shape.Pos, Shape.Tris, Shape.Nrm, Shape.UV, Shape.Col, Shape.Tan, false);
	if (UMaterialInterface* Mat = SFMaterials::Puppet())
	{
		BodyMid = UMaterialInstanceDynamic::Create(Mat, this);
		BodyMid->SetTextureParameterValue(TEXT("Sheet"), Solid ? Solid->Tex : Rig->Tex);
		Body->SetMaterial(0, BodyMid);
	}

	Ring = NewObject<UStaticMeshComponent>(this);
	Ring->SetStaticMesh(Plane);
	Ring->SetupAttachment(Root);
	Ring->SetUsingAbsoluteRotation(true);
	Ring->SetRelativeLocation(FVector(0.f, 0.f, 3.4f));
	const float RingW = .86f * (Solid ? 1.f : FMath::Clamp(Rig->Size, .9f, 1.14f));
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

// what the body is doing, how far through it is, and how quickly it should get into the pose
ESFAct ASFUnitActor::PickAct(float& T, float& Rate) const
{
	Rate = 12.f;
	if (LeapT >= 0.f)
	{
		Rate = 22.f;
		if (LeapT < .62f) return ESFAct::Leap;
		T = FMath::GetMappedRangeValueClamped(FVector2f(.62f, 1.f), FVector2f(.32f, .6f), LeapT);
		return ESFAct::Attack;
	}
	if (SwingT >= 0.f) { Rate = 34.f; T = SwingT / SwingLength; return ESFAct::Attack; }
	if (bShoved && Path.Num() > 0) { Rate = 30.f; return ESFAct::Hit; }
	if (Path.Num() > 0)
	{
		Rate = 20.f;
		T = StepClock * 2.5f;
		return PathSlide.Num() > 0 && PathSlide[0] ? ESFAct::Slide : ESFAct::Walk;
	}
	if (HurtT > 0.f) { Rate = 30.f; return ESFAct::Hit; }
	if (CastT > 0.f) { Rate = 16.f; T = 1.f - CastT / CastDuration; return ESFAct::Cast; }
	if (DodgeT > 0.f) { Rate = 26.f; return ESFAct::Guard; }
	T = Age + Phase;
	if (bCheer) return ESFAct::Cheer;
	Rate = 7.f;
	return bWeak ? ESFAct::Weak : ESFAct::Idle;
}

// the model's clip for an action; T as PickAct gives it
void ASFUnitActor::SampleModel(ESFAct Act, float T, TArray<float>& Out) const
{
	const FSFModelData& D = *Solid;
	auto Loop = [&](ESFClip Clip, float Seconds) { SFModel::Sample(D, Clip, Seconds, true, Out); };
	auto Once = [&](ESFClip Clip, float Seconds) { SFModel::Sample(D, Clip, Seconds, false, Out); };
	switch (Act)
	{
	case ESFAct::Walk: Loop(ESFClip::Run, T * .5f * D.Length(ESFClip::Run)); break; // two steps a cycle
	case ESFAct::Slide:
	case ESFAct::Guard: Once(ESFClip::Guard, D.Length(ESFClip::Guard) * .5f); break;
	case ESFAct::Attack: Once(ESFClip::Attack, T * D.Length(ESFClip::Attack)); break;
	case ESFAct::Cast: Once(ESFClip::Cast, T * D.Length(ESFClip::Cast)); break;
	case ESFAct::Hit: Once(ESFClip::Hit, (bShoved ? .45f : 1.f - HurtT / .38f) * D.Length(ESFClip::Hit)); break; // reeling until they stop
	case ESFAct::Leap: Once(ESFClip::Jump, D.Length(ESFClip::Jump) * FMath::Lerp(.28f, .7f, FMath::Clamp(LeapT / .62f, 0.f, 1.f))); break;
	case ESFAct::Weak: Loop(ESFClip::Weak, T); break;
	case ESFAct::Cheer: Loop(ESFClip::Cheer, T); break;
	default: Loop(ESFClip::Idle, T); break;
	}
}

void ASFUnitActor::TickPuppet(float DeltaSeconds)
{
	StepClock = Path.Num() > 0 ? StepClock + DeltaSeconds : 0.f;
	if (SwingT >= 0.f && (SwingT += DeltaSeconds) > SwingLength) SwingT = -1.f;
	HurtT = FMath::Max(0.f, HurtT - DeltaSeconds);
	DodgeT = FMath::Max(0.f, DodgeT - DeltaSeconds * 2.5f);
	RingGlow = FMath::FInterpTo(RingGlow, bActiveTurn ? 1.f : 0.f, DeltaSeconds, 8.f);

	float T = 0.f, Rate = 12.f;
	const ESFAct Act = PickAct(T, Rate);
	const float Follow = 1.f - FMath::Exp(-Rate * DeltaSeconds);
	if (Solid)
	{
		SampleModel(Act, T, BonesTo);
		for (int32 i = 0; i < Bones.Num(); ++i) Bones[i] += (BonesTo[i] - Bones[i]) * Follow;
	}
	else Pose.Towards(SFPuppet::Pose(*Rig, Act, T), Follow);

	const APlayerCameraManager* Cam = UGameplayStatics::GetPlayerCameraManager(this, 0);
	const float CamYaw = Cam ? static_cast<float>(Cam->GetCameraRotation().Yaw) : -45.f;
	const float C = FMath::Cos(FMath::DegreesToRadians(CamYaw)), S = FMath::Sin(FMath::DegreesToRadians(CamYaw));
	const FVector Right(-S, C, 0.f);

	// the body really turns; a drawing's angle is eased towards its front or back, where it looks its best
	const float Rel = FMath::DegreesToRadians(FacingYaw - CamYaw);
	const float True = FMath::RadiansToDegrees(FMath::Atan2(FMath::Sin(Rel), -FMath::Cos(Rel)));
	const float Mag = FMath::Abs(True);
	const float Want = Solid ? True : FMath::Sign(True) * (Mag < 90.f ? Mag * .62f : 180.f - (180.f - Mag) * .62f);
	if (!bYawSet) { ViewYaw = Want; bYawSet = true; }
	ViewYaw = FRotator::NormalizeAxis(ViewYaw + FMath::FindDeltaAngleDegrees(ViewYaw, Want) * (1.f - FMath::Exp(-13.f * DeltaSeconds)));

	FVector At = FVector::ZeroVector;
	if (LungeT >= 0.f) At += LungeDir * 42.f * FMath::Sin(FMath::Min(LungeT, 1.f) * UE_PI);
	if (HurtT > 0.f && Reaction.Resting()) At += Right * FMath::Sin(HurtT * 90.f) * HurtT * 14.f; // a quick shake
	if (DodgeT > 0.f) At += Right * (ViewYaw < 0.f ? 1.f : -1.f) * 26.f * FMath::Sin(DodgeT * UE_PI);
	if (bFloat && Path.Num() == 0 && LeapT < 0.f) At.Z += 5.f + 3.f * FMath::Sin(Age * 2.1f);
	const FHitPose Struck = GetHitPose();
	Body->SetRelativeLocation(At + Struck.Offset);
	Body->SetWorldRotation(Struck.Tilt * FRotationMatrix::MakeFromXZ(Right, FVector::UpVector).ToQuat());
	Body->SetRelativeScale3D(Struck.Scale);
	if (bShown)
	{
		if (Solid) SFModel::Build(*Solid, Bones, ViewYaw, CmPerPx, CardStretch, InkCm, Act == ESFAct::Leap || Act == ESFAct::Weak, Shape);
		else SFPuppet::Build(*Rig, Pose, ViewYaw, CmPerPx, CardStretch, InkCm, Shape);
		Body->UpdateMeshSection(0, Shape.Pos, Shape.Nrm, Shape.UV, Shape.Col, Shape.Tan);
	}
	if (BodyMid)
	{
		const float Grand = CastT > 0.f && bGrandCast ? .55f * FMath::Sin(UE_PI * (1.f - CastT / CastDuration)) : 0.f;
		BodyMid->SetVectorParameterValue(TEXT("Flash"), FlashT > 0.f ? FLinearColor(2.2f, 1.9f, 1.5f, FlashT * .85f) : FLinearColor(1.f, 1.f, 1.f, 0.f));
		BodyMid->SetVectorParameterValue(TEXT("Tint"), FLinearColor(1.f + Grand, 1.f + Grand * .92f, 1.f + Grand * .7f, 1.f)); // lit by its own spell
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
	bShoved = bThrown = false;
}

void ASFUnitActor::PlayShove(const TArray<FVector>& Points, float Force)
{
	TArray<bool> Glide;
	Glide.Init(true, Points.Num());
	PlayPath(Points, Glide);
	bShoved = bThrown = Points.Num() > 0;
	ShoveForce = FMath::Clamp(Force, 0.f, 1.f);
}

void ASFUnitActor::TakeHit(const FVector2D& Direction, float Force, sf::Blow Blow, bool bBlocked)
{
	const float Strength = FMath::Clamp(Force, 0.f, 1.f);
	const float Dx = static_cast<float>(Direction.X), Dz = static_cast<float>(Direction.Y);
	if (bBlocked) Reaction.Slam(Dx, Dz, Strength);
	else Reaction.Strike(Dx, Dz, Strength, Blow);
#if ENABLE_DRAW_DEBUG
	if (bShowDebug && GetWorld())
	{
		const FVector From = Chest();
		DrawDebugDirectionalArrow(GetWorld(), From, From + FVector(Dx, Dz, 0.f).GetSafeNormal() * (40.f + 120.f * Strength), 30.f, bBlocked ? FColor::Red : FColor::Orange, false, 2.f, 0, 3.f);
		DrawDebugString(GetWorld(), HeadTop(), FString::Printf(TEXT("force %.2f%s"), Strength, bBlocked ? TEXT(" blocked") : TEXT("")), nullptr, FColor::White, 2.f);
	}
#endif
}

ASFUnitActor::FHitPose ASFUnitActor::GetHitPose() const
{
	FHitPose Out;
	if (Reaction.Resting()) return Out;
	Out.Offset = FVector(Reaction.x, Reaction.z, Reaction.lift) * HitRecoilScale;
	// tips over the feet, away from the blow
	const FVector Axis = FVector::CrossProduct(FVector::UpVector, FVector(Reaction.dirX, Reaction.dirZ, 0.f));
	if (!Axis.IsNearlyZero()) Out.Tilt = FQuat(Axis.GetSafeNormal(), FMath::DegreesToRadians(Reaction.lean * HitLeanScale));
	const float Crush = Reaction.squash * HitRecoilScale;
	Out.Scale = FVector(1.f + Crush * .5f, 1.f + Crush * .5f, 1.f - Crush);
	return Out;
}

void ASFUnitActor::SetFacing(int32 Fx, int32 Fz)
{
	if (Fx == 0 && Fz == 0) return;
	FacingYaw = FMath::RadiansToDegrees(FMath::Atan2(static_cast<float>(Fz), static_cast<float>(Fx)));
}

void ASFUnitActor::Lunge(const FVector& Toward)
{
	LungeDir = (Toward - GetActorLocation()).GetSafeNormal2D();
	LungeT = Rig && Rig->ToolKind == 6 ? -1.f : 0.f;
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
	if (Body) Body->SetVisibility(bShow);
	if (Ring) Ring->SetVisibility(bShow);
}

void ASFUnitActor::SplatSamples(TArray<FVector3f>& OutPts, TArray<FLinearColor>& OutCols, int32 Budget) const
{
	OutPts.Reset();
	OutCols.Reset();
	if (Solid && Body)
	{
		const FTransform T = Body->GetComponentTransform();
		for (int32 k = 0; k < Budget * 3 / 2; ++k)
		{
			const int32 i = FMath::RandHelper(Solid->Verts.Num());
			OutPts.Add(FVector3f(T.TransformPosition(Shape.Pos[i]) / 100.f));
			const FLinearColor Col = Solid->Paint(i) * 1.5f;
			OutCols.Add(FLinearColor(Col.R, Col.G, Col.B, 1.f));
		}
		return;
	}
	if (Rig && Body)
	{
		// points on the body in the drawing's own colours: characters gather out of, and fall apart into, their paint
		const FTransform T = Body->GetComponentTransform();
		for (int32 k = 0; k < Budget * 3 / 2; ++k)
		{
			const int32 i = FMath::RandHelper(Rig->Verts.Num());
			const FVector2f Uv = Rig->Verts[i].UV;
			const int32 X = FMath::Clamp(static_cast<int32>(Uv.X * Rig->TexSize.X), 0, Rig->TexSize.X - 1), Y = FMath::Clamp(static_cast<int32>(Uv.Y * Rig->TexSize.Y), 0, Rig->TexSize.Y - 1);
			OutPts.Add(FVector3f(T.TransformPosition(Shape.Pos[i]) / 100.f));
			const FLinearColor Col = FLinearColor::FromSRGBColor(Rig->Px[Y * Rig->TexSize.X + X]) * 1.5f;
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
		const float Dur = bThrown ? .24f : bSlide ? .09f : Dh > 1.f ? .26f : .17f;
		SegT += DeltaSeconds / Dur;
		const float K = FMath::Min(SegT, 1.f);
		FVector P = FMath::Lerp(SegFrom, To, K);
		if (bThrown) P.Z += FMath::Lerp(16.f, 46.f, ShoveForce) * 4.f * K * (1.f - K);
		else if (!bSlide) P.Z += (Dh > 1.f ? 35.f + Dh * .5f : 6.f) * 4.f * K * (1.f - K);
		SetActorLocation(P);
		const FVector D = (To - SegFrom).GetSafeNormal2D();
		if (!D.IsNearlyZero() && !bShoved) FacingYaw = static_cast<float>(D.Rotation().Yaw);
		if (SegT >= 1.f)
		{
			SegFrom = To;
			SegT = 0.f;
			Path.RemoveAt(0);
			if (PathSlide.Num() > 0) PathSlide.RemoveAt(0);
			if (bThrown) { Reaction.Land(.45f + .55f * ShoveForce); bThrown = false; }
			if (Path.Num() == 0) bShoved = false;
		}
	}

	Reaction.Step(DeltaSeconds);
	const FHitPose Struck = GetHitPose();
	FVector Offset = Struck.Offset;
	if (LungeT >= 0.f)
	{
		LungeT += DeltaSeconds / .35f;
		const float K = FMath::Min(LungeT, 1.f);
		Offset += LungeDir * 38.f * FMath::Sin(K * UE_PI) + FVector(0, 0, 10.f * FMath::Sin(K * UE_PI));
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
	if (FlashT > 0.f && Reaction.Resting()) { Pitch = -12.f * FlashT; }
	if (Solid || Rig)
	{
		TickPuppet(DeltaSeconds);
		if (DeathT >= 0.f && (DeathT += DeltaSeconds) > .05f) SetActorHiddenInGame(true);
		return;
	}
	const FVector Sc(1.f, 1.f, Breath);
	const int32 PoseStep = FMath::FloorToInt(Age * 12.f);
	if (PoseStep != LastPoseStep)
	{
		LastPoseStep = PoseStep;
		Visual->SetRelativeLocation(Offset);
		Visual->SetRelativeRotation(Struck.Tilt * FRotator(Pitch, FacingYaw, 0.f).Quaternion());
		Visual->SetRelativeScale3D(Sc * Struck.Scale);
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
