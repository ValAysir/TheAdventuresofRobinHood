import sys
from PIL import Image
def rle(data, pos, n):
    out=bytearray()
    while len(out)<n and pos<len(data):
        b=data[pos]; pos+=1
        if b&0x80:
            out+=bytes([data[pos]])*(b&0x7f); pos+=1
        else:
            out+=data[pos:pos+b]; pos+=b
    return out,pos
for f in sys.argv[2:]:
    d=open(f,'rb').read()
    pal=[min(255,c*4) for c in d[:768]]
    px,end=rle(d,768,64000)
    print(f,len(d),'decoded',len(px),'consumed',end)
    im=Image.frombytes('P',(320,200),bytes(px[:64000]).ljust(64000,b'\0')); im.putpalette(pal)
    im.resize((640,400),Image.NEAREST).save(sys.argv[1]+'/'+f.split('/')[-1]+'.png')
