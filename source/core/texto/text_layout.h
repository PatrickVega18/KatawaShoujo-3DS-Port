#ifndef KS_TEXT_LAYOUT_H
#define KS_TEXT_LAYOUT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define TEXT_MAX_GLYPHS 512
enum { TEXT_BOLD_ON = 1, TEXT_BOLD_OFF = 2 };

typedef struct {
    uint32_t codepoint;
    float x, y;
    uint32_t sourceIndex : 31;
    uint32_t bold : 1;
} TextGlyph;

typedef struct {
    TextGlyph glyphs[TEXT_MAX_GLYPHS];
    size_t count;
    unsigned lines;
} TextLayout;

typedef float (*TextAdvance)(uint32_t codepoint);

bool textLayoutBuild(TextLayout *output, const char *utf8, float width,
                     float lineHeight, unsigned maxLines, TextAdvance measure);

#endif
