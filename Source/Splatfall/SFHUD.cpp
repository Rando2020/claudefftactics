#include "SFHUD.h"

#include "CanvasItem.h"
#include "Engine/Canvas.h"
#include "Engine/Engine.h"
#include "Engine/Font.h"
#include "EngineUtils.h"
#include "RenderUtils.h"
#include "SFBattleManager.h"

namespace
{
FString HudStr(const std::string& In) { return FString(UTF8_TO_TCHAR(In.c_str())); }

// palette: Final Fantasy Tactics windows are deep blue gradients with a pale cream frame
const FLinearColor WinTop(.03f, .06f, .24f), WinBottom(.13f, .24f, .55f);
const FLinearColor Frame(.95f, .9f, .74f), FrameDark(.02f, .03f, .1f);
const FLinearColor Cream(.97f, .95f, .88f), Gold(1.f, .84f, .42f), Dim(.62f, .66f, .8f), Grey(.5f, .52f, .6f);
const FLinearColor Ally(.45f, .9f, 1.f), Foe(1.f, .45f, .4f);
const FLinearColor HpCol(.35f, .95f, .45f), MpCol(.4f, .65f, 1.f), CtCol(1.f, .82f, .3f);

FLinearColor ClassColor(const std::string& Cls)
{
	if (Cls == "knight") return FLinearColor(.35f, .5f, .9f);
	if (Cls == "mage") return FLinearColor(.55f, .3f, .85f);
	if (Cls == "cleric") return FLinearColor(.95f, .85f, .5f);
	if (Cls == "goblin") return FLinearColor(.35f, .7f, .3f);
	if (Cls == "brute") return FLinearColor(.75f, .35f, .25f);
	if (Cls == "hexer") return FLinearColor(.45f, .2f, .6f);
	return FLinearColor(.5f, .5f, .6f);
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

// ------------------------------------------------------------------ building blocks
void ASFHUD::Window(float X, float Y, float W, float H, float Alpha)
{
	const float s = UIScale;
	DrawRect(FLinearColor(0.f, 0.f, 0.f, .35f * Alpha), X + 5.f * s, Y + 6.f * s, W, H); // drop shadow
	// vertical gradient in strips
	const int32 Strips = FMath::Clamp(FMath::RoundToInt(H / (6.f * s)), 4, 40);
	for (int32 i = 0; i < Strips; ++i)
	{
		const float K = (i + .5f) / Strips;
		FLinearColor C = FMath::Lerp(WinTop, WinBottom, K);
		C.A = Alpha;
		const float Y0 = Y + H * i / Strips, Y1 = Y + H * (i + 1) / Strips;
		DrawRect(C, X, Y0, W, Y1 - Y0 + .5f);
	}
	// frame: dark outline, cream band, dark inner line
	const float T = 2.f * s;
	DrawRect(FrameDark, X - T, Y - T, W + 2 * T, T);
	DrawRect(FrameDark, X - T, Y + H, W + 2 * T, T);
	DrawRect(FrameDark, X - T, Y, T, H);
	DrawRect(FrameDark, X + W, Y, T, H);
	DrawRect(Frame, X, Y, W, T);
	DrawRect(Frame, X, Y + H - T, W, T);
	DrawRect(Frame, X, Y, T, H);
	DrawRect(Frame, X + W - T, Y, T, H);
	FLinearColor In = FrameDark;
	In.A = .7f;
	DrawRect(In, X + T, Y + T, W - 2 * T, s);
	DrawRect(In, X + T, Y + T, s, H - 2 * T);
	// a soft highlight along the top, like the PS1 windows
	DrawRect(FLinearColor(1.f, 1.f, 1.f, .08f), X + T, Y + T + s, W - 2 * T, 3.f * s);
}

void ASFHUD::Txt(const FString& Str, float X, float Y, UFont* Font, float Scale, const FLinearColor& Color, bool bShadow)
{
	if (!Canvas || Str.IsEmpty()) return;
	FCanvasTextItem Item(FVector2D(X, Y), FText::FromString(Str), Font, Color);
	Item.Scale = FVector2D(Scale, Scale);
	if (bShadow) Item.EnableShadow(FLinearColor(0.f, 0.f, 0.f, .85f), FVector2D(1.5f * UIScale, 1.5f * UIScale));
	Canvas->DrawItem(Item);
}

void ASFHUD::TxtRight(const FString& Str, float RightX, float Y, UFont* Font, float Scale, const FLinearColor& Color)
{
	float W = 0.f, H = 0.f;
	GetTextSize(Str, W, H, Font, Scale);
	Txt(Str, RightX - W, Y, Font, Scale, Color);
}

void ASFHUD::TxtCenter(const FString& Str, float CenterX, float Y, UFont* Font, float Scale, const FLinearColor& Color)
{
	float W = 0.f, H = 0.f;
	GetTextSize(Str, W, H, Font, Scale);
	Txt(Str, CenterX - W * .5f, Y, Font, Scale, Color);
}

void ASFHUD::Outlined(const FString& Str, float X, float Y, UFont* Font, float Scale, const FLinearColor& Color)
{
	const float o = 2.f * UIScale;
	const FLinearColor Ink(0.f, 0.f, 0.f, Color.A);
	const FVector2D Offs[8] = {{-o, 0}, {o, 0}, {0, -o}, {0, o}, {-o, -o}, {o, o}, {-o, o}, {o, -o}};
	for (const FVector2D& Of : Offs) Txt(Str, X + Of.X, Y + Of.Y, Font, Scale, Ink, false);
	Txt(Str, X, Y, Font, Scale, Color, false);
}

void ASFHUD::Bar(float X, float Y, float W, float H, float Pct, const FLinearColor& Fill)
{
	DrawRect(FLinearColor(0.f, 0.f, 0.f, .8f), X - 1.f, Y - 1.f, W + 2.f, H + 2.f);
	DrawRect(FLinearColor(.08f, .08f, .14f, 1.f), X, Y, W, H);
	const float Fw = W * FMath::Clamp(Pct, 0.f, 1.f);
	DrawRect(Fill, X, Y, Fw, H);
	DrawRect(FLinearColor(1.f, 1.f, 1.f, .35f), X, Y, Fw, FMath::Max(1.f, H * .3f));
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

// The pointing gauntlet cursor, bobbing like the original.
void ASFHUD::Hand(float X, float Y)
{
	const float s = UIScale;
	X += FMath::Sin(HudTime * 9.f) * 3.f * s;
	auto Box = [this, s](float Bx, float By, float Bw, float Bh, const FLinearColor& C) {
		DrawRect(FrameDark, Bx - s, By - s, Bw + 2 * s, Bh + 2 * s);
		DrawRect(C, Bx, By, Bw, Bh);
	};
	const FLinearColor Glove(.96f, .96f, .93f), Shade(.72f, .74f, .8f), Cuff(.85f, .65f, .25f);
	Box(X - 34 * s, Y - 7 * s, 7 * s, 14 * s, Cuff);              // cuff
	Box(X - 27 * s, Y - 8 * s, 15 * s, 16 * s, Glove);            // palm
	Box(X - 13 * s, Y - 7 * s, 22 * s, 5 * s, Glove);             // index finger, pointing
	Box(X - 13 * s, Y - 1 * s, 10 * s, 4 * s, Shade);             // curled fingers
	Box(X - 13 * s, Y + 4 * s, 9 * s, 4 * s, Shade);
	Box(X - 23 * s, Y + 7 * s, 8 * s, 4 * s, Glove);              // thumb
}

// ------------------------------------------------------------------ main
void ASFHUD::DrawHUD()
{
	Super::DrawHUD();
	ASFBattleManager* M = Manager();
	if (!M || !Canvas || !GEngine) return;
	UIScale = Canvas->ClipY / 1080.f;
	HudTime += GetWorld() ? GetWorld()->GetDeltaSeconds() : 1.f / 60.f;

	DrawWorldOverlays(M);
	if (M->IsFacing()) DrawFacing(M);
	DrawTileInfo(M);
	DrawTurnOrder(M);

	const int32 ActiveIdx = M->GetActive();
	const sf::Battle& B = M->GetBattle();
	const float s = UIScale, SW = Canvas->ClipX, SH = Canvas->ClipY;
	if (ActiveIdx >= 0 && ActiveIdx < static_cast<int32>(B.units.size())) DrawUnitPanel(M, ActiveIdx, 40 * s, SH - 210 * s, false);

	// right panel: the preview target, or whoever is under the cursor
	int32 Other = -1;
	if (M->GetPreview().bValid) Other = M->GetPreview().Target;
	else if (sf::Battle::InBounds(M->GetHoverX(), M->GetHoverZ()))
	{
		if (const sf::Unit* U = B.UnitAt(M->GetHoverX(), M->GetHoverZ()))
			if (U->alive && U->id != ActiveIdx) Other = U->id;
	}
	if (Other >= 0) DrawUnitPanel(M, Other, SW - 560 * s, SH - 210 * s, true);
	if (M->GetPreview().bValid) DrawPreview(M);

	DrawCommandMenu(M);
	if (M->IsStatusOpen()) DrawStatus(M);

	// prompt line, top centre
	const FString& Hint = M->GetHint();
	if (!Hint.IsEmpty() && M->GetState() != ESFState::Over)
	{
		UFont* Med = GEngine->GetMediumFont();
		float Tw = 0.f, Th = 0.f;
		GetTextSize(Hint, Tw, Th, Med, 1.1f * s);
		Window(SW * .5f - Tw * .5f - 22 * s, 22 * s, Tw + 44 * s, Th + 18 * s, .9f);
		Txt(Hint, SW * .5f - Tw * .5f, 31 * s, Med, 1.1f * s, Cream);
	}

	// recent events, faint, under the tile window
	const TArray<FString>& LogLines = M->GetLog();
	const int32 First = FMath::Max(0, LogLines.Num() - 4);
	for (int32 i = First; i < LogLines.Num(); ++i)
		Txt(LogLines[i], 42 * s, 150 * s + (i - First) * 20 * s, GEngine->GetSmallFont(), 1.05f * s, FLinearColor(.9f, .9f, 1.f, .55f + .1f * (i - First)));

	Txt(TEXT("Click / arrows + Enter   Esc back   Q/E rotate   Wheel zoom   W wait"), SW * .5f - 300 * s, SH - 26 * s, GEngine->GetSmallFont(), 1.f * s, FLinearColor(1.f, 1.f, 1.f, .45f));
	DrawBanner(M);
}

// ------------------------------------------------------------------ world overlays: small bars, status tags, damage numbers
void ASFHUD::DrawWorldOverlays(ASFBattleManager* M)
{
	const sf::Battle& B = M->GetBattle();
	const float s = UIScale;
	UFont* Small = GEngine->GetSmallFont();
	UFont* Big = GEngine->GetLargeFont();
	for (int32 i = 0; i < static_cast<int32>(B.units.size()); ++i)
	{
		const sf::Unit& U = B.units[i];
		if (!U.alive || !M->UnitVisible(i)) continue;
		const FVector P = Project(M->UnitHead(i));
		if (P.Z <= 0.f) continue;
		Bar(P.X - 22 * s, P.Y, 44 * s, 4 * s, static_cast<float>(U.hp) / U.hpMax, U.team == sf::Team::Player ? HpCol : Foe);
		FString StatusTags;
		if (U.st.burn > 0) StatusTags += TEXT("Burn ");
		if (U.st.slow > 0) StatusTags += TEXT("Slow ");
		if (U.st.protect > 0) StatusTags += TEXT("Protect ");
		if (U.st.regen > 0) StatusTags += TEXT("Regen ");
		if (!StatusTags.IsEmpty()) Txt(StatusTags, P.X - 22 * s, P.Y - 16 * s, Small, s, Gold);
		if (i == M->GetActive() && M->GetState() != ESFState::Animating)
		{
			// bobbing turn marker
			const float Yb = P.Y - 26 * s + FMath::Sin(HudTime * 5.f) * 4.f * s;
			Tri(FVector2D(P.X - 9 * s, Yb - 10 * s), FVector2D(P.X + 9 * s, Yb - 10 * s), FVector2D(P.X, Yb + 2 * s), Gold);
		}
	}
	// damage numbers bounce once and settle, like the original
	for (const FSFFloater& F : M->GetFloaters())
	{
		const FVector P = Project(F.World);
		if (P.Z <= 0.f) continue;
		const float T = F.Age;
		const float Bounce = T < .28f ? FMath::Sin(T / .28f * UE_PI) * 34.f : T < .45f ? FMath::Sin((T - .28f) / .17f * UE_PI) * 9.f : 0.f;
		const float A = T < 1.f ? 1.f : FMath::Max(0.f, 1.f - (T - 1.f) / .3f);
		FLinearColor C = F.Color;
		C.A = A;
		float Tw = 0.f, Th = 0.f;
		GetTextSize(F.Text, Tw, Th, Big, 1.25f * s);
		Outlined(F.Text, P.X - Tw * .5f, P.Y - 30 * s - Bounce * s, Big, 1.25f * s, C);
		if (!F.Sub.IsEmpty()) Outlined(F.Sub, P.X - Tw * .5f, P.Y - 52 * s - Bounce * s, Small, 1.1f * s, FLinearColor(1.f, .82f, .45f, A));
	}
}

// ------------------------------------------------------------------ command menu
void ASFHUD::DrawCommandMenu(ASFBattleManager* M)
{
	const TArray<FSFMenuEntry>& Menu = M->GetMenu();
	MenuRows.Reset();
	if (M->GetState() != ESFState::Menu || Menu.Num() == 0) return;
	const float s = UIScale;
	UFont* Big = GEngine->GetLargeFont();
	UFont* Med = GEngine->GetMediumFont();
	const int32 Depth = M->GetMenuDepth();
	const bool bAbilities = Depth == 2;
	const float W = (bAbilities ? 470.f : 250.f) * s, RowH = 46.f * s;
	const float X = (60.f + Depth * 40.f) * s, Y = 330.f * s + Depth * 20.f * s;
	const float H = Menu.Num() * RowH + 22.f * s;

	// title tab
	float Tw = 0.f, Th = 0.f;
	GetTextSize(M->GetMenuTitle(), Tw, Th, Med, 1.15f * s);
	Window(X, Y - Th - 22 * s, Tw + 36 * s, Th + 14 * s);
	Txt(M->GetMenuTitle(), X + 18 * s, Y - Th - 15 * s, Med, 1.15f * s, Gold);

	Window(X, Y, W, H);
	for (int32 i = 0; i < Menu.Num(); ++i)
	{
		const FSFMenuEntry& E = Menu[i];
		const float Ry = Y + 11 * s + i * RowH;
		const bool bSel = i == M->GetMenuSel() && !M->IsStatusOpen();
		MenuRows.Add(FBox2D(FVector2D(X, Ry), FVector2D(X + W, Ry + RowH)));
		if (bSel) DrawRect(FLinearColor(1.f, 1.f, 1.f, .1f), X + 6 * s, Ry + 2 * s, W - 12 * s, RowH - 4 * s);
		const FLinearColor C = E.bEnabled ? Cream : Grey;
		Txt(E.Label, X + 26 * s, Ry + 6 * s, Big, .82f * s, C);
		if (bAbilities)
		{
			// level pips and MP cost, right side
			for (int32 p = 0; p < 3; ++p)
				Diamond(X + W - 170 * s + p * 18 * s, Ry + RowH * .5f, 6 * s,
					p < E.Lv ? Gold : p < E.MaxLv ? FLinearColor(.4f, .45f, .65f, 1.f) : FLinearColor(.2f, .22f, .35f, .6f));
			TxtRight(E.Mp > 0 ? FString::Printf(TEXT("%d MP"), E.Mp) : TEXT("-"), X + W - 22 * s, Ry + 9 * s, Med, 1.05f * s, E.bEnabled ? MpCol : Grey);
		}
		else if (E.Action == TEXT("act") || E.Action == TEXT("skills"))
			Txt(TEXT(">"), X + W - 30 * s, Ry + 6 * s, Big, .82f * s, C);
		if (bSel) Hand(X - 2 * s, Ry + RowH * .5f);
	}

	// ability description under the list
	if (bAbilities && Menu.IsValidIndex(M->GetMenuSel()) && !Menu[M->GetMenuSel()].Desc.IsEmpty())
	{
		const FString& Desc = Menu[M->GetMenuSel()].Desc;
		float Dw = 0.f, Dh = 0.f;
		GetTextSize(Desc, Dw, Dh, Med, 1.f * s);
		const float Ww = FMath::Max(W, Dw + 40 * s);
		Window(X, Y + H + 14 * s, Ww, Dh + 22 * s);
		Txt(Desc, X + 20 * s, Y + H + 25 * s, Med, 1.f * s, Cream);
	}
}

// ------------------------------------------------------------------ unit status panel
void ASFHUD::DrawUnitPanel(ASFBattleManager* M, int32 UnitIdx, float X, float Y, bool bRightAligned)
{
	const sf::Battle& B = M->GetBattle();
	if (UnitIdx < 0 || UnitIdx >= static_cast<int32>(B.units.size())) return;
	const sf::Unit& U = B.units[UnitIdx];
	const float s = UIScale, W = 520 * s, H = 170 * s;
	UFont* Big = GEngine->GetLargeFont();
	UFont* Med = GEngine->GetMediumFont();
	UFont* Small = GEngine->GetSmallFont();
	Window(X, Y, W, H);

	// portrait: class colour plate with the job initial
	const float Px = bRightAligned ? X + W - 136 * s : X + 16 * s, Py = Y + 16 * s, Ps = 120 * s;
	const FLinearColor Cc = ClassColor(U.cls);
	for (int32 i = 0; i < 12; ++i)
	{
		const float K = i / 11.f;
		DrawRect(FMath::Lerp(Cc * .35f, Cc, 1.f - K), Px, Py + Ps * i / 12.f, Ps, Ps / 12.f + .5f);
	}
	DrawRect(Frame, Px, Py, Ps, 2 * s);
	DrawRect(Frame, Px, Py + Ps - 2 * s, Ps, 2 * s);
	DrawRect(Frame, Px, Py, 2 * s, Ps);
	DrawRect(Frame, Px + Ps - 2 * s, Py, 2 * s, Ps);
	TxtCenter(HudStr(U.label).Left(1), Px + Ps * .5f, Py + 18 * s, Big, 2.6f * s, FLinearColor(1.f, 1.f, 1.f, .92f));
	DrawRect(U.team == sf::Team::Player ? Ally : Foe, Px + 6 * s, Py + Ps - 12 * s, Ps - 12 * s, 4 * s);

	// name, job, and HP / MP / CT
	const float Tx = bRightAligned ? X + 22 * s : X + 152 * s;
	const float Cw = W - 176 * s;
	Txt(HudStr(U.name), Tx, Y + 12 * s, Big, .95f * s, Cream);
	TxtRight(HudStr(U.label), Tx + Cw - 8 * s, Y + 18 * s, Med, 1.f * s, U.team == sf::Team::Player ? Ally : Foe);
	auto Row = [&](const TCHAR* Label, int32 Cur, int32 Max, const FLinearColor& Col, float Ry) {
		Txt(Label, Tx, Ry, Med, 1.05f * s, Gold);
		TxtRight(FString::Printf(TEXT("%d/%d"), Cur, Max), Tx + 150 * s, Ry, Med, 1.05f * s, Cream);
		Bar(Tx + 162 * s, Ry + 7 * s, Cw - 172 * s, 9 * s, Max > 0 ? static_cast<float>(Cur) / Max : 0.f, Col);
	};
	Row(TEXT("HP"), U.hp, U.hpMax, HpCol, Y + 54 * s);
	if (U.mpMax > 0) Row(TEXT("MP"), U.mp, U.mpMax, MpCol, Y + 80 * s);
	Row(TEXT("CT"), FMath::Clamp(FMath::RoundToInt(U.ct), 0, 100), 100, CtCol, Y + 106 * s);
	Txt(FString::Printf(TEXT("Mv %d   Jp %d   Sp %d   PA %d   MA %d"), U.move, U.jump, sf::Battle::EffSpd(U), U.pa, U.ma), Tx, Y + 136 * s, Small, 1.05f * s, Dim);
}

// ------------------------------------------------------------------ hit preview between the two panels
void ASFHUD::DrawPreview(ASFBattleManager* M)
{
	const FSFPreview& Pv = M->GetPreview();
	const float s = UIScale, SW = Canvas->ClipX, SH = Canvas->ClipY;
	UFont* Big = GEngine->GetLargeFont();
	UFont* Med = GEngine->GetMediumFont();
	const float W = 250 * s, H = 150 * s, X = SW * .5f - W * .5f + 40 * s, Y = SH - 330 * s;
	Window(X, Y, W, H);
	TxtCenter(Pv.Ability, X + W * .5f, Y + 12 * s, Med, 1.1f * s, Gold);
	if (Pv.bBuff)
	{
		TxtCenter(TEXT("Protect"), X + W * .5f, Y + 54 * s, Big, 1.1f * s, Cream);
	}
	else
	{
		TxtCenter(FString::Printf(TEXT("%d%%"), Pv.Hit), X + W * .5f, Y + 40 * s, Big, 1.35f * s, Pv.Hit >= 80 ? Cream : Pv.Hit >= 50 ? Gold : Foe);
		TxtCenter(Pv.bHeal ? FString::Printf(TEXT("+%d HP"), Pv.Amount) : FString::Printf(TEXT("%d dmg"), Pv.Amount), X + W * .5f, Y + 88 * s, Med, 1.15f * s, Pv.bHeal ? HpCol : Cream);
	}
	FString Foot;
	if (Pv.Dir == TEXT("back")) Foot = TEXT("From behind!");
	else if (Pv.Dir == TEXT("side")) Foot = TEXT("From the side");
	if (Pv.Others > 0) Foot += FString::Printf(TEXT("%s+%d more"), Foot.IsEmpty() ? TEXT("") : TEXT("   "), Pv.Others);
	if (!Foot.IsEmpty()) TxtCenter(Foot, X + W * .5f, Y + 118 * s, Med, .95f * s, Dim);
}

// ------------------------------------------------------------------ tile height and terrain, top left
void ASFHUD::DrawTileInfo(ASFBattleManager* M)
{
	const int32 Hx = M->GetHoverX(), Hz = M->GetHoverZ();
	if (!sf::Battle::InBounds(Hx, Hz)) return;
	const sf::Tile& T = M->GetBattle().tiles[Hz][Hx];
	const float s = UIScale;
	Window(40 * s, 34 * s, 230 * s, 96 * s);
	Txt(FString::Printf(TEXT("%dh"), T.h), 60 * s, 44 * s, GEngine->GetLargeFont(), 1.25f * s, Cream);
	Txt(ASFBattleManager::TerrainName(M->TerrainAt(Hx, Hz)), 150 * s, 52 * s, GEngine->GetMediumFont(), 1.05f * s, Gold);
	FString Extra = T.tree ? TEXT("Tree") : T.crystal ? TEXT("Crystal") : T.blocked ? TEXT("Blocked") : TEXT("");
	if (!Extra.IsEmpty()) Txt(Extra, 150 * s, 80 * s, GEngine->GetSmallFont(), 1.05f * s, Dim);
}

// ------------------------------------------------------------------ AT list, top right
void ASFHUD::DrawTurnOrder(ASFBattleManager* M)
{
	const sf::Battle& B = M->GetBattle();
	const int32 ActiveIdx = M->GetActive();
	if (ActiveIdx < 0) return;
	const std::vector<int> Order = B.PredictOrder(ActiveIdx, 7);
	const float s = UIScale, SW = Canvas->ClipX;
	const float W = 230 * s, RowH = 30 * s, X = SW - W - 40 * s, Y = 34 * s;
	Window(X, Y, W, 44 * s + Order.size() * RowH);
	Txt(TEXT("AT"), X + 18 * s, Y + 9 * s, GEngine->GetMediumFont(), 1.15f * s, Gold);
	for (size_t k = 0; k < Order.size(); ++k)
	{
		const sf::Unit& U = B.units[Order[k]];
		const float Ry = Y + 40 * s + k * RowH;
		if (k == 0) DrawRect(FLinearColor(1.f, 1.f, 1.f, .1f), X + 6 * s, Ry - 2 * s, W - 12 * s, RowH);
		Diamond(X + 24 * s, Ry + RowH * .42f, 6 * s, U.team == sf::Team::Player ? Ally : Foe);
		Txt(HudStr(U.name), X + 42 * s, Ry, GEngine->GetMediumFont(), 1.05f * s, k == 0 ? Gold : Cream);
		TxtRight(HudStr(U.label), X + W - 16 * s, Ry + 3 * s, GEngine->GetSmallFont(), 1.f * s, Dim);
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
	UFont* Big = GEngine->GetLargeFont();
	UFont* Med = GEngine->GetMediumFont();
	const float W = 640 * s, H = 430 * s, X = SW * .5f - W * .5f, Y = SH * .5f - H * .5f - 40 * s;
	Window(X, Y, W, H, .97f);
	Txt(HudStr(U.name), X + 30 * s, Y + 20 * s, Big, 1.1f * s, Cream);
	TxtRight(HudStr(U.label), X + W - 30 * s, Y + 28 * s, Med, 1.1f * s, Gold);
	const TCHAR* Names[9] = {TEXT("HP"), TEXT("MP"), TEXT("PA"), TEXT("MA"), TEXT("Def"), TEXT("M.Def"), TEXT("Speed"), TEXT("Move"), TEXT("Jump")};
	const FString Vals[9] = {FString::Printf(TEXT("%d/%d"), U.hp, U.hpMax), FString::Printf(TEXT("%d/%d"), U.mp, U.mpMax), FString::FromInt(U.pa), FString::FromInt(U.ma),
		FString::FromInt(U.def), FString::FromInt(U.mdef), FString::FromInt(sf::Battle::EffSpd(U)), FString::FromInt(U.move), FString::FromInt(U.jump)};
	for (int32 i = 0; i < 9; ++i)
	{
		const float Ry = Y + 80 * s + i * 32 * s;
		Txt(Names[i], X + 30 * s, Ry, Med, 1.1f * s, Gold);
		TxtRight(Vals[i], X + 260 * s, Ry, Med, 1.1f * s, Cream);
	}
	Txt(TEXT("Abilities"), X + 310 * s, Y + 80 * s, Med, 1.1f * s, Gold);
	float Ry = Y + 112 * s;
	for (const std::string& Id : U.spells)
	{
		const sf::Resolved R = B.AbFor(U, Id);
		Txt(HudStr(R.name), X + 320 * s, Ry, Med, 1.05f * s, Cream);
		for (int32 p = 0; p < 3; ++p) Diamond(X + 520 * s + p * 18 * s, Ry + 10 * s, 6 * s, p < R.lv ? Gold : p < R.maxLv ? FLinearColor(.4f, .45f, .65f, 1.f) : FLinearColor(.2f, .22f, .35f, .6f));
		Ry += 32 * s;
	}
	Txt(TEXT("Status"), X + 310 * s, Ry + 14 * s, Med, 1.1f * s, Gold);
	FString St;
	if (U.st.burn > 0) St += FString::Printf(TEXT("Burn (%d)  "), U.st.burn);
	if (U.st.slow > 0) St += FString::Printf(TEXT("Slow (%d)  "), U.st.slow);
	if (U.st.protect > 0) St += FString::Printf(TEXT("Protect (%d)  "), U.st.protect);
	if (U.st.regen > 0) St += FString::Printf(TEXT("Regen (%d)  "), U.st.regen);
	Txt(St.IsEmpty() ? FString(TEXT("Normal")) : St, X + 320 * s, Ry + 46 * s, Med, 1.f * s, Cream);
	TxtCenter(TEXT("Enter or Esc to close"), X + W * .5f, Y + H - 34 * s, GEngine->GetSmallFont(), 1.05f * s, Dim);
}

// ------------------------------------------------------------------ facing arrows around the active unit
void ASFHUD::DrawFacing(ASFBattleManager* M)
{
	const sf::Battle& B = M->GetBattle();
	const int32 Idx = M->GetActive();
	if (Idx < 0) return;
	const sf::Unit& U = B.units[Idx];
	const FVector Base = M->TileTop(U.x, U.z) + FVector(0, 0, 6);
	const FVector C = Project(Base);
	if (C.Z <= 0.f) return;
	const float s = UIScale;
	for (int32 i = 0; i < 4; ++i)
	{
		const FIntPoint D = ASFBattleManager::FacingDir(i);
		const FVector Tip3 = Base + FVector(D.X, D.Y, 0) * 95.f;
		const FVector Mid3 = Base + FVector(D.X, D.Y, 0) * 55.f;
		const FVector P = Project(Tip3), Q = Project(Mid3);
		if (P.Z <= 0.f || Q.Z <= 0.f) continue;
		const FVector2D Tip(P.X, P.Y), Back(Q.X, Q.Y);
		FVector2D Dir = Tip - Back;
		if (Dir.IsNearlyZero()) continue;
		const FVector2D Perp = FVector2D(-Dir.Y, Dir.X).GetSafeNormal() * (i == M->GetFacingIndex() ? 22.f : 15.f) * s;
		const bool bSel = i == M->GetFacingIndex();
		const FLinearColor Col = bSel ? FLinearColor(1.f, .85f, .35f, .95f) : FLinearColor(.45f, .7f, 1.f, .6f);
		Tri(Tip + Dir.GetSafeNormal() * 4.f * s, Back + Perp * 1.2f, Back - Perp * 1.2f, FLinearColor(0.f, 0.f, 0.f, .5f));
		Tri(Tip, Back + Perp, Back - Perp, Col);
	}
}

// ------------------------------------------------------------------ banners
void ASFHUD::DrawBanner(ASFBattleManager* M)
{
	const float BA = M->GetBannerAge();
	if (M->GetBanner().IsEmpty() || BA >= 2.2f) return;
	const float A = BA < 0.f ? 1.f : FMath::Clamp(BA < .25f ? BA / .25f : 1.f - (BA - 1.7f) / .5f, 0.f, 1.f);
	const float s = UIScale, SW = Canvas->ClipX, SH = Canvas->ClipY;
	UFont* Big = GEngine->GetLargeFont();
	UFont* Med = GEngine->GetMediumFont();
	float Tw = 0.f, Th = 0.f;
	GetTextSize(M->GetBanner(), Tw, Th, Big, 2.2f * s);
	const float W = FMath::Max(Tw + 120 * s, 560 * s), H = Th + 70 * s;
	const float X = SW * .5f - W * .5f, Y = SH * .34f;
	Window(X, Y, W, H, .92f * A);
	Txt(M->GetBanner(), SW * .5f - Tw * .5f, Y + 10 * s, Big, 2.2f * s, FLinearColor(Gold.R, Gold.G, Gold.B, A));
	float Sw = 0.f, Sh = 0.f;
	GetTextSize(M->GetBannerSub(), Sw, Sh, Med, 1.15f * s);
	Txt(M->GetBannerSub(), SW * .5f - Sw * .5f, Y + H - Sh - 14 * s, Med, 1.15f * s, FLinearColor(Cream.R, Cream.G, Cream.B, A));
}
