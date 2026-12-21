# O•° — Le piano sensible

Réveillez l’âme sensible de votre piano transnumérique.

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
`python3 scripts/osiris.py`, `python3 scripts/mechanics.py` puis `gradle :app:assembleDebug` (JDK 17, SDK 35, NDK 27.0.12077973, CMake 3.22.1, Gradle 8.11.1). GitHub Actions fabrique et publie le prototype. `g++ -std=c++17 -O2 tests/core_test.cpp -o /tmp/core-test && /tmp/core-test app/src/main/assets/piano.bin` teste le DSP indépendamment d'Android. `g++ -std=c++17 -O3 tests/acoustic_test.cpp -o /tmp/acoustic-test && /tmp/acoustic-test app/src/main/assets/piano.bin app/src/main/assets/mechanics.bin` mesure le réalisme acoustique sur le signal produit (dynamique, timbre, résonances, feutre, bruits d'action, variation, profondeur, relâchement). `g++ -std=c++17 -O3 tests/perf_test.cpp -o /tmp/perf-test && /tmp/perf-test app/src/main/assets/piano.bin app/src/main/assets/mechanics.bin` vérifie que le callback n'alloue rien, que son coût reste borné aux deux fréquences et que la queue d'un long silence ne coûte pas plus cher qu'une note tenue.

## Banque Osiris
Osiris Piano (bêta 0.925), Versilian Studios et Karoryfer Samples. Licence CC0 1.0 : https://creativecommons.org/publicdomain/zero/1.0/ . Source : https://sample.cloud/packs/osiris-piano , dépôt https://github.com/sfzinstruments/Osiris_Piano , commit épinglé 18c6afc. Ce n'est pas le Schimmel de Joep Beving.

Le paquet contient trois perspectives de micro, quatre variantes (avec ou sans cordes sympathiques, avec ou sans bruit) et deux programmes. Le programme « Warm » n'est pas une autre prise : comparé au programme « Natural », il ne change que la table de correspondance, en abandonnant les deux enregistrements les plus graves (A0 et B0 sont alors étirés depuis C1). Ce n'est pas une matière plus chaude, c'est deux notes de moins ; la chaleur vient de la banque elle-même et du moteur, pas de cette variante. C'est le programme Warm qui est lu, parce qu'il est celui que la bibliothèque met en avant, et le pipeline lit le SFZ au lieu de coder les touches en dur.

Choix mesurés, pas supposés :
- **Micro A.** Les trois perspectives sont corrélées à 0,28 (A), 0,85 (B) et 0,02 (C) entre canaux. B est presque mono, C est entièrement décorrélée ; A garde une largeur naturelle et reste compatible mono. Leurs corrections d'accordage dans le SFZ diffèrent de 17 cents, donc les sommer filtrerait en peigne au lieu d'élargir.
- **Deux couches**, coupées là où la bibliothèque les coupe, à la vélocité 64. Le format de banque déclare désormais son nombre de couches et ses seuils : le moteur ne connaît plus la disposition d'une bibliothèque en particulier.
- **48 kHz**, la fréquence d'enregistrement : chaque prise est conservée telle quelle, sans rééchantillonnage hors ligne.
- **Accordage mesuré, pas supposé.** La fréquence fondamentale de chaque prise est estimée, comparée au tempérament égal, et l'écart est stocké : l'instrument garde son étirement d'octaves réel. Une estimation au-delà du demi-ton est rejetée (mesure ratée, pas accordage).
- **Les deux prises d'une même note sont appariées.** Dans la bibliothèque, la prise forte n'est pas toujours la plus claire : à C6 elle est 12 % plus sombre que la prise douce, à C1 7 % plus sombre. Comme le moteur ne joue qu'une prise à la fois, cet écart serait un palier audible à la vélocité 64 — le piano s'assombrirait quand on appuie plus fort. Chaque paire est égalisée par une étagère au-dessus de 1,5 kHz sur la prise forte seule (6 dB au maximum), jusqu'à ce qu'un coup plus fort soit au moins aussi clair. Aucun niveau n'est touché par cette étape.
- **Niveaux.** Les deux prises d'une note sont ramenées à une même cible, et chaque note à une courbe de registre lissée, à 70 % de l'écart et 6 dB au maximum : le grave reste plus fort que l'aigu, deux notes voisines restent différentes, et la dynamique du geste vient de la courbe de vélocité du moteur, écrite pour des prises de même niveau.
- **Un seul gain pour toute la banque**, qui place la prise la plus forte à −3 dBFS. Les prises montent près de la pleine échelle et le moteur visait son propre plafond : sur la banque précédente, une seule note à la vélocité 127 culminait à 0,7758 pour un plafond de 0,78, donc le limiteur travaillait déjà sur une note isolée. Le plafond est désormais laissé aux accords qui en ont besoin ; l'export Studio mesure −5,4 dBTP au lieu de 0.
- **Silences de tête retirés** (sous −60 dB, 100 ms au maximum), **queues longues coupées** à 13/10/7 s selon le registre avec un fondu de 0,65 s. Les 103 prises occupent 153 Mo à 48 kHz, contre 137 Mo pour les 90 prises 44,1 kHz de la banque précédente.

