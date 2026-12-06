#include "menu_texts.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MENU_TEXT_BYTES 256
#define MENU_TEXT_LANGUAGES 2
#define MENU_TEXT_HEADER_BYTES 20

static char texts[MENU_TEXT_LANGUAGES][MENU_TEXT_COUNT][MENU_TEXT_BYTES];

static uint16_t little16(const unsigned char *bytes)
{
    return (uint16_t)(bytes[0] | (uint16_t)bytes[1] << 8);
}

static uint32_t little32(const unsigned char *bytes)
{
    return (uint32_t)bytes[0] | (uint32_t)bytes[1] << 8 |
           (uint32_t)bytes[2] << 16 | (uint32_t)bytes[3] << 24;
}

static uint32_t checksum(uint32_t crc, const unsigned char *bytes, size_t count)
{
    for (size_t i = 0; i < count; ++i) {
        crc ^= bytes[i];
        for (unsigned bit = 0; bit < 8; ++bit)
            crc = (crc >> 1) ^ (0xedb88320u & (0u - (crc & 1u)));
    }
    return crc;
}

static bool validText(const unsigned char *bytes, size_t count)
{
    size_t index = 0;
    while (index < count) {
        uint32_t codepoint = bytes[index++];
        if (codepoint < 0x80) {
            if ((codepoint < 0x20 && codepoint != '\n') || codepoint == 0x7f)
                return false;
            continue;
        }
        unsigned remaining;
        uint32_t minimum;
        if (codepoint >= 0xc2 && codepoint <= 0xdf) {
            remaining = 1;
            minimum = 0x80;
            codepoint &= 0x1f;
        } else if (codepoint >= 0xe0 && codepoint <= 0xef) {
            remaining = 2;
            minimum = 0x800;
            codepoint &= 0x0f;
        } else if (codepoint >= 0xf0 && codepoint <= 0xf4) {
            remaining = 3;
            minimum = 0x10000;
            codepoint &= 0x07;
        } else return false;
        if (remaining > count - index) return false;
        for (unsigned i = 0; i < remaining; ++i) {
            const unsigned char next = bytes[index++];
            if ((next & 0xc0) != 0x80) return false;
            codepoint = codepoint << 6 | (next & 0x3f);
        }
        if (codepoint < minimum || codepoint > 0x10ffff ||
            (codepoint >= 0xd800 && codepoint <= 0xdfff)) return false;
    }
    return true;
}

bool menuTextsLoad(const char *path)
{
    if (!path) return false;
    FILE *file = fopen(path, "rb");
    if (!file) return false;
    unsigned char header[MENU_TEXT_HEADER_BYTES];
    bool ok = fread(header, 1, sizeof(header), file) == sizeof(header);
    const uint32_t maxPayload = MENU_TEXT_LANGUAGES * MENU_TEXT_COUNT * (MENU_TEXT_BYTES + 1);
    if (ok) {
        ok = memcmp(header, "KSMT", 4) == 0 && little16(header + 4) == 1 &&
             little16(header + 6) == MENU_TEXT_LANGUAGES &&
             little16(header + 8) == MENU_TEXT_COUNT && little16(header + 10) == 0 &&
             little32(header + 12) <= maxPayload;
    }
    /* Primero lo revisamos entero... un archivo roto no nos va a dejar medio menú cambiado xd. */
    char (*prepared)[MENU_TEXT_COUNT][MENU_TEXT_BYTES] = ok ? calloc(1, sizeof texts) : NULL;
    if (!prepared) {
        fclose(file);
        return false;
    }
    uint32_t consumed = 0;
    uint32_t crc = 0xffffffffu;
    for (unsigned language = 0; ok && language < MENU_TEXT_LANGUAGES; ++language) {
        for (unsigned key = 0; ok && key < MENU_TEXT_COUNT; ++key) {
            unsigned char lengthBytes[2];
            ok = fread(lengthBytes, 1, sizeof(lengthBytes), file) == sizeof(lengthBytes);
            if (!ok) break;
            const uint16_t length = little16(lengthBytes);
            consumed += 2;
            crc = checksum(crc, lengthBytes, sizeof(lengthBytes));
            if (length == 0 || length >= MENU_TEXT_BYTES) {
                ok = false;
                break;
            }
            unsigned char *destination = (unsigned char *)prepared[language][key];
            ok = fread(destination, 1, length, file) == length;
            if (!ok) break;
            consumed += length;
            crc = checksum(crc, destination, length);
            ok = validText(destination, length);
        }
    }
    if (ok)
        ok = consumed == little32(header + 12) &&
             (crc ^ 0xffffffffu) == little32(header + 16) && fgetc(file) == EOF &&
             !ferror(file);
    if (fclose(file) != 0) ok = false;
    if (ok) memcpy(texts, prepared, sizeof(texts));
    free(prepared);
    return ok;
}

const char *menuText(MenuLanguage language, MenuTextKey key)
{
    if ((unsigned)language >= MENU_TEXT_LANGUAGES || (unsigned)key >= MENU_TEXT_COUNT)
        return "";
    return texts[language][key];
}
