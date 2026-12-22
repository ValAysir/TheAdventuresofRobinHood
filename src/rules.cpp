#include "rules.h"

#include <stdexcept>

namespace rh {

namespace {
class Reader {
public:
    explicit Reader(const Bytes& d) : d_(d) {}
    uint8_t b() {
        need(1);
        return d_[p_++];
    }
    uint16_t w() {
        need(2);
        uint16_t v = static_cast<uint16_t>(d_[p_] | (d_[p_ + 1] << 8));
        p_ += 2;
        return v;
    }
    Bytes blk(size_t n) {
        need(n);
        Bytes v(d_.begin() + p_, d_.begin() + p_ + n);
        p_ += n;
        return v;
    }
    std::vector<uint16_t> words(size_t n) {
        std::vector<uint16_t> v(n);
        for (auto& x : v) x = w();
        return v;
    }
    size_t pos() const { return p_; }

private:
    void need(size_t n) const {
        if (p_ + n > d_.size()) throw std::runtime_error("RULES.PRG truncated");
    }
    const Bytes& d_;
    size_t p_ = 0;
};
}  // namespace

RulesFile loadRules(const DataDir& dir, char language) {
    const std::string name = std::string(1, language) + "RULES.PRG";
    const Bytes raw = dir.read(name);
    Reader r(raw);
    RulesFile f;

    f.header = r.w();
    f.block2176 = r.blk(r.w());

    const uint16_t nChars = r.w();
    f.characters.resize(nChars);
    for (auto& c : f.characters) {
        c.x = r.w();
        c.y = r.w();
        c.height = static_cast<uint8_t>(r.w());
        c.baseFrame = r.w();
        for (auto& a : c.attrs) a = r.b();
        for (auto& a : c.tableA) a = r.b();
        for (auto& a : c.tableB) a = r.b();
    }

    const uint16_t a = r.w(), b = r.w();
    f.block217E = r.blk(size_t(a) * 2);
    f.block217A = r.blk(b);
    f.initRules = r.words(r.w());
    f.eventRules = r.words(r.w());
    f.scriptOffsets = r.words(r.w());
    f.scripts = r.blk(r.w());
    for (auto& x : f.block223D) x = r.b();

    const uint8_t nStrings = r.b();
    std::vector<uint8_t> lens(nStrings);
    for (auto& l : lens) l = r.b();
    for (uint8_t l : lens) {
        Bytes s = r.blk(l);
        f.strings.emplace_back(s.begin(), s.end());
    }

    const uint16_t nQuads = r.w();
    for (uint16_t i = 0; i < nQuads; ++i) f.table227B.push_back({r.w(), r.w(), r.w(), r.w()});

    f.w2768 = r.w();
    for (auto& x : f.b27BA) x = r.b();
    for (auto& x : f.w276A) x = r.w();
    for (auto& x : f.w2792) x = r.w();
    for (auto& x : f.keymap) x = r.b();

    if (r.pos() != raw.size()) throw std::runtime_error(name + ": unexpected trailing data");
    return f;
}

}  // namespace rh
