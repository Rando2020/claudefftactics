#include "SFModel.h"

#include "Async/ParallelFor.h"
#include "Engine/Texture2D.h"
#include "ImageCore.h"
#include "ImageUtils.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "SFArt.h"
#include "Splatfall.h"

const FSFModelData* FSFModelData::Get(const std::string& Cls)
{
	static TMap<FString, TSharedPtr<FSFModelData>> Cache;
	const FString Key = SFArt::ToStr(Cls);
	if (const TSharedPtr<FSFModelData>* Found = Cache.Find(Key)) return Found->Get();
	TSharedPtr<FSFModelData> D;
	const FString Path = FPaths::ProjectDir() / TEXT("RawAssets/Models") / Key;
	TArray<uint8> Raw;
	FImage Img;
	if (FFileHelper::LoadFileToArray(Raw, *(Path + TEXT(".mdl")), FILEREAD_Silent) && FImageUtils::LoadImage(*(Path + TEXT(".png")), Img))
	{
		constexpr int32 Kinds = static_cast<int32>(ESFClip::Num);
		int64 At = 0;
		auto Read = [&Raw, &At](void* To, int64 Bytes) {
			if (At + Bytes > Raw.Num()) return false;
			FMemory::Memcpy(To, Raw.GetData() + At, Bytes);
			At += Bytes;
			return true;
		};
		static_assert(sizeof(FVert) == 56, "must match build_models.py");
		ANSICHAR Magic[4] = {};
		int32 N[5] = {};
		TSharedPtr<FSFModelData> R = MakeShared<FSFModelData>();
		bool bOk = Read(Magic, 4) && FMemory::Memcmp(Magic, "MDL1", 4) == 0 && Read(N, sizeof(N)) && Read(&R->Tall, 4) && Read(R->Frames, sizeof(R->Frames));
		bOk = bOk && N[0] > 0 && N[0] < 200000 && N[1] > 0 && N[1] < 400000 && N[2] > 0 && N[2] < 255 && N[3] == Kinds && N[4] > 0;
		if (bOk)
		{
			R->Joints = N[2];
			R->Fps = static_cast<float>(N[4]);
			R->Verts.SetNumUninitialized(N[0]);
			R->Tris.SetNumUninitialized(N[1] * 3);
			bOk = Read(R->Verts.GetData(), static_cast<int64>(N[0]) * sizeof(FVert)) && Read(R->Tris.GetData(), static_cast<int64>(N[1]) * 12);
			for (int32 k = 0; bOk && k < Kinds; ++k)
			{
				bOk = R->Frames[k] > 0 && R->Frames[k] < 2000;
				if (!bOk) break;
				R->Clips[k].SetNumUninitialized(R->Frames[k] * R->Joints * 12);
				bOk = Read(R->Clips[k].GetData(), static_cast<int64>(R->Clips[k].Num()) * 4);
			}
			for (int32 i = 0; bOk && i < R->Tris.Num(); ++i) bOk = R->Verts.IsValidIndex(R->Tris[i]);
			for (int32 i = 0; bOk && i < R->Verts.Num(); ++i)
				for (uint8 J : R->Verts[i].J) bOk = bOk && J < R->Joints;
		}
		if (bOk)
		{
			Img.ChangeFormat(ERawImageFormat::BGRA8, EGammaSpace::sRGB);
			R->Tex = SFArt::WithMips(TEXT("Model_") + Key, Img);
			const TArrayView64<FColor> Pixels = Img.AsBGRA8();
			R->Px.Append(Pixels.GetData(), static_cast<int32>(Pixels.Num()));
			R->TexSize = FIntPoint(Img.SizeX, Img.SizeY);
			D = R;
		}
		else
		{
			UE_LOG(LogSplatfall, Warning, TEXT("%s.mdl is damaged or from another version: run Tools/build_models.py"), *Key);
		}
	}
	Cache.Add(Key, D);
	return D.Get();
}

FLinearColor FSFModelData::Paint(int32 Vert) const
{
	const FVert& V = Verts[Vert];
	if (V.C.A < .5f) return FLinearColor(V.C.R, V.C.G, V.C.B, 1.f);
	const int32 X = FMath::Clamp(static_cast<int32>(V.UV.X * TexSize.X), 0, TexSize.X - 1), Y = FMath::Clamp(static_cast<int32>(V.UV.Y * TexSize.Y), 0, TexSize.Y - 1);
	return FLinearColor::FromSRGBColor(Px[Y * TexSize.X + X]);
}

void SFModel::Sample(const FSFModelData& D, ESFClip Clip, float Seconds, bool bLoop, TArray<float>& Out)
{
	const int32 K = static_cast<int32>(Clip), Last = D.Frames[K] - 1, Size = D.Joints * 12;
	float F = Seconds * D.Fps;
	F = bLoop && Last > 0 ? FMath::Fmod(FMath::Max(F, 0.f), static_cast<float>(Last)) : FMath::Clamp(F, 0.f, static_cast<float>(Last));
	const int32 A = FMath::Min(FMath::FloorToInt(F), Last), B = FMath::Min(A + 1, Last);
	const float T = F - A;
	const float *Fa = D.Clips[K].GetData() + A * Size, *Fb = D.Clips[K].GetData() + B * Size;
	Out.SetNumUninitialized(Size);
	for (int32 i = 0; i < Size; ++i) Out[i] = FMath::Lerp(Fa[i], Fb[i], T);
}

