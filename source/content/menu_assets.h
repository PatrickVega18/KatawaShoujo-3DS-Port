// Las imágenes del menú las saca tools/recursos/preparar_menu.py... los originales ni tocarlos.
#ifndef KS_MENU_ASSETS_H
#define KS_MENU_ASSETS_H
#define MENU_TOP_PATH "romfs:/menu/principal_superior.t3x"
#define MENU_BOTTOM_PATH "romfs:/menu/principal_inferior.t3x"
#define MENU_PANEL_PATH "romfs:/menu/opciones_creditos.t3x"
#define MENU_LOAD_PANEL_PATH "romfs:/menu/panel_partidas.t3x"
#define MENU_POPUP_PATH "romfs:/menu/confirmacion.t3x"
#define MENU_CHIBI_PATH "romfs:/gui/iconos/emi.t3x"
#define MENU_LOAD_CHIBI_PATH "romfs:/gui/iconos/hanako.t3x"
#define MENU_RETURN_PATH "romfs:/gui/iconos/volver.t3x"
#define MENU_SLOT_FRAME_PATH "romfs:/gui/marco_partida.t3x"
#define MENU_DOTS_PATH "romfs:/vfx/menuTransition2.t3x"
#define MENU_SLIDER_TRACK_PATH "romfs:/menu/pista_ajuste.t3x"
#define MENU_SLIDER_THUMB_PATH "romfs:/menu/tirador_ajuste.t3x"
#define MENU_EXTRAS_LOCKED_PATH "romfs:/menu/extras/bloqueado.t3x"
#define MENU_EXTRAS_LOCKED_TRACK_PATH "romfs:/menu/extras/pista_bloqueada.t3x"
#define MENU_EXTRAS_CHIBIS_PATH "romfs:/menu/extras/chibis.t3x"
#define MENU_SOLID_PATH "romfs:/gui/blanco.t3x"
#define MENU_THUMBNAILS_PATH "romfs:/gui/miniaturas/atlas.t3x"
#define MENU_WIOSNA_PATH "romfs:/musica/wiosna.pcm"
#define MENU_AUDIO_RATE 22050
#define MENU_AUDIO_CHANNELS 2
#define MENU_AUDIO_FRAME_BYTES 4
typedef struct { const char *key; unsigned short x,y,width,height; } MenuThumbnail;
#define MENU_THUMBNAIL_COUNT 22
static const MenuThumbnail MENU_THUMBNAILS[MENU_THUMBNAIL_COUNT] = {
    {"fondoCrato",2,2,40,30},
    {"hisao_class",66,2,40,30},
    {"hosp_room",130,2,40,30},
    {"intro-iwanako",194,2,40,30},
    {"school_cafeteria",258,2,40,30},
    {"school_council",322,2,40,30},
    {"school_courtyard",386,2,40,30},
    {"school_dormext_start",450,2,40,30},
    {"school_dormhallground",2,50,40,30},
    {"school_dormhallway",66,50,40,30},
    {"school_dormhisao",130,50,40,30},
    {"school_dormhisao_ni",194,50,40,30},
    {"school_dormhisao_ss",258,50,40,30},
    {"school_gardens",322,50,40,30},
    {"school_gate",386,50,40,30},
    {"school_hallway3",450,50,40,30},
    {"school_lobby",2,98,40,30},
    {"school_nursehall",66,98,40,30},
    {"school_nurseoffice",130,98,40,30},
    {"school_scienceroom",194,98,40,30},
    {"school_staircase2",258,98,40,30},
    {"snowywoods",322,98,40,30},
};

// Estos recortes vienen de menu.unity y se cuentan desde la esquina de arriba.
#define MENU_TOP_X (-30.0f)
#define MENU_TOP_Y 0.0f
#define MENU_TOP_WIDTH 460.0f
#define MENU_TOP_HEIGHT 240.0f
#define MENU_BOTTOM_WIDTH 320.0f
#define MENU_BOTTOM_HEIGHT 240.0f
#define MENU_PANEL_X 72.0f
#define MENU_PANEL_Y (-8.0f)
#define MENU_PANEL_SIZE 256.0f
#define MENU_LOAD_PANEL_X 50.0f
#define MENU_LOAD_PANEL_Y (-30.0f)
#define MENU_LOAD_PANEL_SIZE 300.0f
#define MENU_CHIBI_X 277.0f
#define MENU_CHIBI_Y 122.0f
#define MENU_CHIBI_SIZE 96.0f
#define MENU_DOTS_WIDTH 632.0f
#define MENU_DOTS_HEIGHT 330.0f
#define MENU_MAIN_TEXT_X 30.5f
#define MENU_MAIN_TEXT_Y 136.5f
#define MENU_MAIN_TEXT_STEP 17.0f
#endif
