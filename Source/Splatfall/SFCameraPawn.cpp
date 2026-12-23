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
	PS.DepthOfFieldFstop = .45f;
	PS.bOverride_DepthOfFieldMinFstop = true;
	PS.DepthOfFieldMinFstop = .3f;
	PS.bOverride_DepthOfFieldSensorWidth = true;
	PS.DepthOfFieldSensorWidth = 150.f;
	PS.bOverride_DepthOfFieldFocalDistance = true;
	PS.DepthOfFieldFocalDistance = ArmLength;
	TargetLocation = FVector(0.f, 0.f, 80.f);
}

void ASFCameraPawn::RotateStep(int32 Dir) { TargetYaw += 90.f * Dir; }

void ASFCameraPawn::Zoom(float Factor) { TargetArmLength = FMath::Clamp(TargetArmLength * Factor, 1400.f, 6000.f); }

void ASFCameraPawn::FocusOn(const FVector& Point) { TargetLocation = FVector(Point.X * .85f, Point.Y * .85f, FMath::Max(80.f, Point.Z)); }

void ASFCameraPawn::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	// camera motion runs on real time so slow-mo and hit-stop never make it sluggish
	const float Dt = DeltaSeconds / FMath::Max(GetActorTimeDilation(), .01f);
	Yaw = FMath::FInterpTo(Yaw, TargetYaw, Dt, 8.f);
	ArmLength = FMath::FInterpTo(ArmLength, TargetArmLength, Dt, 10.f);
	SetActorLocation(FMath::VInterpTo(GetActorLocation(), TargetLocation, Dt, 3.5f));
	Arm->TargetArmLength = ArmLength;
	FRotator R(Pitch, Yaw, 0.f);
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
