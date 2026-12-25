#include "TacticalPlayerController.h"

#include "SFCameraPawn.h"
#include "TacticalTimeComponent.h"

ATacticalPlayerController::ATacticalPlayerController()
{
	bShowMouseCursor = true;
	Time = CreateDefaultSubobject<UTacticalTimeComponent>(TEXT("Time"));
}

void ATacticalPlayerController::BeginPlay()
{
	Super::BeginPlay();
	FInputModeGameAndUI Mode;
	Mode.SetHideCursorDuringCapture(false);
	Mode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
	SetInputMode(Mode);
}

void ATacticalPlayerController::PlayerTick(float DeltaTime)
{
	Super::PlayerTick(DeltaTime);
	if (!bPollSharedKeys) return;
	ReadTimeKeys();
	ReadCameraKeys();
}

void ATacticalPlayerController::ReadTimeKeys()
{
	if (!IsValid(Time)) return;
	if (WasInputKeyJustPressed(PauseKey)) Time->TogglePaused();
	if (WasInputKeyJustPressed(SlowKey)) Time->ToggleSlow();
}

void ATacticalPlayerController::ReadCameraKeys()
{
	ASFCameraPawn* Cam = Cast<ASFCameraPawn>(GetPawn());
	if (!IsValid(Cam)) return;
	if (WasInputKeyJustPressed(EKeys::Q)) Cam->RotateStep(-1);
	if (WasInputKeyJustPressed(EKeys::E)) Cam->RotateStep(1);
	if (WasInputKeyJustPressed(EKeys::MouseScrollUp)) Cam->Zoom(.9f);
	if (WasInputKeyJustPressed(EKeys::MouseScrollDown)) Cam->Zoom(1.1f);
}
