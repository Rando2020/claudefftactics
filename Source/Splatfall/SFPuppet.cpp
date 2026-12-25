#include "SFPuppet.h"

#include "Async/ParallelFor.h"
#include "Engine/Texture2D.h"
#include "ImageCore.h"
#include "ImageUtils.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "SFArt.h"
#include "Splatfall.h"

// ------------------------------------------------------------------ loading
const FSFPuppetData* FSFPuppetData::Get(const std::string& Cls)
{
	static TMap<FString, TSharedPtr<FSFPuppetData>> Cache;
	const FString Key = SFArt::ToStr(Cls);
	if (const TSharedPtr<FSFPuppetData>* Found = Cache.Find(Key)) return Found->Get();
	TSharedPtr<FSFPuppetData> D;
	const FString Dir = FPaths::ProjectDir() / TEXT("RawAssets/Puppets");
	TArray<uint8> Raw;
	FImage Img;
	if (FFileHelper::LoadFileToArray(Raw, *(Dir / (Key + TEXT(".pup"))), FILEREAD_Silent) && FImageUtils::LoadImage(*(Dir / (Key + TEXT(".png"))), Img))
	{
		int64 At = 0;
		auto Read = [&Raw, &At](void* To, int64 Bytes) {
			if (At + Bytes > Raw.Num()) return false;
			FMemory::Memcpy(To, Raw.GetData() + At, Bytes);
			At += Bytes;
			return true;
		};
		static_assert(sizeof(FVert) == 15 * 4 && sizeof(FSolid) == 6 * 4 && sizeof(FVector3f) == 12, "must match build_puppets.py");
		ANSICHAR Magic[4] = {};
		int32 N[6] = {};
		float Dims[2] = {};
		FVector3f J[14];
		TSharedPtr<FSFPuppetData> R = MakeShared<FSFPuppetData>();
		bool bOk = Read(Magic, 4) && FMemory::Memcmp(Magic, "PUP1", 4) == 0 && Read(N, sizeof(N)) && Read(Dims, sizeof(Dims)) && Read(J, sizeof(J));
		bOk = bOk && N[0] > 0 && N[0] < 200000 && N[1] > 0 && N[1] < 400000 && N[2] >= 0 && N[2] < 100000 && N[3] >= 0 && N[3] < 200000;
		if (bOk)
		{
			R->Verts.SetNumUninitialized(N[0]);
			R->Tris.SetNumUninitialized(N[1] * 3);
			R->Tool.SetNumUninitialized(N[2]);
			R->ToolTris.SetNumUninitialized(N[3] * 3);
			bOk = Read(R->Verts.GetData(), R->Verts.Num() * sizeof(FVert)) && Read(R->Tris.GetData(), R->Tris.Num() * 4)
				&& Read(R->Tool.GetData(), R->Tool.Num() * sizeof(FSolid)) && Read(R->ToolTris.GetData(), R->ToolTris.Num() * 4);
			for (int32 i : R->Tris) bOk &= R->Verts.IsValidIndex(i);
			for (int32 i : R->ToolTris) bOk &= R->Tool.IsValidIndex(i);
		}
		if (bOk)
		{
			R->ToolKind = N[4];
			R->bRobe = N[5] != 0;
			R->Tall = Dims[0];
			R->Size = Dims[1];
			for (int32 s = 0; s < 2; ++s)
				for (int32 k = 0; k < 3; ++k)
				{
					R->Arm[s][k] = J[s * 3 + k];
					R->Leg[s][k] = J[6 + s * 3 + k];
				}
			R->Neck = J[12];
			R->Hips = J[13];
			Img.ChangeFormat(ERawImageFormat::BGRA8, EGammaSpace::sRGB);
			R->Tex = SFArt::WithMips(Key, Img);
			const TArrayView64<FColor> Px = Img.AsBGRA8();
			R->Px.Append(Px.GetData(), static_cast<int32>(Px.Num()));
			R->TexSize = FIntPoint(Img.SizeX, Img.SizeY);
			D = R;
		}
		else
		{
			UE_LOG(LogSplatfall, Warning, TEXT("%s.pup is damaged or from another version: run Tools/build_puppets.py"), *Key);
		}
	}
	Cache.Add(Key, D);
	return D.Get();
}

