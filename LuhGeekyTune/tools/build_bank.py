"""Rebuild the embedded presets using the archived SongBPM/Deezer table. All parameter units are native."""
import json, csv, math
from pathlib import Path
from collections import Counter
src = Path(__file__).resolve().parents[1] / 'resources/presets'
out=[]
def add(cat, name, desc, values):
    assert not any(p['category']==cat and p['name']==name for p in out)
    values={k:round(v,4) for k,v in values.items()}
    out.append(dict(category=cat,name=name,description=desc,values=values))
# Start each signature with a neutral chromatic map for recording.
def signature(name,desc,**changes):
    v=dict(keyRoot=0,scale=0,lowCutHz=75,comp=.27,deEss=.3,presenceDb=1.4,airDb=1.8,reverbMix=.06,grip=.32,clarity=.85)
    v.update(changes)
    add("Geeky",name,desc,v)
signature("Geeky Lead","Fast tuning with a short room. Choose the song key and scale to lock in.",speedMs=4,sustain=.2,drive=0,reverbMix=.045)
signature("No Gravity","Weightless double with a bright tail and high answer.",speedMs=7,amount=.96,doubleAmount=.24,throwPitch=12,throwMix=.18,reverbMix=.22,reverbSize=.71,outputDb=-2.8)
signature("Straight In","No ambience. Tight pitch for punching in on a fast verse.",speedMs=0,grip=.48,comp=.18,reverbMix=0,clarity=1)
signature("Skin","Let scoops through and keep vibrato at the end of lines.",speedMs=42,amount=.76,sustain=-.52,flex=.38,grip=.6,comp=.14)
signature("Hollow Moon","Dark low harmony with a late stereo answer.",speedMs=11,octDownLevel=.29,harm2Level=.15,delayMix=.14,delayDivision=8,outputDb=-3.5,formantSemis=-1.6,grip=.45)
signature("Sugar Rush","Bright spring slides and a skipping double.",speedMs=2,springAmount=.53,doubleAmount=.28,throwPitch=7,throwMix=.21,outputDb=-3.2,grip=.14)
signature("Night Drive","Pitched telephone repeats on a pulsing bed.",speedMs=1,filterMix=.52,filterCutoffHz=1650,panDepth=.24,throwMix=.29,throwPitch=-7,drive=.16)
signature("Top Floor","Polished chorus with a wide upper third.",speedMs=14,harm1Level=.22,doubleAmount=.34,width=1.2,reverbMix=.17,outputDb=-3.8)
signature("Ghost Text","The next line drops an octave. Leave a pause between lines.",speedMs=3,switchMode=2,altShift=-12,altLayer=.08,altTone=-3,delayMix=.19,outputDb=-2.2)
signature("Slow Motion Glass","Soft detuned layers around a moving synth voice.",speedMs=25,amount=.91,crowd=.25,vocoder=.27,delayMix=.15,reverbMix=.18,outputDb=-4.7)
signature("After Hours","Soft bends, low mids and a long dark room.",speedMs=28,amount=.85,sustain=-.37,bodyDb=1.4,reverbMix=.26,reverbDamping=.75,reverbSize=.84,grip=.51,outputDb=-1.2)
styles=[
 ('Clean Take','Transparent lead with room to glide. Set your key or choose Beat Lock.',dict(speedMs=24,amount=.87,sustain=-.25,flex=.10,comp=.21,deEss=.22,airDb=1.4,presenceDb=1.2,lowCutHz=72,reverbMix=.035,scale=0,keyRoot=0)),
 ('Laser Lead','Hard lock with dry consonants and a tight slap.',dict(speedMs=0,delayMix=.055,delayDivision=2,drive=.105,reverbMix=.065)),
 ('Velvet Hook','Two drifting takes and a soft quarter-note tail.',dict(speedMs=12,sustain=-.16,doubleAmount=.36,delayMix=.14,delayDivision=8,reverbMix=.21,airDb=3.5,outputDb=-2.5)),
 ('Pure Tune','Pitch correction alone. Set Amount to zero for a delayed null check.',dict(speedMs=0,comp=0,deEss=0,lowCutHz=20,airDb=0,presenceDb=0,reverbMix=0,safetyClip=0)),
 ('Dark 2093','Low octave, warm saturation and a dim hall.',dict(speedMs=4,formantSemis=-2.4,octDownLevel=.4,bodyDb=2,drive=.23,reverbSize=.77,outputDb=-3)),
 ('Front Row','Live monitoring. The fast path follows pitch with the formants.',dict(live=1,speedMs=8,amount=.97,comp=.25,reverbMix=.045,lowCutHz=76,scale=0)),
 ('Soft Landing','Slow correction keeps scoops and held-note motion.',dict(speedMs=91,amount=.72,sustain=-.55,flex=.23,reverbMix=.08,scale=0)),
 ('MIDI Solo','Hold MIDI notes to steer pitch with a 45 ms glide.',dict(midiMode=2,glideMs=45,doubleAmount=.18,delayMix=.11)),
 ('Sidechain Choir','Send the instrumental to Beat and let chord hints guide the lead.',dict(keyMode=1,chordLock=1,harm1Level=.18,harm2Level=.14,doubleAmount=.18,outputDb=-2.5))]
