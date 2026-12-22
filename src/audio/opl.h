// AdLib (YM3812 / OPL2) emulation for the recompiled sound driver, using ymfm.
// Register writes come from the game thread; audio is generated on the same
// thread in step with the 50 Hz driver tick and queued to SDL.
#pragma once
#include <cstdint>
#include <memory>
#include <vector>

namespace rh::audio {

class Opl {
public:
    static constexpr int CLOCK = 3579545;
    static constexpr int RATE = CLOCK / 72;  // 49716 Hz native OPL2 sample rate

    Opl();
    ~Opl();
    void reset();
    void writeAddress(uint8_t v);
    void writeData(uint8_t v);
    uint8_t readStatus();  // includes the timer flags the driver's detection expects
    // Append `seconds` worth of mono samples (native rate) to `out`.
    void generate(double seconds, std::vector<int16_t>& out);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
    uint8_t addr_ = 0, timerCtl_ = 0, status_ = 0;
    double fraction_ = 0;
};

// SDL output + optional WAV capture.
class AudioOut {
public:
    bool open();       // returns false if no audio device (game continues silent)
    void close();
    void submit(const std::vector<int16_t>& samples);
    void startCapture(const char* wavPath);
    ~AudioOut();

private:
    uint32_t dev_ = 0;
    std::vector<int16_t> capture_;
    const char* capturePath_ = nullptr;
};

}  // namespace rh::audio
