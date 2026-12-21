# NovaFile app icon: blue Explorer-style folder with a white spark (original art).
# Writes NovaFile.ico, preview.png and big.png here; copy NovaFile.ico to the
# repo root. Needs Pillow.
from PIL import Image, ImageDraw, ImageFilter
import sys
def lerp(a,b,t): return tuple(int(a[i]+(b[i]-a[i])*t) for i in range(len(a)))
def grad(size, box, c0, c1):
    w,h=size; g=Image.new('RGBA',size,(0,0,0,0)); d=ImageDraw.Draw(g)
    x0,y0,x1,y1=box
    for y in range(int(y0),int(y1)+1):
        t=(y-y0)/max(1,(y1-y0)); d.line([(x0,y),(x1,y)],fill=lerp(c0,c1,t)+(255,))
    return g
def draw(S):
    K=8; W=S*K; u=W/256.0
    img=Image.new('RGBA',(W,W),(0,0,0,0))
    def mask_of(fn):
        m=Image.new('L',(W,W),0); fn(ImageDraw.Draw(m)); return m
    small = S<=24
    # geometry (256 grid)
    L,R=20,236; top_back=50; tab_r=104; tab_h=26; front_top=92; bot=212; rad=16
    # back panel + tab
    def back(d):
        d.rounded_rectangle([L*u,(top_back)*u,R*u,(bot-10)*u],radius=rad*u,fill=255)
        d.rounded_rectangle([L*u,(top_back-tab_h+4)*u,tab_r*u,(top_back+20)*u],radius=12*u,fill=255)
        d.polygon([(tab_r-14)*u,(top_back-tab_h+4)*u, (tab_r+16)*u,top_back*u+1, (tab_r-14)*u,(top_back+10)*u],fill=255)
    bm=mask_of(back)
    bg=grad((W,W),(0,(top_back-tab_h)*u,W,bot*u),(22,86,196),(12,52,140))
    img.paste(bg,(0,0),bm)
    # paper sheet peeking (Explorer feel)
    if not small:
        def paper(d): d.rounded_rectangle([(L+18)*u,(top_back+10)*u,(R-18)*u,(front_top+30)*u],radius=6*u,fill=255)
        pm=mask_of(paper); pl=Image.new('RGBA',(W,W),(236,244,255,255)); img.paste(pl,(0,0),pm)
    # front flap: slightly skewed, lighter gradient
    def front(d):
        d.rounded_rectangle([L*u,front_top*u,R*u,bot*u],radius=rad*u,fill=255)
    fm=mask_of(front)
    fg=grad((W,W),(0,front_top*u,W,bot*u),(74,170,255),(26,110,226))
    img.paste(fg,(0,0),fm)
    # top highlight line on the flap
    def hl(d): d.rounded_rectangle([(L+3)*u,(front_top+2)*u,(R-3)*u,(front_top+9)*u],radius=4*u,fill=255)
    hm=mask_of(hl); img.paste(Image.new('RGBA',(W,W),(160,214,255,255)),(0,0),Image.eval(hm,lambda v:v*110//255))
    # spark (4-point star) - the NovaFile mark
    cx,cy=128,154; r1=40 if not small else 46; r2=r1*0.26
    pts=[]
    import math
    for i in range(8):
        a=math.pi/2*i/2 - math.pi/2; rr=r1 if i%2==0 else r2
        pts.append(((cx+rr*math.cos(a))*u,(cy+rr*math.sin(a))*u))
    def star(d): d.polygon(pts,fill=255)
    sm=mask_of(star)
    glow=sm.filter(ImageFilter.GaussianBlur(10*u)); img.paste(Image.new('RGBA',(W,W),(200,235,255,255)),(0,0),Image.eval(glow,lambda v:v*120//255))
    img.paste(Image.new('RGBA',(W,W),(255,255,255,255)),(0,0),sm)
    return img.resize((S,S),Image.LANCZOS)
sizes=[16,20,24,32,40,48,64,96,128,256]
ims=[draw(s) for s in sizes]
ims[-1].save('NovaFile.ico',sizes=[(s,s) for s in sizes],append_images=ims[:-1])
# preview: sizes on light and dark, plus taskbar mock
pv=Image.new('RGBA',(900,360),(243,243,243,255)); d=ImageDraw.Draw(pv)
d.rectangle([0,180,900,360],fill=(32,32,32,255))
x=20
for s,im in zip(sizes,ims):
    if s in (16,24,32,48,64,128,256):
        sc=im if s<=128 else im.resize((150,150),Image.LANCZOS)
        pv.paste(sc,(x,90-sc.height//2),sc); pv.paste(sc,(x,270-sc.height//2),sc); x+=sc.width+24
pv.save('preview.png')
big=Image.new('RGBA',(512,512),(255,255,255,255)); big.paste(draw(256).resize((512,512),Image.LANCZOS),(0,0),draw(256).resize((512,512),Image.LANCZOS)); big.save('big.png')