for name,d,v in styles:add('Leads',name,d,v)
eras={}
# speed, color, double, grit, hall, delay, sub
for name,profile in [
 ('Alivë',(8,-.45,.11,.13,.10,.095,.04)),('4L',(2,.1,.16,.17,.08,.075,.03)),
 ('Trëndi',(4,.75,.22,.085,.12,.095,.0)),('Up 2 Më',(3,.32,.19,.115,.14,.12,.05)),
 ('2 Alivë',(1,-.35,.24,.155,.115,.13,.09)),('Geëk Pack',(-1,.48,.3,.18,.14,.16,.08)),
 ('Lyfë',(5,-.72,.24,.12,.16,.145,.11)),('AftërLyfe',(6,-1.1,.17,.14,.215,.135,.17)),
 ('2093',(1,-1.65,.24,.22,.25,.15,.2)),('2093 P2',(0,-1.1,.33,.17,.235,.19,.14)),
 ('LYFESTYLE',(-2,-.7,.2,.27,.12,.105,.12)),('Dangerous Summer',(5,.55,.31,.09,.17,.125,.02)),
 ('ADL · A Dangerous Lyfe',(2,-.92,.22,.2,.165,.16,.14)),('ADL · A Dangerous Love',(18,.25,.28,.05,.23,.14,.03)),
 ('Cocoon',(10,-.2,.37,.08,.205,.125,.06))]:
    speed,color,dub,grit,room,echo,sub=profile
    values=dict(speedMs=speed,formantSemis=color,doubleAmount=dub,drive=grit,reverbMix=room,
                reverbSize=.32+room*1.25,delayMix=echo,octDownLevel=sub,outputDb=-1.6-5*dub-4*sub,delayDivision=6,throwMix=.065)
    eras[name]=values
    add('Eras',name,'Original release-inspired lead. Beat Lock follows the instrumental or your voice.',dict(values,keyMode=1))
