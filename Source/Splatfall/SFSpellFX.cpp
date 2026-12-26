#include "SFSpellFX.h"
#include "SFSpellStyle.h"
#include "SFArt.h"
#include "Engine/Canvas.h"
#include "ProceduralMeshComponent.h"
#include "Engine/Texture2D.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "NiagaraSystem.h"
#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"

#include "Camera/PlayerCameraManager.h"
#include "Components/LightComponent.h"
#include "Components/PointLightComponent.h"
#include "Engine/DirectionalLight.h"
#include "Engine/PostProcessVolume.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Actor.h"
#include "HAL/PlatformTime.h"
#include "Kismet/GameplayStatics.h"
#include "SFSplatComponent.h"

namespace
{
float Rand(float A, float B) { return FMath::FRandRange(A, B); }
float Rn(float S) { return (FMath::FRand() * 2.f - 1.f) * S; }
FVector3f Sph() { return FVector3f(FMath::VRand()); }
FVector3f Up(const FVector3f& V, float Z) { return V + FVector3f(0.f, 0.f, Z); }
FLinearColor L(const TCHAR* Hex, float K = 1.f)
{
	const FLinearColor C = FLinearColor::FromSRGBColor(FColor::FromHex(Hex));
	return FLinearColor(C.R * K, C.G * K, C.B * K, 1.f);
}
float LVS(int32 Lv) { return Lv >= 3 ? 1.55f : Lv == 2 ? 1.25f : 1.f; }

struct FRampSet
{
	FSplatRamp Fire, Smoke, Ice, Bolt, Heal, Holy, Voidr;
};
struct FStop
{
	float T;
	const TCHAR* Hex;
	float K;
};
FSplatRamp MakeRamp(std::initializer_list<FStop> Stops)
{
	FSplatRamp R;
	for (const FStop& S : Stops)
	{
		R.T[R.Num] = S.T;
		R.C[R.Num] = L(S.Hex, S.K);
		++R.Num;
	}
	return R;
}
const FRampSet& Ramps()
{
	static const FRampSet Set = [] {
		FRampSet X;
		X.Fire = MakeRamp({{0.f, TEXT("#fff3d6"), 6.f}, {.12f, TEXT("#ffd27a"), 3.6f}, {.35f, TEXT("#ff7a1f"), 2.2f}, {.6f, TEXT("#c2300c"), 1.1f}, {.82f, TEXT("#3a1208"), .45f}, {1.f, TEXT("#141011"), .3f}});
		X.Smoke = MakeRamp({{0.f, TEXT("#5a4a40"), .55f}, {.3f, TEXT("#2b2522"), .5f}, {1.f, TEXT("#121114"), .4f}});
		X.Ice = MakeRamp({{0.f, TEXT("#ffffff"), 3.4f}, {.3f, TEXT("#9fe4ff"), 2.f}, {1.f, TEXT("#3a7fd6"), .9f}});
		X.Bolt = MakeRamp({{0.f, TEXT("#ffffff"), 6.f}, {.4f, TEXT("#c9b6ff"), 3.4f}, {1.f, TEXT("#5a3cff"), 1.4f}});
		X.Heal = MakeRamp({{0.f, TEXT("#fff9c2"), 3.2f}, {.4f, TEXT("#8dff8a"), 2.1f}, {1.f, TEXT("#1f9e5a"), .8f}});
		X.Holy = MakeRamp({{0.f, TEXT("#ffffff"), 6.f}, {.35f, TEXT("#ffe08a"), 3.2f}, {1.f, TEXT("#c07a1e"), 1.f}});
		X.Voidr = MakeRamp({{0.f, TEXT("#d98cff"), 2.8f}, {.25f, TEXT("#6a1fb0"), 1.1f}, {.55f, TEXT("#1a0626"), .5f}, {1.f, TEXT("#050208"), .35f}});
		return X;
	}();
	return Set;
}
} // namespace

FVector3f FSFFxCast::Hand(const FVector3f& Toward) const
{
	FVector3f P = CasterFeet + FVector3f(0.f, 0.f, CasterH * .68f);
	FVector3f D = Toward - P;
	D.Z = 0.f;
	if (D.SizeSquared() > 1e-6f) P += D.GetSafeNormal() * .28f;
	return P;
}

// ------------------------------------------------------------------ setup and per-frame
void FSFSpellFX::Init(AActor* InOwner, USFSplatComponent* InSplats, APostProcessVolume* InPPV, TFunction<void(float)> InShake)
{
	Owner = InOwner;
	// Load before the first turn so editor shader and VM compilation do not start on contact.
	if (Owner && !IsRunningDedicatedServer())
	{
		for (const TCHAR* Kind : {TEXT("Flame"), TEXT("Smoke"), TEXT("Arc"), TEXT("Rune")})
		{
			const FString Path = FString::Printf(TEXT("/Game/Splatfall/VFX/NS_SF_%s.NS_SF_%s"), Kind, Kind);
			auto* Burst = LoadObject<UNiagaraSystem>(nullptr, *Path, nullptr, LOAD_NoWarn | LOAD_Quiet);
			if (!Burst)
			{
				UE_LOG(LogTemp, Warning, TEXT("Missing %s. Open Splatfall in the editor to generate spell assets."), *Path);
			}
#if WITH_EDITOR
			else if (!IsRunningCommandlet())
			{
				Burst->WaitForCompilationComplete(false, false);
			}
#endif
		}
	}
	Splats = InSplats;
	if (!IsRunningDedicatedServer()) SFArt::Panel(TEXT("SpellFX/CastBrush"));
	PPV = InPPV;
	ShakeFn = MoveTemp(InShake);
	if (UWorld* W = Owner ? Owner->GetWorld() : nullptr)
	{
		for (TActorIterator<ADirectionalLight> It(W); It; ++It)
		{
			SunActor = *It;
			if (ULightComponent* LC = It->GetLightComponent()) SunBase = LC->Intensity;
			break;
		}
	}
}

void FSFSpellFX::Tick(float Dt)
{
	Now += Dt;
	CastArt.RemoveAll([this](const FCastArt& Art) { return Now >= Art.Start + Art.Duration + .14f; });
	{
		TArray<FEvent> Due;
		for (int32 i = Events.Num() - 1; i >= 0; --i)
			if (Events[i].T <= Now) { Due.Add(MoveTemp(Events[i])); Events.RemoveAt(i); }
		for (int32 i = Due.Num() - 1; i >= 0; --i) if (Due[i].Fn) Due[i].Fn();
	}
	{
		TArray<FTween> Run = MoveTemp(Tweens);
		Tweens.Reset();
		for (FTween& Tw : Run)
		{
			if (Now < Tw.T0) { Tweens.Add(MoveTemp(Tw)); continue; }
			const float Step = Tw.Age == 0.f ? FMath::Min(Dt, Now - Tw.T0 + 1e-4f) : Dt;
			Tw.Age += Step;
			const float K = FMath::Min(1.f, Tw.Age / FMath::Max(Tw.Dur, 1e-4f));
			Tw.Fn(K, Step);
			if (K < 1.f) Tweens.Add(MoveTemp(Tw));
		}
	}

	// spell lights
	const float LightScale = FMath::Max(SunBase > 0.f ? SunBase : 8.f, 2.f) / 2.4f * 1.6f;
	for (FLight& S : Lights)
	{
		if (!S.L) continue;
		if (S.bActive) { S.Age += Dt; if (S.Age >= S.Life) S.bActive = false; }
		if (!S.bActive) { S.L->SetIntensity(0.f); S.L->SetVisibility(false); continue; }
		if (S.Follow.IsValid()) S.Pos = *S.Follow;
		const float U = S.Age / S.Life;
		const float Env = FMath::Min(1.f, S.Age / FMath::Max(S.Attack, 1e-3f)) * FMath::Pow(1.f - U, S.Curve);
		const float I = S.I * Env * (1.f - S.Flicker * FMath::FRand());
		S.L->SetVisibility(true);
		S.L->SetWorldLocation(FVector(S.Pos) * 100.f);
		S.L->SetIntensity(I * LightScale);
	}

	// hit-stop runs on real time
	if (HitStopEnd > 0.0 && FPlatformTime::Seconds() >= HitStopEnd)
	{
		HitStopEnd = 0.0;
		if (Owner) UGameplayStatics::SetGlobalTimeDilation(Owner, 1.f);
	}
	// darken the sun during big casts
	if (EnvDimUntil > 0.f && Now >= EnvDimUntil) { EnvDimT = 1.f; EnvDimUntil = -1.f; }
	EnvDim += (EnvDimT - EnvDim) * (1.f - FMath::Exp(-4.f * Dt));
	if (SunActor.IsValid() && SunBase > 0.f)
		if (ULightComponent* LC = SunActor->GetLightComponent()) LC->SetIntensity(SunBase * EnvDim);
	// lens fringe kick on impacts
	FringeV *= FMath::Exp(-5.f * Dt);
	if (PPV)
	{
		PPV->Settings.bOverride_SceneFringeIntensity = true;
		PPV->Settings.SceneFringeIntensity = FMath::Min(5.f, FringeV * 2.5f);
	}
}

void FSFSpellFX::Flight(float T0, const FVector3f& From, const FVector3f& To, float Dur, float Arc, TFunction<void(const FVector3f&, float, const FVector3f&, float)> InStep)
{
	const FVector3f D = To - From;
	const FVector3f Dir = D.GetSafeNormal();
	During(T0, Dur, [From, D, Dir, Arc, Step = MoveTemp(InStep)](float K, float Dt) {
		FVector3f P = From + D * K;
		P.Z += Arc * 4.f * K * (1.f - K);
		Step(P, Dt, Dir, K);
	});
}

FSFSpellFX::FLight* FSFSpellFX::Light(const FLightDesc& D)
{
	FLight* Slot = nullptr;
	for (FLight& S : Lights) if (!S.bActive && S.bShadow == D.bShadow) { Slot = &S; break; }
	if (!Slot) for (FLight& S : Lights) if (!S.bActive) { Slot = &S; break; }
	if (!Slot && Lights.Num() < 8 && Owner)
	{
		FLight NewL;
		NewL.bShadow = Lights.Num() < 2;
		UPointLightComponent* PL = NewObject<UPointLightComponent>(Owner);
		PL->SetMobility(EComponentMobility::Movable);
		PL->SetUsingAbsoluteLocation(true);
		PL->SetIntensityUnits(ELightUnits::Candelas);
		PL->SetIntensity(0.f);
		PL->SetAttenuationRadius(1000.f);
		PL->SetSourceRadius(6.f);
		PL->SetCastShadows(NewL.bShadow);
		PL->RegisterComponent();
		Owner->AddInstanceComponent(PL);
		NewL.L = PL;
		Lights.Add(NewL);
		Slot = &Lights.Last();
	}
	if (!Slot)
	{
		float Best = TNumericLimits<float>::Max();
		for (FLight& S : Lights)
		{
			const float Energy = S.I * (1.f - S.Age / S.Life);
			if (Energy < Best) { Best = Energy; Slot = &S; }
		}
	}
	if (!Slot || !Slot->L) return nullptr;
	Slot->bActive = true;
	Slot->Age = 0.f;
	Slot->Life = D.Life;
	Slot->I = D.I;
	Slot->Attack = D.Attack;
	Slot->Curve = D.Curve;
	Slot->Flicker = D.Flicker;
	Slot->Follow = D.Follow;
	Slot->Pos = D.Follow.IsValid() ? *D.Follow : D.Pos;
	const float M = FMath::Max3(D.Color.R, D.Color.G, D.Color.B);
	Slot->L->SetLightColor(M > 1e-3f ? FLinearColor(D.Color.R / M, D.Color.G / M, D.Color.B / M) : FLinearColor::White);
	return Slot;
}

void FSFSpellFX::Shake(float A) { if (ShakeFn) ShakeFn(A * 1.6f); }

void FSFSpellFX::HitStop(float Sec)
{
	if (!Owner) return;
	UGameplayStatics::SetGlobalTimeDilation(Owner, .04f);
	HitStopEnd = FMath::Max(HitStopEnd, FPlatformTime::Seconds() + Sec);
}

void FSFSpellFX::DimEnv(float To, float Hold)
{
	EnvDimT = To;
	EnvDimUntil = Now + Hold;
}

void FSFSpellFX::CamBasis(FVector3f& Right, FVector3f& Upv) const
{
	Right = FVector3f(1.f, 0.f, 0.f);
	Upv = FVector3f(0.f, 0.f, 1.f);
	if (!Owner) return;
	if (APlayerCameraManager* Cam = UGameplayStatics::GetPlayerCameraManager(Owner, 0))
	{
		const FQuat Q = Cam->GetCameraRotation().Quaternion();
		Right = FVector3f(Q.GetRightVector());
		Upv = FVector3f(Q.GetUpVector());
	}
}

// ------------------------------------------------------------------ building blocks
void FSFSpellFX::Emit(const FSplat& S) { if (Splats) Splats->AddSpell(S); }

// A short caster-only motif. Never use a decorative radius for the target footprint.
// One orbit, two opposed orbits, then an outer ring that contracts into the hand.
void FSFSpellFX::RankSeal(const FSFFxCast& C, const FString& AbilityId)
{
	if (UsesSystems() && (AbilityId==TEXT("renewal") || AbilityId==TEXT("sanctuary") || AbilityId==TEXT("sunlance") || AbilityId==TEXT("judgment") || AbilityId==TEXT("chain") || AbilityId==TEXT("fireball") || AbilityId==TEXT("frost"))) return;
	const auto* Style = sf::StyleFor(TCHAR_TO_UTF8(*AbilityId), TCHAR_TO_UTF8(*C.CasterClass));
	if (!Style || !Splats || FParse::Param(FCommandLine::Get(),TEXT("FXNoParticles"))) return;
	const int32 Rank = FMath::Clamp(C.Lv,1,3);
	const auto Body = L(UTF8_TO_TCHAR(Style->color),1.65f);
	const auto Edge = L(UTF8_TO_TCHAR(Style->highlight),2.1f);
	const float Spin = (Style->pattern % 2 ? -1.f : 1.f) * (1.6f + .32f * Style->pattern);
	const float Life = C.CasterClass==TEXT("knight") ? .33f : .40f;
	// At most 48 small marks. Pair each spoke with a contrasting tip.
	for (int32 Layer=0; Layer<Rank; ++Layer)
	{
		const bool Gather = Layer==2;
		const FVector3f Pivot = Gather ? C.Hand(C.Target) : Up(C.CasterFeet,.09f+.13f*Layer);
		const float Radius = .46f+.17f*Layer;
		for (int32 I=0; I<Style->points; ++I)
		{
			const float Angle = (I+.5f*Layer)*UE_TWO_PI/Style->points;
			for (int32 Tip=0; Tip<2; ++Tip)
			{
				const float A = Angle + Tip*.045f*(Style->pattern/2+1);
				const float R = Radius - .11f*Tip;
				const auto P = Pivot + FVector3f(FMath::Cos(A)*R,FMath::Sin(A)*R,0.f);
				Emit(FSplat(P).Lifetime(Life).Delay(.03f*Layer).Rad(Tip?.038f:.06f,.018f)
					.Stretch(.12f+.025f*Layer,2).Color(Tip?Edge:Body).Alpha(.78f).Fade(.13f,.6f)
					.Motion(Gather ? ESplatFn::ChargeSpiral : ESplatFn::Orbit,Pivot)
					.Param(0,A).Param(1,R).Param(2,Layer==1 ? -Spin : Spin));
			}
		}
	}
}

void FSFSpellFX::Glyph(const FVector3f& C, float Radius, const FLinearColor& Col, float Life, float Spin)
{
	const int32 N = FMath::RoundToInt(46.f * Radius);
	for (int32 i = 0; i < N; ++i)
	{
		const float Ang = i / static_cast<float>(N) * UE_TWO_PI;
		Emit(FSplat(Up(C, .03f)).Lifetime(Life).Rad(.07f).Stretch(.18f, 2).Color(Col).Alpha(.85f).Fade(.2f, .7f)
			  .Motion(ESplatFn::Orbit, C).Param(0, Ang).Param(1, Radius).Param(2, Spin));
	}
	for (int32 i = 0; i < 6; ++i)
	{
		const float Ang = i / 6.f * UE_TWO_PI;
		Emit(FSplat(Up(C, .035f)).Lifetime(Life).Rad(.045f).Stretch(.25f, 2).Color(Col).Alpha(.8f).Fade(.2f, .7f)
			  .Motion(ESplatFn::Orbit, C).Param(0, Ang).Param(1, Radius * .55f).Param(2, -Spin * 1.6f));
	}
}

// Both layers follow the same simulation clock. Each drawing has its own gutter
// and registration point in the 1536 x 1024 hand-painted sheet.
void FSFSpellFX::DrawCastArt(UCanvas& Canvas) const
{
	using V = FVector2D;
	constexpr int32 X[] = {0, 260, 510, 760, 1007, 1281, 1536};
	constexpr int32 Y[] = {0, 252, 496, 735, 1024};
	constexpr int32 CenterX[] = {138, 386, 635, 889, 1147, 1407};
	constexpr int32 CenterY[] = {142, 374, 614, 859};
	for (const FCastArt& Art : CastArt)
	{
		const float Age = Now - Art.Start;
		if (Age < 0.f) continue;
		const FVector Foot = Canvas.Project(FVector(Art.Feet) * 100.);
		const FVector Head = Canvas.Project(FVector(Up(Art.Feet, Art.Height)) * 100.);
		if (Foot.Z <= 0. || Head.Z <= 0.) continue;
		const float H = FMath::Clamp(float(Foot.Y - Head.Y), .055f * Canvas.ClipY, .36f * Canvas.ClipY);
		if (Head.X < -H || Head.X > Canvas.ClipX + H || Foot.Y < 0. || Head.Y > Canvas.ClipY + H) continue;
		const float U = FMath::Min(1.f, Age / Art.Duration);
		const float Release = FMath::Clamp((Age - Art.Duration) / .14f, 0.f, 1.f);
		const float Alpha = .65f * FMath::SmoothStep(0.f, .16f, U) * (1.f - Release);
		const float Open = 1.f - FMath::Square(1.f - U);
		// At close zoom the caster can stand against the upper screen edge.
		// Sweep the rune beside the shoulder before it runs out of headroom.
		const float Side = 1.f - FMath::SmoothStep(1.05f, 1.65f, float(Head.Y) / H);
		const float Sign = Head.X > Canvas.ClipX*.5 ? -1.f : 1.f;
		const V Crest(Head.X + Sign*H*.94*FMath::Sin(Side*UE_HALF_PI),
			Head.Y + H*(.06 - 1.05*FMath::Cos(Side*UE_HALF_PI)));
		if (Art.Rune.IsValid())
		{
			Art.Rune->SetScalarParameterValue(TEXT("Progress"), U);
			Art.Rune->SetScalarParameterValue(TEXT("Opacity"), Alpha);
			const float D = H * (.46f + Art.Rank*.10f) * (.75f + .25f*Open + .22f*Release);
			const V Corner(FMath::Clamp(Crest.X - .5*D, 0., FMath::Max(0., double(Canvas.ClipX - D))),
				FMath::Clamp(Crest.Y - .5*D, 0., FMath::Max(0., double(Canvas.ClipY - D))));
			Canvas.K2_DrawMaterial(Art.Rune.Get(), Corner, V(D,D), V::ZeroVector);
		}
		if (UTexture2D* Sheet = SFArt::Panel(TEXT("SpellFX/CastBrush")))
		{
			const int32 Row = Art.Row;
			const int32 Frame = Release > 0.f ? 5 : FMath::Min(4, int32(U * (4.6f + .38f * Art.Rank)));
			const float Pixel = H * (1.02f + .19f*Art.Rank + .15f*Release) / 256.f;
			const V Anchor(Head.X, Head.Y + H*(.61 - .20*Open - .18*Release));
			const V Start(X[Frame]+3, Y[Row]+3);
			const V Size = V(X[Frame+1]-3, Y[Row+1]-3) - Start;
			const V Offset = Start - V(CenterX[Frame], CenterY[Row]);
			const V SheetSize(1536,1024);
			const FLinearColor Dye = Art.Tint / FMath::Max(.01f, Art.Tint.GetMax());
			FLinearColor Paint = FMath::Lerp(FLinearColor::White, Dye, .38f);
			Paint.A = Alpha;
			Canvas.K2_DrawTexture(Sheet, Anchor + Offset*Pixel, Size*Pixel, Start/SheetSize, Size/SheetSize, Paint);
		}
	}
}

