// CPU state and instruction helpers used by the recompiled ISOVGA code
// (src/generated/*, produced by tools/recomp.py). Registers and flags mirror
// a real-mode 8086; memory is a flat 1 MB array.
#pragma once
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <type_traits>

namespace rh::recomp {

struct QuitGame {};

class Cpu;

// Everything the original touched that isn't plain memory.
class Host {
public:
    virtual ~Host() = default;
    virtual void interrupt(Cpu& c, uint8_t n) = 0;
    virtual uint8_t in8(Cpu& c, uint16_t port) = 0;
    virtual uint16_t in16(Cpu& c, uint16_t port) { return uint16_t(in8(c, port) | (in8(c, uint16_t(port + 1)) << 8)); }
    virtual void out8(Cpu& c, uint16_t port, uint8_t v) = 0;
    virtual void farCallHook(Cpu& c, uint16_t seg, uint16_t off) = 0;  // far call outside the program
    virtual void poll(Cpu& c) = 0;  // called on every backward branch: timer, input, display
    virtual void halt(Cpu& c) { poll(c); }
    virtual void hook(Cpu&, uint16_t /*routine*/) {}  // routines listed with recomp.py --hooks
    virtual void fault(Cpu& c, const char* what, uint16_t at) = 0;
};

enum class StrRep { none, rep, repe, repne };

class Cpu {
public:
    uint16_t ax = 0, bx = 0, cx = 0, dx = 0, si = 0, di = 0, bp = 0, sp = 0;
    uint16_t cs = 0, ds = 0, es = 0, ss = 0;
    bool cf = false, zf = false, sf = false, of = false, df = false, ifl = true, pf = false, af = false;
    uint8_t* mem = nullptr;  // 1 MB + 64 KB guard for segment wrap
    Host* host = nullptr;
    uint32_t pollCounter = 0;
    uint8_t unwind = 0;  // pending extra returns (routine popped its own return address)

    // ---- 8-bit register halves
    uint8_t axl() const { return uint8_t(ax); }
    uint8_t axh() const { return uint8_t(ax >> 8); }
    uint8_t bxl() const { return uint8_t(bx); }
    uint8_t bxh() const { return uint8_t(bx >> 8); }
    uint8_t cxl() const { return uint8_t(cx); }
    uint8_t cxh() const { return uint8_t(cx >> 8); }
    uint8_t dxl() const { return uint8_t(dx); }
    uint8_t dxh() const { return uint8_t(dx >> 8); }
    static void setl(uint16_t& r, uint8_t v) { r = uint16_t((r & 0xFF00) | v); }
    static void seth(uint16_t& r, uint8_t v) { r = uint16_t((r & 0x00FF) | (v << 8)); }
    void set_axl(uint8_t v) { setl(ax, v); }
    void set_axh(uint8_t v) { seth(ax, v); }
    void set_bxl(uint8_t v) { setl(bx, v); }
    void set_bxh(uint8_t v) { seth(bx, v); }
    void set_cxl(uint8_t v) { setl(cx, v); }
    void set_cxh(uint8_t v) { seth(cx, v); }
    void set_dxl(uint8_t v) { setl(dx, v); }
    void set_dxh(uint8_t v) { seth(dx, v); }

    // ---- memory
    static uint32_t lin(uint16_t s, uint16_t o) { return (uint32_t(s) << 4) + o; }  // < 0x10FFF0
    uint8_t rd8(uint16_t s, uint16_t o) const { return mem[lin(s, o)]; }
    uint16_t rd16(uint16_t s, uint16_t o) const { return uint16_t(mem[lin(s, o)] | (mem[lin(s, uint16_t(o + 1))] << 8)); }
    void wr8(uint16_t s, uint16_t o, uint8_t v) { mem[lin(s, o)] = v; }
    void wr16(uint16_t s, uint16_t o, uint16_t v) {
        mem[lin(s, o)] = uint8_t(v);
        mem[lin(s, uint16_t(o + 1))] = uint8_t(v >> 8);
    }
    void push(uint16_t v) { sp = uint16_t(sp - 2); wr16(ss, sp, v); }
    uint16_t pop() { uint16_t v = rd16(ss, sp); sp = uint16_t(sp + 2); return v; }

