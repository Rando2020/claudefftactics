#pragma once

#include "CoreMinimal.h"
#include "SFPuppet.h"
#include <string>

class UTexture2D;

// Fully 3D characters: RawAssets/Models/<class>.mdl, made from a rigged glTF by Tools/build_models.py. They're skinned on the CPU
// and drawn like the puppets, with the same paint, light and ink, so both kinds can share a board.
enum class ESFClip : uint8 { Idle, Run, Guard, Attack, Cast, Hit, Jump, Weak, Cheer, Num }; // the order of CLIPS in build_models.py

struct FSFModelData
{
	struct FVert
	{
		FVector3f P; // metres: X to the viewer's right, Y up from the soles, Z towards the viewer
		FVector2f UV;
		float W[4];
		FLinearColor C; // alpha 1 is painted, 0 is this plain colour
		uint8 J[4];
	};
	TArray<FVert> Verts;
	TArray<int32> Tris;
	int32 Joints = 0;
	TArray<float> Clips[static_cast<int32>(ESFClip::Num)]; // 3 x 4 skinning matrices, row by row, for each joint of each frame
	int32 Frames[static_cast<int32>(ESFClip::Num)] = {};
	float Fps = 30.f;
	float Tall = 1.8f;
	UTexture2D* Tex = nullptr;
	TArray<FColor> Px; // the painting on the CPU, for dissolving into splats
	FIntPoint TexSize = FIntPoint::ZeroValue;

	static const FSFModelData* Get(const std::string& Cls); // null if that class has no model
	float Length(ESFClip Clip) const { return FMath::Max(1, Frames[static_cast<int32>(Clip)] - 1) / Fps; }
	FLinearColor Paint(int32 Vert) const;
};

namespace SFModel
{
// The skeleton at a moment of a clip. Looping clips wrap; the others hold their ends.
void Sample(const FSFModelData& D, ESFClip Clip, float Seconds, bool bLoop, TArray<float>& Out);
// Skins and lays the body out in card space, exactly as SFPuppet::Build does. bGround keeps the lowest point on the floor.
void Build(const FSFModelData& D, const TArray<float>& Bones, float Yaw, float CmPerM, float Stretch, float Ink, bool bGround, SFPuppet::FFrame& Out);
} // namespace SFModel