// The seal identifies the caster. The smaller broken circles mark the spell's actual tiles.
void FSFSpellFX::CastingSeal(const FSFFxCast& C, const FLinearColor& Tint, float Dur)
{
	const int32 Rank = FMath::Clamp(C.Lv, 1, 3);
	const bool Cleric = C.CasterClass == TEXT("cleric");
	const bool Hexer = C.CasterClass == TEXT("hexer");
	const bool Knight = C.CasterClass == TEXT("knight");
	const float Spin = (Hexer ? -1.f : 1.f) * (.65f + .18f * Rank);
	const FVector3f Center = Up(C.CasterFeet, .055f);
	const FLinearColor Pearl = FMath::Lerp(Tint, L(TEXT("#fff6de"), 3.f), .55f);
	const float Inner = .65f + .06f * FMath::Clamp(C.Aoe, 0, 3);
	auto Ray = [](float A) { return FVector3f(FMath::Cos(A), FMath::Sin(A), 0.f); };

	// Six pens trace each ring. Counter-rotating beads catch the light as the rings lock.
	for (int32 Band = 0; Band < Rank; ++Band)
	{
		const float Radius = Inner + Band * .19f;
		const int32 Steps = FMath::CeilToInt(Radius * 9.f);
		const float Start = Band * .11f;
		const float Direction = Band % 2 ? -1.f : 1.f;
		for (int32 I = 0; I < Steps * 6; ++I)
		{
			const float A = Direction * UE_TWO_PI * I / (Steps * 6);
			const float Delay = Dur * (Start + .23f * (I % Steps) / Steps);
			Emit(FSplat(Center + Ray(A) * Radius).Delay(Delay).Lifetime(Dur - Delay)
				.Rad(.027f, .019f).Stretch(3.3f, 2, Ray(A + UE_HALF_PI))
				.Color(Tint).Alpha(.93f).Fade(.055f, .92f));
		}
		for (int32 I = 0; I < 6; ++I)
			Emit(FSplat(Center).Delay(Start * Dur).Lifetime(Dur * (1.f - Start))
				.Rad(.056f, .04f).Color(Pearl).Fade(.07f, .9f).Motion(ESplatFn::Orbit, Center)
				.Param(0, I * UE_TWO_PI / 6.f).Param(1, Radius).Param(2, Direction * Spin * 2.f));
	}

	// Polar outlines: cleric petals, hexer hooks, knight square and arcanist star.
	const int32 Points = Cleric ? 8 : Hexer ? 3 : Knight ? 4 : 6;
	const int32 Samples = Points * (Hexer ? 28 : 14);
	for (int32 I = 0; I < Samples; ++I)
	{
		const float A = UE_TWO_PI * I / Samples;
		const float Phase = FMath::Frac(static_cast<float>(I * Points) / Samples);
		const float Ridge = FMath::Abs(2.f * Phase - 1.f);
		const float Shape = Cleric ? .44f + .49f * FMath::Sin(PI * Phase)
			: Hexer ? .41f + .54f * Phase
			: Knight ? .64f / FMath::Max(FMath::Abs(FMath::Cos(A)), FMath::Abs(FMath::Sin(A)))
			: .49f + .46f * Ridge;
		Emit(FSplat(Center).Lifetime(Dur).Rad(.037f, .028f).Color(Pearl).Alpha(.76f)
			.Fade(.16f, .88f).Motion(ESplatFn::Orbit, Center)
			.Param(0, A).Param(1, Inner * Shape).Param(2, -Spin));
	}

	for (const FVector3f& Tile : C.AoeTiles)
	{
		if (FVector3f::DistSquared(Tile, C.CasterFeet) < .01f) continue;
		for (int32 I = 0; I < 20; ++I)
		{
			if (I % 5 == 0) continue;
			const float A = I * UE_TWO_PI / 20.f;
			Emit(FSplat(Up(Tile, .05f) + Ray(A) * .415f).Lifetime(Dur)
				.Rad(.021f).Stretch(3.4f, 2, Ray(A + UE_HALF_PI)).Color(Tint)
				.Alpha(.78f).Fade(.32f, .91f));
		}
	}
}

namespace
{
void SFEmitBurst(AActor* Actor, const FString& Kind, FVector Point, float Size);
}

void FSFSpellFX::CastOverlay(float T, const FSFFxCast& C, const FLinearColor& GlyphCol, float Dur)
{
	const int32 Rank = FMath::Clamp(C.Lv, 1, 3);
	if (UsesPaint() && CastArt.Num() < 4 && !IsRunningDedicatedServer())
	{
		const int32 Row = C.CasterClass == TEXT("cleric") ? 1 : C.CasterClass == TEXT("hexer") ? 2 :
			C.CasterClass == TEXT("knight") ? 3 : 0;
		FCastArt& Art = CastArt.Add_GetRef({C.CasterFeet, C.CasterH, Now + T, Dur, GlyphCol, Row, Rank, {}});
		if (UMaterialInterface* Master = SFMaterials::CastRune())
		{
			Art.Rune.Reset(UMaterialInstanceDynamic::Create(Master, Owner));
			Art.Rune->SetScalarParameterValue(TEXT("ClassRow"), float(Row));
			Art.Rune->SetScalarParameterValue(TEXT("Rank"), float(Rank));
			Art.Rune->SetVectorParameterValue(TEXT("Tint"), GlyphCol);
		}
	}
}

float FSFSpellFX::Charge(float T, const FSFFxCast& C, const FSplatRamp& Rmp, const FLinearColor& GlyphCol, float Dur)
{
	ChargeSeconds = Dur;
	CastOverlay(T,C,GlyphCol,Dur);
	const int32 Rank = FMath::Clamp(C.Lv,1,3);
	const FVector3f Palm = C.Hand(C.Target);
	const bool Flame = C.Id == TEXT("fireball");
	const bool Arc = C.Id == TEXT("chain");
	At(T + Dur, [this, Palm, GlyphCol, Rank, Flame, Arc] {
		Flash(Palm, .12f + Rank * .04f, GlyphCol, .13f);
		if (Rank == 3 && UsesSystems())
			SFEmitBurst(Owner, Flame ? TEXT("Flame") : Arc ? TEXT("Arc") : TEXT("Rune"), FVector(Palm) * 100., .28f);
		FLightDesc Pulse;
		Pulse.Pos = Palm;
		Pulse.Color = GlyphCol;
		Pulse.I = 8.f + 6.f * Rank;
		Pulse.Attack = .015f;
		Pulse.Life = .18f;
		Light(Pulse);
	});
	At(T, [this, C, &Rmp, GlyphCol, Dur, Palm, Rank] {
		const FVector3f Base = C.CasterFeet;
		const float HandZ = C.CasterFeet.Z + C.CasterH * .68f;
		CastingSeal(C, GlyphCol, Dur);
		FLightDesc D;
		D.Pos = Up(Base, .5f);
		D.Color = GlyphCol;
		D.I = 7.f + 2.f * Rank;
		D.Life = Dur + .09f;
		D.Attack = Dur * .72f;
		D.Curve = .55f;
		Light(D);

		// A moving rim light follows the outer sparks, converging at the hand.
		if (Rank > 1)
		{
			const auto Rim = MakeShared<FVector3f>(Up(Base, .22f));
			D.Follow = Rim;
			D.I = Rank * 3.f;
			D.Life = Dur;
			D.Attack = Dur * .35f;
			Light(D);
			During(0.f, Dur, [Rim, Base, Palm](float U, float) {
				const float A = U * UE_TWO_PI;
				*Rim = FMath::Lerp(Up(Base, .22f), Palm, U)
					+ FVector3f(FMath::Cos(A), FMath::Sin(A), 0.f) * (.84f * (1.f - U * U));
			});
		}

		// Lift embers off the traced bands and pull fine streaks into the casting hand.
		const FLinearColor Spark = FMath::Lerp(GlyphCol, L(TEXT("#fff3ce"), 2.f), .24f);
		for (int32 I = 0; I < 12 + Rank * 12; ++I)
		{
			const float A = I * 2.399963f;
			const FVector3f Out(FMath::Cos(A), FMath::Sin(A), 0.f);
			const FVector3f P = Up(Base, .07f) + Out * (.65f + .19f * (I % Rank));
			const float Delay = Dur * Rand(.06f, .56f);
			Emit(FSplat(P).Delay(Delay).Lifetime(Dur - Delay + .045f)
				.Vel(FVector3f(-Out.Y, Out.X, Rand(1.4f, 3.8f)) * .65f)
				.Rad(Rand(.012f, .023f), .005f).Stretch(3.f, 1)
				.Color(Spark).Alpha(.56f).Fade(.08f, .56f));
			if (I % 2) continue;
			const FVector3f From = Up(P + Out * .28f, Rand(.1f, 1.25f));
			Emit(FSplat(From).Delay(Delay).Lifetime(Dur - Delay)
				.Rad(.009f, .018f).Stretch(3.5f, 2, (Palm - From).GetSafeNormal())
				.Motion(ESplatFn::Converge, Palm).Param(0, From.X).Param(1, From.Y).Param(2, From.Z)
				.Color(GlyphCol).Fade(.18f, .86f));
		}
		for (int32 i = 0; i < 24 + 16 * C.Lv; ++i)
		{
			const float Ang = FMath::FRand() * UE_TWO_PI;
			const float Delay = Rand(0.f, Dur * .3f);
			Emit(FSplat(FVector3f(Base.X, Base.Y, Base.Z + Rand(0.f, 1.4f))).Lifetime(Dur - Delay).Delay(Delay).Rad(Rand(.025f, .05f), .02f)
				  .WithRamp(Rmp).Alpha(.9f).Fade(.2f, .7f).Motion(ESplatFn::ChargeSpiral, Base)
				  .Param(0, Ang).Param(1, Rand(.9f, 1.5f)).Param(2, Rand(3.f, 6.f) * (FMath::FRand() < .5f ? -1.f : 1.f)).Param(3, HandZ));
		}
	});
	return T + Dur;
}

void FSFSpellFX::Flash(const FVector3f& P, float R, const FLinearColor& Col, float Life)
{
	Emit(FSplat(P).Lifetime(Life).Rad(R, R * 1.3f).Color(Col).Alpha(.75f).Fade(0.f, 0.f));
}

void FSFSpellFX::Explode(const FVector3f& C, float S)
{
	const FRampSet& R = Ramps();
	HitStop(.07f);
	Fringe(1.2f);
	Flash(C, .8f * S, L(TEXT("#fff1d0"), 3.5f));
	FLightDesc D1;
	D1.Pos = Up(C, .45f);
	D1.Color = L(TEXT("#ffb060"));
	D1.I = 72.f * S;
	D1.Life = 1.1f;
	D1.bShadow = true;
	D1.Curve = 2.2f;
	D1.Attack = .02f;
	Light(D1);
	FLightDesc D2;
	D2.Pos = Up(C, .15f);
	D2.Color = L(TEXT("#ff5a1a"));
	D2.I = 14.f;
	D2.Life = 2.8f;
	D2.Curve = 1.f;
	D2.Flicker = .35f;
	D2.Attack = .3f;
	Light(D2);
	for (int32 i = 0; i < 650; ++i)
	{
		FVector3f V = Sph();
		V.Z = FMath::Abs(V.Z) * .9f + .1f;
		const float Sp = Rand(1.2f, 4.2f) * S;
		Emit(FSplat(C + FVector3f(Rn(.1f), Rn(.1f), Rn(.1f))).Vel(V * Sp).Damp(3.4f).Grav(1.4f).Lifetime(Rand(.45f, 1.1f))
			  .Rad(Rand(.045f, .08f) * S, Rand(.12f, .24f) * S).Stretch(1.7f, 1).WithRamp(R.Fire).Alpha(Rand(.55f, .9f)).Fade(.03f, .4f));
	}
	for (int32 i = 0; i < 240; ++i)
	{
		FVector3f V = Sph();
		V.Z = FMath::Abs(V.Z);
		const float Sp = Rand(.4f, 1.8f) * S;
		Emit(FSplat(C).Vel(V * Sp).Damp(2.f).Grav(.9f).Lifetime(Rand(1.4f, 2.6f)).Delay(Rand(.05f, .3f)).Rad(.1f * S, Rand(.3f, .5f) * S)
			  .WithRamp(R.Smoke).Alpha(.5f).Fade(.15f, .45f));
	}
	for (int32 i = 0; i < 150; ++i)
	{
		FVector3f V = Sph();
		V.Z = FMath::Abs(V.Z) * 1.2f + .2f;
		const float Sp = Rand(3.5f, 8.f);
		Emit(FSplat(C).Vel(V * Sp).Damp(.9f).Grav(-9.f).Lifetime(Rand(.5f, 1.1f)).Rad(.018f, .012f).Stretch(6.f, 1).Color(L(TEXT("#ffb35a"), 4.f)).Alpha(1.f).Fade(0.f, .6f));
	}
	for (int32 i = 0; i < 90; ++i)
	{
		const float Ang = i / 90.f * UE_TWO_PI;
		const float Sp = 5.f * S;
		Emit(FSplat(Up(C, -.3f)).Vel(FVector3f(FMath::Cos(Ang) * Sp, FMath::Sin(Ang) * Sp, 0.f)).Damp(4.5f).Lifetime(.55f).Rad(.08f, .16f).Stretch(.2f, 2)
			  .Color(L(TEXT("#ff9a40"), 2.4f)).Alpha(.7f).Fade(0.f, .2f));
	}
}

void FSFSpellFX::Sparks(const FVector3f& C, const FLinearColor& Col, int32 N, float Sp)
{
	for (int32 i = 0; i < N; ++i)
	{
		const FVector3f V = Sph();
		const float S = Rand(Sp * .4f, Sp);
		Emit(FSplat(C).Vel(FVector3f(V.X * S, V.Y * S, V.Z * S + 1.f)).Damp(1.5f).Grav(-7.f).Lifetime(Rand(.25f, .6f)).Rad(.016f).Stretch(5.f, 1).Color(Col).Alpha(1.f).Fade(0.f, .5f));
	}
}

void FSFSpellFX::Dust(const FVector3f& P, int32 N)
{
	for (int32 i = 0; i < N; ++i)
	{
		const float A = FMath::FRand() * UE_TWO_PI, S = Rand(.4f, 1.1f);
		Emit(FSplat(Up(P, .05f)).Vel(FVector3f(FMath::Cos(A) * S, FMath::Sin(A) * S, Rand(.1f, .5f))).Damp(4.f).Lifetime(Rand(.4f, .8f)).Rad(.05f, .14f)
			  .Color(L(TEXT("#8a7558"), .8f)).Alpha(.45f).Fade(.1f, .3f));
	}
}

void FSFSpellFX::FireColumn(const FVector3f& C)
{
	const FRampSet& R = Ramps();
	for (int32 i = 0; i < 140; ++i)
		Emit(FSplat(FVector3f(C.X + Rn(.12f), C.Y + Rn(.12f), C.Z - .1f)).Vel(FVector3f(Rn(.3f), Rn(.3f), Rand(2.2f, 3.6f))).Damp(1.6f).Grav(.3f).Delay(Rand(0.f, .18f))
			  .Lifetime(Rand(.7f, 1.2f)).Rad(.08f, Rand(.18f, .3f)).WithRamp(R.Fire).Alpha(.75f).Fade(.03f, .35f));
	for (int32 i = 0; i < 90; ++i)
	{
		const float A = FMath::FRand() * UE_TWO_PI, Sp = Rand(.5f, 1.3f);
		Emit(FSplat(Up(C, 1.5f)).Vel(FVector3f(FMath::Cos(A) * Sp, FMath::Sin(A) * Sp, Rand(-.1f, .4f))).Damp(1.8f).Grav(.25f).Delay(Rand(.25f, .45f))
			  .Lifetime(Rand(1.4f, 2.4f)).Rad(.14f, Rand(.35f, .55f)).WithRamp(R.Smoke).Alpha(.5f).Fade(.15f, .45f));
	}
}

void FSFSpellFX::Scorch(const FVector3f& P, float Sc)
{
	for (int32 i = 0; i < 7; ++i)
		Emit(FSplat(FVector3f(P.X + Rn(.32f * Sc), P.Y + Rn(.32f * Sc), P.Z)).Lifetime(Rand(5.f, 7.f)).Delay(.1f).Rad(Rand(.1f, .18f) * Sc).Stretch(.12f, 2)
			  .Color(L(TEXT("#120805"), .5f)).Alpha(.7f).Fade(.05f, .75f));
}

void FSFSpellFX::FrostCircle(const FVector3f& C)
{
	for (int32 i = 0; i < 70; ++i)
	{
		const float A = i / 70.f * UE_TWO_PI;
		Emit(FSplat(Up(C, .04f)).Vel(FVector3f(FMath::Cos(A) * 2.6f, FMath::Sin(A) * 2.6f, 0.f)).Damp(3.2f).Lifetime(2.2f).Rad(.09f, .13f).Stretch(.15f, 2)
			  .Color(L(TEXT("#dff4ff"), 1.4f)).Alpha(.6f).Fade(.02f, .6f));
	}
	for (int32 i = 0; i < 20; ++i)
	{
		const float A = i / 20.f * UE_TWO_PI, Rr = .8f;
		const FVector3f Ax = FVector3f(FMath::Cos(A) * .5f, FMath::Sin(A) * .5f, 1.f).GetSafeNormal();
		Emit(FSplat(FVector3f(C.X + FMath::Cos(A) * Rr, C.Y + FMath::Sin(A) * Rr, C.Z + .12f)).Delay(.12f).Lifetime(1.8f).Rad(.03f).Stretch(5.f, 2, Ax)
			  .Color(L(TEXT("#c8eeff"), 2.2f)).Alpha(.85f).Fade(.05f, .7f).Motion(ESplatFn::Grow).Param(0, .1f));
	}
}

void FSFSpellFX::Snow(const FVector3f& C)
{
	for (int32 i = 0; i < 110; ++i)
		Emit(FSplat(FVector3f(C.X + Rn(1.3f), C.Y + Rn(1.3f), C.Z + Rand(1.2f, 3.f))).Vel(FVector3f(0.f, 0.f, -Rand(.4f, .8f))).Lifetime(Rand(1.6f, 2.6f)).Delay(Rand(0.f, .6f))
			  .Rad(Rand(.015f, .03f)).Color(L(TEXT("#ffffff"), 1.6f)).Alpha(.9f).Fade(.15f, .7f).Motion(ESplatFn::Sway).Param(0, FMath::FRand() * 6.f).Param(1, 2.f).Param(2, .3f));
}

TArray<FVector3f> FSFSpellFX::BoltPts(const FVector3f& A, const FVector3f& B, int32 Segs, float Jag) const
{
	const FVector3f D = B - A;
	const float L0 = D.Size();
	const FVector3f Dir = D.GetSafeNormal();
	FVector3f P1 = FVector3f::CrossProduct(Dir, FVector3f(0.f, 0.f, 1.f));
	if (P1.SizeSquared() < 1e-4f) P1 = FVector3f(1.f, 0.f, 0.f);
	P1.Normalize();
	const FVector3f P2 = FVector3f::CrossProduct(Dir, P1).GetSafeNormal();
	TArray<FVector3f> Pts;
	Pts.Add(A);
	for (int32 i = 1; i < Segs; ++i)
	{
		const float T = i / static_cast<float>(Segs);
		const float Env = FMath::Sin(UE_PI * T) * Jag * FMath::Min(1.f, L0 / 2.f);
		Pts.Add(A + D * T + P1 * Rn(Env) + P2 * Rn(Env));
	}
	Pts.Add(B);
	return Pts;
}

void FSFSpellFX::DrawBolt(const TArray<FVector3f>& Pts, float W, float Life, bool bGlow)
{
	for (int32 i = 0; i + 1 < Pts.Num(); ++i)
	{
		FVector3f D = Pts[i + 1] - Pts[i];
		const float Len = D.Size();
		if (Len < 1e-4f) continue;
		D /= Len;
		const int32 N = FMath::Max(1, FMath::CeilToInt(Len / .14f));
		const float StepL = Len / N;
		for (int32 k = 0; k < N; ++k)
		{
			const FVector3f P = Pts[i] + D * ((k + .5f) * StepL);
			Emit(FSplat(P).Lifetime(Life).Rad(W).Stretch(StepL * .62f / W, 2, D).Color(L(TEXT("#f4f0ff"), 6.f)).Alpha(1.f).Fade(0.f, .35f).Flicker(.35f));
			if (bGlow && k % 2 == 0) Emit(FSplat(P).Lifetime(Life * 1.4f).Rad(.14f).Color(L(TEXT("#7a5cff"), 2.2f)).Alpha(.16f).Fade(0.f, .3f));
		}
	}
}

void FSFSpellFX::Crawl(float T, const FVector3f& C, int32 N)
{
	for (int32 j = 0; j < N; ++j)
		At(T + j * .06f, [this, C] { DrawBolt(BoltPts(C + Sph() * .3f, C + Sph() * .3f, 5, .15f), .012f, .09f, false); });
}

