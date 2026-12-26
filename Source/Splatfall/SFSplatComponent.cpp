#include "SFSplatComponent.h"

#include "DynamicMeshBuilder.h"
#include "Engine/Engine.h"
#include "Engine/Font.h"
#include "Materials/Material.h"
#include "Materials/MaterialInterface.h"
#include "Materials/MaterialRelevance.h"
#include "Materials/MaterialRenderProxy.h"
#include "PrimitiveSceneProxy.h"
#include "RenderingThread.h"
#include "SceneInterface.h"
#include "SceneManagement.h"
#include "SceneView.h"
#include "Splatfall.h"
#include "UObject/StrongObjectPtr.h"

#if WITH_EDITOR
#include "AssetRegistry/AssetRegistryModule.h"
#include "Materials/MaterialExpressionAppendVector.h"
#include "Materials/MaterialExpressionParticleColor.h"
#include "Materials/MaterialExpressionCameraVectorWS.h"
#include "Materials/MaterialExpressionComponentMask.h"
#include "Materials/MaterialExpressionCustom.h"
#include "Materials/MaterialExpressionDivide.h"
#include "Materials/MaterialExpressionMultiply.h"
#include "Materials/MaterialExpressionScalarParameter.h"
#include "Materials/MaterialExpressionParticleColor.h"
#include "Materials/MaterialExpressionSceneTexture.h"
#include "Materials/MaterialExpressionScreenPosition.h"
#include "Materials/MaterialExpressionConstant.h"
#include "Materials/MaterialExpressionTextureCoordinate.h"
#include "Materials/MaterialExpressionTextureObjectParameter.h"
#include "Materials/MaterialExpressionTime.h"
#include "Materials/MaterialExpressionVectorParameter.h"
#include "Materials/MaterialExpressionVertexNormalWS.h"
#include "Materials/MaterialExpressionVertexColor.h"
#include "Materials/MaterialExpressionWorldPosition.h"
#include "Engine/Texture.h"
#include "Engine/FontFace.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "UObject/UnrealType.h"
#include "Misc/PackageName.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"
#endif

// ------------------------------------------------------------------ ramp
FLinearColor FSplatRamp::Sample(float U) const
{
	if (Num == 0) return FLinearColor::White;
	if (U <= T[0]) return C[0];
	for (int32 i = 1; i < Num; ++i)
	{
		if (U <= T[i])
		{
			const float K = (U - T[i - 1]) / FMath::Max(T[i] - T[i - 1], 1e-5f);
			return FMath::Lerp(C[i - 1], C[i], K);
		}
	}
	return C[Num - 1];
}

// ------------------------------------------------------------------ scene proxy
class FSFSplatSceneProxy final : public FPrimitiveSceneProxy
{
public:
	FSFSplatSceneProxy(const USFSplatComponent* InComponent)
		: FPrimitiveSceneProxy(InComponent)
		, Material(InComponent->SplatMaterial)
	{
		bWillEverBeLit = false;
		bVerifyUsedMaterials = false;
		if (Material) MaterialRelevance = Material->GetRelevance_Concurrent(GetScene().GetShaderPlatform());
	}

	virtual SIZE_T GetTypeHash() const override
	{
		static size_t UniquePointer;
		return reinterpret_cast<size_t>(&UniquePointer);
	}

	virtual uint32 GetMemoryFootprint() const override { return sizeof(*this) + GetAllocatedSize(); }
	uint32 GetAllocatedSize() const { return FPrimitiveSceneProxy::GetAllocatedSize() + Draw.GetAllocatedSize(); }

	void SetDraw_RenderThread(TArray<FSplatDraw>&& In) { Draw = MoveTemp(In); }

	virtual FPrimitiveViewRelevance GetViewRelevance(const FSceneView* View) const override
	{
		FPrimitiveViewRelevance R;
		R.bDrawRelevance = IsShown(View);
		R.bShadowRelevance = false;
		R.bDynamicRelevance = true;
		R.bStaticRelevance = false;
		R.bRenderInMainPass = ShouldRenderInMainPass();
		R.bRenderCustomDepth = false;
		MaterialRelevance.SetPrimitiveViewRelevance(R);
		R.bVelocityRelevance = false;
		return R;
	}

	virtual void GetDynamicMeshElements(const TArray<const FSceneView*>& Views, const FSceneViewFamily& ViewFamily, uint32 VisibilityMap, FMeshElementCollector& Collector) const override
	{
		if (!Material || Draw.Num() == 0) return;
		const FMaterialRenderProxy* MatProxy = Material->GetRenderProxy();
		if (!MatProxy) return;

		TArray<float> Depth;
		TArray<int32> Order;
		for (int32 ViewIndex = 0; ViewIndex < Views.Num(); ++ViewIndex)
		{
			if (!(VisibilityMap & (1 << ViewIndex))) continue;
			const FSceneView* View = Views[ViewIndex];
			const FVector3f Eye(View->ViewMatrices.GetViewOrigin());
			const FVector3f Fwd(View->GetViewDirection());
			const FVector3f Right(View->GetViewRight());
			const FVector3f Up(View->GetViewUp());

			// back to front, so alpha blending composites like the web build's counting sort
			const int32 N = Draw.Num();
			Depth.SetNumUninitialized(N);
			Order.SetNumUninitialized(N);
			for (int32 i = 0; i < N; ++i)
			{
				Depth[i] = FVector3f::DotProduct(Draw[i].P - Eye, Fwd);
				Order[i] = i;
			}
			Order.Sort([&Depth](int32 L, int32 R) { return Depth[L] > Depth[R]; });

			FDynamicMeshBuilder MB(View->GetFeatureLevel(), 3);
			MB.ReserveVertices(N * 4);
			MB.ReserveTriangles(N * 2);
			const FVector3f TangentZ = -Fwd;
			for (int32 j = 0; j < N; ++j)
			{
				const FSplatDraw& S = Draw[Order[j]];
				if (Depth[Order[j]] < 1.f) continue; // behind or inside the camera

				// project the 3D covariance (a^2 I + (b^2 - a^2) u u^T) onto the camera plane
				const float Ur = FVector3f::DotProduct(S.U, Right);
				const float Uu = FVector3f::DotProduct(S.U, Up);
				const float A2 = S.SigA * S.SigA;
				const float K = S.SigB * S.SigB - A2;
				const float InPlane = Ur * Ur + Uu * Uu;
				const float Floor = Depth[Order[j]] * .0011f; // keep tiny splats at least ~a pixel wide
				const float Major = FMath::Max(FMath::Sqrt(FMath::Max(A2 + K * InPlane, 0.f)), Floor) * 3.f;
				const float Minor = FMath::Max(S.SigA, Floor) * 3.f;
				FVector3f Dir = FVector3f(1.f, 0.f, 0.f);
				if (InPlane > 1e-6f && FMath::Abs(K) > 1e-6f)
				{
					const float Inv = FMath::InvSqrt(InPlane);
					Dir = FVector3f(Ur * Inv, Uu * Inv, 0.f);
				}
				const FVector3f Ax = (Right * Dir.X + Up * Dir.Y) * Major;
				const FVector3f Ay = (Right * -Dir.Y + Up * Dir.X) * Minor;

				const FVector2f C0(S.C.R, S.C.G), C1(S.C.B, S.C.A);
				// Spell fragments share the simulation and sort pass, but use a raised
				// four-face kite instead of the Gaussian billboard. UV.x >= 2 selects it.
				if (S.bFacet)
				{
					const FVector3f A = Ax*.59f, B = Ay*.37f;
					const FVector3f Points[] = {S.P-A,S.P-B,S.P+A,S.P+B,S.P+TangentZ*Minor*.24f};
					const FVector2f UVs[] = {{2.f,.5f},{2.5f,0.f},{3.f,.5f},{2.5f,1.f},{2.56f,.43f}};
					const float Shade[] = {.57f,.85f,1.1f,.65f,1.48f};
					int32 First = 0;
					for (int32 Kt=0; Kt<5; ++Kt)
					{
						FDynamicMeshVertex Vertex(Points[Kt],Right,TangentZ,UVs[Kt],FColor::White);
						Vertex.TextureCoordinate[1] = C0*Shade[Kt];
						Vertex.TextureCoordinate[2] = FVector2f(C1.X*Shade[Kt],C1.Y);
						const int32 Slot = MB.AddVertex(Vertex);
						if (!Kt) First = Slot;
					}
					for (int32 Face=0; Face<4; ++Face)
						MB.AddTriangle(First+Face,First+(Face+1)%4,First+4);
					continue;
				}
				const FVector2f Corner[4] = {FVector2f(0.f, 0.f), FVector2f(1.f, 0.f), FVector2f(1.f, 1.f), FVector2f(0.f, 1.f)};
				const FVector3f Pos[4] = {S.P - Ax - Ay, S.P + Ax - Ay, S.P + Ax + Ay, S.P - Ax + Ay};
				int32 Base = 0;
				for (int32 c = 0; c < 4; ++c)
				{
					FDynamicMeshVertex Vtx(Pos[c], Right, TangentZ, Corner[c], FColor::White);
					Vtx.TextureCoordinate[1] = C0;
					Vtx.TextureCoordinate[2] = C1;
					const int32 Id = MB.AddVertex(Vtx);
					if (c == 0) Base = Id;
				}
				MB.AddTriangle(Base, Base + 1, Base + 2);
				MB.AddTriangle(Base, Base + 2, Base + 3);
			}
			MB.GetMesh(FMatrix::Identity, MatProxy, SDPG_World, true, false, ViewIndex, Collector);
		}
	}

private:
	UMaterialInterface* Material = nullptr;
	FMaterialRelevance MaterialRelevance;
	TArray<FSplatDraw> Draw;
};

// ------------------------------------------------------------------ component
USFSplatComponent::USFSplatComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.TickGroup = TG_PostUpdateWork;
	SetCollisionEnabled(ECollisionEnabled::NoCollision);
	CastShadow = false;
	bReceivesDecals = false;
	SetGenerateOverlapEvents(false);
}

void USFSplatComponent::Add(const FSplat& S)
{
	if (Parts.Num() >= MaxSplats) return;
	FSplat& N = Parts.Add_GetRef(S);
	if (N.R1 < 0.f) N.R1 = N.R0;
}

FBoxSphereBounds USFSplatComponent::CalcBounds(const FTransform& LocalToWorld) const
{
	// spells can go anywhere on the board; never cull
	return FBoxSphereBounds(FBox(FVector(-100000.f), FVector(100000.f)));
}

void USFSplatComponent::GetUsedMaterials(TArray<UMaterialInterface*>& OutMaterials, bool bGetDebugMaterials) const
{
	if (SplatMaterial) OutMaterials.Add(SplatMaterial);
}

FPrimitiveSceneProxy* USFSplatComponent::CreateSceneProxy()
{
	if (!SplatMaterial) SplatMaterial = SFMaterials::Splat();
	return SplatMaterial ? new FSFSplatSceneProxy(this) : nullptr;
}

void USFSplatComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	Simulate(FMath::Min(DeltaTime, 1.f / 20.f));
	PushToRenderer();
}

