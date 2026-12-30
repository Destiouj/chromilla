/* Classic Mac OS 9 FontPlatformData — direct FreeType 2.13.2 + Cairo 1.18.0
 * (no Fontconfig). */
#include "config.h"
#include "FontPlatformData.h"

#include "CairoUniquePtr.h"
#include "CairoUtilities.h"
#include "FontCache.h"
#include "FontCustomPlatformData.h"
#include "SharedBuffer.h"
#include <cairo-ft.h>
#include <ft2build.h>
#include FT_FREETYPE_H
#include FT_TRUETYPE_TABLES_H
#include <wtf/MathExtras.h>
#include <wtf/text/WTFString.h>
#include <cstdio>

extern "C" void os9_wtf_trace(const char*);

namespace WebCore {

extern cairo_font_face_t* os9DefaultCairoFontFace();

FontPlatformData::FontPlatformData(cairo_font_face_t* fontFace, String&& familyName, float size, bool fixedWidth, bool syntheticBold, bool syntheticOblique, FontOrientation orientation, const FontCustomPlatformData* customPlatformData)
    : FontPlatformData(size, syntheticBold, syntheticOblique, orientation, FontWidthVariant::RegularWidth, TextRenderingMode::AutoTextRendering, customPlatformData)
{
    m_familyName = WTFMove(familyName);
    m_fixedWidth = fixedWidth;

    os9_wtf_trace("FPD: before buildScaledFont");
    buildScaledFont(fontFace);
    {
        char b[96];
        std::snprintf(b, sizeof(b), "FPD: after buildScaledFont sf=%p st=%d",
            static_cast<void*>(m_scaledFont.get()),
            m_scaledFont ? static_cast<int>(cairo_scaled_font_status(m_scaledFont.get())) : -1);
        os9_wtf_trace(b);
    }

#ifdef FT_HAS_COLOR
    if (m_scaledFont) {
        os9_wtf_trace("FPD: before CairoFtFaceLocker");
        CairoFtFaceLocker cairoFtFaceLocker(m_scaledFont.get());
        os9_wtf_trace("FPD: locked ftFace");
        if (FT_Face ftFace = cairoFtFaceLocker.ftFace())
            m_isColorBitmapFont = FT_HAS_COLOR(ftFace);
    }
#endif
    os9_wtf_trace("FPD: ctor done");
}

FontPlatformData FontPlatformData::cloneWithOrientation(const FontPlatformData& source, FontOrientation orientation)
{
    FontPlatformData copy(source);
    if (copy.m_scaledFont && copy.m_orientation != orientation) {
        copy.m_orientation = orientation;
        copy.buildScaledFont(cairo_scaled_font_get_font_face(copy.m_scaledFont.get()));
    }
    return copy;
}

FontPlatformData FontPlatformData::cloneWithSyntheticOblique(const FontPlatformData& source, bool syntheticOblique)
{
    FontPlatformData copy(source);
    if (copy.m_syntheticOblique != syntheticOblique) {
        copy.m_syntheticOblique = syntheticOblique;
        if (copy.m_scaledFont)
            copy.buildScaledFont(cairo_scaled_font_get_font_face(copy.m_scaledFont.get()));
    }
    return copy;
}

FontPlatformData FontPlatformData::cloneWithSize(const FontPlatformData& source, float size)
{
    FontPlatformData copy(source);
    copy.updateSize(size);
    return copy;
}

void FontPlatformData::updateSize(float size)
{
    m_size = size;
    if (m_scaledFont)
        buildScaledFont(cairo_scaled_font_get_font_face(m_scaledFont.get()));
}

bool FontPlatformData::isFixedPitch() const
{
    return m_fixedWidth;
}

unsigned FontPlatformData::hash() const
{
    return PtrHash<cairo_scaled_font_t*>::hash(m_scaledFont.get());
}

bool FontPlatformData::platformIsEqual(const FontPlatformData& other) const
{
    return m_scaledFont == other.m_scaledFont && m_familyName == other.m_familyName;
}

#if !LOG_DISABLED
String FontPlatformData::description() const
{
    return m_familyName;
}
#endif

String FontPlatformData::familyName() const
{
    return m_familyName;
}

Vector<FontPlatformData::FontVariationAxis> FontPlatformData::variationAxes(ShouldLocalizeAxisNames) const
{
    return { };
}

void FontPlatformData::buildScaledFont(cairo_font_face_t* fontFace)
{
    if (!fontFace)
        fontFace = os9DefaultCairoFontFace();
    if (!fontFace)
        return;

    CairoUniquePtr<cairo_font_options_t> options(cairo_font_options_copy(getDefaultCairoFontOptions()));
    cairo_font_options_set_antialias(options.get(), CAIRO_ANTIALIAS_GRAY);
    cairo_font_options_set_hint_style(options.get(), CAIRO_HINT_STYLE_SLIGHT);

    cairo_matrix_t ctm;
    cairo_matrix_init_identity(&ctm);

    cairo_matrix_t fontMatrix;
    cairo_matrix_init_identity(&fontMatrix);

    float realSize = m_size ? m_size : 1.0f;
    cairo_matrix_scale(&fontMatrix, realSize, realSize);

    if (syntheticOblique()) {
        static const float syntheticObliqueSkew = -tanf(14 * acosf(0) / 90);
        static const cairo_matrix_t skew = { 1, 0, syntheticObliqueSkew, 1, 0, 0 };
        static const cairo_matrix_t verticalSkew = { 1, -syntheticObliqueSkew, 0, 1, 0, 0 };
        cairo_matrix_multiply(&fontMatrix, m_orientation == FontOrientation::Vertical ? &verticalSkew : &skew, &fontMatrix);
    }

    if (m_orientation == FontOrientation::Vertical) {
        cairo_matrix_rotate(&fontMatrix, -piOverTwoDouble);
        cairo_matrix_translate(&fontMatrix, 0.0, 1.0);
    }

    m_scaledFont = adoptRef(cairo_scaled_font_create(fontFace, &fontMatrix, &ctm, options.get()));
}

bool FontPlatformData::hasCompatibleCharmap() const
{
    if (!m_scaledFont)
        return false;
    CairoFtFaceLocker cairoFtFaceLocker(m_scaledFont.get());
    FT_Face freeTypeFace = cairoFtFaceLocker.ftFace();
    if (!freeTypeFace)
        return false;
    return !(FT_Select_Charmap(freeTypeFace, ft_encoding_unicode)
        && FT_Select_Charmap(freeTypeFace, ft_encoding_symbol)
        && FT_Select_Charmap(freeTypeFace, ft_encoding_apple_roman));
}

RefPtr<SharedBuffer> FontPlatformData::openTypeTable(uint32_t table) const
{
    if (!m_scaledFont)
        return nullptr;
    CairoFtFaceLocker cairoFtFaceLocker(m_scaledFont.get());
    FT_Face freeTypeFace = cairoFtFaceLocker.ftFace();
    if (!freeTypeFace)
        return nullptr;

    FT_ULong tableSize = 0;
    uint32_t tag = FT_MAKE_TAG((table & 0xff), (table & 0xff00) >> 8, (table & 0xff0000) >> 16, table >> 24);
    if (FT_Load_Sfnt_Table(freeTypeFace, tag, 0, 0, &tableSize))
        return nullptr;

    Vector<uint8_t> data(tableSize);
    FT_ULong expectedTableSize = tableSize;
    FT_Error error = FT_Load_Sfnt_Table(freeTypeFace, tag, 0, reinterpret_cast<FT_Byte*>(data.data()), &tableSize);
    if (error || tableSize != expectedTableSize)
        return nullptr;

    return SharedBuffer::create(WTFMove(data));
}

FontPlatformData FontPlatformData::create(const Attributes& data, const FontCustomPlatformData* custom)
{
    cairo_font_face_t* fontFace = (custom && custom->m_fontFace) ? custom->m_fontFace.get() : os9DefaultCairoFontFace();
    return FontPlatformData(fontFace, "DejaVu Sans"_s, data.m_size, false, data.m_syntheticBold, data.m_syntheticOblique, data.m_orientation, custom);
}

FontPlatformData::Attributes FontPlatformData::attributes() const
{
    return Attributes(m_size, m_orientation, m_widthVariant, m_textRenderingMode, m_syntheticBold, m_syntheticOblique);
}

} // namespace WebCore
