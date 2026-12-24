#pragma once

#include "CoreMinimal.h"
#include "ProceduralMeshComponent.h"
#include <string>

class UTexture2D;

// 2.5D characters: a drawing's front and back wrapped over a rounded body, posed by a small skeleton every frame.
// Built from the turnaround sheets by Tools/build_puppets.py.
struct FSFPuppetData
{
	struct FVert
	{
		FVector3f P;  // drawing pixels: X to the viewer's right, Y up from the soles, Z towards the viewer
		FVector2f UV;
		float W[10];  // arm0 fore0 arm1 fore1 head leg0 shin0 leg1 shin1 skirt; side 0 is the character's right hand
	};
	struct FSolid { FVector3f P, C; };
	TArray<FVert> Verts;
	TArray<int32> Tris;
	TArray<FSolid> Tool; // the weapon, gripped at the origin and pointing up
	TArray<int32> ToolTris;
	FVector3f Arm[2][3], Leg[2][3], Neck, Hips;
	float Tall = 1000.f; // drawing pixels from sole to crown
	float Size = 1.f;    // against the knight
	int32 ToolKind = 0;  // sword dagger staff darkstaff mace club
	bool bRobe = false;
	UTexture2D* Tex = nullptr;
	TArray<FColor> Px; // the drawing on the CPU, for dissolving into splats
	FIntPoint TexSize = FIntPoint::ZeroValue;

	static const FSFPuppetData* Get(const std::string& Cls); // null if that class hasn't been rigged
};

// Joint angles in degrees; 0 is how the drawing stands.
struct FSFPose
{
	float ArmFwd[2] = {10.f, 4.f}, ArmOut[2] = {13.f, 3.f}, Fore[2] = {24.f, 14.f};
	float Tilt = 128.f, Roll = 0.f; // the weapon's lean: 0 upright, 90 level, 180 pointing down
	float Leg[2] = {4.f, -4.f}, Shin[2] = {3.f, 5.f};
	float Head = 0.f, Look = 0.f, Lean = 0.f, Twist = 0.f, Rise = 0.f, Sink = 0.f, Sway = 0.f;

	static constexpr int32 Num = 19;
	float* Data() { return ArmFwd; }
	void Towards(const FSFPose& To, float Alpha);
};

enum class ESFAct : uint8 { Idle, Walk, Slide, Attack, Cast, Hit, Weak, Guard, Cheer, Leap };

namespace SFPuppet
{
// The pose for an action. T: seconds for looping actions (steps for Walk), 0..1 through the action for the others.
FSFPose Pose(const FSFPuppetData& D, ESFAct Act, float T);

struct FFrame // reused between frames
{
	TArray<FVector> Pos;
	TArray<FVector> Nrm;
	TArray<FVector2D> UV;
	TArray<FColor> Col; // rgb multiplies the drawing; alpha 0 uses rgb alone (weapon, ink)
	TArray<int32> Tris;
	TArray<FProcMeshTangent> Tan;
	bool bTopology = false;
};
// Poses the body and lays it out in card space (cm): X across the screen, Y towards the camera, Z up.
// Yaw: 0 faces the camera, 90 the right of the screen, 180 away.
void Build(const FSFPuppetData& D, const FSFPose& P, float Yaw, float CmPerPx, float Stretch, float Ink, FFrame& Out);
} // namespace SFPuppet