void USFSplatComponent::Simulate(float Dt)
{
	SimTime += Dt;
	for (int32 i = Parts.Num() - 1; i >= 0; --i)
	{
		FSplat& S = Parts[i];
		S.Age += Dt;
		if (S.Age > S.Life)
		{
			Parts.RemoveAtSwap(i);
			continue;
		}
		if (S.Age < 0.f) continue;
		S.V += S.G * Dt;
		if (S.Drag > 0.f) S.V *= FMath::Exp(-S.Drag * Dt);
		S.P += S.V * Dt;
		switch (S.Fn)
		{
		case ESplatFn::Orbit:
			S.F[0] += S.F[2] * Dt;
			S.P.X = S.Q.X + FMath::Cos(S.F[0]) * S.F[1];
			S.P.Y = S.Q.Y + FMath::Sin(S.F[0]) * S.F[1];
			break;
		case ESplatFn::ChargeSpiral:
			S.F[0] += S.F[2] * Dt;
			S.F[1] *= FMath::Exp(-2.8f * Dt);
			S.P.X = S.Q.X + FMath::Cos(S.F[0]) * S.F[1];
			S.P.Y = S.Q.Y + FMath::Sin(S.F[0]) * S.F[1];
			S.P.Z += (S.F[3] - S.P.Z) * (1.f - FMath::Exp(-2.5f * Dt));
			break;
		case ESplatFn::Grow:
			S.Rs = FMath::Min(1.f, S.Age / FMath::Max(S.F[0], 1e-3f));
			break;
		case ESplatFn::Sway:
			S.P.X += FMath::Sin(SimTime * S.F[1] + S.F[0]) * Dt * S.F[2];
			break;
		case ESplatFn::Vortex:
		{
			const float K = S.Age / S.Life;
			const float Rr = S.F[1] * (1.f - K * .8f);
			S.F[0] += Dt * (3.f + 6.f / FMath::Max(Rr, .15f));
			const float Cc = FMath::Cos(S.F[0]) * Rr, Ss = FMath::Sin(S.F[0]) * Rr;
			S.P = S.Q + FVector3f(S.F[2], S.F[3], S.F[4]) * Cc + FVector3f(S.F[5], S.F[6], S.F[7]) * Ss;
			break;
		}
		case ESplatFn::Converge:
		{
			const float K = FMath::Square(S.Age / S.Life);
			S.P = FMath::Lerp(FVector3f(S.F[0], S.F[1], S.F[2]), S.Q, K);
			break;
		}
		case ESplatFn::ConvergeEase:
		{
			const float K = FMath::Min(1.f, S.Age / .85f);
			const float E = 1.f - FMath::Pow(1.f - K, 3.f);
			S.P = FMath::Lerp(FVector3f(S.F[0], S.F[1], S.F[2]), S.Q, E);
			break;
		}
		case ESplatFn::HealSpiral:
			S.F[0] += S.F[2] * Dt;
			S.F[1] *= FMath::Exp(-.6f * Dt);
			S.P = FVector3f(S.Q.X + FMath::Cos(S.F[0]) * S.F[1], S.Q.Y + FMath::Sin(S.F[0]) * S.F[1], S.Q.Z + S.Age * S.F[3]);
			break;
		case ESplatFn::LevelSpiral:
			S.F[0] += Dt * 7.f;
			S.P = FVector3f(S.Q.X + FMath::Cos(S.F[0]) * S.F[1], S.Q.Y + FMath::Sin(S.F[0]) * S.F[1], S.Q.Z + S.Age * 1.7f);
			break;
		case ESplatFn::Drift:
			S.V.X += FMath::Sin(SimTime * 4.f + S.F[0]) * Dt * .6f;
			break;
		default:
			break;
		}
	}
}

void USFSplatComponent::PushToRenderer()
{
	TArray<FSplatDraw> Out;
	Out.Reserve(Parts.Num());
	for (const FSplat& S : Parts)
	{
		if (S.Age < 0.f) continue;
		const float U = S.Life > 0.f ? FMath::Min(1.f, S.Age / S.Life) : 0.f;
		float Env = 1.f;
		if (U < S.Fin) Env = U / FMath::Max(S.Fin, 1e-4f);
		else if (S.Fout < 1.f && U > S.Fout) Env = FMath::Max(0.f, 1.f - (U - S.Fout) / (1.f - S.Fout));
		float Alpha = S.A * Env;
		if (S.Flick > 0.f) Alpha *= 1.f - S.Flick * FMath::FRand();
		if (Alpha < .004f) continue;

		const float E = 1.f - (1.f - U) * (1.f - U);
		const float R = FMath::Max(.002f, (S.R0 + (S.R1 - S.R0) * E) * S.Rs);
		FVector3f Axis(0.f, 0.f, 1.f);
		float B = R;
		if (S.Len != 1.f)
		{
			if (S.Axis == 1)
			{
				const float Sp = S.V.Size();
				if (Sp > 1e-4f) { Axis = S.V / Sp; B = R * S.Len; }
			}
			else if (S.Axis == 2) { Axis = S.U; B = R * S.Len; }
		}
		FLinearColor C = S.Ramp ? S.Ramp->Sample(U) : S.Col;
		C.A = Alpha;
		Out.Add({S.P * 100.f, Axis, R * 100.f, B * 100.f, C, S.bFacet});
	}
	if (FSFSplatSceneProxy* Proxy = static_cast<FSFSplatSceneProxy*>(SceneProxy))
	{
		ENQUEUE_RENDER_COMMAND(SFSplatDraw)([Proxy, Data = MoveTemp(Out)](FRHICommandListImmediate&) mutable { Proxy->SetDraw_RenderThread(MoveTemp(Data)); });
	}
}

