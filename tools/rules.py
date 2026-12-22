import struct,sys,json
class R:
    def __init__(s,d): s.d=d; s.p=0
    def b(s): v=s.d[s.p]; s.p+=1; return v
    def w(s): v=struct.unpack('<H',s.d[s.p:s.p+2])[0]; s.p+=2; return v
    def blk(s,n): v=s.d[s.p:s.p+n]; s.p+=n; return v
def parse(d):
    r=R(d); P={}
    P['hdr']=r.w()
    n=r.w(); P['blk2176']=r.blk(n)
    N=r.w(); chars=[]
    for i in range(N):
        c=dict(x=r.w(),y=r.w(),height=r.w(),frame=r.w(),f=[r.b() for _ in range(10)],t1=r.blk(32),t2=r.blk(32))
        chars.append(c)
    P['chars']=chars
    A=r.w(); B=r.w(); P['blk217e']=r.blk(A*2); P['blk217a']=r.blk(B)
    n=r.w(); P['init']=r.blk(n*2)
    n=r.w(); P['event']=r.blk(n*2)
    n=r.w(); P['scriptoffs']=r.blk(n*2); m=r.w(); P['scripts']=r.blk(m)
    P['blk223d']=r.blk(60)
    n=r.b(); lens=[r.b() for _ in range(n)]; P['strlens']=lens; P['strings']=r.blk(sum(lens))
    n=r.w(); P['tbl227b']=[(r.w(),r.w(),r.w(),r.w()) for _ in range(n)]
    P['w2768']=r.w(); P['b27ba']=r.blk(20); P['w276a']=[r.w() for _ in range(20)]; P['w2792']=[r.w() for _ in range(20)]
    P['_end']=r.p; P['_len']=len(d)
    return P
if __name__=='__main__':
    for f in sys.argv[1:]:
        P=parse(open(f,'rb').read())
        print(f,'chars',len(P['chars']),'init',len(P['init']),'event',len(P['event']),'nscripts',len(P['scriptoffs'])//2,'scriptbytes',len(P['scripts']),'strings',len(P['strlens']),'end',P['_end'],'of',P['_len'])
