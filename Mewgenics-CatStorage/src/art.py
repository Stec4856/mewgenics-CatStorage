from PIL import Image,ImageDraw
from math import sin,cos,pi
S=5
ink='#151515'; milk='#e1dcd0'; blue='#bcb9b0'; shade='#756f65'; shine='#ffffff'; pink='#bbbbbb'
def line(p,c=ink,w=3):d.line([(round(x*S),round(y*S)) for x,y in p],c,round(w*S),joint='curve')
def poly(p,c,w=3):
 d.polygon([(x*S,y*S)for x,y in p],c)
 if w:line(p+[p[0]],ink,w)
def oval(x,y,r,h,c,b=0):d.ellipse(tuple(int(t*S)for t in(x-r,y-h,x+r,y+h)),c,ink,int(b*S))
def cat(x,y,k):
 def pts(p):return [(x+k*a,y+k*b)for a,b in p]
 def el(a,b,r,h,c,w=0):oval(x+k*a,y+k*b,k*r,k*h,c,k*w)
 poly(pts([(-25,-6),(-27,-27),(-24,-28),(-11,-17),(-4,-18),(9,-17),(22,-29),(25,-28),(25,-8),(29,1),(28,10),(21,17),(8,21),(-8,20),(-21,17),(-28,9),(-29,1)]),milk,5.4*k)
 for s in [-1,1]:
  poly(pts([(s*21,-20),(s*21,-10),(s*15,-14)]),pink,0)
  el(s*12,0,9,10,milk,3.5);el(s*10,-1,4,6,ink);el(s*11,-3,1.3,1.5,shine)
  for j in range(2):line(pts([(s*21,6+j*4),(s*(34-j*2),3+j*10)]),ink,k*3.2)
 for a in [-6,0,6]:line(pts([(a,-16),(a+1,-11+(a==0)*2)]),ink,2*k)
 poly(pts([(-4,6),(4,6),(0,10)]),pink,k*1.5);line(pts([(-6,13),(-3,14),(0,11),(3,14),(6,13)]),ink,1.8*k)
def snow(x,y,r):
 for j in range(6):
  t=j*pi/3+.25
  def p(a,b):return(x+r*(a*cos(t)-b*sin(t)),y+r*(a*sin(t)+b*cos(t)))
  line([p(0,0),p(1,0)],ink,2.6);line([p(.83,-.24),p(.58,0),p(.83,.24)],ink,2)
items=[]
for ice in (0,1):
 im=Image.new('RGBA',(S*100,)*2);d=ImageDraw.Draw(im)
 if ice:
  # Small stamp: ink silhouette, two paws, two dot eyes, one ice edge.
  poly([(5,19),(17,9),(77,5),(93,15),(96,76),(83,93),(9,90)],shade,6)
  poly([(5,19),(17,9),(77,5),(93,15),(79,21)],milk,4)
  poly([(5,19),(37,20),(79,18),(83,93),(43,90),(9,90)],blue,6)
  line([(79,19),(92,14)],ink,5)
  oval(43,67,20,16,milk,6)
  line([(58,78),(68,76),(70,64)],ink,7)
  for x in [35,49]:oval(x,77,7,8,milk,4)
  poly([(20,48),(17,29),(35,39),(49,38),(64,26),(65,47),(69,55),(62,64),(45,68),(29,66),(18,59)],milk,5.5)
  oval(32,51,3.8,5,ink);oval(53,49,4,5.5,ink)
  line([(38,57),(42,60),(46,56)],ink,3.8)
  line([(13,40),(12,26),(24,26)],shine,4)
 else:
  # A leaning enamel fridge, chipped paint and a lopsided magnet.
  for x in (23,69):poly([(x,86),(x+8,86),(x+7,96),(x+1,95)],ink,2)
  poly([(15,18),(24,9),(65,4),(76,6),(84,14),(89,76),(85,85),(73,91),(19,92)],shade,5)
  poly([(13,22),(15,14),(22,10),(59,7),(68,8),(74,14),(77,43),(78,68),(80,84),(76,90),(60,91),(43,90),(23,93),(17,90),(15,58)],milk,5.8)
  line([(15,37),(28,38),(58,35),(76,35),(84,30)],ink,4.6)
  line([(21,18),(31,15),(45,14)],shade,1.5)
  for y in (21,45):
   line([(23,y),(22,y+7),(24,y+11)],ink,5);line([(23,y+1),(23,y+6)],milk,1.2)
  for y in (57,64,71,78):line([(80,y+3),(85,y-3)],ink,1.6)
  line([(64,84),(70,83),(73,80)],shade,1.5)
  snow(45,60,19)
  poly([(42,63),(40,52),(51,58),(59,57),(68,47),(68,63),(71,69),(68,76),(60,80),(50,80),(42,77),(39,70)],milk,5.2)
  oval(49,68,2.5,3.8,ink);oval(61,66,2.1,3.4,ink)
  line([(53,72),(56,74),(58,71)],ink,2.3)
 items.append(im.resize((112,112),Image.Resampling.LANCZOS))
# Cardboard side tab drawn separately from the springing button.
import random
rng=random.Random(31)
for board in (True,False):
 im=Image.new('RGBA',(S*100,)*2);d=ImageDraw.Draw(im)
 if board:
  poly([(-4,9),(85,8),(94,16),(95,38),(92,42),(96,52),(96,85),(89,94),(61,96),(43,94),(-4,96)],'#777777',3)
  for x in range(1,89,5):line([(x,89),(x+2,95)],ink,1.2)
  poly([(-4,6),(22,5),(47,7),(62,5),(86,6),(92,12),(93,36),(90,41),(94,45),(92,80),(87,89),(46,90),(28,88),(-4,90)],'#afa38d',3)
  line([(0,11),(27,10),(50,12),(81,10)],milk,1.4)
  line([(4,81),(17,80),(27,83),(81,82)],'#929292',1.3)
  for i in range(155):
   x=rng.randint(0,86);y=rng.randint(12,85);line([(x,y),(x+rng.random()*3,y-.6)],rng.choice(['#8c8270','#c7baa1','#a69a80']),.6)
  for y in [24,70]:
   line([(6,y),(14,y-2)],ink,3);line([(6,y-1),(13,y-3)],milk,1)
 else:
  poly([(7,19),(14,8),(47,6),(82,8),(92,16),(95,47),(93,83),(85,94),(29,96),(11,92),(5,79)],ink,3)
  poly([(5,19),(9,11),(17,6),(51,4),(81,6),(89,11),(93,23),(91,74),(88,84),(81,89),(30,91),(14,88),(7,82),(4,71)],'#d5cbb5',4)
  line([(10,62),(12,75),(17,81),(32,84)],'#ababab',2)
 items.append(im.resize((112,112),Image.Resampling.LANCZOS))
out=Image.new('RGB',(304,144),'#cccccc')
with open('cryo_pixels.h','w')as f:
 f.write('static const unsigned int art_pixels[4][112*112]={\n')
 for i,a in enumerate(items):
  f.write('{\n')
  for y in range(112):
   for x in range(112):
    r,g,b,t=a.getpixel((x,y));f.write('0x%08x,'%((t<<24)|(r*t//255<<16)|(g*t//255<<8)|b*t//255))
   f.write('\n')
  f.write('},\n')
 f.write('};\n')
for i in range(2):
 x=i*158
 if not i:out.paste(items[2].resize((160,136)),(0,3),items[2].resize((160,136)))
 out.paste(items[3],(x+28,14),items[3]);a=items[i].resize((86,86));out.paste(a,(x+41,25),a)
out.save('icons.png')
