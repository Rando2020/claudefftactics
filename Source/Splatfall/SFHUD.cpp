#include "SFHUD.h"
#include "SFAudio.h"

#include "CanvasItem.h"
#include "GameFramework/PlayerController.h"
#include "InputCoreTypes.h"
#include "Components/SceneCaptureComponent2D.h"
#include "Engine/Canvas.h"
#include "Engine/Engine.h"
#include "Engine/Font.h"
#include "Engine/TextureRenderTarget2D.h"
#include "EngineUtils.h"
#include "Engine/Texture2D.h"
#include "ImageUtils.h"
#include "Misc/Paths.h"
#include "UObject/StrongObjectPtr.h"
#include "RenderUtils.h"
#include "SFBattleManager.h"
#include "SFSplatComponent.h"
#include "SFUnitActor.h"

namespace
{
FString HudStr(const std::string& In) { return FString(UTF8_TO_TCHAR(In.c_str())); }

// palette, sampled from the remaster: charcoal panels, parchment type, muted gold, green height digits
const FLinearColor Ink(.035f, .038f, .045f);
const FLinearColor Parch(.93f, .9f, .82f), ParchDim(.66f, .64f, .58f), Grey(.45f, .45f, .44f);
const FLinearColor Gold(.95f, .76f, .3f), GoldDeep(.55f, .4f, .12f);
const FLinearColor Ally(.38f, .72f, 1.f), Foe(1.f, .36f, .3f);
const FLinearColor HpA(.36f, .62f, .16f), HpB(.62f, .86f, .3f);
const FLinearColor MpA(.78f, .38f, .32f), MpB(.95f, .66f, .52f);
const FLinearColor CtA(.62f, .46f, .12f), CtB(.95f, .78f, .3f);
const FLinearColor HeightGreen(.2f, .72f, .45f);

FLinearColor ClassColor(const std::string& Cls)
{
	if (Cls == "knight") return FLinearColor(.3f, .42f, .7f);
	if (Cls == "mage") return FLinearColor(.45f, .28f, .66f);
	if (Cls == "cleric") return FLinearColor(.75f, .66f, .4f);
	if (Cls == "goblin") return FLinearColor(.32f, .55f, .28f);
	if (Cls == "brute") return FLinearColor(.6f, .3f, .22f);
	if (Cls == "hexer") return FLinearColor(.38f, .2f, .5f);
	return FLinearColor(.45f, .45f, .5f);
}
// Painted portraits: RawAssets/Portraits/<UnitName>.png, loaded once and kept crisp (nearest filtering).
UTexture2D* PaintedPortrait(const FString& Name)
{
	static TMap<FString, TStrongObjectPtr<UTexture2D>> Cache;
	if (const TStrongObjectPtr<UTexture2D>* Found = Cache.Find(Name)) return Found->Get();
	UTexture2D* T = nullptr;
	const FString File = FPaths::ProjectDir() / TEXT("RawAssets/Portraits") / (Name + TEXT(".png"));
	if (FPaths::FileExists(File)) T = FImageUtils::ImportFileAsTexture2D(File);
	if (T)
	{
		T->Filter = TF_Nearest;
		T->LODGroup = TEXTUREGROUP_UI;
		T->UpdateResource();
	}
	Cache.Add(Name, TStrongObjectPtr<UTexture2D>(T));
	return T;
}
// Ability icons: RawAssets/Icons/<ability id>.png (painted, so smooth filtering).
UTexture2D* PanelArt(const FString& Id)
{
	static TMap<FString, TStrongObjectPtr<UTexture2D>> Cache;
	if (const TStrongObjectPtr<UTexture2D>* Found = Cache.Find(Id)) return Found->Get();
	UTexture2D* T = nullptr;
	const FString File = FPaths::ProjectDir() / TEXT("RawAssets") / (Id + TEXT(".png"));
	if (FPaths::FileExists(File)) T = FImageUtils::ImportFileAsTexture2D(File);
	if (T)
	{
		T->LODGroup = TEXTUREGROUP_UI;
		T->UpdateResource();
	}
	Cache.Add(Id, TStrongObjectPtr<UTexture2D>(T));
	return T;
}
UTexture2D* PaintedIcon(const FString& Id, int32 Rank)
{
	const FString Base = TEXT("Icons/") + Id;
	if (Rank >= 2 && (Id == TEXT("fireball") || Id == TEXT("frost") || Id == TEXT("chain")))
	{
		if (UTexture2D* Ranked = PanelArt(Base + (Rank == 2 ? TEXT("_2") : TEXT("_3")))) return Ranked;
	}
	if (UTexture2D* Icon = PanelArt(Base)) return Icon;
	const FString Family = HudStr(sf::ElementFX(TCHAR_TO_UTF8(*Id)));
	return Family == Id ? nullptr : PanelArt(TEXT("Icons/") + Family);
}
bool GFlipPortrait = false; // enemies in the right-hand panel face inward

FLinearColor WithA(FLinearColor C, float A)
{
	C.A = A;
	return C;
}
} // namespace

ASFBattleManager* ASFHUD::Manager()
{
	if (!CachedManager.IsValid())
		for (TActorIterator<ASFBattleManager> It(GetWorld()); It; ++It) { CachedManager = *It; break; }
	return CachedManager.Get();
}

int32 ASFHUD::MenuRowAt(const FVector2D& ScreenPos) const
{
	for (int32 i = 0; i < MenuRows.Num(); ++i)
		if (MenuRows[i].IsInside(ScreenPos)) return i;
	return -1;
}

// ------------------------------------------------------------------ type
UFont* ASFHUD::Serif() const
{
	if (UFont* F = SFMaterials::SerifFont()) return F;
	return GEngine->GetLargeFont();
}

UFont* ASFHUD::Sans() const { return GEngine->GetMediumFont(); }

static float FontScale(UFont* Font, float Px) { return Font ? Px / FMath::Max(1.f, Font->GetMaxCharHeight()) : 1.f; }

void ASFHUD::Txt(const FString& Str, float X, float Y, UFont* Font, float Px, const FLinearColor& Color, bool bShadow)
{
	if (!Canvas || Str.IsEmpty() || !Font) return;
	const float Sc = FontScale(Font, Px);
	FCanvasTextItem Item(FVector2D(X, Y), FText::FromString(Str), Font, Color);
	Item.Scale = FVector2D(Sc, Sc);
	if (bShadow) Item.EnableShadow(FLinearColor(0.f, 0.f, 0.f, .8f * Color.A), FVector2D(1.5f * UIScale, 1.5f * UIScale));
	Canvas->DrawItem(Item);
}

FVector2D ASFHUD::Measure(const FString& Str, UFont* Font, float Px)
{
	float W = 0.f, H = 0.f;
	if (Font) GetTextSize(Str, W, H, Font, FontScale(Font, Px));
	return FVector2D(W, H);
}

void ASFHUD::TxtRight(const FString& Str, float RightX, float Y, UFont* Font, float Px, const FLinearColor& Color, bool bShadow)
{
	Txt(Str, RightX - Measure(Str, Font, Px).X, Y, Font, Px, Color, bShadow);
}

void ASFHUD::TxtCenter(const FString& Str, float CenterX, float Y, UFont* Font, float Px, const FLinearColor& Color, bool bShadow)
{
	Txt(Str, CenterX - Measure(Str, Font, Px).X * .5f, Y, Font, Px, Color, bShadow);
}

void ASFHUD::Outlined(const FString& Str, float X, float Y, UFont* Font, float Px, const FLinearColor& Color)
{
	const float o = 2.f * UIScale;
	const FLinearColor InkA(0.f, 0.f, 0.f, Color.A * .9f);
	const FVector2D Offs[8] = {{-o, 0}, {o, 0}, {0, -o}, {0, o}, {-o, -o}, {o, o}, {-o, o}, {o, -o}};
	for (const FVector2D& Of : Offs) Txt(Str, X + Of.X, Y + Of.Y, Font, Px, InkA, false);
	Txt(Str, X, Y, Font, Px, Color, false);
}

// ------------------------------------------------------------------ shapes
void ASFHUD::FadeH(float X, float Y, float W, float H, const FLinearColor& C, float AlphaL, float AlphaR)
{
	const int32 N = FMath::Clamp(FMath::RoundToInt(W / (10.f * UIScale)), 2, 48);
	for (int32 i = 0; i < N; ++i)
	{
		const float K = (i + .5f) / N;
		DrawRect(WithA(C, FMath::Lerp(AlphaL, AlphaR, K)), X + W * i / N, Y, W / N + .5f, H);
	}
}

void ASFHUD::FadeV(float X, float Y, float W, float H, const FLinearColor& Top, const FLinearColor& Bottom)
{
	const int32 N = FMath::Clamp(FMath::RoundToInt(H / (6.f * UIScale)), 2, 40);
	for (int32 i = 0; i < N; ++i)
		DrawRect(FMath::Lerp(Top, Bottom, (i + .5f) / N), X, Y + H * i / N, W, H / N + .5f);
}

void ASFHUD::Hair(float X, float Y, float W, float AlphaL, float AlphaR, const FLinearColor& C) { FadeH(X, Y, W, FMath::Max(1.f, UIScale), C, AlphaL, AlphaR); }

void ASFHUD::Bar(float X, float Y, float W, float H, float Pct, const FLinearColor& A, const FLinearColor& B)
{
	DrawRect(FLinearColor(0.f, 0.f, 0.f, .75f), X - 1.f, Y - 1.f, W + 2.f, H + 2.f);
	DrawRect(FLinearColor(.12f, .11f, .1f, .9f), X, Y, W, H);
	const float Fw = W * FMath::Clamp(Pct, 0.f, 1.f);
	if (Fw <= 0.f) return;
	const int32 N = FMath::Clamp(FMath::RoundToInt(Fw / (8.f * UIScale)), 1, 40);
	for (int32 i = 0; i < N; ++i) DrawRect(FMath::Lerp(A, B, (i + .5f) / N), X + Fw * i / N, Y, Fw / N + .5f, H);
	DrawRect(FLinearColor(1.f, 1.f, 1.f, .22f), X, Y, Fw, FMath::Max(1.f, H * .35f));
}

