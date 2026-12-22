import struct,sys,json
img=bytearray(open(sys.argv[1],'rb').read())
CS=0x4ce; h=img[CS*16:]
rip,rcs,mem,esz,rsp,rss,dlen,skip,sig=struct.unpack('<8H2s',h[:18]); assert sig==b'RB'
src=CS*16-(skip-1)*16; buf=bytearray(max(dlen*16,src)); buf[:src]=img[:src]
dst=dlen*16
for _ in range(16):
    if buf[src-1]==0xff: src-=1
    else: break
while True:
    cmd=buf[src-1]; L=buf[src-3]|(buf[src-2]<<8); src-=3
    if cmd&0xfe==0xb0:
        b=buf[src-1]; src-=1; dst-=L; buf[dst:dst+L]=bytes([b])*L
    elif cmd&0xfe==0xb2:
        src-=L; dst-=L; buf[dst:dst+L]=bytes(buf[src:src+L])
    else: raise SystemExit(f'bad cmd {cmd:#x} at {src}')
    if cmd&1: break
print('final src',src,'dst',dst)
# relocs after error string
i=h.find(b'corrupt')+7; rel=[]
for seg in range(16):
    n=struct.unpack('<H',h[i:i+2])[0]; i+=2
    for k in range(n): rel.append((seg*0x1000,struct.unpack('<H',h[i:i+2])[0])); i+=2
print('entry %04x:%04x stack %04x:%04x len %d relocs %s'%(rcs,rip,rss,rsp,len(buf),[(hex(s),hex(o)) for s,o in rel]))
open(sys.argv[2],'wb').write(buf)
json.dump({'cs':rcs,'ip':rip,'ss':rss,'sp':rsp,'relocs':rel},open(sys.argv[2]+'.json','w'))
