#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include <cmath>
#include <cstdio>

namespace
{
int failures = 0;
void check (bool ok, const char* what, double value)
{
    if (! ok) ++failures;
    std::printf ("  [%s] %-52s %.4f\n", ok ? "PASS" : "FAIL", what, value);
    std::fflush (stdout);
}

double polyBlep (double t, double dt)
{
    if (t < dt) { t /= dt; return t + t - t * t - 1.0; }
    if (t > 1.0 - dt) { t = (t - 1.0) / dt; return t * t + t + t + 1.0; }
    return 0.0;
}

/** Same kind of synthetic vowel the Linux tests use (saw source, three formant resonators). */
struct Vowel
{
    double sr, phase = 0.0;
    juce::IIRFilter f1, f2, f3, tilt;
    explicit Vowel (double s) : sr (s)
    {
        f1.setCoefficients (juce::IIRCoefficients::makeBandPass (sr, 700, 6.0));
        f2.setCoefficients (juce::IIRCoefficients::makeBandPass (sr, 1220, 10.0));
        f3.setCoefficients (juce::IIRCoefficients::makeBandPass (sr, 2600, 16.0));
        tilt.setCoefficients (juce::IIRCoefficients::makeLowPass (sr, 320, 0.6));
    }
    float next (double hz)
    {
        const double dt = hz / sr;
        phase += dt; if (phase >= 1.0) phase -= 1.0;
        const float src = tilt.processSingleSampleRaw ((float) (2.0 * phase - 1.0 - polyBlep (phase, dt))) * 4.0f;
        return 0.9f * f1.processSingleSampleRaw (src) + 0.7f * f2.processSingleSampleRaw (src) + 0.35f * f3.processSingleSampleRaw (src);
    }
};

double estimatePitch (const std::vector<float>& x, int start, int len, double sr)
{
    const int minLag = (int) (sr / 1500.0), maxLag = (int) (sr / 60.0);
    std::vector<double> r ((size_t) maxLag + 2, 0.0);
    for (int lag = minLag - 1; lag <= maxLag + 1; ++lag)
    {
        double c = 0, e1 = 0, e2 = 0;
        for (int i = 0; i < len; ++i)
        {
            const double a = x[(size_t) (start + i)], b = x[(size_t) (start + i + lag)];
            c += a * b; e1 += a * a; e2 += b * b;
        }
        r[(size_t) lag] = c / std::sqrt (e1 * e2 + 1e-20);
    }
    double best = -1;
    for (int lag = minLag; lag <= maxLag; ++lag) best = std::max (best, r[(size_t) lag]);
    for (int lag = minLag; lag <= maxLag; ++lag)
        if (r[(size_t) lag] >= 0.92 * best && r[(size_t) lag] >= r[(size_t) lag - 1] && r[(size_t) lag] >= r[(size_t) lag + 1])
        {
            // refine on a multiple of the period for precision
            const double t0 = (double) lag;
            const int k = std::max (1, (int) (1600.0 / t0) / 2 * 2);
            int bl = (int) std::lround (k * t0);
            double bv = -2;
            for (int l2 = bl - 4; l2 <= bl + 4; ++l2)
            {
                double c = 0, e1 = 0, e2 = 0;
                for (int i = 0; i < len; ++i)
                {
                    const double a = x[(size_t) (start + i)], b = x[(size_t) (start + i + l2)];
                    c += a * b; e1 += a * a; e2 += b * b;
                }
                const double v = c / std::sqrt (e1 * e2 + 1e-20);
                if (v > bv) { bv = v; bl = l2; }
            }
            return sr * k / (double) bl;
        }
    return 0.0;
}

juce::AudioProcessorParameter* findParam (juce::AudioPluginInstance& p, const juce::String& name)
{
    for (auto* prm : p.getParameters())
        if (prm->getName (64) == name)
            return prm;
    return nullptr;
}

void setChoice (juce::AudioPluginInstance& p, const juce::String& name, int index, int numChoices)
{
    if (auto* prm = findParam (p, name))
        prm->setValueNotifyingHost ((float) index / (float) (numChoices - 1));
}
} // namespace

