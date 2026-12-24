# Desenha os icones de botao e o ponteiro no estilo do jogo (ouro velho, ferro escuro). Uso: python icones.py PASTA
import sys, math
from PIL import Image, ImageDraw, ImageFont, ImageFilter, ImageChops
O=sys.argv[1]+'/'; S=512
def grad(sz,top,bot):
    g=Image.new('RGB',(1,sz)); [g.putpixel((0,y),tuple(int(a+(b-a)*y/sz) for a,b in zip(top,bot))) for y in range(sz)]; return g.resize((sz,sz))
def ell(r,c=S/2):
    m=Image.new('L',(S,S),0); ImageDraw.Draw(m).ellipse([c-r,c-r,c+r,c+r],fill=255); return m
def disc():
    im=Image.new('RGBA',(S,S),(0,0,0,0)); im.paste((20,12,8),(0,0),ell(254))
    im.paste(grad(S,(246,214,138),(112,72,26)),(0,0),ell(244)); im.paste(grad(S,(92,58,22),(206,164,84)),(0,0),ell(212))
    d=ImageDraw.Draw(im)
    for i in range(24):                                   # beaded rim
        a=i*math.pi/12; x,y=S/2+228*math.cos(a),S/2+228*math.sin(a); d.ellipse([x-8,y-8,x+8,y+8],fill=(255,236,176)); d.ellipse([x-5,y-3,x+8,y+8],fill=(150,102,44))
    im.paste(grad(S,(58,30,26),(18,9,10)),(0,0),ell(200)); return im
def put(im,mask,col):
    sh=ImageChops.offset(mask,0,9).filter(ImageFilter.GaussianBlur(5)); im.paste((8,3,3),(0,0),sh)
    hi=tuple(min(255,int(v*1.22)) for v in col); lo=tuple(int(v*.68) for v in col); im.paste(grad(S,hi,lo),(0,0),mask); return im
def letter(ch):
    m=Image.new('L',(S,S),0); f=ImageFont.truetype('C:/Windows/Fonts/palab.ttf',290); b=ImageDraw.Draw(m).textbbox((0,0),ch,font=f)
    ImageDraw.Draw(m).text((S/2-(b[0]+b[2])/2,S/2-(b[1]+b[3])/2),ch,font=f,fill=255); return m
def shape(k):
    m=Image.new('L',(S,S),0); d=ImageDraw.Draw(m); w=36; c=S/2
    if k=='x':
        for s in(1,-1): d.line([c-88,c-88*s,c+88,c+88*s],fill=255,width=w)
        for x in(-88,88):
            for y in(-88,88): d.ellipse([c+x-w/2,c+y-w/2,c+x+w/2,c+y+w/2],fill=255)
    if k=='o': d.ellipse([c-112,c-112,c+112,c+112],outline=255,width=w)
    if k=='q': d.rounded_rectangle([c-98,c-98,c+98,c+98],12,outline=255,width=w)
    if k=='t':
        p=[(c,c-124),(c+118,c+80),(c-118,c+80)]; d.line(p+[p[0],p[1]],fill=255,width=w,joint='curve')
        for x,y in p: d.ellipse([x-w/2,y-w/2,x+w/2,y+w/2],fill=255)
    return m
IV=(236,220,182)
D={'ps_a':(shape('x'),(136,170,206)),'ps_b':(shape('o'),(206,96,92)),'ps_x':(shape('q'),(196,140,178)),'ps_y':(shape('t'),(122,184,148)),
 'xbox_a':(letter('A'),(140,184,96)),'xbox_b':(letter('B'),(210,86,66)),'xbox_x':(letter('X'),(116,158,206)),'xbox_y':(letter('Y'),(226,184,80)),
 'switch_a':(letter('B'),IV),'switch_b':(letter('A'),IV),'switch_x':(letter('Y'),IV),'switch_y':(letter('X'),IV)}
for n,(m,c) in D.items(): put(disc(),m,c).resize((128,128),Image.LANCZOS).save(O+n+'.png')
# ponteiro: uma adaga apontando para cima e para a esquerda, com a ponta em (0,0)
W=1600; im=Image.new('RGBA',(W,W),(0,0,0,0)); d=ImageDraw.Draw(im); q=math.sqrt(.5)
def P(a,b): return (30+(a*q-b*q),30+(a*q+b*q))           # a ao longo da lamina, b para o lado
def poly(pts,fill,out=22): p=[P(*v) for v in pts]; d.line(p+[p[0],p[1]],fill=(16,8,8),width=out*2,joint='curve'); return p,fill
parts=[([(0,0),(250,-120),(1080,-95),(1080,95),(250,120)],None),([(1060,-330),(1130,-300),(1130,300),(1060,330),(1020,250),(1040,0),(1020,-250)],None),([(1120,-62),(1560,-52),(1560,52),(1120,62)],None),([(1540,-100),(1700,-100),(1770,0),(1700,100),(1540,100)],None)]
for pts,_ in parts: poly(pts,None)
def F(pts,c): d.polygon([P(*v) for v in pts],fill=c)
F([(0,0),(250,-120),(1080,-95),(1080,0)],(248,240,220)); F([(0,0),(250,120),(1080,95),(1080,0)],(150,146,150)); F([(200,-10),(1080,-14),(1080,14),(200,10)],(96,88,92))
F([(1060,-330),(1130,-300),(1130,0),(1040,0),(1020,-250)],(255,222,140)); F([(1060,330),(1130,300),(1130,0),(1040,0),(1020,250)],(176,122,48))
F([(1130,-62),(1560,-52),(1560,0),(1130,0)],(150,34,30)); F([(1130,62),(1560,52),(1560,0),(1130,0)],(84,14,16))
F([(1540,-100),(1700,-100),(1770,0),(1540,0)],(255,222,140)); F([(1540,100),(1700,100),(1770,0),(1540,0)],(176,122,48))
im=im.crop((0,0,1360,1360)); im.resize((48,48),Image.LANCZOS).save(O+'cursor.png')
names=sorted(D); V=Image.new('RGB',(13*130,130),(70,55,40))
for i,n in enumerate(names): x=Image.open(O+n+'.png'); V.paste(x,(i*130,0),x)
x=im.resize((128,128),Image.LANCZOS); V.paste(x,(12*130,0),x)
if len(sys.argv)>2: V.save(sys.argv[2])