// ------------------------------------------------------------------ material, built in code so the project needs no hand-made assets
namespace SFMaterials
{
static const TCHAR* SplatPackage = TEXT("/Game/Splatfall/Materials/M_SpellFacet1");
static const TCHAR* SplatObject = TEXT("/Game/Splatfall/Materials/M_SpellFacet1.M_SpellFacet1");
static TWeakObjectPtr<UMaterialInterface> Cached;
static const TCHAR* TilePackage = TEXT("/Game/Splatfall/Materials/M_PaintedTile6");
static const TCHAR* TileObject = TEXT("/Game/Splatfall/Materials/M_PaintedTile6.M_PaintedTile6");
static TWeakObjectPtr<UMaterialInterface> CachedTile;
static const TCHAR* GlowPackage = TEXT("/Game/Splatfall/Materials/M_TileHighlight2");
static const TCHAR* GlowObject = TEXT("/Game/Splatfall/Materials/M_TileHighlight2.M_TileHighlight2");
static TWeakObjectPtr<UMaterialInterface> CachedGlow;
static const TCHAR* AimRingPackage = TEXT("/Game/Splatfall/Materials/M_AoETargetRing");
static const TCHAR* AimRingObject = TEXT("/Game/Splatfall/Materials/M_AoETargetRing.M_AoETargetRing");
static const TCHAR* FieldPackage = TEXT("/Game/Splatfall/Materials/M_TileField7");
static const TCHAR* FieldObject = TEXT("/Game/Splatfall/Materials/M_TileField7.M_TileField7");
static TWeakObjectPtr<UMaterialInterface> CachedField;
static const TCHAR* PuppetPackage = TEXT("/Game/Splatfall/Materials/M_Puppet3");
static const TCHAR* PuppetObject = TEXT("/Game/Splatfall/Materials/M_Puppet3.M_Puppet3");
static TWeakObjectPtr<UMaterialInterface> CachedPuppet;
static const TCHAR* RingPackage = TEXT("/Game/Splatfall/Materials/M_UnitRing1");
static const TCHAR* RingObject = TEXT("/Game/Splatfall/Materials/M_UnitRing1.M_UnitRing1");
static TWeakObjectPtr<UMaterialInterface> CachedRing;
static const TCHAR* RunePackage = TEXT("/Game/Splatfall/Materials/M_VFX_CastRune1");
static const TCHAR* RuneObject = TEXT("/Game/Splatfall/Materials/M_VFX_CastRune1.M_VFX_CastRune1");
static TWeakObjectPtr<UMaterialInterface> CachedRune;
static const TCHAR* PixelPackage = TEXT("/Game/Splatfall/Materials/PP_InkScenery2");
static const TCHAR* PixelObject = TEXT("/Game/Splatfall/Materials/PP_InkScenery2.PP_InkScenery2");
static TWeakObjectPtr<UMaterialInterface> CachedPixel;
static const TCHAR* FacePackage = TEXT("/Game/Splatfall/UI/FF_Marcellus");
static const TCHAR* FontPackage = TEXT("/Game/Splatfall/UI/F_Marcellus");
static const TCHAR* FontObject = TEXT("/Game/Splatfall/UI/F_Marcellus.F_Marcellus");
static TStrongObjectPtr<UFont> CachedFont;
static bool bFontLooked = false;

#if WITH_EDITOR
// Toon Gaussian: the smooth falloff is cut into flat cel bands, a hot core and an ink rim (same as the web shader).
static const TCHAR* SplatHLSL = TEXT(R"HLSL(
if (UV.x > 1.5)
{
	float2 localUV = UV - float2(2,0);
	float2 p = localUV*2.0-1.0;
	float edge = abs(p.x)+abs(p.y);
	float aa = clamp(fwidth(edge),.012,.35);
	float3 grain = Texture2DSample(FlowMap,FlowMapSampler,localUV.yx*float2(.067,.14)).rgb;
	float hot = step(C.b,C.r);
	float split = smoothstep(.0,.075,abs(p.y+.22*p.x));
	float cut = lerp(grain.g,grain.r,hot);
	float glint = (1.0-split)*.55+smoothstep(.4,.78,cut)*.5;
	float3 tint = C.rgb*(.85+.24*cut) + min(C.rgb,1.4)*glint;
	return float4(tint,C.a*(1.0-smoothstep(1.0-aa,1.0,edge)));
}
float2 v = (UV * 2.0 - 1.0) * 3.0;
float r2 = dot(v, v);
float3 col = C.rgb;
float alpha = C.a * exp(-0.5 * r2);
if (Toon > 0.5)
{
	float r = sqrt(r2);
	float aa = max(fwidth(r), 0.02);
	float lum = dot(col, float3(0.3, 0.59, 0.11));
	float core = (1.0 - smoothstep(0.6 - aa, 0.6 + aa, r)) * smoothstep(1.4, 3.2, lum);
	float body = 1.0 - smoothstep(1.55 - aa, 1.55 + aa, r);
	float edge = (1.0 - smoothstep(1.8 - aa, 1.8 + aa, r)) - body;
	float3 hot = lerp(col, lum.xxx + col * 0.35, 0.55) * 1.2;
	float3 ink = col / (1.0 + lum) * 0.45;
	float3 fillc = lerp(col, hot, core);
	float cov = body + edge;
	alpha = C.a * (body + edge * 0.6);
	col = (fillc * body + ink * edge) / max(cov, 1e-4);
}
alpha *= step(r2, 9.0);
return float4(col, alpha);
)HLSL");

template <class T>
static T* AddExpr(UMaterial* M)
{
	T* E = NewObject<T>(M);
	E->Material = M;
	M->GetExpressionCollection().AddExpression(E);
	return E;
}

static UMaterial* BuildSplat(UObject* Outer, FName Name, EObjectFlags Flags)
{
	UMaterial* M = NewObject<UMaterial>(Outer, Name, Flags);
	M->MaterialDomain = MD_Surface;
	M->BlendMode = BLEND_Translucent;
	M->SetShadingModel(MSM_Unlit);
	M->TwoSided = 1;
	M->bEnableResponsiveAA = 1;

	auto* UV0 = AddExpr<UMaterialExpressionTextureCoordinate>(M);
	UV0->CoordinateIndex = 0;
	auto* UV1 = AddExpr<UMaterialExpressionTextureCoordinate>(M);
	UV1->CoordinateIndex = 1;
	auto* UV2 = AddExpr<UMaterialExpressionTextureCoordinate>(M);
	UV2->CoordinateIndex = 2;
	auto* Col = AddExpr<UMaterialExpressionAppendVector>(M);
	Col->A.Expression = UV1;
	Col->B.Expression = UV2;
	auto* Toon = AddExpr<UMaterialExpressionScalarParameter>(M);
	Toon->ParameterName = TEXT("Toon");
	Toon->DefaultValue = 1.f;
	auto* Gain = AddExpr<UMaterialExpressionScalarParameter>(M);
	Gain->ParameterName = TEXT("Gain");
	Gain->DefaultValue = 1.f;

	auto* Cu = AddExpr<UMaterialExpressionCustom>(M);
	Cu->Description = TEXT("ToonGaussianSplat");
	Cu->OutputType = CMOT_Float4;
	Cu->Code = SplatHLSL;
	Cu->Inputs.Reset();
	FCustomInput InUV;
	InUV.InputName = TEXT("UV");
	InUV.Input.Expression = UV0;
	FCustomInput InC;
	InC.InputName = TEXT("C");
	InC.Input.Expression = Col;
	FCustomInput InToon;
	InToon.InputName = TEXT("Toon");
	InToon.Input.Expression = Toon;
	Cu->Inputs.Add(InUV);
	Cu->Inputs.Add(InC);
	Cu->Inputs.Add(InToon);
	auto* Flow = AddExpr<UMaterialExpressionTextureObjectParameter>(M);
	Flow->ParameterName = TEXT("FlowMap");
	Flow->Texture = LoadObject<UTexture>(nullptr,TEXT("/Engine/EngineResources/WhiteSquareTexture.WhiteSquareTexture"));
	FCustomInput FlowInput;
	FlowInput.InputName = TEXT("FlowMap");
	FlowInput.Input.Expression = Flow;
	Cu->Inputs.Add(FlowInput);

	auto* Rgb = AddExpr<UMaterialExpressionComponentMask>(M);
	Rgb->Input.Expression = Cu;
	Rgb->R = 1;
	Rgb->G = 1;
	Rgb->B = 1;
	Rgb->A = 0;
	auto* Alp = AddExpr<UMaterialExpressionComponentMask>(M);
	Alp->Input.Expression = Cu;
	Alp->R = 0;
	Alp->G = 0;
	Alp->B = 0;
	Alp->A = 1;

	auto* Mul = AddExpr<UMaterialExpressionMultiply>(M);
	Mul->A.Expression = Rgb;
	Mul->B.Expression = Gain;
	UMaterialExpression* Emissive = Mul;
	// divide by the eye adaptation so a colour of 1 reads as display white whatever the scene exposure is
	if (UClass* EyeClass = FindObject<UClass>(nullptr, TEXT("/Script/Engine.MaterialExpressionEyeAdaptation")))
	{
		UMaterialExpression* Eye = NewObject<UMaterialExpression>(M, EyeClass);
		Eye->Material = M;
		M->GetExpressionCollection().AddExpression(Eye);
		auto* Div = AddExpr<UMaterialExpressionDivide>(M);
		Div->A.Expression = Mul;
		Div->B.Expression = Eye;
		Emissive = Div;
	}
	UMaterialEditorOnlyData* ED = M->GetEditorOnlyData();
	ED->EmissiveColor.Expression = Emissive;
	ED->Opacity.Expression = Alp;
	M->PreEditChange(nullptr);
	M->PostEditChange();
	return M;
}


// Painted tiles in the style of the Final Fantasy Tactics remaster: olive moss tops with worn flagstone patches,
// cobblestone cliff walls with dark mortar and moss creeping over the lip. Everything is procedural.
static const TCHAR* TileHLSL = TEXT(R"HLSL(
struct FP
{
	float h21(float2 p) { p = frac(p * float2(123.34, 456.21)); p += dot(p, p + 45.32); return frac(p.x * p.y); }
	float2 h22(float2 p) { float3 a = frac(p.xyx * float3(123.34, 234.34, 345.65)); a += dot(a, a + 34.45); return frac(float2(a.x * a.y, a.y * a.z)); }
	float vn(float2 p)
	{
		float2 i = floor(p);
		float2 f = frac(p);
		f = f * f * (3.0 - 2.0 * f);
		float a = h21(i), b = h21(i + float2(1, 0)), c = h21(i + float2(0, 1)), d = h21(i + float2(1, 1));
		return lerp(lerp(a, b, f.x), lerp(c, d, f.x), f.y);
	}
	float fbm(float2 p) { return vn(p) * 0.55 + vn(p * 2.07 + 17.1) * 0.3 + vn(p * 4.13 + 3.7) * 0.15; }
	// x: distance to the nearest stone centre, y: gap to the next one (small at the mortar), z: the stone's random id
	float3 vor(float2 p)
	{
		float2 i = floor(p);
		float2 f = frac(p);
		float d1 = 8.0, d2 = 8.0, id = 0.0;
		[unroll] for (int y = -1; y <= 1; y++)
		[unroll] for (int x = -1; x <= 1; x++)
		{
			float2 g = float2(x, y);
			float2 o = h22(i + g) * 0.7 + 0.15;
			float2 r = g + o - f;
			float d = dot(r, r);
			if (d < d1) { d2 = d1; d1 = d; id = h21(i + g + 7.3); }
			else if (d < d2) d2 = d;
		}
		return float3(sqrt(d1), sqrt(d2) - sqrt(d1), id);
	}
};
FP P;
float3 w = WP / 100.0;
float up = N.z;
float depth = TopZ - w.z;
float4 faces = floor(frac(abs(OutletMask) / float4(2,4,8,16))*2.0);
float flowTime = OutletMask < 0.0 ? 0.0 : Time;
float3 col;
if (up > 0.5)
{
	float2 uv = w.xy;
	float2 tileUV = (uv + 0.5) * TopScale;
	float3 painted = Texture2DSample(TopTex, TopTexSampler, tileUV).rgb;
	if (Water > 0.5)
	{
		float ripple = P.vn(float2(uv.x * 2.5 + Time * 0.25, uv.y * 7.0 - Time * 0.6)) * 0.6 + P.vn(uv * 5.0 - Time * 0.3) * 0.4;
		col = lerp(TopDark.rgb, TopLight.rgb, smoothstep(0.35, 0.8, ripple));
		col = lerp(col, painted * (0.72 + ripple * 0.58), TopTexMix * 0.68);
		if (OutletMask > 0.5)
		{
			float4 dist = HalfBoard + float4(uv.x,-uv.x,uv.y,-uv.y) + (1.0-faces)*10.0;
			float lipDist = min(min(dist.x,dist.y),min(dist.z,dist.w));
			float froth = P.vn(uv*16.0 + float2(0.4,-0.7)*Time);
			float curl = 1.0-smoothstep(0.015,0.05+0.15*froth,lipDist);
			col = lerp(col,float3(.73,.96,1.0),curl*(.42+.5*froth));
		}
		float caustic = abs(P.vn(uv * 3.5 + Time * 0.17) - 0.51);
		col += float3(0.045, 0.095, 0.085) * (1.0 - smoothstep(0.0, 0.038, caustic));
		col += smoothstep(0.82, 0.9, P.vn(float2(uv.x * 6.0 - Time * 0.4, uv.y * 14.0 + Time * 0.9))) * 0.25;
	}
	else
	{
		// moss: big soft light and shade patches, then fine brush strokes
		float2 s = float2(uv.x * 0.8 + uv.y * 0.6, -uv.x * 0.6 + uv.y * 0.8);
		float strokes = P.vn(float2(s.x * 3.0, s.y * 14.0));
		float patch = P.fbm(uv * 1.3);
		col = lerp(TopDark.rgb, TopLight.rgb, smoothstep(0.3, 0.75, patch * 0.7 + strokes * 0.3));
		// worn flagstones showing through the moss (more of them on rocky ground)
		float3 v = P.vor(uv * 2.2);
		float bare = smoothstep(0.68 - AccentAmt * 0.3, 0.74 - AccentAmt * 0.3, P.fbm(uv * 0.9 + 31.0));
		float stone = bare * smoothstep(0.03, 0.08, v.y);
		float3 slab = Accent.rgb * lerp(0.78, 1.05, v.z) * lerp(1.06, 0.88, saturate(v.x * 1.4));
		col = lerp(col, slab, stone);
		col = lerp(col, col * 0.62, bare * (1.0 - smoothstep(0.0, 0.05, v.y)));
		col = lerp(col, painted, TopTexMix);
		// a faint grid so tiles still read one by one
		float2 c = frac(uv);
		float e = min(min(c.x, 1.0 - c.x), min(c.y, 1.0 - c.y));
		col *= lerp(1.0 - 0.14 * Rims, 1.0, smoothstep(0.0, 0.015, e));
		col *= lerp(1.0 + 0.08 * Rims, 1.0, smoothstep(0.0, 0.06, e));
	}
}
else
{
	// Only outward-facing water walls become cascades. Keep the coordinate
	// continuous along the bank, including the seams between adjacent tiles.
	float4 facing = saturate(float4(-N.x,N.x,-N.y,N.y));
	if (Water > 0.5 && dot(faces,facing) > 0.5 && up > -0.5)
	{
		float bank = abs(N.x) > .5 ? w.y : w.x;
		float fall = sqrt(max(0.0,depth)+.04);
		float phase = fall - flowTime*1.62;
		float channel = bank + .042*P.vn(float2(bank*4.0,fall*2.1-flowTime));
		float veil = P.vn(float2(channel*6.0,phase*2.3));
		float silk = P.vn(float2(channel*31.0,phase*4.3));
		float spray = P.vn(float2(channel*65.0,phase*16.0));
		float3 river = lerp(float3(.027,.13,.19),float3(.22,.58,.64),veil);
		float streak = smoothstep(.46,.85,silk*.64+veil*.36);
		float white = saturate(streak*.78 + smoothstep(.70,.94,spray)*.37 +
			(1.0-smoothstep(.0,.28,depth))*(.45+.45*spray) + smoothstep(5.65,7.0,depth)*.37);
		float3 cascade = lerp(river,float3(.76,.96,1.0),white);
		if (OutletMask < 0.0) cascade = lerp(cascade,float3(.52,.77,.95),.55);
		return cascade * lerp(1.0,.62,smoothstep(1.0,6.8,depth));
	}
	// cliff wall: courses of rounded cobbles with dark mortar, darker toward the bottom
	float along = dot(w.xy, float2(-N.y, N.x));
	float3 v = P.vor(float2(along * 2.4, depth * 3.3));
	float mortar = 1.0 - smoothstep(0.03, 0.11, v.y);
	float3 stoneCol = lerp(SideDark.rgb, Side.rgb, 0.4 + 0.6 * v.z);
	stoneCol *= lerp(1.08, 0.8, saturate(v.x * 1.5));
	stoneCol *= 0.9 + 0.2 * P.vn(float2(along * 9.0, depth * 9.0));
	col = lerp(stoneCol, SideDark.rgb * 0.45, mortar);
	float2 wallUV = float2(along + 0.5, depth * 2.0) * SideScale;
	if (SideTexMix > 0.0) col = lerp(col, Texture2DSample(SideTex, SideTexSampler, wallUV).rgb, SideTexMix);
	col *= lerp(1.0, 0.42, saturate((depth - 0.2) / 3.0));
	if (Water > 0.5) col = lerp(col, TopDark.rgb * 0.6, 0.5);
	// moss spilling over the lip in uneven tongues
	float lip = 0.05 + 0.22 * P.fbm(float2(along * 3.0, 3.0)) * (1.0 - Water);
	float lipMask = 1.0 - smoothstep(lip - 0.02, lip + 0.02, depth);
	float3 lipCol = lerp(TopDark.rgb, TopLight.rgb, 0.35 + 0.3 * P.vn(float2(along * 12.0, depth * 12.0)));
	col = lerp(col, lipCol * lerp(1.0, 0.7, saturate(depth / max(lip, 0.01))), lipMask);
}
return col;
)HLSL");

static UMaterialExpression* AddExprOfClass(UMaterial* M, const TCHAR* ClassPath)
{
	UClass* C = FindObject<UClass>(nullptr, ClassPath);
	if (!C) return nullptr;
	UMaterialExpression* E = NewObject<UMaterialExpression>(M, C);
	E->Material = M;
	M->GetExpressionCollection().AddExpression(E);
	return E;
}

static UMaterial* BuildPaintedTile(UObject* Outer, FName Name, EObjectFlags Flags)
{
	UMaterial* M = NewObject<UMaterial>(Outer, Name, Flags);
	M->MaterialDomain = MD_Surface;
	M->BlendMode = BLEND_Opaque;
	M->SetShadingModel(MSM_DefaultLit);
	// Set before shader compilation, including standalone -game without GIsEditor.
	M->SetUsageByFlag(MATUSAGE_InstancedStaticMeshes, true);

	auto* Cu = AddExpr<UMaterialExpressionCustom>(M);
	Cu->Description = TEXT("PaintedTile");
	Cu->OutputType = CMOT_Float3;
	Cu->Code = TileHLSL;
	Cu->Inputs.Reset();
	auto AddIn = [Cu](const TCHAR* InName, UMaterialExpression* E) {
		FCustomInput In;
		In.InputName = InName;
		In.Input.Expression = E;
		Cu->Inputs.Add(In);
	};
	auto Vec = [M](const TCHAR* InName, const FLinearColor& Def) {
		auto* V = AddExpr<UMaterialExpressionVectorParameter>(M);
		V->ParameterName = InName;
		V->DefaultValue = Def;
		return V;
	};
	auto Scalar = [M](const TCHAR* InName, float Def) {
		auto* V = AddExpr<UMaterialExpressionScalarParameter>(M);
		V->ParameterName = InName;
		V->DefaultValue = Def;
		return V;
	};
	UTexture* White = LoadObject<UTexture>(nullptr, TEXT("/Engine/EngineResources/WhiteSquareTexture.WhiteSquareTexture"));
	auto TexObj = [M, White](const TCHAR* InName) {
		auto* T = AddExpr<UMaterialExpressionTextureObjectParameter>(M);
		T->ParameterName = InName;
		T->Texture = White;
		return T;
	};

	AddIn(TEXT("WP"), AddExpr<UMaterialExpressionWorldPosition>(M));
	AddIn(TEXT("N"), AddExpr<UMaterialExpressionVertexNormalWS>(M));
	// tile top height (metres) comes per instance, so sides know where their grass lip starts
	UMaterialExpression* TopZ = AddExprOfClass(M, TEXT("/Script/Engine.MaterialExpressionPerInstanceCustomData"));
	if (TopZ)
	{
		if (FNumericProperty* Prop = CastField<FNumericProperty>(TopZ->GetClass()->FindPropertyByName(TEXT("DataIndex"))))
			Prop->SetIntPropertyValue(Prop->ContainerPtrToValuePtr<void>(TopZ), static_cast<int64>(0));
		AddIn(TEXT("TopZ"), TopZ);
	}
	else AddIn(TEXT("TopZ"), Scalar(TEXT("TopZFallback"), 0.f));
	UMaterialExpression* Outlet = AddExprOfClass(M, TEXT("/Script/Engine.MaterialExpressionPerInstanceCustomData"));
	if (Outlet)
	{
		if (FNumericProperty* Index = CastField<FNumericProperty>(Outlet->GetClass()->FindPropertyByName(TEXT("DataIndex"))))
			Index->SetIntPropertyValue(Index->ContainerPtrToValuePtr<void>(Outlet), static_cast<int64>(1));
	}
	AddIn(TEXT("OutletMask"), Outlet ? Outlet : Scalar(TEXT("OutletFallback"), 0.f));
	AddIn(TEXT("HalfBoard"), Scalar(TEXT("HalfBoard"), 6.f));
	AddIn(TEXT("TopLight"), Vec(TEXT("TopLight"), FLinearColor(.3f, .55f, .12f)));
	AddIn(TEXT("TopDark"), Vec(TEXT("TopDark"), FLinearColor(.1f, .25f, .05f)));
	AddIn(TEXT("Side"), Vec(TEXT("Side"), FLinearColor(.3f, .18f, .09f)));
	AddIn(TEXT("SideDark"), Vec(TEXT("SideDark"), FLinearColor(.1f, .06f, .03f)));
	AddIn(TEXT("Accent"), Vec(TEXT("Accent"), FLinearColor(.95f, .85f, .5f)));
	AddIn(TEXT("AccentAmt"), Scalar(TEXT("AccentAmt"), .3f));
	AddIn(TEXT("Water"), Scalar(TEXT("Water"), 0.f));
	AddIn(TEXT("Rims"), Scalar(TEXT("Rims"), 1.f));
	AddIn(TEXT("TopScale"), Scalar(TEXT("TopScale"), 1.f));
	AddIn(TEXT("SideScale"), Scalar(TEXT("SideScale"), 1.f));
	AddIn(TEXT("TopTexMix"), Scalar(TEXT("TopTexMix"), 0.f));
	AddIn(TEXT("SideTexMix"), Scalar(TEXT("SideTexMix"), 0.f));
	AddIn(TEXT("TopTex"), TexObj(TEXT("TopTex")));
	AddIn(TEXT("SideTex"), TexObj(TEXT("SideTex")));
	AddIn(TEXT("Time"), AddExpr<UMaterialExpressionTime>(M));

	auto* Rough = AddExpr<UMaterialExpressionConstant>(M);
	Rough->R = .92f;
	auto* Spec = AddExpr<UMaterialExpressionConstant>(M);
	Spec->R = .25f;
	UMaterialEditorOnlyData* ED = M->GetEditorOnlyData();
	ED->BaseColor.Expression = Cu;
	ED->Roughness.Expression = Rough;
	ED->Specular.Expression = Spec;
	M->PreEditChange(nullptr);
	M->PostEditChange();
	return M;
}

// Tile highlight: a bright outline with a soft inner glow and a faint fill, gently pulsing, like the remaster's range tiles.
static const TCHAR* GlowHLSL = TEXT(R"HLSL(
float2 c = abs(UV - 0.5) * 2.0;
float e = max(c.x, c.y);
float aa = max(fwidth(e) * 1.5, 0.004);
float inside = 1.0 - smoothstep(0.82 - aa, 0.82 + aa, e);
float border = smoothstep(0.82 - aa, 0.86, e) * (1.0 - smoothstep(0.95, 0.99 + aa, e));
float glow = smoothstep(0.45, 0.82, e) * inside;
float pulse = 0.82 + 0.18 * sin(Time * 3.2);
float a = (border * 0.95 + glow * glow * 0.45 + inside * 0.14) * pulse;
return float4(Color.rgb * (1.0 + border * 0.8), saturate(a));
)HLSL");

static UMaterial* BuildHighlight(UObject* Outer, FName Name, EObjectFlags Flags)
{
	UMaterial* M = NewObject<UMaterial>(Outer, Name, Flags);
	M->MaterialDomain = MD_Surface;
	M->BlendMode = BLEND_Translucent;
	M->SetShadingModel(MSM_Unlit);
	// Set before shader compilation, including standalone -game without GIsEditor.
	M->SetUsageByFlag(MATUSAGE_InstancedStaticMeshes, true);

	auto* Cu = AddExpr<UMaterialExpressionCustom>(M);
	Cu->Description = TEXT("TileHighlight");
	Cu->OutputType = CMOT_Float4;
	Cu->Code = GlowHLSL;
	Cu->Inputs.Reset();
	auto AddIn = [Cu](const TCHAR* InName, UMaterialExpression* E) {
		FCustomInput In;
		In.InputName = InName;
		In.Input.Expression = E;
		Cu->Inputs.Add(In);
	};
	auto* UV0 = AddExpr<UMaterialExpressionTextureCoordinate>(M);
	UV0->CoordinateIndex = 0;
	auto* Color = AddExpr<UMaterialExpressionVectorParameter>(M);
	Color->ParameterName = TEXT("Color");
	Color->DefaultValue = FLinearColor(.8f, 1.f, .2f);
	AddIn(TEXT("UV"), UV0);
	AddIn(TEXT("Color"), Color);
	AddIn(TEXT("Time"), AddExpr<UMaterialExpressionTime>(M));

	auto* Rgb = AddExpr<UMaterialExpressionComponentMask>(M);
	Rgb->Input.Expression = Cu;
	Rgb->R = 1;
	Rgb->G = 1;
	Rgb->B = 1;
	Rgb->A = 0;
	auto* Alp = AddExpr<UMaterialExpressionComponentMask>(M);
	Alp->Input.Expression = Cu;
	Alp->R = 0;
	Alp->G = 0;
	Alp->B = 0;
	Alp->A = 1;
	auto* Gain = AddExpr<UMaterialExpressionScalarParameter>(M);
	Gain->ParameterName = TEXT("Gain");
	Gain->DefaultValue = 1.6f;
	auto* Mul = AddExpr<UMaterialExpressionMultiply>(M);
	Mul->A.Expression = Rgb;
	Mul->B.Expression = Gain;
	UMaterialExpression* Emissive = Mul;
	if (UClass* EyeClass = FindObject<UClass>(nullptr, TEXT("/Script/Engine.MaterialExpressionEyeAdaptation")))
	{
		UMaterialExpression* Eye = NewObject<UMaterialExpression>(M, EyeClass);
		Eye->Material = M;
		M->GetExpressionCollection().AddExpression(Eye);
		auto* Div = AddExpr<UMaterialExpressionDivide>(M);
		Div->A.Expression = Mul;
		Div->B.Expression = Eye;
		Emissive = Div;
	}
	UMaterialEditorOnlyData* ED = M->GetEditorOnlyData();
	ED->EmissiveColor.Expression = Emissive;
	ED->Opacity.Expression = Alp;
	M->PreEditChange(nullptr);
	M->PostEditChange();
	return M;
}

// One ring drawn across every tile it covers, whatever their heights: each tile's quad draws its own piece from world position.
// Broken arcs turn slowly at the rim, a Fresnel term keeps it readable at low camera angles, a pulse closes in on the centre, and each tile keeps an outline so the footprint is exact.
static const TCHAR* AimRingHLSL = TEXT(R"HLSL(
if (Solid > 0.5) return float4(Primary.rgb, 0.92);
float2 q = (WP.xy - Center.xy) / max(Radius, 1.0);
float r = length(q);
float aa = max(fwidth(r), 0.002);
float turn = atan2(q.y, q.x) / 6.2831853 + Clock * 0.05;
float gap = abs(frac(turn * 8.0) - 0.5);
float arcs = smoothstep(0.10, 0.14, gap);
float rim = smoothstep(0.86 - aa, 0.86 + aa, r) * (1.0 - smoothstep(0.96 - aa, 0.96 + aa, r)) * arcs;
float hot = 1.0 - frac(Clock * 0.6);
float pulse = (1.0 - smoothstep(0.03, 0.09, abs(r - hot))) * hot * 0.55;
float2 c = abs(UV - 0.5) * 2.0;
float e = max(c.x, c.y);
float ea = max(fwidth(e) * 1.5, 0.004);
float edge = smoothstep(0.90 - ea, 0.90 + ea, e) * (1.0 - smoothstep(0.96, 0.98 + ea, e));
float2 k = abs(WP.xy - Center.xy);
float core = 1.0 - step(CoreSize, max(k.x, k.y));
float a = saturate(max(max(rim, pulse), max(edge * lerp(0.7, 1.0, core), lerp(0.24, 0.5, core))));
float graze = pow(1.0 - saturate(abs(normalize(View).z)), 3.0);
a = saturate(a * (1.0 + graze));
float3 ink = lerp(Primary.rgb, Secondary.rgb, saturate(max(max(rim, pulse), graze * 0.6)));
return float4(ink, a * 0.8);
)HLSL");

static UMaterial* BuildAimRing(UObject* Outer, FName Name, EObjectFlags Flags)
{
	UMaterial* M = NewObject<UMaterial>(Outer, Name, Flags);
	M->MaterialDomain = MD_Surface;
	M->BlendMode = BLEND_Translucent;
	M->SetShadingModel(MSM_Unlit);
	// Set before shader compilation, including standalone -game without GIsEditor.
	M->SetUsageByFlag(MATUSAGE_InstancedStaticMeshes, true);

	auto* Cu = AddExpr<UMaterialExpressionCustom>(M);
	Cu->Description = TEXT("SpellAimRing");
	Cu->OutputType = CMOT_Float4;
	Cu->Code = AimRingHLSL;
	Cu->Inputs.Reset();
	auto AddIn = [Cu](const TCHAR* InName, UMaterialExpression* E) {
		FCustomInput In;
		In.InputName = InName;
		In.Input.Expression = E;
		Cu->Inputs.Add(In);
	};
	auto Vec = [M](const TCHAR* InName, const FLinearColor& Def) {
		auto* V = AddExpr<UMaterialExpressionVectorParameter>(M);
		V->ParameterName = InName;
		V->DefaultValue = Def;
		return V;
	};
	auto Scalar = [M](const TCHAR* InName, float Def) {
		auto* V = AddExpr<UMaterialExpressionScalarParameter>(M);
		V->ParameterName = InName;
		V->DefaultValue = Def;
		return V;
	};
	AddIn(TEXT("WP"), AddExpr<UMaterialExpressionWorldPosition>(M));
	AddIn(TEXT("UV"), AddExpr<UMaterialExpressionTextureCoordinate>(M));
	AddIn(TEXT("Primary"), Vec(TEXT("PrimaryColor"), FLinearColor(1.f, .42f, .08f)));
	AddIn(TEXT("Secondary"), Vec(TEXT("SecondaryColor"), FLinearColor(1.f, .86f, .45f)));
	AddIn(TEXT("View"), AddExpr<UMaterialExpressionCameraVectorWS>(M));
	AddIn(TEXT("Center"), Vec(TEXT("RingCenter"), FLinearColor(0.f, 0.f, 0.f)));
	AddIn(TEXT("Radius"), Scalar(TEXT("BlastRadius"), 150.f));
	AddIn(TEXT("CoreSize"), Scalar(TEXT("CoreSize"), 50.f));
	AddIn(TEXT("Clock"), Scalar(TEXT("Clock"), 0.f));
	AddIn(TEXT("Solid"), Scalar(TEXT("Solid"), 0.f));

	auto Mask = [M, Cu](bool bAlpha) {
		auto* C = AddExpr<UMaterialExpressionComponentMask>(M);
		C->Input.Expression = Cu;
		C->R = C->G = C->B = !bAlpha;
		C->A = bAlpha;
		return C;
	};
	UMaterialExpression* Emissive = Mask(false);
	if (UClass* EyeClass = FindObject<UClass>(nullptr, TEXT("/Script/Engine.MaterialExpressionEyeAdaptation")))
	{
		UMaterialExpression* Eye = NewObject<UMaterialExpression>(M, EyeClass);
		Eye->Material = M;
		M->GetExpressionCollection().AddExpression(Eye);
		auto* Div = AddExpr<UMaterialExpressionDivide>(M);
		Div->A.Expression = Emissive;
		Div->B.Expression = Eye;
		Emissive = Div;
	}
	UMaterialEditorOnlyData* ED = M->GetEditorOnlyData();
	ED->EmissiveColor.Expression = Emissive;
	ED->Opacity.Expression = Mask(true);
	M->PreEditChange(nullptr);
	M->PostEditChange();
	return M;
}

// Splat terrain painted on a tile: scorched ground with glowing cracks (Kind 0), a frost sheet (1), a golden consecration ring (2).
// Per instance: Str (0..1 strength, fades as the field runs out), the tile centre in metres, and which of the four
// neighbours carry the same field, so a patch of fire reads as one blob instead of a grid of squares.
static const TCHAR* FieldHLSL = TEXT(R"HLSL(
// UV.y follows free-fall time down a curved curtain. Freeze by
// removing the moving section, leaving the underlying frozen cliff.
if (Kind > 10.5)
{
	float2 q = RidgeUV;
	float2 uv = float2(q.x*.27, q.y - Time*.69);
	float3 veil = Texture2DSample(RidgeSheet,RidgeSheetSampler,uv).rgb;
	float3 spray = Texture2DSample(RidgeSheet,RidgeSheetSampler,uv*float2(2.0,1.6)+float2(.13,Time*.21)).rgb;
	float crest = 1.0-smoothstep(.025,.18,q.y);
	float broken = smoothstep(.45,.92,q.y);
	float white = saturate(crest*.69+veil.r*.68+smoothstep(.34,.69,spray.b)*broken);
	float density = smoothstep(.025,.36,veil.r+.15*spray.b+.18*crest);
	float fringe = 1.0-smoothstep(.72,1.0,q.y);
	float3 ink = lerp(float3(.028,.22,.35),float3(.79,1.14,1.3),white);
	return float4(ink,fringe*density*(.9-.38*broken));
}
// The same material also shades the two procedural detail sections.
// Their vertex channels hold normalised height and facet illumination.
// Painted plants and timed sprites are batched into separate mesh sections.
if (Kind > 4.5)
{
	float2 st = RidgeUV;
	float seed = Facet.g;
	if (Kind < 5.5)
	{
		st.x += (1-st.y)*(sin(Time*2.3+seed*6.28+WP.x*.009)*.055 + sin(Time*3.4+WP.y*.015)*.022);
		float cell = floor(Facet.r*255.0+.5);
		float2 plantUV = (float2(fmod(cell,4.),floor(cell*.25))+clamp(st,.012,.988))*.25;
		float4 leaf = Texture2DSampleLevel(RidgeSheet,RidgeSheetSampler,plantUV,0);
		return float4(leaf.rgb*(.59+.31*seed)*lerp(1.,.46,st.y*st.y),leaf.a);
	}
	if (Kind > 8.5)
	{
		float2 p=st*2-1;
		float speckle=sin(WP.x*.13+sin(WP.y*.15))+sin(WP.y*.19);
		float puddle=1-smoothstep(.64,1.03,length(p)+speckle*.085);
		float glimmer=pow(saturate(cos(WP.x*.045+WP.y*.19+Time*1.9+speckle)),16.);
		return float4(float3(.025,.135,.20)+float3(.19,.30,.34)*glimmer,puddle*.69);
	}
	float f=floor(frac(Time*(Kind<6.5 ? .91 : Kind<7.5 ? .66 : 1.21)+seed)*64.);
	float2 page=(float2(fmod(f,8.),floor(f/8.))+clamp(st,.012,.988))*.125;
	float3 mask=Texture2DSampleLevel(RidgeSheet,RidgeSheetSampler,page,0).rgb;
	if (Kind<6.5) return float4(lerp(float3(2.6,.14,.006),float3(3.6,1.56,.11),st.y*st.y),mask.r*.79);
	if (Kind<7.5) return float4(float3(1.58,2.45,3.14),mask.g);
	return float4(float3(.53,.79,.84),mask.b*.79);
}
if (Kind > 2.5)
{
	float h = Facet.r, faceShade = Facet.g;
	float2 cutUV = float2((WP.x+.57*WP.y)*.0028,WP.z*.0026);
	float3 marks = Texture2DSample(RidgeSheet,RidgeSheetSampler,cutUV-float2(0,Kind<3.5 ? Time*.38 : 0)).rgb;
	if (Kind < 3.5)
	{
		float3 core = lerp(float3(3.6,1.8,.19),float3(2.7,.29,.015),smoothstep(.02,.55,h));
		float3 tongue = lerp(core,float3(1.22,.045,.005),smoothstep(.45,1.0,h));
		float filament = smoothstep(.18,.65,marks.r);
		return float4(tongue*(.68+.29*faceShade+.5*filament),(.95-.49*h*h)*smoothstep(.02,.28,marks.r+.21*(1-h)));
	}
	float3 shard = lerp(float3(.025,.19,.34),float3(.32,.87,1.04),h*.43+faceShade*.57);
	float sheen = smoothstep(.81,1.0,h) + .43*pow(faceShade,6.0);
	float fissure = smoothstep(.45,.84,marks.g);
	return float4(shard + float3(.64,.97,1.2)*(sheen+.66*fissure),.89);
}
#define SFH(p) frac(sin(dot(p, float2(127.1, 311.7))) * 43758.5453)
#define SFN(p) lerp(lerp(SFH(floor(p)), SFH(floor(p) + float2(1, 0)), smoothstep(0.0, 1.0, frac(p).x)), lerp(SFH(floor(p) + float2(0, 1)), SFH(floor(p) + float2(1, 1)), smoothstep(0.0, 1.0, frac(p).x)), smoothstep(0.0, 1.0, frac(p).y))
float2 w = WP.xy / 100.0;
float2 l = (w - float2(CX, CY)) / TileM + 0.5;
float m = 1.0;
m *= lerp(smoothstep(0.0, 0.22, 1.0 - l.x), 1.0, NPX);
m *= lerp(smoothstep(0.0, 0.22, l.x), 1.0, NNX);
m *= lerp(smoothstep(0.0, 0.22, 1.0 - l.y), 1.0, NPY);
m *= lerp(smoothstep(0.0, 0.22, l.y), 1.0, NNY);
float n = SFN(w * 2.7) * 0.5 + SFN(w * 6.1 + 4.3) * 0.3 + SFN(w * 13.7 + 9.1) * 0.2;
float3 col = 0;
float a = 0;
if (Kind < 0.5)
{
	// Scorch grows from the impact, with a hot leading edge and a bed of coals.
	float grain = SFN(w * 24.0);
	float fuel = SFN(w * 5.2 + float2(Time * 0.23, -Time * 0.41));
	float heat = fuel * 0.55 + n * 0.23 + grain * 0.22;
	float front = m + (n - 0.5) * 0.55 - (1.0 - Str) * 0.77;
	float shape = smoothstep(0.02, 0.25, front);
	float edge = 1.0 - smoothstep(0.13, 0.36, front);
	float pulse = 0.78 + 0.22 * sin(Time * 7.0 + n * 24.0);
	float coal = smoothstep(0.46, 0.74, heat) * pulse;
	float flame = smoothstep(0.64, 0.79, heat + edge * 0.11);
	float3 ash = lerp(float3(0.009,0.004,0.008),float3(0.09,0.031,0.016),grain);
	col = ash + float3(1.65,0.135,0.012) * (coal + edge * grain * 0.46)
		+ float3(2.7,1.04,0.10) * flame;
	a = shape * (0.84 + 0.15 * coal) * Str;
}
else if (Kind < 1.5)
{
	// A world-space fracture network stays stationary as adjacent tiles freeze.
	float2 sheet = w / TileM;
	float2 warp = float2(SFN(sheet*1.44),SFN(sheet*1.71+4.25)) - 0.5;
	float2 q = mul(float2x2(1.06,0.44,-0.62,1.58),sheet) + warp*0.32 + (n-0.5)*0.085;
	float nearest = 10.0, second = 10.0, tint = 0.0;
	[unroll] for (int j=-1; j<=1; ++j)
	[unroll] for (int i=-1; i<=1; ++i)
	{
		float2 cell = float2(i,j);
		float2 id = floor(q) + cell;
		float2 site = cell + 0.16 + 0.68 * float2(SFH(id), SFH(id + 13.23));
		float2 delta = site - frac(q);
		float dist2 = dot(delta,delta);
		if (dist2 < nearest)
		{
			second = nearest;
			nearest = dist2;
			tint = frac(site.x * 5.0 + site.y * 3.0);
		}
		else second = min(second,dist2);
	}
	float gap = sqrt(second) - sqrt(nearest);
	float aa = clamp(fwidth(gap),0.008,0.085);
	float crack = (1.0 - smoothstep(0.009,0.021+aa,gap)) * smoothstep(0.23,0.76,n);
	float bevel = 1.0 - smoothstep(0.015,0.105+aa,gap);
	float drift = SFN(sheet*0.81+7.2);
	float vein = abs(frac(dot(q,float2(0.46,0.81)) + warp.x*0.32) - 0.5);
	float splinter = (1.0-smoothstep(0.003,0.016+aa*0.35,vein)) * saturate(1.0-gap*2.7);
	crack = crack*smoothstep(0.16,0.77,drift) + splinter*0.56;
	bevel *= 0.3+0.57*drift;
	float rim = 1.0 - smoothstep(0.01,0.39,m+n*0.16);
	float glint = pow(saturate(cos(dot(w,float2(2.7,4.9)) - Time*0.74 + n)),18.0);
	float3 blue = lerp(float3(0.036,0.16,0.27),float3(0.27,0.65,0.81),saturate(n*0.51+tint*0.24+drift*0.49));
	col = blue + float3(0.17,0.25,0.30)*bevel + float3(0.68,0.93,1.0)*crack
		+ float3(0.4,0.55,0.62)*rim + float3(0.3,0.45,0.48)*glint*(0.16+bevel);
	// Solid, bank-to-bank on water. A thinner irregular coating on soil.
	float shape = smoothstep(0.10,0.44,m+n*0.25);
	float growth = smoothstep(0.0,0.21,Str*1.65 - 0.58 + n*0.39 + m*0.19);
	a = lerp(shape*0.72,0.94,Lake) * Str * growth;
}
else
{
	float2 d = l - 0.5;
	float r = length(d) * 2.0;
	float aa = max(fwidth(r), 0.01);
	float ring = 1.0 - smoothstep(0.0, 0.035 + aa, abs(r - 0.66));
	float inner = 1.0 - smoothstep(0.0, 0.02 + aa, abs(r - 0.44));
	float rays = pow(saturate(cos(atan2(d.y, d.x) * 8.0 + Time * 0.6)), 24.0) * step(0.44, r) * step(r, 0.66);
	float shape = smoothstep(0.25, 0.5, m * 0.8 + n * 0.25);
	float pulse = 0.78 + 0.22 * sin(Time * 2.2 + n * 6.0);
	float lines = ring + inner * 0.7 + rays * 0.8;
	col = float3(1.0, 0.82, 0.42) * 0.7 + float3(1.7, 1.3, 0.55) * lines * pulse * 1.5;
	a = shape * (0.2 + lines * 0.65 * pulse) * Str;
}
// All cells of a cast share an origin. World-space noise bends the front
// without restarting at a tile boundary, including when a crossing melts.
if (WaveRadius >= 0.0)
{
	float2 rel = float2(OffsetX,OffsetY) + l - 0.5;
	float d = WaveRadius - length(rel) + (n-0.5)*0.39;
	float cover = smoothstep(-0.065,0.12,d);
	float crest = 1.0-smoothstep(0.015,0.20,abs(d-0.045));
	float3 light = Kind < 0.5 ? float3(3.1,0.69,0.05) : float3(0.49,1.46,2.15);
	col += lerp(float3(0.46,0.52,0.56),light,Forming) * crest;
	a *= lerp(1.0-cover,cover,Forming);
}
return float4(col, saturate(a));
)HLSL");

static UMaterial* BuildField(UObject* Outer, FName Name, EObjectFlags Flags)
{
	UMaterial* M = NewObject<UMaterial>(Outer, Name, Flags);
	M->MaterialDomain = MD_Surface;
	M->BlendMode = BLEND_Translucent;
	M->SetShadingModel(MSM_Unlit);
	// Set before shader compilation, including standalone -game without GIsEditor.
	M->SetUsageByFlag(MATUSAGE_InstancedStaticMeshes, true);

	auto* Cu = AddExpr<UMaterialExpressionCustom>(M);
	Cu->Description = TEXT("TileField");
	Cu->OutputType = CMOT_Float4;
	Cu->Code = FieldHLSL;
	Cu->Inputs.Reset();
	auto AddIn = [Cu](const TCHAR* InName, UMaterialExpression* E) {
		FCustomInput In;
		In.InputName = InName;
		In.Input.Expression = E;
		Cu->Inputs.Add(In);
	};
	auto Scalar = [M](const TCHAR* InName, float Def) {
		auto* V = AddExpr<UMaterialExpressionScalarParameter>(M);
		V->ParameterName = InName;
		V->DefaultValue = Def;
		return V;
	};
	// per-instance data: 0 Str, 1 CX, 2 CY, 3..6 neighbours +X -X +Y -Y, 7 water
	auto Data = [M, &Scalar](int32 Index, const TCHAR* Fallback) -> UMaterialExpression* {
		UMaterialExpression* E = AddExprOfClass(M, TEXT("/Script/Engine.MaterialExpressionPerInstanceCustomData"));
		if (!E) return Scalar(Fallback, 0.f);
		if (FNumericProperty* Prop = CastField<FNumericProperty>(E->GetClass()->FindPropertyByName(TEXT("DataIndex"))))
			Prop->SetIntPropertyValue(Prop->ContainerPtrToValuePtr<void>(E), static_cast<int64>(Index));
		return E;
	};
	AddIn(TEXT("WP"), AddExpr<UMaterialExpressionWorldPosition>(M));
	AddIn(TEXT("Str"), Data(0, TEXT("StrFallback")));
	AddIn(TEXT("CX"), Data(1, TEXT("CXFallback")));
	AddIn(TEXT("CY"), Data(2, TEXT("CYFallback")));
	AddIn(TEXT("NPX"), Data(3, TEXT("NPXFallback")));
	AddIn(TEXT("NNX"), Data(4, TEXT("NNXFallback")));
	AddIn(TEXT("NPY"), Data(5, TEXT("NPYFallback")));
	AddIn(TEXT("NNY"), Data(6, TEXT("NNYFallback")));
	AddIn(TEXT("Lake"), Data(7, TEXT("LakeFallback")));
	AddIn(TEXT("OffsetX"), Data(8, TEXT("OffsetXFallback")));
	AddIn(TEXT("OffsetY"), Data(9, TEXT("OffsetYFallback")));
	AddIn(TEXT("WaveRadius"), Data(10, TEXT("RadiusFallback")));
	AddIn(TEXT("Forming"), Data(11, TEXT("FormingFallback")));
	AddIn(TEXT("Facet"), AddExpr<UMaterialExpressionVertexColor>(M));
	AddIn(TEXT("RidgeUV"), AddExpr<UMaterialExpressionTextureCoordinate>(M));
	auto* RidgeTexture=AddExpr<UMaterialExpressionTextureObjectParameter>(M);
	RidgeTexture->ParameterName=TEXT("RidgeSheet");
	RidgeTexture->Texture=LoadObject<UTexture>(nullptr,TEXT("/Engine/EngineResources/WhiteSquareTexture.WhiteSquareTexture"));
	AddIn(TEXT("RidgeSheet"),RidgeTexture);
	AddIn(TEXT("Kind"), Scalar(TEXT("Kind"), 0.f));
	AddIn(TEXT("TileM"), Scalar(TEXT("TileM"), 1.f));
	AddIn(TEXT("Time"), AddExpr<UMaterialExpressionTime>(M));

	auto* Rgb = AddExpr<UMaterialExpressionComponentMask>(M);
	Rgb->Input.Expression = Cu;
	Rgb->R = 1;
	Rgb->G = 1;
	Rgb->B = 1;
	Rgb->A = 0;
	auto* Alp = AddExpr<UMaterialExpressionComponentMask>(M);
	Alp->Input.Expression = Cu;
	Alp->R = 0;
	Alp->G = 0;
	Alp->B = 0;
	Alp->A = 1;
	UMaterialExpression* Emissive = Rgb;
	if (UClass* EyeClass = FindObject<UClass>(nullptr, TEXT("/Script/Engine.MaterialExpressionEyeAdaptation")))
	{
		UMaterialExpression* Eye = NewObject<UMaterialExpression>(M, EyeClass);
		Eye->Material = M;
		M->GetExpressionCollection().AddExpression(Eye);
		auto* Div = AddExpr<UMaterialExpressionDivide>(M);
		Div->A.Expression = Rgb;
		Div->B.Expression = Eye;
		Emissive = Div;
	}
	UMaterialEditorOnlyData* ED = M->GetEditorOnlyData();
	ED->EmissiveColor.Expression = Emissive;
	ED->Opacity.Expression = Alp;
	M->PreEditChange(nullptr);
	M->PostEditChange();
	return M;
}

// A character: the drawing at full resolution on its rounded body. The art keeps its own colours: unlit apart from a soft
// shade in the vertex colour, and divided by the eye adaptation so it doesn't change with the scene's exposure.
// Vertex alpha 0 is a plain colour (the weapon, and the ink outline).
static const TCHAR* PuppetHLSL = TEXT(R"HLSL(
float3 art = Texture2DSampleBias(Sheet, SheetSampler, UV, -0.6).rgb;
float3 c = lerp(VC, art * VC, VA);
// the scene's bloom and film curve lift everything; push the art back to the contrast it was drawn with
float l = dot(c, float3(0.299, 0.587, 0.114));
c = pow(max(lerp(l.xxx, c, 1.12), 0.0), 1.08) * 1.06;
c = lerp(c, Flash.rgb, Flash.a);
return float4(c * Tint.rgb, 1.0);
)HLSL");

// Under every unit: a soft contact shadow, and a thin ring in the team's colour that brightens on its turn.
static const TCHAR* RingHLSL = TEXT(R"HLSL(
float r = length(UV - 0.5) * 2.0;
float shadow = pow(saturate(1.0 - r / 0.72), 0.8) * 0.62;
float aa = max(fwidth(r), 0.01);
float ring = smoothstep(0.80 - aa, 0.82, r) * (1.0 - smoothstep(0.90, 0.92 + aa, r));
float a = atan2(UV.y - 0.5, UV.x - 0.5);
float dash = lerp(1.0, smoothstep(-0.2, 0.1, cos(a * 8.0 + Time * 2.0)), Active);
float ra = ring * lerp(0.6, 1.0, Active) * dash;
float3 c = Color.rgb * lerp(0.8, 1.7 + 0.4 * sin(Time * 5.0), Active);
return float4(c * ra, max(shadow, ra) * Show);
)HLSL");

// Screen-facing seal. Only the charge clock drives the pen, so slow motion and pauses stay in sync.
static const TCHAR* CastRuneHLSL = TEXT(R"HLSL(
float2 p = (UV - .5) * 2.;
float r = length(p);
float a = atan2(p.y, p.x + .00001) + 1.5707963;
float t = saturate(Progress);
float aa = max(.006, fwidth(r) * .58);
float lobes = ClassRow < .5 ? 6 : ClassRow < 1.5 ? 8 : ClassRow < 2.5 ? 3 : 4;
float turn = (ClassRow == 2 ? -1. : 1.) * t * 1.25;
float sector = frac((a + turn) * lobes / 6.2831853 + .5);
float spoke = abs(sector * 2. - 1.);
float crest = ClassRow < .5 ? .46 - .25*spoke :
              ClassRow < 1.5 ? .20 + .27*sin(sector*3.141593) :
              ClassRow < 2.5 ? .18 + .30*sector :
              .29 / max(abs(cos(a+turn)),abs(sin(a+turn)));
float pen = 1. - smoothstep(.022, .022+aa, abs(r-crest));
float trace = smoothstep(-.08,.02, t*2.2 - abs(frac(a/6.2831853+.5)*2.-1.));
float orbit = 1.-smoothstep(.019,.019+aa,abs(r-.56));
float ticks = abs(frac((a-turn)*lobes/6.2831853+.5)-.5);
float cuts = 1.-smoothstep(.025,.025+aa,abs(r-.70)+ticks*.15);
float diamonds = abs(r-.85) + abs(sector-.5)*.56;
float crown = 1.-smoothstep(.036,.036+aa,abs(diamonds-.094));
float mark = max(pen,orbit)*trace;
mark = max(mark,step(1.5,Rank)*cuts*smoothstep(.16,.56,t));
mark = max(mark,step(2.5,Rank)*crown*smoothstep(.4,.78,t));
float flare = smoothstep(.84,1.,t);
float3 dye = Tint.rgb / max(.01,max(Tint.r,max(Tint.g,Tint.b)));
float3 color = lerp(dye, float3(1.,.96,.79), saturate(.52*pen+.5*flare));
return float4(color * (1.6+flare), saturate(mark)*min(.65,Opacity));
)HLSL");

static UMaterial* BuildUnitMaterial(UObject* Outer, FName Name, EObjectFlags Flags, bool bRing, bool bRune = false)
{
	UMaterial* M = NewObject<UMaterial>(Outer, Name, Flags);
	M->MaterialDomain = MD_Surface;
	M->BlendMode = bRing ? BLEND_Translucent : BLEND_Opaque;
	M->TwoSided = true;
	M->SetShadingModel(MSM_Unlit);

	// the mesh is reposed every frame without motion vectors: ask temporal upscaling not to smear it
	if (!bRing)
		if (const FBoolProperty* Anim = CastField<FBoolProperty>(UMaterial::StaticClass()->FindPropertyByName(TEXT("bHasPixelAnimation")))) Anim->SetPropertyValue_InContainer(M, true);

	auto* Cu = AddExpr<UMaterialExpressionCustom>(M);
	Cu->Description = bRune ? TEXT("CastRune") : bRing ? TEXT("UnitRing") : TEXT("Puppet");
	Cu->OutputType = CMOT_Float4;
	Cu->Code = bRune ? CastRuneHLSL : bRing ? RingHLSL : PuppetHLSL;
	Cu->Inputs.Reset();
	auto AddIn = [Cu](const TCHAR* InName, UMaterialExpression* E, int32 Out = 0) {
		FCustomInput In;
		In.InputName = InName;
		In.Input.Expression = E;
		In.Input.OutputIndex = Out;
		Cu->Inputs.Add(In);
	};
	auto Vec = [M, &AddIn](const TCHAR* InName, const FLinearColor& Def) {
		auto* V = AddExpr<UMaterialExpressionVectorParameter>(M);
		V->ParameterName = InName;
		V->DefaultValue = Def;
		AddIn(InName, V, 5); // RGBA
	};
	auto Scalar = [M, &AddIn](const TCHAR* InName, float Def) {
		auto* V = AddExpr<UMaterialExpressionScalarParameter>(M);
		V->ParameterName = InName;
		V->DefaultValue = Def;
		AddIn(InName, V);
	};
	auto* UV0 = AddExpr<UMaterialExpressionTextureCoordinate>(M);
	UV0->CoordinateIndex = 0;
	AddIn(TEXT("UV"), UV0);
	if (bRune)
	{
		Scalar(TEXT("Progress"), 0.f);
		Scalar(TEXT("ClassRow"), 0.f);
		Scalar(TEXT("Rank"), 1.f);
		Scalar(TEXT("Opacity"), 0.f);
		Vec(TEXT("Tint"), FLinearColor::White);
	}
	else if (bRing)
	{
		Vec(TEXT("Color"), FLinearColor(.3f, .7f, 1.f));
		Scalar(TEXT("Active"), 0.f);
		Scalar(TEXT("Show"), 1.f);
		AddIn(TEXT("Time"), AddExpr<UMaterialExpressionTime>(M));
	}
	else
	{
		Vec(TEXT("Flash"), FLinearColor(1.f, 1.f, 1.f, 0.f));
		Vec(TEXT("Tint"), FLinearColor(1.f, 1.f, 1.f, 1.f));
		auto* Vc = AddExpr<UMaterialExpressionVertexColor>(M);
		AddIn(TEXT("VC"), Vc, 0);
		AddIn(TEXT("VA"), Vc, 4);
		auto* T = AddExpr<UMaterialExpressionTextureObjectParameter>(M);
		T->ParameterName = TEXT("Sheet");
		T->Texture = LoadObject<UTexture>(nullptr, TEXT("/Engine/EngineResources/WhiteSquareTexture.WhiteSquareTexture"));
		AddIn(TEXT("Sheet"), T);
	}
	auto Mask = [M, Cu](bool bAlpha) {
		auto* E = AddExpr<UMaterialExpressionComponentMask>(M);
		E->Input.Expression = Cu;
		E->R = E->G = E->B = bAlpha ? 0 : 1;
		E->A = bAlpha ? 1 : 0;
		return E;
	};
	UMaterialExpression* Emissive = Mask(false);
	if (UClass* EyeClass = bRune ? nullptr : FindObject<UClass>(nullptr, TEXT("/Script/Engine.MaterialExpressionEyeAdaptation")))
	{
		UMaterialExpression* Eye = NewObject<UMaterialExpression>(M, EyeClass);
		Eye->Material = M;
		M->GetExpressionCollection().AddExpression(Eye);
		auto* Div = AddExpr<UMaterialExpressionDivide>(M);
		Div->A.Expression = Emissive;
		Div->B.Expression = Eye;
		Emissive = Div;
	}
	UMaterialEditorOnlyData* ED = M->GetEditorOnlyData();
	ED->EmissiveColor.Expression = Emissive;
	if (bRing) ED->Opacity.Expression = Mask(true);
	M->PreEditChange(nullptr);
	M->PostEditChange();
	return M;
}

// Painted scenery: anything in custom stencil 1 (trees, rocks, crystals) gets ink where the light turns sharply and a soft
// outline around its silhouette. Line width follows the screen height, so 1080p and 4K look the same, only finer.
static const TCHAR* PixelHLSL = TEXT(R"HLSL(
float2 vs = View.ViewSizeAndInvSize.xy;
float2 p = UV * vs;
float W = max(1.0, vs.y / 1080.0);
float3 here = SceneTextureLookup(ViewportUVToSceneTextureUV(UV, 14), 14, false).rgb;

#define SF_STENCIL(c) SceneTextureLookup(ViewportUVToSceneTextureUV((c) / vs, 25), 25, false).r
#define SF_UNIT(c) (SF_STENCIL(c) > 0.5 && SceneTextureLookup(ViewportUVToSceneTextureUV((c) / vs, 13), 13, false).r <= SceneTextureLookup(ViewportUVToSceneTextureUV((c) / vs, 1), 1, false).r + 4.0)
#define SF_COL(c) SceneTextureLookup(ViewportUVToSceneTextureUV((c) / vs, 14), 14, false).rgb
#define SF_LUMA(c) dot(c, float3(0.299, 0.587, 0.114))
if (SF_UNIT(p))
{
	float3 col = here;
	float l = SF_LUMA(col);
	col = saturate((lerp(l.xxx, col, 1.07) - 0.5) * 1.03 + 0.5);
	l = SF_LUMA(col);
	// how sharply the light changes nearby, on the same piece of scenery
	float e = 0.0;
	for (int k = 0; k < 8; ++k)
	{
		float t = k * 0.7853982;
		float2 c = p + float2(cos(t), sin(t)) * W;
		if (SF_UNIT(c)) e = max(e, abs(SF_LUMA(SF_COL(c)) - l));
	}
	float ink = smoothstep(0.2, 0.42, pow(e, 0.4545)) * InkAmt;
	return lerp(col, float3(0.085, 0.082, 0.076), 0.62 * ink);
}
if (Outline > 0.5)
{
	// two rings of samples: how many land on scenery fades the line out instead of cutting it into steps
	float R = max(1.0, vs.y / 720.0), hit = 0.0;
	for (int a = 0; a < 16; ++a)
	{
		float t = a * 0.3926991;
		if (SF_UNIT(p + float2(cos(t), sin(t)) * R * (a % 2 ? 1.2 : 0.65))) hit += 1.0;
	}
	if (hit > 0.0) return lerp(here, here * 0.12 + float3(0.02, 0.015, 0.02), smoothstep(0.0, 5.0, hit));
}
return here;
)HLSL");

static UMaterial* BuildPixelUnits(UObject* Outer, FName Name, EObjectFlags Flags)
{
	UMaterial* M = NewObject<UMaterial>(Outer, Name, Flags);
	M->MaterialDomain = MD_PostProcess;
	M->BlendableLocation = BL_SceneColorAfterTonemapping;

	auto* Cu = AddExpr<UMaterialExpressionCustom>(M);
	Cu->Description = TEXT("PixelUnits");
	Cu->OutputType = CMOT_Float3;
	Cu->Code = PixelHLSL;
	Cu->Inputs.Reset();
	auto AddIn = [Cu](const TCHAR* InName, UMaterialExpression* E, int32 Out = 0) {
		FCustomInput In;
		In.InputName = InName;
		In.Input.Expression = E;
		In.Input.OutputIndex = Out;
		Cu->Inputs.Add(In);
	};
	auto Scalar = [M](const TCHAR* InName, float Def) {
		auto* V = AddExpr<UMaterialExpressionScalarParameter>(M);
		V->ParameterName = InName;
		V->DefaultValue = Def;
		return V;
	};
	auto* Screen = AddExpr<UMaterialExpressionScreenPosition>(M);
	AddIn(TEXT("UV"), Screen, 0);
	AddIn(TEXT("Outline"), Scalar(TEXT("Outline"), 1.f));
	AddIn(TEXT("InkAmt"), Scalar(TEXT("InkAmt"), 1.f));
	// reference each scene texture once so the material binds them for the lookups above
	const ESceneTextureId Ids[4] = {PPI_PostProcessInput0, PPI_CustomStencil, PPI_CustomDepth, PPI_SceneDepth};
	const TCHAR* Names[4] = {TEXT("Bind0"), TEXT("Bind1"), TEXT("Bind2"), TEXT("Bind3")};
	for (int32 i = 0; i < 4; ++i)
	{
		auto* St = AddExpr<UMaterialExpressionSceneTexture>(M);
		St->SceneTextureId = Ids[i];
		AddIn(Names[i], St, 0);
	}
	UMaterialEditorOnlyData* ED = M->GetEditorOnlyData();
	ED->EmissiveColor.Expression = Cu;
	M->PreEditChange(nullptr);
	M->PostEditChange();
	return M;
}

static void SaveAsset(UPackage* Pkg, UObject* Asset)
{
	FAssetRegistryModule::AssetCreated(Asset);
	Pkg->MarkPackageDirty();
	const FString File = FPackageName::LongPackageNameToFilename(Pkg->GetName(), FPackageName::GetAssetPackageExtension());
	FSavePackageArgs Args;
	Args.TopLevelFlags = RF_Public | RF_Standalone;
	Args.SaveFlags = SAVE_NoError;
	if (UPackage::SavePackage(Pkg, Asset, *File, Args))
	{
		UE_LOG(LogSplatfall, Log, TEXT("Created %s"), *File);
	}
	else
	{
		UE_LOG(LogSplatfall, Warning, TEXT("Could not save %s"), *File);
	}
}
#endif

UMaterialInterface* Splat()
{
	if (Cached.IsValid()) return Cached.Get();
	UMaterialInterface* M = LoadObject<UMaterialInterface>(nullptr, SplatObject, nullptr, LOAD_NoWarn | LOAD_Quiet);
#if WITH_EDITOR
	if (!M) M = BuildSplat(GetTransientPackage(), TEXT("M_SpellFacet1_Transient"), RF_Transient);
#endif
	if (!M) UE_LOG(LogSplatfall, Warning, TEXT("Splat material missing: open the project in the editor once so it can be created."));
	Cached = M;
	return M;
}

UMaterialInterface* PaintedTile()
{
	if (CachedTile.IsValid()) return CachedTile.Get();
	UMaterialInterface* M = LoadObject<UMaterialInterface>(nullptr, TileObject, nullptr, LOAD_NoWarn | LOAD_Quiet);
#if WITH_EDITOR
	if (!M) M = BuildPaintedTile(GetTransientPackage(), TEXT("M_PaintedTile_Transient"), RF_Transient);
#endif
	if (!M) UE_LOG(LogSplatfall, Warning, TEXT("Painted tile material missing: open the project in the editor once so it can be created."));
	CachedTile = M;
	return M;
}

UMaterialInterface* TileHighlight()
{
	if (CachedGlow.IsValid()) return CachedGlow.Get();
	UMaterialInterface* M = LoadObject<UMaterialInterface>(nullptr, GlowObject, nullptr, LOAD_NoWarn | LOAD_Quiet);
#if WITH_EDITOR
	if (!M) M = BuildHighlight(GetTransientPackage(), TEXT("M_TileHighlight2_Transient"), RF_Transient);
#endif
	CachedGlow = M;
	return M;
}

UMaterialInterface* AimRing()
{
	static TWeakObjectPtr<UMaterialInterface> CachedAimRing;
	if (CachedAimRing.IsValid()) return CachedAimRing.Get();
	UMaterialInterface* M = LoadObject<UMaterialInterface>(nullptr, AimRingObject, nullptr, LOAD_NoWarn | LOAD_Quiet);
#if WITH_EDITOR
	if (!M) M = BuildAimRing(GetTransientPackage(), TEXT("M_AoETargetRing_Transient"), RF_Transient);
#endif
	CachedAimRing = M;
	return M;
}

UMaterialInterface* TileField()
{
	if (CachedField.IsValid()) return CachedField.Get();
	UMaterialInterface* M = LoadObject<UMaterialInterface>(nullptr, FieldObject, nullptr, LOAD_NoWarn | LOAD_Quiet);
#if WITH_EDITOR
	if (!M) M = BuildField(GetTransientPackage(), TEXT("M_TileField_Transient"), RF_Transient);
#endif
	CachedField = M;
	return M;
}

UMaterialInterface* Puppet()
{
	if (CachedPuppet.IsValid()) return CachedPuppet.Get();
	UMaterialInterface* M = LoadObject<UMaterialInterface>(nullptr, PuppetObject, nullptr, LOAD_NoWarn | LOAD_Quiet);
#if WITH_EDITOR
	if (!M) M = BuildUnitMaterial(GetTransientPackage(), TEXT("M_Puppet_Transient"), RF_Transient, false);
#endif
	CachedPuppet = M;
	return M;
}

UMaterialInterface* CastRune()
{
	if (!CachedRune.IsValid())
		CachedRune = LoadObject<UMaterialInterface>(nullptr, RuneObject, nullptr, LOAD_NoWarn | LOAD_Quiet);
	return CachedRune.Get();
}

UMaterialInterface* UnitRing()
{
	if (CachedRing.IsValid()) return CachedRing.Get();
	UMaterialInterface* M = LoadObject<UMaterialInterface>(nullptr, RingObject, nullptr, LOAD_NoWarn | LOAD_Quiet);
#if WITH_EDITOR
	if (!M) M = BuildUnitMaterial(GetTransientPackage(), TEXT("M_UnitRing_Transient"), RF_Transient, true);
#endif
	CachedRing = M;
	return M;
}

UMaterialInterface* PixelUnits()
{
	if (CachedPixel.IsValid()) return CachedPixel.Get();
	UMaterialInterface* M = LoadObject<UMaterialInterface>(nullptr, PixelObject, nullptr, LOAD_NoWarn | LOAD_Quiet);
#if WITH_EDITOR
	if (!M) M = BuildPixelUnits(GetTransientPackage(), TEXT("PP_InkScenery2_Transient"), RF_Transient);
#endif
	CachedPixel = M;
	return M;
}

UFont* SerifFont()
{
	if (CachedFont.IsValid()) return CachedFont.Get();
	if (bFontLooked) return nullptr;
	bFontLooked = true;
	CachedFont.Reset(LoadObject<UFont>(nullptr, FontObject, nullptr, LOAD_NoWarn | LOAD_Quiet));
	return CachedFont.Get();
}

#if WITH_EDITOR
static void BuildSquareMaster(bool Tile)
{
	const FString Name = Tile ? TEXT("M_VFX_FireballTile1") : TEXT("M_VFX_FireballSprite1");
	const FString Path = TEXT("/Game/Splatfall/VFX/Fireball/") + Name;
	if (FPackageName::DoesPackageExist(Path)) return;
	auto* Pkg = CreatePackage(*Path);
	Pkg->FullyLoad();
	auto* M = NewObject<UMaterial>(Pkg,*Name,RF_Public | RF_Standalone);
	M->BlendMode = Tile ? BLEND_Translucent : BLEND_Additive;
	M->SetShadingModel(MSM_Unlit);
	M->TwoSided = true;
	M->bEnableResponsiveAA = true;
	M->SetUsageByFlag(Tile ? MATUSAGE_InstancedStaticMeshes : MATUSAGE_NiagaraSprites,true);
	auto* Code = AddExpr<UMaterialExpressionCustom>(M);
	Code->OutputType = CMOT_Float4;
	Code->Inputs.Reset();
	auto Pin = [Code](FName Key, UMaterialExpression* Expr, int32 Index=0) {
		FCustomInput In;
		In.InputName = Key;
		In.Input.Connect(Index,Expr);
		Code->Inputs.Add(In);
	};
	auto Scalar = [&](FName Key,float Value) {
		auto* P = AddExpr<UMaterialExpressionScalarParameter>(M);
		P->ParameterName = Key;
		P->DefaultValue = Value;
		Pin(Key,P);
	};
	auto Color = [&](FName Key,const TCHAR* Hex) {
		auto* P = AddExpr<UMaterialExpressionVectorParameter>(M);
		P->ParameterName = Key;
		P->DefaultValue = FLinearColor::FromSRGBColor(FColor::FromHex(Hex));
		Pin(Key,P);
	};
	Pin(TEXT("st"),AddExpr<UMaterialExpressionTextureCoordinate>(M));
	Pin(TEXT("Seconds"),AddExpr<UMaterialExpressionTime>(M));
	if (Tile)
	{
		Color(TEXT("Edge"),TEXT("FFE6AA"));
		Color(TEXT("Ink"),TEXT("281C20"));
		Color(TEXT("Ember"),TEXT("B76638"));
		Scalar(TEXT("Width"),.055f);
		Scalar(TEXT("Alpha"),.65f);
		const TCHAR* Keys[] = { TEXT("Preview"), TEXT("WillBurn"), TEXT("Turns"), TEXT("Peak") };
		for (int32 I=0; I<4; ++I)
		{
			auto* Data = AddExprOfClass(M,TEXT("/Script/Engine.MaterialExpressionPerInstanceCustomData"));
			if (!Data) return;
			auto* Prop = CastFieldChecked<FNumericProperty>(Data->GetClass()->FindPropertyByName(TEXT("DataIndex")));
			Prop->SetIntPropertyValue(Prop->ContainerPtrToValuePtr<void>(Data),static_cast<int64>(I));
			auto* Def = AddExpr<UMaterialExpressionScalarParameter>(M);
			Def->ParameterName = Keys[I];
			Def->DefaultValue = I==0 ? 1.f : 0.f;
			Data->GetInput(0)->Expression = Def;
			Pin(Keys[I],Data);
		}
		Code->Code = TEXT(R"(
float2 p=abs(st-.5);
float d=.5-max(p.x,p.y);
float aa=max(.003,fwidth(d));
float rim=1-smoothstep(Width*1.65-aa,Width*1.65+aa,d);
float keyline=1-smoothstep(.32*Width,.55*Width,abs(d-Width*.8));
float notch=step(abs(st.x-.5)+abs(st.y-.16),.06)*WillBurn;
float ticks=step(abs(p.y-.32),.035)*step(abs(p.x-.08),.045)*step(1+step(.5,st.x),Turns);
float gap=step(.14,frac((p.x+p.y)*6.5));
float seam=gap*keyline*step(.5,Turns);
float angle=atan2(st.y-.5,st.x-.5);
float wave=length(p)+.045*cos(7*angle+Peak*3)+.025*sin(12*angle);
float flare=saturate(1-abs(wave-.54*(1-Peak))/.12);

float3 hot=Ember*(1+2*Peak);
// Charred seams split towards the edge. Breathing embers stay under the unit.
float radius=length(p);
float fracture=abs(sin(angle*3+1.5*sin(radius*18)+.5*sin(angle*6)));
float coal=(1-smoothstep(.08,.18,fracture))*smoothstep(.1,.22,radius)*(1-smoothstep(.31,.44,radius));
float ash=(1-smoothstep(.29,.46,wave))*.65;
float heat=.75+.25*sin(Seconds*4+angle*3);
float3 col=lerp(Ink,Ember*float3(4,2,1),max(seam,coal*heat));
col=lerp(col,Edge*2,ticks);
col=lerp(col,lerp(Ink,Edge*2,keyline),Preview);
col=lerp(col,hot*2,notch*Preview);
float residue=max(.28*max(ash,max(seam,coal)),Alpha*ticks)*step(.5,Turns);
float a=lerp(residue,Alpha*max(rim,notch),Preview);
float3 flash=float3(6.0,.68,.05)*(1+flare*2)+Edge*(Peak+flare*2);
return float4(lerp(col,flash,Peak),min(Alpha,max(a,Peak*(.1+.55*max(rim,flare)))));
)");
	}
	else
	{
		Color(TEXT("Tint"),TEXT("CB9468"));
		Scalar(TEXT("Gain"),.7f);
		Scalar(TEXT("Opacity"),.55f);
		Scalar(TEXT("Softness"),.35f);
		auto* PC = AddExpr<UMaterialExpressionParticleColor>(M);
		Pin(TEXT("rgbIn"),PC);
		Pin(TEXT("alphaIn"),PC,4);
		Code->Code = TEXT(R"(
float2 q=st*2-1;
float r=length(q);
float theta=atan2(q.y,q.x);
float flicker=.09*sin(5*theta-Seconds*12)+.055*sin(8*theta+Seconds*17);
float shell=r+flicker*smoothstep(.1,.65,r);
float core=1-smoothstep(.16,.5,shell);
float3 fire=lerp(float3(1.6,.38,.14),float3(1.55,1.55,1.3),core);
float halo=1-smoothstep(1-Softness,1,shell);
return float4(rgbIn.rgb*Tint*Gain*fire,Opacity*alphaIn*halo);
)");
	}
	auto Mask = [&](bool A) {
		auto* C = AddExpr<UMaterialExpressionComponentMask>(M);
		C->Input.Expression = Code;
		C->R = C->G = C->B = !A;
		C->A = A;
		return C;
	};
	M->GetEditorOnlyData()->EmissiveColor.Expression = Mask(false);
	M->GetEditorOnlyData()->Opacity.Expression = Mask(true);
	M->PostEditChange();
	SaveAsset(Pkg,M);
}

static void BuildStormMaster()
{
	const FString Name = TEXT("M_VFX_StormSprite1");
	const FString Path = TEXT("/Game/Splatfall/VFX/Storm/") + Name;
	if (FPackageName::DoesPackageExist(Path)) return;
	auto* Pkg = CreatePackage(*Path);
	Pkg->FullyLoad();
	auto* M = NewObject<UMaterial>(Pkg,*Name,RF_Public | RF_Standalone);
	M->BlendMode = BLEND_Additive;
	M->SetShadingModel(MSM_Unlit);
	M->TwoSided = true;
	M->bEnableResponsiveAA = true;
	M->SetUsageByFlag(MATUSAGE_NiagaraSprites,true);
	auto* Code = AddExpr<UMaterialExpressionCustom>(M);
	Code->OutputType = CMOT_Float4;
	Code->Inputs.Reset();
	auto Pin = [Code](FName Key, UMaterialExpression* Expr, int32 Index=0) {
		FCustomInput In;
		In.InputName = Key;
		In.Input.Connect(Index,Expr);
		Code->Inputs.Add(In);
	};
	auto Scalar = [&](FName Key,float Value) {
		auto* P = AddExpr<UMaterialExpressionScalarParameter>(M);
		P->ParameterName = Key;
		P->DefaultValue = Value;
		Pin(Key,P);
	};

	Pin(TEXT("st"),AddExpr<UMaterialExpressionTextureCoordinate>(M));
	Scalar(TEXT("Gain"),1.f);
	Scalar(TEXT("Softness"),.35f);
	auto* PC = AddExpr<UMaterialExpressionParticleColor>(M);
	Pin(TEXT("rgbIn"),PC);
	Pin(TEXT("alphaIn"),PC,4);
	Code->Code = TEXT(R"(
float2 q=abs(st*2-1);
float d=q.x+q.y;
float a=1-smoothstep(1-clamp(Softness,.01,1),1,d);
return float4(rgbIn.rgb*Gain*(1.4-.7*d),alphaIn*a);
)");
	auto Mask = [&](bool A) {
		auto* C = AddExpr<UMaterialExpressionComponentMask>(M);
		C->Input.Expression = Code;
		C->R = C->G = C->B = !A;
		C->A = A;
		return C;
	};
	M->GetEditorOnlyData()->EmissiveColor.Expression = Mask(false);
	M->GetEditorOnlyData()->Opacity.Expression = Mask(true);
	M->PostEditChange();
	SaveAsset(Pkg,M);
}
#endif

void EnsureAssets()
{
#if WITH_EDITOR
	if (!GIsEditor || IsRunningCommandlet()) return;
	if (FParse::Param(FCommandLine::Get(),TEXT("StormAssets"))) BuildStormMaster();
	if (FParse::Param(FCommandLine::Get(),TEXT("FXSquareFire")))
	{
		BuildSquareMaster(true);
		BuildSquareMaster(false);
	}
	if (!CastRune())
	{
		UPackage* Pkg = CreatePackage(RunePackage);
		Pkg->FullyLoad();
		UMaterial* M = BuildUnitMaterial(Pkg, TEXT("M_VFX_CastRune1"), RF_Public | RF_Standalone, true, true);
		SaveAsset(Pkg, M);
		CachedRune = M;
	}
	if (!LoadObject<UMaterialInterface>(nullptr, SplatObject, nullptr, LOAD_NoWarn | LOAD_Quiet))
	{
		UPackage* Pkg = CreatePackage(SplatPackage);
		Pkg->FullyLoad();
		UMaterial* M = BuildSplat(Pkg, TEXT("M_SpellFacet1"), RF_Public | RF_Standalone);
		SaveAsset(Pkg, M);
	}
	if (!LoadObject<UMaterialInterface>(nullptr, TileObject, nullptr, LOAD_NoWarn | LOAD_Quiet))
	{
		UPackage* Pkg = CreatePackage(TilePackage);
		Pkg->FullyLoad();
		UMaterial* M = BuildPaintedTile(Pkg, TEXT("M_PaintedTile6"), RF_Public | RF_Standalone);
		SaveAsset(Pkg, M);
	}
	if (!LoadObject<UMaterialInterface>(nullptr, GlowObject, nullptr, LOAD_NoWarn | LOAD_Quiet))
	{
		UPackage* Pkg = CreatePackage(GlowPackage);
		Pkg->FullyLoad();
		UMaterial* M = BuildHighlight(Pkg, TEXT("M_TileHighlight2"), RF_Public | RF_Standalone);
		SaveAsset(Pkg, M);
	}
	if (!LoadObject<UMaterialInterface>(nullptr, AimRingObject, nullptr, LOAD_NoWarn | LOAD_Quiet))
	{
		UPackage* Pkg = CreatePackage(AimRingPackage);
		Pkg->FullyLoad();
		UMaterial* M = BuildAimRing(Pkg, TEXT("M_AoETargetRing"), RF_Public | RF_Standalone);
		SaveAsset(Pkg, M);
	}
	if (!LoadObject<UMaterialInterface>(nullptr, FieldObject, nullptr, LOAD_NoWarn | LOAD_Quiet))
	{
		UPackage* Pkg = CreatePackage(FieldPackage);
		Pkg->FullyLoad();
		UMaterial* M = BuildField(Pkg, TEXT("M_TileField7"), RF_Public | RF_Standalone);
		SaveAsset(Pkg, M);
	}
	if (!LoadObject<UMaterialInterface>(nullptr, PuppetObject, nullptr, LOAD_NoWarn | LOAD_Quiet))
	{
		UPackage* Pkg = CreatePackage(PuppetPackage);
		Pkg->FullyLoad();
		UMaterial* M = BuildUnitMaterial(Pkg, TEXT("M_Puppet3"), RF_Public | RF_Standalone, false);
		SaveAsset(Pkg, M);
	}
	if (!LoadObject<UMaterialInterface>(nullptr, RingObject, nullptr, LOAD_NoWarn | LOAD_Quiet))
	{
		UPackage* Pkg = CreatePackage(RingPackage);
		Pkg->FullyLoad();
		UMaterial* M = BuildUnitMaterial(Pkg, TEXT("M_UnitRing1"), RF_Public | RF_Standalone, true);
		SaveAsset(Pkg, M);
	}
	if (!LoadObject<UMaterialInterface>(nullptr, PixelObject, nullptr, LOAD_NoWarn | LOAD_Quiet))
	{
		UPackage* Pkg = CreatePackage(PixelPackage);
		Pkg->FullyLoad();
		UMaterial* M = BuildPixelUnits(Pkg, TEXT("PP_InkScenery2"), RF_Public | RF_Standalone);
		SaveAsset(Pkg, M);
	}
	// the UI serif: built from RawAssets/Fonts/Marcellus-Regular.ttf (SIL Open Font License) when it's there
	const FString Ttf = FPaths::ProjectDir() / TEXT("RawAssets/Fonts/Marcellus-Regular.ttf");
	if (!LoadObject<UFont>(nullptr, FontObject, nullptr, LOAD_NoWarn | LOAD_Quiet) && FPaths::FileExists(Ttf))
	{
		TArray<uint8> Bytes;
		if (FFileHelper::LoadFileToArray(Bytes, *Ttf))
		{
			UPackage* FacePkg = CreatePackage(FacePackage);
			FacePkg->FullyLoad();
			UFontFace* Face = NewObject<UFontFace>(FacePkg, TEXT("FF_Marcellus"), RF_Public | RF_Standalone);
			Face->InitializeFromBulkData(Ttf, EFontHinting::Default, Bytes.GetData(), Bytes.Num());
			SaveAsset(FacePkg, Face);

			UPackage* FontPkg = CreatePackage(FontPackage);
			FontPkg->FullyLoad();
			UFont* Font = NewObject<UFont>(FontPkg, TEXT("F_Marcellus"), RF_Public | RF_Standalone);
			Font->FontCacheType = EFontCacheType::Runtime;
			Font->LegacyFontSize = 40;
			FTypefaceEntry Entry;
			Entry.Name = TEXT("Regular");
			Entry.Font = FFontData(Face);
			Font->CompositeFont.DefaultTypeface.Fonts.Add(Entry);
			SaveAsset(FontPkg, Font);
			CachedFont.Reset(Font);
		}
	}
#endif
}
} // namespace SFMaterials
