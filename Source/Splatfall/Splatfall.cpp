#include "Splatfall.h"
#include "Misc/CoreDelegates.h"
#include "Modules/ModuleManager.h"
#include "SFSplatComponent.h"

DEFINE_LOG_CATEGORY(LogSplatfall);

#if WITH_EDITOR
#include "NiagaraSystem.h"
#include "NiagaraEmitter.h"
#include "NiagaraEmitterHandle.h"
#include "NiagaraSpriteRendererProperties.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "UObject/SavePackage.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpressionCustom.h"
#include "Materials/MaterialExpressionTextureCoordinate.h"
#include "Materials/MaterialExpressionTime.h"
#include "Materials/MaterialExpressionParticleColor.h"
#include "Materials/MaterialExpressionComponentMask.h"

namespace SFElementAssets
{
static void Save(UObject* Asset)
{
	auto* Package = Asset->GetOutermost();
	FAssetRegistryModule::AssetCreated(Asset);
	Package->MarkPackageDirty();
	const FString File = FPackageName::LongPackageNameToFilename(Package->GetName(), FPackageName::GetAssetPackageExtension());
	FSavePackageArgs Args;
	Args.TopLevelFlags = RF_Public | RF_Standalone;
	if (!UPackage::SavePackage(Package, Asset, *File, Args))
	{ UE_LOG(LogSplatfall, Error, TEXT("Cannot save %s"), *File); }
	else UE_LOG(LogSplatfall, Log, TEXT("Generated %s"), *File);
}

template<class T> static T* Node(UMaterial* Mat)
{
	auto* Expr = NewObject<T>(Mat);
	Mat->GetExpressionCollection().AddExpression(Expr);
	return Expr;
}

static UMaterial* InkMaterial(const FString& Kind, const FString& Pattern)
{
	const FString Name = TEXT("M_SF_") + Kind;
	const FString Path = TEXT("/Game/Splatfall/VFX/") + Name;
	if (auto* Found = LoadObject<UMaterial>(nullptr, *(Path + TEXT(".") + Name), nullptr, LOAD_NoWarn | LOAD_Quiet)) return Found;
	auto* Pkg = CreatePackage(*Path);
	Pkg->FullyLoad();
	auto* Mat = NewObject<UMaterial>(Pkg, *Name, RF_Public | RF_Standalone);
	Mat->BlendMode = BLEND_Translucent;
	Mat->SetShadingModel(MSM_Unlit);
	Mat->TwoSided = true;
	Mat->SetMaterialUsage(MATUSAGE_NiagaraSprites);
	Mat->bEnableResponsiveAA = true;
	auto* Code = Node<UMaterialExpressionCustom>(Mat);
	Code->OutputType = CMOT_Float4;
	Code->Inputs.Reset();
	auto Input = [&](FName Pin, UMaterialExpression* Expr, int32 Index = 0)
	{
		FCustomInput Entry;
		Entry.InputName = Pin;
		Entry.Input.Connect(Index, Expr);
		Code->Inputs.Add(Entry);
	};
	Input(TEXT("st"), Node<UMaterialExpressionTextureCoordinate>(Mat));
	Input(TEXT("clockSec"), Node<UMaterialExpressionTime>(Mat));
	Input(TEXT("fadeAlpha"), Node<UMaterialExpressionParticleColor>(Mat), 4);
	Code->Code = TEXT("float2 p=st*2-1; float t=clockSec; float r=length(p); float a=saturate(1-r*r); float3 ink; ") + Pattern +
		TEXT(" return float4(ink,saturate(a*fadeAlpha));");
	auto Mask = [&](bool Alpha)
	{
		auto* Channel = Node<UMaterialExpressionComponentMask>(Mat);
		Channel->Input.Expression = Code;
		Channel->R = Channel->G = Channel->B = !Alpha;
		Channel->A = Alpha;
		return Channel;
	};
	Mat->GetEditorOnlyData()->EmissiveColor.Expression = Mask(false);
	Mat->GetEditorOnlyData()->Opacity.Expression = Mask(true);
	Mat->PostEditChange();
	Save(Mat);
	return Mat;
}

// Derive independent systems from installed engine emitters. Keep artist edits on subsequent launches.
static void Create(const FString& Kind, const FString& Source, const FString& Pattern)
{
	const FString Name = TEXT("NS_SF_") + Kind;
	const FString Path = TEXT("/Game/Splatfall/VFX/") + Name;
	if (FPackageName::DoesPackageExist(Path)) return;
	const FString TemplatePath = TEXT("/Niagara/DefaultAssets/Templates/Systems/") + Source + TEXT(".") + Source;
	auto* Original = LoadObject<UNiagaraSystem>(nullptr, *TemplatePath);
	if (!Original) { UE_LOG(LogSplatfall, Error, TEXT("Missing %s"), *TemplatePath); return; }
	auto* Mat = InkMaterial(Kind, Pattern);
	auto* Pkg = CreatePackage(*Path);
	Pkg->FullyLoad();
	auto* FX = DuplicateObject<UNiagaraSystem>(Original, Pkg, *Name);
	FX->SetFlags(RF_Public | RF_Standalone);
	int32 Bound = 0;
	for (const auto& Handle : FX->GetEmitterHandles())
		if (auto* Data = Handle.GetEmitterData())
			for (auto* Renderer : Data->GetRenderers())
				if (auto* Sprite = Cast<UNiagaraSpriteRendererProperties>(Renderer))
				{
					Sprite->Material = Mat;
					++Bound;
				}
	if (!Bound) { UE_LOG(LogSplatfall, Error, TEXT("No sprite renderer for %s"), *Name); return; }
	FX->PostEditChange();
	FX->RequestCompile(true);
	FX->WaitForCompilationComplete(false, false);
	Save(FX);
}

static void Generate()
{
	if (!GIsEditor || IsRunningCookCommandlet()) return;
	Create(TEXT("Flame"), TEXT("DirectionalBurst"), TEXT("float x=p.x+.18*sin(9*p.y+12*t); a*=saturate(1.5-3*abs(x)-.5*r); ink=lerp(float3(4,.23,.01),float3(7,4,.6),a*a);"));
	Create(TEXT("Smoke"), TEXT("RadialBurst"), TEXT("a*=a*(.22+.09*sin(7*p.x+3*t)*cos(8*p.y-4*t)); ink=float3(.19,.12,.14);"));
	Create(TEXT("Arc"), TEXT("RadialBurst"), TEXT("float d=abs(p.x+.15*sin(16*p.y+floor(t*18))+.13*sin(7*p.y-t)); a*=saturate(1.2-8*d); ink=float3(2,3,7);"));
	Create(TEXT("Rune"), TEXT("DirectionalBurst"), TEXT("float d=abs(abs(p.x)+abs(p.y)-.54-.12*sin(6*t)); a*=saturate(1.2-9*d); ink=float3(4,2.9,.85);"));
}
}
#endif

class FSplatfallModule : public FDefaultGameModuleImpl
{
public:
	virtual void StartupModule() override
	{
		// Once the editor is up, build any material assets the game generates from code (the splat material).
		FCoreDelegates::GetOnPostEngineInit().AddLambda([]() { SFMaterials::EnsureAssets();
#if WITH_EDITOR
			SFElementAssets::Generate();
#endif
		 });
	}
};

IMPLEMENT_PRIMARY_GAME_MODULE(FSplatfallModule, Splatfall, "Splatfall");
