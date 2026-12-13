#include "Parameters.h"
#include "BankData.h"
namespace yt {
using namespace juce;
Spec::Spec(const char* k,const char* n,float a,float b,float s,const char* u,const char* t,float def)
 :key(k),name(n),lo(a),hi(b),step(s),unit(u),tip(t),initial(def) {
    if(unit=="roots"){for(int i=0;i<12;i++)items.add(dsp::noteName(i));}
    else if(unit=="scales"){for(int i=0;i<dsp::getNumScales();i++)items.add(dsp::getScaleDefinition(dsp::ScaleId(i)).name);}
    else if(unit=="time"){for(int i=0;i<12;i++)items.add(dsp::NoteDivision::name(i));}
    else if(unit.containsChar('|'))items.addTokens(unit,"|","");
    if(!items.isEmpty()) unit.clear();
}
float Spec::clean(float v)const{
    return std::isfinite(v)?jlimit(lo,hi,std::round(v/step)*step):initial;
}
String Spec::text(float v)const{
    if(!items.isEmpty())return items[jlimit(0,items.size()-1,roundToInt(v))];
    if(unit=="%")return String(roundToInt(v*100))+"%";
    if(unit=="Hz" && v>=1000)return String(v*.001f,2)+" kHz";
    String val=(v>0 && lo<0 && unit!="ms"?"+":"")+String(v,std::abs(v-std::round(v))<.001f?0:step<.1f?2:1);
    return val+(unit.isEmpty()?"":" "+unit);
}
float Spec::parse(String t)const{
    float v=t.getFloatValue();
    if(unit=="%")v*=.01f;
    if(unit=="Hz"&&t.containsIgnoreCase("k"))v*=1000;
    return clean(v);
}
const Spec& spec(int i){
    static const Values d;
    static const Spec all[]={
#define P(k,n,l,h,s,u,t) {#k,n,float(l),float(h),float(s),u,t,float(d.k)},
#include "Parameters.inc"
#undef P
    };
    return all[i];
}
const std::vector<Preset>& bank(){
    static const auto presets=[] {
        std::vector<Preset> list;
        auto root=JSON::parse(String::fromUTF8(BankData::factory_json,BankData::factory_jsonSize));
        if(auto* arr=root.getArray())for(auto& obj:*arr){
            Preset p{obj["category"].toString(),obj["name"].toString(),obj["description"].toString()};
            var v=obj["values"];
            for(int i=0;i<id::count;i++) {
                const auto& s=spec(i);
                p.data[i]=v.hasProperty(s.key)?s.clean((float)v[s.key]):s.initial;
            }
            list.push_back(std::move(p));
        }
        if(list.empty())throw std::runtime_error("The embedded LuhGeekyTune bank cannot be read.");
        return list;
    }();
    return presets;
}
State::ParameterLayout layout(){
    State::ParameterLayout result;
    for(int i=0;i<id::count;i++){
        auto& s=spec(i); float init=bank()[0].data[i];
        ParameterID pid{s.key,1};
        if(!s.items.isEmpty()){
            auto attr=AudioParameterChoiceAttributes().withAutomatable(i<id::voiceRange);
            result.add(std::make_unique<AudioParameterChoice>(pid,s.name,s.items,roundToInt(init),attr));
        }else{
            NormalisableRange<float> range(s.lo,s.hi,s.step);
            if(i==id::speedMs)range.setSkewForCentre(24);
            if(i==id::filterCutoffHz)range.setSkewForCentre(1250);
            auto attr=AudioParameterFloatAttributes().withStringFromValueFunction([i](float v,int){return spec(i).text(v);})
                .withValueFromStringFunction([i](const String& v){return spec(i).parse(v);});
            result.add(std::make_unique<AudioParameterFloat>(pid,s.name,range,init,attr));
        }
    }
    return result;
}
Params::Params(State& tree){
    for(int i=0;i<id::count;i++){
        control[i]=tree.getParameter(spec(i).key);
        raw[i]=tree.getRawParameterValue(spec(i).key);
    }
}
Values Params::read()const noexcept {
    Values v;
#define P(k,...) v.k=static_cast<decltype(v.k)>((*this)[id::k]);
#include "Parameters.inc"
#undef P
    return v;
}
Snapshot Params::snapshot()const{
    Snapshot r{};
    for(int i=0;i<id::count;i++)r[i]=(*this)[i];
    return r;
}
void Params::set(int i,float value,bool gesture){
    auto* a=control[i]; auto v=spec(i).clean(value);
    if(std::abs((*this)[i]-v)<.00001f)return;
    if(gesture)a->beginChangeGesture();
    a->setValueNotifyingHost(a->convertTo0to1(v));
    if(gesture)a->endChangeGesture();
}
void Params::recall(const Snapshot& data,bool preset){
    bool keepScale=preset&&(*this)[id::keep]>.5f;
    for(int i=0;i<id::count;i++){
        if(preset && (i>=id::link || i==id::bypass || i==id::voiceRange || i==id::stabilizer || i==id::live))continue;
        if(keepScale && i>=id::keyRoot && i<=id::keyMode)continue;
        set(i,data[i]);
    }
}
}

