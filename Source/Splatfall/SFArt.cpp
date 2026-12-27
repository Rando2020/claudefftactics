#include "SFArt.h"

#include "Core/SFCore.h"
#include "SFSpellStyle.h"

#include "Engine/Texture2D.h"
#include "ImageCore.h"
#include "ImageUtils.h"
#include "Misc/Paths.h"
#include "Misc/FileHelper.h"
#include "UObject/StrongObjectPtr.h"

namespace SFArt
{
// Indexed XPM2 art. The project palette uses two printable characters per pixel.
static UTexture2D* ReadPaletteArt(const FString& Path)
{
	TArray<FString> Lines;
	if (!FFileHelper::LoadFileToStringArray(Lines, *Path) || Lines.Num()<3 || Lines[0]!=TEXT("! XPM2")) return nullptr;
	TArray<FString> Header;
	Lines[1].ParseIntoArrayWS(Header);
	if (Header.Num()!=4 || Header[3]!=TEXT("2")) return nullptr;
	const int32 Width=FCString::Atoi(*Header[0]), Height=FCString::Atoi(*Header[1]), Count=FCString::Atoi(*Header[2]);
	if (Width<1 || Width>2048 || Height<1 || Height>2048 || Count<1 || Count>4096 || Lines.Num()!=Count+Height+2) return nullptr;
	TMap<uint32,FColor> Palette;
	auto Code=[](const FString& Row,int32 Offset) { return uint32(Row[Offset])*256u+uint32(Row[Offset+1]); };
	for (int32 I=0;I<Count;++I)
	{
		const FString& Row=Lines[I+2];
		if (Row.Len()==9 && Row.Mid(2)==TEXT(" c None")) { Palette.Add(Code(Row,0),FColor::Transparent); continue; }
		if (Row.Len()!=12 || Row.Mid(2,4)!=TEXT(" c #")) return nullptr;
		Palette.Add(Code(Row,0),FColor::FromHex(Row.Right(6)));
	}
	TArray<FColor> Pixels;
	Pixels.Reserve(Width*Height);
	for (int32 Y=0;Y<Height;++Y)
	{
		const FString& Row=Lines[2+Count+Y];
		if (Row.Len()!=2*Width) return nullptr;
		for (int32 X=0;X<Width;++X)
		{
			const FColor* Pixel=Palette.Find(Code(Row,X*2));
			if (!Pixel) return nullptr;
			Pixels.Add(*Pixel);
		}
	}
	UTexture2D* Texture=UTexture2D::CreateTransient(Width,Height,PF_B8G8R8A8);
	if (!Texture) return nullptr;
	auto& Bulk=Texture->GetPlatformData()->Mips[0].BulkData;
	void* Dst=Bulk.Lock(LOCK_READ_WRITE);
	FMemory::Memcpy(Dst,Pixels.GetData(),Pixels.Num()*sizeof(FColor));
	Bulk.Unlock();
	return Texture;
}

UTexture2D* Load(const FString& RelPath, bool bPixelArt)
{
	static TMap<FString, TStrongObjectPtr<UTexture2D>> Cache;
	if (const TStrongObjectPtr<UTexture2D>* Found = Cache.Find(RelPath)) return Found->Get();
	UTexture2D* T = nullptr;
	const FString File = FPaths::ProjectDir() / TEXT("RawAssets") / (RelPath + TEXT(".png"));
	if (FPaths::FileExists(File))
	{
		// large paintings get smaller copies too, so they stay clean when a plate shows them at a fraction of their size
		FImage Img;
		if (!bPixelArt && FImageUtils::LoadImage(*File, Img) && FMath::Min(Img.SizeX, Img.SizeY) >= 300)
		{
			Img.ChangeFormat(ERawImageFormat::BGRA8, EGammaSpace::sRGB);
			T = WithMips(RelPath, Img);
			Cache.Add(RelPath, TStrongObjectPtr<UTexture2D>(T));
			return T;
		}
		T = FImageUtils::ImportFileAsTexture2D(File);
	}
	if (!T)
	{
		const FString Indexed=FPaths::ChangeExtension(File,TEXT("xpm"));
		if (FPaths::FileExists(Indexed)) T=ReadPaletteArt(Indexed);
	}
	if (T)
	{
		if (bPixelArt) T->Filter = TF_Nearest;
		T->LODGroup = TEXTUREGROUP_UI;
		T->UpdateResource();
	}
	Cache.Add(RelPath, TStrongObjectPtr<UTexture2D>(T));
	return T;
}

// Small, mipmapped archery badges. Coordinates are centred on a 128 px disc.
static UTexture2D* ArcheryBadge(const FString& Id)
{
	static TMap<FString,TStrongObjectPtr<UTexture2D>> Badges;
	if (const auto* Found = Badges.Find(Id)) return Found->Get();
	const auto* Style = sf::StyleFor(TCHAR_TO_UTF8(*Id),"ranger");
	if (!Style) return nullptr;
	const FLinearColor Tint = FLinearColor::FromSRGBColor(FColor::FromHex(UTF8_TO_TCHAR(Style->color)));
	FImage Img(128,128,ERawImageFormat::BGRA8,EGammaSpace::sRGB);
	auto Pixels = Img.AsBGRA8();
	const bool Rain = Id==TEXT("arrowrain"), Eye = Id==TEXT("hawkeye"), Pin = Id==TEXT("pinshot");
	auto Arrow = [](float Across,float Along) {
		const float A = FMath::Abs(Across);
		return (A<3.6f && Along>-36 && Along<24) ||
			(Along>12 && Along<43 && A<(43-Along)*.49f && Along>20-A*.6f) ||
			(A<10 && FMath::Abs(Along+24+A)<5);
	};
	for (int32 Y=0; Y<128; ++Y)
		for (int32 X=0; X<128; ++X)
		{
			const float U=X-63.5f, V=Y-63.5f, R=FMath::Sqrt(U*U+V*V);
			const float A=FMath::Abs(U), B=FMath::Abs(V);
			bool Mark;
			if (Rain) Mark=Arrow(U,V) || Arrow((A-24)*1.22f,(V+9)*1.24f);
			else if (Eye) Mark=(FMath::Abs(B+U*U*.013f-25)<4 && A<46) || FMath::Abs(R-13)<4 || R<5;
			else if (Pin) Mark=Arrow(U,V+6) || (FMath::Abs(V-36)<4 && A<32);
			else Mark=Arrow(V,U) || (FMath::Abs(B-20)<3 && U>-34 && U<5);
			FLinearColor BadgeColor=FLinearColor(.009f,.014f,.028f)+Tint*(.24f*(1.f-R/64.f));
			if (Mark) BadgeColor=FLinearColor::White;
			else if (R>54 && R<59) BadgeColor=Tint;
			else if (R>60) BadgeColor=FLinearColor::Transparent;
			BadgeColor.A=R>60?0.f:1.f;
			Pixels[Y*128+X]=BadgeColor.ToFColor(true);
		}
	UTexture2D* Badge=WithMips(TEXT("archery/")+Id,Img);
	Badges.Add(Id,TStrongObjectPtr<UTexture2D>(Badge));
	return Badge;
}

UTexture2D* AbilityIcon(const FString& Id, int32 Rank)
{
	if (Rank >= 2)
		if (UTexture2D* Ranked = Icon(Id + (Rank == 2 ? TEXT("_2") : TEXT("_3")))) return Ranked;
	if (UTexture2D* Own = Icon(Id)) return Own;
	if (Id==TEXT("pinshot") || Id==TEXT("arrowrain") || Id==TEXT("hawkeye") || Id==TEXT("windpiercer"))
		return ArcheryBadge(Id);
	// Landshaper, Time Mage and Resonance skills wear a related painting until they have their own: drop in Icons/<ability id>.png.
	static const TMap<FString, FString> StandIns = {{TEXT("downpour"), TEXT("conduction")}, {TEXT("flashfreeze"), TEXT("whiteout")},
		{TEXT("gale"), TEXT("tempest")}, {TEXT("rockfall"), TEXT("slam")}, {TEXT("stonepillar"), TEXT("split")}, {TEXT("landswrath"), TEXT("thermal")},
		{TEXT("haste"), TEXT("item_hourglass")}, {TEXT("slow"), TEXT("hex")}, {TEXT("gravwell"), TEXT("voidbolt")},
		{TEXT("wildshot"), TEXT("shockwave")}, {TEXT("rewind"), TEXT("item_hourglass")},
		// Passives
		{TEXT("steadfast"), TEXT("iron")}, {TEXT("deepwell"), TEXT("celestial")}, {TEXT("manaspring"), TEXT("mend")}, {TEXT("dawnstep"), TEXT("daybreak")},
		{TEXT("longsight"), TEXT("revelation")}, {TEXT("landstride"), TEXT("rush")}, {TEXT("quickening"), TEXT("item_hourglass")}};
	if (const FString* Other = StandIns.Find(Id)) return Icon(*Other);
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
