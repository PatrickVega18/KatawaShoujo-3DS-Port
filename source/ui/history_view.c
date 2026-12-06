#include "history_view.h"
#include "menu_view.h"
#include "content/dialogue_history_content.h"
#include "content/menu_font.h"
#include "content/menu_texts.h"
#include "core/texto/text_layout.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

enum { HISTORY_ROWS = 11, HISTORY_LINE_BYTES = 1024, HISTORY_CACHE = 3, HISTORY_INK = 650 };
typedef struct {
    DialogueHistoryEntry entry;
    DialogueHistoryText value;
    unsigned names, body, age;
    bool valid;
} HistoryText;
typedef struct { char text[HISTORY_LINE_BYTES]; bool name; } HistoryLine;
typedef struct { unsigned start, count; } HistoryGlyphRow;
static HistoryText cache[HISTORY_CACHE];
static HistoryLine scratch;
static HistoryGlyphRow rows[HISTORY_ROWS];
static MenuHistoryGlyph glyphs[HISTORY_INK];
static const DialogueHistory *current;
static DialogueHistoryEntry anchor, newest;
static unsigned cursor, cursorLine, seenFirst, seenCount, age, shownRows;
static unsigned latestCursor, latestLine;
static uint32_t request;
static bool open, followLatest, available, latestReady, renderableRows;
static float indicatorPosition, maximumPosition, windowPosition;

static float advance(uint32_t codepoint)
{
    unsigned low = 0, high = MENU_GLYPH_COUNT;
    while (low < high) {
        const unsigned middle = low + (high-low)/2;
        if (MENU_FONT14_GLYPHS[middle].codepoint < codepoint) low = middle+1;
        else high = middle;
    }
    return low < MENU_GLYPH_COUNT && MENU_FONT14_GLYPHS[low].codepoint == codepoint ?
        MENU_FONT14_GLYPHS[low].advance : 6;
}

static const char *character(const char *text, uint32_t *codepoint)
{
    const unsigned char *p = (const unsigned char *)text;
    *codepoint = *p++;
    unsigned remaining = *codepoint < 0x80 ? 0 : *codepoint < 0xe0 ? 1 : *codepoint < 0xf0 ? 2 : 3;
    if (remaining) *codepoint &= (1u << (6-remaining))-1;
    while (remaining--) *codepoint = (*codepoint << 6) | (*p++ & 63u);
    return (const char *)p;
}

/* Vamos por líneas, no por entradas... un párrafo largo también tiene derecho a llegar hasta el final. */
static const char *wrapped(const char *text, bool *bold, char *output)
{
    const char *p = text;
    float width = 0;
    unsigned used = 0;
    if (output && *bold) output[used++] = TEXT_BOLD_ON;
    while (*p) {
        uint32_t cp;
        const char *next = character(p, &cp);
        if (cp == TEXT_BOLD_ON || cp == TEXT_BOLD_OFF) {
            *bold = cp == TEXT_BOLD_ON;
            if (output) {
                if (used+2 >= HISTORY_LINE_BYTES) return NULL;
                output[used++] = (char)cp;
            }
            p = next;
            continue;
        }
        if (cp == '\n') { p = next; break; }
        if (cp == ' ' || cp == '\t') {
            if (!width) { p = next; continue; }
            float word = 0;
            const char *look = next;
            while (*look && *look != ' ' && *look != '\t' && *look != '\n') {
                uint32_t letter;
                look = character(look, &letter);
                if (letter != TEXT_BOLD_ON && letter != TEXT_BOLD_OFF) word += advance(letter);
            }
            if (width + advance(' ') + word > 354) { p = next; break; }
            cp = ' ';
        }
        const float step = advance(cp);
        if (width && width + step > 354) break;
        const size_t bytes = (size_t)(next-p);
        if (output) {
            if (used + bytes + 2 >= HISTORY_LINE_BYTES) return NULL;
            if (cp == ' ') output[used++] = ' ';
            else { memcpy(output+used,p,bytes); used += (unsigned)bytes; }
        }
        width += step;
        p = next;
    }
    if (output) {
        if (*bold) output[used++] = TEXT_BOLD_OFF;
        output[used] = 0;
    }
    return p;
}

