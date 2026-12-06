// Cada vídeo con su ES/EN... tools/recursos/preparar_videos.py lo prepara desde videos.json, sin mezclarlos.
#ifndef KS_VIDEO_VARIANTS_H
#define KS_VIDEO_VARIANTS_H
#include "core/menu/menu.h"
typedef struct { const char *base; MenuLanguage language; const char *path; } VideoVariant;
static const VideoVariant VIDEO_VARIANTS[] = {
    {"romfs:/video/4Ls.moflex", MENU_ES, "romfs:/video/4Ls.moflex"},
    {"romfs:/video/4Ls.moflex", MENU_EN, "romfs:/video/4Ls.moflex"},
    {"romfs:/video/op_1.moflex", MENU_ES, "romfs:/video/es/op_1.moflex"},
    {"romfs:/video/op_1.moflex", MENU_EN, "romfs:/video/op_1.moflex"},
    {"romfs:/video/acto_01.moflex", MENU_ES, "romfs:/video/es/acto_01.moflex"},
    {"romfs:/video/acto_01.moflex", MENU_EN, "romfs:/video/acto_01.moflex"},
    {"romfs:/video/tc_act2_emi.moflex", MENU_ES, "romfs:/video/es/tc_act2_emi.moflex"},
    {"romfs:/video/tc_act2_emi.moflex", MENU_EN, "romfs:/video/en/tc_act2_emi.moflex"},
    {"romfs:/video/tc_act2_hanako.moflex", MENU_ES, "romfs:/video/es/tc_act2_hanako.moflex"},
    {"romfs:/video/tc_act2_hanako.moflex", MENU_EN, "romfs:/video/en/tc_act2_hanako.moflex"},
    {"romfs:/video/tc_act2_lilly.moflex", MENU_ES, "romfs:/video/es/tc_act2_lilly.moflex"},
    {"romfs:/video/tc_act2_lilly.moflex", MENU_EN, "romfs:/video/en/tc_act2_lilly.moflex"},
    {"romfs:/video/tc_act2_rin.moflex", MENU_ES, "romfs:/video/es/tc_act2_rin.moflex"},
    {"romfs:/video/tc_act2_rin.moflex", MENU_EN, "romfs:/video/en/tc_act2_rin.moflex"},
    {"romfs:/video/tc_act2_shizune.moflex", MENU_ES, "romfs:/video/es/tc_act2_shizune.moflex"},
    {"romfs:/video/tc_act2_shizune.moflex", MENU_EN, "romfs:/video/en/tc_act2_shizune.moflex"},
};
#endif
