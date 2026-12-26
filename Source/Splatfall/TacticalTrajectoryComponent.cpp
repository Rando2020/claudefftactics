#include "TacticalTrajectoryComponent.h"

#include "Components/InstancedStaticMeshComponent.h"
#include "Components/SplineComponent.h"
#include "Components/StaticMeshComponent.h"
#include "DrawDebugHelpers.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "SFSplatComponent.h"
#include "UObject/ConstructorHelpers.h"

UTacticalTrajectoryComponent::UTacticalTrajectoryComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	static ConstructorHelpers::FObjectFinder<UStaticMesh> SphereF(TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> PlaneF(TEXT("/Engine/BasicShapes/Plane.Plane"));
	SphereMesh = SphereF.Object;
	PlaneMesh = PlaneF.Object;
}

void UTacticalTrajectoryComponent::EndPlay(const EEndPlayReason::Type Reason)
{
	bFlying = false;
	Clear();
	Super::EndPlay(Reason);
}

// ------------------------------------------------------------------ board
sf::ShotGrid UTacticalTrajectoryComponent::Grid() const
{
	sf::ShotGrid G;
	if (!Board.IsUsable()) return G;
	G.w = Board.Width;
	G.d = Board.Depth;
	G.tile = Board.TileSize;
	G.top = [this](int X, int Z) {
		const int32 I = Z * Board.Width + X;
		return Board.Tops.IsValidIndex(I) ? double(Board.Tops[I]) : 0.;
	};
	return G;
}

sf::V3 UTacticalTrajectoryComponent::ToBoard(const FVector& World) const
{
	const FVector P = World - Board.Origin;
	return {P.X, P.Y, P.Z};
}

FVector UTacticalTrajectoryComponent::ToWorld(const sf::V3& P) const { return Board.Origin + FVector(P.x, P.y, P.z); }

void UTacticalTrajectoryComponent::SetBoard(const FSpellBoard& InBoard)
{
	if (bFlying) return;
	Clear();
	Board = InBoard;
	if (!Board.IsUsable()) Board = FSpellBoard();
}

void UTacticalTrajectoryComponent::SetBodies(const TArray<FSpellBody>& InBodies) { Bodies = InBodies; }

// ------------------------------------------------------------------ aiming
bool UTacticalTrajectoryComponent::AimAt(FVector From, FVector To)
{
	if (bFlying) return false;
	Clear();
	const sf::ShotGrid G = Grid();
	if (!G.top) return false;

	const bool bLob = Path == ESpellPath::Lob;
	sf::Shot Shot = bLob ? sf::Lob(ToBoard(From), ToBoard(To), LobRise, LobSeconds) : sf::Bolt(ToBoard(From), ToBoard(To), BoltSpeed);
	Shot.bounces = MaxBounces;
	Shot.keep = SpeedKept;
	Shot.maxDistance = bLob ? 0. : BoltRange;
	for (const FGravityWell& W : Wells) Shot.wells.push_back({ToBoard(W.Center), W.Radius, W.Pull});
	for (const FSpellBody& B : Bodies) Shot.bodies.push_back({B.Id, ToBoard(B.Center), B.Radius});

	Solved = sf::Solve(Shot, G);
	if (!Solved.Valid()) return false;
	Impact.End = static_cast<ESpellPathEnd>(Solved.end);
	Impact.Tile = FIntPoint(Solved.x, Solved.z);
	Impact.Location = ToWorld(Solved.points.back());
	Impact.UnitId = Solved.body;
	Impact.Bounces = int32(Solved.bounces.size());
	for (const sf::ShotCell& C : sf::BlastCells(G, Solved.x, Solved.z, BlastRadius)) Impact.Blast.Add(FIntPoint(C.x, C.z));
	if (EnsureVisuals())
	{
		DrawPath();
		DrawRing();
	}
	double Length = 0.;
	for (size_t I = 1; I < Solved.points.size(); ++I) Length += FVector::Dist(ToWorld(Solved.points[I - 1]), ToWorld(Solved.points[I]));
	const FSpellImpact Aimed = Impact;
	OnAimed.Broadcast(Aimed, float(Length));
	return true;
}

void UTacticalTrajectoryComponent::ShowArc(FVector From, FVector To, float Rise, float Seconds)
{
	if (bFlying || (bArcShown && ArcFrom.Equals(From, .1) && ArcTo.Equals(To, .1))) return;
	Clear();
	// Any one-tile board will do: a ghost shot never touches it.
	sf::ShotGrid Any;
	Any.w = Any.d = 1;
	Any.top = [](int, int) { return 0.; };
	sf::Shot Shot = sf::Lob(ToBoard(From), ToBoard(To), Rise, Seconds);
	Shot.ghost = true;
	Shot.maxSeconds = FMath::Max(Seconds, .05f);
	Solved = sf::Solve(Shot, Any);
	if (!Solved.Valid()) return;
	bArcShown = true;
	ArcFrom = From;
	ArcTo = To;
	if (EnsureVisuals()) DrawPath();
}

