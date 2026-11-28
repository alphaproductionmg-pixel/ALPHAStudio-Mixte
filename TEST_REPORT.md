# TEST_REPORT — ALPHA Studio 0.5.2

Rapport des tests **réellement exécutés** pour la version 0.5.2
(19 novembre 2026). Aucun résultat simulé : chaque ligne correspond à une
commande exécutée dont le résultat est vérifiable. Ce qui n'a pas été testé
est listé explicitement en section 4.

## 1. Environnement de test

- Sandbox Linux (Arena) : `g++` C++17, Node.js ≥ 20, Python 3, JUCE 8.0.4
  (modules officiels téléchargés depuis le tag GitHub `8.0.4`).
- CI GitHub Actions : runner `windows-2022`, MSVC (Visual Studio 17), CMake,
  ASIO SDK Steinberg 2.3.4, Inno Setup 6, WebView2 (NuGet
  `Microsoft.Web.WebView2 1.0.1901.177` + bootstrapper Evergreen).

## 2. Résultats — sandbox (commande : `JUCE_MODULES_DIR=/tmp/JUCE bash tests/run.sh`)

| Étape | Commande réelle | Résultat |
|---|---|---|
| Syntaxe JS | `node --check` sur audio-core.js, audio.js, native-bridge.js, src/*.js, tous les tests | OK |
| Tests JS | `node --test tests/j1-core.test.js tests/j1-runtime.test.js tests/j1-static.test.js tests/j2-j6-native.test.js tests/cycle2-native.test.js tests/point1-native.test.js tests/repair-0.5.test.js tests/verified-results.test.js tests/disponibilite.test.js` | **71 tests, 71 pass, 0 fail** |
| Noyau C++ | `g++ -std=c++17 -Wall -Wextra -O1 -o /tmp/alpha-core-tests tests/alpha-core.test.cpp && /tmp/alpha-core-tests` | **11 groupes PASS** — « OK — noyau C++ J2→J6 + audit v6 + disponibilité + sync C1/C2/C3 + cycle 2 + point 1 (pistes/canaux) : 11 groupes de tests PASS. » |
| Syntaxe JUCE 8 | `tests/juce-syntax.sh` avec modules JUCE 8.0.4 réels, `-Werror` (Engine.h, Source/Main.cpp hôte WebView2, application de référence) | OK — **ce n'est pas une compilation MSVC** |
| Livrable | `python3 UI/AlphaStudio/build.py` | `UI/AlphaStudio/alpha-studio.html` : **1 206 702 octets** |
| Hygiène | `git diff --check` | propre |

### Détail des 71 tests JS (par fichier)

- `j1-core` / `j1-runtime` / `j1-static` : moteur Web Audio J1 (contrat,
  runtime, preuves statiques).
- `j2-j6-native` (10 tests) : pont natif simulé — projet, historique,
  édition, punch/automation/EQ/dynamique/LUFS, modèle MIDI, préférences,
  Control Room, vidéo verrouillée, installateur/ASIO/fenêtre native.
- `point1-native` (**7 nouveaux tests, POINT 1**) : identité réelle des
  canaux publiée à l'UI (types exacts, ids uniques, mono/phase/routage/
  départs avec cible) ; id unique de bout en bout (clips et commits
  `replaceState`) ; clamp dynamique des bus (6 bus, indice 5 conservé) ;
  commandes réelles de canal (setChannelType/setTrackRouting/setSend/
  addSend/removeSend/setBusRouting) ; création de piste native avec
  `channelType` ; preuves statiques de l'architecture moteur (modes de
  rendu, SendProcessor, groupes avec détection de cycle, bus dynamiques,
  inserts de bus, mono/phase réels, XML .alpha étendu, CC 11/1 sur les
  départs) et de la synchronisation non destructive.
- `cycle2-native` (**8 nouveaux tests, cycle 2**) :
  - c2a — `A.state.tempo` suit `bpmAt` à la position courante ; `bpm` jamais
    renvoyé au moteur dans `replaceState`.
  - c2b — marqueurs appliqués avec ids de session ; pass-through dans commit.
  - c2c — keymap UI reconstruit depuis `snapshot.keyCommands`.
  - c2d — workspaces : le moteur est la source de vérité.
  - c2e — transport réel publié (autoRead/autoWrite, keepVisible,
    autoQuantize+grille, tempoMode, recMode, punchIn/Out).
  - c2f — C10 : échec moteur → toast d'erreur réel + `sendChecked` renvoie
    `ok:false` (jamais de faux succès).
  - c2g — R1 : commit en attente purgé AVANT la commande vérifiée.
  - c2h — preuves statiques du câblage (app.js / native-bridge.js /
    Main.cpp `reportHostCommand` / Engine.h `tempoTick` / fenêtre tempo
    Fixed-Track vérifiée).
- `repair-0.5` (11 tests) : installateur Inno Setup, WebView2 Evergreen, CI
  Windows, ASIO réel, version application, fenêtre native Full HD/DPI,
  interface fluide, audit A1→S9 — **assertions de version mises à jour
  0.5.0 → 0.5.1** (iss, CMakeLists, Main.cpp, livrable HTML, workflow).
- `verified-results` (8 tests) : vérification fonctionnelle des résultats
  (audit utilisateur) : envois vérifiés de bout en bout, persistance
  multi-format, médias disque-d'abord, `openRecent` réel.
- `disponibilite` (13 tests) : fonctions non implémentées annoncées comme
  telles ; Control Room réelle ; commandes réelles dans le livrable. Mise à
  jour cycle 2 : la mention « suivi de la carte de tempo non implémenté » a
  été remplacée par la vérification de l'implémentation **réelle**
  (`nativeChecked('setTrackTempo'`, `Engine::tempoTick`).

### Détail des 11 groupes C++

1. j2a — JSON/`.alphaproj` round-trip.
2. j2b — historique illimité, undo/redo/jump.
3. j2c — édition multi-pistes, médias, revert.
4. j3/j4 — punch, automation, EQ, dynamique, LUFS.
5. j5/j6 — modèle, MIDI, préférences, Control Room, vidéo verrouillée.
6. audit S2/S3/S4/S5/S6.
7. disponibilité (modificateurs, pistes vides, greffons, interface,
   migration, fermeture, historique).
8. sync — tempo et signatures réels, échecs refusés sans effet.
9. sync C1/C2/C3 — `replaceState` fusionnant, sans effet, round-trip complet.
10. **cycle 2 (nouveau)** — C4 (ids marqueurs, removeMarker id > index
    erroné, undo/redo restaure l'id, setMarkers ids uniques, round-trip
    `.alphaproj`), C6 (setKeyCommand sans doublon, remove/reset), C8
    (setTempo synchronise tempoEvents[0]/fixedTempo/bpmAt ; setFixedTempo
    valeur choisie 20–400, refus hors limites ; setTempoMode fixed/track,
    mode invalide refusé), transport (autoRead/Write/KeepVisible/AutoQuantize
    + grille valide/RecMode valide ; punch In/Out indépendants, legacy
    punchEnabled arme les deux), persistance des nouveaux champs et fusion
    C1 (clés absentes conservées, clé présente = intention réelle).
11. **point 1 (nouveau)** — pistes/canaux : ids uniques après
    suppressions + duplications (newTrackId), types réels conservés,
    mono/phase par canal, départs pré/post-fader avec cible FX/Groupe
    validée (propre piste et cible non-FX refusées, chemin field/value ET
    chemin direct), clamp dynamique des bus, persistance `.alphaproj` et
    fusion `replaceState` des nouveaux champs.

## 3. Résultats — CI GitHub Actions (push `9e295fe`, cycle 2)

| Workflow | Run | Résultat |
|---|---|---|
| J1 Web Audio regression (tests JS + noyau sur runner) | 46112103649 | **success** (23 s) |
| Windows JUCE/WebView2 build (MSVC Release, ASIO SDK, Inno Setup, installation/désinstallation silencieuses) | 46112103631 | **success** (~3 min 30) |

La montée de version 0.5.1 (fichiers de configuration, installateur,
workflow, livrable) fait l'objet d'un nouveau push dont les runs CI sont
vérifiés après publication : voir le tableau ajouté en section 3.1.

### 3.1 CI du commit de version 0.5.1 (`6f57fd9`)

| Workflow | Run | Résultat |
|---|---|---|
| J1 Web Audio regression (suite complète sur runner, livrable 0.5.1) | 46121227128 | **success** (28 s) |
| Windows JUCE/WebView2 build — compilation MSVC Release 0.5.1, artefact `ALPHAStudio-Setup-0.5.1-x64.exe`, installation/désinstallation silencieuses | 46121227071 | **success** (~3 min 30) |

Le présent complément (section 3.1) est poussé après vérification de ces runs.

### 3.2 CI des commits POINT 1 (`ed7d378`, `9f7ba7f`, `c948697`)

- Run 46125843517 — « J1 Web Audio regression » : **succès** (22 s).
- Run 46125843501 — « Windows JUCE/WebView2 build » : **succès** (4 m 35 s) —
  le moteur POINT 1 (TrackSource différenciée, SendProcessor, bus
  dynamiques, routage réel) compile avec **MSVC réel** sur
  `windows-2022` ; l'artefact installateur est produit. Le rendu sonore sur
  carte audio reste non testé (W-3).

## 3.3 Résultats POINT 1 intégral (commits `f3f6bb2`, `94fbfc2`, `5a425f0`) — sandbox

Toutes les commandes ci-dessous ont été réellement exécutées le 28 novembre 2026.

| Étape | Commande réelle | Résultat |
|---|---|---|
| Modèle C++ | `g++ -std=c++17 -Wall -Wextra -O1 -o /tmp/alpha-core-tests tests/alpha-core.test.cpp && /tmp/alpha-core-tests` | **11 groupes PASS** (groupe point 1 étendu : IDs stables outputTrackId/parent/targetId, validation setTrackRouting/setSend — existence/type/boucles/auto refusées, 12 types + automation, voies non audio neutralisées, migration, remapTrackReferences, plafond 8 départs) |
| Moteur comportemental | harnais JUCE 8.0.4 réel : `g++ -std=c++17 -O1 -pthread -ffunction-sections -fdata-sections -I<stubs> -I<JUCE 8.0.4>/modules -DJUCE_APP_CONFIG_HEADER="AppConfig.h" tests/engine-behaviour.test.cpp <objets JUCE mini> -Wl,--gc-sections -o behaviour -ldl && ./behaviour` | **BEHAVIOUR_OK — tous les tests comportementaux moteur PASS** (RC=0) |
| Tests JS | `node --test` sur les 9 fichiers | **71 tests, 71 pass, 0 fail** |
| Suite complète | `JUCE_MODULES_DIR=/tmp/JUCE bash tests/run.sh` | **5/5 étapes vertes** (RC=0) |
| Syntaxe JUCE 8 | `JUCE_MODULES_DIR=/tmp/JUCE bash tests/juce-syntax.sh` | OK (`-Werror`, Engine.h + hôte WebView2 + application de référence) |
| Livrable | `python3 UI/AlphaStudio/build.py` | `alpha-studio.html` : **1 224 696 octets** |

### Détail du harnais comportemental moteur (T1–T11, `tests/engine-behaviour.test.cpp`)

Ce harnais est **mesuré**, pas statique : il construit un `AlphaEngine` réel
avec le graphe JUCE 8.0.4, le pompe bloc par bloc et vérifie les
échantillons produits.

- **T1/T2/T3 — structure** : les 12 types réels sont publiés dans
  `stateJson` ; les voies non audio (marker/tempo/vidéo/arrange/règle/
  automation/dossier) ne sont jamais injectées dans le graphe audio ;
  routage A → Groupe résolu par **ID stable** ; boucle de routage refusée
  (via la validation du modèle) et signalée dans `routingIssues`.
- **T4 — départs mesurés** : prise pré-fader (nœud tap dédié, niveau
  indépendant du fader) et post-fader vérifiées échantillon par échantillon.
- **T5 — §M publication RT sûre** : contention de verrou provoquée pendant le
  pompage → **aucun bloc audio abandonné** (l'ancien try-lock abandonnait).
- **T6 — §E répartiteur MIDI** : notes horodatées réellement pompées par le
  thread `AlphaMidiDispatch` ; compteurs sent > 0, dropped == 0 ; plus de
  `sendMessageNow` dans le callback.
- **T7 — §J multi-enregistrement** : 2 pistes armées → 2 voies indépendantes,
  307 200 octets écrits par piste après 100 blocs, 1 clip créé par piste au
  stop (confirmé par probe5).
- **T8/T9 — §K sorties** : sortie physique indisponible **signalée** dans
  `routingIssues` (jamais silencieuse) ; rendu hors ligne produit un WAV réel.
- **T10 — §I mathématiques de canal** : sommation mono et inversion de
  polarité mesurées échantillon par échantillon ; panoramique (L > 0,6 ;
  R < −0,6 ; L+R ≈ 0 sur rampe de gain).
- **T11 — §Q concurrence réelle** : commandes structurelles (ajout/suppression
  de pistes, conversions de type) envoyées **pendant** le pompage audio :
  pompage continu (> 50 blocs), aucun crash, état cohérent.

Le harnais utilise l'API JUCE 8.0.4 réelle vérifiée par sondes :
`AudioProcessorGraph::setBusesLayout` accepte `discreteChannels(n)`
(probe4), `AudioGraphIOProcessor` dérive son play config des canaux totaux
du graphe, `addConnection` retourne bool.

### Corrections de tests statiques (couplage assumé)

- `tests/point1-native.test.js` (point1f) : les assertions `midiOutDevice`/
  `sendMessageNow` (ancienne architecture MIDI directe) sont remplacées par
  les exigences §E/§M : `AlphaMidiDispatch`, push horodaté, `dataRevision`,
  et **interdiction** de `sendMessageNow(`/`MidiOutput*` dans `TrackSource`.
- `tests/j2-j6-native.test.js` (j2s) : les départs normalisés attendent
  désormais `targetId` (cible stable) en plus de `targetTrack`.

### 3.4 CI des commits POINT 1 intégral (`f3f6bb2`, `94fbfc2`, `5a425f0`, `c2c67ab`)

Push vérifié le 28 novembre 2026 :

| Workflow | Run | Résultat |
|---|---|---|
| J1 Web Audio regression (suite JS complète + noyau C++ sur runner) | 46132972073 | **success** (24 s) |
| Windows JUCE/WebView2 build — jobs « Tests internes C++17, J1 et pont J2-J6 » et « Compilation Windows / WebView2 » (MSVC Release, ASIO SDK, Inno Setup, installation/désinstallation silencieuses) | 46132972085 | **success** (~4 min) — le moteur POINT 1 intégral (AlphaMidiDispatch, RecLane multi-pistes, ensureGraphIOChannels, taps pré-fader, .alpha étendu, statisticsJson verrouillé) compile avec **MSVC réel** sur `windows-2022` ; artefact installateur produit |

## 4. Ce qui N'A PAS été testé (limites honnêtes)

- **Chargement XML `.alpha` avec médias et plugins VST3 réels** : non testé —
  ne peut pas être déclaré validé (exigence utilisateur explicite).
- **Audio sur matériel** : ASIO sur carte réelle, latence, enregistrement
  multipiste, écoute Control Room sur moniteurs — aucun test matériel.
- **Compilation MSVC en local** : seule la CI Windows compile avec MSVC ; le
  sandbox ne fait que la vérification syntaxique JUCE 8 `-Werror` avec g++.
- **Installateur 0.5.1 sur une machine utilisateur** : installation/
  désinstallation silencieuses testées en CI uniquement.
- **Audit visuel intégral des 59 fenêtres dans un vrai Chromium**
  (`pageerror`) : jamais effectué.
- **Vidéo** : verrouillée avant test Windows utilisateur confirmé.
- **Rendu sonore réel de l'architecture POINT 1** (modes de rendu par type
  de canal, sommation Groupe/FX, départs SendProcessor, sorties MIDI
  physiques, bus dynamiques) : code réel, compilation JUCE 8 `-Werror`,
  **harnais comportemental mesuré BEHAVIOUR_OK** (échantillons vérifiés en
  sandbox, section 3.3) — mais **aucun son sur carte audio matérielle ni
  périphérique MIDI physique** : la sandbox n'a pas de matériel (W-1/W-3).
- La CI Windows (MSVC) des commits POINT 1 intégral est **vérifiée**
  (section 3.4 : runs 46132972073 et 46132972085, succès).

## 5. Reproduction

```bash
# Sandbox / Linux — suite complète (JUCE 8.0.4 requis pour l'étape syntaxe) :
git clone https://github.com/alphaproductionmg-pixel/ALPHAStudio-Mixte
cd ALPHAStudio-Mixte
# modules JUCE : codeload tag 8.0.4, conserver /modules (--strip-components=1)
JUCE_MODULES_DIR=/chemin/vers/JUCE bash tests/run.sh

# Noyau C++ seul :
g++ -std=c++17 -Wall -Wextra -O1 -o /tmp/alpha-core-tests tests/alpha-core.test.cpp
/tmp/alpha-core-tests

# Harnais comportemental moteur (nécessite JUCE 8.0.4 + objets mini-build,
# recette complète dans la section 3.3) :
#   tests/engine-behaviour.test.cpp → « BEHAVIOUR_OK » (RC=0)

# Livrable :
python3 UI/AlphaStudio/build.py
```


## Option 7 — tempo et signatures (branche isolée)

- Branche de travail : `work/option-7-tempo-signatures`. Aucun merge vers `arena`.
- Suite interne CI : **80/80 tests JavaScript PASS**, **11 groupes C++17 PASS**, tests du noyau, contrôle syntaxique JUCE et compilation syntaxique de `engine-behaviour.test.cpp` PASS (run `46140117251`).
- Test C++ autonome `tests/tempo-transport-runtime.test.cpp` : **compilé et exécuté**. Résultat : `OK — transport tempo/métrique temps réel, automation, frontières de temps.`
- Le test autonome vérifie le constructeur partagé `buildTempoSegments`, la position fractionnaire, les changements de BPM pendant la lecture, le découpage aux frontières, les signatures, le calcul des temps et la conservation de la carte Track en mode fixe.
- `tests/engine-behaviour.test.cpp` reste compilé en syntaxe, mais son banc complet n'est pas exécuté dans la CI. Le test audio matériel du métronome et de l'automation reste à effectuer sur une machine Windows avec périphérique audio.
- Compilation Windows/MSVC, génération de l'installateur Inno Setup 0.5.2, publication de l'exécutable et de l'installateur, puis test silencieux installation/désinstallation : **PASS** (run `46140117251`). Artefact installateur : `ALPHAStudio-Setup-0.5.2-x64`, ID `15261008067`.
- Aucune fusion ni modification de la branche `arena` ; l'intégration sera demandée seulement après validation complète de l'option 7 et du test Windows réel.
