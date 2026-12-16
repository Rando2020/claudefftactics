#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "SFGameMode.generated.h"

UCLASS()
class SPLATFALL_API ASFGameMode : public AGameModeBase
{
	GENERATED_BODY()

public:
	ASFGameMode();
	virtual void StartPlay() override;

	// Turn on HDR output in packaged builds when the display supports it.
	UPROPERTY(EditAnywhere, Category = "Splatfall")
	bool bEnableHDROutput = true;
};
