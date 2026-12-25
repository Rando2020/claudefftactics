#pragma once

#include "CoreMinimal.h"
#include "Engine/GameInstance.h"
#include "Core/SFCore.h"
#include "SFGameInstance.generated.h"

// Survives the level reload between battles: which chapter we're on and the party's spell experience.
UCLASS()
class SPLATFALL_API USFGameInstance : public UGameInstance
{
	GENERATED_BODY()

public:
	int32 StageIndex = 0;
	bool bEnterCamp = false;
 bool bShowTitle = true;     // the title screen only comes up when a run starts
	sf::PartyXP PartyXp;        // what the party has learned so far
	sf::PartyGear Gear = sf::StartingGear(); // what everyone wears, and the bag
	sf::PartyXP PartyXpAtStart; // as it was when this chapter began, for a retry

	void ResetRun()
	{
		StageIndex = 0;
  bEnterCamp = false;
		bShowTitle = true;
		Gear = sf::StartingGear();
		PartyXp.clear();
		PartyXpAtStart.clear();
	}
};
