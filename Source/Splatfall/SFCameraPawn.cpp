#include "SFCameraPawn.h"

#include "Camera/CameraComponent.h"
#include "GameFramework/SpringArmComponent.h"

ASFCameraPawn::ASFCameraPawn()
{
	PrimaryActorTick.bCanEverTick = true;
	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	RootComponent = Root;
	Arm = CreateDefaultSubobject<USpringArmComponent>(TEXT("Arm"));
	Arm->SetupAttachment(Root);
	Arm->bDoCollisionTest = false;
	Arm->bUsePawnControlRotation = false;
	Arm->TargetArmLength = ArmLength;
	Camera = CreateDefaultSubobject<UCameraComponent>(TEXT("Camera"));
	Camera->SetupAttachment(Arm);
	Camera->SetFieldOfView(FieldOfView);
	// tilt-shift: a shallow cinematic depth of field focused on the board centre, so the near and far edges melt
	// into soft blur and the battlefield reads like a miniature diorama (Octopath / Triangle Strategy)
	FPostProcessSettings& PS = Camera->PostProcessSettings;
	Camera->PostProcessBlendWeight = 1.f;
	PS.bOverride_DepthOfFieldFstop = true;
	PS.DepthOfFieldFstop = 6.f; // the far corners go soft; the characters stay sharp
	PS.bOverride_DepthOfFieldMinFstop = true;
	PS.DepthOfFieldMinFstop = 3.f;
	PS.bOverride_DepthOfFieldSensorWidth = true;
	PS.DepthOfFieldSensorWidth = 150.f;
	PS.bOverride_DepthOfFieldFocalDistance = true;
	PS.DepthOfFieldFocalDistance = ArmLength;
	TargetLocation = FVector(0.f, 0.f, 80.f);
}

void ASFCameraPawn::RotateStep(int32 Dir) { TargetYaw += 90.f * Dir; }

void ASFCameraPawn::Zoom(float Factor) { TargetArmLength = FMath::Clamp(TargetArmLength * Factor, 1400.f, 6000.f); }

void ASFCameraPawn::FocusOn(const FVector& Point) { TargetLocation = FVector(Point.X * .85f, Point.Y * .85f, FMath::Max(80.f, Point.Z)); }

void ASFCameraPawn::FrameSkill(FVector From, FVector To, float Duration)
{
	ShotFrom = From;
	ShotTo = To;
	ShotTime = 0.f;
	ShotLength = FMath::Max(Duration, .1f);
}

void ASFCameraPawn::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	// camera motion runs on real time so slow-mo, hit-stop and the tactical pause never make it sluggish
	const float Dt = DeltaSeconds / FMath::Max(GetActorTimeDilation(), .0001f);
	Yaw = FMath::FInterpTo(Yaw, TargetYaw, Dt, 8.f);
	float Weight = 0.f;
	FVector Aim = TargetLocation;
	float Sweep = 0.f;
	if (ShotTime < ShotLength && bSkillCamera)
	{
		ShotTime += DeltaSeconds;
		const float U = FMath::Min(ShotTime / ShotLength, 1.f);
		Weight = FMath::SmoothStep(0.f, .21f, U) * (1.f - FMath::SmoothStep(.68f, 1.f, U));
		const float Pan = FMath::SmoothStep(.14f, .54f, U);
		Aim = FMath::Lerp(TargetLocation, FMath::Lerp(ShotFrom, ShotTo, Pan), Weight);
		Sweep = (Pan * 2.f - 1.f) * Weight;
	}
	ArmLength = FMath::FInterpTo(ArmLength, TargetArmLength * (1.f - .24f * Weight), Dt, 10.f);
	SetActorLocation(FMath::VInterpTo(GetActorLocation(), Aim, Dt, 3.5f + 6.f * Weight));
	Arm->TargetArmLength = ArmLength;
	FRotator R(Pitch + Weight * 7.f, Yaw + Sweep * 6.f, 0.f);
	if (ShakeAmount > .01f)
	{
		R.Pitch += FMath::FRandRange(-1.f, 1.f) * ShakeAmount;
		R.Yaw += FMath::FRandRange(-1.f, 1.f) * ShakeAmount;
		ShakeAmount *= FMath::Exp(-7.f * Dt);
	}
	Arm->SetRelativeRotation(R);
	Camera->SetFieldOfView(FieldOfView);
	Camera->PostProcessSettings.DepthOfFieldFocalDistance = ArmLength; // keep the focus on the point we orbit
}