Le pipeline (`scripts/osiris.py`) ne télécharge que les 103 prises utiles, pas les 437 Mo du dépôt, et vérifie chacune contre un SHA-256 épinglé (`scripts/osiris-manifest.json`). La lecture reste interpolée par le sinc fenêtré Blackman à huit points : la banque est en 48 kHz comme la sortie, mais chaque voix est désaccordée de ±0,035 % et la plupart des touches sont étirées depuis une prise voisine, donc l'interpolateur est toujours dans le chemin. La banque précédente reste reconstructible par `scripts/bank.py` dans l'historique Git ; elle n'est plus embarquée.

Pour générer un aperçu fidèle à l'app : `g++ -std=c++17 -O3 scripts/render_demo.cpp -o /tmp/render-demo && /tmp/render-demo app/src/main/assets/piano.bin /tmp/demo.f32 app/src/main/assets/mechanics.bin && ffmpeg -f f32le -ar 48000 -ac 2 -i /tmp/demo.f32 -b:a 256k demo.mp3`.

## Comparaison mesurée avec la banque précédente
Même phrase de démonstration, même moteur, même version du format de banque, rendue par `scripts/render_demo.cpp` avec l'une puis l'autre banque, puis égalisée en sonie avant comparaison (`loudnorm`, cible −20 LUFS) :

| | Noct-Salamander | Osiris |
|---|---|---|
| sonie mesurée | −21,0 LUFS | −20,8 LUFS |
| crête vraie à sonie égale | −6,5 dBTP | −4,6 dBTP |
| plage de sonie (LRA) | 11,7 LU | 14,7 LU |
| centroïde spectral | 374 Hz | 173 Hz |
| part d'énergie au-dessus de 1 kHz | 1,12 % | 0,06 % |
| part au-dessus de 1 kHz, prise de C4 | 6,97 % | 0,03 % |

Deux choses en ressortent, et la seconde compte plus que la première.

À sonie égale, Osiris porte 1,9 dB de crête vraie de plus et 3 LU de plage de sonie de plus : le geste a plus de relief, ce qui était demandé.

