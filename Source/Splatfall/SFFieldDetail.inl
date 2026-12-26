// One non-pickable section per element. Vertex colour carries height and facet shade.
namespace SFFieldDetail
{
struct FPlumes
{
	using V = FVector;
	TArray<V> Positions;
	TArray<int32> Indices;
	TArray<FColor> Colours;

	// Red and green are local flame coordinates. Blue offsets the flow per tongue.
	void Tongue(V Base, V Side, V Rise, uint8 Seed)
	{
		if (Rise.Z < 1.) return;
		const int32 I=Positions.Num();
		Positions.Append({Base-Side,Base+Side,Base+Rise+Side,Base+Rise-Side});
		Colours.Append({FColor(0,0,Seed),FColor(0,255,Seed),FColor(255,255,Seed),FColor(255,0,Seed)});
		Indices.Append({I,I+1,I+2,I,I+2,I+3,I,I+2,I+1,I,I+3,I+2});
	}

	void Shard(V Base, V Lean, double Height, double Radius, float Phase)
	{
		if (Height < 1.) return;
		constexpr int32 Sides=4, Rings=2;
		V Previous[Sides];
		float Low = 0.f;
		for (int32 J=0; J<=Rings; ++J)
		{
			const float U = J==0 ? 0.f : J==1 ? .64f : 1.f;
			const double Width = Radius * (J==0 ? 1. : J==1 ? .79 : 0.);
			const V Center = Base + V(0,0,Height*U) + Lean*(U*U);
			V Ring[Sides];
			for (int32 I=0; I<Sides; ++I)
			{
				const float A=2.f*PI*I/Sides + Phase;
				Ring[I] = Center + V(FMath::Cos(A), FMath::Sin(A),0)*Width;
			}
			if (J)
			{
				for (int32 I=0; I<Sides; ++I)
				{
					const int32 K=(I+1)%Sides, Start=Positions.Num();
					const uint8 Shade=uint8(128+115*FMath::Cos(Phase+2.f*PI*I/Sides));
					const FColor A(uint8(Low*255),Shade,0), B(uint8(U*255),Shade,0);
					Positions.Append({Previous[I],Previous[K],Ring[K],Ring[I]});
					Colours.Append({A,A,B,B});
					Indices.Append({Start,Start+2,Start+1});
					if (J<Rings) Indices.Append({Start,Start+3,Start+2});
				}
			}
			for (int32 I=0; I<Sides; ++I) Previous[I]=Ring[I];
			Low=U;
		}
	}

	void Submit(UProceduralMeshComponent* Surface, int32 Section)
	{
		const FProcMeshSection* Old=Surface->GetProcMeshSection(Section);
		if (!Positions.Num())
		{
			if (Old && Old->ProcVertexBuffer.Num()) Surface->ClearMeshSection(Section);
			return;
		}
		if (Old && Old->ProcVertexBuffer.Num()==Positions.Num())
			Surface->UpdateMeshSection(Section,Positions,TArray<V>(),TArray<FVector2D>(),Colours,TArray<FProcMeshTangent>());
		else
			Surface->CreateMeshSection(Section,Positions,Indices,TArray<V>(),TArray<FVector2D>(),Colours,TArray<FProcMeshTangent>(),false);
	}
};
}

