// Board-local, flat-shaded geometry. One section per pigment, no physics or click targets.
namespace SFEnvironment
{
struct FSection
{
	TArray<FVector> Points, Normals;
	TArray<int32> Indices;
};

struct FKit
{
	using V = FVector;
	enum EInk { Bark, Wood, Grain, Pine, Leaf, Lime, Snow, Slate, Shale, Chalk, Moss, Brass, Jade, Aqua, Light, Iron, Reed, Straw, WetStone, Ochre, InkCount };
	FSection Parts[InkCount];
	FRandomStream Dice{7821};
	bool Winter, Abbey;

	FKit(bool bWinter, bool bAbbey) : Winter(bWinter), Abbey(bAbbey) {}

	void Face(V A, V B, V C, V Inside, int32 Ink)
	{
		V N = V::CrossProduct(B-A, C-A).GetSafeNormal();
		if (N.IsNearlyZero()) return;
		if (V::DotProduct(N, A-Inside) < 0) { Swap(B,C); N = -N; }
		FSection& S = Parts[Ink];
		const int32 Start = S.Points.Num();
		S.Points.Append({A,B,C});
		S.Normals.Append({N,N,N});
		S.Indices.Append({Start,Start+2,Start+1});
	}

	// Join two horizontal rings, permitting eccentric tips and broken profiles.
	void Band(V P, V Q, V Size, float Ratio, int32 Ink, int32 Sides = 7, float Rough = 0.f, float Phase = 0.f)
	{
		V A[12], B[12];
		check(Sides >= 3 && Sides <= 12);
		const V Mid = (P+Q)*.5;
		for (int32 I=0; I<Sides; ++I)
		{
			const float T = Phase + 2.f*PI*I/Sides;
			const float K = 1.f + Rough*Dice.FRandRange(-.24f,.24f);
			V Offset(Size.X*FMath::Cos(T)*K, Size.Y*FMath::Sin(T)*K, 0);
			A[I] = P + Offset;
			B[I] = Q + Offset*Ratio;
			B[I].Z += Rough*Ratio*Dice.FRandRange(-.18f,.18f)*(Q.Z-P.Z);
		}
		for (int32 I=0; I<Sides; ++I)
		{
			const int32 J=(I+1)%Sides;
			Face(A[I],A[J],B[J],Mid,Ink);
			Face(A[I],B[J],B[I],Mid,Ink);
			Face(P,A[I],A[J],Mid,Ink);
			Face(Q,B[I],B[J],Mid,Ink);
		}
	}

	void Beam(V A, V B, float Width, float Depth, int32 Ink)
	{
		const V Axis = (B-A).GetSafeNormal();
		const V U = V::CrossProduct(Axis, FMath::Abs(Axis.Z) > .99 ? V::RightVector : V::UpVector).GetSafeNormal();
		const V Side = U*(Width*.5);
		const V Up = V::CrossProduct(Axis,U)*(Depth*.5);
		const V Corner[] = {Side+Up,Side-Up,-Side-Up,Up-Side};
		const V Mid = (A+B)*.5;
		for (int32 I=0; I<4; ++I)
		{
			const V C=Corner[I], D=Corner[(I+1)%4];
			Face(A+C,A+D,B+C,Mid,Ink);
			Face(B+C,B+D,A+D,Mid,Ink);
			Face(A,A+C,A+D,Mid,Ink);
			Face(B,B+C,B+D,Mid,Ink);
		}
	}

	void Rock(V P, float W, float D, float H, int32 Ink)
	{
		V Shoulder = P+V(W*.08,-D*.1,H*.65);
		Band(P,Shoulder,V(W,D,0),.91f,Ink,7,.7f);
		Band(Shoulder-V(0,0,H*.24),P+V(-W*.12,D*.1,H),V(W*.93,D*.91,0),.56f,Ink == Slate ? Shale : Ink,7,.62f);
	}

	void Crystal(V P)
	{
		Rock(P-V(0,0,4),34,29,17,Slate);
		for (int32 I=0; I<5; ++I)
		{
			const float T = I*1.59f;
			const V Dir(FMath::Cos(T),FMath::Sin(T),0);
			const float H = I ? Dice.FRandRange(29,55) : 82;
			const float W = I ? 8.f : 15.f;
			const V Base=P+Dir*(I ? 18 : 0)+V(0,0,6);
			const V Rim=Base+Dir*(I ? 10 : 4)+V(0,0,H*.73);
			Band(Base,Rim,V(W,W,0),.83f,I%2 ? Jade : Aqua,5,0,T);
			Band(Rim,Base+Dir*(I ? 16 : 6)+V(0,0,H),V(W*.83,W*.83,0),0,Light,5,0,T);
		}
	}

