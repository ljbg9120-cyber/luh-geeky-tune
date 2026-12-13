#include "Editor.h"
namespace yt::ui {
void Editor::button(Graphics& g,R r,int code,const String& label,bool on,const String& tip,bool arrow){
    hot(r,code,tip);
    auto h=heat[code];
    fill(g,r,(on?tint:Colour(0xff24293d)).interpolatedWith(on?mint:Colour(0xff434550),h*.38f));
    outline(g,r,(on?mint.withAlpha(.58f):Colour(0xff3a405b)).interpolatedWith(soft,h*.54f));
    auto t=r;
    if(arrow){chev(g,t.getRight()-13,t.getCentreY(),0);t.removeFromRight(16);}
    mid(g,label,t.reduced(3,0),14.5f,on?Colour(0xff82ffda):frost,1);
}
void Editor::header(Graphics& g){
    logo(g,18,16);
    line(g,0,75,W,75,rim);
    auto& preset=bank()[proc.getCurrentProgram()];
    const auto u=proc.userName();
    R presetBox(273,12,390,52);
    fill(g,presetBox,Colour(0xff181d30),9);outline(g,presetBox,rim.interpolatedWith(mint,heat[Browse]*.65f),9);
    for(int d:{-1,1}){
        float cx=d<0?294.f:642.f;
        int code=d<0?Prev:Next;hot({cx-20,12,40,52},code,d<0?"Previous factory preset":"Next factory preset");
        chev(g,cx,38,d,soft.interpolatedWith(frost,heat[code]));
    }
    hot({315,12,306,52},Browse,"Browse factory sounds and saved presets.");
    text(g,u.isEmpty()?preset.category.toUpperCase():"MY PRESETS",{324,15,265,19},12,mint,4);
    text(g,u.isEmpty()?preset.name:u,{324,30,261,30},19,frost,1);chev(g,599,39,0);
    if(swipe>.01f){
        const float x=286+360*(1-swipe);
        line(g,x,63,std::min(x+28.f,650.f),63,mint.withAlpha(swipe),1.5f);
    }
    button(g,{675,19,67,38},Save,"Save",false,"Save a copy of the current sound.");
    for(int i=0;i<2;i++){
        float x=761.f+43*i;int code=Undo+i;
        hot({x-6,17,39,42},code,i?"Redo":"Undo");
        auto c=(i?proc.future:proc.past).empty()?Colour(0xff50515a):soft.interpolatedWith(frost,heat[code]);
        int d=i?1:-1;
        float cx=x+13,cy=39;
        arc(g,cx,cy,7.5f,i?2.35f:-1.25f,i?7.53f:3.93f,1.7f,c);
        line(g,cx+7*d,cy-2,cx+7*d,cy-9,c,1.7f);line(g,cx+7*d,cy-2,cx,cy-3,c,1.7f);
    }
    button(g,{850,19,64,38},Compare,"A  /  B",false,"Switch A and B. Both versions keep your edits while this instance is open.");
    line(g,proc.slotB?893:863,50,proc.slotB?902:872,50,mint,2);
    button(g,{923,19,62,38},Reset,"Reset",false,"Return to Geeky Lead. Undo restores your previous settings.");
    auto c=p[id::bypass]?soft:mint;
    hot({1002,14,53,48},Power,"Compare with the original at matched latency.");
    glow(g,1029,38,29,c.withAlpha(.14f+heat[Power]*.14f));
    arc(g,1029,39,12,.57f,2*pi-.57f,2.4f,c);line(g,1029,23,1029,37,c,2.6f);
}
void Editor::paramBox(Graphics& g,R r,int i){
    text(g,String(spec(i).name).toUpperCase(),r.removeFromTop(19),12,soft,4);
    button(g,r,i,spec(i).text(p[i]),false,{},true);
}
void Editor::keyPanel(Graphics& g){
    card(g,{788,87,270,295});
    text(g,"KEY & SCALE",{807,99,119,29},14,frost,4);
    button(g,{923,100,119,30},id::keyMode,"Beat Lock",p[id::keyMode]!=0);
    paramBox(g,{807,139,76,54},id::keyRoot);
    paramBox(g,{891,139,151,54},id::scale);
    String status="Manual";
    if(display.listening)status="Listening";
    else if(p[id::keyMode])status=display.source==1?"Beat":display.source==2?"Vocal":"Listening";
    else if(p[id::link])status="Linked";
    String pair;
    if(display.listening&&display.listenRoot>=0)pair=String(dsp::noteName(display.listenRoot))+(display.listenMinor?" min":" maj")+"  "+String(roundToInt(100*display.listenConfidence))+"%";
    else if((display.source&&p[id::keyMode])||p[id::link]){
        pair=String(dsp::noteName(display.root))+(display.minor?" m / ":" M / ")+dsp::noteName(display.root+(display.minor?3:9))+(display.minor?" M":" m");
        if(display.source)pair+="  "+String(roundToInt(100*display.confidence))+"%";
    }
    else if(display.chord>=0&&p[id::chordLock]) pair=String(dsp::noteName(display.chord))+(display.chord>=12?" minor chord":" major chord");
    else pair=String(dsp::countNotes((dsp::NoteMask)getMask()))+" notes enabled";
    dot(g,811,211,3,display.listening||display.source?flame:soft);
    text(g,status,{821,198,78,25},14,soft,1);right(g,pair,{892,198,149,25},14,frost,2);
    button(g,{807,233,111,31},Learn,learnTicks>0?"Capture "+String(1+learnTicks/30)+"s":"Listen once",learnTicks>0,"Listen to a beat or voice, then keep the detected key.");
    button(g,{925,233,117,31},id::chordLock,"Chord lock",p[id::chordLock]!=0);
    line(g,807,277,1041,277,rim);
    paramBox(g,{807,285,111,51},id::voiceRange);
    if(!p[id::live])paramBox(g,{925,285,117,51},id::stabilizer);
    else paramBox(g,{925,285,117,51},id::bell);
    text(g,p[id::live]?"Live monitoring":"Studio lookahead",{807,342,154,24},14,soft);
    right(g,String(proc.getLatencySamples()*1000./display.rate,1)+" ms",{960,342,82,24},14,ice,2);
}
void Editor::module(Graphics& g,R r,int i){
    auto& s=spec(i);
    if(!s.items.isEmpty()){paramBox(g,r.reduced(11,11),i);return;}
    const bool disabled=p[id::live]?(i==id::formantSemis||i==id::formantFollow||i==id::altColor):(i==id::clarity);
    const auto c=disabled?soft:i==id::vocoder||i==id::crowd||i==id::springAmount||i==id::clarity?ice:mint;
    if(!disabled)hot(r,i);
    if(heat[i]>.02f)fill(g,r.reduced(2),Colour(0xff555865).withAlpha(.12f*heat[i]),8);
    float x=r.getX()+33, y=r.getCentreY();
    auto* a=p.control[i];
    dial(g,x,y,21,smooth[i],a->convertTo0to1(jlimit(s.lo,s.hi,0.f)),c,heat[i]);
    text(g,s.name,{x+32,y-24,r.getWidth()-67,23},16.6f,disabled?soft:frost,1);
    text(g,disabled?(i==id::clarity?"Live only":"Studio only"):s.text(p[i]),{x+32,y,r.getWidth()-67,23},15,disabled?soft:drag==i?c:Colour(0xffb9bbc8),2);
}
void Editor::modules(Graphics& g){
    using namespace id;
    static const char* names[]={"Voice","Layers","Tone","Space","Rhythm","Filter","Switch","Setup"};
    static const int tabs[][12]={
        {transpose,formantSemis,flex,springAmount,vibratoCents,sensitivity,fineCents,formantFollow,springRateHz,vibratoRateHz,vibratoDelayMs,clarity},
        {octDownLevel,octUpLevel,harm1Level,harm2Level,doubleAmount,doubleWidth,octDownFormant,octUpFormant,harm1Steps,harm2Steps,-2,-3},
        {lowCutHz,bodyDb,presenceDb,airDb,comp,deEss,drive,driveMode,vocoder,width,safetyClip,crowd},
        {delayMix,delayDivision,delayFeedback,delayPingPong,throwMix,throwPitch,reverbMix,reverbSize,reverbDamping,reverbPredelayMs,throwDivision,route},
        {stutterAmount,stutterDivision,stutterRepeats,panDepth,panDivision,tremolo,crushMix,crushBits,crushDownsample,drive,driveMode,crowd},
        {filterMix,filterType,filterCutoffHz,filterResonance,filterLfoDepth,filterLfoDivision,crushMix,crushBits,crushDownsample,panDepth,panDivision,tremolo},
        {switchMode,altShift,altColor,altLayer,altTone,morphMs,midiMode,glideMs,vocoder,crowd,octDownLevel,octUpLevel},
        {midiMode,glideMs,link,keep,bell,safetyClip,a4,sensitivity,width,live,-4,-5}};
    card(g,{22,395,1036,208});
    for(int i=0;i<8;++i){
        float x=30+128.f*i;
        R r(x,396,124,44); hot(r,Tab+i,names[i]);
        if(page==i||heat[Tab+i]>.02f){
            fill(g,r.reduced(1,4),mint.withAlpha(page==i?.095f:.055f*heat[Tab+i]),7);
            if(page==i)line(g,x+18,440,x+106,440,mint,2.3f);
        }
        auto c=page==i?mint:soft.interpolatedWith(frost,heat[Tab+i]);
        mid(g,names[i],r.withTrimmedLeft(17),16.5f,c,1);
        float u=x+22,v=418;
        if(i==0){for(int j=-2;j<=2;++j)line(g,u+j*3,v-7+2.6f*std::abs(j),u+j*3,v+7-2.6f*std::abs(j),c,1.6f);}
        if(i==1){for(int j=-1;j<=1;++j){line(g,u-7,v+j*4-2,u,v+j*4+1,c,1.5f);line(g,u,v+j*4+1,u+7,v+j*4-2,c,1.5f);}}
        if(i==7){arc(g,u,v,5,-pi,pi,1.6f,c);dot(g,u,v,1.8f,c);
            for(int z=0;z<8;++z){float a=z*pi/4;line(g,u+5*std::cos(a),v+5*std::sin(a),u+7*std::cos(a),v+7*std::sin(a),c,2.4f);}}
        if(i==2){for(int j=-1;j<=1;++j){line(g,u-7,v+j*5,u+7,v+j*5,c,1);dot(g,u+(j==0?3:-3),v+j*5,1.9f,c);}}
        if(i==3){for(int j=0;j<3;++j)arc(g,u,v,2+j*3,-1.6f,1.6f,1.2f,c);}
        if(i==4){for(int j=0;j<3;++j)fill(g,{u-7+5*j,v-4,3.f,9.f},c,.8f);}
        if(i==5){for(int j=-1;j<=1;++j)line(g,u-5+2*j,v+j*5,u+5-2*j,v+j*5,c,1.7f);}
        if(i==6){chev(g,u+3,v,1,c);chev(g,u-4,v,1,c);}
    }
    line(g,35,441,1044,441,rim);
    for(int i=0;i<12;++i){
        int code=tabs[page][i];
        if(page==0 && p[live]){
            if(code==formantSemis)code=deEss;
            if(code==formantFollow)code=comp;
        }
        if(page==0 && !p[live] && code==clarity)code=bell;
        R r(31.f+(i%6)*170,445.f+(i/6)*76,170,76);
        if(i%6)line(g,r.getX(),r.getY()+13,r.getX(),r.getBottom()-13,Colour(0xff2b3049));
        if(code>=0)module(g,r,code);
        else if(code==-2){
            R pad=r.withWidth(340).reduced(13,8);
            fill(g,pad,ink);outline(g,pad,rim);hot(pad,XY,"Drag horizontally for spread and vertically for doubler level.");
            float x=pad.getX()+p[doubleWidth]*pad.getWidth(),y=pad.getBottom()-p[doubleAmount]*pad.getHeight();
            line(g,pad.getX(),y,pad.getRight(),y,mint.withAlpha(.42f));
            line(g,x,pad.getY(),x,pad.getBottom(),mint.withAlpha(.42f));
            mid(g,"DOUBLER   /   XY",pad,13,soft,4);glow(g,x,y,14,mint.withAlpha(.7f));dot(g,x,y,4,frost);
        }else if(code==-4)button(g,r.reduced(12,20),Zoom,String(proc.zoom.load())+"% zoom",false,"Scale the editor.",true);
        else if(code==-5)button(g,r.reduced(12,20),Tip,"Tooltips",proc.hints.load(),"Show help in the footer.");
    }
}
void Editor::room(Graphics& g){
    const bool wet=p[id::route]==2;
    const bool off=p[id::bypass]>.5f;
    const auto accent=wet?ice:mint;
    const auto decay=.4+5.6*std::pow(double(p[id::reverbSize]),1.6);
    const float pred=p[id::reverbPredelayMs]*.001f;
    card(g,{22,90,1036,325});
    text(g,"SPACE   /   REVERB",{46,110,380,25},14,accent,4);
    text(g,wet?"Wet return":"Post reverb",{44,134,465,55},39,frost,1);
    text(g,wet?"For a parallel send. Only the room comes back.":"Place this instance after your vocal limiter.",{46,191,425,26},17,frost);
    text(g,wet?"Keep the dry vocal on its original mixer insert.":"Turn down Reverb on the first Luh Geeky Tune instance.",{46,219,425,26},16,soft);
    paramBox(g,{46,271,185,61},id::route);
    line(g,253,280,253,331,rim);
    text(g,"ADDED LATENCY",{279,271,166,22},12,soft,4);
    text(g,String(proc.getLatencySamples()*1000./std::max(1.,display.rate),1)+" ms",{278,293,171,39},25,ice,2);
    dot(g,52,377,4,off?soft:accent);
    text(g,off?(wet?"Return muted":"Bypassed"):"Tuning and compression skipped",{67,362,373,30},15,off?flame:soft,1);
    line(g,466,116,466,389,rim);
    text(g,"ROOM DECAY",{496,110,229,27},14,soft,4);
    right(g,String(decay,2)+" s   RT60",{833,106,193,34},19,frost,2);
    constexpr float x0=503.f,x1=1022.f,y0=174.f,y1=347.f;
    const float span=std::max(1.f,float(std::ceil(decay+pred)));
    const float start=x0+pred/span*(x1-x0),end=start+float(decay)/span*(x1-x0);
    for(int j=0;j<=4;++j){
        float x=x0+j*.25f*(x1-x0);
        line(g,x,y0-10,x,y1,rim);
        mid(g,String(span*.25f*j,2)+" s",{x-32,y1+7,64,24},13,soft,2);
    }
    for(int j=0;j<=3;++j)line(g,x0,y0+j*(y1-y0)/3,x1,y0+j*(y1-y0)/3,rim);
    // A nominal decay envelope, not a measurement of incoming audio.
    for(int j=0;j<156;++j){
        const float t=float(j)/155.f,x=start+t*(end-start);
        float fall=std::exp(-6.907755f*t);
        line(g,x,y1,x,y1-fall*(y1-y0),accent.withAlpha(.17f+.38f*(1.f-t)),1.4f);
        if(j){
            float prev=(j-1)/155.f;
            line(g,start+prev*(end-start),y1-std::exp(-6.907755f*prev)*(y1-y0),x,y1-fall*(y1-y0),accent,2.f);
        }
    }
    line(g,x0,y1,start,y1,ice,2.f);dot(g,start,y0,4,accent);dot(g,end,y1-.173f,3,accent);
    right(g,"Pre-delay   "+spec(id::reverbPredelayMs).text(p[id::reverbPredelayMs]),{768,146,258,22},14,ice,2);
    card(g,{22,430,1036,135});
    text(g,"ROOM CONTROLS",{46,441,367,25},14,soft,4);
    const int knobs[]={id::reverbMix,id::reverbSize,id::reverbDamping,id::reverbPredelayMs,id::width,id::outputDb};
    for(int i=0;i<6;++i){
        float x=31+170.f*i;
        if(i)line(g,x,479,x,538,rim);
        module(g,{x,470,170,76},knobs[i]);
    }
    meter(g,{33,601,204,54},0);meter(g,{275,601,204,54},1);
    paramBox(g,{533,585,140,62},id::safetyClip);
    button(g,{732,606,140,40},Zoom,String(proc.zoom.load())+"% zoom",false,"Scale the editor.",true);
    button(g,{889,606,156,40},Tip,"Tooltips",proc.hints.load(),"Show help in the footer.");
    line(g,22,681,1057,681,rim);
    text(g,proc.hints.load()&&hint.isNotEmpty()?hint:String("Select Vocal in Mode to return to the full tuning controls."),{26,686,857,32},14,soft);
    right(g,"LGT    /    1.0.0",{889,686,165,32},12,soft,4);
}
void Editor::meter(Graphics& g,R r,int i){
    float db=Decibels::gainToDecibels(peaks[i],-60.f);
    auto caption=r.removeFromTop(24);text(g,i?"OUT":"IN",caption,12.5f,soft,4);
    right(g,db< -59.9f?"-- dB":String(db,1)+" dB",caption,13.5f,db>-.5f?mint:frost,2);
    int steps=32;float dx=r.getWidth()/steps;
    for(int j=0;j<steps;j++)fill(g,{r.getX()+dx*j,r.getY()+4,dx-1.7f,8},
        (db+60)/60>float(j)/steps?(j<26?mint:j<30?flame:Colour(0xffff667f)):Colour(0xff272d44),1);
}
void Editor::master(Graphics& g){
    button(g,{25,622,74,38},id::live,"Studio",!p[id::live]);
    button(g,{104,622,63,38},id::live,"Live",p[id::live]);
    meter(g,{193,616,162,45},0);meter(g,{380,616,162,45},1);
    text(g,"COMP",{566,617,55,21},12,soft,4);text(g,"DE-ESS",{566,640,55,21},12,soft,4);
    for(int i=0;i<2;i++){
        float v=i?display.ess:display.comp;
        right(g,String(-std::abs(v)+0.f,1)+" dB",{616.f,617.f+i*23,75,21},14,frost,2);
    }
    line(g,717,618,717,662,rim);
    module(g,{731,602,151,76},id::mix);module(g,{886,602,172,76},id::outputDb);
    line(g,22,681,1057,681,rim);
    const auto& item=bank()[proc.getCurrentProgram()];
    String desc=proc.userName().isEmpty()?item.description:"User preset in Documents / LuhGeekyTune / Presets";
    if(p[id::tuneOnly])desc="Tune only is on. Turn it off above the graph to hear the layers and effects.";
    if(p[id::bypass])desc="Bypassed. The original vocal is playing with latency compensation.";
    text(g,proc.hints.load()&&hint.isNotEmpty()?hint:desc,{26,686,672,32},14.5f,p[id::bypass]?flame:soft);
    text(g,"TUNING",{716,686,68,32},12,soft,4);
    button(g,{781,687,76,29},Hard,"Hard",false,"Fast, full correction. Keeps your scale, pitch shift and effects.");
    button(g,{863,687,78,29},Flow,"Flow",false,"Fast but flexible with a small spring. Keeps your scale and effects.");
    button(g,{947,687,108,29},Natural,"Natural",false,"Softer scoops and wider vibrato. Keeps your scale and effects.");
}
}