int main (int argc, char** argv)
{
    if (argc < 2)
    {
        std::printf ("usage: WinHost <Luh Geeky Tune.vst3 | Luh Geeky Tune.component> [other.vst3]\n");
        return 2;
    }
    juce::ScopedJuceInitialiser_GUI init;
    juce::String target (argv[1]);
   #if ! JUCE_WINDOWS
    // CTest passes the module binary. On macOS and Linux, JUCE hosts expect the bundle folder.
    for (auto f = juce::File::getCurrentWorkingDirectory().getChildFile (target); f.exists() && f != f.getParentDirectory(); f = f.getParentDirectory())
        if (f.isDirectory() && (f.hasFileExtension ("vst3") || f.hasFileExtension ("component")))
        {
            target = f.getFullPathName();
            break;
        }
   #endif
    std::unique_ptr<juce::AudioPluginFormat> format;
   #if JUCE_PLUGINHOST_AU && JUCE_MAC
    // An installed (registered) Audio Unit, as the macOS installer test passes it.
    if (target.endsWithIgnoreCase (".component"))
        format = std::make_unique<juce::AudioUnitPluginFormat>();
   #endif
    if (format == nullptr)
        format = std::make_unique<juce::VST3PluginFormat>();
    auto& vst3 = *format;
    std::printf ("  %s host, %d-bit %s\n", format->getName().toRawUTF8(), (int) sizeof (void*) * 8,
                #if defined (__aarch64__) || defined (_M_ARM64)
                 "ARM64"
                #else
                 "x86-64"
                #endif
                 );
    juce::OwnedArray<juce::PluginDescription> types;
    vst3.findAllTypesForFile (types, target);
    check (types.size() == 1, "plugin description found", types.size());
    if (types.isEmpty())
        return 1;
    std::printf ("  %s by %s, category '%s', %s\n", types[0]->name.toRawUTF8(), types[0]->manufacturerName.toRawUTF8(),
                 types[0]->category.toRawUTF8(), types[0]->isInstrument ? "instrument" : "effect");

    const double sr = 48000.0;
    const int block = 64;
    juce::String error;
    auto plugin = vst3.createInstanceFromDescription (*types[0], sr, block, error);
    check (plugin != nullptr, ("instance created " + error).toRawUTF8(), plugin != nullptr ? 1 : 0);
    if (plugin == nullptr)
        return 1;

    check (types[0]->name=="Luh Geeky Tune","Correct product name",1);
    check (findParam(*plugin,"Note grip")&&findParam(*plugin,"Consonants")&&findParam(*plugin,"Tune only"),"New controls available",3);
    check (plugin->getParameters().size() >= 89, "parameters exposed", plugin->getParameters().size());
    check (plugin->getNumPrograms() == 168, "factory programs exposed", plugin->getNumPrograms());
    std::printf ("  program 0: %s | program 40: %s\n", plugin->getProgramName (0).toRawUTF8(), plugin->getProgramName (40).toRawUTF8());
    check (plugin->acceptsMidi(), "accepts MIDI (target notes)", plugin->acceptsMidi() ? 1 : 0);

    // Stereo in/out + stereo sidechain.
    auto layout = plugin->getBusesLayout();
    std::printf ("  buses: %d in, %d out\n", layout.inputBuses.size(), layout.outputBuses.size());
    plugin->prepareToPlay (sr, block);
    check (plugin->getLatencySamples() == 96, "Default Live PDC at 48 kHz / 64 frames", plugin->getLatencySamples());
    {
        juce::AudioBuffer<float> impulse(std::max(plugin->getTotalNumInputChannels(),plugin->getTotalNumOutputChannels()),block);
        juce::MidiBuffer events;
        auto measure=[&](bool filtered){
        float peak=0; int index=-1,first=-1;
        for(int j=0;j<16;++j){
            impulse.clear();
            if(j==0)for(int c=0;c<2;++c)impulse.setSample(c,0,.15f);
            plugin->processBlock(impulse,events);
            for(int i=0;i<block;++i){
                float magnitude=std::abs(impulse.getSample(0,i));
                if(first<0 && magnitude>1.e-5f) first=j*block+i;
                if(magnitude>peak){peak=magnitude; index=j*block+i;}
            }
        }
        check(first==96,filtered?"Active default lead onset (samples)":"Lead onset with de-esser off (samples)",first);
        // The LR4 de-esser has a frequency-dependent phase response.
        check(peak>.05f && index==(filtered?97:96),filtered?"Default impulse peak with LR4 filter (samples)":"Lead impulse peak with de-esser off (samples)",index);
        };
        measure(true);
        if(auto* a=findParam(*plugin,"De-ess"))a->setValueNotifyingHost(0.f);
        plugin->releaseResources(); plugin->prepareToPlay(sr,block);
        for(int i=0;i<20;++i){impulse.clear();plugin->processBlock(impulse,events);}
        measure(false);
    }


    check(plugin->getProgramName(0)=="Geeky Lead","factory order",plugin->getCurrentProgram());
    check(layout.inputBuses.size()==2,"main + Beat sidechain",layout.inputBuses.size());
    setChoice(*plugin,"Key",0,12);
    setChoice(*plugin,"Scale",1,16);
    for(auto* name: {"Speed","Amount","Flex","Sustain","Reverb","Comp","De-ess"}){
        auto* a=findParam(*plugin,name);
        check(a!=nullptr,name,a!=nullptr);
        if(a)a->setValueNotifyingHost(juce::String(name)=="Speed"?a->getValueForText("0 ms"):
             juce::String(name)=="Amount"?1.f:juce::String(name)=="Sustain"?.5f:0.f);
    }

    Vowel v (sr);
    const double inHz = 220.0 * std::pow (2.0, 38.0 / 1200.0);
    const int total = (int) (sr * 3.0);
    std::vector<float> out ((size_t) total);
    const int numCh = std::max (plugin->getTotalNumInputChannels(), plugin->getTotalNumOutputChannels());
    juce::AudioBuffer<float> buffer (numCh, block);
    juce::MidiBuffer midi;
    bool finite = true;
    for (int pos = 0; pos + block <= total; pos += block)
    {
        buffer.clear();
        for (int i = 0; i < block; ++i)
        {
            const float s = 0.3f * v.next (inHz);
            buffer.setSample (0, i, s);
            if (numCh > 1) buffer.setSample (1, i, s);
        }
        plugin->processBlock (buffer, midi);
        for (int i = 0; i < block; ++i)
        {
            out[(size_t) (pos + i)] = buffer.getSample (0, i);
            finite &= std::isfinite (buffer.getSample (0, i));
        }
    }
    check (finite, "output finite", finite ? 1 : 0);
    const double outHz = estimatePitch (out, (int) (1.5 * sr), 8192, sr);
    const double cents = 1200.0 * std::log2 (std::max (1.0, outHz) / 220.0);
    check (std::abs (cents) < 3.0, "Hard-tunes A3+38c to A3 (cents)", cents);

    // State round trip into a second instance.
    juce::MemoryBlock state;
    plugin->getStateInformation (state);
    auto second = vst3.createInstanceFromDescription (*types[0], sr, block, error);
    check (second != nullptr, "second instance created", second != nullptr ? 1 : 0);
    if (second != nullptr)
    {
        second->setStateInformation (state.getData(), (int) state.getSize());
        int mismatches = 0;
        for (int i = 0; i < plugin->getParameters().size(); ++i)
            if (std::abs (plugin->getParameters()[i]->getValue() - second->getParameters()[i]->getValue()) > 1.0e-4f)
                ++mismatches;
        check (mismatches == 0, "state round-trip parameter mismatches", mismatches);
    }


    check(plugin->hasEditor(),"editor advertised",plugin->hasEditor());
    {
        std::unique_ptr<juce::AudioProcessorEditor> editor(plugin->createEditorIfNeeded());
        check(editor!=nullptr,("real "+format->getName()+" editor opens").toRawUTF8(),editor!=nullptr);
        if(editor) {
            std::printf("  editor %dx%d\n",editor->getWidth(),editor->getHeight());
            juce::MessageManager::getInstance()->runDispatchLoopUntil(120);
        }
        editor.reset();
        check(plugin->getActiveEditor()==nullptr,"editor closed cleanly",plugin->getActiveEditor()==nullptr);
    }
    plugin->releaseResources();
    auto switchMode=[&](const char* name,int val,int num){
        setChoice(*plugin,name,val,num);
        plugin->prepareToPlay(sr,block);
        for(int i=0;i<3;i++){buffer.clear();plugin->processBlock(buffer,midi);}
        juce::MessageManager::getInstance()->runDispatchLoopUntil(240);
        return plugin->getLatencySamples();
    };
    int delay=switchMode("Engine",0,2);
    check(delay==2218,"Studio latency, Mid range",delay);
    plugin->releaseResources();
    delay=switchMode("Engine",1,2);
    check(delay==96,"Live latency 2 ms including drive",delay);
    plugin->releaseResources();
    check(findParam(*plugin,"Mode")!=nullptr,"Reverb routing available",findParam(*plugin,"Mode")!=nullptr);
    check(plugin->getTailLengthSeconds()>=11.99,"Advertised tail length in seconds",plugin->getTailLengthSeconds());
    for(int mode:{1,2}){
        delay=switchMode("Mode",mode,3);
        check(delay==0,mode==1?"Post reverb latency":"Wet return latency",delay);
        if(auto* a=findParam(*plugin,"Reverb"))a->setValueNotifyingHost(.36f);
        if(auto* a=findParam(*plugin,"Room size"))a->setValueNotifyingHost(.84f);
        double initial=0,early=0,late=0;
        bool safe=true;
        juce::Random noise(182);
        for(int pos=0;pos<96000;pos+=block){
            buffer.clear();
            for(int i=0;i<block && pos+i<16000;++i){
                float val=pos+i==0?.32f:juce::jlimit(-.4f,.4f,2.f*noise.nextFloat()-1.f);
                buffer.setSample(0,i,val);buffer.setSample(1,i,val);
            }
            if(pos==16000)if(auto* a=findParam(*plugin,"Reverb"))a->setValueNotifyingHost(0.f);
            plugin->processBlock(buffer,midi);
            if(pos==0)initial=buffer.getSample(0,0);
            for(int i=0;i<block;++i){
                double y=buffer.getSample(0,i);
                safe &= std::isfinite(y)&&std::abs(y)<=1.0;
                if(pos+i>=24000 && pos+i<36000)early+=y*y;
                if(pos+i>=72000 && pos+i<84000)late+=y*y;
            }
        }
        check(std::abs(initial-(mode==1?.32:0.))<1e-6,mode==1?"Post reverb passes dry at sample zero":"Wet return has zero dry bleed",initial);
        check(safe && early>late && late>1e-7,"Decaying tail after gate and send close (late dBFS)",10*std::log10(std::max(1e-22,late)/12000));
        plugin->releaseResources();
    }
    // Ensure the two products can load side by side.
    if(argc>=3){
        juce::OwnedArray<juce::PluginDescription> legacy;
        juce::VST3PluginFormat other;
        other.findAllTypesForFile(legacy,juce::String(argv[2]));
        check(legacy.size()==1,"YeatTune scanned for coexistence test",legacy.size());
        if(!legacy.isEmpty()){
            auto prior=other.createInstanceFromDescription(*legacy[0],sr,block,error);
            check(prior!=nullptr && legacy[0]->uniqueId!=types[0]->uniqueId && legacy[0]->name!=types[0]->name,
                  "Independent VST3 identities, both instances loaded",prior!=nullptr);
        }
    }
    std::printf("%s (%d failures)\n",failures==0?"ALL PASSED":"FAILURES",failures);
    return failures==0?0:1;
}
