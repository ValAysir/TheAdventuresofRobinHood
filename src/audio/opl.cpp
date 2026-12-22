#include "audio/opl.h"

#include <SDL.h>

#include <algorithm>
#include <cstdio>

#include "ymfm_opl.h"

namespace rh::audio {

struct Opl::Impl : ymfm::ymfm_interface {
    ymfm::ym3812 chip{*this};
};

Opl::Opl() : impl_(std::make_unique<Impl>()) { reset(); }
Opl::~Opl() = default;

void Opl::reset() {
    impl_->chip.reset();
    addr_ = timerCtl_ = status_ = 0;
}

void Opl::writeAddress(uint8_t v) {
    addr_ = v;
    impl_->chip.write_address(v);
}

void Opl::writeData(uint8_t v) {
    if (addr_ == 0x04) {
        // Timer control: bit 7 resets the flags; starting an unmasked timer
        // sets its flag at once (real hardware: after 80 us / 320 us), which
        // is all AdLib detection routines look for.
        if (v & 0x80) {
            status_ = 0;
        } else {
            timerCtl_ = v;
            if ((v & 0x01) && !(v & 0x40)) status_ |= 0xC0;
            if ((v & 0x02) && !(v & 0x20)) status_ |= 0xA0;
        }
    }
    impl_->chip.write_data(v);
}

uint8_t Opl::readStatus() { return status_ | 0x06; }

void Opl::generate(double seconds, std::vector<int16_t>& out) {
    fraction_ += seconds * RATE;
    const int n = int(fraction_);
    fraction_ -= n;
    ymfm::ym3812::output_data o;
    out.reserve(out.size() + size_t(n));
    for (int k = 0; k < n; ++k) {
        impl_->chip.generate(&o);
        // ymfm's OPL2 output leaves lots of headroom; bring it to a normal level.
        out.push_back(int16_t(std::clamp(o.data[0] * 4, -32768, 32767)));
    }
}

bool AudioOut::open() {
    if (SDL_InitSubSystem(SDL_INIT_AUDIO) != 0) return false;
    SDL_AudioSpec want{}, have{};
    want.freq = Opl::RATE;
    want.format = AUDIO_S16SYS;
    want.channels = 1;
    want.samples = 1024;
    dev_ = SDL_OpenAudioDevice(nullptr, 0, &want, &have, 0);  // SDL resamples to the device
    if (!dev_) {
        std::fprintf(stderr, "Audio unavailable: %s\n", SDL_GetError());
        return false;
    }
    SDL_PauseAudioDevice(dev_, 0);
    return true;
}

void AudioOut::close() {
    if (dev_) SDL_CloseAudioDevice(dev_);
    dev_ = 0;
}

void AudioOut::submit(const std::vector<int16_t>& s) {
    if (capturePath_) capture_.insert(capture_.end(), s.begin(), s.end());
    if (!dev_ || s.empty()) return;
    // Audio arrives in 20 ms slices (one per 50 Hz tick). Keep ~60-150 ms
    // queued: prime with silence when the queue runs dry, drop when too full.
    const Uint32 bytesPerMs = Opl::RATE * 2 / 1000;
    const Uint32 queued = SDL_GetQueuedAudioSize(dev_);
    if (queued > bytesPerMs * 150) return;
    if (queued < bytesPerMs * 10) {
        const std::vector<int16_t> silence(size_t(Opl::RATE * 60 / 1000), 0);
        SDL_QueueAudio(dev_, silence.data(), Uint32(silence.size() * sizeof(int16_t)));
    }
    SDL_QueueAudio(dev_, s.data(), Uint32(s.size() * sizeof(int16_t)));
}

void AudioOut::startCapture(const char* path) { capturePath_ = path; }

AudioOut::~AudioOut() {
    close();
    if (!capturePath_) return;
    FILE* f = std::fopen(capturePath_, "wb");
    if (!f) return;
    auto w32 = [&](uint32_t v) { std::fwrite(&v, 4, 1, f); };
    auto w16 = [&](uint16_t v) { std::fwrite(&v, 2, 1, f); };
    const uint32_t bytes = uint32_t(capture_.size() * 2);
    std::fwrite("RIFF", 1, 4, f); w32(36 + bytes); std::fwrite("WAVEfmt ", 1, 8, f);
    w32(16); w16(1); w16(1); w32(Opl::RATE); w32(Opl::RATE * 2); w16(2); w16(16);
    std::fwrite("data", 1, 4, f); w32(bytes);
    std::fwrite(capture_.data(), 2, capture_.size(), f);
    std::fclose(f);
}

}  // namespace rh::audio
