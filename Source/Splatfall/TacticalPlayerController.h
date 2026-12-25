#pragma once

#include "CoreMinimal.h"
#include "GameFramework/PlayerController.h"
#include "InputCoreTypes.h"
#include "TacticalPlayerController.generated.h"

class UTacticalTimeComponent;

// What every tactical mode shares: a free cursor, the owner of game speed, and the pause, slow motion and camera keys.
// The battle and the aim arena build on it. Keys are polled so no input assets are needed.
UCLASS()
class SPLATFALL_API ATacticalPlayerController : public APlayerController
{
	GENERATED_BODY()

public:
	ATacticalPlayerController();
	virtual void BeginPlay() override;
	virtual void PlayerTick(float DeltaTime) override;

	// Pause, slow motion and hit stop
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Tactical")
	TObjectPtr<UTacticalTimeComponent> Time;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tactical")
	FKey PauseKey = EKeys::P;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tactical")
	FKey SlowKey = EKeys::T;
	// Off when a child class decides for itself when these keys count, as the battle does around its menus.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tactical")
	bool bPollSharedKeys = true;

protected:
	void ReadTimeKeys();
	void ReadCameraKeys();
};
