#include "SFBattleWidget.h"

#include "Blueprint/WidgetTree.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Components/Border.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Styling/CoreStyle.h"
#include "SFBattleManager.h"

namespace
{
constexpr int32 MaxSlots = 9;
constexpr int32 MaxChips = 8;
constexpr int32 MaxLog = 7;
constexpr float SlotW = 270.f, SlotH = 40.f, SlotSlide = 18.f;

// palette: deep navy panels with a cool rim, a bright selected slot and a red title tab
const FLinearColor PanelFill(.03f, .05f, .16f, .88f);
const FLinearColor PanelRim(.42f, .62f, 1.f, .75f);
const FLinearColor SelFill(.86f, .93f, 1.f, .97f);
const FLinearColor SelRim(1.f, 1.f, 1.f, 1.f);
const FLinearColor OffFill(.03f, .04f, .1f, .6f);
const FLinearColor OffRim(.3f, .35f, .5f, .4f);
const FLinearColor TabFill(.62f, .09f, .14f, .96f);
const FLinearColor TextNavy(.04f, .07f, .24f, 1.f);
const FLinearColor TextInk(.94f, .95f, 1.f, 1.f);
const FLinearColor TextDim(.6f, .64f, .78f, 1.f);
const FLinearColor TextGold(1.f, .86f, .5f, 1.f);
const FLinearColor TextAlly(.4f, .95f, .6f, 1.f);
const FLinearColor TextFoe(1.f, .45f, .4f, 1.f);
const FLinearColor MPBlue(.35f, .65f, 1.f, 1.f);

FString Str(const std::string& In) { return FString(UTF8_TO_TCHAR(In.c_str())); }

FSlateBrush Round(const FLinearColor& Fill, float Radius, const FLinearColor& Rim, float RimWidth)
{
	return FSlateRoundedBoxBrush(Fill, Radius, Rim, RimWidth);
}

UCanvasPanelSlot* Place(UCanvasPanel* Canvas, UWidget* W, FVector2D Anchor, FVector2D Align, FVector2D Pos)
{
	UCanvasPanelSlot* S = Canvas->AddChildToCanvas(W);
	S->SetAnchors(FAnchors(Anchor.X, Anchor.Y));
	S->SetAlignment(Align);
	S->SetPosition(Pos);
	S->SetAutoSize(true);
	return S;
}
} // namespace

// ------------------------------------------------------------------ construction
TSharedRef<SWidget> USFBattleWidget::RebuildWidget()
{
	if (WidgetTree && !WidgetTree->RootWidget) Build();
	return Super::RebuildWidget();
}

UTextBlock* USFBattleWidget::MakeText(int32 Size, const FLinearColor& Color, bool bBold)
{
	UTextBlock* T = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass());
	T->SetFont(FCoreStyle::GetDefaultFontStyle(bBold ? TEXT("Bold") : TEXT("Regular"), Size));
	T->SetColorAndOpacity(FSlateColor(Color));
	T->SetShadowOffset(FVector2D(1.f, 1.f));
	T->SetShadowColorAndOpacity(FLinearColor(0.f, 0.f, 0.f, .6f));
	T->SetVisibility(ESlateVisibility::HitTestInvisible);
	return T;
}

UBorder* USFBattleWidget::MakeBorder(const FSlateBrush& Brush, const FMargin& InPadding)
{
	UBorder* B = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass());
	B->SetBrush(Brush);
	B->SetPadding(InPadding);
	B->SetVisibility(ESlateVisibility::HitTestInvisible);
	return B;
}

