# O•° — Le piano sensible

Prototype Android entièrement natif. Aucun WebView ni navigateur. Le clavier envoie les notes et les pédales par USB MIDI ; le moteur C++ rejoue un piano droit échantillonné et envoie un flux audio stéréo via Oboe. Aucun micro ni capture du piano physique.

## Phase 2 — piano droit enrichi : test sur matériel
- Android 10+, ARM64/ARMv7, banque de sons incluse (hors ligne).
- Brancher le piano USB TO HOST au téléphone avec un câble de données.
- Ouvrir O•°, choisir « Connecter ». Vérifier le port MIDI et le périphérique audio affichés.
- Si le CLP-825 est détecté et que la sortie USB est confirmée, O•° envoie Local Control OFF (CC122). Sinon le bouton d'activation explicite permet de tester après avoir vérifié la bonne sortie.
- Jouer d'abord quelques notes douces puis des accords avec la pédale. « Restaurer le piano » envoie Local Control ON ; si le câble a été arraché, le réglage doit être restauré physiquement (sur CLP-825, maintenir DEMO/SONG + PIANO/VOICE et appuyer sur B3).
- Le diagnostic distingue délai d'injection MIDI→callback, taille du tampon audio et sous-alimentations audio. Aucun de ces chiffres seul ne constitue une mesure touche→haut-parleur. Mesurer celle-ci avec un appareil externe et comparer au jeu direct.

## Construction
`python3 scripts/bank.py` puis `gradle :app:assembleDebug` (JDK 17, SDK 35, NDK 27.0.12077973, CMake 3.22.1, Gradle 8.11.1). GitHub Actions fabrique et publie le prototype. `g++ -std=c++17 -O2 tests/core_test.cpp -o /tmp/core-test && /tmp/core-test app/src/main/assets/piano.bin` teste le DSP indépendamment d'Android.

## Banque initiale
Upright Piano KW (Kawai, FreePats, CC0 1.0), enregistré par Gonzalo et Roberto en janvier 2017, courtoisie d'Inma Martínez de Miguel. Version complète 2022-02-21 : 66 régions stéréo, deux couches de vélocité ; feutre, égalisation et réflexions précoces calculés en C++ (pas un échantillonnage de l’instrument de Joep Beving). Source : https://github.com/freepats/upright-piano-KW . Les échantillons proviennent du même piano droit CC0, pas d’un Schimmel feutré original. Le résultat doit encore être validé à l’écoute.