    // ---- flags
    uint16_t flags() const {
        return uint16_t(0xF002 | (cf ? 1 : 0) | (pf ? 4 : 0) | (af ? 0x10 : 0) | (zf ? 0x40 : 0) | (sf ? 0x80 : 0) |
                        (ifl ? 0x200 : 0) | (df ? 0x400 : 0) | (of ? 0x800 : 0));
    }
    void setFlags(uint16_t f) {
        cf = f & 1; pf = f & 4; af = f & 0x10; zf = f & 0x40; sf = f & 0x80;
        ifl = f & 0x200; df = f & 0x400; of = f & 0x800;
    }
    static bool parity(uint8_t v) { v ^= v >> 4; v ^= v >> 2; v ^= v >> 1; return !(v & 1); }
    template <typename T> void szp(T r) {
        zf = r == 0;
        sf = (r >> (sizeof(T) * 8 - 1)) & 1;
        pf = parity(uint8_t(r));
    }

    // ---- ALU (return result, set flags like the 8086)
    template <typename T> T addT(T a, T b, bool carry) {
        const uint32_t r = uint32_t(a) + b + (carry ? 1 : 0);
        const T res = T(r);
        cf = r >> (sizeof(T) * 8);
        of = ((a ^ res) & (b ^ res)) >> (sizeof(T) * 8 - 1) & 1;
        af = ((a ^ b ^ res) & 0x10) != 0;
        szp(res);
        return res;
    }
    template <typename T> T subT(T a, T b, bool borrow) {
        const uint32_t r = uint32_t(a) - b - (borrow ? 1 : 0);
        const T res = T(r);
        cf = (uint32_t(a) < uint32_t(b) + (borrow ? 1 : 0));
        of = ((a ^ b) & (a ^ res)) >> (sizeof(T) * 8 - 1) & 1;
        af = ((a ^ b ^ res) & 0x10) != 0;
        szp(res);
        return res;
    }
    template <typename T> T logicT(T r) { cf = of = false; af = false; szp(r); return r; }

    uint8_t add8(uint8_t a, uint8_t b) { return addT<uint8_t>(a, b, false); }
    uint16_t add16(uint16_t a, uint16_t b) { return addT<uint16_t>(a, b, false); }
    uint8_t adc8(uint8_t a, uint8_t b) { return addT<uint8_t>(a, b, cf); }
    uint16_t adc16(uint16_t a, uint16_t b) { return addT<uint16_t>(a, b, cf); }
    uint8_t sub8(uint8_t a, uint8_t b) { return subT<uint8_t>(a, b, false); }
    uint16_t sub16(uint16_t a, uint16_t b) { return subT<uint16_t>(a, b, false); }
    uint8_t sbb8(uint8_t a, uint8_t b) { return subT<uint8_t>(a, b, cf); }
    uint16_t sbb16(uint16_t a, uint16_t b) { return subT<uint16_t>(a, b, cf); }
    uint8_t and_8(uint8_t a, uint8_t b) { return logicT<uint8_t>(a & b); }
    uint16_t and_16(uint16_t a, uint16_t b) { return logicT<uint16_t>(a & b); }
    uint8_t or_8(uint8_t a, uint8_t b) { return logicT<uint8_t>(a | b); }
    uint16_t or_16(uint16_t a, uint16_t b) { return logicT<uint16_t>(a | b); }
    uint8_t xor_8(uint8_t a, uint8_t b) { return logicT<uint8_t>(a ^ b); }
    uint16_t xor_16(uint16_t a, uint16_t b) { return logicT<uint16_t>(a ^ b); }
    uint8_t inc8(uint8_t a) { bool c0 = cf; uint8_t r = add8(a, 1); cf = c0; return r; }
    uint16_t inc16(uint16_t a) { bool c0 = cf; uint16_t r = add16(a, 1); cf = c0; return r; }
    uint8_t dec8(uint8_t a) { bool c0 = cf; uint8_t r = sub8(a, 1); cf = c0; return r; }
    uint16_t dec16(uint16_t a) { bool c0 = cf; uint16_t r = sub16(a, 1); cf = c0; return r; }