static unsigned lines(const char *value)
{
    unsigned count = 0;
    bool bold = false;
    do { value = wrapped(value,&bold,NULL); ++count; } while (value && *value);
    return count;
}

static HistoryText *entry(unsigned index)
{
    const DialogueHistoryEntry *value = dialogueHistoryAt(current,index);
    if (!value) return NULL;
    HistoryText *oldest = &cache[0];
    for (unsigned i = 0; i < HISTORY_CACHE; ++i) {
        if (cache[i].valid && !memcmp(value,&cache[i].entry,sizeof *value)) {
            cache[i].age = ++age;
            return &cache[i];
        }
        if (!cache[i].valid || cache[i].age < oldest->age) oldest = &cache[i];
    }
    oldest->valid = false;
    if (!dialogueHistoryRead(value,&oldest->value)) return NULL;
    oldest->entry = *value;
    oldest->names = oldest->value.speaker[0] ? lines(oldest->value.speaker) : 0;
    oldest->body = lines(oldest->value.text);
    oldest->age = ++age;
    oldest->valid = true;
    return oldest;
}

static unsigned entryLines(const HistoryText *value) { return value->names + value->body + 1; }

static const char *lineStart(const HistoryText *value, unsigned line, bool *bold)
{
    *bold = false;
    const bool name = line < value->names;
    const unsigned relative = name ? line : line-value->names;
    const char *text = name ? value->value.speaker : value->value.text;
    for (unsigned i = 0; i < relative; ++i) text = wrapped(text,bold,NULL);
    return text;
}

static bool prepareLine(unsigned index,unsigned line,HistoryLine *row)
{
    const HistoryText *value = entry(index);
    if (!value) return false;
    row->name = line < value->names;
    row->text[0] = 0;
    if (line == value->names + value->body) return true;
    bool bold;
    const char *start = lineStart(value,line,&bold);
    return wrapped(start,&bold,row->text) != NULL;
}

static unsigned ink(const HistoryLine *row)
{
    unsigned count = 0;
    bool bold = row->name;
    const char *p = row->text;
    while (*p) {
        uint32_t cp;
        p = character(p,&cp);
        if (cp == TEXT_BOLD_ON || cp == TEXT_BOLD_OFF) bold = cp == TEXT_BOLD_ON;
        else if (cp != ' ') count += bold ? 2u : 1u;
    }
    return count;
}

static bool previous(void)
{
    if (cursorLine) { --cursorLine; return true; }
    if (!cursor) return false;
    HistoryText *value = entry(cursor-1);
    if (!value) return false;
    --cursor;
    cursorLine = entryLines(value)-1;
    return true;
}

static bool following(void)
{
    HistoryText *value = entry(cursor);
    if (!value) return false;
    if (cursorLine+1 < entryLines(value)) { ++cursorLine; return true; }
    if (cursor+1 >= current->count) return false;
    ++cursor; cursorLine = 0;
    return true;
}

static bool latest(void)
{
    if (latestReady) {
        cursor = latestCursor;
        cursorLine = latestLine;
        return true;
    }
    cursor = current->count-1;
    HistoryText *value = entry(cursor);
    if (!value) return false;
    cursorLine = entryLines(value)-1;
    unsigned used = 0;
    for (unsigned i = 1; i < HISTORY_ROWS; ++i) {
        if (!previous()) break;
        if (!prepareLine(cursor,cursorLine,&scratch)) return false;
        const unsigned cost = ink(&scratch);
        // Esto cabía en RAM... en tinta para los dos ojos, los botones y el monitor, ya no tan bonito XD.
        if (used+cost > HISTORY_INK) { (void)following(); break; }
        used += cost;
    }
    value = entry(cursor);
    if (!value) return false;
    maximumPosition = ((float)cursor+(float)cursorLine/(float)entryLines(value))/(float)current->count;
    latestCursor = cursor;
    latestLine = cursorLine;
    latestReady = true;
    return true;
}

