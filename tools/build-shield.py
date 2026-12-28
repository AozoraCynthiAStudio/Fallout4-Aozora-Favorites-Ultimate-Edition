"""Build the Test15 shield as 13 classic Flash font outlines."""
from math import sin, cos, pi
from pathlib import Path
from shapely.geometry import Polygon, LineString
from shapely.geometry.polygon import orient
from shapely.ops import unary_union
from fontTools.fontBuilder import FontBuilder
from fontTools.pens.ttGlyphPen import TTGlyphPen

dest = Path(__file__).resolve().parents[1]/'src/as3/aozora/favorites/AozoraShield.ttf'
outline = Polygon([(1,-7),(4,-10),(16,-10),(19,-7),(19,4),(15,8),(10,11),(5,8),(1,4)])
rim = outline.boundary.buffer(.8, join_style=2)
bars = [(7,-6,13,-6),(13,-6,13,-1),(13,-1,13,4),(7,4,13,4),
        (7,-1,7,4),(7,-6,7,-1),(7,-1,13,-1)]
glyphs = {'.notdef':TTGlyphPen(None).glyph()}
metrics = {'.notdef':(900,0)}
cmap = {}
for char,bits in zip('1234567890-=*',[6,91,79,102,109,125,7,127,111,63,64,0,0]):
    strokes = [bar for i,bar in enumerate(bars) if bits & (1<<i)]
    if char=='1': strokes=[(7.5,-4,10.4,-6),(10.4,-6,10.4,4),(7.6,4,13,4)]
    if char=='=': strokes=[(7,-3,13,-3),(7,1,13,1)]
    inner = [LineString([(a,b),(c,d)]).buffer(.95,cap_style=3) for a,b,c,d in strokes]
    if char=='*':
        inner=[Polygon([(10+r*sin(i*pi/5),-.45-r*cos(i*pi/5)) for i,r in enumerate([6.55,2.95]*5)])]
    pen=TTGlyphPen(None)
    for part in unary_union([rim]+inner).geoms:
        p=orient(part,1)
        for ring in [p.exterior,*p.interiors]:
            pts=[(round(40+x*41),round(355-y*41)) for x,y in ring.coords[:-1]]
            pen.moveTo(pts[0])
            for pt in pts[1:]: pen.lineTo(pt)
            pen.closePath()
    key='uni%04X'%ord(char)
    cmap[ord(char)]=key
    glyphs[key]=pen.glyph()
    metrics[key]=(900,48)
fb=FontBuilder(1000,isTTF=True)
fb.setupGlyphOrder(list(glyphs))
fb.setupCharacterMap(cmap)
fb.setupGlyf(glyphs)
fb.setupHorizontalMetrics(metrics)
fb.setupHorizontalHeader(ascent=820,descent=-180)
fb.setupNameTable(dict(familyName='AozoraShield',styleName='Regular',fullName='AozoraShield',psName='AozoraShield'))
fb.setupOS2(sTypoAscender=820,sTypoDescender=-180,usWinAscent=820,usWinDescent=180,fsType=0)
fb.setupPost()
fb.setupMaxp()
fb.save(dest)
