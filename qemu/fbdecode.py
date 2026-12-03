import sys, base64, zlib, struct, re, os
log, outdir = sys.argv[1], sys.argv[2]
SWAP = '--swap' in sys.argv  # LVGL SPI adapters emit byte-swapped RGB565
os.makedirs(outdir, exist_ok=True)
cur=None; buf=bytearray(); W=H=0; n=0
def png(path,w,h,rgb):
    raw=b''.join(b'\x00'+bytes(rgb[y*w*3:(y+1)*w*3]) for y in range(h))
    def ck(t,d): c=struct.pack('>I',len(d))+t+d; return c+struct.pack('>I',zlib.crc32(t+d)&0xffffffff)
    open(path,'wb').write(b'\x89PNG\r\n\x1a\n'+ck(b'IHDR',struct.pack('>IIBBBBB',w,h,8,2,0,0,0))+ck(b'IDAT',zlib.compress(raw,6))+ck(b'IEND',b''))
for line in open(log,'rb'):
    line=line.strip().decode('latin1')
    if line.startswith('FBBEGIN'):
        _,name,W,H=line.split(); W=int(W);H=int(H); cur=name; buf=bytearray()
    elif line.startswith('FB:') and cur:
        try: buf+=base64.b64decode(line[3:])
        except Exception: pass
    elif line.startswith('FBEND') and cur:
        if len(buf)==W*H*2:
            rgb=bytearray(W*H*3); cx=cy=W/2; r2=(W/2)**2
            for i in range(W*H):
                v=(buf[2*i]<<8|buf[2*i+1]) if SWAP else (buf[2*i]|(buf[2*i+1]<<8)); x=i%W; y=i//W
                if (x-cx)**2+(y-cy)**2>r2: continue
                rgb[3*i]=((v>>11)&31)*255//31; rgb[3*i+1]=((v>>5)&63)*255//63; rgb[3*i+2]=(v&31)*255//31
            png(os.path.join(outdir,f'qemu-{cur}.png'),W,H,rgb); n+=1; print('ok',cur)
        else: print('bad size',cur,len(buf))
        cur=None
print(n,'frames')
