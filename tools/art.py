"""Build-time artwork for the 720p menu. All coordinates are in logical pixels."""
from PIL import Image, ImageDraw, ImageChops, ImageFont
import random

cream = '#f3e7cd'
ink = '#1d1915'
red = '#a02418'


def fretboard(paper):
    # Construct a clipped two-colour concert poster with an angled five-fret neck.
    scale = 3
    img = Image.new('RGB', (472*scale, 222*scale), '#292723')
    d = ImageDraw.Draw(img)
    def poly(points, color):
        d.polygon([(x*scale,y*scale) for x,y in points],fill=color)
    for i in range(-45,70):
        x = i*12
        poly([(310,146),(x,-20),(x+4,-20)],'#35322c')
    for y in range(0,222,5):
        for x in range(y%2*3,472,6):
            if (x+y)%11<7:
                d.ellipse((x*3,y*3,x*3+4,y*3+4),fill='#171716')
    d.ellipse((45,42,270,267),fill=cream)
    import math
    def star(radius, color):
        pts=[]
        for i in range(10):
            angle=math.pi*i/5-1.79
            r = radius if i%2==0 else radius*.44
            pts.append((52+r*math.cos(angle),51+r*math.sin(angle)))
        poly(pts,color)
    star(35,ink)
    star(23,'#bb3822')
    for i in range(3):
        x,y=340+i*27,191-i*5
        poly([(x,y),(x+16,y-31),(x+8,y-29),(x+24,y-52),(x+16,y-35),(x+26,y-37)],cream)
    neck=Image.new('RGBA',(760*scale,120*scale))
    n=ImageDraw.Draw(neck)
    def box(x,y,w,h,color,r=0,stroke=None,sw=1):
        n.rounded_rectangle((x*3,y*3,(x+w)*3,(y+h)*3),radius=r*3,fill=color,outline=stroke,width=sw*3)
    box(0,0,760,119,cream)
    box(0,6,760,107,'#191815')
    box(0,11,760,97,'#825035')
    for y in range(13,108,4):
        box(0,y,760,1,'#553527')
    for x in range(6,760,54):
        box(x,10,5,99,ink)
        box(x,10,2,99,'#ccc2a9')
    for y in range(20,106,16):
        box(0,y,760,3,ink)
        box(0,y,760,1,'#dacfb2')
    for i,color in enumerate(['#45ab68','#dd4334','#efbf39','#5397d1','#ec8033']):
        x=280+45*i
        box(x,27,41,66,'#151513',11,ink,3)
        box(x+3,30,35,59,'#292524',9,color,4)
        box(x+10,37,21,3,'#767068',2)
        box(x+9,81,23,3,color,1)
    layer=neck.rotate(26,expand=True,resample=Image.Resampling.BICUBIC)
    img.paste(layer,((img.width-layer.width)//2,(img.height-layer.height)//2),layer)
    rng=random.Random(123)
    for _ in range(15500):
        x,y=rng.randrange(img.width),rng.randrange(img.height)
        d.line((x,y,x+rng.randrange(4),y),fill=rng.choice([ink,ink,cream]),width=rng.randrange(1,4))
    return ImageChops.multiply(img.resize((472,222),Image.Resampling.LANCZOS),
                              paper.convert('RGB').resize((472,222)))


def masthead(oswald, paper):
    logo=Image.new('RGBA',(560,138))
    d=ImageDraw.Draw(logo)
    for x,sign in [(83,-1),(475,1)]:
        for y,slope in [(36,-.32),(64,0),(92,.32)]:
            points=[(x+sign*u,y+slope*u+v) for u,v in
                    [(0,1),(28,-6),(26,-1),(66,-4),(37,7),(39,2)]]
            d.polygon(points,fill=cream)
    text,font=oswald
    for y,color,width,stroke in [(71,'#372d25',9,'#11100f'),(65,cream,6,'#0e0d0c')]:
        d.text((280,y),text,font=font,fill=color,anchor='mm',stroke_width=width,stroke_fill=stroke)
    rng=random.Random(51)
    for _ in range(1400):
        x,y=rng.randrange(560),rng.randrange(138)
        if logo.getpixel((x,y))[0]>150:
            d.line((x,y,x+rng.randrange(1,4),y),fill=(35,31,24,185))
    return logo.rotate(3,resample=Image.Resampling.BICUBIC)
