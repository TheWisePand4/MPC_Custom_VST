# ShimmerVerb 1.0.0 — Math&

Effet stéréo de réverbération shimmer par réseau FDN modulé à 12 lignes, diffusion Hadamard à trois étages, pitch-shifter à deux grains fenêtrés, amortissement, coupe-bas et réinjection plafonnée. Implémentation C++ originale inspirée de principes de conception associés à DuskVerb (Joep Vanlier, MIT), sans reprise de code.

## Commandes MPC Sample

- **Decay** : 0–10 s (défaut 6,7 s; plancher DSP utile 0,3 s; aucune durée >10 s).
- **Tone** : 0–100 %, sombre → clair (défaut 50 %).
- **Mix** : 0–100 % (défaut 58 %).
- **Style** (SHIFT) : Oct Up (+12), Up+5th (+19), Soft Up (léger détune), Dual Oct (+12/+24), Oct Down (−12), Down+5th (−12/−19).
- **Density** (SHIFT) : 0–100 % (défaut 50 %), pilote diffusion et injection shimmer.
- **Reverse** (SHIFT) : sens de balayage des grains inversé.

Réglages fixes compilés : 12 voies, retards ×1, modulation 0,9 ms / 0,26 Hz, diffusion 0,73, damping 8,5 kHz, shelf +0,6 dB, largeur 1,12, crossfeed 0,18, crossfade 99 ms, detune ±0,14 st à 6 Hz, filtres shimmer 8,9/5,8 kHz, plafond feedback 0,31, sortie low-cut 95 Hz. Protections du labo : high-pass feedback 110 Hz, facteur de décroissance grave 0,62, gain RT60 par ligne, shimmer-air +5 dB conceptuellement borné par l’étage de sortie, compensation decay 0,30 et facteur de boucle ×0,99.

Les modes descendants utilisent les ratios `2^(-12/12)=0,5` et `2^(-19/12)≈0,334`; la boucle shimmer est réduite par le plafond 0,31, la compensation de decay, le trim ×0,99 et le coupe-bas grave. Mix de sortie limité par `tanh`.

## Installation MPC Sample

Activer **Dev Enhancements (Beta)** puis **Custom Plug-In Support** dans MIDI Config. Passer la microSD en **SD Card Access**, copier le dossier `Math& - VST - ShimmerVerb` dans `VST2 Plugins` à la racine de la carte, éjecter proprement puis quitter SD Card Access. MPC Sample firmware 1.4.0+ requis.
