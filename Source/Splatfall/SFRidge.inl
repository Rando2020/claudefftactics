// Ember Ridge flora and showers, plus wet ground on every map. Gameplay and tile legality live in SFCore.
namespace SFRidge
{
struct FBatch
{
	TArray<FVector> Points;
	TArray<FVector2D> UV;
	TArray<FColor> Colors;
	TArray<int32> Tri;
	void Card(FVector C, FVector R, FVector U, FColor Tint)
	{
		int32 I=Points.Num();
		Points.Append({C-R-U,C+R-U,C+R+U,C-R+U});
		UV.Append({FVector2D(0,1),FVector2D(1,1),FVector2D(1,0),FVector2D(0,0)});
		for (int32 J=0; J<4; ++J) Colors.Add(Tint);
		Tri.Append({I,I+1,I+2,I,I+2,I+3,I,I+2,I+1,I,I+3,I+2});
	}
};
}

void ASFBattleManager::BuildRidge(UMaterialInterface* Mat)
{
	UTexture2D* Flora=SFArt::Load(TEXT("Flora/EmberRidge"),true);
	UTexture2D* Atlas=SFRidge::Frames();
	if (!Flora || !Atlas)
	{
		UE_LOG(LogTemp,Warning,TEXT("Ember Ridge sprite sheets unavailable, using base fields"));
		return;
	}
	RidgeRain.Initialize(DetailSeed);
	RidgeCards=NewObject<UProceduralMeshComponent>(this);
	RidgeCards->SetupAttachment(RootComponent);
	RidgeCards->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	RidgeCards->SetCanEverAffectNavigation(false);
	RidgeCards->SetCastShadow(false);
	RidgeCards->SetTranslucentSortPriority(2);
	// Draw puddles under the animated flames, glints and ripples.
	constexpr int32 Kinds[] = {5,9,6,7,8};
	for (int32 I=0; I<5; ++I)
	{
		auto* M=UMaterialInstanceDynamic::Create(Mat,this);
		M->SetScalarParameterValue(TEXT("Kind"),float(Kinds[I]));
		M->SetTextureParameterValue(TEXT("RidgeSheet"),I ? Atlas : Flora);
		RidgeCards->SetMaterial(I,M);
	}
	RidgeCards->RegisterComponent();
	AddInstanceComponent(RidgeCards);
	for (const TCHAR* Name : {TEXT("Flame"),TEXT("Smoke")})
	{
		const FString Path=FString::Printf(TEXT("/Game/Splatfall/VFX/NS_SF_%s.NS_SF_%s"),Name,Name);
		RidgeBursts.Add(LoadObject<UNiagaraSystem>(nullptr,*Path,nullptr,LOAD_NoWarn|LOAD_Quiet));
	}
	UE_LOG(LogTemp,Display,TEXT("Ridge flora %d, atlas %d, Niagara flame %d smoke %d"),!!Flora,!!Atlas,!!RidgeBursts[0],!!RidgeBursts[1]);
}

void ASFBattleManager::RidgeBurst(int32 X,int32 Z,bool bSteam)
{
	if (!RidgeCards || BurstBudget<=0) return;
	if (auto* System=RidgeBursts[bSteam ? 1 : 0].Get())
	{
		--BurstBudget;
		UNiagaraFunctionLibrary::SpawnSystemAtLocation(this,System,TileTop(X,Z)+FVector(0,0,6),
			FRotator::ZeroRotator,FVector(bSteam ? .12f : .18f),true,true,ENCPoolMethod::AutoRelease);
	}
}

