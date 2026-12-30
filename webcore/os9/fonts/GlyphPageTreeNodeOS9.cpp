/* Classic Mac OS 9 GlyphPage — direct FreeType FT_Get_Char_Index (no Fontconfig). */
#include "config.h"
#include "GlyphPage.h"

#include "CairoUtilities.h"
#include "CharacterProperties.h"
#include "Font.h"
#include "FontCascade.h"
#include <cairo-ft.h>
#include <cairo.h>
#include <ft2build.h>
#include FT_FREETYPE_H

namespace WebCore {

bool GlyphPage::fill(UChar* buffer, unsigned bufferLength)
{
    const Font& font = this->font();
    cairo_scaled_font_t* scaledFont = font.platformData().scaledFont();
    if (!scaledFont)
        return false;

    CairoFtFaceLocker cairoFtFaceLocker(scaledFont);
    FT_Face face = cairoFtFaceLocker.ftFace();
    if (!face)
        return false;

    std::optional<Glyph> zeroWidthSpaceGlyphValue;
    auto zeroWidthSpaceGlyph = [&] {
        if (!zeroWidthSpaceGlyphValue)
            zeroWidthSpaceGlyphValue = FT_Get_Char_Index(face, zeroWidthSpace);
        return *zeroWidthSpaceGlyphValue;
    };

    bool haveGlyphs = false;
    unsigned bufferOffset = 0;
    for (unsigned i = 0; i < GlyphPage::size; ++i) {
        if (bufferOffset == bufferLength)
            break;
        char32_t character;
        U16_NEXT(buffer, bufferOffset, bufferLength, character);

        Glyph glyph = FT_Get_Char_Index(face, FontCascade::treatAsSpace(character) ? space : character);
        if (!glyph && (isDefaultIgnorableCodePoint(character) || isControlCharacter(character)))
            glyph = zeroWidthSpaceGlyph();

        if (!glyph)
            setGlyphForIndex(i, 0, ColorGlyphType::Outline);
        else {
            setGlyphForIndex(i, glyph, font.colorGlyphType(glyph));
            haveGlyphs = true;
        }
    }

    return haveGlyphs;
}

} // namespace WebCore
