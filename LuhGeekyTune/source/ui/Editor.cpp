#include "Editor.h"
namespace yt {
juce::AudioProcessorEditor* Processor::createEditor(){return new ui::Editor(*this);}
}
namespace yt::ui {
Editor::Editor(Processor& a):AudioProcessorEditor(a),proc(a),p(a.params) {
    setOpaque(true); setWantsKeyboardFocus(false);
    setLookAndFeel(&look);
    look.setColour(PopupMenu::backgroundColourId,panel);
    look.setColour(PopupMenu::textColourId,frost);
    look.setColour(PopupMenu::highlightedBackgroundColourId,tint);
    look.setColour(PopupMenu::highlightedTextColourId,frost);
    for(auto& item:bank())categories.addIfNotAlreadyThere(item.category);
    categories.add("My presets");
    incoming.reserve(8192); hits.reserve(100);
    for(int i=0;i<id::count;++i)smooth[i]=p.control[i]->getValue();
    addChildComponent(input);input.setInputRestrictions(50);
    input.setColour(TextEditor::backgroundColourId,ink);
    input.setColour(TextEditor::textColourId,frost);
    input.setColour(TextEditor::focusedOutlineColourId,mint);
    input.onReturnKey=[this]{action(Accept);};
    input.onEscapeKey=[this]{action(Cancel);};
    addChildComponent(search);
    search.setInputRestrictions(52);
    search.setColour(TextEditor::backgroundColourId,ink);
    search.setIndents(11,4);
    search.setColour(TextEditor::outlineColourId,rim);
    search.setColour(TextEditor::focusedOutlineColourId,mint);
    search.setColour(TextEditor::textColourId,frost);
    search.setTextToShowWhenEmpty("Search all sounds...",soft);
    search.onTextChange=[this]{filterSounds();};
    search.onEscapeKey=[this]{setOverlay(None);};
    search.onReturnKey=[this]{if(!choices.empty())action(Entry);};
    updateScale();startTimerHz(30);
}
Editor::~Editor(){
    stopTimer();
    if(learnTicks)proc.listen(false);
    if(isPositiveAndBelow(drag,(int)id::count))p.control[drag]->endChangeGesture();
    if(drag==XY)for(int i:{id::doubleAmount,id::doubleWidth})p.control[i]->endChangeGesture();
    setLookAndFeel(nullptr);
}
void Editor::updateScale(){
    const float s=proc.zoom.load()*.01f;
    setSize(roundToInt(W*s),roundToInt(H*s));
}
void Editor::resized(){
    search.setBounds((R(344,73,345,36)*scale()).toNearestInt()); search.setFont(font(17*scale()));
    input.setBounds((R(350,330,380,42)*scale()).toNearestInt()); input.setFont(font(18*scale()));
}
void Editor::timerCallback(){
    if(getWidth()!=roundToInt(W*.01f*proc.zoom.load()))updateScale();
    proc.readDisplay(display,incoming);
    phase+=.066f; pulse*=.83f;swipe*=.865f;
    for(int i=0;i<256;++i)heat[i]+=.32f*((i==hover||i==drag?1.f:0.f)-heat[i]);
    for(int i=0;i<id::count;++i)smooth[i]+=.35f*(p.control[i]->getValue()-smooth[i]);
    for(auto& a:keysIn)a*=.945f;
    for(auto& a:keysOut)a*=.945f;
    peaks[0]=std::max(display.in,peaks[0]*.89f);peaks[1]=std::max(display.out,peaks[1]*.89f);
    if(display.time<lastTime-.001){trail.clear();last={};peaks={};keysIn={};keysOut={};}
    if(quiet>8)peaks={};
    if(display.time==lastTime){
        if(++quiet>8){last.voiced=false;display.in=display.out=0;}
    }else quiet=0;
    lastTime=display.time;
    for(auto& s:incoming){
        if(!trail.empty()&&trail.back().time>s.time)trail.clear();
        if(s.time<display.time-3.1)continue;
        trail.push_back(s);
        if(s.voiced){
            if(!last.voiced||s.target!=last.target)pulse=1;
            keysIn[(roundToInt(s.midiIn)%12+12)%12]=1;
            keysOut[(roundToInt(s.midiOut)%12+12)%12]=1;
        }
        last=s;
    }
    while(!trail.empty() && (trail.front().time<display.time-3.1||trail.size()>4096))trail.pop_front();
    if(last.voiced && std::abs(last.midiOut-centre)>3.5f)centre+=.12f*(last.midiOut-centre);
    if(revision!=proc.revision.load()){revision=proc.revision.load();swipe=1;}
    if(noticeTicks>0)--noticeTicks;
    if(learnTicks && p[id::route]){learnTicks=0;proc.listen(false);}
    if(learnTicks>0 && display.listening && quiet==0 && --learnTicks==0)action(Learn);
    repaint();
}
int Editor::getMask()const{
    if((p[id::keyMode]||p[id::link]||p[id::midiMode])&&display.mask)return display.mask;
    return dsp::VocalEngine::scaleFor((int)p[id::keyRoot],(int)p[id::scale],(dsp::NoteMask)p[id::noteToggles]);
}
void Editor::hot(R r,int code,const String& tip){
    hits.push_back({r,code,tip.isNotEmpty()?tip:isPositiveAndBelow(code,(int)id::count)?String(spec(code).tip):String()});
}
int Editor::find(Pt pt){
    for(auto it=hits.rbegin();it!=hits.rend();++it)if(it->r.contains(pt))return it->code;
    return -1;
}
void Editor::tell(String msg){notice=msg;noticeTicks=108;}
void Editor::mouseMove(const MouseEvent& e){
    hover=find(e.position/scale()); hint.clear();
    for(auto& h:hits)if(h.code==hover){hint=h.hint;break;}
    setMouseCursor(hover<0?MouseCursor::NormalCursor:
        hover<id::count&&spec(hover).items.isEmpty()?MouseCursor::UpDownResizeCursor:MouseCursor::PointingHandCursor);
}
void Editor::mouseExit(const MouseEvent&){hover=-1;hint.clear();}
void Editor::change(int i,float value){
    proc.checkpoint();p.set(i,value);
    if(i==id::keyRoot||i==id::scale){p.set(id::keyMode,0);p.set(id::noteToggles,0);}
}
void Editor::select(int i,R bounds){
    PopupMenu menu;
    auto opts=i==Zoom?StringArray{"75%","85%","100%","110%","125%","150%"}:spec(i).items;
    for(int k=0;k<opts.size();++k)menu.addItem(k+1,opts[k],true,i==Zoom?opts[k].getIntValue()==proc.zoom.load():int(p[i])==k);
    SafePointer<Editor> safe(this);
    auto screen=localAreaToGlobal((bounds*scale()).toNearestInt());
    menu.showMenuAsync(PopupMenu::Options().withTargetComponent(this).withTargetScreenArea(screen).withMinimumWidth(std::max(125,screen.getWidth())),
        [safe,i,opts](int k){if(!safe||!k)return;
            if(i==Zoom){safe->proc.zoom=opts[k-1].getIntValue();safe->updateScale();}
            else safe->change(i,(float)k-1);
        });
}
void Editor::xy(Pt pos){
    for(auto& h:hits)if(h.code==XY){
        p.set(id::doubleWidth,jlimit(0.f,1.f,(pos.x-h.r.getX())/h.r.getWidth()),false);
        p.set(id::doubleAmount,jlimit(0.f,1.f,(h.r.getBottom()-pos.y)/h.r.getHeight()),false);
    }
}
void Editor::mouseDown(const MouseEvent& e){
    auto pt=e.position/scale(); int code=find(pt);
    if(code<0){if(overlay==Browser&&!R(70,44,940,637).contains(pt))setOverlay(None);return;}
    if(code==XY){
        proc.checkpoint();drag=XY;
        for(int i:{id::doubleAmount,id::doubleWidth})p.control[i]->beginChangeGesture();
        xy(pt);return;
    }
    if(code==id::live && pt.y>=615 && pt.x<170){change(code,pt.x>101?1.f:0.f);return;}
    if(code==Zoom||code<id::count){
        // isPopupMenu is the right button everywhere and also Control-click on macOS.
        if(code!=Zoom && (e.mods.isPopupMenu()||e.mods.isCommandDown())){change(code,spec(code).initial);return;}
        if(code==Zoom||!spec(code).items.isEmpty()){
            if(code!=Zoom&&spec(code).items.size()==2){change(code,1-p[code]);return;}
            for(auto& h:hits)if(h.code==code){select(code,h.r);break;}
            return;
        }
        proc.checkpoint();drag=code;dragStart=p.control[drag]->getValue();p.control[code]->beginChangeGesture();
        if((code==id::amount||code==id::grip||code==id::sustain)&&pt.x>=112&&pt.x<=204){
            dragStart=jlimit(0.f,1.f,(pt.x-116)/84.f);
            p.set(code,p.control[code]->convertFrom0to1(dragStart),false);
        }
    }else action(code);
}
void Editor::mouseDrag(const MouseEvent& e){
    if(drag==XY){xy(e.position/scale());return;}
    if(drag<0)return;
    bool slider=drag==id::amount||drag==id::grip||drag==id::sustain;
    float diff=float(e.getDistanceFromDragStartX()-e.getDistanceFromDragStartY())/(scale()*(e.mods.isShiftDown()?1500:slider?84:174));
    auto* a=p.control[drag];p.set(drag,a->convertFrom0to1(jlimit(0.f,1.f,dragStart+diff)),false);
}
void Editor::mouseUp(const MouseEvent&){
    if(drag==XY){for(int i:{id::doubleAmount,id::doubleWidth})p.control[i]->endChangeGesture();}
    else if(drag>=0)p.control[drag]->endChangeGesture();
    drag=-1;
}
void Editor::mouseDoubleClick(const MouseEvent& e){
    int i=find(e.position/scale());
    if(isPositiveAndBelow(i,(int)id::count)&&spec(i).items.isEmpty())p.set(i,spec(i).initial,false);
}
void Editor::mouseWheelMove(const MouseEvent& e,const MouseWheelDetails& wh){
    // Notched wheels send one event per detent. Trackpads and the Magic Mouse send many
    // small smooth events, then momentum after the fingers lift. Those are measured by
    // distance, with one gesture per pause, so a swipe neither flips through the whole
    // bank nor fills the undo history.
    const auto now=e.eventTime.toMilliseconds();
    const bool fresh=now-wheelTime>350;
    wheelTime=now;
    if(overlay==Browser){
        hover=-1;hint.clear();
        int dir=0;
        if(!wh.isSmooth)dir=wh.deltaY<0?1:wh.deltaY>0?-1:0;
        else if(!wh.isInertial){
            if(fresh||wheelTravel*wh.deltaY<0)wheelTravel=0;
            wheelTravel+=wh.deltaY;
            if(std::abs(wheelTravel)>=.25f){dir=wheelTravel<0?1:-1;wheelTravel=0;}
        }
        if(dir>0&&offset+20<int(choices.size()))offset+=20;
        else if(dir<0)offset=std::max(0,offset-20);
        return;
    }
    int i=find(e.position/scale());
    if(isPositiveAndBelow(i,(int)id::count)&&spec(i).items.isEmpty()){
        auto& s=spec(i);auto* a=p.control[i];
        // Use the dominant axis, since macOS turns Shift+wheel into horizontal scrolling.
        // With natural scrolling the deltas are inverted, but moving up should still raise a control.
        float delta=std::abs(wh.deltaX)>std::abs(wh.deltaY)?-wh.deltaX:wh.deltaY;
        if(wh.isReversed)delta=-delta;
        if(delta==0)return;
        if(!wh.isSmooth){
            float step=std::max(s.step/(s.hi-s.lo),e.mods.isShiftDown()?.0025f:.018f);
            change(i,a->convertFrom0to1(jlimit(0.f,1.f,a->getValue()+(delta>0?step:-step))));
            return;
        }
        if(wh.isInertial)return;
        if(fresh||i!=wheelControl){wheelControl=i;wheelValue=a->getValue();proc.checkpoint();}
        wheelValue=jlimit(0.f,1.f,wheelValue+delta*(e.mods.isShiftDown()?.04f:.3f));
        p.set(i,a->convertFrom0to1(wheelValue));
    }
}
void Editor::action(int code){
    int k=proc.getCurrentProgram(),n=proc.getNumPrograms();
    if(code>=Entry){
        int row=offset+code-Entry;
        if(row>=int(choices.size()))return;
        if((cat==categories.size()-1 && search.getText().trim().isEmpty()) || choices[row]<0){
            selectedUser=choices[row]<0?-choices[row]-1:choices[row];auto error=proc.loadUser(selectedUser);
            if(error.isNotEmpty()){tell(error);return;}
        }else proc.factory(choices[row]);
        setOverlay(None);return;
    }
    if(code>=Category){showCategory(code-Category);return;}
    if(code>=Tab){page=code-Tab;hits.clear();repaint();return;}
    if(code>=Note){
        const int pc=code-Note;
        if(p[id::bell]){proc.audition(pc);return;}
        int mask=getMask()^(1<<pc); if(!mask){tell("Keep at least one note enabled.");return;}
        proc.checkpoint();
        if(display.source && p[id::keyMode]){
            p.set(id::keyRoot,float(display.root));p.set(id::scale,float(dsp::VocalEngine::familyScale(int(p[id::scale]),display.minor)));
        }
        p.set(id::keyMode,0);
        p.set(id::noteToggles,float(mask^dsp::VocalEngine::scaleFor(int(p[id::keyRoot]),int(p[id::scale]),0)));return;
    }
    switch(code){
        case Hard: case Flow: case Natural:{
            // Change only the tuning behaviour, leaving the vocal mix and key in place.
            int j=code-Hard;
            constexpr float recipes[][6]={{0,1,.35f,.12f,0,0},{9,.97f,.08f,.34f,.08f,.12f},{52,.78f,-.55f,.56f,.32f,0}};
            int i=0;proc.checkpoint();
            for(int k:{id::speedMs,id::amount,id::sustain,id::grip,id::flex,id::springAmount})p.set(k,recipes[j][i++]);
            tell(String(j==0?"Hard":j==1?"Flow":"Natural")+" tuning applied. Key and effects kept.");break;}

        case Power:change(id::bypass,1-p[id::bypass]);break;
        case Prev:case Next:proc.factory((k+n+(code==Next?1:-1))%n);break;
        case Undo:case Redo:proc.undo(code==Redo);break;
        case Compare:proc.compare();break;
        case Reset:proc.init();break;
        case Tip:proc.hints=!proc.hints.load();break;
        case Browse:showBank();break;
        case Save:input.clear();setOverlay(Naming);break;
        case Back:offset=std::max(0,offset-20);break;
        case Forward:if(offset+20<int(choices.size()))offset+=20;break;
        case Remove:if(isPositiveAndBelow(selectedUser,int(proc.users.size())))setOverlay(Delete);break;
        case Confirm:{auto error=proc.removeUser(selectedUser);selectedUser=-1;showBank();showCategory(categories.size()-1);if(error.isNotEmpty())tell(error);break;}
        case Cancel:case Close:setOverlay(None);break;
        case Accept:{
            auto msg=proc.saveUser(input.getText());
            if(msg.isNotEmpty())tell(msg);else{setOverlay(None);tell("Saved to Documents / LuhGeekyTune / Presets");}
            break;}
        case Learn:{
            if(!learnTicks&&!display.listening){learnTicks=30*12;proc.listen(true);tell("Play the beat for 12 seconds or click Capture to stop early.");}
            else{
                learnTicks=0;proc.listen(false);
                if(display.listenRoot<0){tell("No clear key yet. Check the Beat input or sing a longer phrase.");break;}
                proc.checkpoint();p.set(id::keyMode,0);p.set(id::keyRoot,float(display.listenRoot));p.set(id::scale,display.listenMinor?2.f:1.f);p.set(id::noteToggles,0);
                tell("Captured "+String(dsp::noteName(display.listenRoot))+(display.listenMinor?" minor":" major"));
            }break;}
    }
}
void Editor::paint(Graphics& g){
    hits.clear();
    g.fillAll(ink);g.addTransform(AffineTransform::scale(scale()));
    g.setImageResamplingQuality(Graphics::mediumResamplingQuality);
    gradient(g,{0,0,W,H},Colour(0xff101326),ink,0);
    glow(g,120,130,380,Colour(0x194cdcca));
    glow(g,890,70,473,Colour(0x277b56ff));
    header(g);
    if(p[id::route])room(g);
    else {chart(g);core(g);keyPanel(g);modules(g);master(g);}
    if(overlay!=None){
        hits.clear();g.setColour(Colour(0xba040407));g.fillAll();
        if(overlay==Browser)browser(g);else modal(g);
    }
    if(noticeTicks>0){
        fill(g,{226,673,628,35},tint);outline(g,{226,673,628,35},mint.withAlpha(.55f));mid(g,notice,{232,673,616,35},15,frost,1);
    }
}
}

