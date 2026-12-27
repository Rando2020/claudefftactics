#pragma once

#include "CoreMinimal.h"
#include "GameFramework/HUD.h"
#include <string>
#include "SFHUD.generated.h"

class ASFBattleManager;
class UFont;
class UTexture2D;
class USceneCaptureComponent2D;
class UTextureRenderTarget2D;

// Battle HUD in the style of the Final Fantasy Tactics remaster, drawn on the canvas:
// dark fading panels with serif type, a numbered turn timeline down the left with live 3D portraits,
// unit panels either side of a damage chevron, the big Height readout, and key hints along the bottom.
UCLASS()
class SPLATFALL_API ASFHUD : public AHUD
{
	GENERATED_BODY()

public:
	virtual void DrawHUD() override;
	// Which command-menu row is under this screen point (-1 if none), so the mouse can drive the menu.
	int32 MenuRowAt(const FVector2D& ScreenPos) const;
	bool MenuTagAt(const FVector2D& ScreenPos, int32& OutTag) const;
	bool MenuRankAt(const FVector2D& ScreenPos, FIntPoint& OutRowRank) const; // a level diamond in a spell row
	// What the mouse is on in the status screen: a row, 100 + unit, 200 + item, or -1.
	int32 StageHitAt(const FVector2D& ScreenPos) const;
	int32 StatusHitAt(const FVector2D& ScreenPos) const;

private:
	// type
	UFont* Serif() const;
	UFont* Sans() const;
	void Txt(const FString& Str, float X, float Y, UFont* Font, float Px, const FLinearColor& Color, bool bShadow = true);
	void TxtRight(const FString& Str, float RightX, float Y, UFont* Font, float Px, const FLinearColor& Color, bool bShadow = true);
	void TxtCenter(const FString& Str, float CenterX, float Y, UFont* Font, float Px, const FLinearColor& Color, bool bShadow = true);
	void Outlined(const FString& Str, float X, float Y, UFont* Font, float Px, const FLinearColor& Color);
	FVector2D Measure(const FString& Str, UFont* Font, float Px);

	// shapes
	void FadeH(float X, float Y, float W, float H, const FLinearColor& C, float AlphaL, float AlphaR);
	void FadeV(float X, float Y, float W, float H, const FLinearColor& Top, const FLinearColor& Bottom);
	void Hair(float X, float Y, float W, float AlphaL, float AlphaR, const FLinearColor& C);
	void Bar(float X, float Y, float W, float H, float Pct, const FLinearColor& A, const FLinearColor& B);
	void Tri(const FVector2D& A, const FVector2D& B, const FVector2D& C, const FLinearColor& Color);
	void Diamond(float X, float Y, float R, const FLinearColor& Color);
	void KeyCap(const FString& Key, float X, float Y, float& OutW);
	void Portrait(int32 UnitIdx, float X, float Y, float W, float H);

	// panels
	void TurnBadge(int32 Rank, bool bAlly, bool bCurrent, float X, float Y, float Scale);
 void DrawTimeline(ASFBattleManager* M, int32 Highlight);
	void DrawUnitPanel(ASFBattleManager* M, int32 UnitIdx, float X, float Y, bool bMirror);
	void DrawChevron(ASFBattleManager* M, float X0, float X1, float Y, float H);
	void DrawHeight(ASFBattleManager* M);
	void DrawCommandMenu(ASFBattleManager* M);
	void DrawStatus(ASFBattleManager* M);
	void DrawFacing(ASFBattleManager* M);
	void DrawWhiteTiles(ASFBattleManager* M);
	void DrawWorldOverlays(ASFBattleManager* M);
	void DrawBubble(ASFBattleManager* M);
	void DrawKeys(ASFBattleManager* M);
	void DrawBanner(ASFBattleManager* M);
	// status screen (SFHUDStatus.cpp)
	void StatusStats(ASFBattleManager* M, float X, float Y, float W);
	void StatusGear(ASFBattleManager* M, float X, float Y, float W);
	void StatusSkills(ASFBattleManager* M, float X, float Y, float W);
	void StatusDetail(ASFBattleManager* M, float X, float Y, float W, float H);
	void StatusPicker(ASFBattleManager* M, float X, float Y, float W);
	void StatusTabs(ASFBattleManager* M, float RightX, float Y);
	void DrawFigure(const std::string& Cls, float X, float Y, float Tall, const FLinearColor& Tint);
	void Tex(UTexture2D* T, float X, float Y, float W, float H, const FLinearColor& Tint = FLinearColor::White);
	void Head(const FString& Str, float X, float Y, float W);
	void HitBox(int32 Code, float X, float Y, float W, float H);
	TArray<TPair<int32, FBox2D>> StatusHits;
	int32 SkillTop = 0; // first skill shown when the list is long enough to scroll
	void Quad(float X, float Y, float W, float H, const FLinearColor& TL, const FLinearColor& TR, const FLinearColor& BR, const FLinearColor& BL);
	// campaign scenes
	TArray<FBox2D> StageRects;
	void DrawCamp(ASFBattleManager* M);
	void DrawStageSelect(ASFBattleManager* M);
	void DrawTitle(ASFBattleManager* M);
	void DrawStory(ASFBattleManager* M);
	void DrawResults(ASFBattleManager* M);
	TArray<FString> Wrap(const FString& Str, UFont* Font, float Px, float MaxW);

	// live portraits: one small scene capture, refreshed round-robin
	void UpdatePortraits(ASFBattleManager* M);
	UPROPERTY()
	TObjectPtr<USceneCaptureComponent2D> PortraitCam;
	UPROPERTY()
	TArray<TObjectPtr<UTextureRenderTarget2D>> Portraits;
	TArray<bool> PortraitReady;
	int32 NextPortrait = 0;
	float PortraitClock = 0.f;

	ASFBattleManager* Manager();
	TWeakObjectPtr<ASFBattleManager> CachedManager;
	TArray<FBox2D> MenuRows;
	TArray<TPair<int32, FBox2D>> MenuTagHits;
	TArray<TPair<FIntPoint, FBox2D>> MenuRankHits;
	TMap<int32, int32> OrderNumber; // unit -> its place in the turn timeline (1 = acting now)
	float UIScale = 1.f;            // 1 at 1080p
	float HudTime = 0.f;
};