void UTacticalTrajectoryComponent::Clear()
{
	if (bFlying) return;
	const bool bHadPath = Solved.Valid();
	Solved = sf::ShotPath();
	Impact = FSpellImpact();
	bArcShown = false;
	if (IsValid(Dots)) Dots->ClearInstances();
	if (IsValid(Markers)) Markers->ClearInstances();
	if (IsValid(Ring)) Ring->ClearInstances();
	if (IsValid(Spline)) Spline->ClearSplinePoints(true);
	if (IsValid(Projectile)) Projectile->SetVisibility(false);
	if (bHadPath) OnCleared.Broadcast();
}

TArray<FVector> UTacticalTrajectoryComponent::GetPathPoints() const
{
	TArray<FVector> Points;
	Points.Reserve(int32(Solved.points.size()));
	for (const sf::V3& P : Solved.points) Points.Add(ToWorld(P));
	return Points;
}

void UTacticalTrajectoryComponent::ShowDots(bool bShow)
{
	if (IsValid(Dots)) Dots->SetVisibility(bShow);
}

bool UTacticalTrajectoryComponent::Launch()
{
	if (bFlying || bArcShown || !Solved.Valid()) return false;
	Playback = sf::ShotPlayback();
	bFlying = true;
	const FVector Start = ToWorld(Solved.points.front());
	if (EnsureVisuals())
	{
		Projectile->SetWorldLocation(Start);
		Projectile->SetVisibility(true);
	}
	OnLaunched.Broadcast(Start);
	return true;
}

// ------------------------------------------------------------------ drawing
bool UTacticalTrajectoryComponent::EnsureVisuals()
{
	if (IsValid(Dots) && IsValid(Markers) && IsValid(Ring) && IsValid(Spline) && IsValid(Projectile)) return true;
	AActor* Holder = GetOwner();
	if (!IsValid(Holder) || !IsValid(GetWorld()) || !SphereMesh || !PlaneMesh) return false;

	UMaterialInterface* Look = SFMaterials::AimRing();
	if (Look)
	{
		DotLook = UMaterialInstanceDynamic::Create(Look, this);
		RingLook = UMaterialInstanceDynamic::Create(Look, this);
		if (DotLook) DotLook->SetScalarParameterValue(TEXT("Solid"), 1.f);
	}
	auto Prepare = [this](UStaticMeshComponent* C, UStaticMesh* Mesh, UMaterialInterface* Mat) {
		C->SetupAttachment(this);
		C->SetUsingAbsoluteLocation(true);
		C->SetUsingAbsoluteRotation(true);
		C->SetUsingAbsoluteScale(true);
		C->SetStaticMesh(Mesh);
		if (Mat) C->SetMaterial(0, Mat);
		C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		C->SetCastShadow(false);
		C->RegisterComponent();
	};
	Dots = NewObject<UInstancedStaticMeshComponent>(Holder);
	Prepare(Dots, SphereMesh, DotLook);
	Markers = NewObject<UInstancedStaticMeshComponent>(Holder);
	Prepare(Markers, SphereMesh, DotLook);
	Ring = NewObject<UInstancedStaticMeshComponent>(Holder);
	Prepare(Ring, PlaneMesh, RingLook);
	Projectile = NewObject<UStaticMeshComponent>(Holder);
	Prepare(Projectile, SphereMesh, DotLook);
	Projectile->SetWorldScale3D(FVector(.26));
	Projectile->SetVisibility(false);
	Spline = NewObject<USplineComponent>(Holder);
	Spline->SetupAttachment(this);
	Spline->RegisterComponent();
	return true;
}

void UTacticalTrajectoryComponent::DrawPath()
{
	// Bounces must stay sharp, so the spline is made of straight segments between the solved points.
	const TArray<FVector> Points = GetPathPoints();
	Spline->SetSplinePoints(Points, ESplineCoordinateSpace::World, false);
	for (int32 I = 0; I < Points.Num(); ++I) Spline->SetSplinePointType(I, ESplinePointType::Linear, false);
	Spline->UpdateSpline();

	TArray<FTransform> Marks;
	const FVector Scale(DotSize / 100.f);
	const double Spacing = FMath::Max(DotSpacing, 5.f);
	double Next = Spacing, Gone = 0.;
	for (int32 I = 1; I < Points.Num() && Marks.Num() < 400; ++I)
	{
		const double Len = FVector::Dist(Points[I - 1], Points[I]);
		while (Len > 0. && Next <= Gone + Len && Marks.Num() < 400)
		{
			Marks.Emplace(FQuat::Identity, FMath::Lerp(Points[I - 1], Points[I], (Next - Gone) / Len), Scale);
			Next += Spacing;
		}
		Gone += Len;
	}
	Dots->AddInstances(Marks, false, true);
	Marks.Reset();
	for (int32 B : Solved.bounces)
		if (Points.IsValidIndex(B)) Marks.Emplace(FQuat::Identity, Points[B], Scale * 2.6);
	// A gravity well shows as a dotted circle at its rim with a solid middle, so a bent path has a visible reason.
	for (const FGravityWell& W : Wells)
	{
		if (bArcShown) break;
		Marks.Emplace(FQuat::Identity, W.Center, Scale * 4.);
		for (int32 I = 0; I < 40; ++I)
		{
			const double Turn = UE_DOUBLE_TWO_PI * I / 40.;
			Marks.Emplace(FQuat::Identity, W.Center + FVector(FMath::Cos(Turn), FMath::Sin(Turn), 0.) * W.Radius, Scale * .7);
		}
	}
	Markers->AddInstances(Marks, false, true);
	ShowDots(true);
	if (DotLook)
	{
		const bool bMiss = !bArcShown && Impact.End == ESpellPathEnd::Lost;
		DotLook->SetVectorParameterValue(TEXT("PrimaryColor"), bMiss ? MissColor : PrimaryColor);
	}
}

