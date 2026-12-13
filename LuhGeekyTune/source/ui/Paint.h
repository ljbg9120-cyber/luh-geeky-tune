#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
namespace yt::ui {
using namespace juce;
using R=Rectangle<float>;
using Pt=Point<float>;
inline const Colour ink(0xff090b14),panel(0xff131625),rim(0xff30354c),soft(0xffa5afc9),
    frost(0xfff3f7ff),mint(0xff5bffd3),flame(0xffffbc79),ice(0xffb09aff),tint(0xff16423f);
constexpr float pi=MathConstants<float>::pi;
inline String utf(const char* s){return String::fromUTF8(s);}
inline Font font(float h,int bold=0){
   #if JUCE_MAC
    // Segoe UI, Consolas and Bahnschrift only ship with Windows, and JUCE would fall back
    // to Lucida Grande. Use the closest faces included with every supported macOS:
    // Helvetica Neue for text, Menlo for values and DIN Alternate for the DIN-style labels.
    Font f=bold==2?Font("Menlo",h,Font::plain):bold==3?Font("Arial Black",h,Font::plain)
          :bold==4?Font("DIN Alternate","Bold",h):Font("Helvetica Neue",h,bold==1?Font::bold:Font::plain);
   #else
    Font f(bold==2?"Consolas":bold==3?"Arial Black":bold==4?"Bahnschrift":"Segoe UI",h,bold==1?Font::bold:Font::plain);
   #endif
    if(bold==4)f.setExtraKerningFactor(.06f);
    return f;
}
inline void text(Graphics& g,const String& s,R r,float h=15,Colour c=frost,int bold=0,Justification j=Justification::centredLeft){
    g.setColour(c);g.setFont(font(h,bold));g.drawFittedText(s,r.toNearestInt(),j,1,.84f);
}
inline void mid(Graphics& g,const String& s,R r,float h=15,Colour c=frost,int b=0){text(g,s,r,h,c,b,Justification::centred);}
inline void right(Graphics& g,const String& s,R r,float h=15,Colour c=frost,int b=0){text(g,s,r,h,c,b,Justification::centredRight);}
inline void fill(Graphics& g,R r,Colour c,float rad=6){g.setColour(c);g.fillRoundedRectangle(r,rad);}
inline void line(Graphics& g,float x,float y,float xx,float yy,Colour c=rim,float w=1){
    g.setColour(c);g.drawLine(x,y,xx,yy,w);
}
inline void outline(Graphics& g,R r,Colour c=rim,float rad=6,float w=1){g.setColour(c);g.drawRoundedRectangle(r.reduced(.5f),rad,w);}
inline void gradient(Graphics& g,R r,Colour a,Colour b,float rad=10){
    g.setGradientFill(ColourGradient(a,r.getX(),r.getY(),b,r.getX(),r.getBottom(),false));
    g.fillRoundedRectangle(r,rad);
}
inline void card(Graphics& g,R r){
    gradient(g,r,Colour(0xff1a1e31),Colour(0xff111422),14);
    outline(g,r,rim,14);
    line(g,r.getX()+13,r.getY()+1,r.getRight()-13,r.getY()+1,Colour(0x10ffffff));
}
inline void dot(Graphics& g,float x,float y,float r,Colour c){g.setColour(c);g.fillEllipse(x-r,y-r,2*r,2*r);}
inline void glow(Graphics& g,float x,float y,float radius,Colour c){
    g.setGradientFill(ColourGradient(c,x,y,c.withAlpha(0.f),x+radius,y,true));g.fillEllipse(x-radius,y-radius,2*radius,2*radius);
}
inline void arc(Graphics& g,float x,float y,float r,float start,float end,float w,Colour c) {
    if(end<=start+.0001f)return;
    Path p;p.addCentredArc(x,y,r,r,0,start,end,true);g.setColour(c);g.strokePath(p,PathStrokeType(w,PathStrokeType::curved,PathStrokeType::rounded));
}
inline void chev(Graphics& g,float x,float y,int d,Colour c=soft){
    if(!d){line(g,x-4,y-2,x,y+2,c,1.5f);line(g,x,y+2,x+4,y-2,c,1.5f);}
    else{line(g,x-2*d,y-5,x+3*d,y,c,1.6f);line(g,x+3*d,y,x-2*d,y+5,c,1.6f);}
}
// The visor mark alone, 46 x 38 units from the origin. Also used for the macOS app icon.
inline void mark(Graphics& g){
    glow(g,22,20,34,mint.withAlpha(.14f));
    // Cut-glass visor. Pure vectors, including the little star.
    Path mark;
    mark.startNewSubPath(0,9);mark.lineTo(10,12);mark.lineTo(18,6);mark.lineTo(28,6);
    mark.lineTo(36,12);mark.lineTo(46,9);mark.lineTo(42,26);mark.lineTo(31,38);
    mark.lineTo(15,38);mark.lineTo(4,26);mark.closeSubPath();
    ColourGradient mask(frost,23,5,mint,23,32,false);mask.addColour(.51,mint);mask.addColour(1.,Colour(0xff1abca8));
    g.setGradientFill(mask);g.fillPath(mark);
    Path eyes;eyes.startNewSubPath(6,16);eyes.lineTo(23,20);eyes.lineTo(40,16);eyes.lineTo(37,25);eyes.lineTo(27,28);
    eyes.lineTo(23,24);eyes.lineTo(19,28);eyes.lineTo(9,25);eyes.closeSubPath();
    g.setColour(ink);g.fillPath(eyes);
    for(int j:{0,20})line(g,11+j,23,14+j,19,ice,1.6f);
    Path star;star.addStar({39,5},4,2.f,6.f);g.setColour(frost);g.fillPath(star);
}
inline void logo(Graphics& g,float x,float y){
    Graphics::ScopedSaveState state(g);g.addTransform(AffineTransform::translation(x,y));
    mark(g);
    auto word=[&](String t,float x0,float w,Colour c){
        auto f=font(30,3);f.setExtraKerningFactor(-.066f);
        GlyphArrangement glyphs;glyphs.addLineOfText(f,t,0,0);Path p;glyphs.createPath(p);
        p.applyTransform(AffineTransform::shear(-.19f,0));
        p.applyTransform(p.getTransformToScaleToFit(x0,12,w,21,false));
        g.setColour(c);g.fillPath(p);
    };
    word("LUH GEEKY",55,125,frost);word("TUNE",185,59,mint);
}
inline void dial(Graphics& g,float cx,float cy,float r,float v,float origin,Colour c,float heat){
    auto a=[](float x){return -2.42f+x*4.84f;};
    if(heat>.02f)glow(g,cx,cy,r+16,c.withAlpha(.23f*heat));
    dot(g,cx,cy+2,r+1,ink);
    arc(g,cx,cy,r,-2.42f,2.42f,3.5f,Colour(0xff39415c));
    arc(g,cx,cy,r,a(std::min(origin,v)),a(std::max(origin,v)),3.5f,c);
    g.setGradientFill(ColourGradient(Colour(0xff464e6a),cx,cy-r,Colour(0xff1d2032),cx,cy+r,false));
    g.fillEllipse(cx-r+4,cy-r+4,2*r-8,2*r-8);
    arc(g,cx,cy,r-4,-1.27f,1.27f,.85f,Colour(0x55ffffff));
    dot(g,cx+(r-9)*std::sin(a(v)),cy-(r-9)*std::cos(a(v)),2.15f,frost);
}
}
