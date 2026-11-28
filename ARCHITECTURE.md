# ARCHITECTURE — ALPHA Studio Mixte (0.5.2)

Vue d'ensemble de l'architecture réelle du dépôt, à jour du cycle 2.
Principe directeur : **le moteur C++ est la source de vérité** ; l'interface
web affiche l'état publié et envoie des commandes dont elle attend une
confirmation réelle — jamais de succès simulé.

## 1. Schéma général

```
┌────────────────────────────── Windows x64 ──────────────────────────────┐
│  Application JUCE 8 (MSVC, CMake)                                       │
│                                                                         │
│  Source/Main.cpp — hôte WebView2                                        │
│   • JUCEApplication : fenêtre native unique, DPI, échelles UI/polices   │
│   • WebView2 : charge UI/AlphaStudio/alpha-studio.html (livrable)       │
│   • receiveCommand : commandes UI → engine.command / dialogues natifs   │
│   • publishState + timerCallback (engine.tempoTick) → snapshot JSON     │
│   • reportHostCommand : confirmation réelle des commandes hôtes         │
│                                                                         │
│  Engines/ALPHA-Studio/Source/                                           │
│   • AlphaProjectCore.h — noyau C++17 sans dépendance : ProjectState     │
│     (pistes, clips, médias, marqueurs+ids, tempo/signatures, keyCommands│
│     workspaces, transport, punch), historique undo/redo/jump illimité,  │
│     replaceState fusionnant PAR IDENTITÉ (pistes et bus), sérialisation │
│     .alphaproj, .alpha : XML historique + état intégral <STATE>         │
│   • Engine.h — moteur audio JUCE : AudioDeviceManager (ASIO/WASAPI),    │
│     transport temps réel (tempoTick, bpmAt), automation (AutoR/AutoW),  │
│     enregistrement (RecMode, Punch In/Out), MIDI (AutoQ, MMC), hôte     │
│     VST3, export WAV/stems, command()/dispatchCommand() + commandResult │
│                                                                         │
│  UI/AlphaStudio/ — interface web (JavaScript vanilla, sans framework)   │
│   • src/app.js — état UI (A.state), rendu arrangeur/transport/mixeur,   │
│     bindKeys, applyEngineKeyCommands/applyEngineTransport,              │
│     syncMarkersFromEngine, exports window.ALPHA                         │
│   • src/windows.js / windows2.js / windows3.js — 59 fenêtres natives    │
│     de l'application (marqueurs, tempo, raccourcis, workspaces, pool…)  │
│   • native-bridge.js — pont : applyState/buildProjectState, send/       │
│     sendChecked (ENGINE_CHECKED_COMMANDS ~85), applyEngine*             │
│   • src/audio-core.js + audio.js — moteur Web Audio J1 (repli navigateur│
│     pour développement/test sans hôte natif)                            │
│   • build.py — assemble le livrable autonome alpha-studio.html (~1,2 Mo)│
└─────────────────────────────────────────────────────────────────────────┘
```

## 2. Flux de données

### 2.1 Moteur → UI (état publié)

1. `Main.cpp` (timer ~60 Hz et après chaque commande) appelle
   `publishState()` : `Engine` sérialise un **snapshot JSON** complet
   (`buildState`) : pistes, clips, médias, positionBars, tempoEvents,
   signatures, markers (avec `id` de session), keyCommands, workspaces,
   transport (autoRead/autoWrite/keepVisible/autoQuantize+grille/tempoMode/
   recMode/punchIn/Out), `commandResult` `{seq, command, ok, error, detail,
   status}`, recents, appVersion.
2. Le pont (`native-bridge.js`) reçoit le snapshot via
   `window.chrome.webview` (ou `__JUCE__` en test) et appelle `applyState` :
   - `A.state.tempo` = `bpmAt(positionBars)` (mode piste) ou `fixedTempo`
     (mode fixe) — **affichage seul, jamais renvoyé** (C8) ;
   - marqueurs resynchronisés avec ids (C4) ;
   - keymap UI reconstruit depuis `snapshot.keyCommands` (C6) ;
   - workspaces resynchronisés depuis le moteur (C5) ;
   - transport réel appliqué à la barre et aux fenêtres (demande 6) ;
   - `commandResult` notifie les `sendChecked` en attente (C10).

### 2.1bis Graphe audio réel (POINT 1)

Chaîne de signal différenciée par type de canal, reconstruite par
`rebuildConnections()` à chaque changement structurel :

1. **Source de piste** (`TrackSource`, produit aussi du MIDI) selon le
   `channelType` du modèle : `audio` = clips seuls ; `instrument` = clips +
   notes MIDI ajoutées au buffer (transmises par connexion MIDI réelle du
   graphe, `midiChannelIndex`, aux greffons instruments insérés qui
   `acceptsMidi()` ; synthétiseur intégré uniquement en repli, sans insert
   instrument) ; `midi` = aucun audio, notes envoyées au périphérique MIDI
   physique (`MidiOutput`, canal MIDI de la piste) ; `group`/`fx` = source
   silencieuse, clips non décodés. L'inversion de phase est appliquée
   pré-inserts ; l'entrée d'enregistrement suit la paire physique de la
   piste armée.
