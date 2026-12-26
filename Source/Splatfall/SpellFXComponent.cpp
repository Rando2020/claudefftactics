#include "SpellFXComponent.h"

#include "Components/AudioComponent.h"
#include "DrawDebugHelpers.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Kismet/GameplayStatics.h"
#include "NiagaraComponent.h"
#include "NiagaraDataInterfaceArrayFunctionLibrary.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "Sound/SoundBase.h"
#include "TacticalTimeComponent.h"

USpellFXComponent::USpellFXComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
}

void USpellFXComponent::BeginPlay()
{
	Super::BeginPlay();
	if (!IsValid(Followed) && IsValid(GetOwner())) Follow(GetOwner()->FindComponentByClass<UTacticalTrajectoryComponent>());
}

void USpellFXComponent::EndPlay(const EEndPlayReason::Type Reason)
{
	Follow(nullptr);
	if (IsValid(Clock)) Clock->OnTimeChanged.RemoveDynamic(this, &USpellFXComponent::HandleTime);
	if (IsValid(PauseLoop)) PauseLoop->Stop();
	Super::EndPlay(Reason);
}

// The player controller can arrive after this component, so look for the clock until it is there.
void USpellFXComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	if (IsValid(Clock)) return;
	Clock = UTacticalTimeComponent::Find(this);
	if (!IsValid(Clock)) return;
	Clock->OnTimeChanged.AddUniqueDynamic(this, &USpellFXComponent::HandleTime);
	if (Clock->IsPaused()) HandleTime(true, Clock->IsSlow());
}

void USpellFXComponent::Follow(UTacticalTrajectoryComponent* Trajectory)
{
	if (IsValid(Followed))
	{
		Followed->OnAimed.RemoveDynamic(this, &USpellFXComponent::HandleAimed);
		Followed->OnCleared.RemoveDynamic(this, &USpellFXComponent::HandleCleared);
		Followed->OnLaunched.RemoveDynamic(this, &USpellFXComponent::HandleLaunched);
		Followed->OnBounced.RemoveDynamic(this, &USpellFXComponent::HandleBounced);
		Followed->OnLanded.RemoveDynamic(this, &USpellFXComponent::HandleLanded);
	}
	HandleCleared();
	Followed = Trajectory;
	if (!IsValid(Followed)) return;
	Followed->OnAimed.AddUniqueDynamic(this, &USpellFXComponent::HandleAimed);
	Followed->OnCleared.AddUniqueDynamic(this, &USpellFXComponent::HandleCleared);
	Followed->OnLaunched.AddUniqueDynamic(this, &USpellFXComponent::HandleLaunched);
	Followed->OnBounced.AddUniqueDynamic(this, &USpellFXComponent::HandleBounced);
	Followed->OnLanded.AddUniqueDynamic(this, &USpellFXComponent::HandleLanded);
}

// ------------------------------------------------------------------ parameters
void USpellFXComponent::CopyLook()
{
	if (!IsValid(Followed)) return;
	Params.PrimaryColor = Followed->PrimaryColor;
	Params.SecondaryColor = Followed->SecondaryColor;
	Params.BlastRadius = Followed->BlastRadiusCm();
}

void USpellFXComponent::ApplyToEffect(UNiagaraComponent* Effect) const
{
	if (!IsValid(Effect)) return;
	Effect->SetVariableLinearColor(TEXT("User.PrimaryColor"), Params.PrimaryColor);
	Effect->SetVariableLinearColor(TEXT("User.SecondaryColor"), Params.SecondaryColor);
	Effect->SetVariableFloat(TEXT("User.BlastRadius"), Params.BlastRadius);
	Effect->SetVariableFloat(TEXT("User.ForceIntensity"), Params.ForceIntensity);
}

void USpellFXComponent::ApplyToSound(UAudioComponent* Voice) const
{
	if (!IsValid(Voice)) return;
	Voice->SetIntParameter(TEXT("ElementIndex"), Params.ElementIndex);
	Voice->SetFloatParameter(TEXT("ImpactForce"), Params.ImpactForce);
	Voice->SetFloatParameter(TEXT("ChargePitch"), Params.ChargePitch);
}

UNiagaraComponent* USpellFXComponent::SpawnEffect(UNiagaraSystem* System, FVector Location)
{
	if (!IsValid(System) || !IsValid(GetWorld())) return nullptr;
	// Not activated until the parameters are in, so the first particles already have them.
	UNiagaraComponent* Effect = UNiagaraFunctionLibrary::SpawnSystemAtLocation(this, System, Location, FRotator::ZeroRotator,
		FVector::OneVector, true, false);
	if (!IsValid(Effect)) return nullptr;
	ApplyToEffect(Effect);
	Effect->Activate(true);
	return Effect;
}

