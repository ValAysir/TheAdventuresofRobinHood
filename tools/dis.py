# recursive-descent 16-bit disassembler over flat image; addresses are linear
import sys,json,capstone as C
from capstone import x86
img=open(sys.argv[1],'rb').read(); meta=json.load(open(sys.argv[1]+'.json'))
md=C.Cs(C.CS_ARCH_X86,C.CS_MODE_16); md.detail=True
seen={}; labels={}; todo=[]
def add(seg,off,kind):
    lin=seg*16+off
    if 0<=lin<len(img): labels.setdefault(lin,(kind,seg)); todo.append((seg,off))
add(meta['cs'],meta['ip'],'entry')
for e in sys.argv[3:]:
    s,o=e.split(':'); add(int(s,16),int(o,16),'extra')
while todo:
    seg,off=todo.pop()
    while True:
        lin=seg*16+off
        if lin in seen or lin>=len(img): break
        ins=next(md.disasm(img[lin:lin+16],off),None)
        if ins is None: break
        seen[lin]=(seg,ins)
        m=ins.mnemonic; ops=ins.operands
        if m in('ret','retf','iret','hlt') : break
        if (m.startswith('j') or m in ('call','loop','loope','loopne','jcxz')) and ops:
            o=ops[0]
            if o.type==x86.X86_OP_IMM:
                add(seg,o.imm&0xffff,'call' if m=='call' else 'loc')
            elif m=='ljmp' or m=='lcall': pass
            if m=='jmp': break
        if m in('ljmp','lcall'):
            parts=ins.op_str.split(':')
            if len(parts)==2:
                try: add(int(parts[0],16),int(parts[1],16),'far')
                except: pass
            if m=='ljmp': break
        off=(off+ins.size)&0xffff
out=open(sys.argv[2],'w')
for lin in sorted(seen):
    seg,ins=seen[lin]
    if lin in labels: out.write(f'\n{labels[lin][0]}_{lin:05x}:\n')
    out.write(f'  {seg:04x}:{ins.address:04x}  {ins.bytes.hex():<14} {ins.mnemonic} {ins.op_str}\n')
print('instructions',len(seen),'labels',len(labels),'code bytes',sum(i.size for s,i in seen.values()))
