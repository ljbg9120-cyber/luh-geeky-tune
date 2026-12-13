#include "Editor.h"
namespace yt::ui {
namespace {
String note(int midi){return String(dsp::noteName(midi))+String(midi/12-1);}
void trace(Graphics& g,const std::deque<dsp::PitchSnapshot>& points,double time,float centre,R r,bool tuned){
    Graphics::ScopedSaveState clip(g);g.reduceClipRegion(r.toNearestInt());
    Path path;
    float lastX=-1e6f; bool pen=false;
    Pt tip;
    for(auto& p:points){
        float x=r.getRight()-9.f+float(p.time-time)*(r.getWidth()/3.f);
        if(x<r.getX()-6||x>r.getRight()+1)continue;
        if(!p.voiced){pen=false;continue;}
        float y=r.getCentreY()+(centre-(tuned?p.midiOut:p.midiIn))*11.f;
        if(!pen||x>lastX+6){path.startNewSubPath(x,y);pen=true;}
        else path.lineTo(x,y);
        tip={x,y};lastX=x;
    }
    if(tuned){
        for(float sz:{12.f,6.f}){
            g.setColour(mint.withAlpha(sz==12?.055f:.17f));
            g.strokePath(path,PathStrokeType(sz,PathStrokeType::curved,PathStrokeType::rounded));
        }
    }
    g.setColour(tuned?mint:ice.withAlpha(.91f));g.strokePath(path,PathStrokeType(tuned?2.5f:1.8f,PathStrokeType::curved,PathStrokeType::rounded));
    if(tuned&&pen){glow(g,tip.x,tip.y,12,mint);dot(g,tip.x,tip.y,3,frost);}
}
}
void Editor::chart(Graphics& g){
    card(g,{280,87,496,295});
    const bool bypass=p[id::bypass]>.5f;
    const bool active=last.voiced&&!bypass;
    int target=roundToInt(last.midiOut);
    int shift=roundToInt(100*(last.midiOut-last.midiIn));
    dot(g,302,108,3.6f,active?mint:soft);
    text(g,bypass?"BYPASS":active?"TRACKING":"PITCH",{314,96,132,24},14,frost,4);
    text(g,active?note(target):"--",{297,116,93,53},41,frost,3);
    text(g,active?String(shift>0?"+":"")+String(shift)+" ct":bypass?"Original":"Sing to begin",{394,126,143,34},17,mint,2);
    for(int i=0;i<2;++i){
        float x=602.f+79*i;
        line(g,x,109,x+14,109,i?mint:ice,2.6f);
        text(g,i?"Tuned":"Input",{x+20,96,54,26},14,soft,1);
    }
    button(g,{472,94,102,30},id::tuneOnly,"Tune only",p[id::tuneOnly]!=0);
    right(g,active?String(dsp::midiToHz(last.midiIn,p[id::a4]),1)+" Hz in":"",{568,128,189,30},16,ice,2);
    R graph(293,168,470,141);
    gradient(g,graph,Colour(0xff090d19),Colour(0xff101628),8);
    int mask=getMask();
    float middle=float(roundToInt(centre));
    auto lanes=graph.withTrimmedLeft(37);
    {
        Graphics::ScopedSaveState state(g);g.reduceClipRegion(graph.reduced(1).toNearestInt());
        for(int i=-6;i<=6;++i){
            int m=int(middle)+i;
            float y=graph.getCentreY()-i*11;
            bool enabled=dsp::maskHas((dsp::NoteMask)mask,m);
            if(enabled)fill(g,{lanes.getX(),y-5.5f,lanes.getWidth(),11},Colour(0x0a8dacff),0);
            if(active&&target==m)fill(g,{lanes.getX(),y-5.5f,lanes.getWidth(),11},mint.withAlpha(.08f+.05f*pulse),0);
            if(i%2==0)mid(g,note(m),{graph.getX()+1,y-7,34,14},12.5f,enabled?soft:Colour(0xff687391),2);
            line(g,lanes.getX(),y+5.5f,lanes.getRight(),y+5.5f,Colour(0x10ffffff),.7f);
        }
        for(int i=0;i<13;++i){
            float x=lanes.getX()+i*lanes.getWidth()/12;
            line(g,x,graph.getY(),x,graph.getBottom(),Colour(i%4?0x0fffffff:0x22ffffff),.8f);
        }
        trace(g,trail,display.time,middle,lanes,false);
        if(!bypass)trace(g,trail,display.time,middle,lanes,true);
    }
    outline(g,graph,rim,8);
    for(int i=0;i<12;++i){
        float x=293.f+i*39.5f;
        R key(x,320,35.5f,47);
        hot(key,Note+i,p[id::bell]?"Preview this pitch. Set Audition to Edit to change scale notes.":"Click to toggle this note. Editing switches to manual key.");
        bool enabled=mask&(1<<i);
        float heatIn=keysIn[i],heatOut=bypass?0.f:keysOut[i];
        fill(g,key,(enabled?Colour(0xff204244):Colour(0xff191d2d)).interpolatedWith(mint,.84f*heatOut+.15f*heat[Note+i]),6);
        outline(g,key,(enabled?Colour(0xff366c69):rim).interpolatedWith(frost,.62f*heat[Note+i]),6);
        if(heatIn>.02f)line(g,x+7,322,x+28,322,ice.withAlpha(heatIn),2.3f);
        auto c=heatOut>.55f?ink:enabled?mint:soft;
        if(enabled)dot(g,x+17.75f,359,1.8f,c);
        mid(g,dsp::noteName(i),key.translated(0,-2),16,c,1);
    }
}
void Editor::core(Graphics& g){
    card(g,{22,87,246,295});
    constexpr float x=145,y=186;
    hot({30,91,230,183},id::speedMs);
    float v=smooth[id::speedMs];
    auto a=[](float q){return -2.38f+4.76f*q;};
    float ang=a(v);
    glow(g,x,y,116,mint.withAlpha(.09f+heat[id::speedMs]*.09f));
    for(int j=0;j<=60;++j){
        float q=j/60.f,t=a(q),u=std::sin(t),w=-std::cos(t),l=j%5?87.f:92.f;
        line(g,x+u*83,y+w*83,x+u*l,y+w*l,q<=v?mint:Colour(0xff505b77),j%5?1:1.7f);
    }
    dot(g,x,y+4,78,ink);
    arc(g,x,y,76,a(0),a(1),6,Colour(0xff353c56));
    arc(g,x,y,76,a(0),ang,12,mint.withAlpha(.14f));
    arc(g,x,y,76,a(0),ang,5.5f,mint);
    dot(g,x+76*std::sin(ang),y-76*std::cos(ang),4,frost);
    ColourGradient glass(Colour(0xff425271),x-12,y-78,Colour(0xff101322),x+30,y+62,true);
    glass.addColour(.5,Colour(0xff242c41));glass.addColour(.8,Colour(0xff151a2a));
    g.setGradientFill(glass);g.fillEllipse(x-67,y-67,134,134);
    arc(g,x,y,67,-pi,pi,1.6f,Colour(0xff343d56));
    arc(g,x,y,66,-1.4f,.9f,.9f,Colour(0x66bfe7ff));
    mid(g,"RETUNE",{x-55,y-47,110,24},14,mint,4);
    mid(g,String(p[id::speedMs],1),{x-58,y-26,116,55},42,frost,3);
    mid(g,"ms",{x-38,y+24,76,24},17,soft,2);
    mid(g,"FAST",{44,250,49,20},11.7f,soft,4);mid(g,"SLOW",{196,250,49,20},11.7f,soft,4);
    float applied=last.voiced?last.speedMs:std::max(0.f,p[id::speedMs]);
    if(last.voiced)mid(g,String(applied,1)+" ms",{94,249,102,22},13.5f,mint,2);
    int ids[]={id::amount,id::sustain,id::grip};
    for(int i=0;i<3;i++){
        int k=ids[i];float y0=293.f+i*32;
        R r(34,y0-15,222,30);hot(r,k);
        auto c=i==0?mint:i==1?ice:Colour(0xff76baff);
        text(g,spec(k).name,{39,y0-14,75,28},16,frost,1);
        right(g,spec(k).text(p[k]),{205,y0-14,47,28},15,c,2);
        float l=116,r0=200,b=i==1?158:l,t=l+(r0-l)*smooth[k];
        line(g,l,y0,r0,y0,rim,4);line(g,b,y0,t,y0,c,3);
        dot(g,t,y0,4.f+heat[k]*1.5f,c);
    }
}
}