static void updateIndicator(void)
{
    indicatorPosition = followLatest ? 1 : maximumPosition > 0 ?
        fminf(1,windowPosition/((float)current->count*maximumPosition)) : 0;
}

static bool prepareRows(void)
{
    const DialogueHistoryEntry *first = dialogueHistoryAt(current,cursor);
    unsigned index = cursor, line = cursorLine;
    unsigned used = 0, glyphCount = 0;
    float firstPosition = 0;
    shownRows = 0;
    renderableRows = true;
    while (shownRows < HISTORY_ROWS && index < current->count) {
        const HistoryText *value = entry(index);
        if (!value) return false;
        const unsigned count = entryLines(value);
        const char *next = NULL;
        bool bold = false;
        for (; line < count && shownRows < HISTORY_ROWS; ++line) {
            scratch.name = line < value->names;
            scratch.text[0] = 0;
            if (line < count-1) {
                // El comienzo se busca una vez por párrafo... el salto devuelve la siguiente línea y su negrita.
                if (!next || line == value->names) next = lineStart(value,line,&bold);
                next = wrapped(next,&bold,scratch.text);
                if (!next) return false;
            }
            const unsigned cost = ink(&scratch);
            if (used+cost > HISTORY_INK) goto prepared;
            if (!shownRows) firstPosition = (float)index+(float)line/(float)count;
            used += cost;
            char name[512];
            const char *text = scratch.text;
            if (scratch.name) {
                snprintf(name,sizeof name,"%c%.508s%c",TEXT_BOLD_ON,text,TEXT_BOLD_OFF);
                text = name;
            }
            HistoryGlyphRow *row = &rows[shownRows++];
            row->start = glyphCount;
            if (!menuViewPrepareHistoryLine(text,glyphs+glyphCount,HISTORY_INK-glyphCount,&row->count)) {
                renderableRows = false;
                row->count = 0;
            }
            glyphCount += row->count;
        }
        ++index;
        line = 0;
    }
prepared:
    if (first) anchor = *first;
    windowPosition = firstPosition;
    updateIndicator();
    return true;
}

bool historyViewPrepare(const MenuSnapshot *state, const DialogueHistory *history)
{
    if (!state || state->page != MENU_HISTORY) {
        if (open) {
            memset(cache,0,sizeof cache);
            dialogueHistoryResetLookup();
        }
        open = latestReady = false; current = NULL;
        return true;
    }
    if (!dialogueHistoryValid(history)) return false;
    const DialogueHistoryEntry *last = history->count ? dialogueHistoryAt(history,history->count-1) : NULL;
    const bool changed = !open || current != history || seenFirst != history->first ||
                         seenCount != history->count || (last && memcmp(last,&newest,sizeof *last));
    const bool moved = open && request != state->historyRevision;
    if (!changed && !moved) return true;
    const unsigned initialCursor = cursor, initialLine = cursorLine;
    const bool hadRows = available && shownRows;
    if (changed) latestReady = false;
    const bool entering = !open;
    open = true; current = history; request = state->historyRevision;
    seenFirst = history->first; seenCount = history->count;
    if (last) newest = *last;
    available = true;
    if (!history->count) {
        shownRows = 0;
        indicatorPosition = maximumPosition = 0;
        return true;
    }
    if (entering || (changed && followLatest)) {
        available = latest(); followLatest = true;
    } else if (changed) {
        bool found = false;
        for (unsigned i = 0; i < history->count; ++i) if (!memcmp(dialogueHistoryAt(history,i),&anchor,sizeof anchor)) {
            cursor = i; found = true; break;
        }
        if (!found) cursor = cursorLine = 0;
        const unsigned oldCursor = cursor, oldLine = cursorLine;
        available = latest();
        cursor = oldCursor; cursorLine = oldLine;
    }
    if (available && moved && state->historySeeking) {
        if (state->historyPosition >= 1000) {
            available = latest(); followLatest = true;
        } else {
            const float destination = maximumPosition*(float)current->count*(float)state->historyPosition/1000;
            cursor = (unsigned)destination;
            if (cursor >= current->count) cursor = current->count-1;
            HistoryText *value = entry(cursor);
            if (!value) available = false;
            else cursorLine = (unsigned)((destination-(float)cursor)*(float)entryLines(value));
            followLatest = false;
        }
    } else if (available && moved && state->historyMovement < 0) {
        for (int i = 0; i > state->historyMovement; --i) if (!previous()) break;
        followLatest = false;
    } else if (available && moved && state->historyMovement > 0) {
        const unsigned oldCursor = cursor, oldLine = cursorLine;
        if (!latest()) available = false;
        const unsigned endCursor = cursor, endLine = cursorLine;
        cursor = oldCursor; cursorLine = oldLine;
        for (int i = 0; available && i < state->historyMovement; ++i) {
            if (cursor > endCursor || (cursor == endCursor && cursorLine >= endLine)) break;
            if (!following()) break;
        }
        followLatest = cursor == endCursor && cursorLine == endLine;
    }
    if (available) {
        if (!changed && hadRows && cursor == initialCursor && cursorLine == initialLine) updateIndicator();
        else available = prepareRows();
    }
    return true;
}

