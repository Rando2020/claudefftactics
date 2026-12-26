#pragma once

#include "CoreMinimal.h"
#include "UObject/StrongObjectPtr.h"

enum class ESFLook : uint8 { Hybrid, Splat, Painted, Unreal, Studio };
inline const TCHAR* SFLookName(ESFLook Look)
{
	switch (Look)
	{
	case ESFLook::Splat: return TEXT("Splat");
	case ESFLook::Painted: return TEXT("Painted");
	case ESFLook::Unreal: return TEXT("Unreal");
	case ESFLook::Studio: return TEXT("Studio");
	default: return TEXT("Hybrid");
	}
}

class UNiagaraComponent;
class AActor;
class APostProcessVolume;
class ADirectionalLight;
class UPointLightComponent;
class USFSplatComponent;
struct FSplat;
struct FSplatRamp;

// Everything a spell needs to know about the cast. Positions are metres, Z up (UE centimetres / 100).
struct FSFFxHit
{
	int32 Unit = -1;
	FVector3f Feet = FVector3f::ZeroVector;
	float H = 1.25f;
	int32 Tx = 0, Tz = 0;
	bool bMiss = false, bHeal = false;
	FVector3f Chest() const { return Feet + FVector3f(0.f, 0.f, H * .5f); }
};

struct FSFFxCast
{
	FString Id;
	int32 Lv = 1;
	int32 Aoe = 0;
	FString Art;
	FString CasterClass;
	bool bAuthoredImpact = false;
	FVector3f CasterFeet = FVector3f::ZeroVector;
	float CasterH = 1.25f;
	int32 Cx = 0, Cz = 0;
	FVector3f Target = FVector3f::ZeroVector; // top of the clicked tile
	int32 Tx = 0, Tz = 0;
	TArray<FVector3f> AoeTiles;               // area tops (target first)
	TArray<FVector3f> LineTiles;              // shockwave: each tile along the line
	TArray<FIntPoint> LineCoords;
	TArray<FVector3f> PillarTiles;            // sunlance Lv3: empty, dry tiles near the target
	TArray<FSFFxHit> Hits;

	bool WhiteMagic() const;
	FLinearColor WhiteTint() const;
	FVector3f CasterChest() const { return CasterFeet + FVector3f(0.f, 0.f, CasterH * .5f); }
	FVector3f Hand(const FVector3f& Toward) const;
};

// Ported from the web build: every spell is a timeline of Gaussian splat emitters, real lights,
// camera shake, hit-stop and lens fringe, with Land(i) called the moment hit i should connect.
class FSFSpellFX
{
public:
	void Init(AActor* InOwner, USFSplatComponent* InSplats, APostProcessVolume* InPPV, TFunction<void(float)> InShake);
	void Tick(float Dt);
	void DrawCastArt(class UCanvas& Canvas) const;

	// Plays a cast. Land(i) is called when hit i connects. Returns how long the whole thing takes.
	float White(const FSFFxCast& C, float Size, TFunction<void(int32)> Land, TFunction<void()> Ground);
	float Storm(const FSFFxCast& C, float Size, TFunction<void(int32)> Land, TFunction<void()> Ground);
	ESFLook Look = ESFLook::Hybrid;
	bool UsesPaint() const { return Look==ESFLook::Hybrid || Look==ESFLook::Painted; }
	bool UsesSystems() const { return Look!=ESFLook::Splat && Look!=ESFLook::Painted; }
	int32 PrepareCastEffects(FSFFxCast& C, const FString& AbilityId, float Size);
	void RankSeal(const FSFFxCast& C, const FString& AbilityId);
	float Play(const FSFFxCast& C, TFunction<void(int32)> Land);
	float SquareFire(const FSFFxCast& C, float Size, TFunction<void(int32)> Land, TFunction<bool()> Impact);
	void Materialize(const TArray<FVector3f>& Pts, const TArray<FLinearColor>& Cols, float Size, const FVector3f& Feet, bool bPlayer);
	void Dissolve(const TArray<FVector3f>& Pts, const TArray<FLinearColor>& Cols, float Size, const FVector3f& Feet);
	void LevelUp(const FVector3f& Feet);
	float LastChargeSeconds() const { return ChargeSeconds; }
	bool IsIdle() const { return Events.Num() == 0 && Tweens.Num() == 0; }

private:
	struct FEvent { float T; TFunction<void()> Fn; };
	struct FTween { float T0, Dur, Age; TFunction<void(float, float)> Fn; };
	struct FLight
	{
		UPointLightComponent* L = nullptr;
		bool bShadow = false, bActive = false;
		float Age = 0.f, Life = 1.f, I = 10.f, Attack = .04f, Curve = 2.f, Flicker = 0.f;
		TSharedPtr<FVector3f> Follow;
		FVector3f Pos = FVector3f::ZeroVector;
	};
	struct FLightDesc
	{
		FVector3f Pos = FVector3f::ZeroVector;
		TSharedPtr<FVector3f> Follow;
		FLinearColor Color = FLinearColor::White;
		float I = 10.f, Life = 1.f, Attack = .04f, Curve = 2.f, Flicker = 0.f;
		bool bShadow = false;
	};