void ASFBattleManager::TickRidge(float Dt)
{
	BurstBudget=4;
	ShowerTimer-=Dt;
	if (Splats && ShowerTimer<=0)
	{
		ShowerTimer=.042f;
		for (int32 Z=0; Z<sf::D; ++Z) for (int32 X=0; X<sf::W; ++X)
		{
			if (Battle.tiles[Z][X].field!=sf::Field::Wet) continue;
			const float DX=RidgeRain.FRandRange(-.38f,.38f);
			const float DY=RidgeRain.FRandRange(-.38f,.38f);
			FVector3f P(TileTop(X,Z)/100.f);
			Splats->Add(FSplat(P+FVector3f(DX-.09f,DY,1.74f)).Vel(FVector3f(.3f,0,-5.6f))
				.Lifetime(.30f).Rad(.013f,.006f).Stretch(5.f,1).Color(FLinearColor(.6f,.85f,1.f)).Alpha(.6f).Fade(.03f,.15f));
		}
	}
	auto* Cam=UGameplayStatics::GetPlayerCameraManager(this,0);
	const float Yaw=Cam ? Cam->GetCameraRotation().Yaw : 0.f;
	if (!bRidgeDirty && FMath::Abs(Yaw-RidgeYaw)<.5f) return;
	RidgeYaw=Yaw;
	bRidgeDirty=false;
	const FVector Right=FRotator(0,Yaw+90,0).Vector(), Up=FVector::UpVector;
	const float Scale=TileSize/100.f;
	SFRidge::FBatch B[5];
	for (int32 Z=0; Z<sf::D; ++Z) for (int32 X=0; X<sf::W; ++X)
	{
		const auto& Tile=Battle.tiles[Z][X];
		const FVector C=TileTop(X,Z);
		FRandomStream R(SFVariation::Roll(DetailSeed,X,Z,42));
		const bool Shore=Battle.IsShore(X,Z);
		if (Battle.vegetated && !Tile.water && !Tile.bridge && !Tile.blocked && !Tile.tree && !Tile.crystal &&
			(Shore || Battle.CanIgnite(X,Z)) && Tile.field!=sf::Field::Fire && Tile.field!=sf::Field::Ice)
		{
			const int32 Start=R.RandRange(0,3), Count=R.RandRange(2,4);
			for (int32 J=0; J<Count; ++J)
			{
				const int32 Corner=(Start+J)%4;
				const float DX=(Corner&1 ? 1 : -1)*R.FRandRange(24,41);
				const float DY=(Corner&2 ? 1 : -1)*R.FRandRange(24,41);
				const float H=R.FRandRange(9,16)*Scale;
				const int32 Type=R.RandRange(0,99);
				const int32 Cell=Shore ? R.RandRange(14,15) : Type<50 ? R.RandRange(0,3) :
					Type<65 ? R.RandRange(4,7) : Type<82 ? R.RandRange(8,11) : R.RandRange(12,13);
				const FColor Tint(Cell,R.RandRange(0,255),0,255);
				B[0].Card(C+FVector(DX*Scale,DY*Scale,H*.87f),Right*(J%2 ? H : -H),Up*H,Tint);
			}
		}
		if (Tile.field==sf::Field::Wet)
		{
			B[1].Card(C+Up*1.1,FVector(TileSize*.49,0,0),FVector(0,TileSize*.49,0),FColor::White);
			for (int32 J=0; J<3; ++J)
			{
				const float DX=R.FRandRange(-23,23), DY=R.FRandRange(-23,23);
				const float H=R.FRandRange(9,17)*Scale;
				B[4].Card(C+FVector(DX*Scale,DY*Scale,1.6),FVector(H,0,0),FVector(0,H,0),FColor(0,R.RandRange(0,255),0));
			}
		}
		const int32 L=FieldLayer(Tile.field);
		if (L<0 || L>1 || !Battle.vegetated) continue;
		const int32 K=L*sf::W*sf::D+Z*sf::W+X;
		const FVector3f W=FieldWaves[K];
		if (FieldStr[K]<=0 || (W.Z>=0 && W.Z<FMath::Sqrt(W.X*W.X+W.Y*W.Y))) continue;
		for (int32 J=0; J<(L ? 2 : 3); ++J)
		{
			const float DX=R.FRandRange(-29,29), DY=R.FRandRange(-29,29);
			const float H=(L ? R.FRandRange(6,12) : R.FRandRange(14,23))*Scale;
			B[2+L].Card(C+FVector(DX*Scale,DY*Scale,L ? 5 : H),Right*H*(L ? 1 : .75),Up*H,FColor(0,R.RandRange(0,255),0));
		}
	}
	for (int32 I=0; I<5; ++I)
	{
		auto& S=B[I];
		if (S.Points.IsEmpty()) RidgeCards->ClearMeshSection(I);
		else RidgeCards->CreateMeshSection(I,S.Points,S.Tri,TArray<FVector>(),S.UV,S.Colors,TArray<FProcMeshTangent>(),false);
	}
}
