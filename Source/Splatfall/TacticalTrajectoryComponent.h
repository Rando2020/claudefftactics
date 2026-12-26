#pragma once

#include "CoreMinimal.h"
#include "Components/SceneComponent.h"
#include "Core/SFTrajectory.h"
#include "TacticalTrajectoryComponent.generated.h"

class UInstancedStaticMeshComponent;
class UMaterialInstanceDynamic;
class USplineComponent;
class UStaticMesh;
class UStaticMeshComponent;

UENUM(BlueprintType)
enum class ESpellPath : uint8
{
	Lob,  // a ballistic arc onto the target
	Bolt  // level flight that can ricochet off walls
};

UENUM(BlueprintType)
enum class ESpellPathEnd : uint8
{
	Ground,
	Wall,
	Unit,
	Spent, // ran out of range or time
	Lost   // left the board
};

// The board as tile columns. Tops holds Width * Depth heights in cm above the origin, row by row, scenery included.
USTRUCT(BlueprintType)
struct FSpellBoard
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Spell")
	FVector Origin = FVector::ZeroVector; // the middle of the board
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Spell")
	int32 Width = 0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Spell")
	int32 Depth = 0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Spell")
	float TileSize = 100.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Spell")
	TArray<float> Tops;

	bool IsUsable() const { return Width > 0 && Depth > 0 && TileSize > 1.f && Tops.Num() == Width * Depth; }
};

USTRUCT(BlueprintType)
struct FSpellBody
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Spell")
	int32 Id = -1;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Spell")
	FVector Center = FVector::ZeroVector;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Spell")
	float Radius = 40.f;
};

USTRUCT(BlueprintType)
struct FGravityWell
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Spell")
	FVector Center = FVector::ZeroVector;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Spell", meta = (ClampMin = "1"))
	float Radius = 350.f;
	// Acceleration at the centre in cm/s2. It fades to nothing at the rim. Negative pushes away.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Spell")
	float Pull = 2600.f;
};

USTRUCT(BlueprintType)
struct FSpellImpact
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Spell")
	ESpellPathEnd End = ESpellPathEnd::Lost;
	UPROPERTY(BlueprintReadOnly, Category = "Spell")
	FIntPoint Tile = FIntPoint(-1, -1);
	UPROPERTY(BlueprintReadOnly, Category = "Spell")
	FVector Location = FVector::ZeroVector;
	UPROPERTY(BlueprintReadOnly, Category = "Spell")
	int32 UnitId = -1;
	UPROPERTY(BlueprintReadOnly, Category = "Spell")
	int32 Bounces = 0;
	UPROPERTY(BlueprintReadOnly, Category = "Spell")
	TArray<FIntPoint> Blast; // the tiles the burst covers
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FSpellLanded, const FSpellImpact&, Impact);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FSpellAimed, const FSpellImpact&, Impact, float, PathLength);
DECLARE_DYNAMIC_MULTICAST_DELEGATE(FSpellAimCleared);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FSpellLaunched, FVector, From);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FSpellBounced, FVector, Location, int32, BounceNumber);

// Aims a spell: solves its path once, draws it with a ring on the tiles it will hit, and replays that same path on launch.
// It needs only a board description, so it works in any level. It decides nothing about damage; listen to OnLanded.
// Sounds and Niagara effects belong to USpellFXComponent, which listens to these events.
UCLASS(ClassGroup = (Splatfall), meta = (BlueprintSpawnableComponent))
class SPLATFALL_API UTacticalTrajectoryComponent : public USceneComponent
{
	GENERATED_BODY()

public:
	UTacticalTrajectoryComponent();
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

	UFUNCTION(BlueprintCallable, Category = "Splatfall|Spell")
	void SetBoard(const FSpellBoard& InBoard);
	UFUNCTION(BlueprintCallable, Category = "Splatfall|Spell")
	void SetBodies(const TArray<FSpellBody>& InBodies);

	// Solves and shows the path. Returns false, and shows nothing, if there is no path. Ignored while a spell is flying.
	UFUNCTION(BlueprintCallable, Category = "Splatfall|Spell")
	bool AimAt(FVector From, FVector To);
	// Shows a plain arc that ignores scenery, for a spell whose flight is already animated elsewhere. No ring, no launch.
	UFUNCTION(BlueprintCallable, Category = "Splatfall|Spell")
	void ShowArc(FVector From, FVector To, float Rise, float Seconds);
	UFUNCTION(BlueprintCallable, Category = "Splatfall|Spell")
	bool Launch();
	UFUNCTION(BlueprintCallable, Category = "Splatfall|Spell")
	void Clear();

