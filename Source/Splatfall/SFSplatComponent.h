#pragma once

#include "CoreMinimal.h"
#include "Components/PrimitiveComponent.h"
#include "SFSplatComponent.generated.h"

class UMaterialInterface;
class UFont;

// A colour ramp sampled over a splat's life (fire cools from white-hot to smoke, ice from white to deep blue...).
struct FSplatRamp
{
	int32 Num = 0;
	float T[8] = {};
	FLinearColor C[8];
	FLinearColor Sample(float U) const;
};

// Scripted motion some splats follow instead of (or on top of) plain physics.
enum class ESplatFn : uint8
{
	None,
	Orbit,        // F0 angle, F1 radius, F2 spin; circles Q in XY
	ChargeSpiral, // F0 angle, F1 radius, F2 spin, F3 hand height; spirals inward and up to the caster's hand
	Grow,         // F0 grow time; scales in from nothing
	Sway,         // F0 phase, F1 freq, F2 amount; drifts side to side (snow, motes)
	Vortex,       // F0 angle, F1 radius, F2..4 e1, F5..7 e2; whirlpool around Q on a tilted plane
	Converge,     // F0..2 start; accelerates from start to Q
	ConvergeEase, // F0..2 start; eases out from start to Q (units materialising)
	HealSpiral,   // F0 angle, F1 radius, F2 spin, F3 rise speed
	LevelSpiral,  // F0 angle, F1 radius
	Drift,        // F0 phase; wobbles sideways while rising (dissolve)
};

// One Gaussian splat. Units are metres with Z up (the component scales to centimetres when drawing).
// Radius is the Gaussian sigma; Len stretches it along an axis (velocity or fixed) into an ellipsoid.
struct FSplat
{
	FVector3f P = FVector3f::ZeroVector, V = FVector3f::ZeroVector, G = FVector3f::ZeroVector;
	bool bFacet = false;
	float Drag = 0.f;
	float Age = 0.f, Life = 1.f;
	float R0 = .1f, R1 = -1.f, Rs = 1.f, Len = 1.f;
	uint8 Axis = 0; // 0 round, 1 along velocity, 2 along U
	FVector3f U = FVector3f(0.f, 0.f, 1.f);
	const FSplatRamp* Ramp = nullptr;
	FLinearColor Col = FLinearColor::White;
	float A = 1.f, Fin = .08f, Fout = .6f, Flick = 0.f;
	ESplatFn Fn = ESplatFn::None;
	float F[8] = {};
	FVector3f Q = FVector3f::ZeroVector;

	FSplat() = default;
	explicit FSplat(const FVector3f& At) : P(At) {}
	FSplat& Vel(const FVector3f& In) { V = In; return *this; }
	FSplat& Grav(float Z) { G = FVector3f(0.f, 0.f, Z); return *this; }
	FSplat& Damp(float D) { Drag = D; return *this; }
	FSplat& Lifetime(float L) { Life = L; return *this; }
	FSplat& Delay(float D) { Age = -D; return *this; }
	FSplat& Rad(float A0, float A1 = -1.f) { R0 = A0; R1 = A1; return *this; }
	FSplat& Stretch(float L, uint8 Ax, const FVector3f& Dir = FVector3f(0.f, 0.f, 1.f)) { Len = L; Axis = Ax; U = Dir; return *this; }
	FSplat& WithRamp(const FSplatRamp& R) { Ramp = &R; return *this; }
	FSplat& Color(const FLinearColor& C) { Col = C; Ramp = nullptr; return *this; }
	FSplat& Alpha(float In) { A = In; return *this; }
	FSplat& Fade(float In, float Out) { Fin = In; Fout = Out; return *this; }
	FSplat& Flicker(float In) { Flick = In; return *this; }
	FSplat& Motion(ESplatFn InFn, const FVector3f& Center = FVector3f::ZeroVector) { Fn = InFn; Q = Center; return *this; }
	FSplat& Param(int32 I, float Val) { F[I] = Val; return *this; }
};

// What the render thread draws: centre, axis, sigmas (cm) and HDR colour.
struct FSplatDraw
{
	FVector3f P;
	FVector3f U;
	float SigA, SigB;
	FLinearColor C;
	bool bFacet;
};

// Renders thousands of depth-sorted, camera-facing anisotropic Gaussian splats in one dynamic mesh,
// mirroring the web build's splat renderer. Simulation runs on the game thread; each frame a snapshot
// goes to the scene proxy, which builds sorted quads for every view.
UCLASS(ClassGroup = Splatfall, meta = (BlueprintSpawnableComponent))
class SPLATFALL_API USFSplatComponent : public UPrimitiveComponent
{
	GENERATED_BODY()

public:
	USFSplatComponent();

	void Add(const FSplat& S);
	void AddSpell(FSplat S) { S.bFacet = true; Add(S); }
	int32 Count() const { return Parts.Num(); }
	float Clock() const { return SimTime; }

	UPROPERTY(EditAnywhere, Category = "Splatfall")
	int32 MaxSplats = 30000;

	UPROPERTY(EditAnywhere, Category = "Splatfall")
	TObjectPtr<UMaterialInterface> SplatMaterial;

	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;
	virtual FPrimitiveSceneProxy* CreateSceneProxy() override;
	virtual FBoxSphereBounds CalcBounds(const FTransform& LocalToWorld) const override;
	virtual int32 GetNumMaterials() const override { return 1; }
	virtual UMaterialInterface* GetMaterial(int32 ElementIndex) const override { return SplatMaterial; }
	virtual void GetUsedMaterials(TArray<UMaterialInterface*>& OutMaterials, bool bGetDebugMaterials = false) const override;

private:
	void Simulate(float Dt);
	void PushToRenderer();

	TArray<FSplat> Parts;
	float SimTime = 0.f;
};

namespace SFMaterials
{
// The splat material: translucent, unlit, Gaussian falloff cut into toon bands with an ink rim,
// HDR colour from the vertex UVs, exposure-compensated so spell brightness doesn't swing with the scene.
UMaterialInterface* Splat();
// The stylized board material: brush-painted tops, strata sides with a grass lip, bright tile rims and animated water.
// Colours come in as parameters per terrain kind; TopTex/SideTex let your own tile art take over.
UMaterialInterface* PaintedTile();
// Translucent glowing outline for move / range / area tiles (parameter Color).
UMaterialInterface* TileHighlight();
// The spell aiming ring and path dots. Parameters PrimaryColor, SecondaryColor, RingCenter, BlastRadius (cm), Clock, Solid.
UMaterialInterface* AimRing();
// Splat terrain on a tile (fire, ice, holy ground). Parameter Kind 0/1/2; per-instance Str, centre and neighbours.
UMaterialInterface* TileField();
// The UI serif (Marcellus), or null if it hasn't been built yet.
UFont* SerifFont();
// A rigged character (Sheet, Flash, Tint), and the shadow and team ring under it.
UMaterialInterface* Puppet();
UMaterialInterface* UnitRing();
UMaterialInterface* CastRune();
// Post-process that turns the scenery (custom stencil 1) into outlined pixel-art sprites.
UMaterialInterface* PixelUnits();
// Called once the editor is up: creates and saves the material assets the game needs if they're missing.
void EnsureAssets();
}
