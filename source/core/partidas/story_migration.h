#ifndef KS_STORY_MIGRATION_H
#define KS_STORY_MIGRATION_H
#include "save_format.h"

void storyUpdateRevision(GameSave *save, uint32_t revision);
/* Arreglamos esos nombres en la copia del listado... sin abrir el guion ni tocar la partida original. */
void storyUpdateSceneNames(GameSave *save);
#endif