	// scheduling
	void At(float T, TFunction<void()> Fn) { Events.Add({Now + T, MoveTemp(Fn)}); }
	void During(float T0, float Dur, TFunction<void(float, float)> Fn) { Tweens.Add({Now + T0, Dur, 0.f, MoveTemp(Fn)}); }
	void Flight(float T0, const FVector3f& From, const FVector3f& To, float Dur, float Arc, TFunction<void(const FVector3f&, float, const FVector3f&, float)> Step);

	// world feedback
	FLight* Light(const FLightDesc& D);
	void Shake(float A);
	void HitStop(float Sec);
	void Fringe(float A) { FringeV += A; }
	void DimEnv(float To, float Hold);
	void CamBasis(FVector3f& Right, FVector3f& Up) const;
	TFunction<void(int32)> PaintedLanding(const FSFFxCast& C, TFunction<void(int32)> Land);

	// splat building blocks (same names as the web build)
	void Emit(const FSplat& S);
	void Glyph(const FVector3f& C, float Radius, const FLinearColor& Col, float Life, float Spin = 1.2f);
	void CastingSeal(const FSFFxCast& C, const FLinearColor& Tint, float Dur);
	float Charge(float T, const FSFFxCast& C, const FSplatRamp& Rmp, const FLinearColor& GlyphCol, float Dur);
	void Flash(const FVector3f& P, float R, const FLinearColor& Col, float Life = .14f);
	void Explode(const FVector3f& C, float S);
	void Sparks(const FVector3f& C, const FLinearColor& Col, int32 N = 40, float Sp = 4.f);
	void Dust(const FVector3f& P, int32 N = 8);
	void FireColumn(const FVector3f& C);
	void Scorch(const FVector3f& P, float Sc = 1.f);
	void FrostCircle(const FVector3f& C);
	void Snow(const FVector3f& C);
	void DrawBolt(const TArray<FVector3f>& Pts, float W = .03f, float Life = .16f, bool bGlow = true);
	TArray<FVector3f> BoltPts(const FVector3f& A, const FVector3f& B, int32 Segs, float Jag) const;
	void Crawl(float T, const FVector3f& C, int32 N = 9);
	void RockBurst(const FVector3f& P, int32 N, float S = 1.f, float Up = 1.f);
	void GroundImpact(const FVector3f& P, float S, const FLinearColor& Col);
	void Dome(const FSFFxHit& H, float S);
	void SunImpact(const FVector3f& T, float S);
	void SunDescend(float T0, const FVector3f& T, float S, bool bDeco);

	// spells
	float Fireball(const FSFFxCast& C, TFunction<void(int32)> Land);
	float Frost(const FSFFxCast& C, TFunction<void(int32)> Land);
	float Chain(const FSFFxCast& C, TFunction<void(int32)> Land);
	float Renewal(const FSFFxCast& C, TFunction<void(int32)> Land);
	float Sun(const FSFFxCast& C, TFunction<void(int32)> Land);
	float Sanctuary(const FSFFxCast& C, TFunction<void(int32)> Land);
	float Shockwave(const FSFFxCast& C, TFunction<void(int32)> Land);
	float Leap(const FSFFxCast& C, TFunction<void(int32)> Land);
	float Void(const FSFFxCast& C, TFunction<void(int32)> Land);
	float Hex(const FSFFxCast& C, TFunction<void(int32)> Land);
	float Slam(const FSFFxCast& C, TFunction<void(int32)> Land);
	float Bomb(const FSFFxCast& C, TFunction<void(int32)> Land);
	float Archery(const FSFFxCast& C, TFunction<void(int32)> Land);
	float Melee(const FSFFxCast& C, TFunction<void(int32)> Land);

	TArray<TWeakObjectPtr<UNiagaraComponent>> SpellPool;
	void CastOverlay(float T,const FSFFxCast& C,const FLinearColor& GlyphCol,float Dur);
	void HolyMeshes(const FSFFxCast& C,float Size);
	void SpellBurst(const FString& Package, FVector3f Contact, float Size);
	AActor* Owner = nullptr;
	USFSplatComponent* Splats = nullptr;
	APostProcessVolume* PPV = nullptr;
	TFunction<void(float)> ShakeFn;
	TWeakObjectPtr<ADirectionalLight> SunActor;
	float SunBase = -1.f;
	float EnvDim = 1.f, EnvDimT = 1.f, EnvDimUntil = -1.f;
	float FringeV = 0.f;
	double HitStopEnd = 0.0;
	struct FCastArt
	{
		FVector3f Feet;
		float Height, Start, Duration;
		FLinearColor Tint;
		int32 Row, Rank;
		TStrongObjectPtr<class UMaterialInstanceDynamic> Rune;
	};
	TArray<FCastArt> CastArt;
	float ChargeSeconds = 0.f;
	float Now = 0.f;
	TArray<FEvent> Events;
	TArray<FTween> Tweens;
	TArray<FLight> Lights;
};
