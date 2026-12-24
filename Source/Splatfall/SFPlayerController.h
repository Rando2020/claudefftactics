#pragma once

#include "CoreMinimal.h"
#include "GameFramework/PlayerController.h"
#include "SFPlayerController.generated.h"

class ASFBattleManager;

// Mouse picks tiles; keyboard drives menus and the camera. Keys are polled so no input assets are needed.
UCLASS()
class SPLATFALL_API ASFPlayerController : public APlayerController
{
	GENERATED_BODY()

public:
	ASFPlayerController();
	virtual void BeginPlay() override;
	virtual void PlayerTick(float DeltaTime) override;

private:
	ASFBattleManager* Manager();
	TWeakObjectPtr<ASFBattleManager> CachedManager;
	bool bSlowMo = false;
	int32 LastStatusHit = -1; // the mouse only moves the status cursor when it reaches a new row
};
