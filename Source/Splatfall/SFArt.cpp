#include "SFArt.h"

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

const FSheet* Sprites(const std::string& Cls)
{
	static TMap<FString, TSharedPtr<FSheet>> Cache;
	const FString Key = ToStr(Cls);
	if (const TSharedPtr<FSheet>* Found = Cache.Find(Key)) return Found->Get();
	TSharedPtr<FSheet> Sheet;
	const FString Rel = TEXT("Sprites/") + Key;
	FImage Img;
	if (UTexture2D* T = Load(Rel, true))
		if (FImageUtils::LoadImage(*(FPaths::ProjectDir() / TEXT("RawAssets") / (Rel + TEXT(".png"))), Img) && Img.SizeX == SheetCell * SheetCols && Img.SizeY == SheetCell * SheetRows)
		{
			Img.ChangeFormat(ERawImageFormat::BGRA8, EGammaSpace::sRGB);
			Sheet = MakeShared<FSheet>();
			Sheet->Tex = T;
			const TArrayView64<FColor> Px = Img.AsBGRA8();
			Sheet->Px.Append(Px.GetData(), static_cast<int32>(Px.Num()));
		}
	Cache.Add(Key, Sheet);
	return Sheet.Get();
}
} // namespace SFArt