FSFGauge USFBattleWidget::MakeGauge(const FLinearColor& Fill, float Height)
{
	USizeBox* Box = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass());
	Box->SetHeightOverride(Height);
	UBorder* Back = MakeBorder(Round(FLinearColor(0.f, 0.f, 0.f, .65f), Height * .5f, FLinearColor(1.f, 1.f, 1.f, .25f), 1.f), FMargin(1.f));
	Box->AddChild(Back);
	UHorizontalBox* Row = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	Back->SetContent(Row);
	UBorder* FillB = MakeBorder(Round(Fill, Height * .5f, FLinearColor(1.f, 1.f, 1.f, .35f), 1.f), FMargin(0.f));
	UBorder* EmptyB = MakeBorder(FSlateBrush(), FMargin(0.f));
	EmptyB->SetBrushColor(FLinearColor::Transparent);
	FSFGauge G;
	G.FillSlot = Row->AddChildToHorizontalBox(FillB);
	G.EmptySlot = Row->AddChildToHorizontalBox(EmptyB);
	G.Root = Box;
	SetGauge(G, 1.f);
	return G;
}

void USFBattleWidget::SetGauge(const FSFGauge& G, float Pct)
{
	if (!G.FillSlot || !G.EmptySlot) return;
	const float P = FMath::Clamp(Pct, 0.f, 1.f);
	FSlateChildSize A(ESlateSizeRule::Fill), B(ESlateSizeRule::Fill);
	A.Value = P;
	B.Value = 1.f - P;
	G.FillSlot->SetSize(A);
	G.EmptySlot->SetSize(B);
}

