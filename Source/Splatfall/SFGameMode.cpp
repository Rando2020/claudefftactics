#include "SFGameMode.h"

#include "EngineUtils.h"
#include "GameFramework/GameUserSettings.h"
#include "Engine/Engine.h"
#include "SFBattleManager.h"
#include "SFCameraPawn.h"
#include "SFHUD.h"
#include "SFPlayerController.h"

ASFGameMode::ASFGameMode()
{
	DefaultPawnClass = ASFCameraPawn::StaticClass();
	PlayerControllerClass = ASFPlayerController::StaticClass();
	HUDClass = ASFHUD::StaticClass();
}

void ASFGameMode::StartPlay()
{
	Super::StartPlay();
	UWorld* World = GetWorld();
	if (!World) return;
	bool bHasManager = false;
	for (TActorIterator<ASFBattleManager> It(World); It; ++It) bHasManager = true;
	if (!bHasManager)
	{
		FActorSpawnParameters P;
		P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		World->SpawnActor<ASFBattleManager>(ASFBattleManager::StaticClass(), FTransform::Identity, P);
	}
#if !WITH_EDITOR
	if (bEnableHDROutput && GEngine)
	{
		if (UGameUserSettings* S = GEngine->GetGameUserSettings())
		{
			if (S->SupportsHDRDisplayOutput())
			{
				S->EnableHDRDisplayOutput(true);
				S->ApplySettings(false);
			}
		}
	}
#endif
}