void ASFHUD::Tri(const FVector2D& A, const FVector2D& B, const FVector2D& C, const FLinearColor& Color)
{
	if (!Canvas) return;
	FCanvasTriangleItem Item(A, B, C, GWhiteTexture);
	Item.SetColor(Color);
	Item.BlendMode = SE_BLEND_Translucent;
	Canvas->DrawItem(Item);
}

void ASFHUD::Diamond(float X, float Y, float R, const FLinearColor& Color)
{
	Tri(FVector2D(X, Y - R), FVector2D(X + R, Y), FVector2D(X, Y + R), Color);
	Tri(FVector2D(X, Y - R), FVector2D(X - R, Y), FVector2D(X, Y + R), Color);
}

void ASFHUD::KeyCap(const FString& Key, float X, float Y, float& OutW)
{
	const float s = UIScale, H = 30.f * s;
	const FVector2D Sz = Measure(Key, Sans(), 15.f * s);
	const float W = FMath::Max(H, Sz.X + 16.f * s);
	DrawRect(FLinearColor(.08f, .08f, .08f, .55f), X, Y, W, H);
	const FLinearColor L(.75f, .73f, .68f, .75f);
	DrawLine(X, Y, X + W, Y, L, s);
	DrawLine(X, Y + H, X + W, Y + H, L, s);
	DrawLine(X, Y, X, Y + H, L, s);
	DrawLine(X + W, Y, X + W, Y + H, L, s);
	TxtCenter(Key, X + W * .5f, Y + 5.f * s, Sans(), 15.f * s, L, false);
	OutW = W;
}

// ------------------------------------------------------------------ live portraits
void ASFHUD::UpdatePortraits(ASFBattleManager* M)
{
	const sf::Battle& B = M->GetBattle();
	const int32 N = static_cast<int32>(B.units.size());
	if (!PortraitCam)
	{
		PortraitCam = NewObject<USceneCaptureComponent2D>(this);
		PortraitCam->bCaptureEveryFrame = false;
		PortraitCam->bCaptureOnMovement = false;
		PortraitCam->bAlwaysPersistRenderingState = true;
		PortraitCam->PrimitiveRenderMode = ESceneCapturePrimitiveRenderMode::PRM_UseShowOnlyList;
		PortraitCam->CaptureSource = ESceneCaptureSource::SCS_FinalColorLDR;
		PortraitCam->FOVAngle = 24.f;
		PortraitCam->ShowFlags.SetAtmosphere(false);
		PortraitCam->ShowFlags.SetFog(false);
		PortraitCam->ShowFlags.SetVolumetricFog(false);
		PortraitCam->ShowFlags.SetGrain(false);
		PortraitCam->ShowFlags.SetVignette(false);
		FPostProcessSettings& PS = PortraitCam->PostProcessSettings;
		PortraitCam->PostProcessBlendWeight = 1.f;
		PS.bOverride_DynamicGlobalIlluminationMethod = true;
		PS.DynamicGlobalIlluminationMethod = EDynamicGlobalIlluminationMethod::None;
		PS.bOverride_ReflectionMethod = true;
		PS.ReflectionMethod = EReflectionMethod::None;
		PS.bOverride_AutoExposureMethod = true;
		PS.AutoExposureMethod = EAutoExposureMethod::AEM_Manual;
		PS.bOverride_AutoExposureApplyPhysicalCameraExposure = true;
		PS.AutoExposureApplyPhysicalCameraExposure = false;
		PS.bOverride_AutoExposureBias = true;
		PS.AutoExposureBias = -1.6f;
		PS.bOverride_BloomIntensity = true;
		PS.BloomIntensity = 0.f;
		PortraitCam->RegisterComponent();
	}
	while (Portraits.Num() < N)
	{
		UTextureRenderTarget2D* RT = NewObject<UTextureRenderTarget2D>(this);
		RT->ClearColor = FLinearColor(0.f, 0.f, 0.f, 1.f);
		RT->InitCustomFormat(192, 192, PF_B8G8R8A8, false);
		Portraits.Add(RT);
		PortraitReady.Add(false);
	}
	// wait for the opening materialise, then refresh one face every few frames
	if (HudTime < 3.2f) return;
	PortraitClock -= GetWorld()->GetDeltaSeconds();
	if (PortraitClock > 0.f || N == 0) return;
	PortraitClock = .3f;
	for (int32 Tries = 0; Tries < N; ++Tries)
	{
		const int32 i = NextPortrait;
		NextPortrait = (NextPortrait + 1) % N;
		const sf::Unit& U = B.units[i];
		ASFUnitActor* A = M->GetUnitActor(i);
		if (!U.alive || !A || !M->UnitVisible(i)) continue;
		// face the unit from the front, a little off to one side, framed on the head and shoulders
		const FVector Head = M->UnitHead(i);
		const float Tall = FMath::Max(60.f, Head.Z - A->GetActorLocation().Z);
		const FVector Face = Head - FVector(0, 0, Tall * .22f);
		const FVector Fwd = FVector(U.fx, U.fz, 0.f).GetSafeNormal();
		const FVector Side = FVector(-Fwd.Y, Fwd.X, 0.f);
		const FVector Eye = Face + Fwd * Tall * 1.55f + Side * Tall * .45f + FVector(0, 0, Tall * .08f);
		PortraitCam->SetWorldLocationAndRotation(Eye, (Face - Eye).Rotation());
		PortraitCam->ShowOnlyActors.Reset();
		PortraitCam->ShowOnlyActors.Add(A);
		PortraitCam->TextureTarget = Portraits[i];
		PortraitCam->CaptureScene();
		PortraitReady[i] = true;
		break;
	}
}

void ASFHUD::Portrait(int32 UnitIdx, float X, float Y, float W, float H)
{
	ASFBattleManager* M = Manager();
	if (!M) return;
	const sf::Unit& U = M->GetBattle().units[UnitIdx];
	const FLinearColor Cc = ClassColor(U.cls);
	FadeV(X, Y, W, H, WithA(Cc * .55f, 1.f), WithA(Cc * .16f, 1.f));
	const FString UnitName = HudStr(U.name);
	UTexture2D* Art = nullptr;
	const TCHAR* Mood = M->GetState() == ESFState::Story ? TEXT("_talk") :
		U.hp * 3 <= U.hpMax ? TEXT("_hurt") : nullptr;
	if (Mood) Art = PanelArt(TEXT("Portraits/Expressions/") + UnitName + Mood);
	if (!Art) Art = PaintedPortrait(UnitName);
	if (Art)
	{
		// crop to the plate: small plates zoom in on the face, big ones show the whole bust
		const float TexAsp = static_cast<float>(Art->GetSizeX()) / FMath::Max(1, Art->GetSizeY());
		const float Asp = W / H;
		float U0 = 0.f, V0 = 0.f, Uw = 1.f, Vh = 1.f;
		if (H < 110.f * UIScale)
		{
			Uw = .72f;
			U0 = .16f;
			Vh = FMath::Min(1.f, Uw * TexAsp / Asp);
			V0 = .12f;
		}
		else if (Asp > TexAsp)
		{
			Vh = TexAsp / Asp;
			V0 = FMath::Min(.1f, 1.f - Vh);
		}
		else
		{
			Uw = Asp / TexAsp;
			U0 = (1.f - Uw) * .5f;
		}
		if (GFlipPortrait)
		{
			U0 += Uw;
			Uw = -Uw;
		}
		DrawTexture(Art, X, Y, W, H, U0, V0, Uw, Vh, FLinearColor::White, BLEND_Translucent);
	}
	else if (Portraits.IsValidIndex(UnitIdx) && PortraitReady[UnitIdx])
	{
		// crop the square capture to the plate's shape
		const float Asp = W / H;
		const float Uw = FMath::Min(1.f, Asp), Vh = FMath::Min(1.f, 1.f / Asp);
		DrawTexture(Portraits[UnitIdx], X, Y, W, H, .5f - Uw * .5f, .5f - Vh * .5f, Uw, Vh, FLinearColor::White, BLEND_Opaque);
		// the capture's black backdrop becomes a soft class-coloured vignette
		FadeV(X, Y, W, H * .35f, WithA(Cc * .3f, .45f), WithA(Cc * .3f, 0.f));
	}
	else
		TxtCenter(HudStr(U.label).Left(1), X + W * .5f, Y + H * .22f, Serif(), H * .5f, WithA(Parch, .85f));
	const FLinearColor Edge(.72f, .66f, .52f, .7f);
	DrawLine(X, Y, X + W, Y, Edge, UIScale);
	DrawLine(X, Y + H, X + W, Y + H, Edge, UIScale);
	DrawLine(X, Y, X, Y + H, Edge, UIScale);
	DrawLine(X + W, Y, X + W, Y + H, Edge, UIScale);
}

