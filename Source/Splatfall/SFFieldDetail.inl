// One non-pickable section per element. Vertex colour carries height and facet shade.
namespace SFFieldDetail
{
struct FPlumes
{
	using V = FVector;
	TArray<V> Positions;
	TArray<int32> Indices;
	TArray<FColor> Colours;

	void Wedge(V Base, V Lean, double Height, double Radius, float Phase, bool bFlame)
	{
		if (Height < 1.) return;
		const int32 Sides = bFlame ? 5 : 4;
		const int32 Rings = bFlame ? 4 : 2;
		V Previous[5];
		float Low = 0.f;
		for (int32 J=0; J<=Rings; ++J)
		{
			const float U = bFlame ? J*.25f : J==0 ? 0.f : J==1 ? .64f : 1.f;
			const double Width = Radius * (bFlame ? (1.-U)*(.85+.56*FMath::Sin(U*PI)) : J==0 ? 1. : J==1 ? .79 : 0.);
			V Center = Base + V(0,0,Height*U) + Lean*(U*U);
			if (bFlame) Center += V(1,-.6,0)*Radius*FMath::Sin(Phase+U*5.f)*U;
			V Ring[5];
			for (int32 I=0; I<Sides; ++I)
			{
				const float A=2.f*PI*I/Sides + (bFlame ? .42f*U : Phase);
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
	for (int32 K=0; K<Count; ++K)
	{
		const int32 X=K%sf::W, Z=K/sf::W;
		if (FieldStr[K]<=0.f && (!bChanged || FieldStr[K+Count]<=0.f)) continue;
		const FVector P=TileTop(X,Z)+FVector(0,0,1.4);
		FRandomStream R(SFVariation::Roll(DetailSeed,X,Z,15));
		auto Coverage = [&](int32 Idx, const FVector& Offset) {
			const FVector3f& W=FieldWaves[Idx];
			if (W.Z<0.f) return FieldStr[Idx];
			const float D=FVector2D(W.X+Offset.X/TileSize,W.Y+Offset.Y/TileSize).Size();
			const float T=FMath::Clamp((W.Z-D+.03f)*4.f,0.f,1.f);
			return FieldStr[Idx]*(FieldTarget[Idx]>0.f ? T : 1.f-T);
		};
		if (FieldStr[K]>0.f)
		{
			const float Spin=R.FRandRange(0.f,6.f);
			for (int32 I=0; I<8; ++I)
			{
				const float Angle=Spin+I*2.4f;
				const float Radius=Scale*R.FRandRange(22.f,39.f);
				const FVector Off=FVector(FMath::Cos(Angle),FMath::Sin(Angle),0)*Radius;
				const float T=Clock*(5.f+I*.41f)+Angle;
				const float Size=Coverage(K,Off)*Scale*(.76f+.18f*FMath::Sin(T)+.12f*FMath::Sin(2.3f*T));
				Flames.Wedge(P+Off,FVector(5+6*FMath::Cos(T),4*FMath::Sin(T),0)*Size,
					R.FRandRange(23.f,48.f)*Size,R.FRandRange(5.f,9.f)*Size,T,true);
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
				Frost.Wedge(P+Off,(Along*I-Out)*4*Strength,H*Strength,4.5f*Strength,Position+I,false);
			}
		}
	}
	for (; Lit<HeatLights.Num(); ++Lit) HeatLights[Lit]->SetIntensity(0.f);
	bLiveCoals=Flames.Positions.Num()>0;
	Flames.Submit(FieldDetail,0);
	if (bChanged) Frost.Submit(FieldDetail,1);
}
