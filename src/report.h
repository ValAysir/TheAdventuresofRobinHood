// Fatal-error reporting that works for a Windows GUI build (no console):
// message box + robinhood.log next to the executable (or in the save folder).
#pragma once
#include <SDL.h>

namespace rh {
void reportError(const char* message, SDL_Window* parent);
}
