import sys
from PIL import Image
D=sys.argv[1]; LAYERS=sys.argv[2] if len(sys.argv)>2 else '012'; LH=int(sys.argv[3]) if len(sys.argv)>3 else 16
def rle(d,lim):
    o=bytearray();p=0
    while p<len(d) and len(o)<lim:
        b=d[p];p+=1
        if b==0xff: break
        if b&0x80: o+=bytes([d[p]])*(b&0x7f);p+=1
        else: o+=d[p:p+b];p+=b
    return bytes(o[:lim]).ljust(lim,b'\0')
s=open(D+'/SCREEN.GFX','rb').read(); pal=[min(255,c*4) for c in s[:768]]
cub=rle(open(D+'/CUBES0.GFX','rb').read(),0xf000)
import numpy as np
tiles=[np.frombuffer(cub[i*1024:(i+1)*1024],np.uint8).reshape(32,32) for i in range(60)]
m=open(D+'/ISOMAP.DTA','rb').read()
W=64*32+64; H=64*16+120
buf=np.zeros((H,W),np.uint8)
for y in range(64):
    for x in range(64):
        c=m[(y*64+x)*4:(y*64+x)*4+4]
        sx=(x-y)*16+W//2-16; sy=(x+y)*8+60
        for li,L in enumerate(LAYERS):  # whole-map overview (no characters/animation)
            t=c[int(L)]
            if t==0xff: continue
            t%=60
            T=tiles[t]; yy=sy-li*LH; R=buf[yy:yy+32,sx:sx+32]; np.copyto(R,T,where=T!=0)
im=Image.fromarray(buf,'P'); im.putpalette(pal); im.save(sys.argv[4] if len(sys.argv)>4 else '/home/claude/rh/out/iso.png'); print(im.size)
