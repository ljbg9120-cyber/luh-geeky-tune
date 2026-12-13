#pragma once
#include "plugin/Processor.h"
#include "Paint.h"
#include <deque>
namespace yt::ui {
class Editor final : public AudioProcessorEditor, private Timer {
public:
    explicit Editor(Processor&);
    ~Editor()override;
    void paint(Graphics&)override;
    void resized()override;
    void mouseMove(const MouseEvent&)override;
    void mouseExit(const MouseEvent&)override;
    void mouseDown(const MouseEvent&)override;
    void mouseDrag(const MouseEvent&)override;
    void mouseUp(const MouseEvent&)override;
    void mouseDoubleClick(const MouseEvent&)override;
    void mouseWheelMove(const MouseEvent&,const MouseWheelDetails&)override;
    void timerCallback() override;
    void showPanel(int i){page=i;repaint();}
    void showBank();
    void showCategory(int);
private:
    friend struct EditorChecks;
    static constexpr int W=1080,H=726;
    enum Action {Prev=100,Next,Browse,Save,Undo,Redo,Compare,Reset,Learn,Power,Tip,Zoom,XY,Close,Back,Forward,Remove,Confirm,Cancel,Accept,CopyAB,Hard,Flow,Natural,
        Note=140,Tab=160,Category=180,Entry=200};
    enum Overlay {None,Browser,Naming,Delete};
    struct Hit {R r;int code;String hint;};
    std::vector<Hit> hits;
    Processor& proc;
    Params& p;
    Display display;
    std::vector<dsp::PitchSnapshot> incoming;
    std::deque<dsp::PitchSnapshot> trail;
    dsp::PitchSnapshot last;
    std::array<float,256> heat{};
    std::array<float,id::count> smooth{};
    std::array<float,12> keysIn{},keysOut{};
    std::array<float,2> peaks{};
    float centre=57,phase=0,pulse=0,swipe=0;
    double lastTime=-1;
    int hover=-1,drag=-1,page=0,revision=-1,cat=0,offset=0,selectedUser=-1,quiet=0;
    int learnTicks=0;
    float dragStart=0;
    Overlay overlay=None;
    StringArray categories;
    std::vector<int> choices;
    TextEditor input, search;
    LookAndFeel_V4 look;
    String hint,notice;
    int noticeTicks=0;
    // Trackpad gestures: time of the last wheel event, browser travel and the control
    // being scrolled with its unsnapped normalised position.
    int64 wheelTime=0;
    float wheelTravel=0,wheelValue=0;
    int wheelControl=-1;
    float scale()const{return getWidth()/float(W);}
    int find(Pt);
    void hot(R,int,const String& tip={});
    void tell(String);
    void filterSounds();
    void change(int,float);
    void select(int,R);
    void action(int);
    void setOverlay(Overlay);
    void xy(Pt);
    void header(Graphics&);
    void chart(Graphics&);
    void core(Graphics&);
    void keyPanel(Graphics&);
    void modules(Graphics&);
    void room(Graphics&);
    void master(Graphics&);
    void browser(Graphics&);
    void modal(Graphics&);
    void button(Graphics&,R,int,const String&,bool=false,const String& tip={},bool arrow=false);
    void paramBox(Graphics&,R,int);
    void module(Graphics&,R,int);
    void meter(Graphics&,R,int);
    void updateScale();
    int getMask()const;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(Editor)
};
}