void USFBattleWidget::Build()
{
	Root = WidgetTree->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(), TEXT("Root"));
	Root->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
	WidgetTree->RootWidget = Root;

	// ---- command menu (bottom left): a red title tab over a stack of rounded command slots
	{
		UVerticalBox* Stack = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
		Stack->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
		MenuRoot = Stack;
		Place(Root, Stack, FVector2D(0.f, 1.f), FVector2D(0.f, 1.f), FVector2D(36.f, -48.f));

		MenuTitle = MakeText(13, TextInk);
		UBorder* Tab = MakeBorder(Round(TabFill, 9.f, FLinearColor(1.f, .75f, .7f, .9f), 1.5f), FMargin(14.f, 3.f, 18.f, 3.f));
		Tab->SetContent(MenuTitle);
		UVerticalBoxSlot* TabSlot = Stack->AddChildToVerticalBox(Tab);
		TabSlot->SetHorizontalAlignment(HAlign_Left);
		TabSlot->SetPadding(FMargin(10.f, 0.f, 0.f, 4.f));

		for (int32 i = 0; i < MaxSlots; ++i)
		{
			USizeBox* Box = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass());
			Box->SetWidthOverride(SlotW);
			Box->SetHeightOverride(SlotH);
			Box->SetVisibility(ESlateVisibility::Visible); // clickable
			UBorder* Frame = MakeBorder(Round(PanelFill, 14.f, PanelRim, 1.5f), FMargin(10.f, 0.f, 16.f, 0.f));
			Box->AddChild(Frame);
			UHorizontalBox* Row = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
			Frame->SetContent(Row);

			UTextBlock* RowCursor = MakeText(18, TextGold);
			RowCursor->SetText(FText::FromString(TEXT("»")));
			UHorizontalBoxSlot* CS = Row->AddChildToHorizontalBox(RowCursor);
			CS->SetVerticalAlignment(VAlign_Center);
			CS->SetPadding(FMargin(0.f, 0.f, 8.f, 2.f));

			UTextBlock* Label = MakeText(16, TextInk);
			UHorizontalBoxSlot* LS = Row->AddChildToHorizontalBox(Label);
			LS->SetVerticalAlignment(VAlign_Center);
			LS->SetSize(FSlateChildSize(ESlateSizeRule::Fill));

			UTextBlock* Detail = MakeText(11, TextDim, false);
			UHorizontalBoxSlot* DS = Row->AddChildToHorizontalBox(Detail);
			DS->SetVerticalAlignment(VAlign_Center);

			UVerticalBoxSlot* VS = Stack->AddChildToVerticalBox(Box);
			VS->SetHorizontalAlignment(HAlign_Left);
			VS->SetPadding(FMargin(0.f, 0.f, 0.f, 5.f));

			SlotBoxes.Add(Box);
			SlotLayout.Add(VS);
			SlotFrames.Add(Frame);
			SlotCursors.Add(RowCursor);
			SlotLabels.Add(Label);
			SlotDetails.Add(Detail);
			SlotOffsets.Add(0.f);
			SlotLook.Add(-1);
		}
	}

	// ---- turn order (top centre)
	{
		UHorizontalBox* Strip = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
		Strip->SetVisibility(ESlateVisibility::HitTestInvisible);
		Place(Root, Strip, FVector2D(.5f, 0.f), FVector2D(.5f, 0.f), FVector2D(0.f, 14.f));
		for (int32 i = 0; i < MaxChips; ++i)
		{
			UTextBlock* Name = MakeText(i == 0 ? 15 : 12, TextInk);
			UBorder* Chip = MakeBorder(Round(PanelFill, 11.f, PanelRim, 1.5f), FMargin(12.f, 4.f));
			Chip->SetContent(Name);
			UHorizontalBoxSlot* S = Strip->AddChildToHorizontalBox(Chip);
			S->SetVerticalAlignment(VAlign_Center);
			S->SetPadding(FMargin(3.f, 0.f));
			OrderChips.Add(Chip);
			OrderNames.Add(Name);
		}
	}

	// ---- active unit gauge (bottom right)
	{
		USizeBox* Box = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass());
		Box->SetWidthOverride(330.f);
		Box->SetVisibility(ESlateVisibility::HitTestInvisible);
		UnitRoot = Box;
		Place(Root, Box, FVector2D(1.f, 1.f), FVector2D(1.f, 1.f), FVector2D(-30.f, -36.f));
		UBorder* Frame = MakeBorder(Round(PanelFill, 18.f, PanelRim, 1.5f), FMargin(18.f, 12.f, 18.f, 14.f));
		Box->AddChild(Frame);
		UVerticalBox* Col = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
		Frame->SetContent(Col);

		UnitName = MakeText(22, TextGold);
		Col->AddChildToVerticalBox(UnitName);
		UnitClass = MakeText(11, TextDim, false);
		Col->AddChildToVerticalBox(UnitClass)->SetPadding(FMargin(0.f, 0.f, 0.f, 8.f));

		auto GaugeRow = [&](const TCHAR* Tag, const FLinearColor& Fill, UTextBlock*& OutNum, FSFGauge& OutGauge) -> UWidget*
		{
			UHorizontalBox* Row = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
			UTextBlock* T = MakeText(13, Fill);
			T->SetText(FText::FromString(Tag));
			UHorizontalBoxSlot* TS = Row->AddChildToHorizontalBox(T);
			TS->SetVerticalAlignment(VAlign_Center);
			TS->SetPadding(FMargin(0.f, 0.f, 10.f, 0.f));
			OutGauge = MakeGauge(Fill, 10.f);
			UHorizontalBoxSlot* GS = Row->AddChildToHorizontalBox(OutGauge.Root);
			GS->SetVerticalAlignment(VAlign_Center);
			GS->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
			OutNum = MakeText(13, TextInk);
			UHorizontalBoxSlot* NS = Row->AddChildToHorizontalBox(OutNum);
			NS->SetVerticalAlignment(VAlign_Center);
			NS->SetPadding(FMargin(10.f, 0.f, 0.f, 0.f));
			Col->AddChildToVerticalBox(Row)->SetPadding(FMargin(0.f, 2.f));
			return Row;
		};
		UTextBlock* HPNum = nullptr;
		UTextBlock* MPNum = nullptr;
		GaugeRow(TEXT("HP"), TextAlly, HPNum, HPGauge);
		MPRow = GaugeRow(TEXT("MP"), MPBlue, MPNum, MPGauge);
		UnitHP = HPNum;
		UnitMP = MPNum;

		UnitStats = MakeText(11, TextDim, false);
		Col->AddChildToVerticalBox(UnitStats)->SetPadding(FMargin(0.f, 8.f, 0.f, 0.f));
	}

	// ---- hint pill (under the turn order)
	{
		HintText = MakeText(13, TextInk, false);
		HintPill = MakeBorder(Round(PanelFill, 13.f, PanelRim, 1.f), FMargin(16.f, 5.f));
		HintPill->SetContent(HintText);
		Place(Root, HintPill, FVector2D(.5f, 0.f), FVector2D(.5f, 0.f), FVector2D(0.f, 60.f));
	}

	// ---- log (top left)
	{
		UVerticalBox* Log = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
		Log->SetVisibility(ESlateVisibility::HitTestInvisible);
		Place(Root, Log, FVector2D(0.f, 0.f), FVector2D(0.f, 0.f), FVector2D(22.f, 70.f));
		for (int32 i = 0; i < MaxLog; ++i)
		{
			UTextBlock* T = MakeText(11, FLinearColor(.85f, .84f, .95f, .92f), false);
			Log->AddChildToVerticalBox(T);
			LogTexts.Add(T);
		}
	}

	// ---- controls line (bottom left, under the menu)
	{
		UTextBlock* Help = MakeText(10, TextDim, false);
		Help->SetText(FText::FromString(TEXT("Click tiles to act   Q/E rotate   Wheel zoom   1-9 / arrows + Enter menus   Esc back   T slow-mo")));
		Place(Root, Help, FVector2D(0.f, 1.f), FVector2D(0.f, 1.f), FVector2D(22.f, -12.f));
	}

	// ---- banner (centre)
	{
		UVerticalBox* Col = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
		Col->SetVisibility(ESlateVisibility::HitTestInvisible);
		BannerRoot = Col;
		Place(Root, Col, FVector2D(.5f, .38f), FVector2D(.5f, .5f), FVector2D::ZeroVector);
		BannerText = MakeText(44, TextGold);
		BannerText->SetJustification(ETextJustify::Center);
		BannerText->SetShadowOffset(FVector2D(2.f, 3.f));
		Col->AddChildToVerticalBox(BannerText)->SetHorizontalAlignment(HAlign_Center);
		BannerSub = MakeText(17, TextInk, false);
		BannerSub->SetJustification(ETextJustify::Center);
		Col->AddChildToVerticalBox(BannerSub)->SetHorizontalAlignment(HAlign_Center);
	}
}

