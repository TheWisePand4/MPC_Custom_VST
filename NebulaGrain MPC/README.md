# Nebula Grains 1.2.0

Effet granulaire stéréo pour MPC VST2 / MPC Sample Knob FX. Il capture jusqu’à deux secondes d’entrée stéréo, joue un nuage de grains fenêtrés et chevauchés, transpose par demi-tons, répartit chaque grain dans le champ stéréo, et propose feedback, Freeze et une réverbération diffuse légère. Le wet provient d’un ensemble de lectures granulaires, non d’un tap de retard fixe.

## Paramètres et compatibilité

Ordre permanent : Output (param 0), Position (1), Size (2), Pitch (3), Density (4), Texture (5), Mix (6, id interne `blend`), Spread (7), Feedback (8), Reverb (9), Freeze (10), Low CPU (11). MPC Sample : knobs 1–3 Position/Size/Pitch; SHIFT 1–3 Density/Texture/Mix. L’UID `NbGr` et les identifiants de paramètres sont conservés.

- **Position** est le centre temporel moyen des départs de grains. 0–<50% sélectionne, par tranches de 5%, 1/16, 1/8T, 1/8, 1/8., 1/4, 1/4., 1/2, 1/2., 1 mesure et 2 mesures. Le tempo hôte est utilisé, avec repli à 120 BPM. 50–100% donne 1–2000 ms. Le centre est lissé échantillon par échantillon et limité à la mémoire circulaire de 2 s.
- **Texture** disperse chaque début indépendamment autour du centre jusqu’à ±50% de Size à 100%; elle fait aussi varier légèrement la taille et la forme de fenêtre. À 0%, la dispersion de position est nulle.
- **Density** contrôle le débit de grains (2–60 grains/s). Taille et densité agissent ensemble sur le chevauchement. Pitch est arrondi/clampé en demi-tons entiers −24…+24.
- Freeze interrompt l’écriture du tampon; la lecture des grains continue. Low CPU limite le nombre simultané de grains à 24 au lieu de 56.

Les valeurs des programmes intégrés se trouvent dans `Nebula Grains - Presets.txt`. Le banc `NebulaGrains-test.html` comprend un réglage BPM, les mêmes valeurs de programme et une logique DSP miroir destinée à l’écoute rapide.

## Compilation et limites de validation

Les bibliothèques MPC sont compilées avec Zig pour ARM32 et ARM64. Un build natif et `native_abi_test.cpp` servent aux vérifications DSP locales. Aucune validation sur matériel MPC n’est revendiquée.

## Installation

Copiez le dossier complet `MPC SDK Examples - VST - Nebula Grains` dans `VST2 Plugins` d’un lecteur MPC. MPC standalone : MPC OS 3.10.1+ et activer Enhancements (Beta) / External Plugin Support. MPC Sample Knob FX : firmware 1.4.0+; activer Dev Enhancements (Beta) puis Custom Plug-In Support dans MIDI Config et installer via carte microSD en mode SD Card Access.

## Crédits et licence

DSP granulaire indépendant inspiré des concepts de Mutable Instruments Clouds; pas de code Clouds incorporé. Les sources Clouds de référence sont sous MIT. En-têtes SDK sous MIT. Voir `NOTICE.txt`.
