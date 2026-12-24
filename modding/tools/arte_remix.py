# Icone e tela de abertura com a arte Castlevania 64 REMIX. Uso (na pasta do jogo): python modding/tools/arte_remix.py
import numpy as np
from PIL import Image, ImageDraw, ImageFilter
A='assets/'; L=Image.open(A+'logo_castlevania.png').convert('RGBA'); R=Image.open(A+'logo_64_remix.png').convert('RGBA')
cena=Image.open(A+'RETRO_CASTLE.bmp').convert('RGB')
def poe(b,im,w,cx,cy,halo=0,cor=(0,0,0)):
    im=im.resize((round(w),round(w*im.height/im.width)),Image.LANCZOS); p=(round(cx-im.width/2),round(cy-im.height/2))
    if halo:
        m=Image.new('L',b.size); m.paste(im.getchannel('A'),p); m=m.filter(ImageFilter.GaussianBlur(halo)).point(lambda v:min(255,int(v*1.5))); b.paste(Image.new('RGBA',b.size,cor+(255,)),(0,0),m)
    b.alpha_composite(im,(max(p[0],0),max(p[1],0)))
# abertura: sai a placa "Remastered" (o fundo e refeito a partir das bordas), entra o 64 REMIX; o selo da Spacefarer fica
a=np.array(cena).astype(float); m=np.zeros(a.shape[:2],bool); m[158:276,1318:1632]=True; m[158:180,1318:1330]=False
y0,y1,x0,x1=140,294,1300,1650; c=a[y0:y1,x0:x1].copy(); k=m[y0:y1,x0:x1]; c[k]=c[~k].mean(0)
for _ in range(6000): v=(np.roll(c,1,0)+np.roll(c,-1,0)+np.roll(c,1,1)+np.roll(c,-1,1))/4; c[k]=v[k]
c[k]+=np.random.default_rng(1).normal(0,1.6,(int(k.sum()),1)); a[y0:y1,x0:x1]=c
t=Image.fromarray(np.clip(a,0,255).astype('u1')).convert('RGBA'); poe(t,R,470,1642,160,14); t.convert('RGB').save(A+'abertura_remix.bmp')
# icone: grande com as duas logos; pequeno so com o 64, para dar para ler
def fundo(n,raio=.16):
    q=n*4; yy,xx=np.mgrid[:q,:q]/q; v=np.exp(-((xx-.5)**2*3+(yy-.42)**2*5)); f=Image.fromarray(np.dstack([10+44*v+34*yy*v,8+16*v*(1-yy),20+70*v*(1-yy)]).astype('u1')).convert('RGBA'); g=Image.new('L',(q,q)); d=ImageDraw.Draw(g); d.rounded_rectangle((0,0,q-1,q-1),q*raio,fill=255); f.putalpha(g)
    ImageDraw.Draw(f).rounded_rectangle((q*.012,q*.012,q*.988,q*.988),q*raio,outline=(196,152,78,255),width=max(4,q//(60 if n>48 else 30))); return f
def icone(n):
    f=fundo(n); q=f.width
    if n>=96: poe(f,R,q*.90,q*.5,q*.67,q/40); poe(f,L,q*.93,q*.5,q*.235,q/40)
    elif n>=40: poe(f,R,q*.96,q*.5,q*.5,q/40)
    else: poe(f,R.crop((440,0,975,470)),q*.90,q*.5,q*.5,q/30)
    return f.resize((n,n),Image.LANCZOS)
T=[256,128,96,72,64,48,32,24,16]; I=[icone(n) for n in T]; I[0].save(A+'castlevania64_remix.ico',sizes=[(n,n) for n in T],append_images=I[1:])
if __name__=='__main__':
    import sys
    if len(sys.argv)>1:
        s=Image.new('RGB',(1500,1130),(225,225,225)); s.paste(t.convert('RGB').resize((1500,844)),(0,0)); x=5
        for i in I: s.paste(i,(x,858),i); x+=i.width+14
        s.save(sys.argv[1])
