#pragma once

#include "CoreMinimal.h"
#include "GameFramework/PlayerController.h"
#include "SFPlayerController.generated.h"

class ASFBattleManager;
class UTacticalTimeComponent;

// Mouse picks tiles; keyboard drives menus and the camera. Keys are polled so no input assets are needed.
UCLASS()
class SPLATFALL_API ASFPlayerController : public APlayerController
{
	GENERATED_BODY()

public:
	ASFPlayerController();
	virtual void BeginPlay() override;
	virtual void PlayerTick(float DeltaTime) override;

	// Pause, slow motion and hit stop
	UPROPERTY(VisibleAnywhere, Category = "Splatfall")
	TObjectPtr<UTacticalTimeComponent> Time;

private:
	ASFBattleManager* Manager();
	TWeakObjectPtr<ASFBattleManager> CachedManager;
	FVector2D LastStatusMouse = FVector2D::ZeroVector; // a resting mouse leaves the status cursor alone
};