void ASFBattleManager::UpdateFieldDetail(float Dt, bool bChanged)
{
	if (!FieldDetail) return;
	DetailTime += Dt;
	if (!bChanged && (!bLiveCoals || DetailTime < 1.f/30.f)) return;
	DetailTime = 0.f;
	const float Clock = GetWorld()->GetTimeSeconds();
	const int32 Count = sf::W*sf::D;
	int32 Lit=0;
	const float Scale = TileSize / 100.f;
	SFFieldDetail::FPlumes Flames, Frost;
	const auto* Cam=UGameplayStatics::GetPlayerCameraManager(this,0);
	const FVector CameraRight=FRotator(0,Cam ? Cam->GetCameraRotation().Yaw+90 : 90,0).Vector();
	const sf::Battle* Board=&Battle;
#if !UE_BUILD_SHIPPING
	if (LabFireBoard) Board=LabFireBoard.Get();
#endif
	for (int32 K=0; K<Count; ++K)
	{
		const int32 X=K%sf::W, Z=K/sf::W;
		const auto& Tile=Board->tiles[Z][X];
		const float Burn=Tile.fireball && Board->FieldAt(X,Z)==sf::Field::Fire ? .45f+.15f*Tile.fieldTurns : 0.f;
		if (Burn<=0 && FieldStr[K]<=0.f && (!bChanged || FieldStr[K+Count]<=0.f)) continue;
		const FVector P=TileTop(X,Z)+FVector(0,0,1.4);
		FRandomStream R(SFVariation::Roll(DetailSeed,X,Z,15));
		auto Coverage = [&](int32 Idx, const FVector& Offset) {
			if (Idx==K && Burn>0) return Burn;
			const FVector3f& W=FieldWaves[Idx];
			if (W.Z<0.f) return FieldStr[Idx];
			const float D=FVector2D(W.X+Offset.X/TileSize,W.Y+Offset.Y/TileSize).Size();
			const float T=FMath::Clamp((W.Z-D+.03f)*4.f,0.f,1.f);
			return FieldStr[Idx]*(FieldTarget[Idx]>0.f ? T : 1.f-T);
		};
		if (Burn>0 || FieldStr[K]>0.f)
		{
			const float Spin=R.FRandRange(0.f,6.f);
			for (int32 I=0; I<6; ++I)
			{
				const float Angle=Spin+I*2.4f;
				const float Radius=Scale*R.FRandRange(16.f,34.f);
				const FVector Off=FVector(FMath::Cos(Angle),FMath::Sin(Angle),0)*Radius;
				const float T=Clock*(5.f+I*.41f)+Angle;
				const float Size=Coverage(K,Off)*Scale*(.76f+.18f*FMath::Sin(T)+.12f*FMath::Sin(2.3f*T));
				const float H=R.FRandRange(48.f,82.f)*Size;
				const FVector Rise=FVector(7+4*FMath::Cos(T),3*FMath::Sin(T),0)*Size+FVector(0,0,H);
				const float Width=R.FRandRange(13.f,21.f)*Size;
				Flames.Tongue(P+Off,CameraRight*Width,Rise,R.RandRange(0,255));
			}
			if (Lit<HeatLights.Num())
			{
				auto* Lamp=HeatLights[Lit++].Get();
				Lamp->SetRelativeLocation(P+FVector(0,0,33*Scale));
				Lamp->SetIntensity(Coverage(K,FVector::ZeroVector)*Scale*Scale*(13.f+3.f*FMath::Sin(Clock*9+Spin)));
			}
		}
		if (!bChanged || FieldStr[K+Count]<=0.f || !Battle.tiles[Z][X].water) continue;
		for (const FIntPoint Side : {FIntPoint(1,0), FIntPoint(-1,0), FIntPoint(0,1), FIntPoint(0,-1)})
		{
			const int32 A=X+Side.X, B=Z+Side.Y;
			const auto* Other=Battle.TileAt(A,B);
			if (Other && (Other->bridge || (Other->water && FieldTarget[Count+sf::Battle::Key(A,B)]>0.f))) continue;
			const FVector Out(Side.X,Side.Y,0), Along(-Side.Y,Side.X,0);
			FRandomStream EdgeDice(SFVariation::Roll(DetailSeed,X,Z,20+Side.X+3*Side.Y));
			const float Position=EdgeDice.FRandRange(-28.f,28.f);
			for (int32 I=-1; I<=1; ++I)
			{
				const FVector Off=(Out*40+Along*(Position+I*7))*Scale;
				const float Strength=Coverage(K+Count,Off)*Scale;
				const float H=EdgeDice.FRandRange(12.f,22.f)*(I ? .58f : 1.f);
				Frost.Shard(P+Off,(Along*I-Out)*4*Strength,H*Strength,4.5f*Strength,Position+I);
			}
		}
	}
	for (; Lit<HeatLights.Num(); ++Lit) HeatLights[Lit]->SetIntensity(0.f);
	bLiveCoals=Flames.Positions.Num()>0;
	Flames.Submit(FieldDetail,0);
	if (bChanged) Frost.Submit(FieldDetail,1);
}