void FSFPose::Towards(const FSFPose& To, float Alpha)
{
	static_assert(sizeof(FSFPose) == Num * sizeof(float), "every field is a float");
	float* A = Data();
	const float* B = To.ArmFwd;
	for (int32 i = 0; i < Num; ++i) A[i] += (B[i] - A[i]) * Alpha;
}

// ------------------------------------------------------------------ poses
namespace
{
template <int32 N>
float Key(const float (&V)[N], const float (&At)[N], float T)
{
	if (T <= At[0]) return V[0];
	for (int32 i = 1; i < N; ++i)
		if (T <= At[i]) return FMath::Lerp(V[i - 1], V[i], FMath::SmoothStep(0.f, 1.f, (T - At[i - 1]) / FMath::Max(At[i] - At[i - 1], 1e-4f)));
	return V[N - 1];
}
} // namespace

FSFPose SFPuppet::Pose(const FSFPuppetData& D, ESFAct Act, float T)
{
	const bool bPole = D.ToolKind == 2 || D.ToolKind == 3, bMace = D.ToolKind == 4, bClub = D.ToolKind == 5, bDagger = D.ToolKind == 1;
	FSFPose P;
	auto Hold = [&P](float Fwd0, float Out0, float Fore0, float Tilt, float Roll) { P.ArmFwd[0] = Fwd0; P.ArmOut[0] = Out0; P.Fore[0] = Fore0; P.Tilt = Tilt; P.Roll = Roll; };
	if (D.ToolKind == 6) Hold(18.f, 26.f, 42.f, 4.f, 14.f);
	else if (bPole) Hold(22.f, 26.f, 34.f, -16.f, 46.f);
	else if (bMace) Hold(10.f, 24.f, 58.f, -8.f, 56.f);
	else if (bClub) { Hold(14.f, 10.f, 40.f, -16.f, 4.f); P.ArmFwd[1] = 6.f; P.ArmOut[1] = 2.f; P.Fore[1] = 16.f; }
	else if (bDagger) { Hold(18.f, 14.f, 50.f, 64.f, 8.f); P.ArmFwd[1] = 10.f; P.ArmOut[1] = 6.f; P.Fore[1] = 40.f; }

	switch (Act)
	{
	case ESFAct::Idle:
	{
		const float B = FMath::Sin(T * 2.3f), B2 = FMath::Sin(T * 2.3f - .9f); // the head and arms follow the chest
		P.Rise = B * 5.f;
		P.Head = -B2 * 2.2f;
		P.Look = FMath::Sin(T * .47f) * 5.f;
		P.ArmFwd[0] += B2 * 2.5f;
		P.ArmFwd[1] -= B2 * 3.f;
		P.ArmOut[1] += B * 1.8f;
		P.Twist = FMath::Sin(T * 1.15f) * 2.f;
		P.Sway = FMath::Sin(T * 1.15f - .6f) * 2.f;
		break;
	}
	case ESFAct::Walk:
	{
		const float A = T * UE_TWO_PI, S = FMath::Sin(A), C = FMath::Cos(A), Amp = D.bRobe ? 26.f : 36.f;
		P.Leg[0] = Amp * S;
		P.Leg[1] = -Amp * S;
		P.Shin[0] = FMath::Max(0.f, C) * 50.f + 4.f;
		P.Shin[1] = FMath::Max(0.f, -C) * 50.f + 4.f;
		P.ArmFwd[0] -= S * (bPole ? 8.f : 20.f);
		P.ArmFwd[1] = S * 32.f;
		P.ArmOut[1] = 4.f;
		P.Rise = FMath::Abs(C) * 15.f - 8.f;
		P.Lean = 7.f;
		P.Twist = S * 8.f;
		P.Sway = FMath::Sin(A - .7f) * 9.f;
		P.Head = -4.f;
		break;
	}
	case ESFAct::Attack:
	{
		if (D.ToolKind == 6)
		{
			const float Draw = FMath::Min(1.f, FMath::Min(T / .32f, (1.f - T) / .35f));
			Hold(18.f + 68.f * Draw, 26.f - 22.f * Draw, 42.f - 38.f * Draw, 4.f, 14.f);
			P.ArmFwd[1] = 38.f * Draw;
			P.Fore[1] = 14.f + 110.f * Draw;
			P.Twist = -32.f * Draw;
			break;
		}
		static const float At[5] = {0.f, .3f, .43f, .56f, 1.f};
		static const float Af[5] = {95.f, 160.f, 104.f, 52.f, 26.f}, Ao[5] = {24.f, 26.f, 12.f, 2.f, 10.f}, Bf[5] = {20.f, 34.f, -14.f, -24.f, 0.f}, Bo[5] = {8.f, 14.f, 14.f, 12.f, 4.f};
		static const float F0[5] = {60.f, 60.f, 18.f, 8.f, 24.f}, F1[5] = {30.f, 40.f, 26.f, 20.f, 16.f}, Ti[5] = {-20.f, -58.f, 42.f, 104.f, 112.f};
		static const float Le[5] = {-6.f, -15.f, 17.f, 24.f, 9.f}, Tw[5] = {16.f, 30.f, -14.f, -28.f, -8.f}, L0[5] = {-6.f, -10.f, 10.f, 16.f, 6.f}, L1[5] = {6.f, 12.f, -20.f, -28.f, -8.f};
		static const float S0[5] = {6.f, 8.f, 4.f, 6.f, 4.f}, S1[5] = {4.f, 6.f, 18.f, 22.f, 8.f}, Ri[5] = {0.f, 8.f, -4.f, -12.f, -3.f}, Hd[5] = {0.f, -6.f, 2.f, 4.f, 2.f};
		const float Lk = D.bRobe ? .55f : 1.f;
		P.ArmFwd[0] = Key(Af, At, T); P.ArmOut[0] = Key(Ao, At, T); P.ArmFwd[1] = Key(Bf, At, T); P.ArmOut[1] = Key(Bo, At, T);
		P.Fore[0] = Key(F0, At, T); P.Fore[1] = Key(F1, At, T); P.Tilt = Key(Ti, At, T); P.Roll = 0.f;
		P.Lean = Key(Le, At, T); P.Twist = Key(Tw, At, T); P.Rise = Key(Ri, At, T); P.Head = Key(Hd, At, T);
		P.Leg[0] = Key(L0, At, T) * Lk; P.Leg[1] = Key(L1, At, T) * Lk; P.Shin[0] = Key(S0, At, T); P.Shin[1] = Key(S1, At, T);
		P.Sway = -P.Lean * .4f;
		break;
	}
	case ESFAct::Cast:
	{
		static const float At[4] = {0.f, .38f, .66f, .8f};
		static const float Af[4] = {50.f, 112.f, 138.f, 84.f}, Ao[4] = {22.f, 30.f, 30.f, 10.f}, Bf[4] = {40.f, 100.f, 128.f, 88.f}, Bo[4] = {14.f, 34.f, 38.f, 12.f};
		static const float F0[4] = {60.f, 40.f, 22.f, 12.f}, F1[4] = {66.f, 46.f, 24.f, 10.f}, Ti[4] = {0.f, -8.f, -4.f, 48.f}, Ro[4] = {30.f, -58.f, -54.f, 0.f};
		static const float Le[4] = {6.f, -5.f, -9.f, 14.f}, Hd[4] = {8.f, -6.f, -12.f, 4.f}, Ri[4] = {-4.f, 6.f, 16.f, -2.f}, Sw[4] = {0.f, -5.f, -9.f, 8.f};
		P.ArmFwd[0] = Key(Af, At, T); P.ArmOut[0] = Key(Ao, At, T); P.ArmFwd[1] = Key(Bf, At, T); P.ArmOut[1] = Key(Bo, At, T);
		P.Fore[0] = Key(F0, At, T); P.Fore[1] = Key(F1, At, T); P.Tilt = Key(Ti, At, T); P.Roll = Key(Ro, At, T);
		P.Lean = Key(Le, At, T); P.Head = Key(Hd, At, T); P.Rise = Key(Ri, At, T); P.Sway = Key(Sw, At, T);
		break;
	}
	case ESFAct::Hit:
		P.ArmFwd[0] = 44.f; P.ArmOut[0] = 30.f; P.ArmFwd[1] = 36.f; P.ArmOut[1] = 30.f; P.Fore[0] = 40.f; P.Fore[1] = 44.f;
		P.Tilt = -30.f; P.Roll = 14.f; P.Lean = -18.f; P.Twist = 12.f; P.Head = -12.f; P.Leg[0] = 14.f; P.Leg[1] = -12.f; P.Shin[0] = 8.f; P.Shin[1] = 14.f; P.Sway = 9.f;
		break;
	case ESFAct::Weak:
	{
		const float B = FMath::Sin(T * 3.6f); // out of breath
		P.ArmFwd[0] = 40.f; P.ArmOut[0] = 16.f; P.ArmFwd[1] = 30.f; P.ArmOut[1] = 4.f; P.Fore[0] = 24.f; P.Fore[1] = 34.f;
		P.Tilt = bPole ? -14.f : 164.f; P.Roll = bPole ? 44.f : 6.f;
		P.Lean = 25.f + B * 2.f; P.Head = 14.f + B * 2.f; P.Leg[0] = 36.f; P.Leg[1] = -22.f; P.Shin[0] = 58.f; P.Shin[1] = 62.f;
		P.Sink = D.bRobe ? 90.f : 118.f;
		break;
	}
	case ESFAct::Slide:
	case ESFAct::Guard:
		P.ArmFwd[0] = 62.f; P.ArmOut[0] = 14.f; P.ArmFwd[1] = 48.f; P.ArmOut[1] = Act == ESFAct::Slide ? 40.f : 8.f; P.Fore[0] = 60.f; P.Fore[1] = Act == ESFAct::Slide ? 20.f : 70.f;
		P.Tilt = -4.f; P.Roll = 20.f; P.Lean = Act == ESFAct::Slide ? -9.f : -5.f; P.Leg[0] = 14.f; P.Leg[1] = -14.f; P.Shin[0] = 14.f; P.Shin[1] = 16.f; P.Sink = 28.f;
		break;
	case ESFAct::Leap:
		P.ArmFwd[0] = 160.f; P.ArmOut[0] = 20.f; P.ArmFwd[1] = -30.f; P.ArmOut[1] = 24.f; P.Fore[0] = 20.f; P.Fore[1] = 30.f; P.Tilt = -46.f;
		P.Lean = -8.f; P.Leg[0] = 44.f; P.Leg[1] = -20.f; P.Shin[0] = 74.f; P.Shin[1] = 40.f; P.Sway = -10.f;
		break;
	case ESFAct::Cheer:
	{
		const float B = FMath::Max(0.f, FMath::Sin(T * 7.f));
		P.ArmFwd[0] = 156.f + B * 10.f; P.ArmOut[0] = 20.f; P.ArmFwd[1] = 20.f + B * 30.f; P.ArmOut[1] = 14.f; P.Fore[0] = 14.f; P.Fore[1] = 40.f + B * 40.f;
		P.Tilt = -4.f; P.Roll = 6.f; P.Lean = -5.f; P.Head = -8.f; P.Rise = B * 26.f; P.Shin[0] = P.Shin[1] = 6.f + B * 14.f;
		break;
	}
	}
	return P;
}

