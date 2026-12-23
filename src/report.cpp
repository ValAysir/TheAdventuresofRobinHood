#include "report.h"

#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <string>

namespace rh {

namespace {
void appendToLog(const char* message) {
    std::string path;
    if (char* base = SDL_GetBasePath()) {
        path = std::string(base) + "robinhood.log";
        SDL_free(base);
    }
    std::ofstream f;
    if (!path.empty()) f.open(std::filesystem::u8path(path), std::ios::app);
    if (!f.is_open()) {
        if (char* pref = SDL_GetPrefPath("RobinHoodPort", "RobinHood")) {
            path = std::string(pref) + "robinhood.log";
            SDL_free(pref);
            f.open(std::filesystem::u8path(path), std::ios::app);
        }
    }
    if (f.is_open()) {
        const std::time_t t = std::time(nullptr);
        char when[64];
        std::strftime(when, sizeof when, "%Y-%m-%d %H:%M:%S", std::localtime(&t));
        f << '[' << when << "] " << message << '\n';
    }
}
}  // namespace

void logLine(const char* message) {
    std::fprintf(stderr, "%s\n", message);
    appendToLog(message);
}

void reportError(const char* message, SDL_Window* parent) {
    std::fprintf(stderr, "Error: %s\n", message);
    appendToLog(message);
    if (!std::getenv("SDL_VIDEODRIVER") || std::string(std::getenv("SDL_VIDEODRIVER")) != "dummy")
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "The Adventures of Robin Hood", message, parent);
}

}  // namespace rh
