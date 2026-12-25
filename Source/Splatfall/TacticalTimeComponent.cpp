#include "TacticalTimeComponent.h"

#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "HAL/PlatformTime.h"
#include "Kismet/GameplayStatics.h"

UTacticalTimeComponent::UTacticalTimeComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bTickEvenWhenPaused = true;
}

void UTacticalTimeComponent::BeginPlay()
{
	Super::BeginPlay();
	Apply();
}

void UTacticalTimeComponent::EndPlay(const EEndPlayReason::Type Reason)
{
	if (IsValid(GetWorld())) UGameplayStatics::SetGlobalTimeDilation(this, 1.f);
	Super::EndPlay(Reason);
}

UTacticalTimeComponent* UTacticalTimeComponent::Find(const UObject* Context)
{
	const UWorld* World = IsValid(Context) ? Context->GetWorld() : nullptr;
	const APlayerController* Player = World ? World->GetFirstPlayerController() : nullptr;
	return IsValid(Player) ? Player->FindComponentByClass<UTacticalTimeComponent>() : nullptr;
}

void UTacticalTimeComponent::SetPaused(bool bOn)
{
	if (bPaused == bOn) return;
	bPaused = bOn;
	Apply();
	OnTimeChanged.Broadcast(bPaused, bSlow);
}

void UTacticalTimeComponent::SetSlow(bool bOn)
{
	if (bSlow == bOn) return;
	bSlow = bOn;
	Apply();
	OnTimeChanged.Broadcast(bPaused, bSlow);
}

void UTacticalTimeComponent::HitStop(float RealSeconds)
{
	if (RealSeconds <= 0.f) return;
	HitStopEnd = FMath::Max(HitStopEnd, FPlatformTime::Seconds() + RealSeconds);
	Apply();
}

float UTacticalTimeComponent::TargetScale() const
{
	if (bPaused) return PauseScale;
	if (FPlatformTime::Seconds() < HitStopEnd) return HitStopScale;
	return bSlow ? SlowScale : 1.f;
}

void UTacticalTimeComponent::Apply()
{
	if (!IsValid(GetWorld())) return;
	const float Want = TargetScale();
	if (!FMath::IsNearlyEqual(UGameplayStatics::GetGlobalTimeDilation(this), Want, 1e-6f))
		UGameplayStatics::SetGlobalTimeDilation(this, Want);
}

void UTacticalTimeComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	Apply();
	if (bShowDebug && GEngine)
		GEngine->AddOnScreenDebugMessage(uint64(GetUniqueID()), 0.f, FColor::Cyan,
			FString::Printf(TEXT("Time x%.4f  pause %d  slow %d  hit stop %.3f s"), TargetScale(), int32(bPaused), int32(bSlow),
				FMath::Max(0.0, HitStopEnd - FPlatformTime::Seconds())));
}