void FSFSpellFX::RockBurst(const FVector3f& P, int32 N, float S, float Upv)
{
	for (int32 i = 0; i < N; ++i)
	{
		const FVector3f V = Sph();
		Emit(FSplat(FVector3f(P.X + Rn(.3f), P.Y + Rn(.3f), P.Z)).Vel(FVector3f(Rn(1.1f) * S, Rn(1.1f) * S, Rand(2.4f, 4.4f) * S * Upv)).Grav(-12.f).Damp(.5f)
			  .Lifetime(Rand(.5f, .95f)).Rad(Rand(.035f, .06f) * S).Stretch(Rand(.6f, 1.7f), 2, V)
			  .Color(L(FMath::FRand() < .5f ? TEXT("#6d5a48") : TEXT("#8a7a68"), Rand(.7f, 1.1f))).Alpha(1.f).Fade(0.f, .7f));
	}
}

void FSFSpellFX::GroundImpact(const FVector3f& P, float S, const FLinearColor& Col)
{
	Shake(.4f * S);
	HitStop(.08f);
	Fringe(.8f);
	FLightDesc D;
	D.Pos = Up(P, .4f);
	D.Color = Col;
	D.I = 32.f * S;
	D.Life = .5f;
	D.bShadow = true;
	D.Attack = .01f;
	Light(D);
	for (int32 i = 0; i < 70; ++i)
	{
		const float A = i / 70.f * UE_TWO_PI, Sp = Rand(2.5f, 4.f) * S;
		Emit(FSplat(Up(P, .06f)).Vel(FVector3f(FMath::Cos(A) * Sp, FMath::Sin(A) * Sp, Rand(.1f, .5f))).Damp(3.5f).Lifetime(Rand(.6f, 1.f)).Rad(.08f, .2f)
			  .Color(L(TEXT("#8a7558"), .8f)).Alpha(.45f).Fade(.05f, .35f));
	}
	for (int32 i = 0; i < 50; ++i)
	{
		const float A = i / 50.f * UE_TWO_PI;
		Emit(FSplat(Up(P, .05f)).Vel(FVector3f(FMath::Cos(A) * 5.f * S, FMath::Sin(A) * 5.f * S, 0.f)).Damp(5.f).Lifetime(.5f).Rad(.05f, .1f).Stretch(.2f, 2)
			  .Color(Col * 1.5f).Alpha(.6f).Fade(0.f, .25f));
	}
	RockBurst(P, FMath::RoundToInt(40.f * S), S);
	for (int32 i = 0; i < 10; ++i)
	{
		const float A = FMath::FRand() * UE_TWO_PI;
		Emit(FSplat(FVector3f(P.X + FMath::Cos(A) * .35f, P.Y + FMath::Sin(A) * .35f, P.Z + .03f)).Lifetime(Rand(3.f, 4.5f)).Rad(.018f)
			  .Stretch(12.f, 2, FVector3f(FMath::Cos(A), FMath::Sin(A), 0.f)).Color(L(TEXT("#1a120c"), .6f)).Alpha(.8f).Fade(.02f, .7f));
	}
}

void FSFSpellFX::Dome(const FSFFxHit& H, float S)
{
	const FVector3f C0 = Up(H.Feet, H.H * .45f);
	const float R = .62f * H.H / 1.25f;
	const int32 N = FMath::RoundToInt(110.f * S);
	for (int32 i = 0; i < N; ++i)
	{
		const float Y = 1.f - 2.f * (i + .5f) / N;
		if (Y < -.35f) continue;
		const float Rr = FMath::Sqrt(1.f - Y * Y), Ph = i * 2.39996f;
		const FVector3f Nrm(FMath::Cos(Ph) * Rr, FMath::Sin(Ph) * Rr, Y);
		Emit(FSplat(C0 + Nrm * R).Delay((Y + .35f) * .3f).Lifetime(1.25f).Rad(.075f).Stretch(.2f, 2, Nrm)
			  .Color(i % 3 ? L(TEXT("#9fe8ff"), 2.1f) : L(TEXT("#ffe7a0"), 2.6f)).Alpha(.55f).Fade(.15f, .6f).Motion(ESplatFn::Grow).Param(0, .12f));
	}
	Glyph(H.Feet, .55f, L(TEXT("#9fe8ff"), 2.f), 1.4f, 1.6f);
	FLightDesc D;
	D.Pos = C0;
	D.Color = L(TEXT("#9fe8ff"));
	D.I = 14.f;
	D.Life = 1.3f;
	D.Curve = 1.f;
	D.Attack = .2f;
	Light(D);
}

void FSFSpellFX::SunImpact(const FVector3f& T, float S)
{
	const FRampSet& R = Ramps();
	Flash(Up(T, .4f), .8f * S, L(TEXT("#fff6d8"), 5.f), .16f);
	FLightDesc D;
	D.Pos = Up(T, .35f);
	D.Color = L(TEXT("#ffd56a"));
	D.I = 55.f * S;
	D.Life = .7f;
	D.Attack = .01f;
	Light(D);
	for (int32 i = 0; i < FMath::RoundToInt(220.f * S); ++i)
	{
		const float A = FMath::FRand() * UE_TWO_PI, Rr = FMath::Sqrt(FMath::FRand()) * .38f * S;
		Emit(FSplat(FVector3f(T.X + FMath::Cos(A) * Rr, T.Y + FMath::Sin(A) * Rr, T.Z + Rand(0.f, 4.5f))).Vel(FVector3f(0.f, 0.f, Rand(.5f, 2.f))).Lifetime(Rand(.4f, .8f))
			  .Rad(.06f, .16f).Stretch(3.f, 2).WithRamp(R.Holy).Alpha(.5f).Fade(0.f, .3f));
	}
	for (int32 i = 0; i < 70; ++i)
	{
		const float A = i / 70.f * UE_TWO_PI;
		Emit(FSplat(Up(T, .05f)).Vel(FVector3f(FMath::Cos(A) * 4.f * S, FMath::Sin(A) * 4.f * S, 0.f)).Damp(4.5f).Lifetime(.6f).Rad(.07f, .14f).Stretch(.2f, 2)
			  .Color(L(TEXT("#ffd56a"), 3.f)).Alpha(.7f).Fade(0.f, .2f));
	}
	for (int32 i = 0; i < 90; ++i)
		Emit(FSplat(FVector3f(T.X + Rn(.6f), T.Y + Rn(.6f), T.Z + Rand(0.f, .3f))).Vel(FVector3f(0.f, 0.f, Rand(.5f, 1.6f))).Damp(.8f).Delay(Rand(0.f, .4f))
			  .Lifetime(Rand(.8f, 1.5f)).Rad(.02f).Color(L(TEXT("#ffe9a8"), 4.f)).Alpha(.9f).Flicker(.3f).Fade(.1f, .4f));
	for (int32 i = 0; i < 30; ++i)
	{
		FVector3f V = Sph();
		V.Z = FMath::Abs(V.Z);
		Emit(FSplat(FVector3f(T.X + Rn(.8f), T.Y + Rn(.8f), T.Z + Rand(1.f, 2.4f))).Vel(FVector3f(0.f, 0.f, -Rand(.2f, .45f))).Lifetime(Rand(1.8f, 2.8f)).Delay(Rand(0.f, .5f))
			  .Rad(.045f).Stretch(.3f, 2, V).Color(L(TEXT("#fff2c8"), 2.f)).Alpha(.85f).Fade(.15f, .6f).Motion(ESplatFn::Sway).Param(0, FMath::FRand() * 6.f).Param(1, 2.2f).Param(2, .45f));
	}
}

void FSFSpellFX::SunDescend(float T0, const FVector3f& T, float S, bool bDeco)
{
	At(T0, [this, T, S, bDeco] {
		FLightDesc D;
		D.Pos = Up(T, 3.2f);
		D.Color = L(TEXT("#ffe3a0"));
		D.I = (bDeco ? 30.f : 110.f) * S;
		D.Life = 1.2f;
		D.bShadow = !bDeco;
		D.Attack = .3f;
		D.Curve = 2.f;
		Light(D);
		for (int32 r = 0; r < 3; ++r)
		{
			const float Y0 = T.Z + 3.2f + r * .7f, Rr = (.75f - r * .15f) * S;
			const int32 N = bDeco ? 16 : 40;
			for (int32 i = 0; i < N; ++i)
			{
				const float A = i / static_cast<float>(N) * UE_TWO_PI;
				Emit(FSplat(FVector3f(T.X + FMath::Cos(A) * Rr, T.Y + FMath::Sin(A) * Rr, Y0)).Vel(FVector3f(0.f, 0.f, -(Y0 - T.Z - .1f) / .42f)).Lifetime(.42f).Delay(r * .05f)
					  .Rad(.05f).Stretch(.25f, 2).Color(L(TEXT("#ffe7a0"), 3.2f)).Alpha(.85f).Fade(.1f, .75f));
			}
		}
	});
	During(T0, .3f, [this, T, S, bDeco](float K, float) {
		const float YLow = T.Z + 7.f * (1.f - K);
		for (int32 i = 0; i < (bDeco ? 8 : 22); ++i)
			Emit(FSplat(FVector3f(T.X + Rn(.07f), T.Y + Rn(.07f), Rand(YLow, T.Z + 7.f))).Lifetime(.35f).Rad(.055f * S).Stretch(Rand(6.f, 10.f), 2)
				  .Color(L(TEXT("#fff1c2"), 4.f)).Alpha(.75f).Fade(0.f, .3f));
	});
}

// ------------------------------------------------------------------ spells
namespace
{
// Short-lived, collision-free world meshes. All dimensions below are centimetres.
void SFEmitBurst(AActor* Actor, const FString& Kind, FVector Point, float Size)
{
	if (!Actor || !Actor->GetWorld()) return;
	const FString Name = TEXT("NS_SF_") + Kind;
	const FString Path = TEXT("/Game/Splatfall/VFX/") + Name + TEXT(".") + Name;
	auto* System = LoadObject<UNiagaraSystem>(nullptr, *Path, nullptr, LOAD_NoWarn | LOAD_Quiet);
	if (!System) return;
	UNiagaraFunctionLibrary::SpawnSystemAtLocation(Actor, System, Point, FRotator::ZeroRotator,
		FVector(Size), true, true, ENCPoolMethod::AutoRelease);
}

static UStaticMeshComponent* SFCreatePiece(AActor* Actor, const TCHAR* Shape, FLinearColor Tint)
{
	if (!Actor || !Actor->GetWorld()) return nullptr;
	const FString Path = FString::Printf(TEXT("/Engine/BasicShapes/%s.%s"), Shape, Shape);
	auto* Mesh = LoadObject<UStaticMesh>(nullptr, *Path);
	auto* Surface = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
	if (!Mesh || !Surface) return nullptr;
	auto* Part = NewObject<UStaticMeshComponent>(Actor, NAME_None, RF_Transient);
	Part->SetMobility(EComponentMobility::Movable);
	Part->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Part->SetGenerateOverlapEvents(false);
	Part->SetCanEverAffectNavigation(false);
	Part->SetCastShadow(false);
	Part->SetStaticMesh(Mesh);
	auto* MID = UMaterialInstanceDynamic::Create(Surface, Part);
	MID->SetVectorParameterValue(TEXT("Color"), Tint);
	Part->SetMaterial(0, MID);
	Part->SetWorldScale3D(FVector(.001));
	Part->RegisterComponent();
	return Part;
}

// Camera-facing ink strokes in metre space. Keep the centre open for the unit.
// Delay lives on the splat so no extra gameplay timers or hit events are needed.
void PaintImpact(USFSplatComponent& Pool, const FString& Skill, int32 Rank,
                 const FSFFxHit& Hit, const FVector3f& X, const FVector3f& Y)
{
	const int32 Tier = FMath::Clamp(Rank, 1, 3);
	const float Scale = FMath::Clamp(Hit.H / 1.25f, .8f, 1.35f) * (.9f + .1f * Tier);
	const FVector3f O = Hit.Chest();
	auto Ray = [&](float A) { return X * FMath::Cos(A) + Y * FMath::Sin(A); };
	auto Stroke = [&](FVector3f A, FVector3f B, FLinearColor Ink, float Delay,
	                  float Width, float Life, FVector3f Drift)
	{
		const FVector3f D = (B - A) * Scale;
		const float W = Width * Scale;
		Pool.Add(FSplat(O + (A + B) * (.5f * Scale)).Delay(Delay).Lifetime(Life)
			.Rad(W, W * .64f).Stretch(.36f * D.Size() / W, 2, D.GetSafeNormal())
			.Color(Ink).Alpha(.88f).Fade(.09f, .48f).Vel(Drift * Scale));
	};
	const FLinearColor Pearl = L(TEXT("#fff6db"), 3.f);
	if (Skill == TEXT("fireball") || Skill == TEXT("bomb"))
	{
		// Broken corona, with rising hooked tips on the hotter ranks.
		const int32 N = Skill == TEXT("bomb") ? 8 : 7 + 2 * Tier;
		const FLinearColor Ember = L(TEXT("#ff5318"), 3.f);
		for (int32 I = 0; I < N; ++I)
		{
			const float A = UE_TWO_PI * I / N;
			const FVector3f V = Ray(A) * 1.15f + Y * .42f;
			const FVector3f Tip = Ray(A + .16f) * (I % 2 ? .55f : .73f);
			Stroke(Ray(A) * .28f, Tip, Ember, .045f, .055f, .34f, V);
			Stroke(Ray(A) * .30f, Tip, Pearl, .045f, .017f, .19f, V);
			if (Tier > 1) Stroke(Tip, Tip + Y * .21f, Ember, .095f, .027f, .29f, V);
		}
	}
	else if (Skill == TEXT("frost"))
	{
		const FLinearColor Ice = L(TEXT("#62dfff"), 2.6f);
		for (int32 I = 0; I < 6; ++I)
		{
			const float A = UE_TWO_PI * I / 6.f;
			const FVector3f D = Ray(A);
			Stroke(D * .21f, D * .72f, Pearl, .03f, .027f, .44f, D * .24f);
			for (int32 J = 0; J < Tier - (I % 2 && Tier == 3 ? 1 : 0); ++J)
			{
				const FVector3f P = D * (.56f - .13f * J);
				for (int32 Side : {-1, 1})
					Stroke(P, P + Ray(A + Side * .83f) * .22f, Ice, .065f + .02f * J,
					       .022f, .38f, D * .24f);
			}
		}
	}
	else if (Skill == TEXT("chain"))
	{
		const FLinearColor Arc = L(TEXT("#9280ff"), 3.f);
		for (int32 I = 0; I < 3 + Tier; ++I)
		{
			const float A = UE_TWO_PI * I / (3 + Tier) + .31f;
			const FVector3f D = Ray(A), V = D * .65f;
			const FVector3f P = Ray(A + .38f) * .53f, Q = D * .43f;
			Stroke(D * .16f, P, Pearl, 0.f, .023f, .13f, V);
			Stroke(P, Q, Arc, .018f, .032f, .16f, V);
			Stroke(Q, Ray(A + .17f) * .86f, Pearl, .035f, .019f, .14f, V);
		}
	}
	else if (Skill == TEXT("renewal") || Skill == TEXT("sanctuary") || Skill == TEXT("sunlance"))
	{
		const bool Heal = Skill == TEXT("renewal");
		const bool Sunbeam = Skill == TEXT("sunlance");
		const FLinearColor Tint = L(Heal ? TEXT("#62ffb0") : TEXT("#ffbd42"), 2.4f);
		const int32 N = Heal ? 6 : Sunbeam ? 10 : 8;
		for (int32 I = 0; I < N; ++I)
		{
			const float A = UE_TWO_PI * I / N;
			const FVector3f D = Ray(A), Tangent = Ray(A + UE_TWO_PI * .25f);
			const FVector3f V = Heal ? Y * .78f : D * (Sunbeam ? .88f : .10f);
			const float T = Heal ? I * .032f : .06f;
			const FVector3f Base = D * .32f, Tip = D * (Sunbeam && I % 2 == 0 ? 1.f : .69f);
			for (int32 Side : {-1, 1})
			{
				const FVector3f P = D * .51f + Tangent * (Side * (Sunbeam ? .045f : .13f));
				Stroke(Base, P, Tint, T, .026f, .46f, V);
				Stroke(P, Tip, Pearl, T, .018f, .46f, V);
			}
			if (!Heal && !Sunbeam)
				Stroke(Tip, Ray(A + UE_TWO_PI / N) * .69f, Tint, T, .02f, .46f, V);
		}
	}
	else if (Skill == TEXT("hex") || Skill == TEXT("voidbolt"))
	{
		const FLinearColor VoidInk = L(TEXT("#c050ff"), 2.6f);
		for (int32 I = 0; I < 3; ++I)
			for (int32 J = 0; J < 10; ++J)
			{
				const float A = UE_TWO_PI * I / 3.f + J * .17f;
				const float R = .83f - .05f * J;
				Stroke(Ray(A) * R, Ray(A + .17f) * (R - .05f), VoidInk,
				       J * .015f, .035f, .32f, Ray(A) * -.94f);
			}
	}
	else
	{
		const bool Heavy = Skill == TEXT("slam") || Skill == TEXT("leap") || Skill == TEXT("shockwave");
		const int32 N = Heavy ? 10 : 5;
		for (int32 I = 0; I < N; ++I)
		{
			const FVector3f D = Ray(UE_TWO_PI * I / N + .46f);
			Stroke(D * .12f, D * (I % 2 ? .4f : .72f), Pearl, .01f, .023f, .18f, D * 1.4f);
		}
	}
}
}

bool FSFFxCast::WhiteMagic() const
{
	return Id==TEXT("renewal") || Id==TEXT("sunthread") || Id==TEXT("sanctuary") || Id==TEXT("sunlance");
}

FLinearColor FSFFxCast::WhiteTint() const
{
	if (Art==TEXT("purify")) return L(TEXT("#8ffaff"));
	if (Art==TEXT("rebirth") || Art==TEXT("seraph")) return L(TEXT("#ffc5ca"));
	if (Art==TEXT("daybreak") || Art==TEXT("mend")) return L(TEXT("#beef7c"));
	if (Art==TEXT("protect") || Art==TEXT("haven")) return L(TEXT("#88e7f8"));
	if (Art==TEXT("shell") || Art==TEXT("celestial")) return L(TEXT("#beafff"));
	if (Art==TEXT("hallow") || Art==TEXT("veil")) return L(TEXT("#fff1b2"));
	if (Art==TEXT("revelation") || Art==TEXT("judgment")) return L(TEXT("#ffab68"));
	if (Art==TEXT("trinity") || Art==TEXT("radiance")) return L(TEXT("#fff3da"));
	if (Id==TEXT("sunthread")) return L(TEXT("#ffae53"));
	if (Id==TEXT("sanctuary")) return L(TEXT("#70beff"));
	if (Id==TEXT("sunlance")) return L(TEXT("#ffde70"));
	return L(TEXT("#6affc4"));
}

// Dedicated Niagara timelines bypass Play. Attach the same camera-facing brushwork
// to their actual contacts without scheduling another hit or touching terrain.
TFunction<void(int32)> FSFSpellFX::PaintedLanding(const FSFFxCast& C, TFunction<void(int32)> Land)
{
	if (!Splats || FParse::Param(FCommandLine::Get(),TEXT("FXNoParticles"))) return Land;
	return [this, OnHit=MoveTemp(Land), Targets=C.Hits, Skill=C.Id, Rank=C.Lv](int32 Index)
	{
		if (Splats && Targets.IsValidIndex(Index) && !Targets[Index].bMiss)
		{
			FVector3f Right, Vertical;
			CamBasis(Right, Vertical);
			if (UsesPaint()) PaintImpact(*Splats, Skill, Rank, Targets[Index], Right, Vertical);
		}
		OnHit(Index);
	};
}

