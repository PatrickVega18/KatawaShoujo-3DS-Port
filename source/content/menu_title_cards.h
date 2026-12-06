// El collage se arma con los recortes de ilustraciones_menu.json... lo prepara tools/recursos/preparar_menu.py.
#ifndef KS_MENU_TITLE_CARDS_H
#define KS_MENU_TITLE_CARDS_H
#include <stdint.h>
#define MENU_TITLE_CARDS_PATH "romfs:/menu/ilustraciones.t3x"
#define MENU_TITLE_CARD_COUNT 17
#define MENU_TITLE_ATLAS_WIDTH 256
#define MENU_TITLE_ATLAS_HEIGHT 256
typedef struct { uint32_t key, node; unsigned short sourceX, sourceY, width, height, x, y; } MenuTitleCard;
static const MenuTitleCard MENU_TITLE_CARDS[MENU_TITLE_CARD_COUNT] = {
    {UINT32_C(0x29ae94d0), UINT32_C(0xc81b4706), 1, 203, 45, 51, 301, 189},
    {UINT32_C(0x61c8fd0c), UINT32_C(0xdef0992c), 180, 1, 47, 62, 277, 152},
    {UINT32_C(0xad62fd92), UINT32_C(0x00000000), 51, 143, 40, 57, 268, 125},
    {UINT32_C(0xb20d8991), UINT32_C(0xfc2bec0a), 99, 203, 66, 41, 265, 199},
    {UINT32_C(0x8f6da021), UINT32_C(0x00000000), 133, 79, 46, 59, 252, 181},
    {UINT32_C(0x3d4d7c31), UINT32_C(0x00000000), 1, 1, 86, 76, 230, 148},
    {UINT32_C(0xa7a7f48b), UINT32_C(0x00000000), 124, 143, 53, 55, 233, 112},
    {UINT32_C(0xd9cffad3), UINT32_C(0x0282f9a9), 179, 143, 40, 54, 313, 150},
    {UINT32_C(0x7fb8f167), UINT32_C(0x00000000), 1, 143, 48, 58, 292, 112},
    {UINT32_C(0xba1fcfe9), UINT32_C(0x00000000), 1, 79, 42, 62, 266, 80},
    {UINT32_C(0x516c6cc3), UINT32_C(0xd6ae8082), 45, 79, 36, 62, 332, 161},
    {UINT32_C(0x6c0c4573), UINT32_C(0x00000000), 93, 143, 29, 57, 335, 118},
    {UINT32_C(0x6c0c4573), UINT32_C(0x00000000), 89, 1, 39, 72, 316, 93},
    {UINT32_C(0xde2c9963), UINT32_C(0x00000000), 181, 79, 47, 59, 290, 76},
    {UINT32_C(0x9e40d4c5), UINT32_C(0x3dbaee07), 48, 203, 49, 50, 328, 190},
    {UINT32_C(0x893bc086), UINT32_C(0x00000000), 130, 1, 48, 69, 352, 153},
    {UINT32_C(0xed5aad4f), UINT32_C(0x00000000), 83, 79, 48, 60, 351, 123},
};
#endif
