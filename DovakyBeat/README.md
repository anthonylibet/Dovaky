# Dovaky Beat

Plugin VST3 / AU pour poser un beat vite : **7 pistes** (kick, clap, hat par défaut, plus 3 pistes
libres), des sons de ta bibliothèque Splice triés et tagués automatiquement, un séquenceur qui boucle
sur 1, 2 ou 4 mesures calé sur le tempo du projet, puis **un bouton qui crée les pistes dans Ableton** (un Simpler avec le
sample + un clip MIDI de la longueur de la boucle sur chaque piste). Avec lui, **Dovaky Sampler** : une piste
de Dovaky Beat sous forme d'instrument, qui peut remplacer le Simpler à l'export, et **Dovaky FX** : les risers,
downlifters, impacts et autres FX de ta bibliothèque, calés sur le morceau.

![Interface](docs/interface.png)

## Deux vues : compacte (par défaut) et classique

**Settings → View** choisit la vue : **Compact** (par défaut) ou **Classic** (l'ancienne). Le choix est gardé pour
tous les projets. La fenêtre change de taille tout de suite (1040 × 560 en compacte, 1320 × 800 en classique) ;
si ton hôte garde l'ancienne taille, ferme et rouvre la fenêtre du plugin.

- **Vue compacte** : **une ligne par piste**, de gauche à droite : la poignée ⋮⋮ (glisser la piste vers Ableton),
  ▶ (écouter), le **type** (menu), la **forme d'onde** du son, ◀ ▶ 🎲, ☆ (favori), ★≡ (favoris seulement),
  le **cadenas** (Random kit garde ce son), la grille de 16 pas (chiffres des temps au-dessus), **VOL**, **M** et **S**.
  En haut : **KIT** (sons récents, style de toutes les pistes, Random kit), **KEY**, la roue des **Settings** ; puis
  **1 bar / 2 bars / 4 bars**, les mesures, Copy to all, Clear et Swing.
- **Clic sur la forme d'onde** : le **panneau du son** s'ouvre au centre de la fenêtre (un Dovaky Sampler simplifié,
  limité à ce que le Simpler sait refaire), aux couleurs de la piste. **Glisser** la forme d'onde dépose le sample
  d'origine dans Ableton. Un clic à côté, ✕ ou Échap ferme le panneau.
- **Vue classique** : deux lignes par piste avec tous les réglages sur la piste (nom du sample, mode, style, filtre,
  similaires, pack, accordage, pitch) et l'éditeur de forme d'origine.

![Panneau du son](docs/son.png)

**Le panneau du son**, de haut en bas :

- **En-tête** : le type de la piste, **SHOT / LOOP / MIDI** (▾ : éditer les notes, charger un `.mid`, importer le
  clip sélectionné dans Ableton), ◀ ▶ 🎲 ▶, le **nom du sample** (à glisser vers Ableton), le compteur « 4 / 96 »,
  puis **ABLETON : Simpler | Dovaky Sampler** (instrument de la piste à l'export ; une boucle part en clip audio).
- **Recherche** : le **style**, les **mots** (`punchy, 909…` ; Entrée tire un son), **Similar**, **Same pack**,
  **In key** (accordage sur la tonalité du projet).
- **Bloc de la courbe** : la forme d'onde avec ses poignées (Start, End, Attack, Fade et la courbe du fondu, comme
  l'éditeur de forme), **Snap** (la fin se cale sur les valeurs de note ; Maj fait l'inverse), **Reset**, et les potards
  **Start, Attack, Fade, Curve | Transpose | Volume**.
- **À droite** : la longueur en un clic (**1/32, 1/16, 1/8, 1/4, 1/2, Full**), **One-shot | Gate** (Gate : chaque note
  MIDI dure la longueur du son, Simpler en mode Classic, le fondu devient le Release), **Root on C, real notes**, et ce
  que la piste deviendra dans Ableton. En mode loop, le bloc montre la boucle (tempo, temps) : ni longueur ni Gate.

![Vue classique](docs/interface-classique.png)

## Ce que fait le plugin

Les descriptions ci-dessous suivent la vue classique ; en vue compacte, ce qui n'est pas sur la ligne de la piste est
dans le panneau du son.

| | |
|---|---|
| **7 pistes** | Chaque piste a une **catégorie** au choix, en anglais comme dans Splice (Kick, Clap, Snare, Rim, Closed Hat, Open Hat, **All Hats** = fermés + ouverts, Shaker, Perc, Tom, Cymbal, 808, Vocal, **Bass**, **Drums (loops)** pour les boucles de batterie complètes, **Tops (loops)** pour les top loops, sans kick), son sample, son volume, son pitch (±12 demi-tons), un mute et un solo. Par défaut : Kick, Clap, Closed Hat, Open Hat, Snare, Perc et **Bass** (one-shots de basse : synthé, reese, growl… les 808 et les sub ont leur propre catégorie « 808 »). Un dossier ou un tag « Future Bass », « Bass House », « Drum & Bass » est un style, pas une basse : ces sons ne sont pas rangés en Bass pour autant. Volumes de départ : **Kick et Clap à −3 dB**, **hats (Closed / Open Hat) à −6 dB**, les autres à 0 dB. Les catégories **Drums (loops)** et **Tops (loops)** n'apparaissent dans le menu qu'en mode **LOOP**. |
| **Mode de la piste** | Le bouton **SHOT / LOOP / MIDI** de chaque piste (à droite du type) ouvre un menu : **One-shot** (un son déclenché par le pattern), **Loop** (une boucle calée au tempo) ou **MIDI** (un fichier `.mid` joue le son). |
| **Mode loop** | La piste joue une **boucle** de ta bibliothèque (loop de batterie complète, top loop, hats, percus, basse… les boucles mélodiques sont écartées), **calée sur le tempo du projet** sans changer de hauteur. La grille affiche alors la **forme d'onde** de la boucle découpée en 1/16 : c'est un pattern à l'envers, **un clic coupe** ce 1/16 (grisé), un second clic le rejoue, glisser coupe plusieurs pas. Exemple : couper le premier 1/16 de chaque temps pour laisser la place au kick. **La boucle peut être plus longue que le motif** choisi en haut à gauche : une boucle de 4 mesures avec un motif d'1 mesure joue ses 4 mesures en entier, et la grille montre **toute la boucle** (mesures numérotées, un trait entre chaque) ; plus courte, elle se répète dans le motif. Un mute (M) ou l'arrêt de la lecture coupe la boucle net. ◀ ▶ 🎲, le style et le filtre choisissent parmi les boucles ; chaque piste se souvient de son son one-shot et de sa boucle quand tu passes de l'un à l'autre. Le tempo d'origine vient de Splice, du nom du fichier (`124bpm`, `_124_`) ou de la durée ; survole la vignette **LOOP** pour le voir. **Dans Ableton (Live 12), une piste loop devient une piste audio avec la boucle d'origine** dans un clip audio : warp en mode **Beats** calé pour que le clip fasse exactement la longueur de la boucle, Transpose = PITCH, volume et normalisation dans le **gain du clip** (fader à 0 dB), et les 1/16 coupés deviennent des marches d'automation sur un **Utility « Dovaky Mutes »** placé sur la piste. Avant Live 12 (ou si les coupures changent d'un tour à l'autre d'une boucle plus courte que le motif), la boucle va dans un **Simpler en mode Slicing** découpé en tranches de 1/16 : une note par 1/16 (tranche 1 = C1…), un 1/16 coupé = une note absente. |
| **Mode MIDI** | Menu du mode → **MIDI (write notes)** : la piste passe en **MIDI** avec un clip vide et l'**éditeur MIDI** s'ouvre pour écrire les notes. Tu peux aussi **glisser un fichier `.mid` sur une piste** (reconnu à son contenu, même sans extension) ou passer par le menu du mode → *Load a MIDI file…* : la piste passe en **MIDI** et ses notes jouent le son de la piste, **calé sur C** comme le réglage de la Bass : la note du sample (Splice, nom du fichier, ou détectée à l'écoute) devient C, donc un C du fichier joue la vraie note du son et le reste de la mélodie est juste. Si la note du son est inconnue, il est joué comme si c'était un C. Le clip **boucle sur sa propre longueur**, qui peut dépasser le motif (jusqu'à 32 mesures, arrondie à la mesure entière) ; la grille devient un **mini piano roll** de tout le clip, avec la tête de lecture. ◀ ▶ 🎲 changent le son (les types de boucle Drums / Tops n'existent pas en MIDI : la piste devient Bass), PITCH transpose tout, la forme du son garde son début et son attaque et chaque note tient le son jusqu'à sa fin (relâche de 8 ms). L'accordage sur la tonalité est inutile : ce sont les notes qui donnent la hauteur. Dans Ableton : un **Simpler en mode Classic** avec le sample d'origine, Transpose pour le caler sur C, et un clip MIDI de la longueur du fichier avec ses notes. Le fichier est gardé dans le projet (pas besoin de le conserver sur le disque). |
| **Éditeur MIDI** | Un clic sur la grille d'une piste MIDI (ou menu du mode → *Edit the MIDI notes…*) ouvre un **piano roll** : clavier à gauche (un clic fait écouter la note avec le son de la piste), numéros de mesure, velocités en bas. **Clic** dans le vide : ajoute une note (calée sur la grille, de la longueur de la dernière note) ; glisser en même temps l'allonge. **Glisser une note** la déplace (en temps et en hauteur, la note s'entend) ; **glisser son bord droit** change sa longueur ; **double-clic** ou **clic droit** la supprime. Shift+clic sélectionne plusieurs notes, Ctrl/Cmd+A toutes ; Suppr efface la sélection, ↑ ↓ la transposent (Shift : à l'octave). Dans la bande **VEL**, glisser règle la vélocité des notes sous la souris. **LENGTH** (1 à 32 mesures) change la longueur du clip : les notes au-delà sont grisées et gardées tant que l'éditeur est ouvert (rallonger les fait revenir). **GRID** : 1/32 à 1 mesure, ou *Off*. Molette : hauteurs ; Shift+molette : temps ; Ctrl/Cmd+molette : zoom. **Ctrl/Cmd+Z** annule. Chaque geste s'entend tout de suite dans le motif (la tête de lecture suit l'hôte). Boutons **Load .mid…**, **Import from Ableton** et **Clear**. ![Éditeur MIDI](docs/midi.png) |
| **Clip MIDI depuis Ableton** | Clique un clip MIDI dans Live (Session ou Arrangement) pour l'afficher en bas, puis **Import from Ableton** (dans l'éditeur MIDI ou le menu du mode → *Import the MIDI clip selected in Ableton*) : ses notes arrivent sur la piste, qui passe en MIDI (la boucle du clip, ou ses marqueurs s'il ne boucle pas ; les notes muettes sont ignorées). Il faut le script DovakyBeat. **Glisser un clip depuis la timeline d'Ableton vers le plugin n'est pas possible** : Live ne donne aucun fichier au plugin pendant ce glisser (contrairement à un sample audio, qui est un fichier). Un `.mid` glissé depuis le navigateur de Live ou le Finder / l'Explorateur fonctionne. |
| **Favoris** | L'**étoile ☆** à côté du nom du son le met de côté (★) : tu continues à chercher avec ◀ ▶ 🎲, puis le bouton **★≡** (à côté du bouton pack) **filtre sur les favoris** : allumé, ◀ ▶ 🎲 ne parcourent **que les favoris** du type de la piste, pour comparer tes candidats ; un nouveau clic l'éteint. Les favoris sont **propres à chaque Dovaky Beat** : ils sont **enregistrés avec le set Live**, et une autre instance (ou un autre projet) a les siens. Ils sont rangés par type (un favori Kick sert à toutes les pistes Kick de cette instance) et par mode (one-shot ou boucle). Un nouveau clic sur ★ retire le son ; **Settings → Clear the favourites** les efface tous. |
| **Glisser une piste vers Ableton** | La **poignée ⋮⋮** à gauche de chaque piste se glisse dans la Session ou l'Arrangement d'Ableton : la piste y arrive **comme avec Send to Ableton**, seule. Une piste one-shot ou MIDI dépose son clip MIDI, puis le script la renomme, la colore, lui charge un Simpler avec le sample d'origine et ses réglages (forme, pitch, niveaux) ; une piste loop dépose la **boucle d'origine** en clip audio, que le script cale au tempo (warp, gain, mutes). Lâche-la dans un espace vide pour une nouvelle piste. Elle devient la piste liée de cette piste du plugin (Update la mettra à jour). Sans le script, tu obtiens le clip seul. |
| **Rythme électro par défaut** | Kick sur chaque temps, clap sur 2 et 4, hat à contretemps. Les pistes libres (dont Bass) démarrent vides. |
| **Forme du son** | À droite de chaque piste, la vignette **SHAPE** montre la forme d'onde du son tel qu'il sera joué. Clique dessus pour ouvrir l'**éditeur de forme** (Sound shape). En haut, **LENGTH** règle la durée **en un clic** : **1/32, 1/16, 1/8T, 1/8, 1/8., 1/4, 1/2, 1 bar** (la durée suit le tempo du projet), **Full** (sample entier) ou **Free** (libre, en ms). Une règle au-dessus de la forme d'onde affiche les valeurs de note depuis le début du son (1/32, 1/16, 3/32, 1/8…). À la souris : le trait **Start** (sauter un silence ou l'attaque), le trait **End** (couper le son), le rond **Attack** (le son monte progressivement), le rond **Fade** (le son s'éteint) et le **rond sur le fondu**, qu'on monte ou descend pour **courber le fondu librement** (vers le bas : chute rapide puis longue queue ; vers le haut : le son tient puis tombe). Par défaut la fin est **libre** (à la milliseconde) ; **maintiens Maj (Shift) en tirant End** pour l'aimanter sur la valeur de note la plus proche. Par défaut, pas d'attaque (0 ms) et un fondu linéaire ; double-clic sur le rond de la courbe = linéaire. Double-clic sur la forme d'onde ou **Reset** = tout remettre à zéro. À l'export, le sample reste **d'origine** : la forme est reportée dans le **Simpler** (mode One-Shot) — marqueurs de début et de fin, **Fade In** = attaque, **Fade Out** = fondu, et le **PITCH** de la piste **+** l'accordage dans **Transpose / Detune** (les notes restent sur C3). Le Fade Out du Simpler est linéaire : un fondu courbé est reporté avec une durée ajustée pour garder la même énergie (courbe rapide → fondu plus court, courbe lente → plus long). |
| **Réglages Ableton par piste** | En bas de l'éditeur de forme, la ligne **ABLETON** a deux boutons, valables pour toute piste one-shot. **MIDI notes = shape length** (allumé par défaut sur **Kick**, **Bass** et **808**) : dans Ableton chaque note MIDI dure **la longueur du shape** (LENGTH à 1/8 → des notes d'1/8, Free → la durée en ms au tempo du projet, Full → le reste du sample), coupée si la note suivante arrive avant ; le **Simpler passe en mode Classic** (et non One-Shot) : le son s'arrête au relâchement de la note, l'attaque va dans **Attack** et le fondu dans **Release**, Sustain au maximum, sans boucle, et le Trigger Mode sur **Gate**. Tu peux alors raccourcir ou allonger le kick ou la basse en éditant les notes. Éteint : notes courtes et Simpler en One-Shot, qui joue tout le sample quelle que soit la note. **Root on C, real notes** (allumé par défaut sur **Bass**) : la note de la basse est détectée, le **Transpose** du Simpler ramène le sample sur **C** (le sample joue sa vraie hauteur sur C3) et le clip MIDI contient la **vraie note** entendue (exemple : une basse en F avec PITCH à 0 joue F dans le MIDI, PITCH à +2 → G) ; les centièmes restants vont dans **Detune**. Le texte à droite des boutons résume le résultat (« plays F1 in the MIDI »). Si la note du sample est inconnue, la piste est exportée comme avant (notes sur C3, hauteur dans Transpose). Changer le type d'une piste remet les deux boutons aux réglages par défaut de ce type. |
| **Dovaky Sampler** | Troisième bouton de la ligne **ABLETON** : **Dovaky Sampler**. La piste arrive dans Ableton avec le plugin **Dovaky Sampler** (installé avec Dovaky Beat) à la place du Simpler : le son exact de la piste (début, attaque, durée ; son fondu devient le **release**, avec **sa vraie courbe**), plus ce qu'un Simpler ne fait pas. **C'est le réglage par défaut** (sauf les pistes loop, qui partent en clip audio) ; le bouton l'éteint pour revenir au Simpler. Pour toutes les pistes d'un coup : **Settings → Ableton → All tracks: Simpler** (ou **All tracks: Dovaky Sampler**). Si le plugin n'est pas trouvé dans Live, le script met un Simpler. Voir [Dovaky Sampler](#dovaky-sampler). |
| **Changer de son** | ◀ ▶ pour le précédent / suivant (toujours **du plus récent au plus ancien**, d'après la date de téléchargement), 🎲 pour un son au hasard (un son récent sort plus souvent qu'un vieux : poids 1 aujourd'hui, ~0,6 à un mois, ~0,3 à six mois), ▶ pour écouter. **Glisse le nom du sample** (sous le type de la piste) dans la session Ableton, l'Arrangement ou un Drum Rack pour y déposer le sample d'origine. **Random kit** (en haut, bouton au dé) change tous les sons d'un coup, sauf les pistes verrouillées (cadenas). **↶ Annuler** remet le kit d'avant (voir *Annuler / rétablir*). Bouton **pack** (la petite caisse, juste avant ▶) : ◀ ▶ et 🎲 ne choisissent plus que dans **le pack du son en cours** (le compteur indique alors le nombre de sons du pack). Si le pack n'a aucun son de la catégorie choisie, toute la bibliothèque est utilisée. |
| **Sons récents** | Le menu en haut, à gauche de **Random kit** : **All sounds**, **Last 7 days**, **Last 30 days**, **Last 6 months**. ◀ ▶ et 🎲 ne proposent alors que les sons **téléchargés** pendant cette période (s'il n'y en a aucun pour une piste, tous ses sons). La date vient de la base de l'app Splice (`sounds.db`) ; pour un son hors Splice, c'est la date de création du fichier. |
| **Sons similaires** | Le bouton **≈** (après le dé) : le son en cours devient la **référence**, et ◀ ▶ parcourent les **40 sons qui lui ressemblent le plus**, du plus proche au plus éloigné (le compteur affiche « 1 / 41 » sur la référence) ; 🎲 tire parmi les 12 plus proches. La ressemblance est calculée à l'analyse de la bibliothèque, à partir du début de chaque son (1 s, 2 s pour une boucle) : **timbre** (énergie de 9 bandes d'une octave, de 60 Hz à 16 kHz), part de **bruit**, **attaque**, longueur de la **queue** et durée. Le style, le filtre, le pack et la période s'appliquent toujours. Un nouveau clic sur ≈ coupe le mode ; il se coupe aussi quand tu changes le type de la piste ou passes de SHOT à LOOP. |
| **Mute / Solo** | Tout à droite de chaque piste : **M** coupe la piste, **S** la met en solo (seules les pistes en solo jouent). Le solo sert à écouter : l'export vers Ableton l'ignore (seul le mute compte). |
| **FX (risers, impacts…)** | Ils ont leur propre plugin : [**Dovaky FX**](#dovaky-fx). Les FX enregistrés dans un ancien projet Dovaky Beat ne jouent plus : ils sont à remettre dans Dovaky FX. |
| **Styles et tags** | Sous chaque piste, le menu **style** limite le hasard et ◀ ▶ aux sons de ce style. En haut, le sélecteur **de toutes les pistes** (à gauche de Random kit) ouvre le même panneau, avec les sons de tous les types : le style choisi s'applique à **chaque piste** (une piste sans aucun son de ce style garde sa famille, sinon *All styles*), puis **Done** tire un nouveau kit dans ce style (**↶** rend le kit d'avant). Il affiche *Mixed styles* quand les pistes ont des styles différents. Un clic ouvre un **grand panneau** : une **carte par famille** sur 3 colonnes, avec le nombre de sons de chaque style pour le type de la piste. **Tu peux choisir plusieurs styles** : chaque clic sur un **style** l'ajoute ou l'enlève, et un clic sur le **titre d'une carte** ajoute ou enlève toute la famille ; la piste prend alors les sons de **l'un ou l'autre** des styles choisis (OU). Exemple : Tech House + Techno + Afro House. **All styles** en haut à droite efface le choix, **Done** (ou un clic à côté) ferme le panneau et tire un nouveau son dans les styles choisis. Les styles choisis sont surlignés à la couleur de la piste. Sur la piste, le sélecteur affiche seulement les noms (« Tech House, Techno », « Tech House, Techno +2 » au-delà de deux), sans les nombres de sons, qui restent dans le panneau. ![Panneau des styles](docs/styles.png) Les styles sont **rangés comme sur Splice** (splice.com/sounds/genres), avec les mêmes familles et les mêmes noms : **HIP HOP / R&B** (Trap, Drill, Boom Bap, Lo-Fi Hip Hop, Reggaeton, Dancehall, Future Bass…), **HOUSE / TECHNO** (Tech House, Deep House, Afro House, Amapiano, Nu Disco, UK Garage, Melodic Techno, Hardstyle…), **POP / EDM** (Pop, EDM, Afropop & Afrobeats, Trance, Psytrance, Future House, Tropical House…), **BASS MUSIC** (Drum and Bass, Jungle, Dubstep, Breakbeat, Grime…), **ELECTRONIC** (Downtempo, Ambient, Synthwave, IDM, Trip Hop, Footwork…), **LIVE SOUNDS** (Rock, Jazz, Funk, Indie Dance, Afrobeat…), **GLOBAL** (African, Brazilian, Latin American…), **CINEMATIC / FX** et **OTHER**. Deux styles absents de Splice sont rangés au plus proche : Hardcore avec Hardstyle (House / Techno), Electro House avec Future House (Pop / EDM). Un projet enregistré avec les anciennes familles passe automatiquement aux nouvelles. Quand tu changes le type d'une piste (ou passes de SHOT à LOOP), le style est gardé s'il existe des sons de ce style, sinon sa famille, sinon *All styles*. Le bouton **entonnoir** ouvre une petite fenêtre de **filtre** : des tags ou des mots (`punchy`, `909`, `acoustic`, un nom de pack…) ; Entrée tire un son au hasard. L'entonnoir s'allume quand un filtre est actif. Exemple : piste Kick + style *techno* + filtre `punchy` → 🎲 tire un kick techno punchy. |
| **Accorder sur la tonalité** | En haut, **KEY** : **Auto (Ableton)** lit la tonalité réglée dans Live (sélecteur de gamme, Live 11 et plus, avec le script DovakyBeat installé), ou choisis-la toi-même (C majeur … B mineur). Sur les pistes **Kick, 808, Tom, Bass et Vocal**, le bouton **croche** (♪, à côté du compteur) accorde le son : la note du kick / 808 / tom / basse va sur la **tonique** ; une voix est transposée de sa tonalité vers celle du projet (ou, si sa tonalité est inconnue, sa note va sur la note de la gamme la plus proche). La note du son vient de Splice ou du nom du fichier (`Vox_Am_120`, `808 - F#`…), sinon elle est **détectée** à l'écoute. Le décalage reste petit (moins d'une demi-octave) et corrige aussi les quelques cents d'écart ; le bouton PITCH s'ajoute par-dessus (ex. +12 pour une octave). Survole la croche pour voir la note trouvée et le décalage. À l'export, le sample est écrit déjà accordé (`… (accordé).wav`). |
| **Bibliothèque** | **Settings → Manage the library…** : le plugin analyse tes dossiers (Splice par défaut), garde les **one-shots de batterie** et, pour le mode loop, les **boucles** non mélodiques (jusqu'à 40 s), les range par catégorie et garde le résultat dans une base locale (rescan automatique toutes les 30 s, seuls les nouveaux fichiers sont analysés). Voir plus bas d'où viennent les tags. |
| **Séquenceur** | 16 pas par mesure. Le menu tout à gauche règle la longueur du motif : **1 bar** (par défaut), **2 bars** ou **4 bars** (les mesures en dehors sont grisées). Clic = on/off, glisser = peindre. Un pas posé d'un clic est à la **vélocité maximale (127)**. **Clic droit + glisser vers le haut / le bas** règle la **vélocité** du pas (ghost notes) : la case se remplit à hauteur de sa vélocité et la valeur s'affiche pendant le geste ; **maintiens Maj (Shift)** pour la caler sur **8 crans** (16, 32, 48, 64, 79, 95, 111, 127). Un clic droit sur une case vide la pose à 127. Dans le plugin, le volume suit la vélocité (64 = moitié du niveau) ; à l'export, les notes MIDI gardent leur vélocité et le Simpler d'une piste qui a des notes plus douces est réglé pour suivre toute la vélocité (**Vol < Vel** à 100 %, Live est à 35 % par défaut). Boutons de mesure 1–4, **Copy to all** (recopie la mesure affichée sur les autres), **Clear** et **SWING**. |
| **Synchro projet** | Le séquenceur suit la lecture d'Ableton à l'échantillon près (tempo, position, boucle). Le motif démarre sur la mesure 1 du projet et se répète toutes les 1, 2 ou 4 mesures. Les notes MIDI C1 à F#1 (36 à 42) jouent aussi les pistes 1 à 7. |
| **Normalize** | Dans **Settings**, section **Loudness** (ON par défaut) : chaque sample est ramené au **même volume perçu** (sonie EBU R128 sur les 100 ms les plus fortes, donc l'attaque), sans jamais dépasser −1 dBFS en crête. Un hat discret et un clap très fort sortent au même niveau ; les potards **VOL** règlent ensuite l'équilibre (survole VOL pour voir le gain appliqué). Dans Ableton, **ni le son ni le volume ne changent** : le Simpler reçoit le **sample d'origine**, et son **Volume** = volume de la piste (VOL) **+** gain de normalisation (0 dB = gain unité, comme le plugin ; Live met −12 dB par défaut). Exemple : VOL à 0 dB et normalisation −4,5 dB → Simpler à −4,5 dB. Le **fader reste à 0 dB**, libre pour ton mix ; il ne prend que ce qui dépasse le maximum du Simpler (+6 dB). |
| **Couleurs des types** | **Settings → Edit colours…** (la section montre la couleur de chaque type) : choisis la couleur de chaque type de son (exemple : Kick et Snare en rouge). Clique un type à gauche, choisis la couleur à droite (palette, nuancier ou code hexadécimal) ; la piste, sa grille, ses potards, sa forme d'onde et l'éditeur de forme prennent la couleur, et elle part dans Ableton à l'export. **Reset all** revient aux couleurs d'origine. Le choix est gardé pour tous les projets. ![Couleurs](docs/couleurs.png) |
| **Export** | **Send to Ableton** écrit dans `Documents/Dovaky Beat/Exports/Beat <date> - <tempo> BPM/` : les samples, un `.mid` et une boucle audio de la longueur de la boucle **pour chaque piste qui a des notes** (les pistes vides ou mutées sont ignorées). Puis le script Ableton crée les pistes. À côté du bouton, **« ● Ableton connected »** indique que le script tourne dans Live (sinon « No Ableton script »). **Settings → Open the export folder** ouvre le dossier du dernier export. |
| **Settings** | Le bouton **Settings** (en haut à droite ; la roue dentée en vue compacte) ouvre un **panneau** à droite de la fenêtre, en sections (sur deux colonnes si la fenêtre est basse) : **View** (Compact / Classic), **Sample library** (nombre de one-shots, de boucles et de packs, dossiers surveillés, état de la base Splice, **Manage the library…**), **Loudness** (normalisation ON / OFF), **Track colours** (aperçu des couleurs, **Edit colours…**), **Favourites** (nombre de favoris de cette instance, **Clear the favourites**), **Ableton** (script connecté ou non et comment l'installer, dossier des exports, **Open the export folder**). Un clic à côté du panneau ou sur ✕ le ferme. ![Settings](docs/settings.png) |
| **Annuler / rétablir** | Les flèches **↶ ↷** (en haut, à gauche de Settings) annulent et rétablissent les changements : pas de la grille, sons (◀ ▶ 🎲, Random kit, fichier glissé), types, styles, modes, formes, volumes… Un geste à la souris (un potard tourné, des pas peints d'un trait) compte pour un seul pas. Les liens avec Ableton et les favoris ne sont pas concernés. **Ctrl/Cmd+Z** et **Ctrl/Cmd+Maj+Z** font de même quand la fenêtre du plugin a le clavier. Jusqu'à 40 pas, pour la session en cours. |
| **Pistes liées** | Après un premier export, chaque piste du plugin reste **liée** à sa piste Ableton. Au prochain clic sur **Send to Ableton**, le plugin demande : **Update** (le script retrouve les pistes, remplace le sample, le clip et les niveaux sur place, et renomme la piste si la catégorie a changé ; un **Dovaky Sampler déjà sur la piste reste en place** avec tout ce que tu y as réglé — courbes, filtre, Align, LINK, son B — et ne reçoit que ce que tu as changé dans Dovaky Beat : un autre son, l'écart de pitch, l'écart de volume), **New tracks** ou **Cancel**. Le bouton **Unlink** casse le lien : le prochain export crée de nouvelles pistes. Si une piste liée a été supprimée dans Live, elle est recréée. |

## D'où viennent les catégories, tags et styles

Pour chaque son, dans cet ordre :

1. **Base de l'app Splice** (`sounds.db`). L'app Splice garde sur ton disque une petite base SQLite
   avec, pour chaque son téléchargé, ses **tags** (`kicks`, `punchy`, `analog`…), son **genre**, son
   type (one-shot ou boucle) et son pack. Le plugin la lit (en lecture seule, sur une copie) : les sons
   Splice reçoivent donc exactement les tags de Splice, et les boucles sont écartées même si leur nom ne
   le dit pas. Elle est cherchée dans `~/Library/Application Support/com.splice.Splice/users/…` (Mac)
   ou `%APPDATA%\Splice\users\…` (Windows) ; sinon **Settings → Sample library… → Choose sounds.db…**.
   Le dossier `Library` est **caché** dans le Finder : pour le voir, Finder → menu **Aller** →
   **Aller au dossier…** (Cmd + Maj + G) et colle le chemin affiché dans **Settings → Sample library…**,
   ou maintiens **Option** dans le menu **Aller** pour faire apparaître **Bibliothèque**. La **date de
   téléchargement** de chaque son vient aussi de cette base (sons récents).
   ⚠️ Ce format n'est pas documenté par Splice : s'il change, le plugin bascule sur les étapes 2 et 3.
2. **Nom du fichier et des dossiers** : `TE_Kick_Hard_01.wav` → Kick, `HH_Closed` → Closed Hat,
   `OpenHat` → Open Hat… Les boucles (`loop`, `bpm`, `groove`, `fill`) vont au mode loop (`Drum_Loop` →
   Drums, `Top_Loop` ou dossier `Tops` → Tops, `Hat Loop` → Closed Hat, `Bassline` → Bass ; synthé, piano, accords… sont ignorés). Les sons
   non reconnus et les sons trop longs sont ignorés. Des tags simples sont aussi tirés du nom (`punchy`, `909`, `dist`…).
3. **Style d'après le nom de la banque** : `Toolroom Techno Vol. 2` → techno,
   `KSHMR Tech House Essentials` → tech house, `Afro_House_Rhythms` → afro house…
4. **Claude (optionnel)** pour les banques dont le nom ne dit rien (`Night Drive`, `Mystery Pack`) :
   **Settings → Sample library… → Guess with Claude**. Il faut une clé API Anthropic
   (console.anthropic.com → *API Keys*), enregistrée seulement sur ton ordinateur.
   **Seuls les noms des banques** sont envoyés (par lots de 100), jamais les sons ni les chemins. Le
   résultat est gardé : il n'y a pas besoin de relancer, sauf pour de nouvelles banques. Coût : moins d'un
   euro pour plusieurs centaines de banques.

![Bibliothèque](docs/bibliotheque.png)

![Éditeur de forme](docs/forme.png)

## Installation

### Le plus simple : le script d'installation

1. Télécharge le paquet de ton système dans la page **Releases** du dépôt GitHub
   (release « Dovaky Beat (dernière version) ») : `DovakyBeat-macOS.zip` ou `DovakyBeat-Windows.zip`.
2. Décompresse-le (Windows : clic droit → *Extraire tout*).
3. Lance l'installeur :
   - **Mac** : double-clic sur **`Installer Dovaky Beat.command`**. Si macOS refuse de l'ouvrir
     (« développeur non identifié »), ouvre le Terminal, tape `bash ` (avec l'espace), glisse le fichier
     dans la fenêtre et appuie sur Entrée.
   - **Windows** : double-clic sur **`Installer Dovaky Beat.bat`**. Si Windows affiche « Windows a
     protégé votre ordinateur », clique *Informations complémentaires* → *Exécuter quand même*.
     Windows demande ensuite l'autorisation d'écrire dans `C:\Program Files\Common Files\VST3`.

L'installeur copie les plugins **Dovaky Beat**, **Dovaky Sampler** et **Dovaky FX** (VST3, et AU sur Mac) au bon endroit, retire la quarantaine macOS, et
installe le script Ableton dans `Remote Scripts` de ta User Library (il retrouve son emplacement dans
les réglages de Live). Il suffit ensuite de faire les réglages dans Live décrits à l'étape 2 ci-dessous
(*Rescanner* les plug-ins, choisir la Control Surface **DovakyBeat**). Pour mettre à jour : relancer
l'installeur d'une nouvelle version.

### À la main

#### 1. Le plugin

**Version compilée** : page *Releases* du dépôt (ou onglet *Actions* → workflow
« Dovaky Beat (VST3 / AU) » → dernier run → artefacts). Chaque envoi compile la version **macOS** ; la
version **Windows** se compile sur demande (*Actions* → « Dovaky Beat (VST3 / AU) » → *Run workflow*, case
« windows » cochée).

- **macOS** : copier `Dovaky Beat.vst3` dans `~/Library/Audio/Plug-Ins/VST3/` et
  `Dovaky Beat.component` dans `~/Library/Audio/Plug-Ins/Components/`.
  Le plugin n'est pas notarisé par Apple : si macOS le bloque, lancer une fois dans le Terminal :
  `xattr -cr ~/Library/Audio/Plug-Ins/VST3/"Dovaky Beat.vst3" ~/Library/Audio/Plug-Ins/Components/"Dovaky Beat.component"`
- **Windows** : copier `Dovaky Beat.vst3` dans `C:\Program Files\Common Files\VST3\`.
- Même chose pour **Dovaky Sampler** (`Dovaky Sampler.vst3`, et `Dovaky Sampler.component` sur Mac) et **Dovaky FX** (`Dovaky FX.vst3`, `Dovaky FX.component`).

Dans Ableton : *Préférences → Plug-ins* → activer les VST3 (et AU sur Mac) → *Rescanner*.
Le plugin apparaît dans *Plug-ins → Dovaky*.

#### 2. Le script Ableton (pour la création automatique des pistes)

Un plugin VST ne peut pas créer de pistes dans Ableton tout seul : c'est le rôle du petit
« Remote Script » fourni dans `Ableton/DovakyBeat` (Live 11 ou 12).

1. Copier le dossier **`Script Ableton/DovakyBeat`** (celui qui contient `__init__.py`) dans le dossier
   `Remote Scripts` de ta User Library :
   - macOS : `~/Music/Ableton/User Library/Remote Scripts/`
   - Windows : `Documents\Ableton\User Library\Remote Scripts\`

   (crée le dossier `Remote Scripts` s'il n'existe pas).
2. Redémarrer Live.
3. *Préférences → Link, Tempo & MIDI* → dans une case **Control Surface** libre, choisir
   **DovakyBeat** (Entrée et Sortie : *Aucun*). Le message « Dovaky Beat: bridge active » s'affiche
   en bas de la fenêtre de Live.

### Les sons Splice

Au premier lancement le plugin cherche `~/Splice`, `Documents/Splice` et `Musique/Splice`, et
la base `sounds.db` de l'app Splice. La première analyse peut prendre une minute pour une grosse
bibliothèque ; ensuite elle est gardée (`library.json` dans le dossier de données du plugin).
Si ton dossier Splice est ailleurs (voir *Splice → Préférences → Emplacement des sons*), ouvre
**Settings → Sample library…** dans le plugin → **+ Add a folder**. Tu peux ajouter n'importe quel dossier
de samples, pas seulement Splice.

## Utilisation

1. Mets Dovaky Beat sur une piste MIDI et lance la lecture dans Ableton.
2. Le rythme électro est déjà posé : choisis la catégorie et le style de chaque piste, change les sons
   avec ◀ ▶ 🎲 jusqu'à ce que ça sonne, ajoute des pas sur les pistes libres.
3. Choisis *Session* ou *Arrangement*, puis **Send to Ableton**.
4. Une piste par son utilisé (`Kick`, `Clap`, `Hat`, … ; deux pistes de même catégorie deviennent
   `Perc 1`, `Perc 2`) apparaît juste après la piste sélectionnée, chacune avec
   un Simpler (mode One-Shot, ou Classic pour une piste MIDI) chargé du sample d'origine et un clip MIDI
   de la longueur de la boucle (une piste loop devient une piste audio avec la boucle d'origine) (dans la scène sélectionnée, ou à la position de lecture en mode
   Arrangement). Le pitch, l'accordage, la forme, le volume et la normalisation sont des réglages
   du Simpler (Transpose / Detune, marqueurs, fondus, Volume ; fader à 0 dB). Désactive ou supprime ensuite la piste Dovaky Beat.

**Sans le script**, l'export fonctionne quand même : fais glisser **Drag MIDI** ou
**Drag Audio** du plugin vers Ableton. En maintenant **Cmd** (Mac) / **Ctrl** (Windows) au moment
de lâcher, chaque fichier va sur sa propre piste. **Settings → Open the export folder** ouvre l'export dans le Finder /
l'Explorateur.

### Build-up automatique

À côté de **Send to Ableton**, **Build-up** + le menu **4 / 8 / 16 bars** fabrique une montée sur ton
kit actuel, directement dans Ableton (script installé) :

> ⚠️ En chantier : dans Live, les effets sont bien ajoutés mais leurs automations ne sont pas encore
> écrites.

- **Roulement qui accélère** sur la caisse claire (ou le clap s'il n'y a pas de caisse claire) :
  noires, croches, doubles puis triples croches, de plus en plus fort.
- **Filtre qui s'ouvre** : un *Auto Filter* en passe-haut sur chaque piste, qui monte jusqu'à ~1,8 kHz.
- **Reverb qui grossit** : une *Reverb* dont le Dry/Wet et la durée augmentent (pas sur kick / 808 /
  basse, pour que le drop reste net).
- **Pitch qui monte** : le roulement monte d'une octave (sur la seconde moitié en 8 et 16 mesures).
- Kick, 808 et basse se taisent sur la dernière mesure (les 2 derniers temps en 4 mesures), et
  **tout revient à zéro à la toute fin du clip** : le drop sonne exactement comme ton beat.

Le script reprend les pistes déjà créées par Dovaky (même nom, même sample) et ne crée que celles qui
manquent. Les clips vont dans une **nouvelle scène « Build-up N bars »** juste après la scène
sélectionnée : Live n'enregistre l'automation des effets que dans les clips de Session. Pour le
mettre dans l'Arrangement, lance la scène avec l'enregistrement Arrangement activé. Hors du build-up,
les effets ajoutés restent neutres (filtre tout en bas, reverb à 0 %) ; un nouveau build-up réutilise
les mêmes effets (« Dovaky Filtre », « Dovaky Reverb »). Les effets s'ajoutent tout seuls à partir
de Live 12.1, et par le navigateur sur les versions plus anciennes.

## Dovaky FX

![Dovaky FX](docs/fx.png)

Un **instrument** (VST3 / AU) à poser sur sa propre piste MIDI : **six pistes** de FX pris dans la même bibliothèque
que Dovaky Beat, qui jouent quand Ableton joue. Un dossier ajouté dans l'un des plugins sert aux autres.

| | |
|---|---|
| **Types** | Au départ : un **Riser**, un **Downlifter**, un **Impact**, et trois pistes sans type (**Any FX**). Les autres types : **Sub**, **Transition**, **Synth FX**, **Voice FX**, **Noise**. Un son peut avoir **plusieurs types** (*Riser White Noise* est un riser et un noise). Le type se lit dans le nom, les tags Splice et le dossier. Changer de type garde le son s'il est aussi de ce type, sinon en tire un autre. |
| **Placer un son** | **Attrape la forme d'onde** et glisse-la. Un simple clic ne déplace rien. **GRID** (en bas à droite) : Off, 1/16, 1/8, 1/4 ou 1 bar ; **Maj** pendant le geste : libre. Le triangle marque le repère : la **fin** d'un riser, le **début** des autres. |
| **REPEAT** | En bas à gauche : tous les combien de mesures les FX reviennent (1 à 32, 8 par défaut). Un son plus long double cette durée pour sa piste. |
| **Style** | Un par piste (le même panneau de styles que Dovaky Beat), et **All tracks** en haut pour toutes les pistes d'un coup. |
| **Durée mini / maxi** | Tire les deux ronds de la plage : *Any time*, *4 – 12 s*, *< 3 s*… par piste ou pour toutes. C'est la durée **entendue**, pitch compris. Double-clic : toutes les durées. |
| **PITCH** | −24 à +24 demi-tons. Plus grave = plus long, plus aigu = plus court ; un riser arrive toujours au même endroit. |
| **Longueur calée au tempo** | Le menu sous la frise de chaque piste : *Free length* (la longueur du sample), *Nearest bars* (arrondie à la longueur la plus proche : 1/2, 1, 2, 4, 8 ou 16 mesures, pour chaque son essayé) ou une longueur choisie. Le son est allongé ou raccourci **sans changer de hauteur**, et suit le tempo du morceau ; PITCH ne change alors plus la durée. Plus on s'éloigne de la longueur d'origine, plus ça s'entend. |
| **Le reste** | ◀ ▶ 🎲, ▶ écouter, **Volume**, la diode à gauche (piste allumée / coupée), sons récents, ↶ ↷. |
| **Réglages** (engrenage) | Ce qu'on dépose dans Ableton (voir plus bas), **Normalize**, et la bibliothèque de sons. |

**Glisser le nom** d'un son dans Ableton, au choix dans les réglages (le choix vaut pour tous les Dovaky FX) :

- **As you hear it** (par défaut) : un nouveau fichier aussi long que la frise (8 mesures si REPEAT est sur 8), avec la position,
  le pitch, la longueur et le volume. À poser sur le premier temps de la section. Les fichiers sont gardés dans
  `Documents/Dovaky Beat/FX`, et un ancien rendu n'est jamais remplacé. Si Ableton active Warp sur le clip, coupe-le pour garder le son tel quel.
- **Original sample** : le fichier de ta bibliothèque, sans rien changer.

## Dovaky Sampler

![Dovaky Sampler](docs/sampler.png)

![Dovaky Sampler : vue Pitch](docs/sampler-pitch.png)

Un **instrument** (VST3 / AU) qui est une piste de Dovaky Beat sous forme de sampler. Dovaky Beat le
crée à la demande à l'export : avec le bouton **Dovaky Sampler** de la ligne ABLETON (éditeur de forme)
ou **Settings → Ableton → All tracks: Dovaky Sampler**, chaque piste one-shot ou MIDI arrive dans
Ableton avec un Dovaky Sampler réglé comme la piste, au lieu d'un Simpler. Les pistes loop restent des
clips audio. Sans le plugin installé (ou s'il ne répond pas), le script met un Simpler, comme avant,
et le signale.

**Choisir le son, comme sur une piste de Dovaky Beat.** Le sampler lit la même bibliothèque que
Dovaky Beat (c'est Dovaky Beat qui l'analyse et la tient à jour ; le sampler la relit quand elle change) :

| | |
|---|---|
| **Type** | Kick, Snare, Crash, Ride, Bass… (**Cymbal** : toutes les cymbales, crash et ride compris). Changer de type tire un son de ce type (le style est gardé s'il a des sons de ce type) ; la couleur, elle, ne suit pas le type : elle se choisit dans les **réglages** du sampler. |
| **Style** | Le même grand panneau des styles que dans Dovaky Beat (plusieurs choix possibles). |
| **◀ ▶ 🎲 ▶** | Son précédent / suivant, son au hasard (les plus récents sortent plus souvent), écouter. |
| **Pack · Similaires · Filtre · ★ · Favoris** | Rester dans le pack du son, sons qui sonnent le plus pareil, filtre par mots (*punchy 909*), garder le son en favori, ne parcourir que les favoris : exactement comme sur une piste. |
| **All sounds / Last 7 days…** | Seulement les sons téléchargés récemment. |
| **On C** | Transpose / Fine calent la hauteur détectée du son sur la note racine : C3 joue un C (basses, 808…). Recalculé à chaque nouveau son. |

Le nom du son se glisse dans Ableton (le sample d'origine), comme sur une piste. Un sampler exporté par
Dovaky Beat reprend la recherche de sa piste (type, style, mots, pack, similaires, favoris) : ◀ ▶ et 🎲
continuent là où la piste en était.

**Dessiner les enveloppes sur la courbe, comme dans ShaperBox.** La forme d'onde (haute définition : vrais
minimum / maximum de chaque pixel de l'écran, échantillon par échantillon quand on zoome) montre ce
qu'on entend, cycle par cycle (une sinus monte puis descend), **après le filtre** quand il est allumé, avec le
fichier d'origine en gris, en retrait, et l'enveloppe par-dessus. Les deux enveloppes (**Amp** : le volume ; **Pitch** : la hauteur)
sont **libres** : autant de points que tu veux (jusqu'à 32). Comme dans ShaperBox : une ligne de la couleur du
son, des **ronds blancs** pour les points, et **pas de poignée de courbe** : ce sont les points **Smooth** qui
courbent la ligne.
Pas de fondu : comme sur un vrai sampler, la fin de la durée (ou de la note en Gate) lance le **release**.

- **un clic ajoute un point** (un seul, pas un double-clic) : dans le vide, sous la souris ; près de la courbe, **sur**
  elle : un **petit point** de la couleur de la courbe la suit et montre où il va se poser (Grid allumé : il colle aux
  lignes de la grille quand il passe à côté). Garde le bouton enfoncé pour le tirer aussitôt. **Double-clic sur un
  point** : l'enlève ;
- **le premier point tire vers la droite** (vue Amp) : c'est l'**attaque**, le son monte depuis zéro jusqu'à lui. Ramené au
  bord gauche (ou enlevé) : plus d'attaque. En vue Pitch, il reste au début de la note ;
- **la courbe de l'attaque et du release** se règle en **tirant directement leur ligne** : elle passe sous la souris.
  Double-clic sur le release : de nouveau droit. Un simple clic sur l'attaque ajoute un point ;
- **tirer un point** le déplace (en temps et en valeur ; il ne dépasse pas ses voisins) ;
- **Grid** (en haut, éteint par défaut) : allumé, les points se calent sur la **grille au tempo** (de la noire à la
  quadruple croche : plus on zoome, plus elle est fine). Grid ne touche que le **temps**, dans les deux vues. En vue
  **Pitch**, **Cmd** (Ctrl sous Windows) pendant qu'on tire un point cale sa **hauteur sur un
  demi-ton entier** (+3, -12…), même si le son n'est pas parfaitement accordé ; les lignes de la vue sont ces demi-tons.
  Maintiens **Maj** pour faire l'inverse le temps d'un geste (Grid éteint : caler ; allumé : placer librement) ;
- **un clic sur un point** le fait passer de **Hard** (rond plein : la courbe passe par lui, avec un **angle**) à
  **Smooth** (anneau : comme dans ShaperBox, la courbe **s'étire vers le point sans passer par lui**, tout en
  douceur ; le point reste dans le vide, et la courbe ne va jamais au-delà), et inversement. Deux Smooth de
  suite : la courbe passe entre eux, en vague. Un troisième type, **Step** (rond barré : un **palier**, la
  valeur reste jusqu'au point suivant puis saute), se choisit au **clic droit** (*Hard / Smooth / Step point*)
  ou avec **Alt + clic** (les trois types tour à tour). Les nouveaux points sont Smooth. Après le dernier point,
  la valeur reste (un dernier point à 0 % arrête la note) ;
- **clic droit** : type du point, supprimer un point, ajouter un point, *Reset (flat)* ;
- tirer **le début** (ligne de gauche), **la fin** (ligne de droite : durée libre en ms ; avec **Maj**, la valeur
  de note la plus proche) et **la fin du release** (point blanc du bas) ;
- comme dans ShaperBox, chaque point s'attrape **un peu autour de lui** : quand la souris arrive dans cette
  zone, un **halo** de la couleur du son l'entoure (le point grossit), pour savoir ce qu'on va prendre ;
  le début et la fin ne bougent qu'en tirant leur ligne ;
- en **Gate**, le **note off** est le dernier point de l'enveloppe : un **rond blanc au cœur de la couleur du son**, sur un trait
  pointillé. Il se règle comme les autres points : sa **hauteur** (même plus haut que le point d'avant),
  son temps (entre ses voisins, avec la grille), et **Time** le déplace avec eux. Les boutons 1/32 … Full le placent
  sur une valeur de note ; le tirer seulement de haut en bas garde cette valeur. Le **release** en descend. Une note
  plus courte que la forme s'arrête **en autant de temps que ce release**, depuis le niveau où elle en est. On ne pose
  pas de point après lui ; ceux qui s'y trouvent (durée raccourcie) restent dans le vide, sans trait ;
- l'axe est le **temps qu'on entend** : **Transpose, Fine** et l'enveloppe de hauteur ne déplacent ni la courbe, ni la
  grille, ni le note off ; c'est la **forme d'onde** qui se resserre (plus aigu) ou s'étire (plus grave). Si le son ne
  tient plus dans la vue, **Fit** le recadre. Les courbes gardent donc leur groove ; pour qu'elles **suivent la hauteur**
  comme le sample (une octave plus haut : deux fois plus court), voir les **réglages** plus bas ;
- la vue montre **tout le sample** ; c'est toi qui zoomes : **pincer / écarter deux doigts** sur le pad, ou **molette** (autour de la souris), **Maj + molette**
  fait défiler, **Fit** (en haut, quand on a zoomé) : tout le son. Au plus près, on voit chaque échantillon ;
- **Clear** (en haut, à côté de Amp / Pitch, dès qu'une courbe est dessinée) : efface tous les points de la courbe
  affichée, Amp ou Pitch ; l'autre ne change pas, et **↶** la remet ;
- **Pitch** (à côté de **Amp**, en haut de la forme d'onde) : la **hauteur du sample au fil du temps**
  (en gris : le fichier ; en couleur : ce que joue la note racine, avec Transpose et l'enveloppe de
  hauteur), sur une échelle de notes. Idéal pour voir la chute d'une 808 ou vérifier qu'une basse est
  bien sur C. À gauche, les **noms des notes** ; derrière la courbe, une bande et un trait par note, comme un piano roll.
  La note où le son **se termine** est allumée à gauche et écrite au bout de la courbe, avec l'écart en centièmes
  (*C1 -12 ct*). La courbe se calcule **à la demande**, avec le bouton **Detect pitch** (re-clic : la masque ; *No pitch found*
  si le son n'a pas de hauteur claire). L'**enveloppe de hauteur** (ligne blanche, en demi-tons autour de la note, ±48) se dessine
  avec les mêmes gestes. Monter ou descendre un point ne fait pas glisser
  les autres sur le côté ; la forme d'onde de la vue Amp suit cette enveloppe. Des repères pointillés marquent ±12 / ±24 / ±36 demi-tons. L'échelle
  des notes **ne bouge pas** pendant qu'on règle : elle défile seulement quand un point atteint le bord. Pour
  **zoomer verticalement** : la molette ou deux doigts écartés **sur les noms des notes**, ou **Cmd** (ou Alt) + molette partout ;
  pour défiler : tirer les noms, ou **Maj + molette** ; **Fit** recadre tout ;
- **en grand** (les deux flèches, à droite de Snap) : la fenêtre s'agrandit et la courbe, Amp ou Pitch, prend la place des
  onglets et du choix de la durée ; ses réglages restent dessous. Un autre clic revient à la taille normale. Gardé dans le projet ;
- **Snap** (aimant, allumé par défaut) : le début et la fin se posent sur le passage à zéro le plus
  proche (à 20 ms près), pour ne pas faire de clic ;
- les enveloppes se règlent **pendant que les notes jouent**, s'annulent (Ctrl/Cmd+Z), et sont gardées dans
  le projet (chaque son, A et B, a les siennes). Un ancien projet (attaque, decay, sustain, enveloppe de
  hauteur) est converti en points, à l'identique. Dovaky Beat envoie l'attaque de la piste : le premier
  point du volume ;
- la grille suit le tempo (les temps plus marqués). Un clic sur la forme d'onde ne joue pas le son
  (▶ en haut pour l'écouter).

**Réglages** (la roue, en haut à droite) :
- **Curves when the pitch changes** : *Keep the timing* (par défaut : Transpose, Fine et la note jouée ne changent pas la
  durée des enveloppes, le groove reste) ou *Follow the pitch* (les enveloppes, la durée libre et le release se resserrent ou
  s'étirent avec le sample ; à l'écran, plus rien ne bouge quand on transpose). Gardé **dans le projet**, pour ce sampler ;
- **Colour of every Dovaky Sampler** : une préférence, la même pour **tous** les Dovaky Sampler, ceux qui sont déjà ouverts
  compris. **Default** revient au violet. Les couleurs par type de son ne concernent que Dovaky Beat.

Juste sous la courbe, dans le même bloc : **Start, Release, Mix, Time** (vue **Amp**) ; en vue **Pitch** :
**Glide** (en Mono : une note jouée pendant que la précédente est tenue glisse jusqu'à sa hauteur sans
relancer le son, comme les « slides » de 808 ; 0 : coupé), **Mix, Time**. Chaque enveloppe a les siens
(et chaque son A / B aussi) :
- **Mix** : la part de l'enveloppe qu'on entend. Volume : 100 % = l'enveloppe telle quelle, 0 % = volume plein
  (aucune enveloppe). Hauteur : de −100 % à +100 % (négatif : l'enveloppe à l'envers, une descente devient une
  montée). Quand le Mix n'est pas à 100 %, la ligne épaisse passe toujours par tes points et un **trait léger**
  montre ce qu'on entend.
- **Time** : étire ou resserre toute l'enveloppe, de **x0.25** à **x4** (x2 = deux fois plus lente) ; x1 au
  milieu du potard. Les points se déplacent sur la courbe ; la grille reste celle du tempo.

À droite de ces potards, collés au séparateur : **Offset**, **Phase**, puis **Wave** au-dessus d'**Align**
(comme le module Phase de Neutron : Delay, Rotation et Learn).
- **Wave** ajoute, plus claire et transparente par-dessus la forme d'onde du son édité, une deuxième forme
  d'onde, cycle par cycle elle aussi (on voit si les deux sont en phase). Aucun bouton allumé : le son édité seul (par défaut) ; un clic sur le bouton allumé
  l'éteint.
  - **B** (ou **A** si tu édites B) : l'autre son, **tel qu'on l'entend** (joué par le sampler sur la note
    racine : ses enveloppes, sa durée, son filtre…) ; pratique pour caler l'enveloppe de A sur l'attaque ou la
    fin de B.
  - **SC** : l'audio qui arrive sur l'**entrée sidechain** du Dovaky Sampler, à son **vrai niveau** (toute la
    hauteur = 0 dB), à partir de la dernière note jouée (le son édité est dessiné à cette note), puis repris **à chaque mesure** au même endroit tant que
    l'hôte joue, même sans nouvelle note : ce qu'on change sur l'autre piste se voit (par exemple le kick d'une autre piste, pour sculpter une basse autour). L'entrée
    sidechain est coupée tant que l'hôte n'y envoie rien : route une piste vers le sidechain du plugin (si ton
    logiciel le permet), puis joue une note. Le sidechain sert seulement à l'affichage et à Align : il ne
    s'entend pas.
- **Offset** décale le son édité par rapport à la note, de **−50 à +50 ms** (chaque son a le sien). Positif :
  plus tard. Négatif : **plus tôt** ; le plugin annonce alors à l'hôte une **latence** égale à la plus grande
  avance (des sons joués), et l'hôte la compense (Ableton, Logic… le font tout seuls) : le son sort vraiment
  en avance sur la note. Sans Offset négatif, pas de latence. La forme d'onde de B / SC suit l'Offset.
- **Phase** fait une **rotation de phase** du son édité, de **−180° à +180°** : les mêmes fréquences au même
  volume, mais décalées dans leur cycle, donc une **autre forme d'onde** (à 90°, un sinus devient un cosinus ;
  180° = polarité inversée). La forme d'onde affichée est celle du son tourné : la rotation se voit, surtout en
  zoomant sur l'attaque. Calcul : transformée de Hilbert du son (une fois par son), puis x·cos − H(x)·sin à
  chaque réglage ; les 1,5 premières ms passent en douceur du son d'origine au son tourné (pas de clic à
  l'attaque). À 0°, le son d'origine, exactement.
- **Align** cale le son édité **en phase** avec ce que Wave montre, comme le Learn de Neutron. Il règle
  d'abord la **Phase** (au dixième de degré) pour que les deux se ressemblent le plus sur les 150 premières ms
  (corrélation normalisée, la rotation modélisée comme elle est jouée), **sans toucher à Offset**. Il ne déplace
  **Offset** (−50 à +50 ms) que si le recalage est **évident** : le décalage trouvé donne une ressemblance nettement
  meilleure que la rotation seule (une attaque de kick 3 ms à côté, par exemple). L'info-bulle du bouton dit s'il a
  réglé la phase seule ou les deux. La Phase trouvée est absolue : cliquer encore donne le même réglage.
  - **B / A** : tout de suite (le sampler joue lui-même l'autre son, rien à écouter).
  - **SC** : comme Neutron, Align **écoute** pendant 4 secondes (le bouton affiche **Listen** et une barre
    avance ; un clic l'arrête) : joue des notes avec le sidechain qui arrive. Chaque note compte, avec ce que le
    sidechain jouait jusqu'à 50 ms **avant** elle (un son qui arrive en avance se cale aussi) ; Align cale sur
    **toutes les notes à la fois**, le son édité à la hauteur où chacune le joue (un charley, une basse qui passent
    sur une note ne le trompent pas). Aucune
    note après 12 s : rien ne change, l'info-bulle du bouton dit pourquoi.
  - **Rien d'affiché à côté** (ni B ni SC) : Align tourne seulement la phase pour rendre la forme d'onde **la plus
    symétrique** (crêtes plus basses pour la même énergie, plus de marge), et ne touche pas à Offset.
  - Sur un son tenu (une basse sans attaque), plusieurs couples décalage + rotation se valent : Align garde
    l'Offset et ne règle que la phase.
- La **diode** à droite d'Align allume / coupe **Offset et Phase** (bypass) : on entend le son sans eux (ni
  décalage, ni rotation, ni latence), les réglages sont gardés ; pour comparer avant / après Align. Coupés, leurs
  potards sont grisés. Un nouvel Align les rallume.

À droite, toujours
visibles : **Transpose, Fine**, puis **Velocity** (part du volume qui suit la vélocité ; 100 % = comme Dovaky
Beat) et **Volume** (**−6 dB** par défaut sur un nouveau sampler ; tout en bas : **−inf**, silence). La note racine est C3. Par défaut : volume plat à 100 %
et pas d'enveloppe de hauteur (le son de la piste tel quel).

En bas à droite, trois rangées en un clic : les durées (**1/32, 1/16, 1/8, 1/4, 1/2, Full**), **One-shot /
Gate** (**Gate** par défaut) et **Mono / Poly**. Pour une durée libre, tire la fin de la courbe (avec **Maj** :
la valeur de note la plus proche).

En bas à gauche, quatre onglets : **FILTER**, **NOISE**, **TONAL / NOISE** et **KEYS** (le clavier). Un onglet
est toujours ouvert. Les trois premiers ont un **voyant** (un rond plein) qui allume ou coupe la section :
gris = coupée, en couleur = allumée. Tout est coupé par défaut. Les réglages restent quand on coupe.
La fenêtre garde l'onglet ouvert dans le projet.

- **FILTER** : **Low cut** (passe-haut, première icône) et **High cut** (passe-bas, deuxième icône),
  chacun avec sa **Freq**, sa **Res** (résonance) et sa **pente** (le bouton sous l'icône : **12, 24, 36 ou 48 dB** par octave ;
  12 par défaut). Les fréquences **suivent les notes** : une note une octave au-dessus de la racine
  double la fréquence de coupure, le filtre garde donc la même couleur sur tout le clavier. **Key track** (icône clavier) règle
  à quel point (100 % : complètement, 0 % : fréquence fixe). Aux bouts (Low cut tout à gauche, High cut
  tout à droite : **Off**), pas de filtre du tout ;
- **NOISE** : un **bruit blanc qui suit l'amplitude du son** (son enveloppe d'origine, note par note) :
  sur une snare, il ajoute du grain qui claque et décroît avec elle. **Amount** : sa quantité. **Colour** : sombre ↔ brillant.
  **Bass follow** : à quel point les basses du son comptent pour l'amplitude suivie (0 % : seulement au-dessus
  de ~250 Hz, le bruit suit le claquement et pas le fût ; 100 % : tout le son). **Pre / Post** : le bruit
  passe dans le filtre, ou s'ajoute après ;
- **TONAL / NOISE** : le voyant sépare le son en deux parties (calculé au moment où on l'allume) : la partie
  **tonale** (les notes, les résonances, la tonalité d'un fût) et la partie **bruit** (souffle, timbre
  d'une snare, transitoires). Chacune a son volume (**Level** : de **−inf** à 0 dB) et son égaliseur
  (petits faders **Low** 200 Hz, **Mid** 1,5 kHz, **High** 6 kHz ; double-clic : 0 dB), et un **Solo** pour n'entendre qu'elle. Tout à 0 dB :
  le son d'origine, exactement.
  La forme d'onde montre le son ainsi réglé.

**Layer B.** En haut, **A | B** choisit le son qu'on règle, **Layer B** allume le deuxième son : un
sampler complet (son propre son pris dans la bibliothèque, enveloppe, durée, mode, filtre, bruit,
hauteur, glide, volume…) joué par **les mêmes notes** que A. Il est **éteint par défaut** ; la première fois
qu'on ouvre **B**, il tire un son du même type et du même style que A. Le volume de chaque son est un petit
potard rond **juste à côté de A et de B**, à régler en direct quel que soit le son affiché, suivi de **M** (mute) et **S** (solo : n'entendre que ce son ; un seul à la
fois). Les notes continuent en silence : le son reprend en route, sans clic.

**B = un autre Dovaky Sampler du set (LINK).** Dans le menu **Type** de **B**, les autres Dovaky Sampler ouverts
sont en premier (« IN THIS SET » : nom du son et de sa piste). Un clic : B **devient** ce sampler. Ses courbes,
potards et onglets s'affichent ici, et ce qu'on y change est changé là-bas ; il continue de jouer sur sa
propre piste, rien n'est doublé. **Wave B** et **Align** marchent tout de suite avec lui, sans sidechain.
Les deux formes d'onde sont dessinées aux **dernières notes jouées**, donc à la même échelle de temps.
Choisir un type normal rend à B son son d'avant. Le lien est gardé dans le projet ; si l'autre piste est supprimée,
son dernier son connu sert encore. Les deux doivent être au même format (VST3 ou AU).

![Dovaky Sampler : l'onglet LINK](docs/sampler-link.png)

L'onglet **LINK** cale le son A (ex. un 808) sur l'autre (ex. un kick). Son voyant coupe tout le lien : avant / après.

- **PHASE** : **chaque note** du 808 part avec la rotation qui la met en phase avec le kick, calculée au moment où elle
  est jouée (affichée : l'angle et la note). Pas de latence.
- **HANDOFF** : le passage de relais. Le 808 se tait quand le kick frappe, puis reprend à **Time** (ou tire la ligne sur la
  forme d'onde), avec un fondu de **Fade**, en phase à ce moment-là. Un kick au milieu d'une note tenue la coupe aussi, et
  elle revient en phase. L'attaque du 808 est coupée même s'il est entendu un peu avant le kick (**Offset** négatif, note jouée
  quelques millisecondes trop tôt). **Lows only** ne coupe que les graves (sous 150 Hz) : l'attaque du 808 reste. **Cut tail** : la fin du
  kick s'efface quand le 808 arrive (seulement quand un 808 joue ; son réglage à lui ne change pas). Le relais demande un bloc
  et 15 ms de latence, que le logiciel compense ; coupé : aucune.
- **PITCH** : le début du 808 suit la descente de hauteur du kick, puis rejoint sa note ; **Amount** : à quel point. La courbe
  obtenue se voit dans la vue PITCH. **Tune** accorde la fin du kick sur la note du 808 (change son Transpose et son Fine).
- **LOWS** : les graves gagnés ou perdus quand les deux jouent ensemble, avec le lien et sans lui.

Deux sons ne restent en phase que s'ils sont à la même hauteur : un kick qui finit à 50 Hz sous un 808 à 65 Hz se
décale forcément. C'est à ça que sert le relais : en phase au moment du passage, puis le 808 est seul.

**Annuler / rétablir** : **↶ ↷** en haut à droite (ou Ctrl/Cmd+Z, Ctrl/Cmd+Maj+Z) : réglages, sons, recherche ;
un potard tourné = un pas. L'export depuis Dovaky Beat règle le son A.

Glisse un fichier audio sur la fenêtre pour prendre un autre son. **Les sons A et B sont
enregistrés dans le projet** (en FLAC) : le set Live reste complet même si le fichier d'origine disparaît.

À l'export, Dovaky Beat règle le sampler pour qu'il **sonne exactement comme la piste** (vérifié par
les tests : même son à −90 dB près) : piste one-shot → **One-shot**, **Mono**, la forme exacte : début,
attaque, et le fondu de la piste devient le **release** (même durée, même courbe), la durée s'arrêtant là
où il commence (elle est donc en ms, au tempo de l'export) ; **MIDI notes = shape length** → **Gate** avec
la même forme exacte, rien ne déborde de la note ; piste MIDI → **Gate**,
**Poly** ; hauteur (PITCH, accordage, racine sur C) dans Transpose / Fine ; volume de la piste +
normalisation dans **Volume**, fader à 0 dB ; et la recherche du son de la piste (type, style, mots,
pack, similaires, favoris). Les notes du clip sont les mêmes qu'avec un Simpler.

## Bon à savoir

- **Splice n'a pas d'API publique** : le plugin ne parcourt pas le catalogue en ligne. Il travaille avec
  les sons que tu as téléchargés (ou glissés depuis l'app Splice). Dès que Splice télécharge un son,
  il apparaît dans le plugin.
- Le motif suppose une mesure en 4/4.
- Pour charger un sample dans un Simpler, le script passe par le navigateur de Live : il copie les
  samples dans `User Library/Dovaky Beat/<nom de l'export>/` et attend que Live les indexe
  (quelques secondes). Si Live ne les voit pas à temps, les pistes et les clips sont créés quand même
  et le plugin indique quels samples glisser à la main.
- Le mode *Arrangement* demande Live 12. Sur Live 11, les clips sont placés en Session.
- Les boucles en clip audio demandent Live 12 ; avant, elles vont dans un Simpler en mode Slicing.
- Pour mettre un Dovaky Sampler sur une piste, le script dépose son réglage dans le dossier des
  demandes (`sampler.claim`), charge le plugin depuis *Plug-ins* du navigateur de Live et attend
  qu'il le prenne. Il faut donc que Live voie le plugin (dossiers système VST3 / Audio Units activés,
  *Rescanner*).
- À l'**Update**, un Dovaky Sampler déjà en place n'est ni retiré ni rechargé : s'il y a un changement à lui transmettre,
  le script dépose une demande à son nom (`sampler.update`). S'il ne répond pas (piste gelée, par exemple), il est laissé tel quel,
  Dovaky Beat le signale, et le prochain Update réessaie. La forme (longueur, attaque, fondu) se règle ensuite dans le sampler.
- En cas de souci, le script écrit dans le `Log.txt` de Live (lignes « Dovaky Beat: … »).

## Compiler soi-même

Il faut CMake ≥ 3.22 et un compilateur C++17 (Xcode sur Mac, Visual Studio 2022 sur Windows).
JUCE 8 est téléchargé automatiquement. SQLite est celui du système (fourni par macOS et Windows ;
`libsqlite3-dev` sur Linux).

```bash
cmake -S DovakyBeat -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release --target DovakyBeat_VST3      # + DovakyBeat_AU sur Mac
cmake --build build --config Release --target DovakySampler_VST3   # + DovakySampler_AU sur Mac
cmake --build build --config Release --target DovakyFX_VST3        # + DovakyFX_AU sur Mac
```

Tests :

```bash
cmake --build build --target DovakyBeatTests
./build/DovakyBeatTests_artefacts/Release/DovakyBeatTests   # séquenceur, export, classement, base Splice, Claude (sans réseau)
python3 DovakyBeat/Tests/test_bridge.py                      # script Ableton, avec un faux Live
```

## Organisation du code

```
Source/
  PluginProcessor     moteur audio, séquenceur calé sur la tête de lecture de l'hôte, état du projet
  SampleData          chargement des samples, voix de lecture (pitch, fondu anti-clic)
  SampleDatabase      base de sons : dossiers surveillés, analyse en arrière-plan, cache, recherche par style / tag / date, sons similaires
  SoundFeatures       empreinte d'un son (bandes d'octave, bruit, attaque, queue) pour les sons similaires
  SpliceDatabase      lecture de la base sounds.db de l'app Splice (tags, genre, type, pack, date de téléchargement)
  SampleClassifier    catégorie d'après le nom, exclusion des boucles, styles d'après le nom de la banque
  ClaudeStyles        appel à l'API Claude pour deviner le style des banques sans nom parlant
  Patterns            rythmes de départ, rythme aléatoire par catégorie
  BeatExporter        fichiers MIDI, boucles WAV, demande JSON pour Ableton (export complet ou piste glissée)
  MidiClip            lecture des fichiers .mid du mode MIDI
  MidiEditor          éditeur MIDI (piano roll) des pistes MIDI
  Favourites          sons favoris (étoile), propres à chaque instance et enregistrés avec le projet
  SoundBrowser        choix du son d'une piste (type, style, mots, pack, similaires, favoris, récents), commun à Dovaky Beat et au sampler
  SettingsPanel       panneau Settings
  PluginEditor, LaneComponent, LibraryPanel, Look   interface (vue compacte ou classique)
  SoundPanel          vue compacte : panneau du son d'une piste (forme, recherche, longueur, Gate, instrument Ableton)
  ShapePanel          éditeur de forme (vue classique), forme d'onde à poignées et vignette des pistes
  TypeColours(Panel)  couleurs des types de son, réglables dans Settings
  Sampler/            plugin Dovaky Sampler : moteur (enveloppes libres, voix, filtre, bruit), parties tonale / bruit (STFT),
                      plugin (deux sons A / B, paramètres, choix du son, état avec les sons),
                      interface (enveloppes libres dessinées sur la courbe, forme d'onde haute définition)
  Fx/                 plugin Dovaky FX : calage (FxTiming), allongement et rendu (FxRender), moteur et état (FxProcessor), interface et frise (FxEditor)
Ableton/DovakyBeat/   Remote Script (crée pistes, Simpler ou Dovaky Sampler, et clips)
Installer/            scripts d'installation Mac (.command) et Windows (.bat + .ps1)
Tests/                tests C++ et Python
```