	void Tree(V P, bool Fir)
	{
		const float Turn = Dice.FRandRange(0,6);
		const V Bend(6*FMath::Cos(Turn),6*FMath::Sin(Turn),0);
		Band(P,Bend+P+V(0,0,100),V(13,13,0),.36f,Bark,8,.5f);
		for (int32 I=0; I<6; ++I)
		{
			const float T = Turn+I*1.0472f;
			const V Dir(FMath::Cos(T),FMath::Sin(T),0);
			Band(P+Dir*25,P+V(0,0,23),V(6,6,0),.68f,Wood,5);
			if (Fir) continue;
			const V Limb=P+Bend+Dir*32+V(0,0,83+I*6);
			Beam(P+Bend+V(0,0,49+I*4),Limb,8,7,Wood);
			const float R = Dice.FRandRange(26,39);
			Band(Limb-V(0,0,16),Limb+V(0,0,8),V(R*.67,R*.67,0),1.47f,Pine,8,.8f,T);
			Band(Limb,Limb+V(0,0,28),V(R,R,0),.51f,I%3 ? Leaf : Lime,8,.85f,T);
		}
		if (!Fir)
		{
			Band(P+Bend+V(0,0,104),P+Bend+V(0,0,156),V(42,40,0),.44f,Leaf,9,.8f);
			Band(P+Bend+V(0,0,138),P+Bend+V(0,0,163),V(30,28,0),.39f,Lime,8,.8f);
			return;
		}
		for (int32 L=0; L<4; ++L)
		{
			const V Base=P+Bend+V(0,0,41+L*29);
			const float W=54-L*9;
			Band(Base,Base+V(0,0,63),V(W,W,0),0,Pine,10,.95f,L);
			Band(Base+V(0,0,13),Base+V(0,0,67),V(W*.86,W*.86,0),0,Winter ? Snow : Leaf,10,.85f,L);
		}
	}

	void Bridge(V P, bool bAcrossX)
	{
		auto Local = [bAcrossX](double X, double Y, double Z) { return bAcrossX ? V(Y,-X,Z) : V(X,Y,Z); };
		for (int32 Sign : {-1,1})
		{
			Beam(P+Local(Sign*35,-53,-9),P+Local(Sign*35,53,-9),10,13,Bark);
			for (int32 End : {-1,1})
			{
				const V Post=P+Local(Sign*44,End*43,0);
				Band(Post-Local(0,0,27),Post+Local(0,0,30),V(6,6,0),.94f,Wood,7);
				Band(Post+Local(0,0,21),Post+Local(0,0,26),V(7,7,0),1,Brass,7);
			}
			Beam(P+Local(Sign*44,-44,19),P+Local(Sign*44,44,19),4,5,Wood);
		}
		for (int32 J=0; J<9; ++J)
		{
			const V C=P+Local(0,(J-4)*11.1,-3);
			Beam(C-Local(48,0,0),C+Local(48,0,0),10,6,J%3 ? Wood : Grain);
			for (int32 Sign : {-1,1})
				Band(C+Local(Sign*35,0,3),C+Local(Sign*35,0,4),V(1.6,1.6,0),1,Iron,5);
		}
	}

	void Pillar(V P, float H)
	{
		Band(P,P+V(0,0,12),V(28,28,0),.93f,Slate,8);
		Band(P+V(0,0,12),P+V(0,0,20),V(24,24,0),.82f,Chalk,8);
		Band(P+V(0,0,20),P+V(0,0,H-12),V(17,17,0),.88f,Shale,10);
		for (float Z : {23.f,H-19.f})
			Band(P+V(0,0,Z),P+V(0,0,Z+5),V(19,19,0),1,Brass,10);
		Band(P+V(0,0,H-12),P+V(0,0,H),V(21,21,0),1.12f,Chalk,8,.5f);
	}

	void Ruin(V P, V Along)
	{
		for (int32 S : {-1,1}) Pillar(P+Along*(S*67),113);
		for (int32 I=0; I<13; ++I)
		{
			if (P.X < 0 && I >= 4 && I <= 8) continue;
			const float A=PI*I/13.f, B=PI*(I+1)/13.f;
			const V From=P+Along*(67*FMath::Cos(A))+V(0,0,113+67*FMath::Sin(A));
			const V To=P+Along*(67*FMath::Cos(B))+V(0,0,113+67*FMath::Sin(B));
			Beam(From,To,24,I==6 ? 33 : 23,I==6 ? Brass : (I%2 ? Chalk : Shale));
		}
		if (P.X < 0)
		{
			Rock(P+Along*15,25,21,20,Shale);
			Rock(P-Along*21,18,18,29,Slate);
			return;
		}
		Beam(P+V(0,0,136),P+V(0,0,169),3,3,Brass);
		Band(P+V(0,0,134),P+V(0,0,149),V(10,10,0),0,Light,5);
		Band(P+V(0,0,134),P+V(0,0,115),V(10,10,0),0,Aqua,5);
	}

