import struct,sys
d=open(sys.argv[1],'rb').read()
(sig,lastp,np,nrel,hdrp,minal,maxal,ss,sp,cs_,ip,cs,relo,ov)=struct.unpack('<2sHHHHHHHHHHHHH',d[:28])
hdr=hdrp*16; size=(np-1)*512+(lastp or 512)
print(f'pages={np} last={lastp} imgsize={size-hdr} hdr={hdr} nrel={nrel} relo={relo:#x} CS:IP={cs:04x}:{ip:04x} SS:SP={ss:04x}:{sp:04x} minalloc={minal} filelen={len(d)}')
rels=[struct.unpack('<HH',d[relo+4*i:relo+4*i+4]) for i in range(nrel)]
segs=sorted(set(s for o,s in rels)); print('reloc segs',[hex(s) for s in segs])
open(sys.argv[2],'wb').write(d[hdr:size])
