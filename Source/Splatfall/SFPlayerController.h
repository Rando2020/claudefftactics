#pragma once

#include "CoreMinimal.h"
#include "TacticalPlayerController.h"
#include "SFPlayerController.generated.h"

class ASFBattleManager;

// Mouse picks tiles; keyboard drives menus and the camera. Keys are polled so no input assets are needed.
UCLASS()
class SPLATFALL_API ASFPlayerController : public ATacticalPlayerController
{
	GENERATED_BODY()

public:
	ASFPlayerController();
	virtual void PlayerTick(float DeltaTime) override;

private:
	ASFBattleManager* Manager();
	TWeakObjectPtr<ASFBattleManager> CachedManager;
	FVector2D LastStatusMouse = FVector2D::ZeroVector; // a resting mouse leaves the status cursor alone
};