void UTacticalTrajectoryComponent::DrawRing()
{
	const sf::ShotGrid G = Grid();
	if (!G.top || !G.Has(Impact.Tile.X, Impact.Tile.Y)) return;
	TArray<FTransform> Tiles;
	for (const FIntPoint& T : Impact.Blast)
		Tiles.Emplace(FQuat::Identity, ToWorld({G.MidX(T.X), G.MidY(T.Y), G.top(T.X, T.Y) + 4.}), FVector(Board.TileSize / 100.f));
	Ring->AddInstances(Tiles, false, true);
	if (!RingLook) return;
	RingLook->SetVectorParameterValue(TEXT("PrimaryColor"), PrimaryColor);
	RingLook->SetVectorParameterValue(TEXT("SecondaryColor"), SecondaryColor);
	RingLook->SetVectorParameterValue(TEXT("RingCenter"),
		FLinearColor(ToWorld({G.MidX(Impact.Tile.X), G.MidY(Impact.Tile.Y), 0.})));
	RingLook->SetScalarParameterValue(TEXT("BlastRadius"), BlastRadiusCm());
	RingLook->SetScalarParameterValue(TEXT("CoreSize"), Board.TileSize * .5f);
}

void UTacticalTrajectoryComponent::DrawDebug() const
{
#if ENABLE_DRAW_DEBUG
	const UWorld* World = GetWorld();
	if (!IsValid(World)) return;
	for (size_t I = 1; I < Solved.points.size(); ++I)
		DrawDebugLine(World, ToWorld(Solved.points[I - 1]), ToWorld(Solved.points[I]), FColor::Yellow, false, -1.f, 0, 1.5f);
	for (int32 B : Solved.bounces) DrawDebugSphere(World, ToWorld(Solved.points[size_t(B)]), 12.f, 8, FColor::Cyan);
	for (const FSpellBody& B : Bodies) DrawDebugSphere(World, B.Center, B.Radius, 12, FColor::Red);
	for (const FGravityWell& W : Wells) DrawDebugSphere(World, W.Center, W.Radius, 20, FColor::Purple);
	if (Solved.Valid() && !bArcShown)
	{
		DrawDebugSphere(World, Impact.Location, 16.f, 10, FColor::Orange);
		DrawDebugString(World, Impact.Location + FVector(0, 0, 40),
			FString::Printf(TEXT("tile %d,%d  bounces %d  %.2f s"), Impact.Tile.X, Impact.Tile.Y, Impact.Bounces, Solved.Seconds()),
			nullptr, FColor::White, 0.f);
	}
#endif
}

// ------------------------------------------------------------------ flight
void UTacticalTrajectoryComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	// Real time, so the ring keeps moving during a tactical pause.
	if (RingLook && IsValid(GetWorld()))
		RingLook->SetScalarParameterValue(TEXT("Clock"), float(FMath::Fmod(double(GetWorld()->GetRealTimeSeconds()), 1000.)));
	if (bShowDebug) DrawDebug();
	if (!bFlying) return;

	TArray<int32, TInlineAllocator<8>> Hits;
	const bool bDone = Playback.Advance(Solved, DeltaTime, [&Hits](int I) { Hits.Add(I); });
	if (IsValid(Projectile)) Projectile->SetWorldLocation(ToWorld(Solved.At(Playback.now)));
	const int32 Before = int32(Playback.bounce) - Hits.Num();
	for (int32 I = 0; I < Hits.Num(); ++I)
	{
		const FVector Where = ToWorld(Solved.points[size_t(Hits[I])]);
		OnBounced.Broadcast(Where, Before + I + 1);
	}
	if (!bDone) return;
	const FSpellImpact Landed = Impact; // listeners may aim again straight away
	bFlying = false;
	Clear();
	OnLanded.Broadcast(Landed);
}
