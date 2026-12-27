#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Core/SFCore.h"
#include "Core/SFImpact.h"
#include "SFModel.h"
#include "SFPuppet.h"
#include "SFUnitActor.generated.h"

class UStaticMeshComponent;
class UStaticMesh;
class UMaterialInterface;
class UMaterialInstanceDynamic;

// One unit on the board. If its class has a 3D model (RawAssets/Models/<class>.mdl) that comes first. If it has been rigged (RawAssets/Puppets/<class>.pup) it's the painted drawing itself on a posed
// 2.5D body. Otherwise, if /Game/Splatfall/Characters/SM_<class> exists (for example the
// painterly models exported from the web demo as glTF), it is used; otherwise a primitive figure is built.
UCLASS()
class SPLATFALL_API ASFUnitActor : public AActor
{
	GENERATED_BODY()

public:
	ASFUnitActor();
	virtual void Tick(float DeltaSeconds) override;

	void Setup(const sf::Unit& U, float InHeight);
	// Slides (optional, one per point): glide that step fast and flat, still facing the same way, as on ice.
	void PlayPath(const TArray<FVector>& Points, const TArray<bool>& Slides = TArray<bool>());
	// Knocked along the path: thrown to the first tile, gliding over the rest, still facing the way they stood.
	void PlayShove(const TArray<FVector>& Points, float Force);
	// The body takes a blow travelling along Direction (board space). Force 0..1. bBlocked: shoved into something solid.
	void TakeHit(const FVector2D& Direction, float Force, sf::Blow Blow, bool bBlocked = false);
	void SetFacing(int32 Fx, int32 Fz);
	void Lunge(const FVector& Toward);
	void Leap(const FVector& To, float Seconds = .6f, float Height = 240.f);
	void Flash() { FlashT = 1.f; HurtT = .38f; }
	void SetMood(bool bInWeak, bool bInCheer) { bWeak = bInWeak; bCheer = bInCheer; } // kneel when badly hurt, cheer after a win
	void SetActiveTurn(bool bOn) { bActiveTurn = bOn; }
	void Dodge() { DodgeT = 1.f; }
	void Die();
	void Revive() { DeathT=-1.f; SetActorHiddenInGame(false); SetShown(true); }
	void Cast(float Seconds, bool bEmpowered = false) { CastT = CastDuration = Seconds; bGrandCast = bEmpowered; }
	// The hit reaction this frame, for whatever draws the figure: add Offset (board space), turn by Tilt in
	// world space about the feet, multiply by Scale. All neutral when nothing is happening.
	struct FHitPose { FVector Offset = FVector::ZeroVector; FQuat Tilt = FQuat::Identity; FVector Scale = FVector::OneVector; };
	FHitPose GetHitPose() const;
	const sf::BodyReaction& GetReaction() const { return Reaction; }
	bool IsBusy() const { return Path.Num() > 0 || LungeT >= 0.f || LeapT >= 0.f; }
	FVector Chest() const { return GetActorLocation() + FVector(0, 0, Height * .5f); }
	FVector HeadTop() const { return GetActorLocation() + FVector(0, 0, SpriteTop > 0.f ? SpriteTop : Height + 25.f); }
	float GetHeight() const { return Height; }
	bool IsPlayerSide() const { return bPlayerSide; }
	void SetShown(bool bShow);
	// Points (metres) and colours sampled through the figure, for materialising and dissolving as splats.
	void SplatSamples(TArray<FVector3f>& OutPts, TArray<FLinearColor>& OutCols, int32 Budget = 520) const;

	UPROPERTY(EditAnywhere, Category = "Splatfall")
	float MeshYawOffset = -90.f; // the imported glTF characters face +Y; the game's forward is +X

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Splatfall|Impact", meta = (ClampMin = "0", ClampMax = "2"))
	float HitRecoilScale = 1.f; // how far a blow moves the body; 0 turns the reaction off

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Splatfall|Impact", meta = (ClampMin = "0", ClampMax = "2"))
	float HitLeanScale = 1.f; // how far it tips over

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Splatfall|Impact")
	bool bShowDebug = false; // draws the direction and strength of each blow

	UPROPERTY(VisibleAnywhere, Category = "Splatfall")
	TObjectPtr<USceneComponent> Root;

	UPROPERTY(VisibleAnywhere, Category = "Splatfall")
	TObjectPtr<USceneComponent> Visual; // everything that bobs, lunges and faces

	UPROPERTY()
	TArray<TObjectPtr<UMaterialInstanceDynamic>> Mids;

private:
	void SetupPuppet(const sf::Unit& U);
	void TickPuppet(float DeltaSeconds);
	void SampleModel(ESFAct Act, float T, TArray<float>& Out) const;
	ESFAct PickAct(float& T, float& Rate) const;

	const FSFPuppetData* Rig = nullptr;
	const FSFModelData* Solid = nullptr;
	TArray<float> Bones, BonesTo; // the skeleton now, and where the action wants it
	FSFPose Pose;
	SFPuppet::FFrame Shape;
	UPROPERTY()
	TObjectPtr<UProceduralMeshComponent> Body;
	UPROPERTY()
	TObjectPtr<UStaticMeshComponent> Ring;
	UPROPERTY()
	TObjectPtr<UMaterialInstanceDynamic> BodyMid;
	UPROPERTY()
	TObjectPtr<UMaterialInstanceDynamic> RingMid;
	UPROPERTY()
	TObjectPtr<UStaticMesh> Plane;
	static constexpr float SwingLength = .62f;
	bool bWeak = false, bCheer = false, bActiveTurn = false, bShown = true, bYawSet = false;
	float SpriteTop = 0.f, CmPerPx = .16f, ViewYaw = 26.f, Phase = 0.f, StepClock = 0.f, SwingT = -1.f, DodgeT = 0.f, HurtT = 0.f, RingGlow = 0.f;

	UStaticMeshComponent* AddPart(UStaticMesh* Mesh, const FVector& Loc, const FVector& Scale, const FLinearColor& Color, const FRotator& Rot = FRotator::ZeroRotator);

	UPROPERTY()
	TObjectPtr<UStaticMesh> Cube;
	UPROPERTY()
	TObjectPtr<UStaticMesh> Sphere;
	UPROPERTY()
	TObjectPtr<UStaticMesh> Cylinder;
	UPROPERTY()
	TObjectPtr<UStaticMesh> Cone;
	UPROPERTY()
	TObjectPtr<UMaterialInterface> BaseMaterial;

	TArray<FLinearColor> BaseColors;
	UPROPERTY()
	TArray<TObjectPtr<UStaticMeshComponent>> PartComps;
	bool bPlayerSide = true;
	float Height = 125.f;
	bool bFloat = false;
	float FacingYaw = 0.f;
	int32 LastPoseStep = -1; // held-frame animation: the pose only changes on 12 fps steps
	float Age = 0.f;

	TArray<FVector> Path;
	TArray<bool> PathSlide;
	bool bShoved = false, bThrown = false; // being knocked along Path; still in the air on its first step
	float ShoveForce = 0.f;
	sf::BodyReaction Reaction;
	FVector SegFrom = FVector::ZeroVector;
	float SegT = 0.f;

	FVector LungeDir = FVector::ZeroVector;
	float LungeT = -1.f;

	FVector LeapFrom = FVector::ZeroVector, LeapTo = FVector::ZeroVector;
	float LeapT = -1.f, LeapDur = .6f, LeapHeight = 240.f;

	float FlashT = 0.f;
	bool bGrandCast = false;
	float CastDuration = 1.f;
	float CastT = 0.f;
	float DeathT = -1.f;
};
