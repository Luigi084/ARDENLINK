import struct, base64, math, sys
def cvt_rb(w,h,hz=60):
    hb=160; hfp=48; hs=32; vfp=3
    r=w/h
    vs={4/3:4,16/9:5,16/10:6,5/4:7,15/9:7}
    vsync=10
    for k,v in vs.items():
        if abs(r-k)<0.01: vsync=v
    # estimation de la periode de ligne
    hper=((1e6/hz)-460)/h  # us
    vbi=math.floor(460/hper)+1
    vbi=max(vbi, vfp+vsync+6)
    vt=h+vbi; ht=w+hb
    pclk=ht*vt*hz/1e6
    pclk=math.floor(pclk/0.25)*0.25
    return dict(pclk=int(round(pclk*1000)),ha=w,hb=hb,hfp=hfp,hs=hs,va=h,vb=vbi,vfp=vfp,vs=vsync)
def dtd(m,wmm,hmm):
    d=bytearray(18)
    d[0:2]=struct.pack('<H',m['pclk']//10)
    ha,hb,va,vb=m['ha'],m['hb'],m['va'],m['vb']
    d[2]=ha&255; d[3]=hb&255; d[4]=((ha>>8)<<4)|(hb>>8)
    d[5]=va&255; d[6]=vb&255; d[7]=((va>>8)<<4)|(vb>>8)
    hfp,hs,vfp,vs=m['hfp'],m['hs'],m['vfp'],m['vs']
    d[8]=hfp&255; d[9]=hs&255; d[10]=((vfp&15)<<4)|(vs&15)
    d[11]=((hfp>>8)<<6)|((hs>>8)<<4)|((vfp>>4)<<2)|(vs>>4)
    d[12]=wmm&255; d[13]=hmm&255; d[14]=((wmm>>8)<<4)|(hmm>>8)
    d[17]=0x1A
    return d
def size_mm(w,h):
    # meme densite qu'un 49" 32:9 (~0.234 mm/px)
    return 0, 0
base=[(3840,1080),(1920,1080),(1280,800)]
ext=[(2560,1440),(3840,2160),(3440,1440),(1920,1200),(2560,1600),(1280,720)]
big=[(5120,1440)]
e=bytearray(128)
e[0:8]=bytes([0,255,255,255,255,255,255,0])
m='ADL'; v=((ord(m[0])-64)<<10)|((ord(m[1])-64)<<5)|(ord(m[2])-64)
e[8:10]=struct.pack('>H',v); e[10:12]=struct.pack('<H',0x3811); e[12:16]=struct.pack('<I',1)
e[16]=49; e[17]=2026-1990; e[18]=1; e[19]=4
e[20]=0xA5; e[21]=0; e[22]=0; e[23]=120; e[24]=0x06
e[25:35]=bytes.fromhex('EE91A3544C99260F5054')
e[35]=0x20
for i in range(38,54,2): e[i]=1; e[i+1]=1
off=54
for w,h in base:
    e[off:off+18]=dtd(cvt_rb(w,h),*size_mm(w,h)); off+=18
nm=bytearray(18); nm[3]=0xFC; n=b'ARDENLINK\n'; nm[5:5+len(n)]=n
for i in range(5+len(n),18): nm[i]=0x20
e[off:off+18]=nm
e[126]=2
e[127]=(-sum(e[:127]))&255
x=bytearray(128)
x[0]=0x02; x[1]=0x03; x[2]=7; x[3]=0x80
x[4:7]=bytes([0xE2,0x00,0x40])
off=7
for w,h in ext:
    x[off:off+18]=dtd(cvt_rb(w,h),*size_mm(w,h)); off+=18
x[127]=(-sum(x[:127]))&255
# DisplayID 1.3 : definitions de plus de 4095 pixels de large (hors de portee des DTD EDID)
def did_t1(m):
    d=bytearray(20)
    pc=m['pclk']//10-1
    d[0]=pc&255; d[1]=(pc>>8)&255; d[2]=(pc>>16)&255
    d[3]=0x00
    def le(i,v): d[i]=v&255; d[i+1]=(v>>8)&255
    le(4,m['ha']-1); le(6,m['hb']-1); le(8,(m['hfp']-1)|0x8000); le(10,m['hs']-1)
    le(12,m['va']-1); le(14,m['vb']-1); le(16,(m['vfp']-1)); le(18,m['vs']-1)
    return d
blocks=bytearray()
name=b'ARDENLINK'
pid=bytes([0x00,0x00,0x00, 0x11,0x38, 1,0,0,0, 49, 2026-2000, len(name)])+name
blocks+=bytes([0x00,0x00,len(pid)])+pid
tim=bytearray()
for w,h in big: tim+=did_t1(cvt_rb(w,h))
blocks+=bytes([0x03,0x00,len(tim)])+tim
did=bytearray(128)
did[0]=0x70
sec=bytearray([0x12,len(blocks),0x03,0x00])+blocks
sec.append((-sum(sec))&255)
did[1:1+len(sec)]=sec
did[127]=(-sum(did[:127]))&255
e[127]=(-sum(e[:127]))&255
b=bytes(e+x+did)
open('ardenlink-virtuel.bin','wb').write(b)
print(base64.b64encode(b).decode())