	void Edge(V P, V Out, float Drop, bool Bank, bool Stairs)
	{
		const V Across(-Out.Y,Out.X,0);
		const V Lip=P+Out*50;
		if (Stairs)
		{
			for (int32 I=0; I<6; ++I)
			{
				const V C=Lip+Out*(3+I*6)-V(0,0,(I+1)*Drop/7);
				Beam(C-Across*39,C+Across*39,7,Drop/6,I%2 ? Shale : Chalk);
				for (int32 S : {-1,1})
					Beam(C+Across*(S*39),C+Across*(S*45),7,Drop/5,Brass);
			}
			return;
		}
		if (Bank && !Winter && !Abbey)
		{
			// Dense, irregular river margin. Keep the middle free for a crossing.
			const V Base=Lip-V(0,0,Drop+11);
			for (int32 I=0; I<7; ++I)
			{
				const V Toe=Base+Out*Dice.FRandRange(2,9)+Across*Dice.FRandRange(-44,44);
				const float Radius=Dice.FRandRange(3,7);
				Rock(Toe,Radius,Radius*.85f,Radius*.73f,I%3 ? WetStone : Shale);
			}
			const V Root=Lip-Out*6+Across*Dice.FRandRange(-28,28);
			for (int32 I=0; I<9; ++I)
			{
				const V Foot=Root+Across*Dice.FRandRange(-9,9)-V(0,0,2);
				const V Tip=Foot+Across*Dice.FRandRange(-8,8)+Out*Dice.FRandRange(-5,6)+V(0,0,Dice.FRandRange(10,22));
				Band(Foot,Tip,V(1.8,1.6,0),0,I%3 ? Reed : Straw,4);
			}
			for (int32 I : {-1,1})
			{
				const V Stem=Root+Across*(I*5);
				const V Head=Stem+V(1,0,Dice.FRandRange(17,26));
				Beam(Stem,Head,1.2f,1.2f,Reed);
				Band(Head,Head+V(0,0,6),V(1.6,1.6,0),.8f,Ochre,5);
			}
		}
		const int32 N=Bank ? 5 : 3;
		for (int32 I=0; I<N; ++I)
		{
			const V C=Lip+Across*((I+.5)*100/N-50)-Out*7;
			const float H=Drop*Dice.FRandRange(.55f,.95f);
			const float A=Dice.FRandRange(10,19), B=54.f/N;
			if (Abbey)
			{
				const V Curb=C+Out*10-V(0,0,9);
				Beam(Curb-Across*B,Curb+Across*B,10,11,I==1 ? Shale : Chalk);
			}
			else
			{
				Rock(C-V(0,0,Drop+3),Out.X ? A : B,Out.X ? B : A,H,Slate);
				if ((Bank && Dice.FRand() < .65f) || Dice.FRand() < .18f)
					Rock(C+Out*13-V(0,0,Drop+2),9,11,9,Winter ? Snow : Moss);
			}
		}
	}

	void Finish(AActor* OwnerActor, UMaterialInterface* Material, const V& ScaleXY)
	{
		if (!Material) return;
		const uint32 Palette[InkCount] = {0x443029,0x865333,0xb17b49,0x214839,0x477336,0x839e38,
			0xbed6df,0x534b47,0x817564,0xb8a480,0x626931,0xd49a47,0x13747e,0x32c9cc,0xb5ffff,0x292835,0x809648,0xe6bf71,0x435858,0x9b6237};
		auto* Mesh=NewObject<UProceduralMeshComponent>(OwnerActor);
		Mesh->SetupAttachment(OwnerActor->GetRootComponent());
		Mesh->SetRelativeScale3D(ScaleXY);
		Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Mesh->SetCanEverAffectNavigation(false);
		Mesh->SetRenderCustomDepth(true);
		Mesh->SetCustomDepthStencilValue(1);
		for (int32 I=0; I<InkCount; ++I)
		{
			FSection& S=Parts[I];
			if (!S.Indices.Num()) continue;
			Mesh->CreateMeshSection(I,S.Points,S.Indices,S.Normals,TArray<FVector2D>(),TArray<FColor>(),TArray<FProcMeshTangent>(),false);
			UMaterialInstanceDynamic* M=UMaterialInstanceDynamic::Create(Material,Mesh);
			const uint32 C=Palette[I];
			FLinearColor Tint=FLinearColor::FromSRGBColor(FColor(C>>16,(C>>8)&255,C&255));
			if (I==Aqua || I==Light) Tint*=1.65f;
			M->SetVectorParameterValue(TEXT("Color"),Tint);
			Mesh->SetMaterial(I,M);
		}
		Mesh->RegisterComponent();
		OwnerActor->AddInstanceComponent(Mesh);
	}
};
}