// ------------------------------------------------------------------ posing the mesh
namespace
{
struct FRot
{
	FVector3f X, Y, Z; // rows
	FVector3f operator*(const FVector3f& V) const { return FVector3f(X | V, Y | V, Z | V); }
};
// yaw * roll * pitch, in the drawing's axes (the same order as build_puppets.py)
FRot Rot(float Ax, float Ay, float Az)
{
	float Sx, Cx, Sy, Cy, Sz, Cz;
	FMath::SinCos(&Sx, &Cx, FMath::DegreesToRadians(Ax));
	FMath::SinCos(&Sy, &Cy, FMath::DegreesToRadians(Ay));
	FMath::SinCos(&Sz, &Cz, FMath::DegreesToRadians(Az));
	FRot R;
	R.X = FVector3f(Cy * Cz, -Cy * Sz * Cx + Sy * Sx, Cy * Sz * Sx + Sy * Cx);
	R.Y = FVector3f(Sz, Cz * Cx, -Cz * Sx);
	R.Z = FVector3f(-Sy * Cz, Sy * Sz * Cx + Cy * Sx, -Sy * Sz * Sx + Cy * Cx);
	return R;
}
FRot Mul(const FRot& A, const FRot& B)
{
	auto Row = [&B](const FVector3f& V) { return B.X * V.X + B.Y * V.Y + B.Z * V.Z; };
	return {Row(A.X), Row(A.Y), Row(A.Z)};
}
struct FBone
{
	FRot R;
	FVector3f At;
	void Turn(FVector3f& P, float W) const
	{
		if (W > .001f) P += (R * (P - At) + At - P) * W;
	}
};
float Smooth(float E0, float E1, float V)
{
	const float T = FMath::Clamp((V - E0) / (E1 - E0), 0.f, 1.f);
	return T * T * (3.f - 2.f * T);
}
constexpr float HeadSize = 1.2f, Wide = 1.12f, Pitch = 8.f;
} // namespace