void SFModel::Build(const FSFModelData& D, const TArray<float>& Bones, float Yaw, float CmPerM, float Stretch, float Ink, bool bGround, SFPuppet::FFrame& Out)
{
	const int32 N = D.Verts.Num();
	if (Out.Pos.Num() != N * 2)
	{
		// the body, then the same again as the ink outline
		Out.Pos.SetNumZeroed(N * 2);
		Out.Nrm.SetNumZeroed(N * 2);
		Out.UV.SetNumZeroed(N * 2);
		Out.Col.SetNumZeroed(N * 2);
		Out.Tris.Reset();
		for (int32 c = 0; c < 2; ++c)
			for (int32 i : D.Tris) Out.Tris.Add(i + c * N);
		for (int32 i = 0; i < N; ++i) Out.UV[i] = Out.UV[i + N] = FVector2D(D.Verts[i].UV);
		Out.bTopology = true;
	}

	constexpr float Pitch = 8.f; // leaned back a touch towards the camera, like the puppets
	const float Cy = FMath::Cos(FMath::DegreesToRadians(Yaw)), Sy = FMath::Sin(FMath::DegreesToRadians(Yaw));
	const float Cp = FMath::Cos(FMath::DegreesToRadians(Pitch)), Sp = FMath::Sin(FMath::DegreesToRadians(Pitch));
	const float* M = Bones.GetData();
	ParallelFor(TEXT("SFModelSkin"), N, 1000, [&](int32 i) {
		const FSFModelData::FVert& V = D.Verts[i];
		FVector3f Q = FVector3f::ZeroVector;
		for (int32 k = 0; k < 4; ++k)
		{
			if (V.W[k] <= 0.f) continue;
			const float* B = M + V.J[k] * 12;
			Q += V.W[k] * FVector3f(B[0] * V.P.X + B[1] * V.P.Y + B[2] * V.P.Z + B[3], B[4] * V.P.X + B[5] * V.P.Y + B[6] * V.P.Z + B[7], B[8] * V.P.X + B[9] * V.P.Y + B[10] * V.P.Z + B[11]);
		}
		const float X = Q.X * Cy + Q.Z * Sy, Z = Q.Z * Cy - Q.X * Sy;
		Out.Pos[i] = FVector(X * CmPerM, (Q.Y * Sp + Z * Cp) * CmPerM, (Q.Y * Cp - Z * Sp) * CmPerM * Stretch);
	});
	double Low = 1e9;
	for (int32 i = 0; i < N; ++i) Low = FMath::Min(Low, Out.Pos[i].Z);
	if (bGround || Low < -1.) for (int32 i = 0; i < N; ++i) Out.Pos[i].Z -= Low + (bGround ? 0. : 1.);

	for (int32 i = 0; i < N; ++i) Out.Nrm[i] = FVector::ZeroVector;
	for (int32 t = 0; t < D.Tris.Num(); t += 3)
	{
		const int32 a = D.Tris[t], b = D.Tris[t + 1], c = D.Tris[t + 2];
		const FVector F = (Out.Pos[c] - Out.Pos[a]) ^ (Out.Pos[b] - Out.Pos[a]); // card space is mirrored, so this points outwards
		Out.Nrm[a] += F;
		Out.Nrm[b] += F;
		Out.Nrm[c] += F;
	}
	const FVector Light = FVector(-.45f, .62f, .64f).GetSafeNormal();
	ParallelFor(TEXT("SFModelShade"), N, 1000, [&](int32 i) {
		const FVector Nn = Out.Nrm[i].GetSafeNormal();
		Out.Nrm[i] = Nn;
		const FLinearColor& C = D.Verts[i].C;
		const float L = static_cast<float>(FMath::Max(0., (Nn.Y < 0. ? -Nn : Nn) | Light));
		const float S = .72f + .28f * FMath::SmoothStep(.1f, .8f, L);
		Out.Col[i] = FLinearColor(C.R * S, C.G * S, FMath::Min(1.f, C.B * (S + .02f)), 1.f).ToFColor(false);
		Out.Col[i].A = C.A > .5f ? 255 : 0;
		// the outline: pushed out across the screen and tucked just behind
		const FVector2D Flat(Nn.X, Nn.Z);
		const FVector2D Dir = Flat.GetSafeNormal();
		// a flat top (a hat brim, a cape's shoulders) gets none: seen from above, a raised copy would lie over it
		const float Level = static_cast<float>(FMath::SmoothStep(.55, .85, Nn.Z));
		const float Edge = Nn.Y < -.3 ? 0.f : FMath::Clamp(static_cast<float>(Flat.Size()) * 1.6f, 0.f, 1.f) * (1.f - Level);
		Out.Pos[N + i] = Out.Pos[i] + FVector(Dir.X * Ink * Edge, -3.2, Dir.Y * Ink * Edge);
		Out.Nrm[N + i] = Nn;
		Out.Col[N + i] = FColor(6, 3, 3, 0);
	});
}
