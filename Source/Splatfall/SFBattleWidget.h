#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "SFBattleWidget.generated.h"

class ASFBattleManager;
class UBorder;
class UCanvasPanel;
class UHorizontalBox;
class UHorizontalBoxSlot;
class USizeBox;
class UTextBlock;
class UVerticalBox;
class UVerticalBoxSlot;
class UWidget;

// One horizontal gauge built from two borders whose fill ratios are updated each frame.
USTRUCT()
struct FSFGauge
{
	GENERATED_BODY()

	UPROPERTY()
	TObjectPtr<UHorizontalBoxSlot> FillSlot;
	UPROPERTY()
	TObjectPtr<UHorizontalBoxSlot> EmptySlot;
	UPROPERTY()
	TObjectPtr<UWidget> Root;
};

// UMG battle HUD: command menu, turn order, active unit gauge, hint, log and banners.
// The whole tree is built in C++ so the game needs no widget assets. World-anchored HP bars and
// floating numbers are still drawn by ASFHUD on the canvas.
UCLASS()
class SPLATFALL_API USFBattleWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	void SetManager(ASFBattleManager* In) { Manager = In; }

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;
	virtual FReply NativeOnMouseButtonDown(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override;
	virtual FReply NativeOnMouseMove(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override;

private:
	void Build();
	void UpdateMenu(float Dt);
	void UpdateTurnOrder();
	void UpdateUnitPanel();
	void UpdateTexts();
	int32 MenuSlotUnder(const FPointerEvent& E) const;

	UTextBlock* MakeText(int32 Size, const FLinearColor& Color, bool bBold = true);
	UBorder* MakeBorder(const FSlateBrush& Brush, const FMargin& InPadding);
	FSFGauge MakeGauge(const FLinearColor& Fill, float Height);
	static void SetGauge(const FSFGauge& G, float Pct);

	TWeakObjectPtr<ASFBattleManager> Manager;

	UPROPERTY()
	TObjectPtr<UCanvasPanel> Root;

	// command menu
	UPROPERTY()
	TObjectPtr<UWidget> MenuRoot;
	UPROPERTY()
	TObjectPtr<UTextBlock> MenuTitle;
	UPROPERTY()
	TArray<TObjectPtr<USizeBox>> SlotBoxes;
	UPROPERTY()
	TArray<TObjectPtr<UVerticalBoxSlot>> SlotLayout;
	UPROPERTY()
	TArray<TObjectPtr<UBorder>> SlotFrames;
	UPROPERTY()
	TArray<TObjectPtr<UTextBlock>> SlotCursors;
	UPROPERTY()
	TArray<TObjectPtr<UTextBlock>> SlotLabels;
	UPROPERTY()
	TArray<TObjectPtr<UTextBlock>> SlotDetails;
	TArray<float> SlotOffsets;
	TArray<int8> SlotLook; // -1 unset, 0 idle, 1 selected, 2 disabled
	float CursorPulse = 0.f;

	// turn order
	UPROPERTY()
	TArray<TObjectPtr<UBorder>> OrderChips;
	UPROPERTY()
	TArray<TObjectPtr<UTextBlock>> OrderNames;

	// active unit panel
	UPROPERTY()
	TObjectPtr<UWidget> UnitRoot;
	UPROPERTY()
	TObjectPtr<UTextBlock> UnitName;
	UPROPERTY()
	TObjectPtr<UTextBlock> UnitClass;
	UPROPERTY()
	TObjectPtr<UTextBlock> UnitHP;
	UPROPERTY()
	TObjectPtr<UTextBlock> UnitMP;
	UPROPERTY()
	TObjectPtr<UTextBlock> UnitStats;
	UPROPERTY()
	TObjectPtr<UWidget> MPRow;
	UPROPERTY()
	FSFGauge HPGauge;
	UPROPERTY()
	FSFGauge MPGauge;

	// hint, log, banner
	UPROPERTY()
	TObjectPtr<UBorder> HintPill;
	UPROPERTY()
	TObjectPtr<UTextBlock> HintText;
	UPROPERTY()
	TArray<TObjectPtr<UTextBlock>> LogTexts;
	UPROPERTY()
	TObjectPtr<UWidget> BannerRoot;
	UPROPERTY()
	TObjectPtr<UTextBlock> BannerText;
	UPROPERTY()
	TObjectPtr<UTextBlock> BannerSub;
};