// ------------------------------------------------------------------ main
void ASFHUD::DrawHUD()
{
	Super::DrawHUD();
	ASFBattleManager* M = Manager();
	if (!M || !Canvas || !GEngine) return;
	UIScale = Canvas->ClipY / 1080.f;
	HudTime += GetWorld() ? GetWorld()->GetDeltaSeconds() : 1.f / 60.f;
#if !UE_BUILD_SHIPPING
	if (const USFAudioComponent* Music = M->Audio.Get(); Music && Music->MusicPage >= 0)
	{
		const float W = Canvas->ClipX, H = Canvas->ClipY, K = FMath::Min(UIScale, W / 1480.f);
		const float Center = W*.5f, Top = H*.5f - 370*K;
		const FLinearColor Crystal(.38f,.88f,.97f);
		const int32 Page = Music->MusicPage;
		const TCHAR* Names[] = {TEXT("Title"), TEXT("Battle"), TEXT("Fire"), TEXT("Ice"), TEXT("Holy ground"),
			TEXT("Fallen ally"), TEXT("Final enemy"), TEXT("Victory"), TEXT("Defeat")};
		FadeV(0,0,W,H,WithA(Ink,.97f),FLinearColor(.01f,.025f,.05f,.98f));
		TxtCenter(TEXT("S P L A T F A L L     /     M U S I C   R O O M"), Center, Top, Sans(), 24*K, Gold);
		Hair(Center-580*K, Top+72*K, 1160*K, .65f, .65f, Gold);
		for (int32 I = 0; I < UE_ARRAY_COUNT(Names); ++I)
		{
			const float Y = Top+(125+I*54)*K;
			if (I == Page) Diamond(Center-559*K, Y+16*K, 7*K, Crystal);
			Txt(Names[I], Center-530*K, Y, Sans(), 27*K, I == Page ? Crystal : ParchDim);
		}
		const bool bWav = Music->HasTrack(Page);
		const TCHAR* Title = Page >= 7 ? Names[Page] : !bWav ? TEXT("Built-in score")
			: Page == 0 ? TEXT("Where the Light Fractures") : TEXT("The Weight of an Oath");
		const float L = Center-160*K;
		Txt(Title, L, Top+201*K, Serif(), 47*K, Parch);
		Txt(FString::Printf(TEXT("%s    /    %s"), Names[Page], bWav ? TEXT("WAV") : TEXT("BUILT IN")), L, Top+292*K, Sans(), 24*K, Crystal);
		Txt(FString::Printf(TEXT("MUSIC VOLUME    %d%%"), FMath::RoundToInt(Music->MusicVolume*100)), L, Top+415*K, Sans(), 21*K, Gold);
		Bar(L, Top+461*K, 620*K, 10*K, FMath::Min(Music->MusicVolume,1.f), Ally, Crystal);
		Hair(Center-580*K, Top+660*K, 1160*K, .65f, .65f, Gold);
		TxtCenter(TEXT("Left / Right   Compare      Space   Replay      Up / Down   Volume      Esc   Return"), Center, Top+702*K, Sans(), 24*K, Parch);
		return;
	}
	if (const USFAudioComponent* Bank = M->Audio.Get(); Bank && Bank->bSoundLab && Bank->CueList.IsValidIndex(Bank->CueIndex))
	{
		const float W = Canvas->ClipX, H = Canvas->ClipY;
		const float K = FMath::Min(UIScale, W / 1520.f);
		const float X = W * .5f - 646*K, Y = H * .5f - 404*K;
		const FLinearColor Crystal(.38f, .88f, .97f);
		FadeV(0, 0, W, H, WithA(Ink, .96f), FLinearColor(.009f,.02f,.038f,.99f));
		Txt(TEXT("S P L A T F A L L     /     S O U N D   L A B"), X, Y, Sans(), 23*K, Gold);
		TxtRight(TEXT("CRYSTALLINE RESONANCE"), X+1292*K, Y, Sans(), 23*K, Crystal);
		Hair(X, Y+60*K, 1292*K, .9f, .24f, Gold);
		const int32 Selected = Bank->CueIndex;
		const int32 Total = Bank->CueList.Num();
		const int32 First = FMath::Clamp(Selected - 5, 0, FMath::Max(0, Total - 11));
		auto Label = [](FName Id) {
			FString Name = Id.ToString().Replace(TEXT("_"), TEXT(" ")).ToUpper();
			if (Name.StartsWith(TEXT("CHARGE")) || Name.StartsWith(TEXT("WHOOSH")))
			{
				if (Name.EndsWith(TEXT(" 2"))) Name = Name.LeftChop(2) + TEXT("  II");
				else if (Name.EndsWith(TEXT(" 3"))) Name = Name.LeftChop(2) + TEXT("  III");
				else Name += TEXT("  I");
			}
			return Name;
		};
		for (int32 I = First; I < FMath::Min(Total, First+11); ++I)
		{
			const float RowY = Y+(100+I*54-First*54)*K;
			if (I == Selected)
			{
				FadeH(X, RowY-7*K, 520*K, 46*K, Crystal, .24f, 0.f);
				Diamond(X+18*K, RowY+15*K, 7*K, Crystal);
			}
			Txt(Label(Bank->CueList[I]), X+46*K, RowY, Sans(), 25*K, I == Selected ? Crystal : ParchDim);
		}
		const FName Id = Bank->CueList[Selected];
		const float Gain = Bank->CueGain(Id);
		const float L = X+580*K;
		Txt(FString::Printf(TEXT("CUE   %02d   /   %02d"), Selected+1, Total), L, Y+170*K, Sans(), 23*K, Gold);
		Txt(Label(Id), L, Y+224*K, Serif(), 49*K, Parch);
		Txt(FString::Printf(TEXT("%.2f s     /     %s"), Bank->CueSeconds(Id), Bank->IsRecording(Id) ? TEXT("WAV") : TEXT("BUILT IN")), L, Y+310*K, Sans(), 23*K, ParchDim);
		Txt(TEXT("CUE VOLUME"), L, Y+442*K, Sans(), 22*K, Gold);
		TxtRight(FString::Printf(TEXT("%d%%"), FMath::RoundToInt(Gain*100)), X+1292*K, Y+434*K, Sans(), 31*K, Crystal);
		Bar(L, Y+500*K, 712*K, 12*K, Gain/1.25f, Ally, Crystal);
		Txt(TEXT("Music muted while auditioning. Changes save on exit."), L, Y+556*K, Sans(), 21*K, ParchDim);
		Hair(X, Y+722*K, 1292*K, .85f, .22f, Gold);
		TxtCenter(TEXT("Up / Down   Audition      Space   Replay      Left / Right   Volume      R   Reset cue      Esc   Save and close"), W*.5f, Y+760*K, Sans(), 23*K, Parch);
		return;
	}
	if (M->Lab.Active)
	{
		const auto& FX = M->Lab;
		if (FX.HideUI) return;
		const float WidthPx = Canvas->ClipX, HeightPx = Canvas->ClipY;
		const float K = FMath::Min(UIScale, WidthPx / 1480.f);
		FadeV(0, 0, WidthPx, 150*K, WithA(Ink,.96f), WithA(Ink,0.f));
		Txt(TEXT("S P L A T F A L L    /    F X   L A B"), 42*K, 19*K, Sans(), 19*K, Gold);
		Txt(FString::Printf(TEXT("%s    %d / %d"), *FX.Names[FX.Pick], FX.Rank, FX.Ranks[FX.Pick]), 40*K, 47*K, Serif(), 41*K, Parch);
		FString Phase = FX.Exit ? TEXT("RETURNING") : FX.Auto ? TEXT("SUITE") : FX.Playing ? TEXT("PLAYING") : TEXT("READY");
		if (FX.Queue && !FX.Auto) Phase = FString::Printf(TEXT("Next: %s %d"), *FX.Names[FX.NextPick], FX.NextRank);
		TxtRight(FString::Printf(TEXT("%s     %02d / %02d     Hits %d / %d"), *Phase, FX.Pick + 1, FX.Ids.Num(), FX.Hits, FX.Expected), WidthPx-42*K, 22*K, Sans(), 23*K, Gold);
		TxtRight(FString::Printf(TEXT("Loop %s    Camera %s    Capture %s    Runs %d"), FX.Loop ? TEXT("on") : TEXT("off"), FX.Cinema ? TEXT("III") : TEXT("fixed"), FX.Capture ? TEXT("on") : TEXT("off"), FX.Runs), WidthPx-42*K, 56*K, Sans(), 20*K, Parch);
		const TCHAR* Grounds[] = {TEXT("Board"), TEXT("Fire"), TEXT("Ice"), TEXT("Holy")};
		const TCHAR* Groups[] = {TEXT("Skill"), TEXT("Solo"), TEXT("Area")};
		FadeH(0, 104*K, 560*K, 85*K, Ink, .8f, 0.f);
		Txt(FString::Printf(TEXT("G   %s      F   %s      Peak %d splats"), Grounds[FX.Surface], Groups[FX.Formation], FX.Peak), 42*K, 114*K, Sans(), 20*K, Parch);
		Txt(FString::Printf(TEXT("%.1f ms avg    %.1f ms max    %.2f s"), FX.SumMs / FMath::Max(FX.Frames,1), FX.MaxMs, FX.Clock), 42*K, 148*K, Sans(), 19*K, Gold);
		DrawRect(Gold, 0, HeightPx-4*K, WidthPx*FMath::Clamp(FX.Clock / FX.Duration,0.f,1.f), 4*K);
		FadeV(0, HeightPx-112*K, WidthPx, 112*K, WithA(Ink,0.f), WithA(Ink,.98f));
		TxtCenter(TEXT("Left / Right   Skill       1 / 2 / 3   Rank       Space   Replay       L   Loop       T   Slow motion       C   Camera"), WidthPx*.5f, HeightPx-77*K, Sans(), 23*K, Parch);
		TxtCenter(TEXT("Q / E   Rotate       Wheel   Zoom       P   Auto capture       H   Hide panel       F8   Title"), WidthPx*.5f, HeightPx-39*K, Sans(), 20*K, Gold);
		return;
	}
#endif
	UpdatePortraits(M);
	if (M->InScene())
	{
		if (M->GetState() == ESFState::Title) DrawTitle(M);
		else if (M->GetState() == ESFState::Story) DrawStory(M);
		else DrawResults(M);
		return;
	}

	const sf::Battle& B = M->GetBattle();
	const int32 ActiveIdx = M->GetActive();
	OrderNumber.Reset();
	if (ActiveIdx >= 0)
	{
		const std::vector<int> Order = B.PredictOrder(ActiveIdx, 9);
		for (size_t k = 0; k < Order.size(); ++k)
			if (!OrderNumber.Contains(Order[k])) OrderNumber.Add(Order[k], static_cast<int32>(k) + 1);
	}

	// who the right-hand panel is about: the previewed target, else whoever is under the cursor
	int32 Other = -1;
	if (M->GetPreview().bValid) Other = M->GetPreview().Target;
	else if (sf::Battle::InBounds(M->GetHoverX(), M->GetHoverZ()))
	{
		if (const sf::Unit* U = B.UnitAt(M->GetHoverX(), M->GetHoverZ()))
			if (U->alive && U->id != ActiveIdx) Other = U->id;
	}

	DrawWorldOverlays(M);
	if (M->IsFacing()) DrawFacing(M);
	DrawBubble(M);
	DrawTimeline(M, Other);
	DrawHeight(M);

	const float s = UIScale, SW = Canvas->ClipX, SH = Canvas->ClipY;
	const float PW = 680.f * s, PH = 210.f * s, Gap = 300.f * s;
	const float GX = SW * .5f - (PW * 2.f + Gap) * .5f, PY = SH - PH - 46.f * s;
	if (ActiveIdx >= 0 && M->GetState() != ESFState::Over && M->GetState() != ESFState::Intro) DrawUnitPanel(M, ActiveIdx, GX, PY, false);
	if (Other >= 0) DrawUnitPanel(M, Other, GX + PW + Gap, PY, true);
	if (M->GetPreview().bValid) DrawChevron(M, GX + PW, GX + PW + Gap, PY, PH);

	DrawCommandMenu(M);
	if (M->IsStatusOpen()) DrawStatus(M);

	// prompt, top centre, on a band that fades out at both ends
	const FString& Hint = M->GetHint();
	if (!Hint.IsEmpty() && M->GetState() != ESFState::Over && M->GetState() != ESFState::Intro)
	{
		const FVector2D Sz = Measure(Hint, Serif(), 30.f * s);
		const float BW = Sz.X + 260.f * s, BX = SW * .5f - BW * .5f, BY = 30.f * s;
		FadeH(BX, BY, BW * .5f, Sz.Y + 18.f * s, Ink, 0.f, .78f);
		FadeH(BX + BW * .5f, BY, BW * .5f, Sz.Y + 18.f * s, Ink, .78f, 0.f);
		Hair(BX, BY, BW * .5f, 0.f, .5f, Gold);
		Hair(BX + BW * .5f, BY, BW * .5f, .5f, 0.f, Gold);
		TxtCenter(Hint, SW * .5f, BY + 8.f * s, Serif(), 30.f * s, Parch);
	}
	// the last thing that happened, faint, under the prompt
	const TArray<FString>& LogLines = M->GetLog();
	if (LogLines.Num() > 0) TxtCenter(LogLines.Last(), SW * .5f, 92.f * s, Sans(), 17.f * s, WithA(Parch, .55f));

	DrawKeys(M);
	DrawBanner(M);
	if (M->CutInAge < .76f && !M->IsStatusOpen())
	{
		if (UTexture2D* Strip = PanelArt(TEXT("CutIns/") + M->CutInUnit))
		{
			const float T = M->CutInAge;
			const float Opacity = FMath::Clamp(FMath::Min(T / .09f, (.76f - T) / .16f), 0.f, 1.f);
			const float W = FMath::Min(SW, SH * 1.42f);
			const float H = W * Strip->GetSizeY() / Strip->GetSizeX();
			const float X = (SW - W) * .5f + W * .09f * (T < .3f ? -1.f : 1.f) * (1.f - Opacity);
			const float Y = SH * .13f;
			DrawRect(WithA(Ink, .48f * Opacity), X, Y - 4*s, W, H + 10*s);
			DrawTexture(Strip, X, Y, W, H, 0, 0, 1, 1, WithA(FLinearColor::White, Opacity));
			DrawRect(WithA(Gold, Opacity), X, Y, W, 2*s);
			DrawRect(WithA(Gold, Opacity), X, Y + H, W, 2*s);
		}
	}
}