// Transient geometry only. The battle owns targets, tiles, damage and duration.
namespace
{
struct FHolyShape
{
	TArray<FVector> Vertices, Normals;
	TArray<int32> Faces[2];
	void Quad(FVector A,FVector B,FVector C,FVector D,int32 Layer)
	{
		const int32 J=Vertices.Num();
		Vertices.Append({A,B,C,D});
		for(int32 I=0;I<4;++I) Normals.Add(FVector::UpVector);
		Faces[Layer].Append({J,J+1,J+2,J,J+2,J+3,J+2,J+1,J,J+3,J+2,J});
	}
	static FVector AtAngle(float A,float R,float Z)
	{
		return FVector(R*FMath::Cos(A),R*FMath::Sin(A),Z);
	}
	void Band(float R,float Z,float W,int32 Layer,int32 Sides=40)
	{
		for(int32 I=0;I<Sides;++I)
		{
			const float A=UE_TWO_PI*I/Sides,B=UE_TWO_PI*(I+1)/Sides;
			Quad(AtAngle(A,R,Z),AtAngle(B,R,Z),AtAngle(B,R+W,Z),AtAngle(A,R+W,Z),Layer);
		}
	}
	void Gem(FVector P,FVector Axis,FVector Cross,int32 Layer)
	{
		Quad(P-Axis,P+Cross,P+Axis,P-Cross,Layer);
	}
	UProceduralMeshComponent* Spawn(AActor* Actor,FVector Position,FLinearColor Tint) const
	{
		auto* Mat=LoadObject<UMaterialInterface>(nullptr,TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
		if(!Actor || !Mat || Vertices.IsEmpty()) return nullptr;
		auto* Part=NewObject<UProceduralMeshComponent>(Actor,NAME_None,RF_Transient);
		Part->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Part->SetCanEverAffectNavigation(false);
		Part->SetGenerateOverlapEvents(false);
		Part->SetCastShadow(false);
		Part->SetWorldLocation(Position);
		Part->RegisterComponent();
		for(int32 I=0;I<2;++I)
		{
			if(Faces[I].IsEmpty()) continue;
			Part->CreateMeshSection(I,Vertices,Faces[I],Normals,TArray<FVector2D>(),TArray<FColor>(),TArray<FProcMeshTangent>(),false);
			auto* Dye=UMaterialInstanceDynamic::Create(Mat,Part);
			Dye->SetVectorParameterValue(TEXT("Color"),I ? FLinearColor(3.4f,3.2f,2.6f) : Tint);
			Part->SetMaterial(I,Dye);
		}
		return Part;
	}
};
}

void FSFSpellFX::HolyMeshes(const FSFFxCast& C,float Size)
{
	const bool Judgment=C.Art==TEXT("judgment");
	const bool Dome=C.Id==TEXT("sanctuary");
	const int32 Rank=Judgment ? 3 : FMath::Clamp(C.Lv,1,3);
	const float Unit=Size*.01f;
	TArray<FVector3f> Targets;
	for(const auto& H:C.Hits) if(!H.bMiss) Targets.AddUnique(H.Feet);
	if(Targets.IsEmpty() && C.Hits.IsEmpty()) Targets.Add(C.Target);
	for(int32 K=0;K<Targets.Num();++K)
	{
		const FVector3f Feet=Targets[K];
		const bool Heal=C.Id==TEXT("renewal") || C.Hits.ContainsByPredicate([Feet](const FSFFxHit& H){return H.bHeal && H.Feet.Equals(Feet,.01f);});
		const FVector Origin=FVector(Feet)*100.+FVector(0,0,4);
		const FLinearColor Ink=Heal ? FLinearColor(.06f,1.85f,.85f) : Dome ? FLinearColor(.12f,.68f,2.f) :
			Judgment ? FLinearColor(2.5f,.48f,.055f) : FLinearColor(2.6f,1.24f,.07f);
		if(K<4)
		{
			SpellBurst(Heal ? TEXT("White/NS_Spell_Holy_Renewal") : Dome ? TEXT("White/NS_Spell_Holy_Sanctuary") :
				TEXT("White/NS_Spell_Holy_Sunlance"),Up(Feet,.12f),Size);
			FLightDesc Glow;
			Glow.Pos=Up(Feet,.53f);
			Glow.Color=Ink;
			Glow.I=5.f+Rank*1.5f;
			Glow.Life=.38f;
			Light(Glow);
		}
		FHolyShape Body, Details;
		const float Spin=K*.71f;
		if(Heal)
		{
			// Corkscrews narrow into tips. Folded leaves drift in the opposite direction.
			for(int32 I=0;I<Rank+1;++I)
			{
				auto Point=[&](float T,float Offset){
					return FHolyShape::AtAngle(Spin+UE_TWO_PI*I/(Rank+1)+T*4.8f,30.f+12.f*FMath::Sin(UE_PI*T),T*108.f+Offset*FMath::Sin(UE_PI*T));
				};
				for(int32 J=0;J<24;++J)
				{
					const float A=J/24.f,B=(J+1)/24.f;
					Body.Quad(Point(A,0),Point(B,0),Point(B,5.f),Point(A,5.f),0);
					Body.Quad(Point(A,5.f),Point(B,5.f),Point(B,6.5f),Point(A,6.5f),1);
				}
			}
			for(int32 I=0;I<5+Rank*3;++I)
			{
				const float A=I*2.4f;
				const FVector P=FHolyShape::AtAngle(A,30+I%4*6,I*37%92);
				Details.Gem(P,FHolyShape::AtAngle(A,6,9),FHolyShape::AtAngle(A+UE_HALF_PI,4,1),I%2);
			}
		}
		else if(Dome)
		{
			// Open, arched panels keep the protected unit visible from every side.
			const int32 N=5+Rank;
			const float Radius=42.f+Rank*2.f;
			for(int32 I=0;I<N;++I)
			{
				const float A=UE_TWO_PI*I/N;
				auto Rib=[&](float T,float W){
					return FHolyShape::AtAngle(A,Radius*FMath::Cos(T)+W,145.f*FMath::Sin(T))+FHolyShape::AtAngle(A+UE_HALF_PI,W,0);
				};
				for(int32 J=0;J<16;++J)
				{
					float T=UE_HALF_PI*J/16.f,U=UE_HALF_PI*(J+1)/16.f;
					Body.Quad(Rib(T,-1),Rib(U,-1),Rib(U,1),Rib(T,1),J>13 ? 1 : 0);
				}
				Details.Gem(FHolyShape::AtAngle(A,Radius,23),FVector(0,0,12),FHolyShape::AtAngle(A+UE_HALF_PI,5,0),1);
			}
			Body.Band(Radius,2,2.3f,1,N);
			Body.Band(Radius*.72f,101,1.6f,0,N);
			Details.Band(Radius-3,1,2,0,N);
		}
		else
		{
			const float Height=Judgment ? 295.f : 175.f+Rank*27.f;
			const int32 N=Judgment ? 8 : Rank+3;
			// Fluted shafts with an open middle, a bright tapered tip and airborne shards.
			for(int32 I=0;I<N;++I)
			{
				const float A=UE_TWO_PI*I/N+Spin;
				const float H=Height*(I%2 ? .75f : 1.f);
				Body.Quad(FHolyShape::AtAngle(A,7,3),FHolyShape::AtAngle(A-.17f,26,.32f*H),
					FHolyShape::AtAngle(A,17,H),FHolyShape::AtAngle(A+.17f,26,.32f*H),I%2);
				Details.Gem(FHolyShape::AtAngle(A,32,23+I*19%42),FHolyShape::AtAngle(A,6,14),FHolyShape::AtAngle(A+UE_HALF_PI,4,0),I%2);
			}
			Body.Band(27,Height*.64f,2.8f,1,N);
			Details.Band(31,1,2,0,24);
			if(Judgment) Body.Band(32,Height*.72f,2,0,N);
		}
		const float Life=Heal ? 1.05f : Dome ? 1.12f : .72f;
		for(int32 Layer=0;Layer<2;++Layer)
		{
			TWeakObjectPtr<UProceduralMeshComponent> Part=(Layer ? Details : Body).Spawn(Owner,Origin,Ink);
			if(!Part.IsValid()) continue;
			Part->SetWorldScale3D(FVector(.001));
			During(0.f,Life,[Part,Layer,Heal,Dome,Origin,Unit](float T,float){
				if(!Part.IsValid()) return;
				if(T>=1.f){ Part->DestroyComponent(); return; }
				const float Open=FMath::SmoothStep(0.f,.16f,T);
				const float Close=1.f-FMath::SmoothStep(.62f,1.f,T);
				const float R=FMath::Max(.001f,Unit*(.5f+.5f*Open)*Close);
				const float Lift=Heal ? T*(Layer ? 95.f : 53.f) : Dome ? 0.f : Layer ? 68.f*4*T*(1-T) : (1.f-Open)*145.f;
				Part->SetWorldLocationAndRotation(Origin+FVector(0,0,Lift*Unit),FRotator(0,T*(Layer ? -1 : 1)*(Heal ? 152.f : Dome ? 24.f : 39.f),0));
				Part->SetWorldScale3D(FVector(R,R,FMath::Max(.001f,Unit*Open*Close)));
			});
		}
	}
}

float FSFSpellFX::White(const FSFFxCast& C, float Size, TFunction<void(int32)> Land, TFunction<void()> Ground)
{
	if (UsesSystems() && (C.Art==TEXT("renewal") || C.Art==TEXT("sanctuary") || C.Art==TEXT("sunlance") || C.Art==TEXT("judgment")))
	{
		ChargeSeconds=.4f;
		CastOverlay(0.f,C,C.WhiteTint(),.4f);
		At(.6f,[this,C,Size,Ground,Land]{
			Ground();
			for(int32 I=0;I<C.Hits.Num();++I) Land(I);
			if(!FParse::Param(FCommandLine::Get(),TEXT("FXNoParticles"))) HolyMeshes(C,Size);
		});
		return 1.12f;
	}
	if (C.Id != TEXT("sunthread")) Land = PaintedLanding(C, MoveTemp(Land));
	const bool Particles = !FParse::Param(FCommandLine::Get(),TEXT("FXNoParticles"));
	const bool Thread = C.Id==TEXT("sunthread"), Shield = C.Id==TEXT("sanctuary"), Sun = C.Id==TEXT("sunlance");
	const FVector3f Hand = C.Hand(C.Target);
	const FLinearColor Tint = C.WhiteTint();
	if (Particles)
	{
		for (int32 J=0; J<10; ++J)
		{
			const float A = J*UE_PI*.2f;
			const FVector3f Offset(.32f*FMath::Cos(A),.32f*FMath::Sin(A),.10f*FMath::Sin(2*A));
			Emit(FSplat(Hand+Offset).Delay(J*.014f).Vel(-Offset*4.f).Lifetime(.25f)
				.Rad(.023f,.052f).Color(Tint).Alpha(.72f).Fade(.1f,.35f));
		}
		if (Thread)
		{
			const FVector3f End = C.Hits.IsEmpty() ? Up(C.Target,.5f) : C.Hits[0].Chest();
			FVector3f Side = FVector3f::CrossProduct(End-Hand,FVector3f::UpVector).GetSafeNormal();
			if (Side.IsNearlyZero()) Side = FVector3f(1,0,0);
			for (int32 J=0; J<=32; ++J)
			{
				const float T = J/32.f;
				const FVector3f P = Up(FMath::Lerp(Hand,End,T),.32f*FMath::Sin(UE_PI*T));
				for (float Sign : {-1.f,1.f})
					Emit(FSplat(P+Side*(Sign*.115f*FMath::Sin(T*UE_PI*4))).Delay(.4f+T*.2f)
						.Lifetime(.19f).Rad(.052f,.012f).Color(Sign>0 ? Tint : L(TEXT("#fff4cf"))).Alpha(.9f).Fade(.05f,.5f));
			}
		}
		else if (!Sun)
			Flight(.4f,Hand,Up(C.Target,.18f),.2f,.23f,[this,Tint](const FVector3f& P,float,const FVector3f&,float) {
				Emit(FSplat(P).Lifetime(.16f).Rad(.09f,.02f).Color(Tint).Alpha(.8f).Fade(.04f,.55f));
			});
		else
			for (const auto& H : C.Hits)
				Emit(FSplat(Up(H.Feet,1.32f)).Delay(.4f).Vel(FVector3f(0,0,-5.f)).Lifetime(.24f)
					.Rad(.065f).Stretch(7.f,2,FVector3f::UpVector).Color(Tint).Alpha(.7f).Fade(.05f,.35f));
	}
	At(.6f,[this,C,Size,Land,Ground,Tint,Shield,Thread,Sun,Particles] {
		Ground();
		for (int32 I=0; I<C.Hits.Num(); ++I) Land(I);
		if (!Particles) return;
		// Even an empty Sanctuary gets a sigil. Global heals only draw at actual recipients.
		TArray<FVector3f> Points;
		// Prioritize occupied tiles when a large blessing exceeds the Niagara budget.
		for (const auto& H : C.Hits) if (!H.bMiss) Points.AddUnique(H.Feet);
		if (Shield)
			for (const auto& Tile : C.AoeTiles) Points.AddUnique(Tile);
		if (Points.IsEmpty() && C.Hits.IsEmpty()) Points.Add(C.Target);
		for (const auto& P : C.PillarTiles)
			Emit(FSplat(Up(P,.33f)).Lifetime(.22f).Rad(.045f,.022f).Stretch(6.f,2,FVector3f::UpVector)
				.Color(Tint).Alpha(.48f).Fade(.06f,.6f));
		for (const FVector3f& Feet : Points)
		{
			const FVector3f Center = Up(Feet,.13f);
			const bool Heal = Sun && C.Hits.ContainsByPredicate([&](const FSFFxHit& H) { return H.bHeal && H.Feet.Equals(Feet,.01f); });
			const FLinearColor Hue = Heal ? L(TEXT("#6affc4")) : Tint;
			SpellBurst(Thread ? TEXT("White/NS_Spell_Holy_SunThread") : Shield ? TEXT("White/NS_Spell_Holy_Sanctuary") :
				Sun && !Heal ? TEXT("White/NS_Spell_Holy_Sunlance") : TEXT("White/NS_Spell_Holy_Renewal"),Center,Size);
			Flash(Center,.19f,Hue*1.6f,.18f);
			const bool Grand = C.Lv==3 && C.Art!=C.Id;
			if (Grand || C.Art==TEXT("rebirth"))
			{
				// Paired wings unfurl low on either side of the recipient.
				for (float Side : {-1.f,1.f})
					for (int J=0; J<4; ++J)
					{
						const FVector3f Axis(Side*.7f,0,.7f-J*.12f);
						Emit(FSplat(Up(Center,.18f)+Axis*.34f).Vel(Axis*.54f).Lifetime(.36f)
							.Rad(.043f,.018f).Stretch(4.f,2,Axis).Color(Hue).Alpha(.76f).Fade(.08f,.45f));
					}
			}
			const int32 Count = Shield ? 12 : Sun && !Heal ? 8 : 6;
			for (int32 J=0; J<Count; ++J)
			{
				const float A = 2.f*UE_PI*J/Count;
				const FVector3f D(FMath::Cos(A),FMath::Sin(A),0);
				const FVector3f Tangent(-D.Y,D.X,0);
				if (Shield || Thread)
					Emit(FSplat(Center+D*.41f).Vel(FVector3f(0,0,Thread ? 1.6f : .75f)).Lifetime(.38f)
						.Rad(.038f,.015f).Stretch(Shield ? 3.4f : 4.f,2,Tangent).Color(Hue).Alpha(.88f).Fade(.05f,.48f));
				else if (Sun && !Heal)
					Emit(FSplat(Center+D*.22f).Lifetime(.24f).Rad(.06f,.014f)
						.Stretch(J%2 ? 2.f : 4.f,2,D).Color(Hue*2.1f).Alpha(.95f).Fade(.03f,.52f));
				else
					Emit(FSplat(Center+D*.12f).Vel(D*.76f+FVector3f(0,0,1.1f)).Lifetime(.4f)
						.Rad(.073f,.02f).Stretch(2.4f,2,D).Color(Hue).Alpha(.87f).Fade(.06f,.6f));
			}
		}
	});
	return 1.12f;
}

// Shared by battle and the lab. Keep the authored beats on the existing combat timeline.
int32 FSFSpellFX::PrepareCastEffects(FSFFxCast& C, const FString& AbilityId, float Size)
{
	if (Look!=ESFLook::Hybrid && Look!=ESFLook::Studio) return 0;
	const bool Fire = AbilityId==TEXT("fireball");
	if ((!Fire && AbilityId!=TEXT("frost")) || FParse::Param(FCommandLine::Get(),TEXT("FXNoParticles"))) return 0;
	const FString Base = Fire ? TEXT("NS_Spell_Fire_Hybrid") : TEXT("NS_Spell_Ice_Burst");
	const FString Body = Fire ? TEXT("NS_FireSpell_Hybrid") : TEXT("NS_IceSpell_Burst");
	const int32 AimIndex = C.LineCoords.IndexOfByKey(FIntPoint(C.Tx,C.Tz));
	const float Contact = Fire ? 1.1f : .62f + .1f*FMath::Max(0,AimIndex);
	int32 Count = 0;
	for (const FString& Key : TArray<FString>{Base+TEXT("Windup"),Body,Base+TEXT("Impact"),Base+TEXT("Aftermath")})
	{
		auto* Asset = LoadObject<UNiagaraSystem>(nullptr,*(TEXT("/Game/VFX/Spells/")+Key+TEXT(".")+Key),nullptr,LOAD_NoWarn|LOAD_Quiet);
		if (!Asset) continue;
		if (Key.EndsWith(TEXT("Impact"))) C.bAuthoredImpact = true;
		++Count;
		const float Delay = Key.EndsWith(TEXT("Windup")) ? FMath::Max(0.f,Contact-.45f) :
			Contact+(Key.EndsWith(TEXT("Aftermath")) ? .28f : 0.f);
		At(Delay,[this,AssetRef=TStrongObjectPtr<UNiagaraSystem>(Asset),Size,Point=C.Target,Rank=C.Lv,Radius=C.Aoe] {
			SpellPool.RemoveAll([](const auto& Item){return !Item.IsValid() || !Item->IsActive();});
			if (SpellPool.Num()>=4 || !AssetRef.IsValid()) return;
			auto* NC=UNiagaraFunctionLibrary::SpawnSystemAtLocation(Owner,AssetRef.Get(),FVector(Point)*100.,
				FRotator::ZeroRotator,FVector::OneVector,true,false,ENCPoolMethod::AutoRelease,true);
			if (!NC) return;
			NC->SetVariableFloat(TEXT("User.TileSize"),Size);
			NC->SetVariableFloat(TEXT("User.Density"),Scalability::GetQualityLevels().EffectsQuality<2 ? .5f : 1.f);
			NC->SetVariableFloat(TEXT("User.Radius"),float(Radius)+.5f);
			NC->SetVariableFloat(TEXT("User.Power"),Rank==3 ? 1.6f : Rank==2 ? 1.25f : 1.f);
			SpellPool.Add(NC);
			NC->Activate(true);
		});
	}
	UE_LOG(LogTemp,Display,TEXT("FXStudio %s packages=%d"),*C.Id,Count);
	return Count;
}

void FSFSpellFX::SpellBurst(const FString& Package, FVector3f Contact, float Size)
{
	if (!UsesSystems() || Look==ESFLook::Studio) return;
	SpellPool.RemoveAll([](const auto& Item) { return !Item.IsValid() || !Item->IsActive(); });
	if (SpellPool.Num() >= 4) return;
	const FString Name = FPaths::GetCleanFilename(Package);
	auto* System = LoadObject<UNiagaraSystem>(nullptr,*(TEXT("/Game/Splatfall/VFX/")+Package+TEXT(".")+Name));
	if (!System) return;
	auto* NC = UNiagaraFunctionLibrary::SpawnSystemAtLocation(Owner,System,FVector(Contact)*100.,FRotator::ZeroRotator,
		FVector::OneVector,true,false,ENCPoolMethod::AutoRelease,true);
	if (!NC) return;
	NC->SetVariableFloat(TEXT("User.TileSize"),Size);
	NC->SetVariableFloat(TEXT("User.Density"),Scalability::GetQualityLevels().EffectsQuality < 2 ? .5f : 1.f);
	NC->SetSystemFixedBounds(FBox(FVector(-Size),FVector(Size)));
	SpellPool.Add(NC);
	NC->Activate(true);
}

static UProceduralMeshComponent* BuildChainArc(AActor* Actor, const TArray<FVector3f>& Path,
	const FVector3f& View, int32 Rank)
{
	if (!Actor || Path.Num()<2) return nullptr;
	auto* Surface = LoadObject<UMaterialInterface>(nullptr,TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
	if (!Surface) return nullptr;
	auto* Arc = NewObject<UProceduralMeshComponent>(Actor,NAME_None,RF_Transient);
	Arc->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Arc->SetCanEverAffectNavigation(false);
	Arc->SetGenerateOverlapEvents(false);
	Arc->SetCastShadow(false);
	Arc->SetWorldLocation(FVector(Path[0])*100.);
	Arc->RegisterComponent();
	TArray<FVector> Vertices, Normals;
	TArray<int32> Faces[2];
	auto Trace = [&](const TArray<FVector3f>& Points, float Width, bool Fork)
	{
		FVector3f LastSide = FVector3f::ZeroVector;
		for (int32 J=0; J<Points.Num(); ++J)
		{
			const float U = float(J)/(Points.Num()-1);
			const float W = Width*(Fork ? 1.f-.96f*U : .50f+.50f*FMath::Sin(U*UE_PI));
			const FVector3f D = Points[FMath::Min(J+1,Points.Num()-1)]-Points[FMath::Max(J-1,0)];
			FVector3f Side = FVector3f::CrossProduct(View,D).GetSafeNormal();
			if (FVector3f::DotProduct(Side,LastSide)<0.f) Side = -Side;
			LastSide = Side;
			const int32 K = Vertices.Num();
			for (float V : {-1.f,-.36f,.36f,1.f})
			{
				Vertices.Add(FVector(Points[J]-Path[0])*100.+FVector(Side*V+View*(.58f*FMath::Abs(V)))*W);
				Normals.Add(FVector(-View));
			}
			if (J>0) for (int32 B=0; B<3; ++B)
			{
				const int32 A = K+B;
				auto& Section = Faces[B==1 ? 1 : 0];
				Section.Append({A-4,A-3,A, A,A-3,A+1, A,A-3,A-4, A+1,A-3,A});
			}
		}
	};
	Trace(Path,3.2f+.55f*Rank,false);
	for (int32 I=0; I<Rank; ++I)
	{
		const int32 J=3+I*3;
		if (!Path.IsValidIndex(J+1)) break;
		const FVector3f Dir = (Path.Last()-Path[0]).GetSafeNormal();
		const FVector3f Side = FVector3f::CrossProduct(View,Dir).GetSafeNormal()*(I%2 ? -1.f : 1.f);
		const FVector3f P = Path[J];
		Trace({P,P+Side*.18f+Dir*.06f,P+Side*.20f+Dir*.17f,P+Side*.41f+Dir*.23f},2.1f,true);
	}
	for (int32 Layer=0; Layer<2; ++Layer)
	{
		Arc->CreateMeshSection(Layer,Vertices,Faces[Layer],Normals,TArray<FVector2D>(),TArray<FColor>(),TArray<FProcMeshTangent>(),false);
		auto* Dye = UMaterialInstanceDynamic::Create(Surface,Arc);
		Dye->SetVectorParameterValue(TEXT("Color"),Layer ? FLinearColor(3.f,4.f,6.f) : FLinearColor(.28f,.06f,1.8f));
		Arc->SetMaterial(Layer,Dye);
	}
	return Arc;
}

float FSFSpellFX::Storm(const FSFFxCast& C, float Size, TFunction<void(int32)> Land, TFunction<void()> Ground)
{
	if (C.bAuthoredImpact && C.Id==TEXT("frost"))
	{
		ChargeSeconds=.4f;
		CastOverlay(0.f,C,L(TEXT("#78eaff")),.4f);
		if(C.LineTiles.IsEmpty()) return .76f;
		At(.62f,Ground);
		for(int32 J=0;J<C.Hits.Num();++J)
		{
			const int32 Step=C.LineCoords.IndexOfByKey(FIntPoint(C.Hits[J].Tx,C.Hits[J].Tz));
			if(Step!=INDEX_NONE) At(.62f+.10f*Step,[Land,J]{ Land(J); });
		}
		return .98f+.10f*(C.LineTiles.Num()-1);
	}
	if(UsesSystems() && C.Id==TEXT("chain"))
	{
		ChargeSeconds = .4f;
		CastOverlay(0.f,C,L(TEXT("#ad8aff")),.4f);
		const bool Particles = !FParse::Param(FCommandLine::Get(),TEXT("FXNoParticles"));
		FVector3f From = C.Hand(C.Target);
		float Time = .4f;
		for (int32 Index=0; Index<C.Hits.Num(); ++Index)
		{
			const FVector3f To = C.Hits[Index].Chest();
			if (Particles)
				At(Time,[this,From,To,Rank=C.Lv] {
					FVector3f Right, Vertical;
					CamBasis(Right,Vertical);
					const FVector3f View = FVector3f::CrossProduct(Right,Vertical);
					// The second strike redraws the path, never the gameplay hit.
					for (int32 Pulse=0; Pulse<2; ++Pulse)
					{
						auto Strike = [this,From,To,View,Rank,Pulse]{
							TWeakObjectPtr<UProceduralMeshComponent> Arc = BuildChainArc(Owner,
								BoltPts(From,To,12,Pulse ? .11f : .21f),View,Rank);
							At(Pulse ? .065f : .095f,[Arc]{ if (Arc.IsValid()) Arc->DestroyComponent(); });
						};
						if (Pulse) At(.105f,Strike); else Strike();
					}
				});
			Time += .04f;
			At(Time,[this,Land,Ground,Index,Particles,To,Size] {
				if (Index == 0) Ground();
				Land(Index);
				if (!Particles) return;
				FLightDesc Glow;
				Glow.Pos=To;
				Glow.Color=L(TEXT("#9772ff"));
				Glow.Life=.17f;
				Glow.I=14.f;
				Light(Glow);
				SpellBurst(TEXT("Storm/NS_Spell_Lightning_ChainLightning"),To,Size);
			});
			From = To;
			Time += .20f;
		}
		return Time+.36f;
	}
	Land = PaintedLanding(C, MoveTemp(Land));
	const bool Ice = C.Id == TEXT("frost");
	const bool Particles = !FParse::Param(FCommandLine::Get(),TEXT("FXNoParticles"));
	const int32 Count = Ice ? C.LineTiles.Num() : C.Hits.Num();
	const FLinearColor Tint = Ice ? L(TEXT("#88eaff")) : L(TEXT("#bd90ff"));
	FVector3f From = C.Hand(C.Target);
	if (Particles)
		for (int32 I=0; I<12; ++I)
		{
			const FVector3f Offset = Sph() * .32f;
			Emit(FSplat(From+Offset).Vel(-Offset*4.f).Delay(.013f*I).Lifetime(.25f)
				.Rad(.025f,.055f).Stretch(2.f,1).Color(Tint).Alpha(.68f).Fade(.12f,.4f));
		}

	float Time = .4f;
	for (int32 Index=0; Index<Count; ++Index)
	{
		const FVector3f To = Ice ? Up(C.LineTiles[Index],.28f) : C.Hits[Index].Chest();
		const float Travel = Ice ? (Index ? .10f : .22f) : .04f;
		if (Particles && Ice)
			Flight(Time,From,To,Travel,Index ? 0.f : .16f,
				[this,Tint](const FVector3f& P,float,const FVector3f& D,float) {
					Emit(FSplat(P).Lifetime(.15f).Rad(.082f,.021f).Stretch(7.f,2,D).Color(Tint).Alpha(.9f).Fade(0.f,.65f));
				});
		if (Particles && !Ice)
			At(Time,[this,From,To] {
				auto Path = BoltPts(From,To,12,.19f);
				DrawBolt(Path,.032f,.19f,true);
				DrawBolt(BoltPts(Path[6],Up(To,-.36f),6,.14f),.014f,.13f,false);
			});
		Time += Travel;
		TArray<int32> Contacts;
		if (Ice)
		{
			for (int32 J=0; J<C.Hits.Num(); ++J)
				if (C.LineCoords[Index] == FIntPoint(C.Hits[J].Tx,C.Hits[J].Tz)) Contacts.Add(J);
		}
		else Contacts.Add(Index);
		const bool AuthoredHere = Ice && C.bAuthoredImpact && C.LineCoords[Index] == FIntPoint(C.Tx,C.Tz);
		At(Time,[this,Land,Ground,Index,Contacts,Particles,Ice,To,Tint,Size,AuthoredHere] {
			if (Index == 0) Ground();
			for (int32 J : Contacts) Land(J);
			if (!Particles) return;
			Flash(To,.28f,Tint*2.f,.16f);
			if (Ice)
			{
				// Six dark-edged facets remain readable against pale water and snow.
				for (int32 J=0; J<6; ++J)
				{
					const float Angle = J*UE_PI/3.f;
					const FVector3f Axis = FVector3f(FMath::Cos(Angle),FMath::Sin(Angle),.6f).GetSafeNormal();
					const FVector3f Root = To+Axis*.23f;
					Emit(FSplat(Root).Lifetime(.25f).Rad(.075f,.018f).Stretch(3.4f,2,Axis)
						.Color(L(TEXT("#126899"))).Alpha(.96f).Fade(.06f,.48f));
					Emit(FSplat(Up(Root,.035f)).Lifetime(.23f).Rad(.042f,.01f).Stretch(5.f,2,Axis)
						.Color(L(TEXT("#bfffff"),2.f)).Alpha(1.f).Fade(.04f,.5f));
				}
			}
			if (!AuthoredHere) SpellBurst(Ice ? TEXT("Storm/NS_Spell_Ice_FrostLance") : TEXT("Storm/NS_Spell_Lightning_ChainLightning"),To,Size);
		});
		From = To;
		if (!Ice) Time += .20f;
	}
	return Time+.36f;
}

float FSFSpellFX::SquareFire(const FSFFxCast& C, float Size, TFunction<void(int32)> Land, TFunction<bool()> Impact)
{
	if(C.bAuthoredImpact)
	{
		ChargeSeconds=.8f;
		CastOverlay(0.f,C,L(TEXT("#ff9038")),.8f);
		At(1.1f,[Impact,Land,Count=C.Hits.Num()]{
			if(!Impact()) return;
			for(int32 I=0;I<Count;++I) Land(I);
		});
		return 1.8f;
	}
	Land = PaintedLanding(C, MoveTemp(Land));
	ChargeSeconds = .8f;
	const FVector Start = FVector(C.Hand(C.Target))*100. + FVector(0,0,10);
	const FVector End = FVector(C.Target)*100.+FVector(0,0,24);
	auto Spawn = [this,Size,AuthoredImpact=C.bAuthoredImpact](bool Windup,FVector Pos) -> UNiagaraComponent* {
		if (!UsesSystems() || Look==ESFLook::Studio || (!Windup && AuthoredImpact)) return nullptr;
		const FString Name = Windup ? TEXT("NS_Spell_Fire_FireballWindup") : TEXT("NS_Spell_Fire_Fireball");
		auto* Sys = LoadObject<UNiagaraSystem>(nullptr,*(TEXT("/Game/Splatfall/VFX/Fireball/")+Name+TEXT(".")+Name));
		if (!Sys || FParse::Param(FCommandLine::Get(),TEXT("FXNoParticles"))) return nullptr;
		auto* NC = UNiagaraFunctionLibrary::SpawnSystemAtLocation(Owner,Sys,Pos,FRotator::ZeroRotator,
			FVector::OneVector,true,false,ENCPoolMethod::AutoRelease,true);
		if (NC)
		{
			NC->SetVariableFloat(TEXT("User.TileSize"),Size);
			NC->SetVariableFloat(TEXT("User.Density"),Scalability::GetQualityLevels().EffectsQuality<2 ? .5f : 1.f);
			NC->SetSystemFixedBounds(FBox(FVector(-Size),FVector(Size)));
			NC->Activate(true);
		}
		return NC;
	};
	const auto Arc = [Start,End,Size](float K) {
		return FMath::Lerp(Start,End,K)+FVector(0,0,1.8f*Size*K*(1.f-K));
	};
	if (Splats && !FParse::Param(FCommandLine::Get(),TEXT("FXNoParticles")))
	{
		// Sample the same .80 to 1.10 second arc at fixed intervals, even on slow frames.
		const int32 Steps = Scalability::GetQualityLevels().EffectsQuality<2 ? 6 : 7+2*FMath::Clamp(C.Lv,1,3);
		for (int32 I=0; I<Steps; ++I)
		{
			const float K = float(I)/Steps;
			const FVector3f P(Arc(K)*.01);
			const FVector3f Axis((Arc(K+1.f/Steps)-Arc(K)).GetSafeNormal());
			const float Delay = .8f+.3f*K;
			Emit(FSplat(P).Delay(Delay).Lifetime(.16f).Rad(.095f,.016f).Stretch(2.6f,2,Axis)
				.Color(L(TEXT("#ff5720"),2.2f)).Alpha(.78f).Fade(.06f,.75f));
			Emit(FSplat(P).Delay(Delay).Lifetime(.09f).Rad(.042f,.012f).Stretch(4.f,2,Axis)
				.Color(L(TEXT("#ffe499"),3.f)).Alpha(.95f).Fade(.03f,.7f));
		}
	}
	At(.35f,[this,Spawn,Start,Arc] {
		TWeakObjectPtr<UNiagaraComponent> Ball = Spawn(true,Start);
		During(.45f,.3f,[Ball,Arc](float K,float) {
			if (Ball.IsValid() && Ball->IsActive())
				Ball->SetWorldLocation(Arc(K));
		});
	});
	At(1.1f,[this,Spawn,End,Impact,Land,Count=C.Hits.Num(),Rank=C.Lv] {
		// Gameplay and terrain still land when Niagara is disabled or culled.
		if (!Impact()) return;
		Spawn(false,End);
		if (Splats && !FParse::Param(FCommandLine::Get(),TEXT("FXNoParticles")))
		{
			// One airborne burst per cast, including empty tiles. The board alone owns residue.
			const FVector3f Center(End*.01);
			const float Scale = LVS(Rank);
			Flash(Center,.32f*Scale,L(TEXT("#ffcf74"),2.1f),.10f);
			FLightDesc Glow;
			Glow.Pos = Up(Center,.32f);
			Glow.Color = L(TEXT("#ff7224"));
			Glow.I = 19.f*Scale;
			Glow.Life = .64f;
			Glow.Attack = .025f;
			Glow.Curve = 2.f;
			Light(Glow);
			const int32 Rays = Scalability::GetQualityLevels().EffectsQuality<2 ? 8 : 10+4*Rank;
			for (int32 I=0; I<Rays; ++I)
			{
				const float A = UE_TWO_PI*I/Rays;
				const FVector3f Out(FMath::Cos(A),FMath::Sin(A),0.f);
				const FVector3f Side(-Out.Y,Out.X,0.f);
				const FVector3f Base = Center+Out*.2f;
				Emit(FSplat(Base).Vel(Out*(3.4f*Scale)).Damp(4.f).Lifetime(.42f)
					.Rad(.034f,.008f).Stretch(2.6f,2,Side).Color(L(TEXT("#ff8b24"),2.5f)).Alpha(.74f).Fade(.02f,.55f));
				const FVector3f V = Out*(1.6f+.32f*(I%5))+Side*(.3f*Rank);
				Emit(FSplat(Base).Vel(Up(V,1.65f+.46f*((I*5)%7))).Grav(-8.f).Damp(1.1f)
					.Lifetime(.38f+.055f*(I%6)).Rad(.023f,.005f).Stretch(4.f,1).WithRamp(Ramps().Fire).Alpha(.84f).Fade(.02f,.5f));
			}
		}
		for (int32 I=0; I<Count; ++I) Land(I);
	});
	return 1.8f;
}

float FSFSpellFX::Play(const FSFFxCast& C, TFunction<void(int32)> Land)
{
	ChargeSeconds = 0.f;
	if ((C.CasterClass==TEXT("ranger") && C.Id==TEXT("attack")) || C.Id==TEXT("pinshot") ||
		C.Id==TEXT("windpiercer") || C.Id==TEXT("arrowrain") || C.Id==TEXT("hawkeye"))
		return Archery(C, MoveTemp(Land));
	if (C.Lv >= 3)
	{
		const FVector3f Palm = C.Hand(C.Target);
		const FLinearColor Aura = L(C.Id == TEXT("fireball") ? TEXT("#ff8334") :
			C.Id == TEXT("chain") ? TEXT("#ad8aff") : C.Id == TEXT("frost") ? TEXT("#91efff") : TEXT("#ffdc8e"), 2.5f);
		for (int32 I = 0; I < 3; ++I)
			At(I * .105f, [this, Palm, Aura, I] { Glyph(Palm, .58f - I * .16f, Aura, .38f, I % 2 ? -4.f : 4.f); });
	}
	// Decorate the existing landing callback so pierces and bounces keep their timing.
	Land = [this, OnHit = MoveTemp(Land), Targets = C.Hits, Skill = C.Id, Rank = C.Lv](int32 Index)
	{
		if (Splats && Targets.IsValidIndex(Index) && !Targets[Index].bMiss)
		{
			FVector3f Right, Vertical;
			CamBasis(Right, Vertical);
			if (UsesPaint()) PaintImpact(*Splats, Skill, Rank, Targets[Index], Right, Vertical);
			const auto& H = Targets[Index];
			const FVector Feet = FVector(H.Feet) * 100.;
			const FVector Chest = FVector(H.Chest()) * 100.;
			const bool AnchorHit=Skill==TEXT("anchorfall"), DebtHit=Skill==TEXT("stormdebt"), ThreadHit=Skill==TEXT("sunthread");
			if (AnchorHit || DebtHit || ThreadHit)
			{
				const auto Hue=L(AnchorHit?TEXT("#ffad49"):DebtHit?TEXT("#ba83ff"):TEXT("#65ffcc"),2.6f);
				Glyph(Up(H.Feet,.04f),.74f,Hue,.84f,DebtHit?-2.f:1.f);
				if (AnchorHit) Shake(.19f);
				for (int32 J=0;J<32;++J)
				{
					const float T=J/32.f, A=T*2.f*PI;
					const FVector3f Out(FMath::Cos(A),FMath::Sin(A),0.f);
					const FVector3f P=H.Feet+Out*(AnchorHit?.76f:DebtHit?.44f:.30f)+
						FVector3f(0,0,AnchorHit?.09f:DebtHit?.65f+.21f*FMath::Sin(A*3.f):.1f+T*1.35f);
					const FVector3f Axis=AnchorHit?Out:DebtHit?FVector3f(-Out.Y,Out.X,0):FVector3f(0,0,1);
					Emit(FSplat(P).Delay(AnchorHit?.01f:T*.32f).Lifetime(.52f).Rad(.028f)
						.Stretch(4.f,2,Axis).Color(Hue).Alpha(.9f).Fade(.04f,.36f));
				}
			}
			const float Power = .8f + .13f * Rank;
			const bool Fire = Skill == TEXT("fireball") || Skill == TEXT("bomb");
			const bool Ice = Skill == TEXT("frost");
			const bool Arc = Skill == TEXT("chain");
			const bool Ward = Skill == TEXT("sanctuary");
			const bool Sun = Skill == TEXT("sunlance");
			if (UsesSystems() && (Fire || Arc || Ward || Sun || Skill == TEXT("renewal") || (Look==ESFLook::Unreal && Index==0)))
				SFEmitBurst(Owner, Fire ? TEXT("Flame") : Arc ? TEXT("Arc") : TEXT("Rune"), Feet + FVector(0,0,18), Power * .55f);
			if (UsesSystems() && Fire && Index == 0)
				At(.16f, [this, Feet] { SFEmitBurst(Owner, TEXT("Smoke"), Feet + FVector(0,0,26), .65f); });

			auto Piece = [this](const TCHAR* Shape, FLinearColor Tint, FVector Start, FVector End, FRotator Rotation,
				FVector Scale, float Delay, float Life)
			{
				if (!UsesSystems()) return;
				TWeakObjectPtr<UStaticMeshComponent> Part = SFCreatePiece(Owner, Shape, Tint);
				if (!Part.IsValid()) return;
				Part->SetWorldLocation(Start);
				During(Delay, Life, [Part, Start, End, Rotation, Scale](float U, float)
				{
					if (!Part.IsValid()) return;
					if (U >= 1.f) { Part->DestroyComponent(); return; }
					const float Rise = FMath::SmoothStep(0.f, .23f, U);
					const float Fall = FMath::SmoothStep(.58f, 1.f, U);
					Part->SetWorldLocationAndRotation(FMath::Lerp(Start, End, Rise), Rotation);
					Part->SetWorldScale3D(Scale * FMath::Max(.001f, Rise * (1.f - Fall)));
				});
			};
			if (Ice || Ward)
			{
				const int32 Count = Ward ? 6 : 3 + Rank;
				for (int32 I = 0; I < Count; ++I)
				{
					const float Yaw = 360.f * I / Count;
					const FVector Radial = FRotator(0,Yaw,0).Vector();
					const FVector Root = Feet + Radial * 39.;
					if (Ice)
					{
						const float Height = (I % 2 ? 78.f : 130.f) * Power;
						Piece(TEXT("Cone"), L(I % 2 ? TEXT("#1473bf") : TEXT("#45cffa"), 1.15f),
							Root, Root + Radial * 10. + FVector(0,0,Height * .48f), FRotator(-14,Yaw,0),
							FVector(.29,.19,Height / 100.f), I * .029f, .86f);
					}
					else
					{
						const FVector Top = Root + FVector(0,0,65);
						Piece(TEXT("Cube"), L(TEXT("#ffdd87"), 2.f), Root, Top, FRotator(0,Yaw,45),
							FVector(.035,.20,.20), I * .036f, 1.06f);
					}
				}
			}
			if (Sun)
			{
				const FVector High = Chest + FVector(0,0,155);
				const auto Gold = L(TEXT("#ffcd51"), 2.4f);
				Piece(TEXT("Cone"), Gold, High, Chest, FRotator(180,0,0), FVector(.17,.17,1.42), 0.f, .66f);
				Piece(TEXT("Cube"), Gold, High + FVector(0,0,62), Chest + FVector(0,0,62),
					FRotator(0,45,0), FVector(.08,.75,.065), 0.f, .66f);
			}
			// Residue is relative to the actual tile top, including elevated targets.
			if (Arc || Ice || Fire)
			{
				for (int32 I = 0; I < 7; ++I)
				{
					const float Angle = UE_TWO_PI * I / 7.f;
					const FVector3f D(FMath::Cos(Angle), FMath::Sin(Angle), 0);
					for (int32 J = 0; J < 3; ++J)
					{
						const FVector3f P = Up(H.Feet, .026f) + D * (.12f + .13f * J);
						const FVector3f Axis = (D + FVector3f(-D.Y,D.X,0) * (J % 2 ? .48f : -.48f)).GetSafeNormal();
						const auto Tint = L(Arc ? TEXT("#ac98ff") : Ice ? TEXT("#92eaff") : TEXT("#ff5418"), 2.f);
						Emit(FSplat(P).Delay(.14f + J * .075f + I * .014f).Lifetime(Arc ? 1.35f : 2.6f)
							.Rad(Ice ? .032f : .018f).Stretch(Ice ? 2.5f : 4.6f, 2, Axis)
							.Color(Tint).Alpha(.72f).Flicker(Arc ? .95f : .24f).Fade(.06f,.50f));
					}
				}
			}
		}
		OnHit(Index);
	};
	// Field arts share elemental palettes, but have their own footprints and timing.
	if (C.Id==TEXT("guard"))
	{
		const auto Tint = L(TEXT("#90daff"),2.3f);
		At(.38f,[this,C,Tint] {
			Glyph(Up(C.CasterFeet,.045f),.64f+C.Aoe,Tint,1.1f,-.9f);
			const int32 N = C.Lv>=3 ? 12 : 6;
			for (int32 J=0; J<N; ++J)
			{
				const float Angle = J*6.2831853f/N;
				const FVector3f Out(FMath::Cos(Angle),FMath::Sin(Angle),0);
				const auto Base = C.CasterFeet+Out*(.58f+C.Aoe);
				for (int32 K=0; K<5; ++K)
					Emit(FSplat(Up(Base,.12f+K*.16f)).Delay(K*.033f).Lifetime(.84f)
						.Rad(.075f,.035f).Stretch(2.6f,2,FVector3f(-Out.Y,Out.X,0)).Color(Tint).Alpha(.76f).Fade(.05f,.45f));
			}
		});
		return Sanctuary(C,Land);
	}
	if (C.Id==TEXT("runeblade"))
	{
		const auto Hue = L(C.Art==TEXT("flameedge") ? TEXT("#ff762b") :
			C.Art==TEXT("frostedge") ? TEXT("#82ddff") : TEXT("#74ffd5"),2.8f);
		const bool Grand = C.Lv>=3 && C.Aoe>0;
		At(.12f,[this,C,Hue,Grand] {
			for (const auto& H : C.Hits)
			{
				const auto End = H.Chest();
				DrawBolt(BoltPts(C.Hand(End),End,7,.055f),.022f,.14f,true);
				for (int32 K=0; K<(Grand ? 3 : 1); ++K)
				{
					const float A = K*2.0944f;
					const FVector3f Axis = FVector3f(FMath::Cos(A),FMath::Sin(A),1.f).GetSafeNormal();
					for (int32 J=-10; J<=10; ++J)
						Emit(FSplat(End+Axis*(J*.066f)).Delay((J+10)*.005f+.04f*K).Lifetime(.32f)
							.Rad(.052f,.008f).Stretch(2.7f,2,Axis).Color(K==0 ? Hue : L(K==1 ? TEXT("#ff9b55") : TEXT("#8cdfff"),2.3f))
							.Alpha(.95f).Fade(.01f,.55f));
				}
			}
		});
		At(.26f,[this,C,Hue,Grand,Land] {
			for (int32 J=0; J<C.Hits.Num(); ++J)
			{
				Sparks(C.Hits[J].Chest(),Hue,Grand ? 32 : 14,3.f);
				Land(J);
			}
			if (Grand) { HitStop(.06f); Shake(.24f); }
		});
		return .92f;
	}
	if (C.Art==TEXT("earthbreaker"))
	{
		for (int32 J=0; J<C.LineTiles.Num(); ++J)
			At(.27f+.075f*J,[this,P=C.LineTiles[J]] {
				RockBurst(P,10,1.2f,1.4f);
				GroundImpact(P,.75f,L(TEXT("#ffac4b"),2.2f));
			});
		return Shockwave(C,Land);
	}
	if (C.Art == TEXT("daybreak") || C.Art == TEXT("judgment") || C.Art == TEXT("haven"))
	{
		const bool Dawn = C.Art == TEXT("daybreak");
		const bool Ward = C.Art == TEXT("haven");
		const auto Tint = L(Dawn ? TEXT("#88ffd0") : Ward ? TEXT("#84dfff") : TEXT("#ffe491"),2.1f);
		At(.42f,[this,C,Tint,Dawn,Ward] {
			Glyph(Up(C.Target,.04f),2.08f,Tint,1.25f,Ward ? -1.6f : .85f);
			for (const auto& P : C.AoeTiles)
			{
				const float Wait = .09f*(P-C.Target).Size();
				if (Ward) Glyph(Up(P,.07f),.39f,Tint,1.15f,2.f);
				for (int32 J=0; J<7; ++J)
				{
					const float A = .897598f*J;
					const FVector3f Dir(FMath::Cos(A),FMath::Sin(A),0);
					const FVector3f V = Dawn ? FVector3f(-Dir.Y,Dir.X,2.f) : Ward ? Dir*.18f+FVector3f(0,0,.55f) : FVector3f(0,0,-3.8f);
					Emit(FSplat(Up(P,(Dawn || Ward) ? .07f : 1.9f)+Dir*.35f).Delay(Wait+J*.026f)
						.Vel(V).Lifetime((Dawn || Ward) ? .9f : .5f).Rad(.036f,.012f)
						.Stretch(Ward ? 4.f : 2.f,2,V.GetSafeNormal()).Color(Tint).Alpha(.86f).Fade(.07f,.42f));
				}
			}
		});
		if (Dawn) return Renewal(C,Land);
		if (Ward) return Sanctuary(C,Land);
		return Sun(C,Land);
	}
	if (C.Art == TEXT("thundercrown"))
	{
		const auto Violet = L(TEXT("#b38bff"),2.6f);
		At(.42f,[this,C,Violet] {
			for (const auto& H : C.Hits)
			{
				const auto Point = Up(H.Feet,2.2f);
				Glyph(Point,.34f,Violet,.68f,6.f);
				DrawBolt(BoltPts(Up(Point,2.4f),Point,9,.15f),.025f,.16f,true);
			}
		});
		return Chain(C,Land);
	}
	if (C.Art == TEXT("sunfall") || C.Art == TEXT("winterhold"))
	{
		const bool Solar = C.Art == TEXT("sunfall");
		const auto Color = L(Solar ? TEXT("#ff9b32") : TEXT("#93ebff"),2.3f);
		const auto& Palette = Ramps();
		const float Start = Charge(0.f,C,Solar ? Palette.Fire : Palette.Ice,Color,.72f);
		DimEnv(.55f,1.8f);
		At(Start,[this,C,Solar,Color] {
			Glyph(Up(C.Target,.04f),1.8f,Color,.82f,Solar ? 3.f : -3.f);
			if (Solar)
			{
				Flash(Up(C.Target,3.f),.72f,Color,.32f);
				for (int32 J=0; J<52; ++J)
					Emit(FSplat(Up(C.Target,3.f)+Sph()*.29f).Vel(FVector3f(0,0,-7.5f))
						.Lifetime(.41f).Rad(.105f,.045f).Stretch(2.8f,1).WithRamp(Ramps().Fire).Fade(.05f,.15f));
			}
			else
				for (const auto& P : C.AoeTiles)
					Glyph(Up(P,.04f),.38f,Color,.68f,-4.f);
		});
		At(Start+.4f,[this,C,Solar,Color,Land] {
			Flash(Up(C.Target,.35f),.82f,Color,.19f);
			HitStop(.055f);
			for (const auto& P : C.AoeTiles)
			{
				const float Delay = (P-C.Target).Size()*.06f;
				for (int32 J=0; J<12; ++J)
				{
					const float A = J*.523599f;
					const FVector3f Dir(FMath::Cos(A),FMath::Sin(A),0);
					const auto Axis = (Dir*(Solar ? .7f : .16f)+FVector3f(0,0,1)).GetSafeNormal();
					Emit(FSplat(Up(P,.09f)+Dir*.34f).Delay(Delay+J*.009f)
						.Vel(Axis*(Solar ? Rand(1.3f,2.8f) : .73f)).Lifetime(Solar ? .56f : 1.1f)
						.Rad(.065f,.018f).Stretch(Solar ? 3.f : 7.f,2,Axis)
						.WithRamp(Solar ? Ramps().Fire : Ramps().Ice).Fade(.06f,.48f));
				}
			}
			for (int32 J=0; J<C.Hits.Num(); ++J) Land(J);
		});
		return Start + 1.68f;
	}
	if (!C.Art.IsEmpty())
	{
		const bool FireArt = C.Id == TEXT("fireball");
		const bool IceArt = C.Id == TEXT("frost");
		const auto Hue = L(FireArt ? TEXT("#ff7324") : IceArt ? TEXT("#87ebff") : TEXT("#c69aff"), 2.f);
		if (C.Art == TEXT("strike"))
		{
			DrawBolt(BoltPts(Up(C.Target,4.5f), C.Target, 13,.22f),.058f+.012f*(C.Lv-1),.25f,true);
			Flash(Up(C.Target,.4f),.72f,Hue);
			return .4f;
		}
		const auto& Palette = Ramps();
		const float Start = Charge(0.f,C,FireArt ? Palette.Fire : IceArt ? Palette.Ice : Palette.Bolt,Hue,.4f);
		At(Start,[this,C,Hue,Land] {
			const auto& Ramp = Ramps();
			if (C.Art == TEXT("beacon"))
			{
				Glyph(Up(C.Target,.05f),.47f,Hue,1.25f,3.f);
				Glyph(Up(C.Target,1.7f),.23f,Hue,.85f,-5.f);
			}
			if (C.Art == TEXT("detonate") || C.Art == TEXT("thermal"))
			{
				const auto Center = Up(C.Target,.65f);
				Glyph(Center,.55f,Hue,.34f,7.f);
				Flash(Center,.58f,Hue);
				for (int32 I = 0; I < 42; ++I)
				{
					const FVector3f Dir = Sph();
					if (C.Art == TEXT("thermal"))
						Emit(FSplat(Center).Vel(Dir*2.3f).Lifetime(.55f).Rad(.047f,.01f)
							.Stretch(3.f,2,Dir).WithRamp(Ramp.Ice).Fade(.02f,.55f));
					Emit(FSplat(Center+Dir*.6f).Vel(Dir*-2.8f).Lifetime(.23f).Rad(.03f,.065f)
						.WithRamp(Ramp.Fire).Fade(.04f,.3f));
				}
			}
			for (const auto& P : C.AoeTiles)
			{
				if (C.Art == TEXT("firewall"))
					for (int32 I=0; I<30; ++I)
						Emit(FSplat(P+FVector3f(Rn(.36f),Rn(.36f),.08f)).Delay(.018f*I)
							.Vel(FVector3f(Rn(.25f),Rn(.25f),Rand(.85f,2.1f))).Lifetime(.68f)
							.Rad(.095f,.015f).Stretch(2.3f,1).WithRamp(Ramp.Fire).Fade(.04f,.45f));
				if (C.Art == TEXT("icewall") || C.Art == TEXT("prison") || C.Art == TEXT("tempest"))
				{
					const bool Storm = C.Art == TEXT("tempest");
					const float Height = C.Art == TEXT("icewall") ? 1.25f : .76f;
					for (int32 I=0; I<10; ++I)
					{
						const float A = I*.6283185f;
						const FVector3f D(FMath::Cos(A),FMath::Sin(A),0);
						const FVector3f Axis = (D*.19f+FVector3f(0,0,1)).GetSafeNormal();
						Emit(FSplat(P+D*.34f+FVector3f(0,0,Storm ? 1.6f : .16f)).Delay(.018f*I)
							.Vel(Axis*(Storm ? -3.4f : Height*.62f)).Lifetime(Storm ? .46f : .93f)
							.Rad(.055f,.035f).Stretch(Storm ? 4.f : 8.f*Height,2,Axis)
							.WithRamp(Ramp.Ice).Alpha(.89f).Fade(.08f,.37f));
					}
					if (Storm) DrawBolt(BoltPts(Up(P,2.9f),P,8,.2f),.025f,.17f,true);
				}
				if (C.Art == TEXT("conduction"))
					Glyph(Up(P,.05f),.28f,Hue,.49f,4.f);
			}
			for (int32 I=0; I<C.Hits.Num(); ++I)
			{
				if (C.Art == TEXT("conduction"))
					DrawBolt(BoltPts(Up(C.Target,.07f),C.Hits[I].Chest(),9,.16f),.026f,.22f,true);
				Land(I);
			}
		});
		return Start + 1.05f;
	}
	const FString& Id = C.Id;
	if (Id == TEXT("stormdebt")) return Void(C,Land);
	if (Id == TEXT("sunthread")) return Renewal(C,Land);
	if (Id == TEXT("anchorfall")) return Melee(C,Land);
	if (Id == TEXT("fireball")) return Fireball(C, Land);
	if (Id == TEXT("frost")) return Frost(C, Land);
	if (Id == TEXT("chain")) return Chain(C, Land);
	if (Id == TEXT("renewal")) return Renewal(C, Land);
	if (Id == TEXT("sunlance")) return Sun(C, Land);
	if (Id == TEXT("sanctuary")) return Sanctuary(C, Land);
	if (Id == TEXT("shockwave")) return Shockwave(C, Land);
	if (Id == TEXT("leap")) return Leap(C, Land);
	if (Id == TEXT("voidbolt")) return Void(C, Land);
	if (Id == TEXT("hex")) return Hex(C, Land);
	if (Id == TEXT("slam")) return Slam(C, Land);
	if (Id == TEXT("bomb")) return Bomb(C, Land);
	return Melee(C, Land);
}

float FSFSpellFX::Fireball(const FSFFxCast& C, TFunction<void(int32)> Land)
{
	const FRampSet& R = Ramps();
	const float LS = LVS(C.Lv);
	const FVector3f To = Up(C.Target, .35f);
	float T = Charge(0.f, C, R.Fire, L(TEXT("#ff8a30"), 2.4f), .75f);
	const FVector3f From = C.Hand(To);
	const float Dur = .4f + (To - From).Size() * .06f;
	TSharedPtr<FVector3f> Bp = MakeShared<FVector3f>(From);
	At(T, [this, Bp, Dur] {
		FLightDesc D;
		D.Follow = Bp;
		D.Color = L(TEXT("#ff9a40"));
		D.I = 40.f;
		D.Life = Dur + .05f;
		D.bShadow = true;
		D.Curve = 0.f;
		D.Flicker = .15f;
		Light(D);
	});
	TSharedPtr<float> Acc = MakeShared<float>(0.f);
	Flight(T, From, To, Dur, 1.3f, [this, Bp, Acc, LS, &R](const FVector3f& P, float Dt, const FVector3f& Dir, float) {
		*Bp = P;
		{
			const float A0 = Splats ? Splats->Clock() * 22.f : 0.f;
			FVector3f P1 = FVector3f::CrossProduct(Dir, FVector3f(0.f, 0.f, 1.f));
			if (P1.SizeSquared() < .01f) P1 = FVector3f(1.f, 0.f, 0.f);
			P1.Normalize();
			const FVector3f P2 = FVector3f::CrossProduct(Dir, P1);
			for (int32 k = 0; k < 6; ++k)
			{
				const float A = A0 + k * UE_PI / 3.f;
				Emit(FSplat(P + P1 * (FMath::Cos(A) * .16f) + P2 * (FMath::Sin(A) * .16f)).Lifetime(.18f).Rad(.03f, .012f).WithRamp(R.Fire).Alpha(.95f).Fade(0.f, .3f));
			}
		}
		for (int32 i = 0; i < 5; ++i)
			Emit(FSplat(P + FVector3f(Rn(.05f), Rn(.05f), Rn(.05f))).Lifetime(Rand(.12f, .22f)).Rad(Rand(.07f, .11f) * LS, .03f).WithRamp(R.Fire).Alpha(.9f).Fade(0.f, .3f));
		*Acc += Dt * 260.f;
		while (*Acc > 1.f)
		{
			*Acc -= 1.f;
			Emit(FSplat(P + FVector3f(Rn(.08f), Rn(.08f), Rn(.08f)))
				  .Vel(FVector3f(-Dir.X * Rand(.3f, 1.f) + Rn(.6f), -Dir.Y * Rand(.3f, 1.f) + Rn(.6f), Rn(.6f) + .3f)).Damp(2.2f).Lifetime(Rand(.3f, .7f))
				  .Rad(Rand(.025f, .05f), .012f).Stretch(2.4f, 1).WithRamp(R.Fire).Alpha(.9f).Fade(0.f, .6f));
		}
		if (FMath::FRand() < Dt * 45.f)
			Emit(FSplat(P).Vel(FVector3f(0.f, 0.f, .3f)).Grav(.5f).Lifetime(Rand(.8f, 1.3f)).Rad(.05f, Rand(.18f, .28f)).WithRamp(R.Smoke).Alpha(.4f).Fade(.2f, .4f));
	});
	T += Dur;
	At(T, [this, C, To, LS, Land, &R] {
		// One contact flash. The expanding ring and its ember tails leave the torso clear.
		HitStop(.055f);
		Flash(To, .33f * LS, L(TEXT("#ffcf74"), 2.1f), .09f);
		Shake(.22f * LS);
		FLightDesc Glow;
		Glow.Pos = Up(To, .14f);
		Glow.Color = L(TEXT("#ff6b24"));
		Glow.I = 23.f * LS;
		Glow.Life = .78f;
		Glow.Attack = .025f;
		Glow.Curve = 2.f;
		Light(Glow);
		for (int32 I = 0; I < C.Hits.Num(); ++I) Land(I);
		const int32 Rays = 32 + 12 * C.Lv;
		for (int32 I = 0; I < Rays; ++I)
		{
			const float A = UE_TWO_PI * I / Rays;
			const FVector3f Out(FMath::Cos(A), FMath::Sin(A), 0.f);
			const FVector3f Side(-Out.Y, Out.X, 0.f);
			const FVector3f Base = Up(C.Target, .09f) + Out * .26f;
			Emit(FSplat(Base).Vel(Out * (3.4f * LS)).Damp(4.f).Lifetime(.42f)
				.Rad(.042f, .012f).Stretch(2.6f, 2, Side).Color(L(TEXT("#ff8b24"), 2.5f)).Alpha(.86f).Fade(.02f,.55f));
			const FVector3f V = Out * Rand(1.7f,3.1f) + Side * (.38f * C.Lv);
			Emit(FSplat(Base).Vel(Up(V,Rand(1.4f,4.6f))).Grav(-8.f).Damp(1.1f)
				.Lifetime(Rand(.36f,.74f)).Rad(.025f,.007f).Stretch(5.f,1).WithRamp(R.Fire).Alpha(.92f).Fade(.02f,.5f));
		}
		for (const FVector3f& Tile : C.AoeTiles)
		{
			const FVector3f Delta = Tile - C.Target;
			const float Dist = FMath::Abs(Delta.X) + FMath::Abs(Delta.Y);
			const float Delay = .11f * Dist;
			Scorch(Up(Tile,.025f), Dist < .1f ? .95f : .55f);
			// A raised lip of flame runs along each tile's outer edge at its own elevation.
			const int32 Count = 12 + C.Lv * 4;
			for (int32 I = 0; I < Count; ++I)
			{
				const float A = UE_TWO_PI * I / Count;
				const FVector3f D(FMath::Cos(A),FMath::Sin(A),0.f);
				const FVector3f Rim = Up(Tile,.06f) + D * Rand(.27f,.44f);
				const bool Tall = C.Lv >= 2 && I % 4 == 0;
				const float Rise = Tall ? Rand(1.9f,3.1f) : Rand(.45f,1.25f);
				Emit(FSplat(Rim).Delay(Delay + Rand(0.f,.08f)).Vel(Up(D * .24f,Rise)).Damp(3.f)
					.Lifetime(Tall ? .68f : .39f).Rad(.044f,.018f).Stretch(Tall ? 4.5f : 2.f,1)
					.WithRamp(R.Fire).Alpha(.78f).Fade(.07f,.54f));
				if (C.Lv >= 2 && I % 2 == 0)
					Emit(FSplat(Rim).Delay(Delay + Rand(.14f,.5f)).Vel(Up(D * .18f,Rand(.4f,1.2f)))
						.Lifetime(1.f).Rad(.018f,.005f).Color(L(TEXT("#ff571b"),2.f)).Flicker(.45f).Fade(.1f,.6f));
			}
			if (C.Lv >= 3 && Dist > 1.45f)
			{
				// Outer tiles flare in sequence instead of stacking full explosions on a random tile.
				const FVector3f Axis = FVector3f(Delta.X,Delta.Y,0.f).GetSafeNormal();
				for (int32 J = 0; J < 16; ++J)
				{
					const float U = J / 15.f;
					const FVector3f P = Up(Tile, .1f + .78f * FMath::Sin(UE_PI * U)) + Axis * (U - .5f);
					Emit(FSplat(P).Delay(Delay + .15f * U).Vel(Up(Axis * .35f,.5f)).Lifetime(.38f)
						.Rad(.066f,.012f).WithRamp(R.Fire).Alpha(.82f).Fade(.09f,.57f));
				}
			}
		}
	});
	return T + 1.f;
}

float FSFSpellFX::Frost(const FSFFxCast& C, TFunction<void(int32)> Land)
{
	const FRampSet& R = Ramps();
	if (C.Hits.Num() == 0) return .5f;
	const float LS = LVS(C.Lv);
	const FSFFxHit Tgt = C.Hits[0];
	const FVector3f To = Tgt.Chest();
	float T = Charge(0.f, C, R.Ice, L(TEXT("#7fd8ff"), 2.2f), .6f);
	const FVector3f From = C.Hand(To);
	const float Dur = .2f + (To - From).Size() * .035f;
	TSharedPtr<FVector3f> Lp = MakeShared<FVector3f>(From);
	At(T, [this, Lp, Dur] {
		FLightDesc D;
		D.Follow = Lp;
		D.Color = L(TEXT("#8fdcff"));
		D.I = 22.f;
		D.Life = Dur + .05f;
		D.bShadow = true;
		D.Curve = 0.f;
		Light(D);
	});
	auto Trail = [this, &R](const FVector3f& P, const FVector3f& Dir, int32 N, float Back, float W) {
		for (int32 i = 0; i < N; ++i)
		{
			const float B = Rand(0.f, Back);
			Emit(FSplat(P - Dir * B + FVector3f(Rn(.03f), Rn(.03f), Rn(.03f))).Vel(FVector3f(Rn(.3f), Rn(.3f), Rn(.3f))).Lifetime(Rand(.15f, .32f)).Rad(W, .015f)
				  .Stretch(Rand(5.f, 9.f), 2, Dir).WithRamp(R.Ice).Alpha(.95f).Fade(0.f, .2f));
		}
	};
	Flight(T, From, To, Dur, .15f, [this, Lp, Trail](const FVector3f& P, float, const FVector3f& Dir, float) {
		*Lp = P;
		Trail(P, Dir, 10, .6f, .03f);
		for (int32 i = 0; i < 3; ++i)
			Emit(FSplat(P + FVector3f(Rn(.08f), Rn(.08f), Rn(.08f))).Lifetime(.7f).Rad(.06f, .2f).Color(L(TEXT("#bfe9ff"), .9f)).Alpha(.22f).Fade(.1f, .3f));
	});
	T += Dur;
	At(T, [this, Tgt, To, LS, Land, &R] {
		Flash(To, .28f, L(TEXT("#e8fbff"), 3.f), .1f);
		Sparks(To, L(TEXT("#c8f2ff"), 3.f), 40, 4.f);
		HitStop(.05f);
		Fringe(.5f);
		FrostCircle(Tgt.Feet);
		Snow(Tgt.Feet);
		FLightDesc D1;
		D1.Pos = To;
		D1.Color = L(TEXT("#bfeeff"));
		D1.I = 35.f;
		D1.Life = .5f;
		D1.bShadow = true;
		D1.Attack = .01f;
		Light(D1);
		FLightDesc D2;
		D2.Pos = Up(Tgt.Feet, .45f);
		D2.Color = L(TEXT("#5fc8ff"));
		D2.I = 16.f;
		D2.Life = 1.7f;
		D2.Curve = .7f;
		D2.Attack = .1f;
		Light(D2);
		Land(0);
		Shake(.15f);
		// crystals erupt, then shatter
		const FVector3f Base = Tgt.Feet;
		const int32 NC = FMath::RoundToInt(7.f * LS);
		TArray<FVector3f> Cc, Ax;
		TArray<float> Ln;
		for (int32 i = 0; i < NC; ++i)
		{
			const float Angle = UE_TWO_PI * i / NC;
			const FVector3f Rim(FMath::Cos(Angle), FMath::Sin(Angle), 0.f);
			const FVector3f A = Up(Rim * .55f, 1.f).GetSafeNormal();
			const float Len = (i % 2 == 0 ? .89f : .49f) * LS, Rr = .062f;
			const FVector3f Ctr = Base + Rim * .34f + A * (Len * .5f);
			Cc.Add(Ctr);
			Ax.Add(A);
			Ln.Add(Len);
			Emit(FSplat(Ctr).Delay(i * .012f).Lifetime(1.5f).Rad(Rr).Stretch(Len / Rr * .38f, 2, A).Color(L(TEXT("#7cc8ff"), 1.3f)).Alpha(.6f).Fade(0.f, .85f)
				  .Motion(ESplatFn::Grow).Param(0, .12f));
			Emit(FSplat(Ctr).Delay(i * .012f).Lifetime(1.5f).Rad(Rr * .4f).Stretch(Len / (Rr * .4f) * .34f, 2, A).Color(L(TEXT("#eafaff"), 3.f)).Alpha(.95f).Fade(0.f, .85f)
				  .Motion(ESplatFn::Grow).Param(0, .12f));
		}
		for (int32 i = 0; i < 150; ++i)
		{
			const float A = FMath::FRand() * UE_TWO_PI, S = Rand(.8f, 2.4f);
			Emit(FSplat(Up(Base, .08f)).Vel(FVector3f(FMath::Cos(A) * S, FMath::Sin(A) * S, Rand(0.f, .2f))).Damp(3.f).Lifetime(Rand(1.2f, 2.f)).Rad(.06f, .2f)
				  .Color(L(TEXT("#7fb8e8"), .45f)).Alpha(.16f).Fade(.1f, .4f));
		}
		At(1.3f, [this, Cc, Ax, Ln, &R] {
			for (int32 c = 0; c < Cc.Num(); ++c)
				for (int32 i = 0; i < 12; ++i)
				{
					const float Tt = Rand(-.5f, .5f);
					const FVector3f V = Sph();
					const float S = Rand(1.f, 3.f);
					Emit(FSplat(Cc[c] + Ax[c] * (Ln[c] * Tt)).Vel(FVector3f(V.X * S, V.Y * S, FMath::Abs(V.Z) * S + 1.f)).Grav(-9.f).Damp(.6f).Lifetime(Rand(.5f, .9f))
						  .Rad(.02f).Stretch(4.f, 1).WithRamp(R.Ice).Alpha(.95f).Fade(0.f, .5f));
				}
		});
	});
	// pierce: the lance carries on through the line
	FVector3f Prev = To;
	for (int32 h = 1; h < C.Hits.Num(); ++h)
	{
		const FSFFxHit Hh = C.Hits[h];
		const FVector3f Nx = Hh.Chest();
		Flight(T, Prev, Nx, .16f, 0.f, [Trail](const FVector3f& P, float, const FVector3f& Dir, float) { Trail(P, Dir, 8, .5f, .028f); });
		T += .16f;
		At(T, [this, Hh, Nx, h, Land] {
			Land(h);
			Sparks(Nx, L(TEXT("#c8f2ff"), 3.f), 30, 4.f);
			FrostCircle(Hh.Feet);
			HitStop(.04f);
			for (int32 i = 0; i < 6; ++i)
			{
				const FVector3f A = FVector3f(Rn(.8f), Rn(.8f), Rand(.6f, 1.4f)).GetSafeNormal();
				const float Len = Rand(.3f, .6f);
				Emit(FSplat(Hh.Feet + A * (Len * .5f)).Lifetime(1.3f).Rad(.06f).Stretch(Len / .06f * .38f, 2, A).Color(L(TEXT("#7cc8ff"), 1.3f)).Alpha(.6f).Fade(0.f, .8f)
					  .Motion(ESplatFn::Grow).Param(0, .12f));
			}
		});
		Prev = Nx;
	}
	return T + 1.6f;
}

float FSFSpellFX::Chain(const FSFFxCast& C, TFunction<void(int32)> Land)
{
	const FRampSet& R = Ramps();
	if (C.Hits.Num() == 0) return .5f;
	const float BW = 1.f + .18f * (C.Lv - 1);
	DimEnv(.5f, 1.4f);
	float T = Charge(0.f, C, R.Bolt, L(TEXT("#a48cff"), 2.6f), .6f);
	FVector3f Prev = C.Hand(C.Hits[0].Chest());
	for (int32 i = 0; i < C.Hits.Num(); ++i)
	{
		const FSFFxHit Hh = C.Hits[i];
		const FVector3f B = Hh.Chest();
		// Reuse the ionized path for the leader, return stroke and fading afterimage.
		const TArray<FVector3f> Path = BoltPts(Prev, B, 12, FMath::Min(.37f, (B-Prev).Size() * .17f));
		for (int32 r = 0; r < 3; ++r)
		{
			At(T, [this, Prev, B, i, r, BW, Path, Rank = C.Lv] {
				const auto& Pts = Path;
				const float Gain = r == 0 ? .42f : r == 1 ? 1.15f : .63f;
				DrawBolt(Pts, (i == 0 ? .032f : .025f) * BW * Gain, r == 1 ? .14f : .085f, r == 1);
				if (r == 0)
				{
					FLightDesc D;
					D.Pos = FMath::Lerp(Prev, B, .5f);
					D.Color = L(TEXT("#9a86ff"));
					D.I = 45.f;
					D.Life = .25f;
					D.Flicker = .7f;
					D.Attack = .01f;
					Light(D);
				}
				for (int32 q = 0; r == 1 && q < Rank && Pts.Num() > 3; ++q)
				{
					const int32 J = 1 + FMath::RandHelper(Pts.Num() - 3);
					const FVector3f Tip = Pts[J] + FVector3f(Rn(.6f), Rn(.6f), Rn(.5f));
					DrawBolt(BoltPts(Pts[J], Tip, 4, .2f), .014f, .12f, false);
				}
			});
			T += .06f;
		}
		At(T, [this, Hh, B, i, Land] {
			Flash(B, .55f, L(TEXT("#e6dcff"), 5.f), .1f);
			Sparks(B, L(TEXT("#cbbcff"), 4.f), 45, 5.f);
			Land(i);
			Shake(.18f);
			HitStop(.04f);
			Fringe(.6f);
			Scorch(Up(Hh.Feet, .03f), .5f);
			FLightDesc D;
			D.Pos = B;
			D.Color = L(TEXT("#c2b0ff"));
			D.I = 48.f;
			D.Life = .38f;
			D.bShadow = true;
			D.Flicker = .6f;
			D.Attack = .01f;
			D.Curve = 1.5f;
			Light(D);
		});
		Crawl(T, B);
		Prev = B;
		T += .14f;
	}
	return T + .5f;
}

float FSFSpellFX::Renewal(const FSFFxCast& C, TFunction<void(int32)> Land)
{
	const FRampSet& R = Ramps();
	float T = Charge(0.f, C, R.Heal, L(TEXT("#9cff9a"), 2.f), .5f);
	At(T, [this, C, &R] {
		Glyph(C.Target, C.Aoe >= 2 ? 2.5f : 1.55f, L(TEXT("#b8ff9a"), 2.2f), 1.8f, .6f);
		for (const FSFFxHit& Hh : C.Hits)
		{
			const FVector3f B = Hh.Feet;
			FLightDesc D;
			D.Pos = Up(B, .7f);
			D.Color = L(TEXT("#8dff9a"));
			D.I = 16.f;
			D.Life = 1.7f;
			D.Curve = 1.f;
			D.Attack = .35f;
			Light(D);
			for (int32 i = 0; i < 26; ++i)
				Emit(FSplat(FVector3f(B.X + Rn(.22f), B.Y + Rn(.22f), B.Z + Rand(.2f, 1.8f))).Vel(FVector3f(0.f, 0.f, Rand(.3f, .8f))).Delay(Rand(0.f, .4f))
					  .Lifetime(Rand(.8f, 1.3f)).Rad(.06f).Stretch(7.f, 2).Color(L(TEXT("#c9ffb0"), 2.f)).Alpha(.3f).Fade(.25f, .5f));
			for (int32 i = 0; i < 170; ++i)
				Emit(FSplat(B).Delay(Rand(0.f, .5f)).Lifetime(Rand(.9f, 1.4f)).Rad(Rand(.03f, .06f), .02f).WithRamp(R.Heal).Alpha(.85f).Fade(.15f, .6f)
					  .Motion(ESplatFn::HealSpiral, B).Param(0, FMath::FRand() * UE_TWO_PI).Param(1, Rand(.25f, .5f)).Param(2, Rand(3.f, 5.f)).Param(3, Rand(1.2f, 2.f)));
			for (int32 i = 0; i < 36; ++i)
				Emit(FSplat(FVector3f(B.X + Rn(.5f), B.Y + Rn(.5f), B.Z + Rand(1.4f, 2.2f))).Vel(FVector3f(0.f, 0.f, -Rand(.3f, .6f))).Delay(Rand(0.f, .6f)).Lifetime(Rand(1.4f, 2.2f))
					  .Rad(.05f).Stretch(.3f, 2, Sph()).Color(L(FMath::FRand() < .5f ? TEXT("#e9ff9a") : TEXT("#9dff8f"), 1.8f)).Alpha(.8f).Fade(.15f, .6f)
					  .Motion(ESplatFn::Sway).Param(0, FMath::FRand() * 6.f).Param(1, 3.f).Param(2, .5f));
		}
	});
	T += .55f;
	At(T, [C, Land] { for (int32 i = 0; i < C.Hits.Num(); ++i) Land(i); });
	return T + 1.f;
}

float FSFSpellFX::Sun(const FSFFxCast& C, TFunction<void(int32)> Land)
{
	const FRampSet& R = Ramps();
	const float S = C.Lv >= 3 ? 1.3f : C.Lv == 2 ? 1.12f : 1.f;
	float T = Charge(0.f, C, R.Holy, L(TEXT("#ffd27a"), 2.4f), .6f);
	for (const FSFFxHit& Hh : C.Hits) SunDescend(T, Hh.Feet, S, false);
	if (C.Lv >= 3)
		for (const FVector3f& P : C.PillarTiles)
			if (FMath::FRand() < .45f) SunDescend(T, P, .7f, true);
	T += .32f;
	At(T, [this, C, S, Land] {
		Shake(.25f * S);
		HitStop(.08f);
		Fringe(.8f);
		for (const FSFFxHit& Hh : C.Hits) SunImpact(Hh.Feet, S);
		for (int32 i = 0; i < C.Hits.Num(); ++i) Land(i);
	});
	return T + 1.f;
}

float FSFSpellFX::Sanctuary(const FSFFxCast& C, TFunction<void(int32)> Land)
{
	const FRampSet& R = Ramps();
	float T = Charge(0.f, C, R.Holy, L(TEXT("#9fe8ff"), 2.2f), .55f);
	const float S = LVS(C.Lv);
	At(T, [this, C, S] { for (const FSFFxHit& Hh : C.Hits) Dome(Hh, S); });
	T += .4f;
	At(T, [C, Land] { for (int32 i = 0; i < C.Hits.Num(); ++i) Land(i); });
	return T + .9f;
}

float FSFSpellFX::Shockwave(const FSFFxCast& C, TFunction<void(int32)> Land)
{
	const float S = LVS(C.Lv);
	const int32 Dx = FMath::Sign(C.Tx - C.Cx), Dz = FMath::Sign(C.Tz - C.Cz);
	float T = .27f; // wind-up lunge
	At(T, [this, S] { Shake(.22f * S); });
	TSharedPtr<FVector3f> Wp = MakeShared<FVector3f>(C.CasterFeet);
	const float Total = .075f * C.LineTiles.Num();
	At(T, [this, Wp, S, Total] {
		FLightDesc D;
		D.Follow = Wp;
		D.Color = L(TEXT("#cfe6ff"));
		D.I = 12.f * S;
		D.Life = Total + .1f;
		D.Curve = 0.f;
		D.bShadow = true;
		Light(D);
	});
	const FVector3f Fw(static_cast<float>(Dx), static_cast<float>(Dz), 0.f);
	const FVector3f Side(static_cast<float>(-Dz), static_cast<float>(Dx), 0.f);
	TSet<int32> Landed;
	for (int32 k = 0; k < C.LineTiles.Num(); ++k)
	{
		const FVector3f P = Up(C.LineTiles[k], .04f);
		const FIntPoint Tc = C.LineCoords[k];
		TArray<int32> HitsHere;
		for (int32 h = 0; h < C.Hits.Num(); ++h)
			if (C.Hits[h].Tx == Tc.X && C.Hits[h].Tz == Tc.Y && !Landed.Contains(h)) { HitsHere.Add(h); Landed.Add(h); }
		At(T, [this, P, Wp, S, Fw, Side, HitsHere, C, Land] {
			*Wp = Up(P, .85f);
			RockBurst(P, FMath::RoundToInt(22.f * S), S * .9f);
			Dust(P, 8);
			for (int32 i = 0; i < 16; ++i)
			{
				const float Q = (i / 15.f - .5f) * .95f;
				Emit(FSplat(P + Side * Q + Fw * (.2f - Q * Q * .5f) + FVector3f(0.f, 0.f, .32f + FMath::Abs(Q) * .12f)).Vel(Fw * 3.f).Lifetime(.24f).Rad(.03f * S)
					  .Stretch(5.f, 2, Fw).Color(L(TEXT("#d8ecff"), 1.9f + .5f * S)).Alpha(.75f).Fade(0.f, .4f));
			}
			for (int32 i = 0; i < 4; ++i)
			{
				const float Ang = FMath::Atan2(Fw.Y, Fw.X) + Rn(.5f);
				Emit(FSplat(FVector3f(P.X + Rn(.25f), P.Y + Rn(.25f), P.Z)).Lifetime(Rand(3.f, 4.f)).Rad(.016f).Stretch(14.f, 2, FVector3f(FMath::Cos(Ang), FMath::Sin(Ang), 0.f))
					  .Color(L(TEXT("#1a120c"), .6f)).Alpha(.8f).Fade(.02f, .7f));
			}
			for (int32 h : HitsHere)
			{
				Land(h);
				if (!C.Hits[h].bMiss)
				{
					Sparks(C.Hits[h].Chest(), L(TEXT("#e6f2ff"), 3.5f), 35, 4.f);
					HitStop(.05f);
				}
			}
		});
		T += .075f;
	}
	At(T, [C, Land, Landed] { for (int32 h = 0; h < C.Hits.Num(); ++h) if (!Landed.Contains(h)) Land(h); });
	return T + .5f;
}

float FSFSpellFX::Leap(const FSFFxCast& C, TFunction<void(int32)> Land)
{
	const float S = C.Lv >= 3 ? 1.35f : C.Lv == 2 ? 1.15f : 1.f;
	const FVector3f From = C.CasterFeet, To = C.Target;
	const float Hh = C.CasterH;
	Dust(From, 12);
	During(0.f, .6f, [this, From, To, Hh](float K, float) {
		FVector3f P = FMath::Lerp(From, To, K);
		P.Z += 2.4f * 4.f * K * (1.f - K) + Hh * .5f;
		for (int32 i = 0; i < 3; ++i)
			Emit(FSplat(P + FVector3f(Rn(.15f), Rn(.15f), Rn(.3f))).Lifetime(.28f).Rad(.03f).Stretch(4.f, 2).Color(L(TEXT("#ffe2b0"), 2.6f)).Alpha(.8f).Fade(0.f, .3f));
	});
	At(.6f, [this, C, To, S, Land] {
		GroundImpact(To, S, L(TEXT("#ffd08a")));
		for (int32 i = 1; i < C.AoeTiles.Num(); ++i) RockBurst(Up(C.AoeTiles[i], .03f), FMath::RoundToInt(10.f * S), .8f * S);
		for (int32 i = 0; i < C.Hits.Num(); ++i)
		{
			Land(i);
			if (!C.Hits[i].bMiss) Sparks(C.Hits[i].Chest(), L(TEXT("#ffe2b0"), 3.5f), 25, 4.f);
		}
	});
	return 1.3f;
}

float FSFSpellFX::Void(const FSFFxCast& C, TFunction<void(int32)> Land)
{
	const FRampSet& R = Ramps();
	if (C.Hits.Num() == 0) return .5f;
	const FSFFxHit Tgt = C.Hits[0];
	const FVector3f To = Tgt.Chest();
	DimEnv(.32f, 1.9f);
	float T = Charge(0.f, C, R.Voidr, L(TEXT("#b04dff"), 2.2f), .7f);
	const FVector3f From = C.Hand(To);
	const float Dur = .5f + (To - From).Size() * .05f;
	TSharedPtr<FVector3f> Vp = MakeShared<FVector3f>(From);
	At(T, [this, Vp, Dur] {
		FLightDesc D;
		D.Follow = Vp;
		D.Color = L(TEXT("#a040ff"));
		D.I = 12.f;
		D.Life = Dur + .4f;
		D.Curve = 0.f;
		D.bShadow = true;
		Light(D);
	});
	Flight(T, From, To, Dur, .7f, [this, Vp, &R](const FVector3f& P, float, const FVector3f&, float) {
		*Vp = P;
		for (int32 i = 0; i < 5; ++i)
			Emit(FSplat(P + FVector3f(Rn(.05f), Rn(.05f), Rn(.05f))).Lifetime(Rand(.12f, .2f)).Rad(Rand(.08f, .12f), .04f).Color(L(TEXT("#05010a"), 1.f)).Alpha(.9f).Fade(0.f, .3f));
		for (int32 i = 0; i < 4; ++i)
			Emit(FSplat(P + Sph() * .16f).Lifetime(.18f).Rad(.035f).Color(L(TEXT("#c46bff"), 3.f)).Alpha(.8f).Fade(0.f, .3f));
		for (int32 i = 0; i < 3; ++i)
			Emit(FSplat(P).Vel(FVector3f(Rn(.3f), Rn(.3f), Rn(.3f))).Lifetime(Rand(.6f, 1.f)).Rad(.06f, Rand(.2f, .3f)).WithRamp(R.Voidr).Alpha(.55f).Fade(.05f, .4f));
	});
	T += Dur;
	At(T, [this, To] {
		// a tilted whirlpool and an implosion: dark splats occlude, which additive particles can't do
		const FVector3f Tilt = FVector3f(.35f, .2f, 1.f).GetSafeNormal();
		const FVector3f E1 = FVector3f::CrossProduct(Tilt, FVector3f(1.f, 0.f, 0.f)).GetSafeNormal();
		const FVector3f E2 = FVector3f::CrossProduct(Tilt, E1);
		for (int32 i = 0; i < 180; ++i)
			Emit(FSplat(To).Lifetime(.42f).Rad(Rand(.03f, .06f)).Stretch(.3f, 2, Tilt).Color(i % 3 ? L(TEXT("#0a0310"), 1.f) : L(TEXT("#d080ff"), 2.8f)).Alpha(.9f).Fade(.1f, .8f)
				  .Motion(ESplatFn::Vortex, To).Param(0, FMath::FRand() * UE_TWO_PI).Param(1, Rand(.35f, 1.1f))
				  .Param(2, E1.X).Param(3, E1.Y).Param(4, E1.Z).Param(5, E2.X).Param(6, E2.Y).Param(7, E2.Z));
		for (int32 i = 0; i < 280; ++i)
		{
			const FVector3f St = To + Sph() * Rand(.9f, 1.5f);
			Emit(FSplat(St).Lifetime(.38f).Rad(.07f, .03f).Color(i % 3 ? L(TEXT("#0a0312"), 1.f) : L(TEXT("#c46bff"), 2.6f)).Alpha(.85f).Fade(.1f, .8f)
				  .Motion(ESplatFn::Converge, To).Param(0, St.X).Param(1, St.Y).Param(2, St.Z));
		}
	});
	T += .38f;
	At(T, [this, To, Land, &R] {
		Shake(.25f);
		Land(0);
		FLightDesc D;
		D.Pos = To;
		D.Color = L(TEXT("#c46bff"));
		D.I = 60.f;
		D.Life = .8f;
		D.bShadow = true;
		D.Attack = .01f;
		Light(D);
		for (int32 i = 0; i < 260; ++i)
		{
			const FVector3f V = Sph();
			const float S = Rand(.6f, 2.6f);
			Emit(FSplat(To).Vel(FVector3f(V.X * S, V.Y * S, V.Z * S + .3f)).Damp(2.6f).Lifetime(Rand(.8f, 1.6f)).Rad(.06f, Rand(.18f, .32f)).WithRamp(R.Voidr).Alpha(.6f).Fade(.02f, .4f));
		}
		Sparks(To, L(TEXT("#e08cff"), 4.f), 50, 5.f);
		HitStop(.09f);
		Fringe(1.5f);
	});
	return T + .9f;
}

float FSFSpellFX::Hex(const FSFFxCast& C, TFunction<void(int32)> Land)
{
	const FRampSet& R = Ramps();
	if (C.Hits.Num() == 0) return .5f;
	const FSFFxHit Tgt = C.Hits[0];
	float T = Charge(0.f, C, R.Voidr, L(TEXT("#b04dff"), 2.f), .55f);
	At(T, [this, C, Tgt] {
		const FVector3f To = Tgt.Chest(), From = C.Hand(To);
		const FVector3f D = To - From;
		const FVector3f Dir = D.GetSafeNormal();
		FVector3f Pp = FVector3f::CrossProduct(Dir, FVector3f(0.f, 0.f, 1.f));
		if (Pp.SizeSquared() < .01f) Pp = FVector3f(1.f, 0.f, 0.f);
		Pp.Normalize();
		const int32 N = 24;
		for (int32 i = 0; i < N; ++i)
		{
			const float K = i / static_cast<float>(N);
			const FVector3f P = From + D * K + Pp * (FMath::Sin(K * UE_PI * 3.f) * .16f * (1.f - K));
			Emit(FSplat(P).Delay(K * .32f).Lifetime(.9f).Rad(.035f).Stretch(2.3f, 2, i % 2 ? Dir : Pp).Color(i % 2 ? L(TEXT("#1a0a28"), 1.f) : L(TEXT("#a060ff"), 1.9f)).Alpha(.92f).Fade(.05f, .55f));
		}
		FLightDesc Ld;
		Ld.Pos = To;
		Ld.Color = L(TEXT("#a040ff"));
		Ld.I = 18.f;
		Ld.Life = 1.3f;
		Ld.Curve = 1.f;
		Light(Ld);
	});
	T += .4f;
	At(T, [this, Tgt, Land] {
		const FVector3f B = Tgt.Feet;
		for (int32 i = 0; i < 34; ++i)
		{
			const float K = i / 34.f, A = K * UE_PI * 6.f;
			const FVector3f P(B.X + FMath::Cos(A) * .3f, B.Y + FMath::Sin(A) * .3f, B.Z + .15f + K * Tgt.H * .8f);
			const FVector3f Tg = FVector3f(-FMath::Sin(A), FMath::Cos(A), .12f).GetSafeNormal();
			Emit(FSplat(P).Delay(K * .25f).Lifetime(1.1f).Rad(.035f).Stretch(2.2f, 2, i % 2 ? Tg : FVector3f(0.f, 0.f, 1.f)).Color(i % 2 ? L(TEXT("#1a0a28"), 1.f) : L(TEXT("#b070ff"), 2.f))
				  .Alpha(.92f).Fade(.05f, .6f));
		}
		Land(0);
		HitStop(.04f);
		At(1.f, [this, B] {
			for (int32 i = 0; i < 40; ++i)
				Emit(FSplat(FVector3f(B.X + Rn(.32f), B.Y + Rn(.32f), B.Z + Rand(.2f, 1.f))).Vel(FVector3f(0.f, 0.f, Rand(-.5f, .2f))).Grav(-3.f).Lifetime(Rand(.5f, .9f)).Rad(.03f)
					  .Color(L(TEXT("#2a1240"), 1.f)).Alpha(.9f).Fade(0.f, .5f));
		});
	});
	return T + .9f;
}

float FSFSpellFX::Slam(const FSFFxCast& C, TFunction<void(int32)> Land)
{
	At(.35f, [this, C, Land] {
		GroundImpact(C.CasterFeet, 1.3f, L(TEXT("#ff9a5a")));
		for (int32 i = 0; i < C.AoeTiles.Num(); ++i) RockBurst(Up(C.AoeTiles[i], .03f), 14, 1.f);
		for (int32 i = 0; i < C.Hits.Num(); ++i)
		{
			Land(i);
			if (!C.Hits[i].bMiss) Sparks(C.Hits[i].Chest(), L(TEXT("#ffd2a0"), 3.f), 25, 4.f);
		}
	});
	return .95f;
}

float FSFSpellFX::Bomb(const FSFFxCast& C, TFunction<void(int32)> Land)
{
	const FRampSet& R = Ramps();
	const FVector3f To = Up(C.Target, .3f), From = C.Hand(To);
	Flight(0.f, From, To, .55f, 1.3f, [this, &R](const FVector3f& P, float, const FVector3f&, float) {
		Emit(FSplat(P).Lifetime(.06f).Rad(.06f).Color(L(TEXT("#6fbf5a"), 1.1f)).Alpha(.95f).Fade(0.f, 0.f));
		for (int32 i = 0; i < 3; ++i)
			Emit(FSplat(P + FVector3f(Rn(.03f), Rn(.03f), .07f)).Vel(FVector3f(0.f, 0.f, .4f)).Lifetime(.25f).Rad(.02f).WithRamp(R.Fire).Alpha(.9f).Fade(0.f, .3f));
	});
	At(.55f, [this, C, To, Land] {
		Explode(To, .55f);
		for (int32 i = 0; i < C.Hits.Num(); ++i) Land(i);
	});
	return 1.25f;
}

// The rules have already rolled every hit. Travel only schedules the presentation.
float FSFSpellFX::Archery(const FSFFxCast& C, TFunction<void(int32)> Land)
{
	const bool Rain = C.Id==TEXT("arrowrain"), Wind = C.Id==TEXT("windpiercer");
	const bool Pin = C.Id==TEXT("pinshot"), Hawk = C.Id==TEXT("hawkeye");
	const bool Show = Splats && !FParse::Param(FCommandLine::Get(),TEXT("FXNoParticles"));
	const auto* Style = sf::StyleFor(TCHAR_TO_UTF8(*C.Id),"ranger");
	const auto Hue = Style ? L(UTF8_TO_TCHAR(Style->color),2.f) : L(TEXT("#dfa04f"),1.4f);
	const auto Edge = Style ? L(UTF8_TO_TCHAR(Style->highlight),3.f) : L(TEXT("#ffedbb"),2.f);
	const FVector3f Bow = C.Hand(C.Target);
	const float Release = .31f, Scale = LVS(C.Lv);
	ChargeSeconds = Release;
	if (Show)
	{
		// Draw the fletching into the bow. Hawk's Eye closes a sight around the victim.
		const FVector3f Focus = Hawk && C.Hits.Num() ? C.Hits[0].Chest() : Bow;
		FVector3f Right, Vertical;
		CamBasis(Right,Vertical);
		for (int32 I=0; I<4; ++I)
		{
			const FVector3f Axis = (I<2 ? Right : Vertical)*(I%2 ? -1.f : 1.f);
			Flight(0.f,Focus+Axis*.62f,Focus+Axis*(Hawk?.17f:.02f),Release,0.f,
				[this,Edge](const FVector3f& P,float,const FVector3f& Dir,float) {
					Emit(FSplat(P).Lifetime(.055f).Rad(.021f).Stretch(3.f,2,Dir).Color(Edge).Alpha(.8f).Fade(0.f,.5f));
				});
		}
	}
	// Orient the shaft and trailing vanes along the tangent of the ballistic arc.
	auto Arrow = [this,Show,Hue,Edge,Scale,Wind](FVector3f A,FVector3f B,float Start,float Duration,float Arc) {
		if (!Show) return;
		Flight(Start,A,B,Duration,Arc,[this,Delta=B-A,Arc,Hue,Edge,Scale,Wind](const FVector3f& P,float,const FVector3f&,float K) {
			const FVector3f Dir = Up(Delta,4.f*Arc*(1.f-2.f*K)).GetSafeNormal();
			const FVector3f Side = FVector3f(-Dir.Y,Dir.X,0.f).GetSafeNormal();
			Emit(FSplat(P-Dir*.20f).Lifetime(.042f).Rad(.024f).Stretch(9.f,2,Dir).Color(Edge).Alpha(1.f).Fade(0.f,.25f));
			Emit(FSplat(P-Dir*.36f).Lifetime(.13f).Rad(.044f*Scale,.005f).Stretch(4.f,2,Dir).Color(Hue).Alpha(.65f).Fade(0.f,.7f));
			for (float Sign : {-1.f,1.f})
			{
				const FVector3f Wing = Wind ? Side*(Sign*.14f*FMath::Sin(K*UE_PI)) : Side*(Sign*.045f);
				Emit(FSplat(P-Dir*.09f+Wing).Lifetime(.044f).Rad(.019f).Stretch(4.f,2,(Dir-Side*Sign*.55f).GetSafeNormal()).Color(Edge).Alpha(.92f).Fade(0.f,.5f));
			}
		});
	};
	float End = Release;
	auto Contact = [this,&C,&End,Show,Hue,Edge,Scale,Pin,Hawk,Land](int32 I,float Time) {
		End = FMath::Max(End,Time);
		At(Time,[this,I,H=C.Hits[I],Show,Hue,Edge,Scale,Pin,Hawk,Land] {
			if (Show && !H.bMiss)
			{
				const auto P = Pin ? Up(H.Feet,.12f) : H.Chest();
				Flash(P,.23f*Scale,Edge,.12f);
				Sparks(P,Hue,Hawk?14:6,2.1f*Scale);
				if (Pin) Glyph(Up(H.Feet,.04f),.43f,Hue,.62f,-1.6f);
				if (Hawk) { Shake(.12f); HitStop(.045f); }
			}
			Land(I);
		});
	};
	if (Wind)
	{
		// Pass through each enemy in board order, including changes in elevation.
		FVector3f Last = Bow;
		for (int32 I=0; I<C.Hits.Num(); ++I)
		{
			const auto& H = C.Hits[I];
			const float Time = Release+.09f*(FMath::Abs(H.Tx-C.Cx)+FMath::Abs(H.Tz-C.Cz));
			const auto Point = Up(H.Chest(),H.bMiss?.75f:0.f);
			Arrow(Last,Point,End,Time-End,0.f);
			Contact(I,Time);
			Last = Point;
		}
		const float Finish = Release+.09f*(FMath::Abs(C.Tx-C.Cx)+FMath::Abs(C.Tz-C.Cz));
		if (Finish>End) Arrow(Last,Up(C.Target,.65f),End,Finish-End,0.f);
		End = FMath::Max(End,Finish);
	}
	else
	{
		for (int32 I=0; I<C.Hits.Num(); ++I)
		{
			const auto& H = C.Hits[I];
			const float Start = Release+(Rain?.045f*I:0.f);
			const float Duration = Rain?.67f:Hawk?.22f:.32f;
			const auto Target = Up(Pin?Up(H.Feet,.14f):H.Chest(),H.bMiss?1.4f:0.f);
			Arrow(Bow,Target,Start,Duration,Rain?2.35f:Hawk?.03f:.22f);
			Contact(I,Start+Duration);
		}
		if (Rain && Show)
		{
			// Fill the gaps in the volley without inventing additional hits.
			for (const auto& Tile : C.AoeTiles)
			{
				if (C.Hits.ContainsByPredicate([Tile](const FSFFxHit& H) { return (H.Feet-Tile).SizeSquared2D()<.04f; })) continue;
				Arrow(Bow,Up(Tile,.04f),Release+.04f,.68f,2.35f);
			}
			End = FMath::Max(End,Release+.72f);
		}
	}
	return End+.38f;
}

float FSFSpellFX::Melee(const FSFFxCast& C, TFunction<void(int32)> Land)
{
	if (C.Hits.Num() == 0) return .5f;
	const bool bHeavy = C.CasterClass == TEXT("brute");
	const FSFFxHit Hh = C.Hits[0];
	At(.15f, [this, Hh, bHeavy, Land] {
		const FVector3f Ctr = Hh.Chest();
		FVector3f Right, Upv;
		CamBasis(Right, Upv);
		const float R = bHeavy ? .55f : .42f;
		const float S0 = FMath::FRand() < .5f ? 1.f : -1.f;
		for (int32 i = 0; i < 30; ++i)
		{
			const float Ang = FMath::DegreesToRadians(-60.f + i * 4.f) * S0;
			const FVector3f P = Ctr + Right * (FMath::Cos(Ang) * R * .8f) + Upv * (FMath::Sin(Ang) * R);
			const FVector3f Tg = (Right * (-FMath::Sin(Ang) * .8f) + Upv * FMath::Cos(Ang)).GetSafeNormal();
			Emit(FSplat(P).Delay(i * .004f).Lifetime(.2f).Rad(bHeavy ? .04f : .028f).Stretch(4.f, 2, Tg).Color(bHeavy ? L(TEXT("#ffd2a0"), 3.f) : L(TEXT("#eef4ff"), 3.4f))
				  .Alpha(.9f).Fade(0.f, .3f));
		}
		FLightDesc D;
		D.Pos = Ctr;
		D.Color = bHeavy ? L(TEXT("#ffb070")) : L(TEXT("#dde8ff"));
		D.I = bHeavy ? 34.f : 18.f;
		D.Life = .2f;
		D.Attack = .01f;
		Light(D);
		Land(0);
		if (!Hh.bMiss)
		{
			HitStop(bHeavy ? .08f : .05f);
			Sparks(Ctr, L(TEXT("#ffe2b0"), 3.5f), bHeavy ? 55 : 30, bHeavy ? 5.f : 4.f);
			if (bHeavy) { Dust(Hh.Feet, 16); Shake(.25f); }
			else Shake(.08f);
		}
	});
	return .7f;
}

// ------------------------------------------------------------------ units to splats and back
void FSFSpellFX::Materialize(const TArray<FVector3f>& Pts, const TArray<FLinearColor>& Cols, float Size, const FVector3f& Feet, bool bPlayer)
{
	if (!Splats) return;
	for (int32 i = 0; i < Pts.Num(); ++i)
	{
		const FVector3f V = Sph();
		const float Rr = Rand(.8f, 2.2f);
		const FVector3f St = Pts[i] + FVector3f(V.X * Rr, V.Y * Rr, FMath::Abs(V.Z) * Rr);
		Splats->Add(FSplat(St).Lifetime(1.f).Rad(Size * .6f).Color(Cols[i]).Alpha(1.f).Fade(.25f, .88f).Motion(ESplatFn::ConvergeEase, Pts[i]).Param(0, St.X).Param(1, St.Y).Param(2, St.Z));
	}
	const FLinearColor Tl = bPlayer ? L(TEXT("#9ff0c8"), 2.f) : L(TEXT("#ff9a8a"), 2.f);
	FLightDesc D;
	D.Pos = Up(Feet, .6f);
	D.Color = Tl;
	D.I = 9.f;
	D.Life = 1.2f;
	D.Curve = 1.f;
	D.Attack = .4f;
	Light(D);
	for (int32 i = 0; i < 30; ++i)
		Splats->Add(FSplat(FVector3f(Feet.X + Rn(.3f), Feet.Y + Rn(.3f), Feet.Z + Rand(0.f, 1.2f))).Vel(FVector3f(0.f, 0.f, Rand(.3f, 1.f))).Lifetime(Rand(.6f, 1.1f)).Delay(.6f).Rad(.02f).Color(Tl).Alpha(.9f).Fade(.1f, .6f));
}

void FSFSpellFX::Dissolve(const TArray<FVector3f>& Pts, const TArray<FLinearColor>& Cols, float Size, const FVector3f& Feet)
{
	if (!Splats) return;
	float MinZ = TNumericLimits<float>::Max(), MaxZ = -TNumericLimits<float>::Max();
	for (const FVector3f& P : Pts) { MinZ = FMath::Min(MinZ, P.Z); MaxZ = FMath::Max(MaxZ, P.Z); }
	const float Span = FMath::Max(MaxZ - MinZ, .01f);
	for (int32 i = 0; i < Pts.Num(); ++i)
	{
		const float Row = (Pts[i].Z - MinZ) / Span; // the top goes first, like the web build
		Splats->Add(FSplat(Pts[i]).Vel(FVector3f(Rn(.4f), Rn(.4f), Rand(.3f, 1.2f))).Damp(.6f).Grav(.6f).Delay((1.f - Row) * .55f).Lifetime(Rand(1.1f, 1.8f)).Rad(Size * .6f, Size * .25f).Color(Cols[i]).Alpha(1.f).Fade(0.f, .35f)
			  .Motion(ESplatFn::Drift).Param(0, FMath::FRand() * 6.f));
	}
	FLightDesc D;
	D.Pos = Up(Feet, .6f);
	D.Color = L(TEXT("#ffd8c0"));
	D.I = 10.f;
	D.Life = 1.5f;
	D.Curve = 1.2f;
	D.Attack = .2f;
	Light(D);
}

void FSFSpellFX::LevelUp(const FVector3f& Feet)
{
	for (int32 i = 0; i < 160; ++i)
		Emit(FSplat(Feet).Delay(i * .004f).Lifetime(1.1f).Rad(.035f, .015f).Color(i % 2 ? L(TEXT("#ffe08a"), 3.f) : L(TEXT("#ffffff"), 3.f)).Alpha(.95f).Fade(.1f, .6f)
			  .Motion(ESplatFn::LevelSpiral, Feet).Param(0, i * .4f).Param(1, .5f));
	At(.6f, [this, Feet] { Sparks(Up(Feet, 1.5f), L(TEXT("#ffe08a"), 4.f), 40, 3.f); });
	FLightDesc D;
	D.Pos = Up(Feet, .8f);
	D.Color = L(TEXT("#ffe08a"));
	D.I = 22.f;
	D.Life = 1.2f;
	D.Curve = 1.2f;
	D.Attack = .2f;
	Light(D);
}