// ------------------------------------------------------------------ per-frame update
void USFBattleWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);
	if (!Manager.IsValid() || !Root) return;
	UpdateMenu(InDeltaTime);
	UpdateTurnOrder();
	UpdateUnitPanel();
	UpdateTexts();
}

void USFBattleWidget::UpdateMenu(float Dt)
{
	ASFBattleManager* M = Manager.Get();
	const TArray<FSFMenuEntry>& Menu = M->GetMenu();
	const bool bShow = M->GetState() == ESFState::Menu && Menu.Num() > 0;
	MenuRoot->SetVisibility(bShow ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
	if (!bShow)
	{
		for (float& O : SlotOffsets) O = 0.f;
		return;
	}

	if (M->InSubMenu())
	{
		const int32 A = M->GetActive();
		const bool bKnight = M->GetBattle().units.size() > 0 && A >= 0 && M->GetBattle().units[A].cls == "knight";
		MenuTitle->SetText(FText::FromString(bKnight ? TEXT("SKILLS") : TEXT("MAGIC")));
	}
	else
		MenuTitle->SetText(FText::FromString(TEXT("COMMAND")));

	CursorPulse += Dt;
	const float Pulse = .65f + .35f * FMath::Sin(CursorPulse * 6.f);
	const float K = 1.f - FMath::Exp(-Dt * 18.f);

	for (int32 i = 0; i < MaxSlots; ++i)
	{
		if (i >= Menu.Num())
		{
			SlotBoxes[i]->SetVisibility(ESlateVisibility::Collapsed);
			continue;
		}
		SlotBoxes[i]->SetVisibility(ESlateVisibility::Visible);
		const FSFMenuEntry& E = Menu[i];
		const bool bSel = i == M->GetMenuSel() && E.bEnabled;
		const int8 Look = !E.bEnabled ? 2 : (bSel ? 1 : 0);

		if (Look != SlotLook[i])
		{
			SlotLook[i] = Look;
			if (Look == 1) SlotFrames[i]->SetBrush(Round(SelFill, 14.f, SelRim, 2.f));
			else if (Look == 2) SlotFrames[i]->SetBrush(Round(OffFill, 14.f, OffRim, 1.5f));
			else SlotFrames[i]->SetBrush(Round(PanelFill, 14.f, PanelRim, 1.5f));
			SlotLabels[i]->SetColorAndOpacity(FSlateColor(Look == 1 ? TextNavy : (Look == 2 ? FLinearColor(.55f, .58f, .7f, .6f) : TextInk)));
			SlotLabels[i]->SetShadowColorAndOpacity(FLinearColor(0.f, 0.f, 0.f, Look == 1 ? 0.f : .6f));
			SlotDetails[i]->SetColorAndOpacity(FSlateColor(Look == 1 ? FLinearColor(.15f, .2f, .45f, 1.f) : (Look == 2 ? FLinearColor(.5f, .52f, .62f, .5f) : TextDim)));
		}
		SlotLabels[i]->SetText(FText::FromString(E.Label));
		SlotDetails[i]->SetText(FText::FromString(E.Detail));
		SlotCursors[i]->SetRenderOpacity(bSel ? Pulse : 0.f);
		SlotCursors[i]->SetColorAndOpacity(FSlateColor(bSel ? FLinearColor(.95f, .55f, .1f, 1.f) : TextGold));

		SlotOffsets[i] = FMath::Lerp(SlotOffsets[i], bSel ? SlotSlide : 0.f, K);
		SlotLayout[i]->SetPadding(FMargin(SlotOffsets[i], 0.f, 0.f, 5.f));
	}
}

void USFBattleWidget::UpdateTurnOrder()
{
	ASFBattleManager* M = Manager.Get();
	const sf::Battle& B = M->GetBattle();
	const std::vector<int> Order = B.units.empty() ? std::vector<int>() : B.PredictOrder(M->GetActive(), MaxChips);
	for (int32 i = 0; i < MaxChips; ++i)
	{
		if (i >= static_cast<int32>(Order.size()))
		{
			OrderChips[i]->SetVisibility(ESlateVisibility::Collapsed);
			continue;
		}
		OrderChips[i]->SetVisibility(ESlateVisibility::HitTestInvisible);
		const sf::Unit& U = B.units[Order[i]];
		const bool bAlly = U.team == sf::Team::Player;
		OrderNames[i]->SetText(FText::FromString(Str(U.name)));
		OrderNames[i]->SetColorAndOpacity(FSlateColor(i == 0 ? TextGold : (bAlly ? TextAlly : TextFoe)));
		const FLinearColor Rim = i == 0 ? TextGold : (bAlly ? FLinearColor(.4f, .95f, .6f, .6f) : FLinearColor(1.f, .45f, .4f, .6f));
		OrderChips[i]->SetBrush(Round(i == 0 ? FLinearColor(.08f, .1f, .28f, .95f) : PanelFill, 11.f, Rim, i == 0 ? 2.f : 1.f));
	}
}

void USFBattleWidget::UpdateUnitPanel()
{
	ASFBattleManager* M = Manager.Get();
	const sf::Battle& B = M->GetBattle();
	const int32 A = M->GetActive();
	if (B.units.empty() || A < 0 || A >= static_cast<int32>(B.units.size()))
	{
		UnitRoot->SetVisibility(ESlateVisibility::Collapsed);
		return;
	}
	UnitRoot->SetVisibility(ESlateVisibility::HitTestInvisible);
	const sf::Unit& U = B.units[A];
	UnitName->SetText(FText::FromString(Str(U.name)));
	UnitClass->SetText(FText::FromString(Str(U.label) + (U.team == sf::Team::Player ? TEXT("  ·  Ally") : TEXT("  ·  Foe"))));
	UnitHP->SetText(FText::FromString(FString::Printf(TEXT("%d / %d"), U.hp, U.hpMax)));
	SetGauge(HPGauge, U.hpMax > 0 ? static_cast<float>(U.hp) / U.hpMax : 0.f);
	if (U.mpMax > 0)
	{
		MPRow->SetVisibility(ESlateVisibility::HitTestInvisible);
		UnitMP->SetText(FText::FromString(FString::Printf(TEXT("%d / %d"), U.mp, U.mpMax)));
		SetGauge(MPGauge, static_cast<float>(U.mp) / U.mpMax);
	}
	else
		MPRow->SetVisibility(ESlateVisibility::Collapsed);
	UnitStats->SetText(FText::FromString(FString::Printf(TEXT("PA %d   MA %d   Move %d   Jump %d   Spd %d"), U.pa, U.ma, U.move, U.jump, sf::Battle::EffSpd(U))));
}

void USFBattleWidget::UpdateTexts()
{
	ASFBattleManager* M = Manager.Get();

	const FString& Hint = M->GetHint();
	HintPill->SetVisibility(Hint.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
	HintText->SetText(FText::FromString(Hint));

	const TArray<FString>& Lines = M->GetLog();
	for (int32 i = 0; i < MaxLog; ++i) LogTexts[i]->SetText(i < Lines.Num() ? FText::FromString(Lines[i]) : FText::GetEmpty());

	const float BA = M->GetBannerAge();
	if (!M->GetBanner().IsEmpty() && BA < 2.2f)
	{
		const float Alpha = BA < 0.f ? 1.f : FMath::Clamp(BA < .3f ? BA / .3f : 1.f - (BA - 1.7f) / .5f, 0.f, 1.f);
		BannerRoot->SetVisibility(ESlateVisibility::HitTestInvisible);
		BannerRoot->SetRenderOpacity(Alpha);
		BannerRoot->SetRenderScale(FVector2D(1.f + .08f * (1.f - Alpha)));
		BannerText->SetText(FText::FromString(M->GetBanner()));
		BannerSub->SetText(FText::FromString(M->GetBannerSub()));
	}
	else
		BannerRoot->SetVisibility(ESlateVisibility::Collapsed);
}

// ------------------------------------------------------------------ mouse
int32 USFBattleWidget::MenuSlotUnder(const FPointerEvent& E) const
{
	if (!Manager.IsValid() || Manager->GetState() != ESFState::Menu) return INDEX_NONE;
	const int32 N = FMath::Min(Manager->GetMenu().Num(), SlotBoxes.Num());
	for (int32 i = 0; i < N; ++i)
		if (SlotBoxes[i]->GetCachedGeometry().IsUnderLocation(E.GetScreenSpacePosition())) return i;
	return INDEX_NONE;
}

FReply USFBattleWidget::NativeOnMouseButtonDown(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	const int32 i = MenuSlotUnder(InMouseEvent);
	if (i != INDEX_NONE)
	{
		if (InMouseEvent.GetEffectingButton() == EKeys::LeftMouseButton) Manager->MenuSelect(i);
		else if (InMouseEvent.GetEffectingButton() == EKeys::RightMouseButton) Manager->Cancel();
		return FReply::Handled(); // keep the click from also hitting the tile behind the menu
	}
	return Super::NativeOnMouseButtonDown(InGeometry, InMouseEvent);
}

FReply USFBattleWidget::NativeOnMouseMove(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	const int32 i = MenuSlotUnder(InMouseEvent);
	if (i != INDEX_NONE) Manager->MenuHover(i);
	return Super::NativeOnMouseMove(InGeometry, InMouseEvent);
}