// ------------------------------------------------------------------ overhead numbers and bars, damage numbers
void ASFHUD::DrawWorldOverlays(ASFBattleManager* M)
{
	const sf::Battle& B = M->GetBattle();
	const float s = UIScale;
	for (int32 Z = 0; Z < sf::D; ++Z)
		for (int32 X = 0; X < sf::W; ++X)
		{
			const auto& Cell = B.tiles[Z][X];
			if (!Cell.wall && !Cell.beacon) continue;
			const FVector P = Project(M->TileTop(X,Z) + FVector(0,0,10));
			if (P.Z <= 0) continue;
			const FLinearColor Tint = Cell.wall ? FLinearColor(.32f,.82f,1.f) : FLinearColor(.9f,.56f,1.f);
			if (Cell.wall)
			{
				for (int32 K = -1; K <= 1; ++K)
				{
					const float Cx = P.X + K * 18.f*s;
					Tri({Cx-13*s,P.Y},{Cx+13*s,P.Y},{Cx+K*6*s,P.Y-(K ? 40 : 64)*s},Tint);
					Tri({Cx,P.Y},{Cx+13*s,P.Y},{Cx+K*6*s,P.Y-(K ? 40 : 64)*s},FLinearColor(.07f,.32f,.65f));
				}
			}
			else Diamond(P.X,P.Y,23*s,Tint);
			Diamond(P.X,P.Y,17*s,Ink);
			TxtCenter(FString::FromInt(Cell.wall ? Cell.wall : Cell.beacon),P.X,P.Y-11*s,Sans(),19*s,Tint);
		}
	for (int32 i = 0; i < static_cast<int32>(B.units.size()); ++i)
	{
		const sf::Unit& U = B.units[i];
		if (!U.alive || !M->UnitVisible(i)) continue;
		const FVector P = Project(M->UnitHead(i) + FVector(0, 0, 18));
		if (P.Z <= 0.f) continue;
		const FLinearColor Team = U.team == sf::Team::Player ? Ally : Foe;
		const FLinearColor TeamDeep = U.team == sf::Team::Player ? FLinearColor(.1f, .3f, .7f) : FLinearColor(.6f, .1f, .08f);
		const float BarW = 64.f * s, BarX = P.X - BarW * .35f, BarY = P.Y;
		if (const int32* Num = OrderNumber.Find(i))
			TxtRight(FString::FromInt(*Num), BarX - 4.f * s, BarY - 15.f * s, Sans(), 26.f * s, Team);
		Bar(BarX, BarY, BarW, 7.f * s, static_cast<float>(U.hp) / FMath::Max(1, U.hpMax), TeamDeep, Team);
		FString StatusTags;
		if (U.st.prison) StatusTags += TEXT("Frozen ");
		if (U.st.burn > 0) StatusTags += TEXT("Burn ");
		if (U.st.slow > 0) StatusTags += TEXT("Slow ");
		if (U.st.protect > 0) StatusTags += TEXT("Protect ");
		if (U.st.regen > 0) StatusTags += TEXT("Regen ");
		if (!StatusTags.IsEmpty()) Txt(StatusTags, BarX, BarY - 24.f * s, Sans(), 15.f * s, Gold);
		if (i == M->GetActive() && M->GetState() != ESFState::Animating)
		{
			const float Yb = BarY - 34.f * s + FMath::Sin(HudTime * 5.f) * 4.f * s;
			Tri(FVector2D(P.X - 8 * s, Yb - 10 * s), FVector2D(P.X + 8 * s, Yb - 10 * s), FVector2D(P.X, Yb + 2 * s), Gold);
		}
	}
	// walking into fire or onto ice: say what it costs over the destination tile before you commit
	const FSFMovePreview& Mv = M->GetMovePreview();
	if (Mv.bValid && (Mv.FireDamage > 0 || Mv.bSlide))
	{
		const FVector P = Project(M->TileTop(Mv.X, Mv.Z) + FVector(0, 0, 60));
		if (P.Z > 0.f)
		{
			float Y = P.Y - 30.f * s;
			auto Chip = [&](const FString& Text, const FLinearColor& Col) {
				const float Px = 26.f * s;
				const FVector2D Sz = Measure(Text, Serif(), Px);
				FadeH(P.X - Sz.X * .5f - 14.f * s, Y - 3.f * s, Sz.X + 28.f * s, Sz.Y + 6.f * s, Ink, .8f, .8f);
				Outlined(Text, P.X - Sz.X * .5f, Y, Serif(), Px, Col);
				Y -= Sz.Y + 10.f * s;
			};
			if (Mv.FireDamage > 0) Chip(FString::Printf(TEXT("Fire  -%d%s"), Mv.FireDamage, Mv.bLethal ? TEXT("  \u00B7  fatal") : TEXT("")), Mv.bLethal ? FLinearColor(1.f, .3f, .2f) : FLinearColor(1.f, .6f, .3f));
			if (Mv.bSlide) Chip(TEXT("Slides on ice"), FLinearColor(.65f, .9f, 1.f));
		}
	}
	// damage numbers bounce once and settle
	for (const FSFFloater& F : M->GetFloaters())
	{
		const FVector P = Project(F.World);
		if (P.Z <= 0.f) continue;
		const float T = F.Age;
		const float Bounce = T < .28f ? FMath::Sin(T / .28f * UE_PI) * 34.f : T < .45f ? FMath::Sin((T - .28f) / .17f * UE_PI) * 9.f : 0.f;
		const float A = T < 1.f ? 1.f : FMath::Max(0.f, 1.f - (T - 1.f) / .3f);
		const float Px = 46.f * s;
		const float Tw = Measure(F.Text, Serif(), Px).X;
		Outlined(F.Text, P.X - Tw * .5f, P.Y - 40 * s - Bounce * s, Serif(), Px, WithA(F.Color, A));
		if (!F.Sub.IsEmpty()) Outlined(F.Sub, P.X - Tw * .5f, P.Y - 62 * s - Bounce * s, Serif(), 22.f * s, FLinearColor(1.f, .84f, .5f, A));
	}
}

