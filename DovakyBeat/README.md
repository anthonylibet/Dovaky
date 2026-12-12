# Dovaky Beat

Plugin VST3 / AU pour poser un beat vite : **un kick, un clap, un hat**, des sons Splice qu'on fait
défiler en un clic, un séquenceur de 4 mesures calé sur le tempo du projet, puis **un bouton qui crée
les 3 pistes dans Ableton** (un Simpler avec le sample + un clip MIDI de 4 mesures sur chaque piste).

![Interface](docs/interface.png)

## Ce que fait le plugin

| | |
|---|---|
| **3 pistes** | Kick, Clap, Hat. Chacune a son sample, son volume, son pitch (±12 demi-tons) et un mute. |
| **Changer de son** | ◀ ▶ pour le précédent / suivant, 🎲 pour un son au hasard, ▶ pour écouter. **Kit au hasard** change les 3 sons d'un coup, sauf les pistes verrouillées (cadenas). |
| **Splice** | Le plugin lit les sons que Splice a téléchargés sur ton disque. Kicks, claps et hats sont reconnus d'après le nom du fichier et des dossiers ; les boucles sont ignorées. Les nouveaux téléchargements apparaissent seuls (rescan toutes les 15 s). Tu peux aussi **glisser un son depuis l'app Splice** directement sur une piste. |
| **Filtre** | Sous chaque piste : tape `808`, `trap`, le nom d'un pack… pour ne faire défiler que ces sons. |
| **Séquenceur** | 16 pas par mesure, 4 mesures. Clic = on/off, clic droit (ou Maj + clic) = accent, glisser = peindre. Boutons de mesure 1–4, « Copier sur les 4 mesures », styles de départ (House, Trap, Boom bap, Afro, Drill, Reggaeton), « Rythme au hasard » et swing. |
| **Synchro projet** | Le séquenceur suit la lecture d'Ableton à l'échantillon près (tempo, position, boucle). Le motif de 4 mesures démarre sur la mesure 1 du projet. Les notes MIDI 36 / 39 / 42 (C1, D#1, F#1) jouent aussi kick / clap / hat. |
| **Export** | « Créer les 3 pistes dans Ableton » écrit dans `Documents/Dovaky Beat/Exports/Beat <date> - <tempo> BPM/` : les samples, un `.mid` de 4 mesures par piste et une boucle audio de 4 mesures par piste. Puis le script Ableton crée les pistes. |

## Installation

### 1. Le plugin

**Version compilée** : onglet *Actions* du dépôt GitHub → workflow « Dovaky Beat (VST3 / AU) » →
dernier run → artefact `DovakyBeat-macOS` ou `DovakyBeat-Windows`.

- **macOS** : copier `Dovaky Beat.vst3` dans `~/Library/Audio/Plug-Ins/VST3/` et
  `Dovaky Beat.component` dans `~/Library/Audio/Plug-Ins/Components/`.
  Le plugin n'est pas notarisé par Apple : si macOS le bloque, lancer une fois dans le Terminal :
  `xattr -cr ~/Library/Audio/Plug-Ins/VST3/"Dovaky Beat.vst3" ~/Library/Audio/Plug-Ins/Components/"Dovaky Beat.component"`
- **Windows** : copier `Dovaky Beat.vst3` dans `C:\Program Files\Common Files\VST3\`.

Dans Ableton : *Préférences → Plug-ins* → activer les VST3 (et AU sur Mac) → *Rescanner*.
Le plugin apparaît dans *Plug-ins → Dovaky*.

### 2. Le script Ableton (pour la création automatique des pistes)

Un plugin VST ne peut pas créer de pistes dans Ableton tout seul : c'est le rôle du petit
« Remote Script » fourni dans `Ableton/DovakyBeat` (Live 11 ou 12).

1. Copier le dossier **`DovakyBeat`** (celui qui contient `__init__.py`) dans le dossier
   `Remote Scripts` de ta User Library :
   - macOS : `~/Music/Ableton/User Library/Remote Scripts/`
   - Windows : `Documents\Ableton\User Library\Remote Scripts\`

   (crée le dossier `Remote Scripts` s'il n'existe pas).
2. Redémarrer Live.
3. *Préférences → Link, Tempo & MIDI* → dans une case **Control Surface** libre, choisir
   **DovakyBeat** (Entrée et Sortie : *Aucun*). Le message « Dovaky Beat : pont actif » s'affiche
   en bas de la fenêtre de Live.

### 3. Les sons Splice

Au premier lancement le plugin cherche `~/Splice`, `Documents/Splice` et `Musique/Splice`.
Si ton dossier Splice est ailleurs (voir *Splice → Préférences → Emplacement des sons*), ouvre
**Bibliothèque** dans le plugin → **+ Ajouter un dossier**. Tu peux ajouter n'importe quel dossier
de samples, pas seulement Splice.

## Utilisation

1. Mets Dovaky Beat sur une piste MIDI et lance la lecture dans Ableton.
2. Choisis un style ou clique les pas, change les sons avec ◀ ▶ 🎲 jusqu'à ce que ça sonne.
3. Choisis *Session (clips)* ou *Arrangement*, puis **Créer les 3 pistes dans Ableton**.
4. Trois pistes `Kick`, `Clap`, `Hat` apparaissent juste après la piste sélectionnée, chacune avec
   un Simpler (mode One-Shot) chargé du sample et un clip MIDI de 4 mesures (dans la scène
   sélectionnée, ou à la position de lecture en mode Arrangement). Le pitch est reporté dans la
   hauteur des notes, le volume sur le fader. Désactive ou supprime ensuite la piste Dovaky Beat.

**Sans le script**, l'export fonctionne quand même : fais glisser **Glisser MIDI** ou
**Glisser Audio** du plugin vers Ableton. En maintenant **Cmd** (Mac) / **Ctrl** (Windows) au moment
de lâcher, chaque fichier va sur sa propre piste. Le bouton **Dossier** ouvre l'export dans le Finder /
l'Explorateur.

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
- En cas de souci, le script écrit dans le `Log.txt` de Live (lignes « Dovaky Beat: … »).

## Compiler soi-même

Il faut CMake ≥ 3.22 et un compilateur C++17 (Xcode sur Mac, Visual Studio 2022 sur Windows).
JUCE 8 est téléchargé automatiquement.

```bash
cmake -S DovakyBeat -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release --target DovakyBeat_VST3      # + DovakyBeat_AU sur Mac
```

Tests :

```bash
cmake --build build --target DovakyBeatTests
./build/DovakyBeatTests_artefacts/Release/DovakyBeatTests   # séquenceur, export, classement des samples
python3 DovakyBeat/Tests/test_bridge.py                      # script Ableton, avec un faux Live
```

## Organisation du code

```
Source/
  PluginProcessor     moteur audio, séquenceur calé sur la tête de lecture de l'hôte, état du projet
  SampleData          chargement des samples, voix de lecture (pitch, fondu anti-clic)
  SampleLibrary       dossiers surveillés (Splice), scan en arrière-plan, réglages globaux
  SampleClassifier    kick / clap / hat d'après le nom, exclusion des boucles
  Patterns            styles de départ, rythme aléatoire
  BeatExporter        fichiers MIDI, boucles WAV, demande JSON pour Ableton
  PluginEditor, LaneComponent, LibraryPanel, Look   interface
Ableton/DovakyBeat/   Remote Script (crée pistes, Simpler et clips)
Tests/                tests C++ et Python
```
