#include "SFArt.h"

#include "Core/SFCore.h"

#include "Engine/Texture2D.h"
#include "ImageCore.h"
#include "ImageUtils.h"
#include "Misc/Paths.h"
#include "UObject/StrongObjectPtr.h"

namespace SFArt
{
UTexture2D* Load(const FString& RelPath, bool bPixelArt)
{
	static TMap<FString, TStrongObjectPtr<UTexture2D>> Cache;
	if (const TStrongObjectPtr<UTexture2D>* Found = Cache.Find(RelPath)) return Found->Get();
	UTexture2D* T = nullptr;
	const FString File = FPaths::ProjectDir() / TEXT("RawAssets") / (RelPath + TEXT(".png"));
	if (FPaths::FileExists(File)) T = FImageUtils::ImportFileAsTexture2D(File);
	if (T)
	{
		if (bPixelArt) T->Filter = TF_Nearest;
		T->LODGroup = TEXTUREGROUP_UI;
		T->UpdateResource();
	}
	Cache.Add(RelPath, TStrongObjectPtr<UTexture2D>(T));
	return T;
}

UTexture2D* AbilityIcon(const FString& Id, int32 Rank)
{
	if (Rank >= 2)
		if (UTexture2D* Ranked = Icon(Id + (Rank == 2 ? TEXT("_2") : TEXT("_3")))) return Ranked;
	if (UTexture2D* Own = Icon(Id)) return Own;
	const FString Family = ToStr(sf::ElementFX(TCHAR_TO_UTF8(*Id)));
	return Family == Id ? nullptr : Icon(Family);
}

UTexture2D* WithMips(const FString& Name, const FImage& Img)
{
	static TMap<FString, TStrongObjectPtr<UTexture2D>> Cache;
	if (const TStrongObjectPtr<UTexture2D>* Found = Cache.Find(Name)) return Found->Get();
	UTexture2D* T = UTexture2D::CreateTransient(Img.SizeX, Img.SizeY, PF_B8G8R8A8);
	if (!T) return nullptr;
	T->SRGB = true;
	T->NeverStream = true;
	T->Filter = TF_Trilinear;
	const TArrayView64<const FColor> First = Img.AsBGRA8();
	TArray<FColor> Level(First.GetData(), static_cast<int32>(First.Num()));
	int32 W = Img.SizeX, H = Img.SizeY;
	for (int32 m = 0;; ++m)
	{
		if (m > 0) T->GetPlatformData()->Mips.Add(new FTexture2DMipMap(W, H, 1));
		FTexture2DMipMap& Mip = T->GetPlatformData()->Mips[m];
		Mip.BulkData.Lock(LOCK_READ_WRITE);
		FMemory::Memcpy(Mip.BulkData.Realloc(static_cast<int64>(W) * H * sizeof(FColor)), Level.GetData(), static_cast<int64>(W) * H * sizeof(FColor));
		Mip.BulkData.Unlock();
		if (m >= 5 || W < 8 || H < 8) break;
		const int32 W2 = W / 2, H2 = H / 2;
		TArray<FColor> Next;
		Next.SetNumUninitialized(W2 * H2);
		for (int32 y = 0; y < H2; ++y)
			for (int32 x = 0; x < W2; ++x)
			{
				const FColor &A = Level[y * 2 * W + x * 2], &B = Level[y * 2 * W + x * 2 + 1], &C = Level[(y * 2 + 1) * W + x * 2], &E = Level[(y * 2 + 1) * W + x * 2 + 1];
				Next[y * W2 + x] = FColor((A.R + B.R + C.R + E.R + 2) / 4, (A.G + B.G + C.G + E.G + 2) / 4, (A.B + B.B + C.B + E.B + 2) / 4, (A.A + B.A + C.A + E.A + 2) / 4);
			}
		Level = MoveTemp(Next);
		W = W2;
		H = H2;
	}
	T->UpdateResource();
	Cache.Add(Name, TStrongObjectPtr<UTexture2D>(T));
	return T;
}
} // namespace SFArt
