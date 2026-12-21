# O•° — Le piano sensible

Prototype Android entièrement natif. Aucun WebView ni navigateur. Le clavier envoie les notes et les pédales par USB MIDI ; le moteur C++ joue un piano acoustique échantillonné et envoie un flux audio stéréo via Oboe. Aucun micro ni capture du piano physique.

## Phase 3 — O•° Noct : écoute comparative
- Android 10+, ARM64/ARMv7, banque de sons incluse (hors ligne).
- Écouter la démo native de 29 s sans MIDI : le moteur utilise la sortie média Android (haut-parleurs ou casque) ou la sortie USB du Clavinova si disponible. La démo s’arrête au premier jeu MIDI, au bouton Arrêter, ou lorsqu’on quitte l’application.
- Brancher le piano USB TO HOST au téléphone avec un câble de données.
- Ouvrir O•°, choisir « Connecter ». Vérifier le port MIDI et le périphérique audio affichés.
- Si le CLP-825 est détecté et que la sortie USB est confirmée, O•° envoie Local Control OFF (CC122). Sinon le bouton d'activation explicite permet de tester après avoir vérifié la bonne sortie.
- Jouer d'abord quelques notes douces puis des accords avec la pédale. « Restaurer le piano » envoie Local Control ON ; si le câble a été arraché, le réglage doit être restauré physiquement (sur CLP-825, maintenir DEMO/SONG + PIANO/VOICE et appuyer sur B3).
- Le diagnostic distingue délai d'injection MIDI→callback, taille du tampon audio et sous-alimentations audio. Aucun de ces chiffres seul ne constitue une mesure touche→haut-parleur. Mesurer celle-ci avec un appareil externe et comparer au jeu direct.

## Construction
`python3 scripts/bank.py` puis `gradle :app:assembleDebug` (JDK 17, SDK 35, NDK 27.0.12077973, CMake 3.22.1, Gradle 8.11.1). GitHub Actions fabrique et publie le prototype. `g++ -std=c++17 -O2 tests/core_test.cpp -o /tmp/core-test && /tmp/core-test app/src/main/assets/piano.bin` teste le DSP indépendamment d'Android.

## Banque Noct
Noct-Salamander Grand Piano V6.3, Chisato Yamauchi, d'après Salamander Grand Piano d'Alexander Holm (Yamaha C5, prises stéréo rapprochées), retuning Hiroharu Narikawa. Licence CC BY 3.0 : https://creativecommons.org/licenses/by/3.0/ . Source : https://www.ir.isas.jaxa.jp/~cyamauch/AccurateSalamander/ . Ce n'est pas une prise de piano feutré physique ni le Schimmel de Joep Beving.
Modifications O•° : 90 régions stéréo (couches 3, 7 et 10), corrections SFZ d'accordage, volume et offset par touche, conversion 44,1 kHz PCM 16 bits, durée maximale 13/10/7 s avec fondu. Une seule couche par note, sélection par vélocité ; égalisation douce, réflexions précoces discrètes et limiteur stéréo en C++. Le manifeste SHA-256 vérifie les échantillons et fichiers sources extraits sélectivement de l'archive V6.3.
Pour générer un aperçu fidèle à l'app : `g++ -std=c++17 -O3 scripts/render_demo.cpp -o /tmp/render-demo && /tmp/render-demo app/src/main/assets/piano.bin /tmp/demo.f32 && ffmpeg -f f32le -ar 48000 -ac 2 -i /tmp/demo.f32 -b:a 256k demo.mp3`.

## Studio — enregistrement et direction artistique
- Une prise MIDI horodatée conserve les notes, vélocités et pédales ; durée maximale 15 minutes. Arrêter ouvre le studio et calcule une première écoute. Une prise interrompue (débranchement, sortie de l'app) est sauvegardée si elle contient des notes.
- La timeline affiche l'enveloppe réelle du master après production et l'activité MIDI avant le premier calcul. Dix intentions ont un effet DSP, appliqué globalement ou sur une fenêtre progressive de ±3 secondes, sans modifier la prise.
- Rendu 48 kHz stéréo hors temps réel, 128 voix, banque Noct partagée en lecture seule, filtres doux, réverbération FDN dédiée (synthétique, pas de convolution de studio mesurée), compression légère et deux passes de mesure/mastering. La cible -16 LUFS est un choix artistique ; la préservation des crêtes prévaut si la cible est inaccessible. Mesure K-weighting avec gating et estimation de crêtes 4x non certifiée. Plafond estimé -1,5 dBTP ; dither et export PCM WAV 24 bits. La préécoute est le même master converti en PCM 16 bits compatible Android.
- Les œuvres et tags restent dans le stockage privé de l'application. Export WAV et sauvegarde JSON (MIDI + tags réimportable) via le sélecteur système. **Sauvegarder avant toute désinstallation** : la signature de prototype peut changer entre APK si les secrets de signature ne sont pas configurés. Démo et jeu direct restent disponibles.
- Limites actuelles : 90 régions / 3 couches du matériau 16 bits précédent, pas encore les résonances et bruits mécaniques supplémentaires, ni l'export FLAC/MP3, ni la composition de l'EP et le mastering d'album. Le WAV 24 bits conserve les calculs du mixage, il ne restitue pas de précision absente des prises source. Validation d'écoute et routage à faire sur matériel.
