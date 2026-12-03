# Approximate PIL renders of ALL 0.3.0-base2 screens (466x466 round AMOLED). Layout from ab_settings.cpp / main.cpp / xiaozhi ab1 patch.
# QEMU has no model of the QSPI CO5300 panel, so these are mock-ups, not framebuffer captures. Example networks only.
import importlib.util, sys
spec=importlib.util.spec_from_file_location("r","render_v030.py"); r=importlib.util.module_from_spec(spec); spec.loader.exec_module(r)
from PIL import Image, ImageDraw
W=r.W; f=r.f; DJ=r.DJ
def slider(name,val,note,hdr):
    im,d=r.base(); r.title(d,hdr,True)
    d.text((W//2,W//2-70),name,font=f(22),fill=r.TXT,anchor="mm")
    d.text((W//2,W//2-24),f"{val} %",font=f(30),fill=r.ACC,anchor="mm")
    x0,x1,y=W//2-150,W//2+150,W//2+34
    d.rounded_rectangle((x0,y-9,x1,y+9),radius=9,fill=r.ROW)
    kx=x0+int((x1-x0)*(val-10)/90); d.rounded_rectangle((x0,y-9,kx,y+9),radius=9,fill=r.ACC); d.ellipse((kx-14,y-14,kx+14,y+14),fill=r.TXT)
    d.text((W//2,W//2+90),note,font=f(14),fill=r.DIM,anchor="mm"); return r.mask(im)
def about():
    im,d=r.base(); r.title(d,"Acerca de",True)
    lines=["Launcher: ai-buddy-launcher-0.3.0-base","Asistente: xiaozhi 2.5.2","ESP-IDF v5.5.5","MAC AA:BB:CC:DD:EE:FF","IP: 192.168.1.50",
           "Memoria libre: 120 KB interna · 5100 KB PSRAM","Hora: sincronizada (Lima)","","Licencias: Apache-2.0 (Espressif,","Waveshare) · MIT (Pana) · OFL (Hanken)"]
    for i,t in enumerate(lines): d.text((W//2,112+i*24),t,font=f(16),fill=r.TXT,anchor="mm")
    return r.mask(im)
def recents():
    im,d=r.base(); r.statusbar(d)
    # Brookesia recents: horizontal cards with app snapshot + name; here two apps open
    for i,(nm,off) in enumerate((("Ajustes",0),("Asistente",230))):
        x=70+off-60; d.rounded_rectangle((x,150,x+190,330),radius=18,fill=r.ROW,outline=(71,85,105),width=2)
        ic=Image.open(f"pixel-v021/icon-{'ajustes' if i==0 else 'asistente'}-g28.png").convert("RGBA").resize((84,84),Image.NEAREST); im.paste(ic,(x+53,190),ic)
        d.text((x+95,350),nm,font=f(18),fill=r.TXT,anchor="mm")
    d.text((W//2,410),"desliza arriba para cerrar",font=f(13),fill=r.DIM,anchor="mm"); return r.mask(im)
def volviendo():
    im,d=r.base(); d.text((W//2,52),"12:24",font=f(22),fill=r.TXT,anchor="mm")
    d.rounded_rectangle((70,200,W-70,266),radius=20,fill=(30,41,59)); d.text((W//2,233),"Volviendo al launcher...",font=f(22),fill=r.TXT,anchor="mm")
    d.text((W//2,330),"xiaozhi 2.5.2 (aviso de BOOT)",font=f(13),fill=r.DIM,anchor="mm"); return r.mask(im)
def suelta():
    im,d=r.base(); d.text((W//2,52),"12:24",font=f(22),fill=r.TXT,anchor="mm")
    d.rounded_rectangle((50,200,W-50,266),radius=20,fill=(30,41,59)); d.text((W//2,233),"Suelta BOOT para volver al launcher",font=f(18),fill=r.TXT,anchor="mm")
    return r.mask(im)
S={"home":r.home(),"ajustes":r.ajustes(),"wifi":r.wifi(),
   "brillo":slider("Brillo",80,"Solo para el launcher","Pantalla"),"sonido":slider("Volumen",70,"Se aplica al asistente (xiaozhi)","Sonido"),
   "acerca":about(),"recientes":recents(),"suelta-boot":suelta(),"volviendo":volviendo()}
for k,v in S.items(): v.save(f"renders-v030b/render-030b-{k}.png")
names=list(S); cols=3; rows=(len(names)+cols-1)//cols
sheet=Image.new("RGB",(cols*(W+20)+20,rows*(W+50)+20),(20,20,20)); dd=ImageDraw.Draw(sheet)
lab={"home":"Home","ajustes":"Ajustes","wifi":"Ajustes > Wi-Fi","brillo":"Ajustes > Pantalla (Brillo)","sonido":"Ajustes > Sonido","acerca":"Ajustes > Acerca de","recientes":"Recientes","suelta-boot":"xiaozhi: BOOT 3 s","volviendo":"xiaozhi: Volviendo al launcher"}
for i,k in enumerate(names):
    x=20+(i%cols)*(W+20); y=20+(i//cols)*(W+50); sheet.paste(S[k],(x,y)); dd.text((x+W//2,y+W+22),lab[k],font=f(20),fill=r.TXT,anchor="mm")
sheet.save("renders-v030b/renders-030b-contact-sheet.png"); print("ok",len(S))
