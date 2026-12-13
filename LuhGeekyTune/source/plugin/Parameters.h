#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include "dsp/VocalEngine.h"

namespace yt {
namespace id {
enum Index {
#define P(key,...) key,
#include "Parameters.inc"
#undef P
    count
};
}
struct Values : dsp::VocalParams, dsp::VocalStructure {
    Values() { live = true; }
    int link=0, bell=0, keep=0;
};
using Snapshot=std::array<float,id::count>;
using State=juce::AudioProcessorValueTreeState;
struct Spec {
    const char* key;
    const char* name;
    float lo,hi,step;
    juce::String unit;
    const char* tip;
    float initial;
    juce::StringArray items;
    Spec(const char*,const char*,float,float,float,const char*,const char*,float);
    juce::String text(float)const;
    float parse(juce::String)const;
    float clean(float v)const;
};
const Spec& spec(int);
State::ParameterLayout layout();
struct Preset {
    juce::String category,name,description;
    Snapshot data{};
};
const std::vector<Preset>& bank();
struct Params {
    explicit Params(State&);
    std::array<juce::RangedAudioParameter*,id::count> control{};
    std::array<std::atomic<float>*,id::count> raw{};
    float operator[](int i)const noexcept {return raw[i]->load(std::memory_order_relaxed);}
    Values read()const noexcept;
    Snapshot snapshot() const;
    void set(int,float,bool gesture=true);
    void recall(const Snapshot&,bool preset);
};
}

