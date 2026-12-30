/* Classic Mac OS 9 FontCache — direct FreeType 2.13.2 + Cairo 1.18.0
 * Loads DejaVuSans.ttf (and optional Bold/Italic/Serif/Mono variants in the
 * application folder or Fonts/ subfolder) with zero Fontconfig dependency. */
#include "config.h"
#include "FontCache.h"

#include "Font.h"
#include "FontCreationContext.h"
#include "FontDescription.h"
#include "FontPlatformData.h"
#include "RefPtrCairo.h"
#include <cairo-ft.h>
#include <ft2build.h>
#include FT_FREETYPE_H
#include <cstdio>

extern "C" void os9_wtf_trace(const char*);

namespace WebCore {

struct OS9FontSlot {
    FT_Face ftFace { nullptr };
    RefPtr<cairo_font_face_t> cairoFace;
    String familyName;
    bool fixedWidth { false };
    bool isBold { false };
    bool isItalic { false };
};

static FT_Library g_os9FtLib = nullptr;
static OS9FontSlot g_os9SansRegular;
static OS9FontSlot g_os9SansBold;
static OS9FontSlot g_os9SerifRegular;
static OS9FontSlot g_os9MonoRegular;
static bool g_os9FontsLoaded = false;

static bool tryLoadFontSlot(OS9FontSlot& slot, const char* const* candidates, const char* fallbackFamily, bool fixedWidth)
{
    if (!g_os9FtLib)
        return false;
    for (size_t i = 0; candidates[i]; ++i) {
        FT_Face face = nullptr;
        if (FT_New_Face(g_os9FtLib, candidates[i], 0, &face) == 0 && face) {
            slot.ftFace = face;
            slot.cairoFace = adoptRef(cairo_ft_font_face_create_for_ft_face(face, FT_LOAD_DEFAULT));
            slot.familyName = face->family_name ? String::fromUTF8(face->family_name) : String::fromUTF8(fallbackFamily);
            slot.fixedWidth = fixedWidth || ((face->face_flags & FT_FACE_FLAG_FIXED_WIDTH) != 0);
            slot.isBold = (face->style_flags & FT_STYLE_FLAG_BOLD) != 0;
            slot.isItalic = (face->style_flags & FT_STYLE_FLAG_ITALIC) != 0;
            return true;
        }
    }
    return false;
}

static void ensureOS9FontsLoaded()
{
    if (g_os9FontsLoaded)
        return;
    g_os9FontsLoaded = true;

    if (!g_os9FtLib && FT_Init_FreeType(&g_os9FtLib) != 0)
        return;

    static const char* const kSansCandidates[] = {
        "DejaVuSans.ttf",
        ":DejaVuSans.ttf",
        "Fonts/DejaVuSans.ttf",
        ":Fonts:DejaVuSans.ttf",
        "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
        nullptr
    };
    static const char* const kSansBoldCandidates[] = {
        "DejaVuSans-Bold.ttf",
        ":DejaVuSans-Bold.ttf",
        "Fonts/DejaVuSans-Bold.ttf",
        ":Fonts:DejaVuSans-Bold.ttf",
        nullptr
    };
    static const char* const kSerifCandidates[] = {
        "DejaVuSerif.ttf",
        ":DejaVuSerif.ttf",
        "Fonts/DejaVuSerif.ttf",
        ":Fonts:DejaVuSerif.ttf",
        nullptr
    };
    static const char* const kMonoCandidates[] = {
        "DejaVuSansMono.ttf",
        ":DejaVuSansMono.ttf",
        "Fonts/DejaVuSansMono.ttf",
        ":Fonts:DejaVuSansMono.ttf",
        nullptr
    };

    tryLoadFontSlot(g_os9SansRegular, kSansCandidates, "DejaVu Sans", false);
    tryLoadFontSlot(g_os9SansBold, kSansBoldCandidates, "DejaVu Sans", false);
    tryLoadFontSlot(g_os9SerifRegular, kSerifCandidates, "DejaVu Serif", false);
    tryLoadFontSlot(g_os9MonoRegular, kMonoCandidates, "DejaVu Sans Mono", true);
    os9_wtf_trace(g_os9SansRegular.cairoFace ? "FontCacheOS9: DejaVuSans loaded OK" : "FontCacheOS9: DejaVuSans NOT FOUND!");
}

cairo_font_face_t* os9DefaultCairoFontFace()
{
    ensureOS9FontsLoaded();
    return g_os9SansRegular.cairoFace.get();
}

void FontCache::platformInit()
{
    ensureOS9FontsLoaded();
}

void FontCache::platformPurgeInactiveFontData()
{
}

void FontCache::platformInvalidate()
{
}

Vector<String> FontCache::systemFontFamilies()
{
    ensureOS9FontsLoaded();
    Vector<String> families;
    if (g_os9SansRegular.cairoFace)
        families.append(g_os9SansRegular.familyName);
    if (g_os9SerifRegular.cairoFace)
        families.append(g_os9SerifRegular.familyName);
    if (g_os9MonoRegular.cairoFace)
        families.append(g_os9MonoRegular.familyName);
    return families;
}

bool FontCache::isSystemFontForbiddenForEditing(const String&)
{
    return false;
}

Ref<Font> FontCache::lastResortFallbackFont(const FontDescription& fontDescription)
{
    ensureOS9FontsLoaded();
    if (auto font = fontForFamily(fontDescription, "DejaVu Sans"_s))
        return font.releaseNonNull();
    FontPlatformData platformData(os9DefaultCairoFontFace(), "DejaVu Sans"_s, fontDescription.computedSize(), false, false, false, fontDescription.orientation());
    return fontForPlatformData(platformData);
}

RefPtr<Font> FontCache::systemFallbackForCharacterCluster(const FontDescription& description, const Font&, IsForPlatformFont, PreferColoredFont, StringView)
{
    return lastResortFallbackFont(description);
}

Vector<FontSelectionCapabilities> FontCache::getFontSelectionCapabilitiesInFamily(const AtomString&, AllowUserInstalledFonts)
{
    return { };
}

std::unique_ptr<FontPlatformData> FontCache::createFontPlatformData(const FontDescription& fontDescription, const AtomString& family, const FontCreationContext&)
{
    ensureOS9FontsLoaded();

    bool wantBold = fontDescription.weight() >= FontSelectionValue(600);
    bool wantItalic = fontDescription.italic() > FontSelectionValue(0);

    const OS9FontSlot* chosen = &g_os9SansRegular;
    if (equalLettersIgnoringASCIICase(family, "monospace"_s)
        || equalLettersIgnoringASCIICase(family, "courier"_s)
        || equalLettersIgnoringASCIICase(family, "courier new"_s)
        || equalLettersIgnoringASCIICase(family, "monaco"_s)
        || equalLettersIgnoringASCIICase(family, "dejavu sans mono"_s)) {
        if (g_os9MonoRegular.cairoFace)
            chosen = &g_os9MonoRegular;
    } else if (equalLettersIgnoringASCIICase(family, "serif"_s)
        || equalLettersIgnoringASCIICase(family, "times"_s)
        || equalLettersIgnoringASCIICase(family, "times new roman"_s)
        || equalLettersIgnoringASCIICase(family, "georgia"_s)
        || equalLettersIgnoringASCIICase(family, "dejavu serif"_s)) {
        if (g_os9SerifRegular.cairoFace)
            chosen = &g_os9SerifRegular;
    } else if (wantBold && g_os9SansBold.cairoFace) {
        chosen = &g_os9SansBold;
    }

    if (!chosen->cairoFace)
        return nullptr;

    bool syntheticBold = wantBold && !chosen->isBold;
    bool syntheticOblique = wantItalic && !chosen->isItalic;
    float size = fontDescription.computedSize();
    {
        char b[96];
        std::snprintf(b, sizeof(b), "FCOS9: createFPD '%s' sz=%.1f b=%d", family.string().utf8().data(), static_cast<double>(size), syntheticBold ? 1 : 0);
        os9_wtf_trace(b);
    }

    return makeUnique<FontPlatformData>(
        chosen->cairoFace.get(),
        String(chosen->familyName),
        size,
        chosen->fixedWidth,
        syntheticBold,
        syntheticOblique,
        fontDescription.orientation());
}

std::optional<ASCIILiteral> FontCache::platformAlternateFamilyName(const String& familyName)
{
    if (equalLettersIgnoringASCIICase(familyName, "arial"_s)
        || equalLettersIgnoringASCIICase(familyName, "helvetica"_s)
        || equalLettersIgnoringASCIICase(familyName, "geneva"_s)
        || equalLettersIgnoringASCIICase(familyName, "charcoal"_s)
        || equalLettersIgnoringASCIICase(familyName, "sans-serif"_s))
        return "DejaVu Sans"_s;
    if (equalLettersIgnoringASCIICase(familyName, "times"_s)
        || equalLettersIgnoringASCIICase(familyName, "times new roman"_s)
        || equalLettersIgnoringASCIICase(familyName, "new york"_s)
        || equalLettersIgnoringASCIICase(familyName, "serif"_s))
        return "DejaVu Serif"_s;
    if (equalLettersIgnoringASCIICase(familyName, "courier"_s)
        || equalLettersIgnoringASCIICase(familyName, "courier new"_s)
        || equalLettersIgnoringASCIICase(familyName, "monaco"_s)
        || equalLettersIgnoringASCIICase(familyName, "monospace"_s))
        return "DejaVu Sans Mono"_s;
    return std::nullopt;
}

} // namespace WebCore