2. **Inserts VST3** (max 8, cohérent modèle/moteur) chaînés après la source.
3. **Fader du canal** (`FaderProcessor` : gain = volumeDb seul — plus de
   faux départ `sendDb` —, pan cos/sin, EQ 4 bandes + dynamique,
   automation, somme **mono réelle** par canal, mute/solo/écoute).
4. **Départs auxiliaires** : un nœud `SendProcessor` par départ du modèle
   (gain dB réel, activé/coupé), pris **pré-fader** (après inserts) ou
   **post-fader**, vers sa cible réelle : canal FX/Groupe (`targetTrack`,
   validé par le modèle) ou bus.
5. **Canaux sommants** : un Groupe reçoit la sortie des pistes dont la
   destination porte son nom (cycle détecté et ignoré — retombe sur le bus) ;
   un canal FX ne reçoit que les départs qui le ciblent ; leur propre sortie
   suit ensuite leur destination (autre Groupe, Bus…).
6. **Bus dynamiques** (`createBus`/`removeBus` : le nombre de bus suit le
   modèle) : inserts de bus réels avant fader, solo/mono de bus, sortie
   physique individuelle (paire `outputChannel`) si le périphérique l'expose,
   sinon somme vers le master.
7. **Master → Control Room → sortie** ; enregistreur sur l'entrée physique ;
   export hors ligne = le même graphe (MIDI physique coupé pendant le rendu).

### 2.2 UI → Moteur (commandes vérifiées)

1. Toute commande modifiant le projet ou le moteur passe par
   `sendChecked(command, data)` (pont) : **purge d'abord le commit différé**
   (debounce 60 ms) pour éviter la concurrence état-périmé/commande (R1),
   puis envoie via `chrome.webview.postMessage`.
2. `Main.cpp::receiveCommand` :
   - commandes hôtes (sélecteurs Windows, impression, corbeille, export,
     ASIO, MediaBay…) : exécution native puis
     `engine.reportHostCommand(...)` — confirmation réelle, y compris échec
     (ex. `revealMedia` média introuvable) ;
   - autres : `engine.command(name, payload)` → `dispatchCommand`
     (Engine.h) → noyau `AlphaProjectCore.h` ; le résultat
     `{seq, ok, error, detail}` est publié dans l'état.
3. L'UI attend la confirmation : `ok === true` → succès affiché ; sinon
   toast d'erreur réel + rollback des modifications optimistes (C10).
4. Différé d'état : les éditions UI légères sont accumulées puis envoyées
   par `replaceState` (commit debounce) ; le noyau **fusionne par présence
   de clé** — une clé absente est conservée, une clé présente est une
   intention réelle (C1). `bpm` n'est jamais renvoyé : le moteur reste seul
   maître du tempo.

## 3. Organisation du dépôt

| Chemin | Rôle |
|---|---|
| `Engines/ALPHA-Studio/Source/AlphaProjectCore.h` | Noyau projet C++17 header-only (sans JUCE) : état, historique, ids marqueurs, keyCommands, tempo, fusion, sérialisation |
| `Engines/ALPHA-Studio/Source/Engine.h` | Moteur audio JUCE : transport temps réel, automation, enregistrement, MIDI, VST3, export, `command()`/`commandResult` |
| `Source/Main.cpp` | Hôte WebView2 JUCEApplication : fenêtre native, pont, dialogues Windows, `publishState`, `tempoTick`, `reportHostCommand` |
| `UI/AlphaStudio/src/` | Sources UI : app.js, windows.js, windows2.js, windows3.js, layout.js, body.html, styles |
| `UI/AlphaStudio/native-bridge.js` | Pont natif : applyState/buildProjectState/sendChecked |
| `UI/AlphaStudio/src/audio-core.js`, `audio.js` | Moteur Web Audio J1 (repli navigateur) |
| `UI/AlphaStudio/build.py` | Construction du livrable `alpha-studio.html` |
| `tests/` | `alpha-core.test.cpp` (10 groupes C++), tests `node --test` (64), `support/harness.js` (harnais vm + pont simulé), `run.sh` (suite complète), `juce-syntax.sh` (syntaxe JUCE 8 `-Werror`) |
| `installer/ALPHAStudio.iss` | Installateur Inno Setup 6 x64 + bootstrapper WebView2 Evergreen |
| `.github/workflows/windows-build.yml` | CI Windows : MSVC Release, ASIO SDK 2.3.4, installateur, installation/désinstallation silencieuses |
| `docs/` | Contrats J1/J2-J6, audits (v6, disponibilité), installation, triage utilisateur |
| `Integration/README.md` | Intégration JUCE/WebView2/ASIO, procédure de test |
| `ETAPES.md` | Journal historique des étapes du projet |
| `CHANGELOG.md`, `FEATURE_STATUS.md`, `ISSUE_TRACKER.md`, `TEST_REPORT.md` | Suivi des versions, des fonctionnalités, des problèmes et des tests réels |

