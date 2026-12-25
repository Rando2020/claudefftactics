#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "GameFramework/GameModeBase.h"
#include "GameFramework/HUD.h"
#include "TacticalPlayerController.h"
#include "TacticalTrajectoryComponent.h"
#include "SFAimArena.generated.h"

class UInstancedStaticMeshComponent;
class UMaterialInterface;
class UStaticMesh;
class USpellFXComponent;

// A plain test board for aiming: steps, pillars to ricochet off, dummies and a gravity well. It uses none of the battle
// code, so aiming can be tested alone. Drop it in any level, or start the game with ASFAimGameMode and it spawns itself.
UCLASS()
class SPLATFALL_API ASFAimArena : public AActor
{
	GENERATED_BODY()

public:
	ASFAimArena();
	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;

	UFUNCTION(BlueprintCallable, Category = "Aim arena")
	void SetSpell(int32 Index); // 0 lob, 1 ricochet, 2 lob through the gravity well
	UFUNCTION(BlueprintCallable, Category = "Aim arena")
	void CycleBlast();
	void Hover(const FVector& World);
	void Fire();
	int32 GetSpell() const { return Spell; }
	const FString& GetReport() const { return Report; }

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Aim arena")
	TObjectPtr<UTacticalTrajectoryComponent> Aim;
	// Niagara and MetaSound slots for the test spells
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Aim arena")
	TObjectPtr<USpellFXComponent> FX;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Aim arena", meta = (ClampMin = "0", ClampMax = "12"))
	int32 RicochetBounces = 3;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Aim arena")
	FIntPoint CasterTile = FIntPoint(1, 5);
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Aim arena")
	TArray<FIntPoint> Dummies = {FIntPoint(8, 5), FIntPoint(9, 9), FIntPoint(5, 1)};
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Aim arena")
	TArray<FIntPoint> Pillars = {FIntPoint(6, 7), FIntPoint(10, 3), FIntPoint(3, 9), FIntPoint(7, 2)};
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Aim arena")
	FIntPoint WellTile = FIntPoint(5, 7);

private:
	static constexpr int32 Side = 12;
	float TopOf(FIntPoint Tile) const;
	FVector TileWorld(FIntPoint Tile) const;
	bool OnBoard(FIntPoint Tile) const { return Tile.X >= 0 && Tile.Y >= 0 && Tile.X < Side && Tile.Y < Side; }
	void AimAgain();
	UFUNCTION()
	void HandleLanded(const FSpellImpact& Impact);

	FSpellBoard Board;
	int32 Spell = 0;
	FIntPoint Target = FIntPoint(-1, -1);
	FString Report;

	// -AimTest on the command line plays every spell at several tiles, checks preview against landing and the time rules,
	// saves a picture of each aim, logs the result and quits.
	void TestStep();
	void Check(bool bOk, const FString& What);
	bool bTesting = false, bShotLanded = false;
	int32 TestCase = -1, Passed = 0, Failed = 0;
	double TestNext = 0.0;
	FSpellImpact Expected, Landed;

	UPROPERTY(Transient)
	TObjectPtr<UStaticMesh> CubeMesh;
	UPROPERTY(Transient)
	TObjectPtr<UStaticMesh> CylinderMesh;
	UPROPERTY(Transient)
	TObjectPtr<UMaterialInterface> BaseMaterial;
	UPROPERTY(Transient)
	TArray<TObjectPtr<UInstancedStaticMeshComponent>> Blocks;
};

UCLASS()
class SPLATFALL_API ASFAimController : public ATacticalPlayerController
{
	GENERATED_BODY()

public:
	virtual void PlayerTick(float DeltaTime) override;
	ASFAimArena* Arena();

private:
	TWeakObjectPtr<ASFAimArena> CachedArena;
	bool bFramed = false;
};

UCLASS()
class SPLATFALL_API ASFAimHUD : public AHUD
{
	GENERATED_BODY()

public:
	virtual void DrawHUD() override;
};

UCLASS()
class SPLATFALL_API ASFAimGameMode : public AGameModeBase
{
	GENERATED_BODY()

public:
	ASFAimGameMode();
	virtual void StartPlay() override;
};