	UFUNCTION(BlueprintPure, Category = "Splatfall|Spell")
	bool IsFlying() const { return bFlying; }
	UFUNCTION(BlueprintPure, Category = "Splatfall|Spell")
	const FSpellImpact& GetImpact() const { return Impact; }
	// The previewed path, for Blueprint effects that want to follow it.
	UFUNCTION(BlueprintPure, Category = "Splatfall|Spell")
	USplineComponent* GetSpline() const { return Spline; }

	UFUNCTION(BlueprintPure, Category = "Splatfall|Spell")
	TArray<FVector> GetPathPoints() const;
	// From the centre to the outer edge of the blast, in cm.
	UFUNCTION(BlueprintPure, Category = "Splatfall|Spell")
	float BlastRadiusCm() const { return (FMath::Max(BlastRadius, 0) + .5f) * Board.TileSize; }
	// Hides the plain dots until the next aim, for a caller that draws the path itself.
	UFUNCTION(BlueprintCallable, Category = "Splatfall|Spell")
	void ShowDots(bool bShow);

	UPROPERTY(BlueprintAssignable, Category = "Splatfall|Spell")
	FSpellAimed OnAimed;
	UPROPERTY(BlueprintAssignable, Category = "Splatfall|Spell")
	FSpellAimCleared OnCleared;
	UPROPERTY(BlueprintAssignable, Category = "Splatfall|Spell")
	FSpellLaunched OnLaunched;
	UPROPERTY(BlueprintAssignable, Category = "Splatfall|Spell")
	FSpellLanded OnLanded;
	UPROPERTY(BlueprintAssignable, Category = "Splatfall|Spell")
	FSpellBounced OnBounced;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Path")
	ESpellPath Path = ESpellPath::Lob;
	// Lob: how far it rises above the straight line to the target, in cm.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Path", meta = (ClampMin = "0"))
	float LobRise = 220.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Path", meta = (ClampMin = "0.05"))
	float LobSeconds = .8f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Path", meta = (ClampMin = "1"))
	float BoltSpeed = 1400.f;
	// Bolt: total distance in cm, bounces included. 0 means until it hits something.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Path", meta = (ClampMin = "0"))
	float BoltRange = 1500.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Path", meta = (ClampMin = "0", ClampMax = "12"))
	int32 MaxBounces = 0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Path", meta = (ClampMin = "0", ClampMax = "1"))
	float SpeedKept = .9f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Path")
	TArray<FGravityWell> Wells;
	// Tiles out from the centre: 0 is one tile, 1 is a cross of five.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Path", meta = (ClampMin = "0", ClampMax = "6"))
	int32 BlastRadius = 1;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Look")
	FLinearColor PrimaryColor = FLinearColor(1.f, .42f, .08f);
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Look")
	FLinearColor SecondaryColor = FLinearColor(1.f, .86f, .45f);
	// The path turns this colour when the shot would leave the board.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Look")
	FLinearColor MissColor = FLinearColor(1.f, .06f, .05f);
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Look", meta = (ClampMin = "5"))
	float DotSpacing = 28.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Look", meta = (ClampMin = "1"))
	float DotSize = 9.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Debug")
	bool bShowDebug = false;

private:
	sf::ShotGrid Grid() const;
	sf::V3 ToBoard(const FVector& World) const;
	FVector ToWorld(const sf::V3& P) const;
	bool EnsureVisuals();
	void DrawPath();
	void DrawRing();
	void DrawDebug() const;

	FSpellBoard Board;
	TArray<FSpellBody> Bodies;
	sf::ShotPath Solved;
	sf::ShotPlayback Playback;
	FSpellImpact Impact;
	FVector ArcFrom = FVector::ZeroVector, ArcTo = FVector::ZeroVector;
	bool bArcShown = false;
	bool bFlying = false;

	UPROPERTY(Transient)
	TObjectPtr<UStaticMesh> SphereMesh;
	UPROPERTY(Transient)
	TObjectPtr<UStaticMesh> PlaneMesh;
	UPROPERTY(Transient)
	TObjectPtr<USplineComponent> Spline;
	UPROPERTY(Transient)
	TObjectPtr<UInstancedStaticMeshComponent> Dots;
	UPROPERTY(Transient)
	TObjectPtr<UInstancedStaticMeshComponent> Markers; // ricochets and gravity wells, kept when an effect replaces the dots
	UPROPERTY(Transient)
	TObjectPtr<UInstancedStaticMeshComponent> Ring;
	UPROPERTY(Transient)
	TObjectPtr<UStaticMeshComponent> Projectile;
	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> DotLook;
	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> RingLook;
};