    template <typename T> T shlT(T a, uint8_t n) {
        n &= 0x1F;
        if (!n) return a;
        const int bits = sizeof(T) * 8;
        uint32_t r = uint32_t(a) << n;
        cf = n <= bits ? (r >> bits) & 1 : false;
        T res = T(r);
        of = ((res >> (bits - 1)) & 1) != cf;
        szp(res);
        return res;
    }
    template <typename T> T shrT(T a, uint8_t n) {
        n &= 0x1F;
        if (!n) return a;
        const int bits = sizeof(T) * 8;
        cf = n <= bits ? (a >> (n - 1)) & 1 : false;
        T res = n < bits ? T(a >> n) : T(0);
        of = (a >> (bits - 1)) & 1;
        szp(res);
        return res;
    }
    template <typename T> T sarT(T a, uint8_t n) {
        n &= 0x1F;
        if (!n) return a;
        const int bits = sizeof(T) * 8;
        using S = typename std::conditional<sizeof(T) == 1, int8_t, int16_t>::type;
        int32_t v = S(a);
        cf = (v >> (n > bits ? bits - 1 : n - 1)) & 1;
        T res = T(v >> (n > bits ? bits - 1 : n));
        of = false;
        szp(res);
        return res;
    }
    template <typename T> T rolT(T a, uint8_t n) {
        const int bits = sizeof(T) * 8;
        n &= 0x1F;
        if (!n) return a;
        for (int k = 0; k < n; ++k) a = T((a << 1) | (a >> (bits - 1)));
        cf = a & 1;
        of = ((a >> (bits - 1)) & 1) != cf;
        return a;
    }
    template <typename T> T rorT(T a, uint8_t n) {
        const int bits = sizeof(T) * 8;
        n &= 0x1F;
        if (!n) return a;
        for (int k = 0; k < n; ++k) a = T((a >> 1) | (a << (bits - 1)));
        cf = (a >> (bits - 1)) & 1;
        of = (((a >> (bits - 1)) ^ (a >> (bits - 2))) & 1) != 0;
        return a;
    }
    template <typename T> T rclT(T a, uint8_t n) {
        const int bits = sizeof(T) * 8;
        n &= 0x1F;
        for (int k = 0; k < n; ++k) {
            bool out = (a >> (bits - 1)) & 1;
            a = T((a << 1) | (cf ? 1 : 0));
            cf = out;
        }
        if (n) of = ((a >> (bits - 1)) & 1) != cf;
        return a;
    }
    template <typename T> T rcrT(T a, uint8_t n) {
        const int bits = sizeof(T) * 8;
        n &= 0x1F;
        for (int k = 0; k < n; ++k) {
            bool out = a & 1;
            a = T((a >> 1) | (T(cf ? 1 : 0) << (bits - 1)));
            cf = out;
        }
        if (n) of = (((a >> (bits - 1)) ^ (a >> (bits - 2))) & 1) != 0;
        return a;
    }
    uint8_t shl8(uint8_t a, uint8_t n) { return shlT(a, n); }
    uint16_t shl16(uint16_t a, uint8_t n) { return shlT(a, n); }
    uint8_t shr8(uint8_t a, uint8_t n) { return shrT(a, n); }
    uint16_t shr16(uint16_t a, uint8_t n) { return shrT(a, n); }
    uint8_t sar8(uint8_t a, uint8_t n) { return sarT(a, n); }
    uint16_t sar16(uint16_t a, uint8_t n) { return sarT(a, n); }
    uint8_t rol8(uint8_t a, uint8_t n) { return rolT(a, n); }
    uint16_t rol16(uint16_t a, uint8_t n) { return rolT(a, n); }
    uint8_t ror8(uint8_t a, uint8_t n) { return rorT(a, n); }
    uint16_t ror16(uint16_t a, uint8_t n) { return rorT(a, n); }
    uint8_t rcl8(uint8_t a, uint8_t n) { return rclT(a, n); }
    uint16_t rcl16(uint16_t a, uint8_t n) { return rclT(a, n); }
    uint8_t rcr8(uint8_t a, uint8_t n) { return rcrT(a, n); }
    uint16_t rcr16(uint16_t a, uint8_t n) { return rcrT(a, n); }

