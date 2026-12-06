#include "text_layout.h"

// Las tildes pueden ocupar varios bytes... no las cortemos por la mitad, porfa.
static bool decode(const char **cursor, uint32_t *codepoint)
{
    const unsigned char *p = (const unsigned char *)*cursor;
    const unsigned char first = *p++;
    uint32_t value;
    unsigned following;
    uint32_t minimum;
    if (first < 0x80) {
        *codepoint = first;
        *cursor = (const char *)p;
        return first != 0;
    }
    if (first >= 0xc2 && first <= 0xdf) {
        value = first & 0x1f; following = 1; minimum = 0x80;
    } else if (first >= 0xe0 && first <= 0xef) {
        value = first & 0x0f; following = 2; minimum = 0x800;
    } else if (first >= 0xf0 && first <= 0xf4) {
        value = first & 0x07; following = 3; minimum = 0x10000;
    } else {
        return false;
    }
    while (following--) {
        if ((*p & 0xc0) != 0x80)
            return false;
        value = (value << 6) | (*p++ & 0x3f);
    }
    if (value < minimum || value > 0x10ffff || (value >= 0xd800 && value <= 0xdfff))
        return false;
    *codepoint = value;
    *cursor = (const char *)p;
    return true;
}

// Esto acomoda letras XD. Antes de partir una palabra miramos si cabe entera en la línea siguiente.
bool textLayoutBuild(TextLayout *output, const char *utf8, float width,
                     float lineHeight, unsigned maxLines, TextAdvance measure)
{
    if (!output || !utf8 || !measure || width <= 0.0f || lineHeight <= 0.0f || !maxLines)
        return false;
    output->count = 0;
    output->lines = 1;
    float x = 0.0f;
    unsigned line = 0;
    uint32_t character = 0;
    bool bold = false;
    const char *cursor = utf8;
    while (*cursor) {
        uint32_t cp;
        if (!decode(&cursor, &cp))
            return false;
        if (cp == TEXT_BOLD_ON || cp == TEXT_BOLD_OFF) {
            if (bold == (cp == TEXT_BOLD_ON))
                return false;
            bold = cp == TEXT_BOLD_ON;
            continue;
        }
        const uint32_t sourceIndex = character++;
        if (cp == '\n') {
            if (++line >= maxLines)
                return false;
            x = 0.0f;
            output->lines = line + 1;
            continue;
        }
        if (cp == ' ' || cp == '\t') {
            if (x == 0.0f)
                continue;
            const float gap = measure(' ');
            const char *look = cursor;
            float nextWord = 0.0f;
            while (*look && *look != ' ' && *look != '\t' && *look != '\n') {
                uint32_t next;
                if (!decode(&look, &next))
                    return false;
                if (next != TEXT_BOLD_ON && next != TEXT_BOLD_OFF)
                    nextWord += measure(next);
            }
            if (x + gap + nextWord > width) {
                if (++line >= maxLines)
                    return false;
                x = 0.0f;
                output->lines = line + 1;
                continue;
            }
            cp = ' ';
        }
        const float advance = measure(cp);
        if (advance < 0.0f || advance > width)
            return false;
        if (x > 0.0f && x + advance > width) {
            if (++line >= maxLines)
                return false;
            x = 0.0f;
            output->lines = line + 1;
        }
        if (output->count == TEXT_MAX_GLYPHS)
            return false;
        output->glyphs[output->count++] = (TextGlyph){cp, x, line * lineHeight, sourceIndex, bold};
        x += advance;
    }
    return !bold;
}