void SFPuppet::Build(const FSFPuppetData& D, const FSFPose& P, float Yaw, float CmPerPx, float Stretch, float Ink, FFrame& Out)
{
	const int32 Nb = D.Verts.Num(), Nt = D.Tool.Num(), N = Nb + Nt;
	if (Out.Pos.Num() != N * 2)
	{
		// body, weapon, then the same again as the ink outline
		Out.Pos.SetNumZeroed(N * 2);
		Out.Nrm.SetNumZeroed(N * 2);
		Out.UV.SetNumZeroed(N * 2);
		Out.Col.SetNumZeroed(N * 2);
		Out.Tris.Reset();
		for (int32 c = 0; c < 2; ++c)
		{
			for (int32 i : D.Tris) Out.Tris.Add(i + c * N);
			for (int32 i : D.ToolTris) Out.Tris.Add(i + Nb + c * N);
		}
		for (int32 i = 0; i < Nb; ++i) Out.UV[i] = Out.UV[i + N] = FVector2D(D.Verts[i].UV);
		Out.bTopology = true;
	}

	FBone ForeB[2], ArmB[2], LegB[2], ShinB[2];
	for (int32 s = 0; s < 2; ++s)
	{
		const float Side = s == 0 ? -1.f : 1.f;
		ForeB[s] = {Rot(-P.Fore[s], 0.f, 0.f), D.Arm[s][1]};
		ArmB[s] = {Mul(Rot(0.f, 0.f, Side * P.ArmOut[s]), Rot(-P.ArmFwd[s], 0.f, 0.f)), D.Arm[s][0]};
		LegB[s] = {Rot(-P.Leg[s], 0.f, 0.f), D.Leg[s][0]};
		ShinB[s] = {Rot(P.Shin[s], 0.f, 0.f), D.Leg[s][1]};
	}
	const FBone SkirtB{Rot(P.Sway, 0.f, 0.f), D.Hips}, HeadB{Rot(P.Head, P.Look, 0.f), D.Neck}, BodyB{Rot(P.Lean, P.Twist, 0.f), D.Hips};
	const FRot Turn = Rot(0.f, Yaw, 0.f), ToolR = Rot(P.Tilt + P.ArmFwd[0] + P.Fore[0], 0.f, P.Roll);
	const float Cp = FMath::Cos(FMath::DegreesToRadians(Pitch)), Sp = FMath::Sin(FMath::DegreesToRadians(Pitch));
	const float HipY = D.Hips.Y;

	auto Finish = [&](FVector3f Q) {
		Q.X *= Wide;
		Q.Y += P.Rise;
		if (P.Sink > 0.f) Q.Y -= Smooth(0.f, HipY, Q.Y) * P.Sink;
		Q = Turn * Q;
		// screen right, towards the camera, up
		return FVector(Q.X * CmPerPx, (Q.Y * Sp + Q.Z * Cp) * CmPerPx, (Q.Y * Cp - Q.Z * Sp) * CmPerPx * Stretch);
	};
	ParallelFor(TEXT("SFPuppetSkin"), Nb, 600, [&](int32 i) {
		const FSFPuppetData::FVert& V = D.Verts[i];
		FVector3f Q = V.P;
		for (int32 s = 0; s < 2; ++s)
		{
			ShinB[s].Turn(Q, V.W[6 + s * 2]);
			LegB[s].Turn(Q, V.W[5 + s * 2]);
		}
		SkirtB.Turn(Q, V.W[9] * .6f);
		Q += (Q - D.Neck) * V.W[4] * (HeadSize - 1.f);
		HeadB.Turn(Q, V.W[4]);
		for (int32 s = 0; s < 2; ++s)
		{
			ForeB[s].Turn(Q, V.W[1 + s * 2]);
			ArmB[s].Turn(Q, V.W[s * 2]);
		}
		BodyB.Turn(Q, FMath::Max(Smooth(HipY - 30.f, HipY + 60.f, Q.Y), FMath::Min(1.f, V.W[0] + V.W[2])));
		Out.Pos[i] = Finish(Q);
	});
	for (int32 i = 0; i < Nt; ++i)
	{
		FVector3f Q = ToolR * D.Tool[i].P + D.Arm[0][2] + FVector3f(0.f, 0.f, 10.f);
		ForeB[0].Turn(Q, 1.f);
		ArmB[0].Turn(Q, 1.f);
		BodyB.Turn(Q, 1.f);
		Out.Pos[Nb + i] = Finish(Q);
	}
	// keep the boots on the floor: a wide stance swings a foot below it, so raise the whole body to match
	double Low = 0.;
	for (int32 i = 0; i < Nb; ++i) Low = FMath::Min(Low, Out.Pos[i].Z);
	if (Low < -1.) for (int32 i = 0; i < N; ++i) Out.Pos[i].Z -= Low + 1.;

	// normals from the posed surface: a soft key light, and the direction the outline grows in
	for (int32 i = 0; i < N; ++i) Out.Nrm[i] = FVector::ZeroVector;
	const int32 HalfTris = Out.Tris.Num() / 2;
	for (int32 t = 0; t < HalfTris; t += 3)
	{
		const int32 a = Out.Tris[t], b = Out.Tris[t + 1], c = Out.Tris[t + 2];
		const FVector F = (Out.Pos[b] - Out.Pos[a]) ^ (Out.Pos[c] - Out.Pos[a]);
		Out.Nrm[a] += F;
		Out.Nrm[b] += F;
		Out.Nrm[c] += F;
	}
	const FVector Light = FVector(-.45f, .62f, .64f).GetSafeNormal();
	ParallelFor(TEXT("SFPuppetShade"), N, 800, [&](int32 i) {
		FVector Nn = Out.Nrm[i].GetSafeNormal();
		Out.Nrm[i] = Nn;
		if (i < Nb)
		{
			const float L = static_cast<float>(FMath::Abs(Nn.Y)) * .5f + static_cast<float>(FMath::Max(0., (Nn.Y < 0. ? -Nn : Nn) | Light)) * .5f;
			const uint8 S = static_cast<uint8>(FMath::Clamp(196.f + 59.f * FMath::Min(1.f, L * 1.25f), 0.f, 255.f));
			Out.Col[i] = FColor(S, S, FMath::Min(255, S + 6), 255);
		}
		else
		{
			const FVector3f& C = D.Tool[i - Nb].C;
			Out.Col[i] = FLinearColor(FMath::Pow(C.X, 2.2f), FMath::Pow(C.Y, 2.2f), FMath::Pow(C.Z, 2.2f), 0.f).ToFColor(false);
			Out.Col[i].A = 0;
		}
		// the outline: pushed out across the screen and tucked just behind
		const FVector2D Flat(Nn.X, Nn.Z);
		const FVector2D Dir = Flat.GetSafeNormal();
		const float Edge = FMath::Clamp(static_cast<float>(Flat.Size()) * 1.6f, 0.f, 1.f);
		const float Sg = i < Nb && Nn.Y < -.15 ? 0.f : 1.f; // the far side doesn't need one
		Out.Pos[N + i] = Out.Pos[i] + FVector(Dir.X * Ink * Edge * Sg, -3.2, Dir.Y * Ink * Edge * Sg);
		Out.Nrm[N + i] = Nn;
		Out.Col[N + i] = FColor(6, 3, 3, 0);
	});
}
