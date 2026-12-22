#include "recomp/cpu.h"

#include "recomp_funcs.h"

namespace rh::recomp {

namespace {
inline int step(const Cpu& c, int size) { return c.df ? -size : size; }
}  // namespace

#define STR_LOOP(body, cond)                                   \
    if (rep == StrRep::none) { body; return; }                 \
    while (cx) {                                               \
        body;                                                  \
        --cx;                                                  \
        if (rep == StrRep::repe && !zf) break;                 \
        if (rep == StrRep::repne && zf) break;                 \
        (void)(cond);                                          \
    }

void Cpu::str_lodsb(uint16_t seg, StrRep rep) {
    STR_LOOP((set_axl(rd8(seg, si)), si = uint16_t(si + step(*this, 1))), 0)
}
void Cpu::str_lodsw(uint16_t seg, StrRep rep) {
    STR_LOOP((ax = rd16(seg, si), si = uint16_t(si + step(*this, 2))), 0)
}
void Cpu::str_stosb(uint16_t, StrRep rep) {
    STR_LOOP((wr8(es, di, axl()), di = uint16_t(di + step(*this, 1))), 0)
}
void Cpu::str_stosw(uint16_t, StrRep rep) {
    STR_LOOP((wr16(es, di, ax), di = uint16_t(di + step(*this, 2))), 0)
}
void Cpu::str_movsb(uint16_t seg, StrRep rep) {
    STR_LOOP((wr8(es, di, rd8(seg, si)), si = uint16_t(si + step(*this, 1)), di = uint16_t(di + step(*this, 1))), 0)
}
void Cpu::str_movsw(uint16_t seg, StrRep rep) {
    STR_LOOP((wr16(es, di, rd16(seg, si)), si = uint16_t(si + step(*this, 2)), di = uint16_t(di + step(*this, 2))), 0)
}
void Cpu::str_scasb(uint16_t, StrRep rep) {
    STR_LOOP((sub8(axl(), rd8(es, di)), di = uint16_t(di + step(*this, 1))), 0)
}
void Cpu::str_scasw(uint16_t, StrRep rep) {
    STR_LOOP((sub16(ax, rd16(es, di)), di = uint16_t(di + step(*this, 2))), 0)
}
void Cpu::str_cmpsb(uint16_t seg, StrRep rep) {
    STR_LOOP((sub8(rd8(seg, si), rd8(es, di)), si = uint16_t(si + step(*this, 1)), di = uint16_t(di + step(*this, 1))), 0)
}
void Cpu::str_cmpsw(uint16_t seg, StrRep rep) {
    STR_LOOP((sub16(rd16(seg, si), rd16(es, di)), si = uint16_t(si + step(*this, 2)), di = uint16_t(di + step(*this, 2))), 0)
}

void Cpu::farCall(uint16_t seg, uint16_t off, uint16_t retIp) {
    if (seg == 0x80 && hasFunction(off)) {
        push(cs);
        push(retIp);
        dispatch(*this, off);
        return;
    }
    host->farCallHook(*this, seg, off);
}

}  // namespace rh::recomp
