#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "TacticalTimeComponent.generated.h"

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FTacticalTimeChanged, bool, bNowPaused, bool, bNowSlow);

// The one owner of game speed: tactical pause, slow motion and hit stop. They used to overwrite each other.
// Pause beats hit stop, hit stop beats slow motion, and whatever is left comes back when the stronger one ends.
// Pause slows the world to almost nothing instead of stopping it, so the camera, menus and aiming keep working.
// Lives on the player controller; anything can reach it with Find().
UCLASS(ClassGroup = (Splatfall), meta = (BlueprintSpawnableComponent))
class SPLATFALL_API UTacticalTimeComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UTacticalTimeComponent();
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

	// The local player's component, or null if there isn't one yet.
	UFUNCTION(BlueprintPure, Category = "Splatfall|Time", meta = (WorldContext = "Context"))
	static UTacticalTimeComponent* Find(const UObject* Context);

	UFUNCTION(BlueprintCallable, Category = "Splatfall|Time")
	void SetPaused(bool bOn);
	UFUNCTION(BlueprintCallable, Category = "Splatfall|Time")
	void TogglePaused() { SetPaused(!bPaused); }
	UFUNCTION(BlueprintCallable, Category = "Splatfall|Time")
	void SetSlow(bool bOn);
	UFUNCTION(BlueprintCallable, Category = "Splatfall|Time")
	void ToggleSlow() { SetSlow(!bSlow); }
	// Freezes the action for a moment of real time. Overlapping calls keep the later end.
	UFUNCTION(BlueprintCallable, Category = "Splatfall|Time")
	void HitStop(float RealSeconds);

	UFUNCTION(BlueprintPure, Category = "Splatfall|Time")
	bool IsPaused() const { return bPaused; }
	UFUNCTION(BlueprintPure, Category = "Splatfall|Time")
	bool IsSlow() const { return bSlow; }
	UFUNCTION(BlueprintPure, Category = "Splatfall|Time")
	float TargetScale() const;

	UPROPERTY(BlueprintAssignable, Category = "Splatfall|Time")
	FTacticalTimeChanged OnTimeChanged;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Splatfall|Time", meta = (ClampMin = "0.0001", ClampMax = "0.1"))
	float PauseScale = .0001f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Splatfall|Time", meta = (ClampMin = "0.05", ClampMax = "1"))
	float SlowScale = .25f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Splatfall|Time", meta = (ClampMin = "0.01", ClampMax = "1"))
	float HitStopScale = .04f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Splatfall|Time")
	bool bShowDebug = false;

private:
	void Apply();

	bool bPaused = false;
	bool bSlow = false;
	double HitStopEnd = 0.0;
};