# Hand-assigned in album order. Each gesture changes a different part of the vocal arrangement.
gestures={
 'F':('Forward',dict(presenceDb=3.3,reverbPredelayMs=36,delayFeedback=.22)),
 'D':('Shadow',dict(octDownLevel=.27,octDownFormant=-3.4,bodyDb=1.7)),
 'S':('Skip',dict(throwPitch=7,throwMix=.17,springAmount=.31)),
 'W':('Spread',dict(doubleAmount=.4,doubleWidth=1,width=1.24)),
 'B':('Bounce',dict(springAmount=.48,springRateHz=10,throwPitch=-5,throwMix=.13)),
 'R':('Rasp',dict(driveMode=1,drive=.25,presenceDb=3.6,reverbMix=.075)),
 'H':('Lift',dict(harm1Level=.16,harm1Steps=2,octUpLevel=.06,throwPitch=12)),
 'A':('Drift',dict(vibratoCents=13,vibratoDelayMs=275,sustain=-.36,reverbSize=.74)),
 'P':('Pulse',dict(panDepth=.19,panDivision=6,delayFeedback=.49,throwMix=.16)),
 'L':('Late',dict(throwMix=.24,throwPitch=-12,delayDivision=8,reverbPredelayMs=49)),
 'N':('Close',dict(comp=.35,formantFollow=.14,delayMix=.04,lowCutHz=68)),
 'X':('Switch',dict(switchMode=2,altShift=-5,altColor=-3.2,altLayer=.28,altTone=-2.5)),
 'V':('Glass',dict(vocoder=.23,octUpLevel=.18,throwPitch=12,throwMix=.2,delayFeedback=.42))}
picks=['F A R W N S H B P D W N L S R H F W A B P X',
       'B W D R H F W S B R A P D L F N S H L R D B F H S P A W R',
       'S B N H F R W F D L S P A B W R F D H A',
       'D R W X P S V R L D F B W X D R P N A S L A']
notes='C C# D D# E F F# G G# A A# B'.split()
albums=['Up 2 Më','2 Alivë (Geëk Pack)','4L','AftërLyfe']
with (src/'song_data.tsv').open(encoding='utf8') as f:
    for album,num,title,seconds,key,mode,bpm,mood,energy,dance in csv.reader((l for l in f if not l.startswith('#') and l.strip()),delimiter='\t'):
        a=albums.index(album); n=int(num); bpm=int(bpm)
        era='Geëk Pack' if a==1 and n>20 else '2 Alivë' if a==1 else album
        base=eras[era]; root=key.split('/')[0].replace('♯','#')
        shape,adjust=gestures[picks[a].split()[n-1]]
        e={'low':-1,'average':0,'high':1}[energy]
        m={'neutral':0,'upbeat':1,'exuberant':2,'somber':-1,'melancholic':-2}[mood]
        fast=bpm>=125
        v=dict(base,keyMode=0,keyRoot=notes.index(root),scale=1 if mode=='major' else 2,
          speedMs=max(-4,base['speedMs']-2*e-.65*m+(n%3)*.45),comp=.39+.07*e+.008*(n%7),
          formantSemis=base['formantSemis']+.24*m+.065*((n*7)%9-4),
          reverbMix=base['reverbMix']-.018*m+.006*(n%5),airDb=2.2+.42*m+.13*(n%6),
          delayDivision=(6 if dance.startswith('very') else 5) if fast else (3 if bpm<85 else 4),
          throwDivision=(8 if n%3 else 9) if fast else 5,delayFeedback=.27+.025*(n%6),
          doubleWidth=.68+.035*(n%10),lowCutHz=72+2*(n%11),reverbPredelayMs=round(3750/bpm),
          outputDb=base['outputDb']-1)
        v.update(adjust)
        add(album,title,f"{shape}  /  {root} {mode}  /  {bpm} BPM  /  SongBPM estimate · original settings",v)
assert [sum(p['category']==a for p in out) for a in albums]==[22,29,20,22]
def fx(name,desc,**v):
    base=dict(outputDb=-4,speedMs=1,reverbMix=.155,delayMix=.11,delayDivision=6)
    base.update(v)
    add('Ad-libs',name,desc,base)
