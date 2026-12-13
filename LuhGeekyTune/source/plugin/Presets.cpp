#include "Processor.h"
namespace yt {
using namespace juce;
void Processor::setCurrentProgram(int idx){
    if(!isPositiveAndBelow(idx,getNumPrograms()))return;
    params.recall(bank()[idx].data,true);
    program=idx; custom=false; ++revision;
}
void Processor::factory(int idx){checkpoint();setCurrentProgram(idx);}
String Processor::userName(){ScopedLock l(names);return custom.load()?user:String();}
Processor::Memory Processor::capture(){return {params.snapshot(),getCurrentProgram(),userName()};}
void Processor::restore(const Memory& m){
    params.recall(m.data,false); program=m.index;
    {ScopedLock l(names);user=m.user;custom=user.isNotEmpty();}
    ++revision;
}
void Processor::checkpoint(){
    if(past.size()>=20)past.erase(past.begin());
    past.push_back(capture()); future.clear();
}
void Processor::undo(bool redo){
    auto& from=redo?future:past;
    if(from.empty())return;
    (redo?past:future).push_back(capture());
    restore(from.back());from.pop_back();
}
void Processor::compare(){
    auto current=capture();
    for(int k:{id::route,id::live,id::tuneOnly,id::keep,id::link})other.data[k]=current.data[k];
    if(params[id::keep])for(int i=id::keyRoot;i<=id::keyMode;i++)other.data[i]=current.data[i];
    restore(other);other=current;slotB=!slotB;
}
void Processor::init(){
    checkpoint();
    auto data=bank().front().data;
    for(int key:{id::route,id::live,id::keep,id::link,id::voiceRange,id::stabilizer})data[key]=params[key];
    if(params[id::keep])for(int i=id::keyRoot;i<=id::keyMode;i++)data[i]=params[i];
    restore({data,0,{}});
}
void Processor::getStateInformation(MemoryBlock& dest){
    auto copy=tree.copyState();copy.setProperty("index",program.load(),nullptr);
    copy.setProperty("name",userName(),nullptr);
    copy.setProperty("zoom",zoom.load(),nullptr);copy.setProperty("hints",hints.load(),nullptr);
    auto xml=copy.createXml();if(xml)copyXmlToBinary(*xml,dest);
}
void Processor::setStateInformation(const void* data,int size){
    auto xml=getXmlFromBinary(data,size);
    if(!xml||!xml->hasTagName("LuhGeekyTuneState"))return;
    auto s=ValueTree::fromXml(*xml);
    if(!s.isValid())return;
    program=jlimit(0,getNumPrograms()-1,(int)s.getProperty("index",0));
    zoom=jlimit(75,150,(int)s.getProperty("zoom",100));
    hints=(bool)s.getProperty("hints",true);
    {ScopedLock l(names);user=s.getProperty("name").toString().substring(0,52);custom=user.isNotEmpty();}
    tree.replaceState(s); ++revision;
}
void Processor::rescan(){
    users.clear();auto dir=userDirectory;
    if(dir.isDirectory())for(auto f:dir.findChildFiles(File::findFiles,false,"*.lgtpreset")){
        if(!f.isSymbolicLink())users.push_back(f);
    }
    std::sort(users.begin(),users.end(),[](const File& a,const File& b){return a.getFileName().compareNatural(b.getFileName())<0;});
}
String Processor::saveUser(String name){
    name=File::createLegalFileName(name.trim()).substring(0,50).trimCharactersAtEnd(". ");
    if(name.isEmpty())return "Choose a name with letters or numbers.";
    auto dir=userDirectory;auto r=dir.createDirectory();
   #if JUCE_MAC
    // macOS asks once per host app before anything in it may use Documents. If that
    // was refused, the OS only reports a permission error, so say where to allow it.
    if(r.failed()&&r.getErrorMessage().containsIgnoreCase("not permitted"))
        return "No access to Documents. Allow your DAW in Privacy & Security settings.";
   #endif
    if(r.failed())return r.getErrorMessage();
    auto file=dir.getNonexistentChildFile(name,".lgtpreset",true);
    DynamicObject::Ptr obj=new DynamicObject();
    obj->setProperty("format","LuhGeekyTune.1");
    for(int i=0;i<id::link;++i)obj->setProperty(spec(i).key,params[i]);
    TemporaryFile temp(file);
    if(!temp.getFile().replaceWithText(JSON::toString(var(obj.get())))||!temp.overwriteTargetFileWithTemporary())
        return "Could not write the preset in Documents/LuhGeekyTune/Presets.";
    {ScopedLock l(names);user=file.getFileNameWithoutExtension();custom=true;}
    ++revision;rescan();return {};
}
String Processor::loadUser(int i){
    if(!isPositiveAndBelow(i,int(users.size())))return "Preset no longer exists.";
    const auto f=users[i];
    if(!f.existsAsFile()||f.getSize()>65536)return "Missing or oversized preset.";
    auto v=JSON::parse(f);
    if(!v.isObject()||v["format"].toString()!="LuhGeekyTune.1")return "Unknown preset format.";
    Snapshot snap=params.snapshot();
    for(int j=0;j<id::link;++j){
        auto x=v[spec(j).key];
        if(!(x.isDouble()||x.isInt()||x.isInt64())||!std::isfinite((float)x))return "Invalid preset value for "+String(spec(j).name)+".";
        snap[j]=spec(j).clean((float)x);
    }
    checkpoint();params.recall(snap,true);
    for(int key:{id::voiceRange,id::stabilizer})params.set(key,snap[key]);
    {ScopedLock l(names);user=f.getFileNameWithoutExtension();custom=true;}
    ++revision;return {};
}
String Processor::removeUser(int i){
    if(!isPositiveAndBelow(i,int(users.size())))return "Preset no longer exists.";
    const auto f=users[i];
    if(f.getParentDirectory()!=userDirectory||!f.hasFileExtension("lgtpreset")||!f.moveToTrash())
        return "Could not move this user preset to the "+trashName()+".";
    if(f.getFileNameWithoutExtension()==userName())custom=false;
    rescan();++revision;return {};
}
}