Mais Osiris est **beaucoup plus sombre**, et ce n'est pas le moteur : c'est l'enregistrement. Mesuré sur les prises brutes des trois perspectives, une note de C4 n'a presque rien au-dessus de 1 kHz (0,04 % de l'énergie en micro A, 0,11 % en B, 0,47 % en C) là où la banque précédente en avait 7 %. L'étagement de présence du moteur ajoute au plus 6 dB au-dessus de 1,2 kHz à la vélocité maximale ; il ne peut pas inventer ce que la prise ne contient pas. C'est cohérent avec une intention de piano feutré, doux et intime, et c'est un changement de caractère considérable par rapport à la banque précédente. Ce que le moteur peut encore faire pour ouvrir le milieu du clavier, sans mentir sur la source : rien de crédible. Le choix honnête est de le dire et de laisser l'oreille trancher.

## Latence et coût du callback
Le chemin sec ne subit qu'un seul retard : les 64 échantillons de look-ahead du limiteur, soit 1,33 ms à 48 kHz. La pièce, les réflexions précoces et les grains sont tous du côté humide ; l'export Studio court-circuite le limiteur et n'a donc aucun retard de ce type. Le reste de la latence vient du tampon Oboe et du matériel, pas du calcul.

Le tampon démarre à deux bursts, ce qui est sûr partout, puis tente d'atteindre un burst — environ quatre millisecondes de moins entre la touche et le son — seulement après une période sans underrun. Chaque tentative ratée double l'attente avant la suivante, si bien qu'un appareil qui ne tient pas un burst se stabilise à deux au lieu d'osciller. Le programme est en mode LowLatency, exclusif si possible, en flottant stéréo.

Mesuré sur la machine de référence, à 48 kHz, par trame de 256 échantillons, avant puis après le travail de cette passe :

| | avant | après |
|---|---|---|
| chaîne à l'arrêt (aucune note) | 414 ns | 261 ns |
| 64 voix | 3,91 µs | 3,79 µs |

Le coût des 64 voix ne bouge presque pas (3 %) : à cette polyphonie c'est le travail des voix qui domine, et il n'a pas été touché — même interpolation, même filtrage. Le gain est sur ce qui tourne même quand personne ne joue, et c'est cette part qui décide si un téléphone tient le fil ou s'il faut élargir le tampon. `Room::setDepth` appelait `retune()` à chaque échantillon, soit huit `std::pow` et deux exponentielles pour une valeur qui converge en mille échantillons — il ne retune plus que sur un changement réel. Le limiteur balayait sa ligne de look-ahead entière à chaque échantillon ; un arbre de maxima le remplace, six comparaisons à l'écriture et une lecture. Les dénormaux sont écrasés une fois par flux (FTZ/DAZ sur x86, FZ sur ARM64).

Deux pistes ont été mesurées puis **écartées** : une porte de silence sur le FDN rendait la veille 37 % moins chère mais coûtait 1 % pendant le jeu, et la compensation de la perte d'aigu du sinc aggravait l'erreur à 15 kHz. Une liste compacte des voix actives n'apporterait rien : le balayage des emplacements morts est prédit par le processeur et ne coûte rien de mesurable.

Ce qui reste à vérifier sur un téléphone et un piano physique : la latence perçue réelle (tampon + sortie USB ou casque), le temps de calcul par callback sur un cœur ARM milieu de gamme, et la stabilité du buffer adaptatif sur les appareils qui changent de fréquence. Les chiffres ci-dessus viennent d'un serveur x86 ; un téléphone est plusieurs fois plus lent, et c'est précisément pourquoi le seuil du test de charge est fixé à trois fois le temps réel.

## Studio — enregistrement et direction artistique
- Une prise MIDI horodatée conserve les notes, vélocités et pédales ; durée maximale 15 minutes. Arrêter ouvre le studio et calcule une première écoute. Une prise interrompue (débranchement, sortie de l'app) est sauvegardée si elle contient des notes.
- La timeline affiche l'enveloppe réelle du master après production et l'activité MIDI avant le premier calcul. Dix intentions ont un effet DSP, appliqué globalement ou sur une fenêtre progressive de ±3 secondes, sans modifier la prise.
- Rendu 48 kHz stéréo hors temps réel, 128 voix, banque Noct partagée en lecture seule, filtres doux, réverbération FDN dédiée (synthétique, pas de convolution de studio mesurée), compression légère et deux passes de mesure/mastering. La cible -16 LUFS est un choix artistique ; la préservation des crêtes prévaut si la cible est inaccessible. Mesure K-weighting avec gating et estimation de crêtes 4x non certifiée. Plafond estimé -3 dBTP ; dither et export PCM WAV 24 bits. La préécoute est le même master converti en PCM 16 bits compatible Android.
- Les œuvres et tags restent dans le stockage privé de l'application. Export WAV 16 bits compatible (exactement le fichier de préécoute) ou WAV 24 bits studio et sauvegarde JSON (MIDI + tags réimportable) via le sélecteur système. **Sauvegarder avant toute désinstallation** : la signature de prototype peut changer entre APK si les secrets de signature ne sont pas configurés. Démo et jeu direct restent disponibles.
- Limites actuelles : 90 régions / 3 couches du matériau 16 bits précédent, pas encore de captation d’un vrai piano droit feutré, ni l’export FLAC/MP3, ni la composition de l'EP et le mastering d'album. Le WAV 24 bits conserve les calculs du mixage, il ne restitue pas de précision absente des prises source. Validation d'écoute et routage à faire sur matériel.


## Matière & mouvement
- 161 prises Noct originales : 88 retours de touches/marteaux, 69 fins de cordes amorties en trois dynamiques, quatre bruits de pédale (deux variantes par direction). Les gestes MIDI déclenchent les bruitages, indépendamment de la tenue des cordes. L'enfoncement de la touche ajoute son propre butée, tirée de ces mêmes prises et abaissée : un petit bruit d'action avant que la corde parle, plus présent dans le grave. Le demi-pédalage dépend des valeurs CC64 transmises par le clavier et fait glisser le feutre sur les cordes. La vitesse de relâchement d'une touche (vélocité de note-off) décale la pose de l'étouffoir : une touche levée lentement laisse la corde chanter un peu plus longtemps.
- Résonances sympathiques : huit cordes modélisées par ligne à retard filtrée, accordées à l'octave et à la douzième de chaque note tenue, jamais sur une note déjà jouée. Leur amortissement suit la pédale (environ 2,6 s pédale enfoncée, 0,09 s relâchée), leur accord suit le diapason, et la boucle compense le retard de phase du filtre pour rester juste. Le niveau reste borné : un accord de huit notes tenues 20 s ne dépasse pas 0,12 de crête, et la banque ne s'auto-alimente jamais. Les queues de cordes enregistrées restent employées à l'attaque ; la banque, elle, prolonge le son.
- Vélocité : une seule prise à la fois, sans fondu entre couches — additionner deux prises de la même corde annule les partiels dont les phases divergent, ce qui s'entend plus que le raccord qu'on voulait lisser. La continuité vient du voicing : filtre de hauteur et de brillance piloté par la vélocité, attaque et niveau. La plage musicale couvre environ 24 dB entre pp et ff (mesuré sur le signal), contre 18 dB auparavant. La frontière entre prises est tirée au hasard sur ±1,5 unité de vélocité : le même dynamic ne tombe plus toujours sur la même prise. Mesure : douze frappes identiques à la vélocité 86 donnent 1,6 % d'écart de timbre sans ce tirage, 11,6 % avec. La pédale douce abaisse la vélocité effective, donc change aussi de prise et de brillance, et réduit la seconde corde : une una corda frappe deux cordes sur trois.
- Piano principal plus ouvert et attaque moins filtrée, grave préservé. La mécanique se dose dans « Matière & mouvement ».
- Étage de sortie : les voix sommaient bien au-dessus de la pleine échelle — une seule note fortissimo atteignait déjà 0,97, un accord de quatre notes 2,34, de douze 4,50, et le limiteur brickwall devait donc arracher 3,6 dB à chaque note forte et jusqu'à 12 dB sur un accord, avec une attaque de gain instantanée : c'est cette réduction brutale qu'on entendait comme une saturation. La sortie est maintenant réduite de 8,7 dB (c'est la marge qui manquait, pas un choix de niveau : une note fortissimo sort à −7,2 dBFS, ce qui est la zone de tout piano virtuel, et le volume de l'appareil fait le reste) et le plafond devient un genou doux, nul sous 0,52 puis asymptotique vers 0,775. Une note forte n'est plus touchée du tout ; un accord de quatre notes, 3 dB plus haut qu'une note seule, est comprimé de 3 dB au lieu d'être écrasé de 11. Le gain de réduction se déplace linéairement en 32 échantillons au lieu de sauter en un seul, et la détente passe de 75 à 180 ms. Mesuré : note seule 0,435, quatre notes 0,743 (+4,7 dB), douze notes 0,772, soixante-quatre voix 0,775 — le plafond tient toujours.
- Particules : reflets d’octave feutrés joués à partir des touches maintenues ; arpège vivant : seules les hauteurs physiquement maintenues sont rejouées doucement, avec un espacement variable. Ni note d’accompagnement imposée ni séquence fixe. Les voix auxiliaires ne concurrencent pas les 64 voix principales.
- Grains vinyle/brindilles procéduraux, très courts, déclenchés de façon clairsemée par le jeu, sans boucle de fond. Ce ne sont pas des prises de terrain. Mouvement et grain sont désactivés par défaut. Réglages mémorisés dans chaque prise MIDI et modifiables dans le Studio avant reproduction.

- Ambiances : trois lits synthétisés échantillon par échantillon — vinyle, feu de cheminée, pluie — sans enregistrement ni boucle, donc sans répétition. Chacun est un plancher de bruit façonné plus un flux irrégulier de transitoires : les crachotements du vinyle sont tirés selon une loi cubique (beaucoup de presque rien, quelques éclats), les étincelles du feu arrivent en rafales dont la densité suit le souffle de la flamme, les gouttes de pluie tombent à quelques centaines par seconde et leur densité suit les bourrasques. Mesure : corrélation gauche/droite nulle sur les trois (deux côtés décorrélés, pas un souffle mono au centre), écart-type du niveau par 100 ms de 0,16 dB pour le vinyle (un disque tourne régulièrement), 1,37 dB pour le feu et 1,66 dB pour la pluie (ils respirent). Les trois ensemble sous un accord fortissimo restent sous le plafond. Ces lits sont continus, contrairement aux grains qui restent liés aux notes.
- Scène immersive : position des touches gauche–droite (grave ancré, aigus à droite), envoi indirect en fonction du registre et de la vélocité, quatre réflexions précoces issues d'un pré-délai de 11 ms (la salle commence après la note, elle ne la double pas), puis une queue de réverbération à huit lignes de retard bouclées par une matrice de Hadamard orthonormale. Chaque ligne amortit son propre retour : la queue perd son aigu en vieillissant, ce qui distingue un studio d'une église, et les délais sont modulés lentement pour que la queue respire au lieu de sonner sur un mode. « Espace & profondeur » règle le temps de réverbération de 0,6 à 3,6 s, la largeur, le niveau des réflexions précoces et l'ouverture de la pièce, sans toucher au signal direct. Mesure : à profondeur 1, le niveau tombe de 50 dB en 1,2 s après la levée ; à profondeur 100, de 31 dB seulement, et la queue reste 16,6 dB au-dessus de celle d'une pièce sèche une fois les cordes éteintes. Aucun suivi de tête ni binaural simulé.
- Variabilité organique : deux attaques identiques ne sont jamais identiques. Décalage de départ, désaccord de quelques centimes, écart de niveau et dérive lente de chaque voix ; une seconde corde désaccordée de 0,35 à 1,15 centonne accompagne chaque note, partie en même temps qu'elle comme un marteau frappe tout le chœur, puis séparée par le seul désaccord. La mesure donne −14 dB d'écart de forme d'onde entre deux frappes, à 0,12 dB de niveau près.
- Relâchement : l'étouffoir tue d'abord les aigus. Le filtre de voicing se referme en 20 ms pendant que le niveau décroît, au lieu de laisser un simple fondu. Mesure : sur les 320 ms qui suivent la levée, le niveau tombe à 0,54 et la bande au-dessus de 2 kHz à 0,47 de sa valeur.

## Diapason et export
- Le moteur O•° démarre à La = 432 Hz pour les nouveaux jeux. Le bouton Diapason permet de choisir 432/440 ou 415–455 Hz. Le rééchantillonnage de la banque et des résonances suit le même rapport, sans changer l'accordage des bruits de mécanique. Les notes MIDI et leur rythme restent inchangés. Chaque prise enregistre son diapason ; les anciens projets sans ce champ conservent 440 Hz. Le piano physique n'est pas réaccordé.
- Deux fichiers PCM sont construits depuis le même mix normalisé : 16 bits (écoute Android et export compatible) et 24 bits (studio). Le premier est exporté à l'identique, sans conversion supplémentaire. Les écritures via le sélecteur système sont tronquées et vérifiées par SHA-256 lorsque le fournisseur permet la relecture. Le gain est toujours limité par le plafond de crête estimé -3 dBTP, avant quantification. Tests : décodage des deux formats, différence inférieure à deux pas de quantification 16 bits, notes fortes et accords denses. La compatibilité de tous les lecteurs externes n'est pas garantie.

## Feutre, mécanique et particules
- Le feutre est un contrôle continu de la couleur du piano et de l’attaque (simulation de voicing, non remplacement de la banque par un piano réellement feutré). À 50 il est neutre ; au-delà il abaisse le filtre du corps de la note, ajoute un pôle supplémentaire, allonge le contact du marteau, baisse le niveau d'environ 1,5 dB et étouffe les bruits d'action.
- Le feutre parle sur deux échelles de temps, et c'est la seconde qui manquait. Son corps est sombre, mais sa surface brille : les fibres effleurent la corde quelques millisecondes et laissent une nappe claire que le filtre du corps ne produit jamais. Cette nappe est exactement le complément de ce que le voicing vient d'enlever, rendu pendant 70 à 180 ms puis refermé ; une bande prélevée dans l'échantillon brut, elle, entrait en opposition de phase avec le résidu du feutre et rendait la note *plus* sombre, ce qui a été mesuré avant d'être corrigé. Sans elle, une note feutrée perdait son attaque en même temps que son corps et sonnait éteinte.
- Mesuré à vélocité 45, sur une note : le haut de l'attaque reste à 0,0059 contre 0,0070 pour le piano ouvert (85 % de son éclat), le haut du corps tombe à 0,0033 contre 0,0084 (39 %), et la crête d'attaque reste à 0,0335 contre 0,0448 : la surface brille, le corps est feutré, l'attaque reste douce. Le test vérifie les trois à la fois, parce que juger la note entière d'un seul tenant revient à moyenner ces deux comportements et à ne garder que « le feutre est plus sombre ». La mécanique réelle dispose de présence, distribution stéréo et hauteur des seuls bruits non tonaux (±4 demi-tons). Les résonances restent accordées au diapason.
- Les effets de particules regroupent les reflets d’octave, arpèges sur les notes maintenues et trois grains procéduraux (vinyle, brindilles, braises). Les grains sont plus présents et peuvent apparaître pendant les touches tenues, sans bruit permanent au repos. Les réglages font partie de la prise, modifiables avant reproduction.
- Mastering : quatre filtres biquads stéréo à coefficients communs interpolés progressivement, grave ramené vers le centre avec filtre sur la seule composante latérale, réduction douce des excès de side hors phase, réverbération additionnelle moins forte. Le contrôle de crête -3 dBTP demeure. Cette protection n’implique pas que toute chaîne de diffusion sera exempte de distorsion.

### Milieu vivant •° (MVP)

Une palette indépendante du timbre piano, désactivée par défaut. Sélectionne une
ou plusieurs familles (fibres, animaux, eau, feu, cueillettes), puis dose la présence,
la vitalité et la résonance. Le moteur utilise 28 grains courts issus de sons CC0
(voir `scripts/milieu-manifest.json`), moins de 226 Ko. Aucune boucle de fond.
Les événements MIDI déclenchent un premier fragment après 150–330 ms et des
réponses espacées pendant le jeu. La densité d'attaques espace les grains, le
sidechain préserve le piano, les filtres résonnent à l'octave d'une note jouée
au diapason choisi. Panoramique stéréo, fondu et espace commun; pas de note
supplémentaire indépendante. Les prises personnelles restent naturellement
possiblement tonales : la résonance ne constitue pas un correcteur de hauteur.

« Cueillir » enregistre cinq secondes sur demande, en RAM à 16 kHz. Les fenêtres
énergétiques non chevauchantes fournissent jusqu'à huit grains de 300 ms. La
palette conserve une cueillette à la fois (la suivante la remplace); aucune
prise brute n'est enregistrée. L'écoute du piano est interrompue le temps de
la capture, sans monitorage micro, puis rétablie. Autorisation micro facultative.
Les prises MIDI conservent leur sélection et une copie des grains personnels
pour reproduire la matière en Studio, même après remplacement/effacement de
la cueillette dans la palette. Le projet JSON contient donc ces courts sons
personnels lorsqu'ils sont utilisés. La palette du Studio permet de modifier
leur dosage, et les anciens projets restent compatibles (milieu inactif).

**Préécoute des matières** : le bouton ▶ dans chaque famille ouvre les grains
numérotés et leurs durées, avec écoute unitaire ou successive. Les grains sont
joués à leur hauteur d'origine, hors du moteur génératif et sans réverbération ;
même une matière non cochée peut être écoutée. En live, la préécoute emprunte
la sortie native du piano et ne modifie pas les réglages ni les prises MIDI.
Dans Studio, elle utilise les grains sauvegardés dans la prise.