## 4. Décisions d'architecture verrouillées

- **Noyau sans dépendance** : `AlphaProjectCore.h` est compilable et testable
  en g++ pur (pas de JUCE), d'où les 10 groupes de tests C++ exécutables
  partout ; JUCE n'intervient que dans `Engine.h`/`Main.cpp`.
- **Source de vérité unique par domaine** : projet/tempo/transport → moteur ;
  workspaces → `core.state.workspaces` ; keymap → `snapshot.keyCommands` ;
  marqueurs → ids de session du noyau. Le localStorage n'est qu'un cache.
- **Confirmation réelle obligatoire** : aucune commande modifiant
  projet/moteur n'est présentée comme réussie sans `{ok:true}` du moteur ou
  de l'hôte (`ENGINE_CHECKED_COMMANDS`, `reportHostCommand`).
- **Honnêteté UI** : les fonctions non implémentées sont annoncées comme
  telles (toasts/libellés), vérifié par tests ; rien n'est simulé.
- **Vidéo verrouillée** jusqu'au test Windows utilisateur confirmé.
- **Compatibilité ascendante** : `replaceState` fusionnant, alias d'actions
  (mixer→mix…), `punchEnabled` legacy arme punchIn+Out, anciens projets
  `.alphaproj` chargés avec migration des champs manquants, anciens `.alpha`
  (sans élément `<STATE>`) chargés par les attributs XML historiques.
- **Identité stable de bout en bout** (vérification indépendante POINT 1) :
  `replaceState` apparie pistes **et** bus par identifiant (jamais par indice),
  le moteur se réconcilie sur le modèle par identité
  (`reconcileTracksWithCore`/`reconcileBusesWithCore`, `coreTrackIndexOf`,
  `coreBusIndexOf`, `sameInserts`), le pont natif publie et commet par identité
  (`nativeIndex = -1` pour un id inconnu), et un document partiel ne supprime
  jamais un canal ni un bus en silence (conservation + note publiée dans
  `structureNotes` → `structureIssues`).
- **Insertion et réconciliation par identité** (mission corrective finale
  POINT 1) : insérer un canal ou un bus **en tête** ou **au milieu** d'une liste
  réordonnée ne déplace plus aucune identité. Les objets du moteur portent leur
  identité **définitive dès la création** (plus d'id provisoire `pending_…`),
  les identités provisoires du moteur sont dans des espaces distincts du modèle
  (`engine_track_N`/`engine_bus_N` contre `native_N`/`bus_N`), la remise en
  ordre **déplace les `unique_ptr`** (aucun nœud `srcId`/`tapId`/`faderId`,
  départ, insert ou voie de prise n'est recréé ni transféré), seuls les objets
  réellement supprimés du modèle sont détruits, `applyCoreState` n'écrit **plus
  aucune** propriété par position, la destination d'une piste est résolue par
  **`busId` avant le libellé** (`outputDevice` n'est qu'un affichage), les
  inserts de bus sont recopiés **par identité** (jamais effacés par indice) et
  les commandes d'insert visant un bus (`"kind":"bus"`, `busId`) passent par le
  modèle puis par le graphe. Garanties mesurées par le harnais comportemental
  T17 → T22 (`POINT1-INTEGRAL.md` §10).
- **Persistance `.alpha` complète** : le XML historique (attributs `TRACK`,
  `SEND`, `CLIP`, `INSERT`, `BUS`) reste écrit pour les versions antérieures,
  et l'état **intégral** du modèle est embarqué dans l'élément `<STATE>`
  (sérialisation `.alphaproj`) puis restauré en priorité — notes MIDI,
  automation, FX, instantanés de mixage, disposition, verrou/gel,
  transposition, périphérique d'entrée et quick controls ne sont plus perdus à
  l'aller/retour.

## 5. Chaîne de construction et de test

```
build.py → alpha-studio.html (livrable embarqué par l'installateur)
tests/run.sh :
  node --check (syntaxe JS) → node --test (64 tests sur harnais vm)
  → g++ alpha-core.test.cpp (10 groupes) → juce-syntax.sh (JUCE 8 -Werror)
  → build.py + grep de contrôle + git diff --check
CI Windows : CMake/MSVC Release (ASIO SDK, WebView2 NuGet)
  → payload → ISCC.exe (Inno Setup) → installation/désinstallation
  silencieuses → artefact ALPHAStudio-Setup-0.5.2-x64.exe
```

Règle de reconstruction : après toute édition de `UI/AlphaStudio/src/*` ou
`native-bridge.js`, relancer `python3 UI/AlphaStudio/build.py` — le livrable
`alpha-studio.html` est la seule copie embarquée ; un livrable périmé est un
danger connu.
