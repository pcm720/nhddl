#ifndef _UI_VISUAL_GAME_ID_H_
#define _UI_VISUAL_GAME_ID_H_

#include <gsKit.h>

// Draw Retro GEM visual Game ID into the current frame
void uiDrawVisualGameID(GSGLOBAL *gs, const char *gameID, int z);

// Clear, draw, and present visual Game ID for a few frames.
// Uses gsGlobal when set, otherwise initializes the GS with default video mode
void uiFlashVisualGameID(const char *gameID);

#endif
