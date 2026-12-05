from PIL import Image, ImageDraw, ImageFont
F="/usr/share/fonts/truetype/sand-box/google/Montserrat/Montserrat-VariableFont_wght.ttf"
def font(s):
    f=ImageFont.truetype(F,s)
    try: f.set_variation_by_name("Medium")
    except Exception: pass
    return f
W=466; C=233; P="assets-v2/png/"
def screen(): im=Image.new("RGBA",(W,W),(0,0,0,255)); return im,ImageDraw.Draw(im)
def finish(im,p):
    m=Image.new("L",(W,W),0); ImageDraw.Draw(m).ellipse([0,0,W-1,W-1],fill=255)
    o=Image.new("RGB",(W,W),"#2a2a2a"); o.paste(im.convert("RGB"),(0,0),m); o.save(p)
def t(d,y,s,sz,col): d.text((C,C+y),s,font=font(sz),fill=col,anchor="mm")
# home (approximation: 3x3 grid, Brookesia lays it out itself)
im,d=screen()
apps=[("asistente","Asistente"),("pana","Pana"),("grokbot","Grok Bot"),("cue","Cue"),("instinct","Instinct"),("openbot","OpenBot"),("orca","Orca"),("t3code","T3 Code")]
pos=[(-105,-120),(0,-120),(105,-120),(-105,0),(0,0),(105,0),(-52,120),(52,120)]
for (n,l),(dx,dy) in zip(apps,pos):
    ic=Image.open(P+f"icon-{n}.png").resize((80,80),Image.NEAREST); im.alpha_composite(ic,(C+dx-40,C+dy-52)); t(d,dy+42,l,14,"white") if False else d.text((C+dx,C+dy+42),l,font=font(14),fill="white",anchor="mm")
finish(im,"v2-render-home-approx.png")
def agent(n,name,role,acc,state,col,pana_state=None,out=None):
    im,d=screen(); d.ellipse([C-88,C-88-88,C+88,C-88+88],fill="#0B1118",outline=acc,width=4)
    if pana_state: sp=Image.open(P+f"pana-{pana_state}.png"); im.alpha_composite(sp,(C-47,C-88-59))
    else: ic=Image.open(P+f"icon-{n}.png"); im.alpha_composite(ic,(C-56,C-88-56))
    t(d,22,name,30,"white"); t(d,52,role,16,"#9CA3AF"); t(d,84,"· "+state,22,col)
    d.rounded_rectangle([C-85,C+138-27,C+85,C+138+27],27,fill=acc); t(d,138,"Hablar",22,"black")
    t(d,186,"Demo: estados sin conexión",14,"#6B7280"); finish(im,out)
agent("pana","Pana","Compañero · Hermes","#50E4D2","Te escucho","#FF5A78","listening","v2-render-pana.png")
agent("orca","Orca","Orquestador de agentes","#38BDF8","Pensando","#A88BFA",None,"v2-render-orca.png")
agent("instinct","Instinct","Vía WhatsApp · Hermes","#22C55E","¿Me autorizas?","#FFD780",None,"v2-render-instinct.png")
fs=["v2-render-home-approx.png","v2-render-pana.png","v2-render-orca.png","v2-render-instinct.png"]
s=Image.new("RGB",(W*4+50,W+20),"#1a1a1a")
for i,f in enumerate(fs): s.paste(Image.open(f),(10+i*(W+10),10))
s.save("v2-renders-contact-sheet.png"); print("ok")
