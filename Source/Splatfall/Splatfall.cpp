#include "Splatfall.h"
#include "Misc/CoreDelegates.h"
#include "Modules/ModuleManager.h"
#include "SFSplatComponent.h"

DEFINE_LOG_CATEGORY(LogSplatfall);

class FSplatfallModule : public FDefaultGameModuleImpl
{
public:
	virtual void StartupModule() override
	{
		// Once the editor is up, build any material assets the game generates from code (the splat material).
		FCoreDelegates::GetOnPostEngineInit().AddLambda([]() { SFMaterials::EnsureAssets(); });
	}
};

IMPLEMENT_PRIMARY_GAME_MODULE(FSplatfallModule, Splatfall, "Splatfall");
