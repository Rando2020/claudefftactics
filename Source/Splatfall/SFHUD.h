#pragma once

#include "CoreMinimal.h"
#include "GameFramework/HUD.h"
#include "SFHUD.generated.h"

class ASFBattleManager;
class UFont;

// Final Fantasy Tactics style battle HUD, drawn on the canvas so it needs no UI assets:
// gradient command windows with a pointing-hand cursor, unit status panels with HP/MP/CT,
// a hit-chance preview between attacker and target, tile height info, the AT list and facing arrows.
UCLASS()
class SPLATFALL_API ASFHUD : public AHUD
{
	GENERATED_BODY()

public:
	virtual void DrawHUD() override;
	// Which command-menu row is under this screen point (-1 if none), so the mouse can drive the menu.
	int32 MenuRowAt(const FVector2D& ScreenPos) const;

private:
	// building blocks
	void Window(float X, float Y, float W, float H, float Alpha = .94f);
	void Txt(const FString& Str, float X, float Y, UFont* Font, float Scale, const FLinearColor& Color, bool bShadow = true);
	void TxtRight(const FString& Str, float RightX, float Y, UFont* Font, float Scale, const FLinearColor& Color);
	void TxtCenter(const FString& Str, float CenterX, float Y, UFont* Font, float Scale, const FLinearColor& Color);
	void Outlined(const FString& Str, float X, float Y, UFont* Font, float Scale, const FLinearColor& Color);
	void Bar(float X, float Y, float W, float H, float Pct, const FLinearColor& Fill);
	void Tri(const FVector2D& A, const FVector2D& B, const FVector2D& C, const FLinearColor& Color);
	void Hand(float X, float Y);
	void Diamond(float X, float Y, float R, const FLinearColor& Color);

	// panels
	void DrawCommandMenu(ASFBattleManager* M);
	void DrawUnitPanel(ASFBattleManager* M, int32 UnitIdx, float X, float Y, bool bRightAligned);
	void DrawPreview(ASFBattleManager* M);
	void DrawTileInfo(ASFBattleManager* M);
	void DrawTurnOrder(ASFBattleManager* M);
	void DrawStatus(ASFBattleManager* M);
	void DrawFacing(ASFBattleManager* M);
	void DrawWorldOverlays(ASFBattleManager* M);
	void DrawBanner(ASFBattleManager* M);

	ASFBattleManager* Manager();
	TWeakObjectPtr<ASFBattleManager> CachedManager;
	TArray<FBox2D> MenuRows;
	float UIScale = 1.f; // 1 at 1080p
	float HudTime = 0.f;
};