UAudioComponent* USpellFXComponent::PlaySpellSound(USoundBase* Sound, FVector Location, FName Trigger)
{
	if (!IsValid(Sound) || !IsValid(GetWorld())) return nullptr;
	UAudioComponent* Voice = UGameplayStatics::SpawnSoundAtLocation(this, Sound, Location);
	if (!IsValid(Voice)) return nullptr;
	ApplyToSound(Voice);
	if (!Trigger.IsNone()) Voice->SetTriggerParameter(Trigger);
	return Voice;
}

// Aim ticks and the pause loop belong to the interface: not placed in the world, and unaffected by pausing it.
UAudioComponent* USpellFXComponent::MakeInterfaceSound(USoundBase* Sound)
{
	if (!IsValid(Sound) || !IsValid(GetWorld())) return nullptr;
	UAudioComponent* Voice = UGameplayStatics::CreateSound2D(this, Sound);
	if (IsValid(Voice)) Voice->bIsUISound = true;
	return Voice;
}

// ------------------------------------------------------------------ what the spell does
void USpellFXComponent::HandleAimed(const FSpellImpact& Impact, float PathLength)
{
	CopyLook();
	if (IsValid(ArcEffect) && IsValid(Followed))
	{
		if (!IsValid(Arc))
			Arc = UNiagaraFunctionLibrary::SpawnSystemAtLocation(this, ArcEffect, Followed->GetComponentLocation(), FRotator::ZeroRotator,
				FVector::OneVector, false, false);
		if (IsValid(Arc))
		{
			ApplyToEffect(Arc);
			if (Impact.End == ESpellPathEnd::Lost)
			{
				Arc->SetVariableLinearColor(TEXT("User.PrimaryColor"), Followed->MissColor);
				Arc->SetVariableLinearColor(TEXT("User.SecondaryColor"), Followed->MissColor);
			}
			UNiagaraDataInterfaceArrayFunctionLibrary::SetNiagaraArrayPosition(Arc, TEXT("User.PathPoints"), Followed->GetPathPoints());
			Arc->Activate(true);
			Followed->ShowDots(false);
		}
	}
	if (Impact.Tile == LastTile) return;
	LastTile = Impact.Tile;
	if (UAudioComponent* Voice = MakeInterfaceSound(AimTickSound))
	{
		ApplyToSound(Voice);
		const float Far01 = FMath::Clamp(PathLength / FMath::Max(TickFarDistance, 1.f), 0.f, 1.f);
		Voice->SetFloatParameter(TEXT("ChargePitch"), FMath::Lerp(TickPitchNear, TickPitchFar, Far01));
		Voice->Play();
	}
}

void USpellFXComponent::HandleCleared()
{
	if (IsValid(Arc)) Arc->DeactivateImmediate();
}

void USpellFXComponent::HandleLaunched(FVector From)
{
	CopyLook();
	SpawnEffect(CastEffect, From);
	PlaySpellSound(CastSound, From, TEXT("OnCast"));
}

void USpellFXComponent::HandleBounced(FVector Location, int32 BounceNumber)
{
	SpawnEffect(BounceEffect, Location);
	PlaySpellSound(BounceSound, Location, TEXT("OnImpact"));
}

void USpellFXComponent::HandleLanded(const FSpellImpact& Impact)
{
	LastTile = FIntPoint(-1, -1);
	SpawnEffect(ImpactEffect, Impact.Location);
	PlaySpellSound(ImpactSound, Impact.Location, TEXT("OnImpact"));
#if ENABLE_DRAW_DEBUG
	if (bShowDebug && IsValid(GetWorld()))
		DrawDebugSphere(GetWorld(), Impact.Location, FMath::Max(Params.BlastRadius, 1.f), 24, Params.PrimaryColor.ToFColor(true), false, 1.5f);
#endif
}

void USpellFXComponent::HandleTime(bool bNowPaused, bool bNowSlow)
{
	if (bNowPaused)
	{
		if (!IsValid(PauseLoop)) PauseLoop = MakeInterfaceSound(PauseLoopSound);
		if (!IsValid(PauseLoop)) return;
		PauseLoop->bAutoDestroy = false;
		PauseLoop->FadeIn(PauseLoopFade);
	}
	else if (IsValid(PauseLoop)) PauseLoop->FadeOut(PauseLoopFade, 0.f);
}