// the ability name in a pale speech bubble over the target, like the remaster's "Attack" callout
void ASFHUD::DrawBubble(ASFBattleManager* M)
{
	const FSFPreview& Pv = M->GetPreview();
	if (!Pv.bValid || Pv.Ability.IsEmpty()) return;
	const FVector P = Project(M->UnitHead(Pv.Target) + FVector(0, 0, 70));
	if (P.Z <= 0.f) return;
	const float s = UIScale;
	const FVector2D Sz = Measure(Pv.Ability, Serif(), 28.f * s);
	const float W = Sz.X + 90.f * s, H = Sz.Y + 16.f * s, X = P.X - W * .5f, Y = P.Y - H - 40.f * s;
	const FLinearColor Pale(.86f, .85f, .82f, .62f);
	FadeH(X, Y, W * .5f, H, Pale, .25f, .62f);
	FadeH(X + W * .5f, Y, W * .5f, H, Pale, .62f, .25f);
	Tri(FVector2D(P.X - 12 * s, Y + H), FVector2D(P.X + 4 * s, Y + H), FVector2D(P.X - 6 * s, Y + H + 14 * s), WithA(Pale, .55f));
	TxtCenter(Pv.Ability, P.X, Y + 7.f * s, Serif(), 28.f * s, FLinearColor(.25f, .24f, .22f, .9f), false);
}

// ------------------------------------------------------------------ turn timeline, down the left edge
void ASFHUD::DrawTimeline(ASFBattleManager* M, int32 Highlight)
{
	const sf::Battle& B = M->GetBattle();
	const int32 ActiveIdx = M->GetActive();
	if (ActiveIdx < 0 || M->GetState() == ESFState::Intro) return;
	const std::vector<int> Order = B.PredictOrder(ActiveIdx, 8);
	const float s = UIScale, RowH = 86.f * s, PW = 66.f * s, PH = 74.f * s;
	const float Bottom = Canvas->ClipY - 362.f * s;
	for (size_t k = 0; k < Order.size(); ++k)
	{
		const int32 Idx = Order[k];
		const sf::Unit& U = B.units[Idx];
		const float Y = Bottom - k * RowH, X = 34.f * s;
		const FLinearColor Team = U.team == sf::Team::Player ? Ally : Foe;
		if (Idx == Highlight || k == 0)
		{
			// gold glow behind the row, strongest for the unit you're looking at
			const float A = Idx == Highlight ? .75f : .35f;
			DrawRect(WithA(Gold, A * .8f), X - 6 * s, Y - 4 * s, 40 * s, PH + 8 * s);
			FadeH(X + 34 * s, Y - 4 * s, 260 * s, PH + 8 * s, Gold, A * .4f, 0.f);
		}
		TxtCenter(FString::FromInt(static_cast<int32>(k) + 1), X + 14 * s, Y + 6 * s, Sans(), 34.f * s, Idx == Highlight ? FLinearColor(1.f, .96f, .85f) : Team);
		Portrait(Idx, X + 44 * s, Y, PW, PH);
		DrawRect(Team * .8f, X + 44 * s, Y + PH - 5 * s, PW, 5 * s);
	}
}

// ------------------------------------------------------------------ height, top right
void ASFHUD::DrawHeight(ASFBattleManager* M)
{
	const int32 Hx = M->GetHoverX(), Hz = M->GetHoverZ();
	if (!sf::Battle::InBounds(Hx, Hz) || M->GetState() == ESFState::Intro) return;
	const sf::Tile& T = M->GetBattle().tiles[Hz][Hx];
	const float s = UIScale, SW = Canvas->ClipX;
	const float R = SW - 70.f * s;
	const FString Num = FString::FromInt(T.h);
	const FVector2D Nz = Measure(Num, Serif(), 104.f * s);
	Outlined(Num, R - Nz.X, 34.f * s, Serif(), 104.f * s, HeightGreen);
	TxtRight(TEXT("Height"), R - Nz.X - 40.f * s, 92.f * s, Serif(), 30.f * s, Parch);
	Hair(SW - 520.f * s, 156.f * s, 520.f * s, 0.f, .55f, Parch);
	FString Info = ASFBattleManager::TerrainName(M->TerrainAt(Hx, Hz));
	if (T.tree) Info += TEXT("  \u00B7  Tree");
	else if (T.crystal) Info += TEXT("  \u00B7  Crystal");
	else if (T.blocked) Info += TEXT("  \u00B7  Impassable");
	TxtRight(Info, R, 166.f * s, Serif(), 24.f * s, ParchDim);
	FLinearColor FieldCol = Parch;
	const FString FieldText = M->FieldLabel(Hx, Hz, FieldCol);
	if (!FieldText.IsEmpty()) Outlined(FieldText, R - Measure(FieldText, Serif(), 24.f * s).X, 198.f * s, Serif(), 24.f * s, FieldCol);
}

// ------------------------------------------------------------------ unit panel
void ASFHUD::DrawUnitPanel(ASFBattleManager* M, int32 UnitIdx, float X, float Y, bool bMirror)
{
	const sf::Battle& B = M->GetBattle();
	if (UnitIdx < 0 || UnitIdx >= static_cast<int32>(B.units.size())) return;
	const sf::Unit& U = B.units[UnitIdx];
	const float s = UIScale, W = 680.f * s, H = 210.f * s, PortW = 176.f * s;
	const FLinearColor Team = U.team == sf::Team::Player ? Ally : Foe;

	// charcoal panel, darkest behind the text, fading away from the portrait
	if (bMirror) FadeH(X, Y, W - PortW, H, Ink, .45f, .86f);
	else FadeH(X + PortW, Y, W - PortW, H, Ink, .86f, .45f);
	const FLinearColor TeamWash = U.team == sf::Team::Player ? FLinearColor(.1f, .25f, .55f) : FLinearColor(.45f, .1f, .08f);
	if (bMirror) FadeH(X, Y, (W - PortW) * .6f, H * .42f, TeamWash, 0.f, .35f);
	else FadeH(X + PortW, Y, (W - PortW) * .6f, H * .42f, TeamWash, .35f, 0.f);
	Hair(X, Y, W, bMirror ? 0.f : .6f, bMirror ? .6f : 0.f, Parch);

	const float PortX = bMirror ? X + W - PortW : X;
	GFlipPortrait = bMirror;
	Portrait(UnitIdx, PortX, Y - 22.f * s, PortW, H + 22.f * s);
	GFlipPortrait = false;
	if (bMirror && U.name == "Grub" && !M->GetPreview().bValid)
	{
		TxtRight(TEXT("Shift   View outfit"), X + W, Y - 52*s, Sans(), 18*s, Parch);
		if (GetOwningPlayerController() && GetOwningPlayerController()->IsInputKeyDown(EKeys::LeftShift))
		{
			if (UTexture2D* Sheet = PanelArt(TEXT("Concepts/grub_turnaround")))
			{
				DrawRect(GoldDeep, X + W - 486*s, Y - 390*s, 486*s, 326*s);
				DrawTexture(Sheet, X + W - 483*s, Y - 387*s, 480*s, 320*s, 0, 0, 1, 1);
			}
		}
	}
	Outlined(U.team == sf::Team::Player ? TEXT("Ally") : TEXT("Enemy"), PortX + 10.f * s, Y + H - 36.f * s, Sans(), 26.f * s, Team);

	const float CX = bMirror ? X + 18.f * s : X + PortW + 22.f * s; // content left edge
	const float CW = W - PortW - 40.f * s;
	UFont* Sf = Serif();
	Txt(HudStr(U.name), CX, Y + 8.f * s, Sf, 40.f * s, Parch);
	TxtRight(HudStr(U.label), CX + CW, Y + 18.f * s, Sans(), 22.f * s, Team);

	// HP and MP side by side, values in the serif like the remaster
	const float Col = CW * .5f - 10.f * s;
	auto Stat = [&](const TCHAR* Label, int32 Cur, int32 Max, float Sx, const FLinearColor& A, const FLinearColor& Bc) {
		Txt(Label, Sx, Y + 62.f * s, Sf, 32.f * s, Parch);
		TxtRight(FString::Printf(TEXT("%d/%d"), Cur, Max), Sx + Col, Y + 60.f * s, Sf, 36.f * s, Parch);
		Bar(Sx, Y + 104.f * s, Col, 10.f * s, Max > 0 ? static_cast<float>(Cur) / Max : 0.f, A, Bc);
	};
	Stat(TEXT("HP"), U.hp, U.hpMax, CX, HpA, HpB);
	if (U.mpMax > 0) Stat(TEXT("MP"), U.mp, U.mpMax, CX + Col + 20.f * s, MpA, MpB);

	// CT, then a small inset of the stats that decide fights
	const int32 Ct = FMath::Clamp(FMath::RoundToInt(U.ct), 0, 100);
	Txt(TEXT("CT"), CX, Y + 128.f * s, Sf, 32.f * s, Parch);
	Bar(CX + 52.f * s, Y + 143.f * s, Col - 120.f * s, 9.f * s, Ct / 100.f, CtA, CtB);
	TxtRight(FString::FromInt(Ct), CX + Col, Y + 126.f * s, Sf, 34.f * s, Parch);
	const float IX = CX + Col + 20.f * s;
	DrawRect(FLinearColor(0.f, 0.f, 0.f, .35f), IX, Y + 130.f * s, Col, 36.f * s);
	Txt(FString::Printf(TEXT("PA %d    MA %d    Sp %d"), U.pa, U.ma, sf::Battle::EffSpd(U)), IX + 12.f * s, Y + 137.f * s, Sans(), 20.f * s, ParchDim);

	// job line
	Hair(CX, Y + 174.f * s, CW, .35f, 0.f, Parch);
	Diamond(CX + 10.f * s, Y + 192.f * s, 8.f * s, WithA(ClassColor(U.cls) * 1.4f, 1.f));
	Txt(M->SkillsetName(U.cls), CX + 28.f * s, Y + 178.f * s, Sf, 25.f * s, Parch);
	TxtRight(FString::Printf(TEXT("Move %d   Jump %d"), U.move, U.jump), CX + CW, Y + 182.f * s, Sans(), 19.f * s, ParchDim);
}

