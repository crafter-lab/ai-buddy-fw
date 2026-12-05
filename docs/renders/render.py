from PIL import Image, ImageDraw, ImageFont
F="/usr/share/fonts/truetype/sand-box/google/Montserrat/Montserrat-VariableFont_wght.ttf"
def font(sz):
    f=ImageFont.truetype(F,sz)
    try: f.set_variation_by_name("Medium")
    except Exception: pass
    return f
ICONS={
"asistente":("#1E6FD9",{"W":"#FFFFFF","D":"#0B2A55","Y":"#FFD23F"},["................","................","...WWWWWWWWWW...","..WWWWWWWWWWWW..","..WWDDWWWWDDWW..","..WWDDWWWWDDWW..","..WWWWWWWWWWWW..","..WWWDWWWWDWWW..","..WWWWDDDDWWWW..","...WWWWWWWWWW...",".....WWW........","....WWW.....Y...","...WW......YYY..",".............Y..","................","................"]),
"grokbot":("#111827",{"G":"#9CA3AF","L":"#E5E7EB","C":"#22D3EE","R":"#F43F5E"},["................",".......RR.......",".......GG.......",".......GG.......","...LLLLLLLLLL...","..LLLLLLLLLLLL..","..LL.CC..CC.LL..","..LL.CC..CC.LL..","..LLLLLLLLLLLL..","..LLL.GGGG.LLL..","..LLLLLLLLLLLL..","...LLLLLLLLLL...",".....GG..GG.....","....GGGG.GGGG...","................","................"]),
"musa":("#7C3AED",{"P":"#F5D0A9","B":"#5B3A1E","R":"#EF4444","Y":"#FACC15","G":"#22C55E","U":"#3B82F6"},["................","................","....PPPPPPP.....","...PPPPPPPPPP...","..PPRRPPPYYPPP..","..PPRRPPPYYPPP..","..PPPPPPPPPPPP..","..PPGGPP..PPPP..","..PPGGPP..PPPP..","..PPPPPPPPUUPP..","...PPPPPPPUUP...","....PPPPPPPP....","..........BB....","...........BB...","............BB..","................"]),
"levy":("#0F766E",{"W":"#F0FDFA","K":"#134E4A","P":"#FDA4AF"},["................","................",".....WWWWWW.....","....WWWWWWWW....","...WWWWWWWWWW...","...WWKKWWKKWW...","...WWKKWWKKWW...","...WPWWWWWWPW...","...WWWWKKWWWW...","...WWWWWWWWWW...","...WWWWWWWWWW...","...WWWWWWWWWW...","...WW.WW.WW.W...","...W..W..W..W...","................","................"]),
}
def icon(name,size=112):
    bg,pal,px=ICONS[name]; k=7; im=Image.new("RGBA",(112,112),(0,0,0,0)); d=ImageDraw.Draw(im)
    d.rounded_rectangle([0,0,111,111],24,fill=bg)
    m=Image.new("L",(112,112),0); ImageDraw.Draw(m).rounded_rectangle([0,0,111,111],24,fill=255)
    for y,row in enumerate(px):
        for x,c in enumerate(row):
            if c in pal: d.rectangle([x*k,y*k,x*k+k-1,y*k+k-1],fill=pal[c])
    im.putalpha(m)
    return im.resize((size,size),Image.NEAREST)
W=466; C=233
def screen():
    im=Image.new("RGB",(W,W),"black"); return im,ImageDraw.Draw(im)
def finish(im,path):
    mask=Image.new("L",(W,W),0); ImageDraw.Draw(mask).ellipse([0,0,W-1,W-1],fill=255)
    out=Image.new("RGB",(W,W),"#2a2a2a"); out.paste(im,(0,0),mask); out.save(path)
def ctext(d,y,t,sz,fill,dx=0):
    f=font(sz); w=d.textlength(t,font=f); d.text((C+dx-w/2,C+y),t,font=f,fill=fill,anchor="lm" if False else None)
def ctext_mid(d,y,t,sz,fill,dx=0):
    f=font(sz); d.text((C+dx,C+y),t,font=f,fill=fill,anchor="mm"); return d.textlength(t,font=f)
# home (approximation of Brookesia launcher grid)
im,d=screen()
names=[("asistente","Asistente"),("grokbot","Grok Bot"),("musa","Meta Muse"),("levy","Levy")]
pos=[(-70,-80),(70,-80),(-70,60),(70,60)]
for (n,l),(dx,dy) in zip(names,pos):
    ic=icon(n,100); im.paste(ic,(C+dx-50,C+dy-60),ic); ctext_mid(d,dy+55,l,16,"white",dx)
finish(im,"render-home-approx.png")
# asistente
im,d=screen(); ic=icon("asistente",112); im.paste(ic,(C-56,C-70-56),ic)
ctext_mid(d,20,"Asistente",30,"white"); ctext_mid(d,70,"Abriendo el asistente...",18,"#9CA3AF"); finish(im,"render-asistente.png")
# agents
for n,name,acc,role,st,col in [("grokbot","Grok Bot","#22D3EE","Agente general","En espera","#22C55E"),("musa","Meta Muse","#A78BFA","Agente de diseno","Pensando...","#FACC15"),("levy","Levy","#2DD4BF","Agente companero","Hablando","#38BDF8")]:
    im,d=screen(); d.ellipse([C-98,C-62-98,C+98,C-62+98],outline=acc,width=4)
    ic=icon(n,154); im.paste(ic,(C-77,C-62-77),ic)
    ctext_mid(d,62,name,30,"white"); ctext_mid(d,94,role,16,"#9CA3AF")
    w=ctext_mid(d,132,"Estado: "+st,22,col,10); x0=C+10-w/2-8-14; d.ellipse([x0,C+132-7,x0+14,C+132+7],fill=col)
    ctext_mid(d,168,"Toca para cambiar estado",14,"#6B7280"); finish(im,f"render-agente-{n}.png")
# contact sheet
files=["render-home-approx.png","render-asistente.png","render-agente-grokbot.png","render-agente-musa.png","render-agente-levy.png"]
sheet=Image.new("RGB",(W*5+60,W+20),"#1a1a1a")
for i,f in enumerate(files): sheet.paste(Image.open(f),(10+i*(W+10),10))
sheet.save("renders-contact-sheet.png"); print("ok")
