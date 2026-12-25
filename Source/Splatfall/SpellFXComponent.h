#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "TacticalTrajectoryComponent.h"
#include "SpellFXComponent.generated.h"

class UAudioComponent;
class UNiagaraComponent;
class UNiagaraSystem;
class USoundBase;
class UTacticalTimeComponent;

// The values every spell effect and sound can read. Assets expose these names; nothing is hardcoded per spell.
USTRUCT(BlueprintType)
struct FSpellFXParams
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Spell FX")
	FLinearColor PrimaryColor = FLinearColor(1.f, .42f, .08f); // Niagara User.PrimaryColor
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Spell FX")
	FLinearColor SecondaryColor = FLinearColor(1.f, .86f, .45f); // Niagara User.SecondaryColor
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Spell FX", meta = (ClampMin = "0"))
	float BlastRadius = 150.f; // Niagara User.BlastRadius, in cm
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Spell FX", meta = (ClampMin = "0"))
	float ForceIntensity = 1.f; // Niagara User.ForceIntensity
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Spell FX", meta = (ClampMin = "0"))
	int32 ElementIndex = 0; // MetaSound ElementIndex
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Spell FX", meta = (ClampMin = "0"))
	float ImpactForce = 1.f; // MetaSound ImpactForce
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Spell FX", meta = (ClampMin = "0.1"))
	float ChargePitch = 1.f; // MetaSound ChargePitch
};

// The bridge from a spell to its Niagara systems and MetaSounds. It listens to a trajectory and passes on the standard
// parameters. Every asset slot is optional, so a spell works before its art exists.
UCLASS(ClassGroup = (Splatfall), meta = (BlueprintSpawnableComponent))
class SPLATFALL_API USpellFXComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	USpellFXComponent();
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

	// Listens to this trajectory instead of the previous one. BeginPlay does it for a trajectory on the same actor.
	UFUNCTION(BlueprintCallable, Category = "Splatfall|Spell FX")
	void Follow(UTacticalTrajectoryComponent* Trajectory);
	UFUNCTION(BlueprintCallable, Category = "Splatfall|Spell FX")
	UNiagaraComponent* SpawnEffect(UNiagaraSystem* System, FVector Location);
	// Trigger is the MetaSound trigger to fire, such as OnCast or OnImpact.
	UFUNCTION(BlueprintCallable, Category = "Splatfall|Spell FX")
	UAudioComponent* PlaySpellSound(USoundBase* Sound, FVector Location, FName Trigger);
	UFUNCTION(BlueprintCallable, Category = "Splatfall|Spell FX")
	void ApplyToEffect(UNiagaraComponent* Effect) const;
	UFUNCTION(BlueprintCallable, Category = "Splatfall|Spell FX")
	void ApplyToSound(UAudioComponent* Voice) const;

	// Colours and blast radius come from the followed trajectory, so the preview and the effects always match.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Spell FX")
	FSpellFXParams Params;

	// Drawn along the preview through the position array User.PathPoints. Replaces the plain dots when set.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Effects")
	TObjectPtr<UNiagaraSystem> ArcEffect;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Effects")
	TObjectPtr<UNiagaraSystem> CastEffect;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Effects")
	TObjectPtr<UNiagaraSystem> BounceEffect;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Effects")
	TObjectPtr<UNiagaraSystem> ImpactEffect;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Sounds")
	TObjectPtr<USoundBase> CastSound;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Sounds")
	TObjectPtr<USoundBase> BounceSound;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Sounds")
	TObjectPtr<USoundBase> ImpactSound;
	// Plays each time the aim moves to another tile. Longer paths raise its ChargePitch.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Sounds")
	TObjectPtr<USoundBase> AimTickSound;
	// Loops while the game is in tactical pause.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Sounds")
	TObjectPtr<USoundBase> PauseLoopSound;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Sounds", meta = (ClampMin = "0.1"))
	float TickPitchNear = .8f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Sounds", meta = (ClampMin = "0.1"))
	float TickPitchFar = 1.6f;
	// The path length, in cm, that reaches TickPitchFar.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Sounds", meta = (ClampMin = "1"))
	float TickFarDistance = 1500.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Sounds", meta = (ClampMin = "0"))
	float PauseLoopFade = .25f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Debug")
	bool bShowDebug = false;

private:
	void CopyLook();
	UAudioComponent* MakeInterfaceSound(USoundBase* Sound);
	UFUNCTION()
	void HandleAimed(const FSpellImpact& Impact, float PathLength);
	UFUNCTION()
	void HandleCleared();
	UFUNCTION()
	void HandleLaunched(FVector From);
	UFUNCTION()
	void HandleBounced(FVector Location, int32 BounceNumber);
	UFUNCTION()
	void HandleLanded(const FSpellImpact& Impact);
	UFUNCTION()
	void HandleTime(bool bNowPaused, bool bNowSlow);

	FIntPoint LastTile = FIntPoint(-1, -1);

	UPROPERTY(Transient)
	TObjectPtr<UTacticalTrajectoryComponent> Followed;
	UPROPERTY(Transient)
	TObjectPtr<UTacticalTimeComponent> Clock;
	UPROPERTY(Transient)
	TObjectPtr<UNiagaraComponent> Arc;
	UPROPERTY(Transient)
	TObjectPtr<UAudioComponent> PauseLoop;
};