// ------------------------------------------------------------------ the damage chevron between the two panels
void ASFHUD::DrawChevron(ASFBattleManager* M, float X0, float X1, float Y, float H)
{
	const FSFPreview& Pv = M->GetPreview();
	const float s = UIScale, Tip = 34.f * s, Mid = Y + H * .5f;
	const FLinearColor Fill(.05f, .055f, .06f, .9f);
	// a six-sided plate pointing at the target
	const FVector2D A(X0, Y), Bp(X1 - Tip, Y), C(X1 + Tip * .4f, Mid), D(X1 - Tip, Y + H), E(X0, Y + H), F(X0 + Tip * .6f, Mid);
	const FVector2D Ctr((X0 + X1) * .5f, Mid);
	const FVector2D Pts[6] = {A, Bp, C, D, E, F};
	for (int32 i = 0; i < 6; ++i) Tri(Ctr, Pts[i], Pts[(i + 1) % 6], Fill);
	const FLinearColor Edge(.78f, .72f, .58f, .8f);
	for (int32 i = 0; i < 6; ++i) DrawLine(Pts[i].X, Pts[i].Y, Pts[(i + 1) % 6].X, Pts[(i + 1) % 6].Y, Edge, 1.5f * s);

	const float Cx = (X0 + X1) * .5f + 6.f * s;
	UFont* Sf = Serif();
	if (Pv.bBuff)
	{
		TxtCenter(TEXT("Protect"), Cx, Y + 70.f * s, Sf, 48.f * s, Parch);
		return;
	}
	// hit chance, with a little reticle
	const FString HitS = FString::Printf(TEXT("%d%%"), Pv.Hit);
	const float HitW = Measure(HitS, Sf, 34.f * s).X;
	const float Rx = Cx - (HitW + 34.f * s) * .5f;
	const FLinearColor HitC = Pv.Hit >= 80 ? Parch : Pv.Hit >= 50 ? Gold : Foe;
	const float Ry = Y + 30.f * s, Rr = 11.f * s;
	for (int32 i = 0; i < 16; ++i)
	{
		const float A0 = i / 16.f * 2.f * UE_PI, A1 = (i + 1) / 16.f * 2.f * UE_PI;
		DrawLine(Rx + FMath::Cos(A0) * Rr, Ry + FMath::Sin(A0) * Rr, Rx + FMath::Cos(A1) * Rr, Ry + FMath::Sin(A1) * Rr, ParchDim, 1.5f * s);
	}
	DrawLine(Rx - Rr - 4 * s, Ry, Rx + Rr + 4 * s, Ry, ParchDim, s);
	DrawLine(Rx, Ry - Rr - 4 * s, Rx, Ry + Rr + 4 * s, ParchDim, s);
	Txt(HitS, Rx + 22.f * s, Y + 10.f * s, Sf, 34.f * s, HitC);

	TxtCenter(FString::FromInt(Pv.Amount), Cx, Y + 52.f * s, Sf, 92.f * s, Pv.bHeal ? HpB : Parch);
	FString Under = Pv.bHeal ? TEXT("Restore") : TEXT("Damage");
	TxtCenter(Under, Cx, Y + 150.f * s, Sf, 30.f * s, Parch);
	FString Foot;
	if (Pv.Dir == TEXT("back")) Foot = TEXT("From behind!");
	else if (Pv.Dir == TEXT("side")) Foot = TEXT("From the side");
	if (Pv.Others > 0) Foot += FString::Printf(TEXT("%s+%d more"), Foot.IsEmpty() ? TEXT("") : TEXT("   "), Pv.Others);
	if (!Foot.IsEmpty()) TxtCenter(Foot, Cx, Y + 184.f * s, Sans(), 17.f * s, Gold);
}

// ------------------------------------------------------------------ command menu
void ASFHUD::DrawCommandMenu(ASFBattleManager* M)
{
	const TArray<FSFMenuEntry>& Menu = M->GetMenu();
	MenuRows.Reset();
	if (M->GetState() != ESFState::Menu || Menu.Num() == 0) return;
	const float s = UIScale;
	UFont* Sf = Serif();
	const int32 Depth = M->GetMenuDepth();
	const bool bAbilities = Depth == 2;
	const float W = (bAbilities ? 600.f : 320.f) * s, RowH = 54.f * s;
	const float X = (190.f + Depth * 36.f) * s, Y = 300.f * s + Depth * 26.f * s;

	// title, on a gold hairline
	Txt(M->GetMenuTitle(), X + 30.f * s, Y - 42.f * s, Sf, 28.f * s, Gold);
	Hair(X, Y - 6.f * s, W, .7f, 0.f, Gold);

	for (int32 i = 0; i < Menu.Num(); ++i)
	{
		const FSFMenuEntry& E = Menu[i];
		const float Ry = Y + i * RowH;
		const bool bSel = i == M->GetMenuSel() && !M->IsStatusOpen();
		MenuRows.Add(FBox2D(FVector2D(X, Ry), FVector2D(X + W, Ry + RowH)));
		FadeH(X, Ry + 2.f * s, W, RowH - 4.f * s, Ink, .82f, .15f);
		if (bSel)
		{
			FadeH(X, Ry + 2.f * s, W, RowH - 4.f * s, GoldDeep, .9f, 0.f);
			Hair(X, Ry + 2.f * s, W, .8f, 0.f, Gold);
			Hair(X, Ry + RowH - 3.f * s, W, .8f, 0.f, Gold);
			const float Bob = FMath::Sin(HudTime * 8.f) * 3.f * s;
			const float Cy = Ry + RowH * .5f;
			Tri(FVector2D(X - 26 * s + Bob, Cy - 10 * s), FVector2D(X - 26 * s + Bob, Cy + 10 * s), FVector2D(X - 8 * s + Bob, Cy), Gold);
		}
		const FLinearColor C = E.bEnabled ? Parch : Grey;
		// the ability's icon, when its art exists
		float LabelX = X + 30.f * s;
		const FString IconId = E.Action.StartsWith(TEXT("ab:")) ? E.Action.Mid(3) : E.Action.StartsWith(TEXT("buy:")) ? E.Action.Mid(4) : E.Action == TEXT("attack") ? FString(TEXT("attack")) : FString();
		if (!IconId.IsEmpty())
		{
			if (UTexture2D* Ic = PaintedIcon(IconId, E.Lv))
			{
				const float Is = RowH - 12.f * s;
				DrawTexture(Ic, X + 24.f * s, Ry + 6.f * s, Is, Is, 0.f, 0.f, 1.f, 1.f, E.bEnabled ? FLinearColor::White : FLinearColor(.38f, .38f, .38f, 1.f), BLEND_Translucent);
				LabelX = X + 24.f * s + Is + 12.f * s;
			}
		}
		Txt(E.Label, LabelX, Ry + 9.f * s, Sf, 32.f * s, C);
		if (bAbilities)
		{
			for (int32 p = 0; p < 3; ++p)
				Diamond(X + W - 175.f * s + p * 20.f * s, Ry + RowH * .5f, 7.f * s,
					p < E.Lv ? Gold : p < E.MaxLv ? FLinearColor(.5f, .48f, .42f, 1.f) : FLinearColor(.25f, .24f, .22f, .6f));
			TxtRight(E.Mp > 0 ? FString::Printf(TEXT("%d %s"), E.Mp, E.Action.StartsWith(TEXT("buy:")) ? TEXT("JP") : TEXT("MP")) : TEXT("-"), X + W - 20.f * s, Ry + 13.f * s, Sans(), 22.f * s, E.bEnabled ? MpB : Grey);
		}
		else if (E.Action == TEXT("act") || E.Action == TEXT("skills"))
			TxtRight(TEXT("\u203A"), X + W - 24.f * s, Ry + 6.f * s, Sf, 34.f * s, C);
	}

	// ability description under the list
	if (bAbilities && Menu.IsValidIndex(M->GetMenuSel()) && !Menu[M->GetMenuSel()].Desc.IsEmpty())
	{
		const FString& Desc = Menu[M->GetMenuSel()].Desc;
		const float DY = Y + Menu.Num() * RowH + 14.f * s;
		const FVector2D Sz = Measure(Desc, Sf, 24.f * s);
		FadeH(X, DY, FMath::Max(W, Sz.X + 60.f * s), Sz.Y + 20.f * s, Ink, .85f, .1f);
		Hair(X, DY, W, .5f, 0.f, Parch);
		Txt(Desc, X + 24.f * s, DY + 10.f * s, Sf, 24.f * s, Parch);
	}
}

