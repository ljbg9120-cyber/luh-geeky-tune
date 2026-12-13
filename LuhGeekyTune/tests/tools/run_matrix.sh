#!/usr/bin/env bash
# Robustness matrix for the tuning engine: every config must report underruns=0, late=0,
# finite output, and (for pitch configs) stay locked to the scale.
set -euo pipefail
cd "$(dirname "$0")/../.."
R=./build-tests/render
S=renders/signals
OUT=renders/matrix
mkdir -p "$OUT"
check() { # name, signal, args...
  local name=$1 sig=$2; shift 2
  local json; json=$($R "$S/$sig.wav" "$OUT/$name.wav" "$@")
  local peak; peak=$(python3 -c "import soundfile as sf,numpy as np; y,_=sf.read('$OUT/$name.wav'); print('nan' if not np.isfinite(y).all() else round(float(np.abs(y).max()),3))")
  printf "%-22s %s peak=%s\n" "$name" "$json" "$peak"
}
check hard_minor      sing_offkey key=A scale=minor speed=0
check speed30_sus     sing_offkey key=A scale=minor speed=30 sustain=-0.6
check neg_speed       sing_offkey key=A scale=minor speed=-3
check stabilizer80    sing_offkey key=A scale=minor stab=80
check transpose_up5   sing_offkey key=A scale=minor transpose=5
check transpose_dn12  low_voice   key=A scale=minor transpose=-12
check formant_up3     sing_offkey key=A scale=minor formant=3
check formant_dn4     low_voice   key=A scale=minor formant=-4
check chipmunk        sing_offkey key=A scale=minor transpose=12 follow=1
check layers_oct      sing_offkey key=A scale=minor "layer0=semis=-12;gain=0.6;formant=-2" "layer1=semis=12;gain=0.3;formant=2"
check layers_harm     sing_offkey key=A scale=minor "layer0=steps=2;gain=0.5" "layer1=steps=-3;gain=0.4"
check doubles         sing_offkey key=A scale=minor "layer0=detune=12;delay=18;tdrift=10;drift=6;gain=0.5" "layer1=detune=-12;delay=26;tdrift=10;drift=6;gain=0.5"
check spring          sing_offkey key=A scale=minor spring=0.8
check vibrato         sing_offkey key=A scale=minor vibrato=40
check block1          steady_a3_sharp key=A scale=minor block=1
check block4096       sing_offkey key=A scale=minor block=4096
check minhz60         low_voice   key=A scale=minor minhz=60
check minhz100        sing_offkey key=A scale=minor minhz=100
