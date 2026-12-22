#include "report.h"

#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <string>

namespace rh {

void reportError(const char* message, SDL_Window* parent) {
    std::fprintf(stderr, "Error: %s\n", message);
    std::string path;
    if (char* base = SDL_GetBasePath()) {
        path = std::string(base) + "robinhood.log";
        SDL_free(base);
    }
    FILE* f = path.empty() ? nullptr : std::fopen(path.c_str(), "a");
    if (!f) {
        if (char* pref = SDL_GetPrefPath("RobinHoodPort", "RobinHood")) {
            path = std::string(pref) + "robinhood.log";
            SDL_free(pref);
            f = std::fopen(path.c_str(), "a");
        }
    }
    if (f) {
        const std::time_t t = std::time(nullptr);
        char when[64];
        std::strftime(when, sizeof when, "%Y-%m-%d %H:%M:%S", std::localtime(&t));
        std::fprintf(f, "[%s] %s\n", when, message);
        std::fclose(f);
    }
    if (!std::getenv("SDL_VIDEODRIVER") || std::string(std::getenv("SDL_VIDEODRIVER")) != "dummy")
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "The Adventures of Robin Hood", message, parent);
}

}  // namespace rh