// ------------------------------------------------------------------ Status (full stats of the active unit)
void ASFHUD::DrawStatus(ASFBattleManager* M)
{
	const sf::Battle& B = M->GetBattle();
	const int32 Idx = M->GetActive();
	if (Idx < 0) return;
	const sf::Unit& U = B.units[Idx];
	const float s = UIScale, SW = Canvas->ClipX, SH = Canvas->ClipY;
	UFont* Sf = Serif();
	const float W = 760.f * s, H = (U.spells.size() > 3 ? 595.f : 470.f) * s, X = SW * .5f - W * .5f, Y = SH * .5f - H * .5f - 80.f * s;
	DrawRect(FLinearColor(0.f, 0.f, 0.f, .35f), 0.f, 0.f, SW, SH);
	FadeV(X, Y, W, H, WithA(Ink, .95f), WithA(Ink, .88f));
	Hair(X, Y, W, .1f, .7f, Gold);
	Hair(X, Y + H, W, .7f, .1f, Gold);
	Portrait(Idx, X + 30.f * s, Y + 30.f * s, 150.f * s, 180.f * s);
	Txt(HudStr(U.name), X + 210.f * s, Y + 30.f * s, Sf, 46.f * s, Parch);
	Txt(HudStr(U.label) + TEXT("  \u00B7  ") + M->SkillsetName(U.cls), X + 212.f * s, Y + 86.f * s, Sf, 26.f * s, Gold);
	const TCHAR* Names[9] = {TEXT("HP"), TEXT("MP"), TEXT("PA"), TEXT("MA"), TEXT("Def"), TEXT("M.Def"), TEXT("Speed"), TEXT("Move"), TEXT("Jump")};
	const FString Vals[9] = {FString::Printf(TEXT("%d/%d"), U.hp, U.hpMax), FString::Printf(TEXT("%d/%d"), U.mp, U.mpMax), FString::FromInt(U.pa), FString::FromInt(U.ma),
		FString::FromInt(U.def), FString::FromInt(U.mdef), FString::FromInt(sf::Battle::EffSpd(U)), FString::FromInt(U.move), FString::FromInt(U.jump)};
	for (int32 i = 0; i < 9; ++i)
	{
		const float Cx = X + 210.f * s + (i % 3) * 180.f * s, Ry = Y + 136.f * s + (i / 3) * 44.f * s;
		Txt(Names[i], Cx, Ry, Sf, 24.f * s, ParchDim);
		TxtRight(Vals[i], Cx + 160.f * s, Ry - 2.f * s, Sf, 28.f * s, Parch);
	}
	Hair(X + 30.f * s, Y + 280.f * s, W - 60.f * s, .5f, 0.f, Parch);
	Txt(FString::Printf(TEXT("Abilities    %d JP"), U.job.jp), X + 30.f * s, Y + 292.f * s, Sf, 26.f * s, Gold);
	float Ry = Y + 330.f * s;
	int32 ArtCount = 0;
	for (const std::string& Id : U.spells)
	{
		if (sf::Battlefield(Id)) { if (B.SpellLv(U,Id)) ++ArtCount; continue; }
		const sf::Resolved R = B.AbFor(U, Id);
		if (!R.lv) continue;
		if (UTexture2D* Ic = PaintedIcon(HudStr(Id), R.lv)) DrawTexture(Ic, X + 40.f * s, Ry, 28.f * s, 28.f * s, 0.f, 0.f, 1.f, 1.f, FLinearColor::White, BLEND_Translucent);
		Txt(HudStr(R.name), X + 76.f * s, Ry, Sf, 24.f * s, Parch);
		for (int32 p = 0; p < 3; ++p) Diamond(X + 300.f * s + p * 18.f * s, Ry + 13.f * s, 6.f * s, p < R.lv ? Gold : p < R.maxLv ? FLinearColor(.5f, .48f, .42f, 1.f) : FLinearColor(.25f, .24f, .22f, .6f));
		Ry += (U.spells.size() > 3 ? 27.f : 32.f) * s;
	}
	if (ArtCount) Txt(FString::Printf(TEXT("Field Arts    %d / 8"),ArtCount), X + 420.f*s,Y+250.f*s,Sf,22.f*s,Gold);
	Txt(TEXT("Status"), X + 420.f * s, Y + 292.f * s, Sf, 26.f * s, Gold);
	FString St;
	if (U.st.prison) St += TEXT("Frozen  ");
	if (U.st.burn > 0) St += FString::Printf(TEXT("Burn (%d)  "), U.st.burn);
	if (U.st.slow > 0) St += FString::Printf(TEXT("Slow (%d)  "), U.st.slow);
	if (U.st.protect > 0) St += FString::Printf(TEXT("Protect (%d)  "), U.st.protect);
	if (U.st.regen > 0) St += FString::Printf(TEXT("Regen (%d)  "), U.st.regen);
	Txt(St.IsEmpty() ? FString(TEXT("Normal")) : St, X + 430.f * s, Y + 330.f * s, Sf, 24.f * s, Parch);
	TxtCenter(TEXT("Enter or Esc to close"), X + W * .5f, Y + H - 34.f * s, Sans(), 17.f * s, ParchDim);
}

// ------------------------------------------------------------------ facing arrows around the active unit
void ASFHUD::DrawFacing(ASFBattleManager* M)
{
	const sf::Battle& B = M->GetBattle();
	const int32 Idx = M->GetActive();
	if (Idx < 0) return;
	const sf::Unit& U = B.units[Idx];
	const FVector Base = M->TileTop(U.x, U.z) + FVector(0, 0, 6);
	if (Project(Base).Z <= 0.f) return;
	const float s = UIScale;
	for (int32 i = 0; i < 4; ++i)
	{
		const FIntPoint D = ASFBattleManager::FacingDir(i);
		const FVector P = Project(Base + FVector(D.X, D.Y, 0) * 95.f), Q = Project(Base + FVector(D.X, D.Y, 0) * 55.f);
		if (P.Z <= 0.f || Q.Z <= 0.f) continue;
		const FVector2D Tip(P.X, P.Y), Back(Q.X, Q.Y);
		const FVector2D Dir = Tip - Back;
		if (Dir.IsNearlyZero()) continue;
		const bool bSel = i == M->GetFacingIndex();
		const FVector2D Perp = FVector2D(-Dir.Y, Dir.X).GetSafeNormal() * (bSel ? 22.f : 15.f) * s;
		Tri(Tip + Dir.GetSafeNormal() * 4.f * s, Back + Perp * 1.2f, Back - Perp * 1.2f, FLinearColor(0.f, 0.f, 0.f, .5f));
		Tri(Tip, Back + Perp, Back - Perp, bSel ? FLinearColor(1.f, .82f, .35f, .95f) : FLinearColor(.85f, .82f, .72f, .55f));
	}
}

// ------------------------------------------------------------------ key hints along the bottom edge
void ASFHUD::DrawKeys(ASFBattleManager* M)
{
	if (M->GetState() == ESFState::Intro || M->GetState() == ESFState::Over) return;
	const float s = UIScale, SW = Canvas->ClipX, Y = Canvas->ClipY - 38.f * s;
	UFont* Sf = Serif();
	const FLinearColor L(.9f, .88f, .82f, .85f);
	float X = 40.f * s, Kw = 0.f;
	KeyCap(TEXT("Esc"), X, Y, Kw);
	X += Kw + 10.f * s;
	Txt(TEXT("Back"), X, Y + 1.f * s, Sf, 26.f * s, L);
	X += Measure(TEXT("Back"), Sf, 26.f * s).X + 34.f * s;
	KeyCap(TEXT("W"), X, Y, Kw);
	X += Kw + 10.f * s;
	Txt(TEXT("Wait"), X, Y + 1.f * s, Sf, 26.f * s, L);

	// right side, laid out from the right edge inwards
	struct FHint { const TCHAR* Keys[2]; const TCHAR* Label; };
	const FHint Hints[3] = {{{TEXT("Enter"), nullptr}, TEXT("Confirm")}, {{TEXT("Q"), TEXT("E")}, TEXT("Rotate")}, {{TEXT("Wheel"), nullptr}, TEXT("Zoom")}};
	float R = SW - 40.f * s;
	for (const FHint& Hn : Hints)
	{
		const float Lw = Measure(Hn.Label, Sf, 26.f * s).X;
		R -= Lw;
		Txt(Hn.Label, R, Y + 1.f * s, Sf, 26.f * s, L);
		R -= 10.f * s;
		for (int32 k = 1; k >= 0; --k)
		{
			if (!Hn.Keys[k]) continue;
			const float Est = FMath::Max(30.f * s, Measure(Hn.Keys[k], Sans(), 15.f * s).X + 16.f * s);
			R -= Est;
			KeyCap(Hn.Keys[k], R, Y, Kw);
			R -= 6.f * s;
		}
		R -= 34.f * s;
	}
}

// ------------------------------------------------------------------ banners
void ASFHUD::DrawBanner(ASFBattleManager* M)
{
	const float BA = M->GetBannerAge();
	if (M->GetBanner().IsEmpty() || BA >= 2.2f) return;
	const float A = BA < 0.f ? 1.f : FMath::Clamp(BA < .25f ? BA / .25f : 1.f - (BA - 1.7f) / .5f, 0.f, 1.f);
	const float s = UIScale, SW = Canvas->ClipX, SH = Canvas->ClipY;
	UFont* Sf = Serif();
	const FVector2D Tz = Measure(M->GetBanner(), Sf, 84.f * s);
	const float H = Tz.Y + 80.f * s, Y = SH * .34f;
	FadeH(0.f, Y, SW * .5f, H, Ink, 0.f, .82f * A);
	FadeH(SW * .5f, Y, SW * .5f, H, Ink, .82f * A, 0.f);
	Hair(SW * .15f, Y, SW * .35f, 0.f, .7f * A, Gold);
	Hair(SW * .5f, Y, SW * .35f, .7f * A, 0.f, Gold);
	Hair(SW * .15f, Y + H, SW * .35f, 0.f, .7f * A, Gold);
	Hair(SW * .5f, Y + H, SW * .35f, .7f * A, 0.f, Gold);
	TxtCenter(M->GetBanner(), SW * .5f, Y + 8.f * s, Sf, 84.f * s, WithA(Gold, A));
	TxtCenter(M->GetBannerSub(), SW * .5f, Y + H - 44.f * s, Sf, 30.f * s, WithA(Parch, A));
}

// ------------------------------------------------------------------ campaign scenes
TArray<FString> ASFHUD::Wrap(const FString& Str, UFont* Font, float Px, float MaxW)
{
	TArray<FString> Words, Lines;
	Str.ParseIntoArray(Words, TEXT(" "));
	FString LineSoFar;
	for (const FString& Wd : Words)
	{
		const FString Try = LineSoFar.IsEmpty() ? Wd : LineSoFar + TEXT(" ") + Wd;
		if (!LineSoFar.IsEmpty() && Measure(Try, Font, Px).X > MaxW)
		{
			Lines.Add(LineSoFar);
			LineSoFar = Wd;
		}
		else LineSoFar = Try;
	}
	if (!LineSoFar.IsEmpty()) Lines.Add(LineSoFar);
	return Lines;
}