static bool picture(const RenderTexture *image,float x,float y,float w,float h,float a)
{
    return rendererDraw(image,NULL,NULL,NULL,x,y,w,h,0,a,0xffffffffu);
}

bool historyViewTop(const MenuSnapshot *state, const RenderTexture *paper, float offset)
{
    const float a = state->panelOpacity;
    bool ok = picture(paper,offset,0,400,240,a);
    const float eye = offset ? -fabsf(offset) : 0;
    char heading[128];
    snprintf(heading,sizeof heading,"%c%s%c",TEXT_BOLD_ON,menuText(state->language,MENU_TEXT_HISTORY),TEXT_BOLD_OFF);
    ok = menuViewText(heading,18,13,354,false,a,false,0xff2b3845u,eye/1.5f,SIZE_MAX) && ok;
    if (!seenCount || !available) return menuViewText(menuText(state->language,
        available ? MENU_TEXT_HISTORY_EMPTY : MENU_TEXT_MEDIA_ERROR),18,95,354,false,a,true,
        0xff2b3845u,eye/1.5f,SIZE_MAX) && ok;
    for (unsigned i = 0; i < shownRows; ++i)
        ok = menuViewDrawHistoryLine(glyphs+rows[i].start,rows[i].count,18,40+16.0f*i,a,eye/1.5f) && ok;
    return ok && (!(a > 0) || renderableRows);
}

bool historyViewBottom(const MenuSnapshot *state, const RenderTexture *button,
                       const RenderTexture *track, const RenderTexture *thumb)
{
    const float a = state->panelOpacity;
    bool ok = menuViewText(menuText(state->language,MENU_TEXT_HISTORY),20,57,280,false,a,true,0xff2b3845u,0,SIZE_MAX);
    char position[12];
    ok = menuViewText(menuText(state->language,MENU_TEXT_HISTORY_HELP),20,100,280,true,a,true,0xff2b3845u,0,SIZE_MAX) && ok;
    ok = picture(track,38,121,244,18,a*.75f) && ok;
    ok = picture(thumb,34+240*indicatorPosition,117,12,26,a*(state->historyDragging ? 1 : .8f)) && ok;
    ok = menuViewText(seenCount ? "1" : "0",22,148,36,true,a,true,0xff2b3845u,0,SIZE_MAX) && ok;
    snprintf(position,sizeof position,"%u",seenCount);
    ok = menuViewText(position,262,148,36,true,a,true,0xff2b3845u,0,SIZE_MAX) && ok;
    ok = menuViewButtonPaper(button, 90, 188, 140, 32, a, state->pressedButton == MENU_PRESS_HISTORY_BACK) && ok;
    ok = menuViewText(menuText(state->language,MENU_TEXT_BACK),90,196,140,false,a,true,0xff2b3845u,0,SIZE_MAX) && ok;
    return ok;
}