    void mul8(uint8_t v) { ax = uint16_t(axl() * v); cf = of = axh() != 0; }
    void mul16(uint16_t v) {
        uint32_t r = uint32_t(ax) * v;
        ax = uint16_t(r); dx = uint16_t(r >> 16); cf = of = dx != 0;
    }
    void imul8(uint8_t v) {
        int16_t r = int16_t(int8_t(axl())) * int8_t(v);
        ax = uint16_t(r); cf = of = r != int8_t(r);
    }
    void imul16(uint16_t v) {
        int32_t r = int32_t(int16_t(ax)) * int16_t(v);
        ax = uint16_t(r); dx = uint16_t(uint32_t(r) >> 16); cf = of = r != int16_t(r);
    }
    void div8(uint8_t v) {
        if (!v || ax / v > 0xFF) { divideError(); return; }
        uint16_t q = ax / v, r = ax % v;
        ax = uint16_t((r << 8) | q);
    }
    void div16(uint16_t v) {
        uint32_t n = (uint32_t(dx) << 16) | ax;
        if (!v || n / v > 0xFFFF) { divideError(); return; }
        ax = uint16_t(n / v); dx = uint16_t(n % v);
    }
    void idiv8(uint8_t v) {
        int16_t n = int16_t(ax); int8_t d = int8_t(v);
        if (!d) { divideError(); return; }
        int q = n / d, r = n % d;
        if (q > 127 || q < -128) { divideError(); return; }
        ax = uint16_t((uint8_t(r) << 8) | uint8_t(q));
    }
    void idiv16(uint16_t v) {
        int32_t n = int32_t((uint32_t(dx) << 16) | ax); int16_t d = int16_t(v);
        if (!d) { divideError(); return; }
        int32_t q = n / d, r = n % d;
        if (q > 32767 || q < -32768) { divideError(); return; }
        ax = uint16_t(q); dx = uint16_t(r);
    }

    // ---- string instructions
    void str_lodsb(uint16_t seg, StrRep rep);
    void str_lodsw(uint16_t seg, StrRep rep);
    void str_stosb(uint16_t seg, StrRep rep);
    void str_stosw(uint16_t seg, StrRep rep);
    void str_movsb(uint16_t seg, StrRep rep);
    void str_movsw(uint16_t seg, StrRep rep);
    void str_scasb(uint16_t seg, StrRep rep);
    void str_scasw(uint16_t seg, StrRep rep);
    void str_cmpsb(uint16_t seg, StrRep rep);
    void str_cmpsw(uint16_t seg, StrRep rep);

    // ---- control
    uint16_t lastLoop = 0;  // address of the last backward branch (diagnostics)
    void poll(uint16_t at = 0) {
        lastLoop = at;
        if ((++pollCounter & 0x3F) == 0) host->poll(*this);
    }
    void farCall(uint16_t seg, uint16_t off, uint16_t retIp);
    void badDispatch(uint16_t target) {
        char buf[96];
        std::snprintf(buf, sizeof buf, "dispatch to unknown routine %04X (returning to %04X, cs=%04X)", target,
                      rd16(ss, sp), cs);
        host->fault(*this, buf, target);
    }
    void stackFault(uint16_t at, uint16_t expected) {
        char buf[96];
        std::snprintf(buf, sizeof buf, "stack imbalance after call at %04X: sp %04X, expected %04X", at, sp, expected);
        host->fault(*this, buf, at);
    }
    void unimplemented(uint16_t at, const char* what) { host->fault(*this, what, at); }
    void divideError() { host->fault(*this, "divide error", 0); }
};

}  // namespace rh::recomp
