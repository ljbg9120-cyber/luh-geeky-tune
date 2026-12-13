#include "ui/Editor.h"
#include <iostream>
#include <set>

using namespace yt;
using namespace juce;
namespace yt::ui {
struct EditorChecks {
    static bool run(Editor& ed){
        auto& p=ed.p;
        auto draw=[&](){auto snap=ed.createComponentSnapshot(ed.getLocalBounds(),true);return snap.isValid();};
        ed.showCategory(ed.categories.size()-1);
        ed.search.setText("get busy",false);
        ed.filterSounds();
        if(ed.choices.size()!=1||ed.choices[0]!=40||!draw())return false;
        ed.action(Editor::Entry);
        if(ed.proc.getCurrentProgram()!=40||ed.overlay!=Editor::None)return false;
        ed.showPanel(0);
        if(!draw()||ed.find({151,166})!=id::speedMs||ed.find({145,357})!=id::grip||
                ed.find({511,113})!=id::tuneOnly||ed.find({821,703})!=Editor::Hard)return false;
        const auto key=p[id::keyRoot],room=p[id::reverbMix];
        for(int j=0;j<3;++j){
            ed.action(Editor::Hard+j);
            if(p[id::keyRoot]!=key||p[id::reverbMix]!=room||std::abs(p[id::speedMs]-(j==0?0:j==1?9:52))>.01f)return false;
        }
        ed.action(Editor::Undo);
        if(std::abs(p[id::speedMs]-9)>.01f)return false;
        p.set(id::tuneOnly,1);ed.proc.factory(0);
        if(!p[id::tuneOnly])return false;
        p.set(id::tuneOnly,0);
        ed.noticeTicks=0;
        std::cout<<"Search from My presets, accent matching, control hit areas, tuning shortcuts, undo and Tune only persistence passed.\\n";
        return true;
    }
};
}
int main(int argc,char** argv){
    if(argc!=2)return 2;
    ScopedJuceInitialiser_GUI gui;
    auto dir=File::getCurrentWorkingDirectory().getChildFile(String(argv[1]));
    if(!dir.createDirectory())return 3;
    {
        // Installer assets are rendered with the same paths as the editor.
        Image art(Image::RGB,164,314,true); Graphics g(art);
        g.fillAll(ui::ink);ui::glow(g,82,136,160,Colour(0x454544ba));
        for(int k=0;k<61;++k){
            float a=2.6f*(k-30)/30, x=std::sin(a),y=-std::cos(a);
            ui::line(g,82+x*69,132+y*69,82+x*(k%5?71:75),132+y*(k%5?71:75),Colour(0xff477277),1);
        }
        for(int k=0;k<3;++k){
            ui::arc(g,82,132,63-8.f*k,-2.55f,2.55f,3,Colour(0xff24304b));
            ui::arc(g,82,132,63-8.f*k,-2.55f,2.12f-1.18f*k,3.5f,k==0?ui::mint:k==1?ui::flame:ui::ice);
        }
        ui::mid(g,"LUH GEEKY TUNE",{3,217,158,28},15,ui::frost,3);
        ui::mid(g,"VST3   /   x64",{3,248,158,22},13,ui::soft,4);
        g.reduceClipRegion(49,96,64,67);ui::logo(g,59,111);
        FileOutputStream f(dir.getChildFile("welcome.bmp"));f.setPosition(0);f.truncate();
        int length=164*314*3;
        f.writeShort(0x4d42);f.writeInt(54+length);f.writeInt(0);f.writeInt(54);
        f.writeInt(40);f.writeInt(164);f.writeInt(314);f.writeShort(1);f.writeShort(24);
        f.writeInt(0);f.writeInt(length);f.writeInt(2835);f.writeInt(2835);f.writeInt(0);f.writeInt(0);
        for(int y=313;y>=0;--y)for(int x=0;x<164;++x){
            auto c=art.getPixelAt(x,y); f.writeByte((char)c.getBlue());f.writeByte((char)c.getGreen());f.writeByte((char)c.getRed());
        }
        if(!f.getStatus())return 7;
        Image icon(Image::RGB,256,256,true);Graphics ig(icon);
        ig.fillAll(ui::ink);ig.addTransform(AffineTransform::scale(4.5f));ui::logo(ig,5,6);
        FileOutputStream out(dir.getChildFile("icon.png"));out.setPosition(0);out.truncate();
        if(!PNGImageFormat().writeImageToStream(icon,out))return 8;
        auto save=[&](const Image& image,const char* name){
            auto file=dir.getChildFile(name);file.deleteFile();
            FileOutputStream stream(file);
            return stream.openedOk()&&PNGImageFormat().writeImageToStream(image,stream);
        };
        // macOS installer badge for the bottom left of the Installer window, 180 x 212 points
        // at 1x and 2x. Its own dark card keeps it readable in light and dark appearance.
        for(int s:{1,2}){
            Image badge(Image::ARGB,180*s,212*s,true);Graphics bg(badge);
            bg.addTransform(AffineTransform::scale((float)s));
            Rectangle<float> box(4,4,172,204);
            ui::gradient(bg,box,Colour(0xff1a1e31),Colour(0xff0d101c),16);ui::outline(bg,box,ui::rim,16);
            {
                Graphics::ScopedSaveState state(bg);bg.reduceClipRegion(box.reduced(1).toNearestInt());
                bg.addTransform(AffineTransform::translation(-82,-132).scaled(.9f).translated(90,82));
                ui::glow(bg,82,136,160,Colour(0x454544ba));
                for(int k=0;k<61;++k){
                    float a=2.6f*(k-30)/30, x=std::sin(a),y=-std::cos(a);
                    ui::line(bg,82+x*69,132+y*69,82+x*(k%5?71:75),132+y*(k%5?71:75),Colour(0xff477277),1);
                }
                for(int k=0;k<3;++k){
                    ui::arc(bg,82,132,63-8.f*k,-2.55f,2.55f,3,Colour(0xff24304b));
                    ui::arc(bg,82,132,63-8.f*k,-2.55f,2.12f-1.18f*k,3.5f,k==0?ui::mint:k==1?ui::flame:ui::ice);
                }
                bg.addTransform(AffineTransform::translation(59,111));ui::mark(bg);
            }
            ui::mid(bg,"LUH GEEKY TUNE",{4,158,172,24},15,ui::frost,3);
            ui::mid(bg,"VST3   /   AU   /   macOS",{4,182,172,18},11.5f,ui::soft,4);
            if(!save(badge,s==1?"installer-badge.png":"installer-badge@2x.png"))return 10;
        }
        // macOS app icon: a 1024 px canvas with the 824 px rounded tile of the system icon grid.
        Image tile(Image::ARGB,1024,1024,true);Graphics tg(tile);
        Path shape;shape.addRoundedRectangle(100.f,100.f,824.f,824.f,185.f);
        DropShadow(Colour(0x66000000),36,{0,14}).drawForPath(tg,shape);
        tg.setGradientFill(ColourGradient(Colour(0xff1d2238),512,100,ui::ink,512,924,false));tg.fillPath(shape);
        {
            Graphics::ScopedSaveState state(tg);tg.reduceClipRegion(shape);
            ui::glow(tg,512,560,520,Colour(0x2a4cdcca));
            tg.addTransform(AffineTransform::scale(12.f).translated(236,272));ui::mark(tg);
        }
        tg.setColour(ui::mint.withAlpha(.22f));tg.strokePath(shape,PathStrokeType(4));
        if(!save(tile,"AppIcon-1024.png"))return 11;
    }
    auto testDir=dir.getNonexistentChildFile("preset-check","",true);
    auto instance=std::make_unique<Processor>(testDir);auto& proc=*instance;
    proc.prepareToPlay(48000,128);
    auto ed=std::make_unique<ui::Editor>(proc);
    auto snap=[&](String name){
        auto image=ed->createComponentSnapshot(ed->getLocalBounds(),true);
        auto f=dir.getChildFile(name+".png");
        FileOutputStream stream(f);
        stream.setPosition(0);stream.truncate();
        if(!PNGImageFormat().writeImageToStream(image,stream))throw std::runtime_error("PNG");
        std::cout<<name<<" "<<image.getWidth()<<" x "<<image.getHeight()<<"\n";
    };
    ed->timerCallback();snap("Default");
    proc.factory(40); // Get Busy
    AudioBuffer<float> b(2,128);MidiBuffer m;
    const double notes[]={53,56,58,58,61,63,61,58,56,53,56,58,60,58,56,58};
    double phase=0;
    for(int j=0;j<1275;++j){
        for(int i=0;i<128;++i){
            double t=(128*j+i)/48000.;
            double beat=t/.245;
            int k=int(beat);
            double u=beat-k;
            double pitch=notes[k]+.31*std::sin(t*24)+.15*std::cos(t*35)+.08-.92*std::exp(-u*6);
            phase+=dsp::kTwoPi*dsp::midiToHz(pitch)/48000.;
            float sample=float((.17*std::sin(phase)+.072*std::sin(2*phase)+.047*std::sin(3*phase))*(.82+.17*std::sin(t*19)));
            b.setSample(0,i,sample);b.setSample(1,i,sample);
        }
        proc.processBlock(b,m);
        if(j%12==0)ed->timerCallback();
    }
    ed->timerCallback();snap("LuhGeekyTune");
    for(int i=1;i<8;i++){ed->showPanel(i);snap("Panel-"+String(i));}
    if(!proc.params[id::live])return 1;
    proc.params.set(id::route,1);
    proc.prepareToPlay(48000,128);
    ed->timerCallback();snap("Post-reverb");
    proc.params.set(id::route,0);
    proc.prepareToPlay(48000,128);
    ed->showBank();snap("Songs");ed->showCategory(7);snap("Ad-libs");
    proc.zoom=75;ed->timerCallback();snap("Small");proc.zoom=150;ed->timerCallback();snap("Large");
    if(!ui::EditorChecks::run(*ed))return 9;
    proc.zoom=100;proc.params.set(id::live,0);proc.prepareToPlay(48000,128);
    ed->timerCallback();snap("Studio");
    ed.reset();
    auto fail=[](String s){std::cerr<<s<<"\n";return 1;};
    if(bank().size()!=168)return fail("bank count");
    for(int mode:{0,1}){
        proc.params.set(id::live,float(mode));
        proc.params.set(id::route,float(1-mode));
        for(int j=0;j<proc.getNumPrograms();++j){
            proc.setCurrentProgram(j);
            if(proc.params[id::live]!=mode || proc.params[id::route]!=(1-mode))
                return fail("preset changed Engine or Mode");
        }
    }
    proc.setCurrentProgram(29);
    std::cout<<"All 168 programs preserve monitoring and reverb routing.\n";
    auto current=proc.params.snapshot();
    proc.checkpoint();proc.params.set(id::amount,.447f);proc.undo(false);
    if(proc.params.snapshot()!=current)return fail("undo");
    proc.undo(true);if(std::abs(proc.params[id::amount]-.447f)>.001)return fail("redo");
    proc.compare();proc.compare();if(std::abs(proc.params[id::amount]-.447f)>.001)return fail("A/B");
    proc.params.set(id::keep,1); float root=proc.params[id::keyRoot];proc.factory(26);
    if(proc.params[id::keyRoot]!=root)return fail("Keep scale");
    proc.params.set(id::keep,0);
    proc.params.set(id::stabilizer,1);proc.params.set(id::formantSemis,-2.5f);
    if(proc.saveUser("Custom Test").isNotEmpty()||proc.users.size()!=1)return fail("save user");
    const auto before=proc.params.snapshot();proc.init();
    if(proc.loadUser(0).isNotEmpty()||proc.params.snapshot()!=before)return fail("user preset roundtrip");
    proc.params.set(id::live,0);proc.params.set(id::route,2);
    if(proc.loadUser(0).isNotEmpty()||proc.params[id::live]||proc.params[id::route]!=2)return fail("user preset changed engine or mode");
    proc.params.set(id::live,1);proc.params.set(id::route,0);
    if(proc.saveUser("Custom Test").isNotEmpty()||proc.users.size()!=2)return fail("keep both");
    auto f=testDir.getChildFile("invalid.lgtpreset");if(!f.replaceWithText("{}"))return fail("preset fixture");
    proc.rescan();int invalid=-1;
    for(int j=0;j<int(proc.users.size());++j)if(proc.users[j]==f)invalid=j;
    if(invalid<0||proc.loadUser(invalid).isEmpty()||proc.params.snapshot()!=before)return fail("reject malformed preset");
    std::cout<<"User preset recall, duplicate naming, malformed input and edit history passed.\n";
    proc.init();
    {
        auto unit=std::make_unique<Processor>(testDir);
        unit->prepareToPlay(48000,128);
        proc.params.set(id::link,3);proc.params.set(id::keyRoot,8);proc.params.set(id::scale,2);
        unit->params.set(id::link,3);
        b.clear();proc.processBlock(b,m);b.clear();unit->processBlock(b,m);
        Display state;std::vector<dsp::PitchSnapshot> points;unit->readDisplay(state,points);
        if(state.root!=8 || state.mask!=dsp::scaleMask(8,dsp::ScaleId::Minor))return fail("group follow");
        unit->params.set(id::keyRoot,5); unit->processBlock(b,m);
        proc.processBlock(b,m);proc.readDisplay(state,points);if(state.root!=5)return fail("group publish");
        proc.init();
        proc.params.set(id::bell,2);proc.audition(2);
        b.clear();proc.processBlock(b,m);if(b.getMagnitude(0,128)<.001f)return fail("bell");
        proc.reset();
        proc.params.set(id::midiMode,2);m.addEvent(MidiMessage::noteOn(1,60,(uint8)90),13);
        for(int j=0;j<200;++j){
            for(int i=0;i<128;++i){float x=.24f*std::sin(float((j*128+i)*.028));b.setSample(0,i,x);b.setSample(1,i,x);}
            proc.processBlock(b,m);
        }
        proc.readDisplay(state,points);if(points.empty()||points.back().target!=60)return fail("MIDI on");
        m.addEvent(MidiMessage::noteOff(1,60),10);
        for(int j=200;j<300;++j){
            for(int i=0;i<128;++i){float x=.24f*std::sin(float((j*128+i)*.028));b.setSample(0,i,x);b.setSample(1,i,x);}
            proc.processBlock(b,m);
        }
        proc.readDisplay(state,points);if(points.empty()||points.back().target==60)return fail("MIDI off");
        std::cout<<"Key Link, bell audition and MIDI note on/off passed.\n";
    }
    proc.params.set(id::link,0);proc.init();
    std::set<Snapshot> unique;
    for(int j=0;j<proc.getNumPrograms();j++){
        proc.setCurrentProgram(j);
        auto values=proc.params.snapshot();
        for(int i=0;i<id::count;++i)if(i!=id::bypass&&i!=id::voiceRange&&i!=id::stabilizer&&i<id::link&&std::abs(values[i]-bank()[j].data[i])>.0002f)
            return fail("Wrong value "+String(spec(i).key)+" in "+bank()[j].name+" "+String(values[i])+" vs "+String(bank()[j].data[i]));
        values[id::keyRoot]=values[id::scale]=0; unique.insert(values);
        for(int k=0;k<56;k++){
            for(int i=0;i<128;++i){
                float x=.22f*std::sin(float((k*128+i)*.0284));
                b.setSample(0,i,x);b.setSample(1,i,x);
            }
            proc.processBlock(b,m);
            for(int c=0;c<2;c++)for(int i=0;i<128;i++)if(!std::isfinite(b.getSample(c,i)))return fail("Non-finite");
        }
    }
    std::cout<<unique.size()<<" distinct timbres after parameter quantization, all processed.\n";
    if(unique.size()!=bank().size())return 1;
    return 0;
}