void ASFHUD::DrawTitle(ASFBattleManager* M)
{
	const float s = UIScale, SW = Canvas->ClipX, SH = Canvas->ClipY;
	const float A = FMath::Clamp(M->GetSceneAge() / .8f, 0.f, 1.f);
	FadeV(0.f, 0.f, SW, SH * .5f, WithA(Ink, .55f * A), WithA(Ink, .2f * A));
	FadeV(0.f, SH * .5f, SW, SH * .5f, WithA(Ink, .2f * A), WithA(Ink, .75f * A));
	UFont* Sf = Serif();
	const float Y = SH * .3f;
	Hair(SW * .2f, Y - 20.f * s, SW * .3f, 0.f, .8f * A, Gold);
	Hair(SW * .5f, Y - 20.f * s, SW * .3f, .8f * A, 0.f, Gold);
	TxtCenter(TEXT("SPLATFALL"), SW * .5f, Y, Sf, 150.f * s, WithA(Gold, A));
	Hair(SW * .2f, Y + 190.f * s, SW * .3f, 0.f, .8f * A, Gold);
	Hair(SW * .5f, Y + 190.f * s, SW * .3f, .8f * A, 0.f, Gold);
	TxtCenter(TEXT("Where spells land, the ground remembers"), SW * .5f, Y + 210.f * s, Sf, 34.f * s, WithA(Parch, A));
	if (M->GetSceneAge() > .6f)
	{
		const float Blink = .55f + .45f * FMath::Sin(HudTime * 3.f);
		TxtCenter(TEXT("Click or press Enter to begin"), SW * .5f, SH * .68f, Sf, 32.f * s, WithA(Parch, Blink));
	}
#if !UE_BUILD_SHIPPING
	TxtCenter(TEXT("F6    Music Room        F7    Sound Lab        F8    FX Lab"), SW * .5f, SH * .79f, Sans(), 23.f * s, WithA(Gold, A));
#endif
	TxtCenter(TEXT("Vertical slice  \u00B7  three chapters"), SW * .5f, SH - 70.f * s, Sans(), 20.f * s, WithA(ParchDim, .8f * A));
}

void ASFHUD::DrawStory(ASFBattleManager* M)
{
	const sf::StoryLine* L = M->GetStoryLine();
	if (!L) return;
	const float s = UIScale, SW = Canvas->ClipX, SH = Canvas->ClipY;
	UFont* Sf = Serif();
	const sf::Stage& St = M->GetStage();

	if (UTexture2D* Vista = PanelArt(TEXT("Backdrops/") + FString(UTF8_TO_TCHAR(St.id))))
	{
		const float H = SW * Vista->GetSizeY() / Vista->GetSizeX();
		DrawTexture(Vista, 0, 0, SW, H, 0, 0, 1, 1);
		FadeV(0, H * .68f, SW, H * .32f, WithA(Ink, 0.f), WithA(Ink, .78f));
		FadeV(0, H, SW, SH * .15f, WithA(Ink, .78f), WithA(Ink, 0.f));
	}
	// chapter heading, top left
	FadeH(0.f, 34.f * s, 720.f * s, 92.f * s, Ink, .8f, 0.f);
	Txt(FString(UTF8_TO_TCHAR(St.chapter)), 60.f * s, 40.f * s, Sans(), 22.f * s, Gold);
	Txt(FString(UTF8_TO_TCHAR(St.title)), 60.f * s, 66.f * s, Sf, 46.f * s, Parch);

	// the line types itself out
	const FString Full(UTF8_TO_TCHAR(L->text));
	const int32 Shown = FMath::Clamp(FMath::FloorToInt(M->GetSceneAge() * 48.f), 0, Full.Len());
	const bool bDone = Shown >= Full.Len();
	const int32 Sp = M->SpeakerUnit();
	const float BoxW = 1320.f * s, BoxH = 230.f * s, BX = SW * .5f - BoxW * .5f, BY = SH - BoxH - 60.f * s;
	FadeH(BX, BY, BoxW * .5f, BoxH, Ink, .25f, .88f);
	FadeH(BX + BoxW * .5f, BY, BoxW * .5f, BoxH, Ink, .88f, .25f);
	Hair(BX, BY, BoxW * .5f, 0.f, .7f, Gold);
	Hair(BX + BoxW * .5f, BY, BoxW * .5f, .7f, 0.f, Gold);
	Hair(BX, BY + BoxH, BoxW * .5f, 0.f, .5f, Gold);
	Hair(BX + BoxW * .5f, BY + BoxH, BoxW * .5f, .5f, 0.f, Gold);
	float TX = BX + 60.f * s, TW = BoxW - 120.f * s;
	const float Px = 34.f * s;
	if (Sp >= 0)
	{
		const sf::Unit& U = M->GetBattle().units[Sp];
		const float PortW = 188.f * s;
		Portrait(Sp, BX + 40.f * s, BY - 40.f * s, PortW, BoxH + 40.f * s);
		TX = BX + 40.f * s + PortW + 36.f * s;
		TW = BX + BoxW - 60.f * s - TX;
		Txt(HudStr(U.name), TX, BY + 18.f * s, Sf, 40.f * s, U.team == sf::Team::Player ? Ally : Foe);
		const TArray<FString> Lines = Wrap(Full, Sf, Px, TW);
		int32 Left = Shown;
		float Y = BY + 76.f * s;
		for (const FString& Ln : Lines)
		{
			if (Left <= 0) break;
			Txt(Ln.Left(Left), TX, Y, Sf, Px, Parch);
			Left -= Ln.Len() + 1;
			Y += Px * 1.3f;
		}
	}
	else
	{
		// narration: centred, softer
		const TArray<FString> Lines = Wrap(Full, Sf, Px, TW);
		int32 Left = Shown;
		float Y = BY + BoxH * .5f - Lines.Num() * Px * .65f;
		for (const FString& Ln : Lines)
		{
			if (Left <= 0) break;
			const FString Part = Ln.Left(Left);
			Txt(Part, SW * .5f - Measure(Ln, Sf, Px).X * .5f, Y, Sf, Px, ParchDim);
			Left -= Ln.Len() + 1;
			Y += Px * 1.3f;
		}
	}
	if (bDone) Diamond(BX + BoxW - 50.f * s, BY + BoxH - 34.f * s + FMath::Sin(HudTime * 5.f) * 4.f * s, 9.f * s, Gold);
	TxtRight(TEXT("Click / Enter: next     Esc: skip"), BX + BoxW - 80.f * s, BY + BoxH + 14.f * s, Sans(), 18.f * s, WithA(ParchDim, .7f));
}

void ASFHUD::DrawResults(ASFBattleManager* M)
{
	const FSFResults& R = M->GetResults();
	const float s = UIScale, SW = Canvas->ClipX, SH = Canvas->ClipY;
	const float A = FMath::Clamp(M->GetSceneAge() / .5f, 0.f, 1.f);
	UFont* Sf = Serif();
	FadeV(0.f, 0.f, SW, SH, WithA(Ink, .55f * A), WithA(Ink, .8f * A));
	const sf::Stage& St = M->GetStage();
	const float CX = SW * .5f;
	float Y = SH * .16f;
	if (UTexture2D* Vista = PanelArt(TEXT("Backdrops/") + FString(UTF8_TO_TCHAR(St.id))))
	{
		const float H = SW * Vista->GetSizeY() / Vista->GetSizeX();
		DrawTexture(Vista, 0, 0, SW, H, 0, 0, 1, 1, WithA(FLinearColor::White, .32f * A));
	}
	const float PW = FMath::Min(192*s, FMath::Max(0.f, CX - 395*s));
	int32 Slot = 0;
	for (const sf::Unit& Unit : M->GetBattle().units)
	{
		if ((Unit.team == sf::Team::Player) != R.bVictory || Slot >= 4 || PW < 70*s) continue;
		const FString Key = TEXT("Portraits/Expressions/") + HudStr(Unit.name) + TEXT("_win");
		if (UTexture2D* Face = PanelArt(Key))
		{
			const float X = Slot % 2 ? CX + 360*s : CX - 360*s - PW;
			const float H = PW * Face->GetSizeY() / Face->GetSizeX();
			DrawTexture(Face, X, SH*.31f + (Slot/2)*260*s, PW, H, 0, 0, 1, 1, WithA(FLinearColor::White, A));
			++Slot;
		}
	}
	const FString Head = R.bEnding ? TEXT("THE END") : R.bVictory ? TEXT("VICTORY") : TEXT("DEFEAT");
	TxtCenter(Head, CX, Y, Sf, 110.f * s, WithA(R.bVictory ? Gold : Foe, A));
	Y += 140.f * s;
	TxtCenter(FString::Printf(TEXT("%s  \u00B7  %s"), UTF8_TO_TCHAR(St.chapter), UTF8_TO_TCHAR(St.title)), CX, Y, Sf, 34.f * s, WithA(Parch, A));
	Y += 70.f * s;
	Hair(CX - 360.f * s, Y, 360.f * s, 0.f, .7f * A, Gold);
	Hair(CX, Y, 360.f * s, .7f * A, 0.f, Gold);
	Y += 24.f * s;
	auto Row = [&](const TCHAR* Label, const FString& Value) {
		Txt(Label, CX - 320.f * s, Y, Sf, 32.f * s, WithA(ParchDim, A));
		TxtRight(Value, CX + 320.f * s, Y, Sf, 32.f * s, WithA(Parch, A));
		Y += 48.f * s;
	};
	Row(TEXT("Turns taken"), FString::FromInt(R.Turns));
	Row(TEXT("Damage dealt"), FString::FromInt(R.Dealt));
	Row(TEXT("Damage taken"), FString::FromInt(R.Taken));
	Row(TEXT("Healing"), FString::FromInt(R.Healed));
	Row(TEXT("Party knocked out"), FString::FromInt(R.Fallen));
	if (R.LevelUps.Num() > 0)
	{
		Y += 14.f * s;
		for (const FString& Lu : R.LevelUps)
		{
			TxtCenter(Lu, CX, Y, Sf, 28.f * s, WithA(Gold, A));
			Y += 38.f * s;
		}
	}
	if (R.bEnding)
	{
		Y += 20.f * s;
		TxtCenter(TEXT("Thanks for playing the Splatfall demo."), CX, Y, Sf, 32.f * s, WithA(Parch, A));
	}
	if (M->GetSceneAge() > .8f)
	{
		const FString Next = R.bEnding ? TEXT("Click or press Enter to return to the title")
			: R.bVictory ? FString::Printf(TEXT("Click or press Enter for %s"), UTF8_TO_TCHAR(sf::Stages()[FMath::Min(M->GetStageIndex() + 1, M->GetStageCount() - 1)].chapter))
						 : TEXT("Click or press Enter to try again");
		const float Blink = .55f + .45f * FMath::Sin(HudTime * 3.f);
		TxtCenter(Next, CX, SH - 120.f * s, Sf, 30.f * s, WithA(Parch, Blink));
	}
}