fx('Night Shift','A low response on every other phrase.',switchMode=2,altShift=-12,altColor=-4,altLayer=.3,throwMix=.24)
fx('Orbit Riot','Eight scattered voices, fast stereo spins and a dark throw.',crowd=1,panDepth=.78,throwMix=.27,throwPitch=-12,outputDb=-6)
fx('Broken Pager','Band-limited six-bit slices.',filterMix=.92,filterType=1,filterCutoffHz=1500,crushBits=6,crushMix=.73,stutterAmount=.5)
fx('Ghost Choir','Two scale harmonies flutter above a wide double.',harm1Level=.4,harm2Level=.31,harm2Steps=4,doubleAmount=.5,width=1.38,panDepth=.24,outputDb=-6)
fx('Helium Leak','Bright, narrow octave punctuated by tiny repeats.',transpose=12,formantSemis=4.5,stutterDivision=0,stutterAmount=.31,throwMix=.24)
fx('Below Zero','Low formants and suboctave over a tape tail.',octDownLevel=.72,formantSemis=-4.8,drive=.32,filterMix=.7,filterType=0,filterCutoffHz=2800)
fx('2093 Relay','Pitched saw carrier with a bouncing dub.',vocoder=.87,delayMix=.27,delayFeedback=.55,doubleAmount=.21,drive=.15)
fx('Walkie Talkie','Resonant midrange on a crushed telephone line.',filterMix=1,filterCutoffHz=1150,filterResonance=.65,crushMix=.52,crushDownsample=6,drive=.24)
fx('Flip Phone','Pitch jumps up for each phrase ending.',throwPitch=12,throwMix=.54,throwDivision=5,crushMix=.21,octUpLevel=.12)
fx('Warp Gate','Springy note flips with a two-octave sweep.',springAmount=.92,springRateHz=6.7,filterMix=.69,filterType=0,filterLfoDepth=2.4,filterCutoffHz=2700)
fx('Laser Fence','Trance-style sixteenth-note gating.',tremolo=1,panDepth=.98,panDivision=2,drive=.22,delayDivision=3,doubleAmount=.3)
fx('Mirror Ball','Swooping bright texture and a very wide stack.',doubleAmount=.8,width=1.48,octUpLevel=.22,panDepth=.71,panDivision=9)
fx('Deep End','Down five semitones into a long, damped room.',transpose=-5,formantSemis=-3.5,throwPitch=-7,throwMix=.33,reverbMix=.42,reverbSize=.87,reverbDamping=.8)
fx('Packet Loss','Five tiny broken repeats and a bit-reduced tail.',stutterAmount=.65,stutterRepeats=5,stutterDivision=0,crushMix=.56,crushBits=5,delayMix=.19)
fx('Back Seat','Dark harmonies move to the far side of the mix.',harm1Steps=-2,harm2Steps=-4,harm1Level=.43,harm2Level=.32,filterType=0,filterMix=.65,filterCutoffHz=1800,panDepth=.45)
fx('Alien Breath','Thin, sweeping air over two high octaves of color.',octUpLevel=.42,formantSemis=5.2,filterType=2,filterMix=.65,filterLfoDepth=2.6,filterLfoDivision=10)
fx('Radio Swarm','A crowd inside a moving radio filter.',crowd=.86,filterMix=.91,filterCutoffHz=1090,filterResonance=.58,filterLfoDepth=1.5)
fx('Chrome Halo','Bright machine choir and a long diffuse tail.',vocoder=.51,octUpLevel=.21,harm1Level=.23,reverbMix=.39,reverbSize=.88)
fx('Crank Call','Tube drive, filtered repeats, aggressive octave drop.',drive=.36,driveMode=1,throwMix=.4,throwPitch=-12,filterMix=.78,filterCutoffHz=1750)
fx('Crowd Control','Four voices chop in eighth-note triplets.',crowd=.5,stutterAmount=.62,stutterDivision=4,stutterRepeats=2,panDivision=4,panDepth=.58)
fx('Third Eye','An upper third bounces into a fifth.',harm1Level=.52,harm1Steps=2,throwMix=.48,throwPitch=7,throwDivision=6,springAmount=.45)
fx('Reactor','Fuzz and deep robotic vowel bands.',driveMode=2,drive=.31,vocoder=.67,formantSemis=-3.2,octDownLevel=.32,outputDb=-6)
fx('Slow Motion','Heavy, bent note arrivals with a giant hall.',speedMs=122,sustain=-.58,formantSemis=-2.1,reverbSize=.94,reverbMix=.46,delayMix=.25,delayDivision=9)
fx('Floor Shake','Low octave, pitch-following formants and a pulsing gate.',octDownLevel=.65,formantFollow=1,tremolo=1,panDepth=.64,panDivision=5,bodyDb=3)
fx('Swivel','Every second phrase turns bright and expansive.',switchMode=2,altShift=7,altTone=4,altColor=3.6,altLayer=.02,doubleAmount=.38,panDepth=.47)
fx('Pixel Dust','Eight-bit moving fragments above the lead.',crushBits=8,crushMix=.89,crushDownsample=12,transpose=7,stutterAmount=.48,panDepth=.53)
fx('Underpass','Long, slow ping-pong repeats behind the singer.',delayMix=.39,delayFeedback=.67,delayDivision=9,filterMix=.4,filterType=0,filterCutoffHz=2400,octDownLevel=.25)
fx('Elastic','Fast, highly resonant spring into a tiny slap.',springAmount=.97,springRateHz=14,delayDivision=1,delayMix=.24,vibratoCents=35,vibratoDelayMs=70)
fx('Singularity','Low robot and high formants in a shifting stereo field.',transpose=-7,formantSemis=4,vocoder=.71,panDepth=.81,panDivision=8,crushMix=.28)
fx('Takeover','Hold MIDI notes to switch into a low persona.',switchMode=3,altShift=-7,altColor=-5,altLayer=.34,drive=.24,throwMix=.25)
fx('Flashbulb','A short high burst after each line.',throwPitch=12,throwMix=.51,throwDivision=2,filterType=2,filterMix=.38,octUpLevel=.23)
fx('Underwater','Slow moving low-pass with a detuned pair.',filterMix=.96,filterType=0,filterCutoffHz=820,filterLfoDepth=2.2,filterLfoDivision=11,doubleAmount=.62,reverbMix=.32)
fx('Glass Elevator','Two high harmonies and a sweeping echo.',harm1Steps=4,harm2Steps=6,harm1Level=.41,harm2Level=.24,filterMix=.46,filterLfoDepth=2.1,formantSemis=2.7)
fx('Blacklight','High-passed slap repeats on top of a dark core.',filterType=2,filterMix=.56,filterCutoffHz=660,delayMix=.31,delayDivision=2,formantSemis=-3,drive=.19)
fx('Split Screen','Opposing octaves with wide drifting doubles.',octDownLevel=.41,octUpLevel=.45,octDownFormant=-6,octUpFormant=5,doubleAmount=.68,outputDb=-7)
fx('Ringtone','Three triplet repeats through a narrow, resonant line.',stutterAmount=.8,stutterRepeats=3,stutterDivision=1,filterMix=.87,filterCutoffHz=1800,filterResonance=.71,outputDb=-7)
fx('Midnight Echo','A whispered dark stack, then low quarter-note throws.',throwMix=.51,throwPitch=-5,throwDivision=8,formantSemis=-1.8,doubleAmount=.53,airDb=5.2)
fx('Satellite','A rising radio sweep with long stereo tails.',filterMix=.88,filterLfoDepth=2,filterLfoDivision=10,delayMix=.34,delayFeedback=.63,panDepth=.72,panDivision=9)
fx('Hologram','Follow the beat chords with a glassy vocoded harmony.',keyMode=1,chordLock=1,vocoder=.54,harm1Level=.29,harm2Level=.21,delayMix=.24)
fx('Final Lap','A full crowd chops, pans and throws the last syllable up.',crowd=1,stutterAmount=.37,stutterDivision=2,panDepth=.48,throwMix=.29,throwPitch=12,drive=.19,outputDb=-7)
assert len({json.dumps({k:v for k,v in p['values'].items() if k not in ('keyRoot','scale')},sort_keys=True) for p in out})==len(out)
(src/'factory.json').write_text(json.dumps(out,indent=2,ensure_ascii=False)+'\n',encoding='utf8')
print(len(out),ascii(Counter(p['category'] for p in out)))

