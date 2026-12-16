#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Pawn.h"
#include "SFCameraPawn.generated.h"

class USpringArmComponent;
class UCameraComponent;

// Tactics camera: long lens, high angle, 90 degree rotation steps like FFT.
UCLASS()
class SPLATFALL_API ASFCameraPawn : public APawn
{
	GENERATED_BODY()

public:
	ASFCameraPawn();
	virtual void Tick(float DeltaSeconds) override;

	void RotateStep(int32 Dir);
	void Zoom(float Factor);
	void FocusOn(const FVector& Point);
	void Shake(float Amount) { ShakeAmount = FMath::Max(ShakeAmount, Amount); }

	UPROPERTY(VisibleAnywhere, Category = "Splatfall")
	TObjectPtr<USceneComponent> Root;

	UPROPERTY(VisibleAnywhere, Category = "Splatfall")
	TObjectPtr<USpringArmComponent> Arm;

	UPROPERTY(VisibleAnywhere, Category = "Splatfall")
	TObjectPtr<UCameraComponent> Camera;

	UPROPERTY(EditAnywhere, Category = "Splatfall")
	float Pitch = -36.f;

	UPROPERTY(EditAnywhere, Category = "Splatfall")
	float FieldOfView = 22.f;

private:
	float Yaw = 45.f;
	float TargetYaw = 45.f;
	float ArmLength = 3600.f;
	float TargetArmLength = 3600.f;
	FVector TargetLocation = FVector::ZeroVector;
	float ShakeAmount = 0.f;
};
