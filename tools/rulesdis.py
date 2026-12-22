"""Disassemble RULES.PRG rule streams (init, event, character scripts).
Operand signatures were derived from ISOVGA handlers by tools/handlers.py:
C = character ref (0080:6AA2), L = cell location (0080:6AE3), w = literal word."""
import struct,sys,re
sys.path.insert(0,__file__.rsplit('/',1)[0]); import rules
SIGS=open(__file__.rsplit('/',1)[0]+'/handler_sigs.txt').read().split('\n')
COND={};ACT={}
for l in SIGS:
    m=re.match(r'(cond|act)\s*(\d+) @\w+: (.*)',l)
    if not m: continue
    sig=sorted(m.group(3).split(' | '),key=len)[-1].replace('{','').replace('}','').replace('|','').replace('(','').replace(')','')
    (COND if m.group(1)=='cond' else ACT)[int(m.group(2))]=sig
SPECIAL={1000:'player',1001:'self',1002:'other',1003:'selfA6',1004:'focus'}
LTAG={0xff:'home',0xfe:'homeOf',0xfd:'here',0xfc:'cellOf',0xfb:'cellOfOther',0xfa:'target',0xf9:'selfA45',0xf8:'place',0xf7:'cellOfA6',0xf6:'stored'}
def opnd(t,v):
    if t=='C': return SPECIAL.get(v,f'#{v}')
    if t=='L':
        h,l=v>>8,v&0xff
        if h in LTAG: return LTAG[h]+(f'({l})' if h in(0xfe,0xfc,0xf8) else '')
        return f'({h},{l})'
    return str(v)
def dis(words,start=0,end=None,stop_at_list_end=True):
    i=start; out=[]; end=len(words) if end is None else end
    while i<end:
        if words[i]==0xFFF6: out.append('END'); i+=1
        if stop_at_list_end and out and out[-1]=='END': return out,i
        conds=[]
        while i<end and words[i]!=0xFFF8:
            c=words[i]; i+=1; neg=c>=1000; c-=1000*neg; sig=COND.get(c,'?')
            ops=[opnd(t,words[i+k]) for k,t in enumerate(sig)]; i+=len(sig)
            conds.append(('!' if neg else '')+f'c{c}('+','.join(ops)+')')
        i+=1; acts=[]
        while i<end and words[i]!=0xFFF7:
            a=words[i]; i+=1; sig=ACT.get(a,'?')
            if a>=len(ACT): raise ValueError(f'bad action {a} at {i-1}')
            ops=[opnd(t,words[i+k]) for k,t in enumerate(sig)]; i+=len(sig)
            acts.append(f'a{a}('+','.join(ops)+')')
        i+=1
        out.append('IF '+' & '.join(conds)+' THEN '+'; '.join(acts))
    return out,i
if __name__=='__main__':
    P=rules.parse(open(sys.argv[1],'rb').read())
    W=lambda b: list(struct.unpack('<%dH'%(len(b)//2),b))
    ok=True
    for name in('init','event'):
        w=W(P[name]); o,i=dis(w)
        print(f'== {name} ({len(w)} words, ended at {i})'); print('\n'.join('  '+x for x in o))
        ok&=(i==len(w))
    offs=W(P['scriptoffs']); sw=W(P['scripts'])
    for k,off in enumerate(offs):
        o,i=dis(sw,off//2)
        nxt=sorted(x//2 for x in offs if x//2>off//2)
        exp=nxt[0] if nxt else len(sw)
        if i!=exp: ok=False
        print(f'== script {k} @{off} ended {i} expected {exp}'); print('\n'.join('  '+x for x in o))
    print('ALL STREAMS ALIGNED' if ok else 'MISALIGNED', file=sys.stderr)
