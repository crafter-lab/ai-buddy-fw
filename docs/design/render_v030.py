# Approximate PIL renders of the 0.3.0-base UI (466x466 round AMOLED). Not pixel-exact; layout per ab_settings.cpp/main.cpp.
from PIL import Image, ImageDraw, ImageFont
W=466; HK="/usr/share/fonts/truetype/sand-box/google/Hanken Grotesk/HankenGrotesk-VariableFont_wght.ttf"
DJ="/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf"
def f(s,p=HK): return ImageFont.truetype(p,s)
BG=(11,15,20); TXT=(229,231,235); DIM=(148,163,184); ACC=(56,189,248); ROW=(30,41,59); OK=(52,211,153); ERR=(248,113,113)
def base():
    im=Image.new("RGB",(W,W),BG); return im, ImageDraw.Draw(im)
def mask(im):
    m=Image.new("L",(W,W),0); ImageDraw.Draw(m).ellipse((0,0,W-1,W-1),fill=255)
    out=Image.new("RGB",(W,W),(0,0,0)); out.paste(im,(0,0),m)
    ImageDraw.Draw(out).ellipse((0,0,W-1,W-1),outline=(60,60,60),width=2); return out
def statusbar(d):
    d.text((W//2,52),"12:24",font=f(22),fill=TXT,anchor="mm")
    # wifi arcs (left) and battery (right), inset to fit the circle
    x,y=150,58
    for r in (6,11,16): d.arc((x-r,y-r,x+r,y+r),225,315,fill=TXT,width=3)
    d.rectangle((292,44,318,58),outline=TXT,width=2); d.rectangle((319,48,322,54),fill=TXT); d.rectangle((295,47,310,55),fill=OK)
def icon(im,name,xy,label,d):
    ic=Image.open(f"pixel-v021/icon-{name}-g28.png").convert("RGBA").resize((112,112),Image.NEAREST)
    im.paste(ic,xy,ic); d.text((xy[0]+56,xy[1]+128),label,font=f(20),fill=TXT,anchor="mm")
def title(d,t,back):
    d.text((W//2,34+14),t,font=f(26),fill=TXT,anchor="mm")
    if back: d.text((W//2-128,48),"<",font=f(28,DJ),fill=ACC,anchor="mm")
def home():
    im,d=base(); statusbar(d)
    icon(im,"asistente",(103,160),"Asistente",d); icon(im,"ajustes",(251,160),"Ajustes",d)
    d.ellipse((W//2-14,412,W//2-6,420),fill=TXT); d.ellipse((W//2+6,412,W//2+14,420),fill=(71,85,105))
    d.text((W//2,445),"desliza arriba = Home",font=f(13),fill=DIM,anchor="mm")
    return mask(im)
def rows(d,items,y0,h=56,w=300):
    x0=(W-w)//2
    for i,(a,b,c) in enumerate(items):
        y=y0+i*(h+10); d.rounded_rectangle((x0,y,x0+w,y+h),radius=16,fill=ROW)
        d.text((x0+22,y+h//2),a,font=f(22,DJ),fill=ACC,anchor="lm"); d.text((x0+62,y+h//2-(9 if c else 0)),b,font=f(22),fill=TXT,anchor="lm")
        if c: d.text((x0+62,y+h//2+14),c,font=f(14),fill=DIM,anchor="lm")
        d.text((x0+w-22,y+h//2),">",font=f(20,DJ),fill=DIM,anchor="mm")
def ajustes():
    im,d=base(); title(d,"Ajustes",False)
    rows(d,[("\u25c9","Wi-Fi",None),("\u25d0","Pantalla",None),("\u266a","Sonido",None),("\u2630","Acerca de",None)],110)
    return mask(im)
def wifi():
    im,d=base(); title(d,"Wi-Fi",True)
    d.text((150,100),"Wi-Fi",font=f(20),fill=TXT,anchor="lm")
    d.rounded_rectangle((268,86,322,114),radius=14,fill=ACC); d.ellipse((296,89,319,111),fill=TXT)
    d.text((W//2,134),"Conectado a Mi red \u00b7 Buena",font=f(16),fill=OK,anchor="mm")
    x0,w=88,290
    for i,(n,s,c) in enumerate([("Mi red","Guardada",OK),("Red vecina 1","Protegida",DIM),("Red invitados","Abierta",DIM),("Red vecina 2","Protegida",DIM)]):
        y=156+i*56; d.rounded_rectangle((x0,y,x0+w,y+48),radius=14,fill=ROW)
        d.text((x0+18,y+16),n,font=f(18),fill=TXT,anchor="lm"); d.text((x0+18,y+36),s,font=f(13),fill=c,anchor="lm")
        for k in range(3): d.rectangle((x0+w-48+k*10,y+30-k*7,x0+w-42+k*10,y+36),fill=TXT if k< (3-i%3) else (71,85,105))
    for x,t in ((106,"Buscar"),(236,"Guardadas")):
        d.rounded_rectangle((x,388,x+124,388+46),radius=16,fill=ROW); d.text((x+62,411),t,font=f(18),fill=TXT,anchor="mm")
    return mask(im)
outs={"home":home(),"ajustes":ajustes(),"wifi":wifi()}
for k,v in outs.items(): v.save(f"renders-v030/render-030-{k}.png")
sheet=Image.new("RGB",(3*W+80,W+70),(20,20,20)); dd=ImageDraw.Draw(sheet)
for i,(k,v) in enumerate(outs.items()):
    sheet.paste(v,(20+i*(W+20),20)); dd.text((20+i*(W+20)+W//2,W+45),{"home":"Home","ajustes":"Ajustes","wifi":"Ajustes > Wi-Fi"}[k],font=f(22),fill=TXT,anchor="mm")
sheet.save("renders-v030/renders-030-contact-sheet.png"); print("ok")
