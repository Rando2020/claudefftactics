#include "SFPlayerController.h"

#include "EngineUtils.h"
#include "SFBattleManager.h"
#include "SFCameraPawn.h"
#include "SFHUD.h"
#include "SFLabPicker.h"
#include "SFAudio.h"
#include "TacticalTimeComponent.h"

ASFPlayerController::ASFPlayerController()
{
	bShowMouseCursor = true;
	bEnableClickEvents = true;
	bEnableMouseOverEvents = true;
	Time = CreateDefaultSubobject<UTacticalTimeComponent>(TEXT("Time"));
}

void ASFPlayerController::BeginPlay()
{
	Super::BeginPlay();
	FInputModeGameAndUI Mode;
	Mode.SetHideCursorDuringCapture(false);
	Mode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
	SetInputMode(Mode);
}

ASFBattleManager* ASFPlayerController::Manager()
{
	if (!CachedManager.IsValid())
		for (TActorIterator<ASFBattleManager> It(GetWorld()); It; ++It) { CachedManager = *It; break; }
	return CachedManager.Get();
}

void ASFPlayerController::PlayerTick(float DeltaTime)
{
	Super::PlayerTick(DeltaTime);
	ASFBattleManager* M = Manager();
	if (!M || !Time) return;
	if (M->InScene() || M->AtCamp()) Time->SetPaused(false);
	ASFCameraPawn* Cam = Cast<ASFCameraPawn>(GetPawn());

#if !UE_BUILD_SHIPPING
	if (USFAudioComponent* Bank = M->Audio.Get(); Bank && !M->Lab.Active && M->GetState() == ESFState::Title)
	{
		if (Bank->MusicPage >= 0)
		{
			if (WasInputKeyJustPressed(EKeys::F6) || WasInputKeyJustPressed(EKeys::Escape)) Bank->BrowseMusic(0, true);
			else if (WasInputKeyJustPressed(EKeys::Left)) Bank->BrowseMusic(-1);
			else if (WasInputKeyJustPressed(EKeys::Right)) Bank->BrowseMusic(1);
			else if (WasInputKeyJustPressed(EKeys::Up)) Bank->AdjustMusic(.05f);
			else if (WasInputKeyJustPressed(EKeys::Down)) Bank->AdjustMusic(-.05f);
			else if (WasInputKeyJustPressed(EKeys::SpaceBar)) Bank->BrowseMusic(0);
			return;
		}
		if (!Bank->bSoundLab && WasInputKeyJustPressed(EKeys::F6)) { Bank->BrowseMusic(0); return; }
		if (WasInputKeyJustPressed(EKeys::F7)) { Bank->ToggleLab(); return; }
		if (Bank->bSoundLab)
		{
			if (WasInputKeyJustPressed(EKeys::Escape)) Bank->ToggleLab();
			else if (WasInputKeyJustPressed(EKeys::Down)) Bank->Preview(1, 0.f, false);
			else if (WasInputKeyJustPressed(EKeys::Up)) Bank->Preview(-1, 0.f, false);
			else if (WasInputKeyJustPressed(EKeys::Left)) Bank->Preview(0, -.05f, false);
			else if (WasInputKeyJustPressed(EKeys::Right)) Bank->Preview(0, .05f, false);
			else if (WasInputKeyJustPressed(EKeys::R)) Bank->Preview(0, 0.f, true);
			else if (WasInputKeyJustPressed(EKeys::SpaceBar) || WasInputKeyJustPressed(EKeys::Enter)) Bank->Preview(0, 0.f, false);
			return;
		}
	}
	if (!M->Lab.Active && M->GetState() == ESFState::Title && WasInputKeyJustPressed(EKeys::F8))
	{
		M->OpenLab();
		return;
	}
	if (M->Lab.Active)
	{
		auto& FX = M->Lab;
		if (WasInputKeyJustPressed(EKeys::F8))
		{
			FX.Exit = true;
			FX.Loop = FX.Auto = FX.Queue = false;
			Time->SetSlow(false);
		}
		if (FX.Exit) return;
		if (WasInputKeyJustPressed(EKeys::H)) FX.HideUI = !FX.HideUI;
		if (WasInputKeyJustPressed(EKeys::C)) FX.Cinema = !FX.Cinema;
		if (WasInputKeyJustPressed(EKeys::P)) FX.Capture = !FX.Capture;
		if (WasInputKeyJustPressed(EKeys::T))
			Time->ToggleSlow();
		if (Cam)
		{
			if (WasInputKeyJustPressed(EKeys::Q)) Cam->RotateStep(-1);
			if (WasInputKeyJustPressed(EKeys::E)) Cam->RotateStep(1);
			if (WasInputKeyJustPressed(EKeys::MouseScrollUp)) Cam->Zoom(.9f);
			if (WasInputKeyJustPressed(EKeys::MouseScrollDown)) Cam->Zoom(1.1f);
		}
		if (FX.Auto) return;
		namespace Picker = SFLabPicker;
		float MX=0, MY=0;
		int32 VW=0, VH=0;
		GetViewportSize(VW,VH);
		int32 Choice=Picker::NoHit;
		if (!FX.HideUI && WasInputKeyJustPressed(EKeys::LeftMouseButton) && GetMousePosition(MX,MY))
			Choice=Picker::Layout(VW,VH).Hit(MX,MY,FX.Browsing,FX.BrowserPage,FX.Ids.Num(),FX.Ranks[FX.NextPick]);
		if (FX.HideUI || WasInputKeyJustPressed(EKeys::Escape)) FX.Browsing=false;
		if (Choice==Picker::Browse || WasInputKeyJustPressed(EKeys::Tab))
		{
			FX.HideUI=false;
			FX.Browsing=!FX.Browsing;
			FX.BrowserPage=FX.NextPick/Picker::PageSize;
			return;
		}
		if (FX.Browsing)
		{
			const int32 Pages=1+(FX.Ids.Num()-1)/Picker::PageSize;
			if (Choice==Picker::ForwardPage || WasInputKeyJustPressed(EKeys::PageDown)) FX.BrowserPage=(FX.BrowserPage+1)%Pages;
			if (Choice==Picker::BackPage || WasInputKeyJustPressed(EKeys::PageUp)) FX.BrowserPage=(FX.BrowserPage+Pages-1)%Pages;
		}
		if (Choice>=0) Picker::Select(FX,Choice,FX.NextRank);
		if (Choice<=Picker::Rank1) Picker::Select(FX,FX.NextPick,1+Picker::Rank1-Choice);
		if (Choice==Picker::Replay) Picker::Select(FX,FX.NextPick,FX.NextRank);
		if (WasInputKeyJustPressed(EKeys::G)) { FX.Surface = (FX.Surface + 1) % 4; FX.Queue = true; }
		if (WasInputKeyJustPressed(EKeys::F)) { FX.Formation = (FX.Formation + 1) % 3; FX.Queue = true; }
		if (WasInputKeyJustPressed(EKeys::L)) FX.Loop = !FX.Loop;
		if (WasInputKeyJustPressed(EKeys::SpaceBar)) FX.Queue = true;
		const int32 Step = int32(Choice==Picker::Next || WasInputKeyJustPressed(EKeys::Right) || WasInputKeyJustPressed(EKeys::D))
			- int32(Choice==Picker::Previous || WasInputKeyJustPressed(EKeys::Left) || WasInputKeyJustPressed(EKeys::A));
		if (Step)
		{
			Picker::Select(FX,(FX.NextPick + Step + FX.Ids.Num()) % FX.Ids.Num(),FX.NextRank);
		}
		const FKey RankKeys[] = { EKeys::One, EKeys::Two, EKeys::Three };
		for (int32 R = 0; R < FMath::Min(3, FX.Ranks[FX.NextPick]); ++R)
			if (WasInputKeyJustPressed(RankKeys[R])) Picker::Select(FX,FX.NextPick,R+1);
		return;
	}
#endif

	if (M->AtCamp() && !M->IsStatusOpen())
	{
		float XPos = 0, YPos = 0;
		int32 Code = -1;
		if (const ASFHUD* Hud = Cast<ASFHUD>(GetHUD()))
			if (GetMousePosition(XPos, YPos)) Code = Hud->StatusHitAt({XPos, YPos});
		const FVector2D Point(XPos, YPos);
		if (Code >= 0 && !LastStatusMouse.Equals(Point, 1.)) M->CampSelect(Code, false);
		LastStatusMouse = Point;
		auto Press = [this](FKey Key) { return WasInputKeyJustPressed(Key); };
		if (Press(EKeys::Escape) || Press(EKeys::BackSpace) || Press(EKeys::RightMouseButton)) M->CampBack();
		else if (Press(EKeys::LeftMouseButton) && Code >= 0) M->CampSelect(Code, true);
		else if (Press(EKeys::Enter) || Press(EKeys::SpaceBar)) M->CampSelect(-1, true);
		else if (Press(EKeys::Up) || Press(EKeys::W) || Press(EKeys::MouseScrollUp)) M->CampMove(0,-1);
		else if (Press(EKeys::Down) || Press(EKeys::S) || Press(EKeys::MouseScrollDown)) M->CampMove(0,1);
		else if (M->GetState() == ESFState::Learning && (Press(EKeys::Q) || Press(EKeys::E)))
			M->CampSelect(Press(EKeys::Q) ? ASFBattleManager::FStudy::Prev : ASFBattleManager::FStudy::Next,true);
		else if (Press(EKeys::Left) || Press(EKeys::A) || Press(EKeys::Q)) M->CampMove(-1,0);
		else if (Press(EKeys::Right) || Press(EKeys::D) || Press(EKeys::E)) M->CampMove(1,0);
		else if (Press(EKeys::M)) M->ToggleMusic();
		return;
	}

	FHitResult Hit;
	int32 X = -1, Z = -1;
	if (GetHitResultUnderCursor(ECC_Visibility, false, Hit) && M->WorldToTile(Hit.Location, X, Z)) M->HoverTile(X, Z);
	else M->HoverTile(-1, -1);

	if (M->GetState() == ESFState::StageSelect)
	{
		const int32 Count = M->GetStageCount();
		if (WasInputKeyJustPressed(EKeys::Left) || WasInputKeyJustPressed(EKeys::Up))
			M->SelectedStage = (M->SelectedStage + Count - 1) % Count;
		if (WasInputKeyJustPressed(EKeys::Right) || WasInputKeyJustPressed(EKeys::Down))
			M->SelectedStage = (M->SelectedStage + 1) % Count;
		if (WasInputKeyJustPressed(EKeys::Escape) || WasInputKeyJustPressed(EKeys::RightMouseButton)) M->SkipScene();
		else if (WasInputKeyJustPressed(EKeys::Enter) || WasInputKeyJustPressed(EKeys::SpaceBar)) M->Advance();
		else if (WasInputKeyJustPressed(EKeys::LeftMouseButton))
		{
			float MX = 0.f, MY = 0.f;
			if (const ASFHUD* Hud = Cast<ASFHUD>(GetHUD()))
			{
				const int32 Idx = GetMousePosition(MX, MY) ? Hud->StageHitAt(FVector2D(MX, MY)) : -1;
				if (Idx >= 0 && Idx < Count) { M->SelectedStage = Idx; M->Advance(); }
			}
		}
		if (WasInputKeyJustPressed(EKeys::M)) M->ToggleMusic();
		return;
	}

	// title, story and results screens: click / Enter / Space moves on, Esc skips the rest of a story beat
	if (M->InScene())
	{
		if (WasInputKeyJustPressed(EKeys::LeftMouseButton) || WasInputKeyJustPressed(EKeys::Enter) || WasInputKeyJustPressed(EKeys::SpaceBar)) M->Advance();
		if (WasInputKeyJustPressed(EKeys::Escape) || WasInputKeyJustPressed(EKeys::RightMouseButton)) M->SkipScene();
		if (WasInputKeyJustPressed(EKeys::M)) M->ToggleMusic();
		return;
	}

	// the status screen has the whole keyboard and mouse while it's open
	if (M->IsStatusOpen())
	{
		if (M->GetState()==ESFState::Prepare && WasInputKeyJustPressed(EKeys::J))
		{
			M->TrainingPage((M->GetStatus().Academy+1)%5);
			return;
		}
		int32 Code = -1;
		float Sx = 0.f, Sy = 0.f;
		if (const ASFHUD* Hud = Cast<ASFHUD>(GetHUD()))
			if (GetMousePosition(Sx, Sy)) Code = Hud->StatusHitAt(FVector2D(Sx, Sy));
		// only a mouse that moves picks a row, so lists can scroll under a resting pointer
		if (Code >= 0 && !LastStatusMouse.Equals(FVector2D(Sx, Sy), 1.)) M->StatusHover(Code);
		LastStatusMouse = FVector2D(Sx, Sy);
		if (WasInputKeyJustPressed(EKeys::LeftMouseButton)) M->StatusClick(Code);
		if (WasInputKeyJustPressed(EKeys::RightMouseButton) || WasInputKeyJustPressed(EKeys::Escape) || WasInputKeyJustPressed(EKeys::BackSpace)) M->StatusCancel();
		if (WasInputKeyJustPressed(EKeys::Up) || WasInputKeyJustPressed(EKeys::MouseScrollUp)) M->StatusMove(-1);
		if (WasInputKeyJustPressed(EKeys::Down) || WasInputKeyJustPressed(EKeys::MouseScrollDown)) M->StatusMove(1);
		if (WasInputKeyJustPressed(EKeys::Q) || WasInputKeyJustPressed(EKeys::Left)) M->StatusTurn(-1);
		if (WasInputKeyJustPressed(EKeys::E) || WasInputKeyJustPressed(EKeys::Right)) M->StatusTurn(1);
		if (WasInputKeyJustPressed(EKeys::Enter) || WasInputKeyJustPressed(EKeys::SpaceBar)) M->StatusConfirm();
		if (WasInputKeyJustPressed(EKeys::M)) M->ToggleMusic();
		return;
	}

	// the command menu takes the mouse first: hover moves the hand, click picks the row
	int32 Row = -1;
	float Mx = 0.f, My = 0.f;
	if (const ASFHUD* Hud = Cast<ASFHUD>(GetHUD()))
		if (GetMousePosition(Mx, My)) Row = Hud->MenuRowAt(FVector2D(Mx, My));
	if (Row >= 0) M->MenuHover(Row);
	if (WasInputKeyJustPressed(EKeys::P)) Time->TogglePaused();
	// Giving the order starts time again. Menus, aiming and the camera are free while paused.
	const ESFState Asking = M->GetState();
	const bool bPicked = WasInputKeyJustPressed(EKeys::LeftMouseButton) && Row < 0 && X >= 0 &&
		(Asking == ESFState::SelectMove || Asking == ESFState::SelectTarget || Asking == ESFState::SelectFacing);
	const bool bFaced = Asking == ESFState::SelectFacing && (WasInputKeyJustPressed(EKeys::Enter) || WasInputKeyJustPressed(EKeys::SpaceBar));
	if (bPicked || bFaced) Time->SetPaused(false);
	if (WasInputKeyJustPressed(EKeys::LeftMouseButton))
	{
		if (Row >= 0) M->MenuSelect(Row);
		else if (X >= 0) M->ClickTile(X, Z);
	}
	if (WasInputKeyJustPressed(EKeys::RightMouseButton) || WasInputKeyJustPressed(EKeys::Escape) || WasInputKeyJustPressed(EKeys::BackSpace)) M->Cancel();
	if (M->IsFacing())
	{
		// choosing which way to face: the arrow keys point the way they point on screen, whatever the camera angle
		const float CamYaw = PlayerCameraManager ? FMath::DegreesToRadians(PlayerCameraManager->GetCameraRotation().Yaw) : 0.f;
		const FVector2D Fwd(FMath::Cos(CamYaw), FMath::Sin(CamYaw)), Rt(-FMath::Sin(CamYaw), FMath::Cos(CamYaw));
		if (WasInputKeyJustPressed(EKeys::Up)) M->FaceToward(Fwd);
		if (WasInputKeyJustPressed(EKeys::Down)) M->FaceToward(-Fwd);
		if (WasInputKeyJustPressed(EKeys::Right)) M->FaceToward(Rt);
		if (WasInputKeyJustPressed(EKeys::Left)) M->FaceToward(-Rt);
		if (WasInputKeyJustPressed(EKeys::Enter) || WasInputKeyJustPressed(EKeys::SpaceBar)) M->MenuConfirm();
	}
	else
	{
		if (WasInputKeyJustPressed(EKeys::Up)) M->MenuMove(-1);
		if (WasInputKeyJustPressed(EKeys::Down)) M->MenuMove(1);
		if (WasInputKeyJustPressed(EKeys::Enter) || WasInputKeyJustPressed(EKeys::SpaceBar) || WasInputKeyJustPressed(EKeys::Right)) M->MenuConfirm();
		if (WasInputKeyJustPressed(EKeys::Left)) M->Cancel();
	}
	if (WasInputKeyJustPressed(EKeys::W)) M->MenuWait();
	const FKey Digits[9] = {EKeys::One, EKeys::Two, EKeys::Three, EKeys::Four, EKeys::Five, EKeys::Six, EKeys::Seven, EKeys::Eight, EKeys::Nine};
	for (int32 i = 0; i < 9; ++i)
		if (WasInputKeyJustPressed(Digits[i])) M->MenuSelect(i);

	if (Cam)
	{
		if (WasInputKeyJustPressed(EKeys::Q)) Cam->RotateStep(-1);
		if (WasInputKeyJustPressed(EKeys::E)) Cam->RotateStep(1);
		if (WasInputKeyJustPressed(EKeys::MouseScrollUp)) Cam->Zoom(.9f);
		if (WasInputKeyJustPressed(EKeys::MouseScrollDown)) Cam->Zoom(1.1f);
	}
	if (WasInputKeyJustPressed(EKeys::M)) M->ToggleMusic();
	if (WasInputKeyJustPressed(EKeys::T))
		Time->ToggleSlow();
}
