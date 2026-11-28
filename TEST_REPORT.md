# TEST_REPORT — ALPHA Studio 0.5.2

Rapport des tests **réellement exécutés** pour la version 0.5.2
(28 novembre 2026 — POINT 1 : architecture réelle des pistes et des canaux,
corrections complémentaires et vérification indépendante). Aucun résultat
simulé : chaque ligne correspond à une commande exécutée dont le résultat est
vérifiable. Ce qui n'a pas été testé est listé explicitement en section 4.
Les sections 3 → 3.7 conservent les résultats **historiques** des livraisons
0.5.1 et des pushes POINT 1 précédents (compteurs de l'époque inclus) ; les
résultats de la tête de branche sont en section 2 et en sections **3.8** et
**3.9** (mission corrective finale POINT 1 : insertion et réconciliation PAR
IDENTITÉ, commit `4081b64`).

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
| Tests JS | `node --test tests/*.test.js` (10 fichiers : j1-core, j1-runtime, j1-static, j2-j6-native, cycle2-native, point1-native, point1-complementary-ui, repair-0.5, verified-results, disponibilite) | **83 tests, 83 pass, 0 fail** |
| Noyau C++ | `g++ -std=c++17 -Wall -Wextra -O1 -o /tmp/alpha-core-tests tests/alpha-core.test.cpp && /tmp/alpha-core-tests` | **12 groupes PASS** (dont 12.12 et 12.13, voir détail) — « OK — noyau C++ J2→J6 + audit v6 + disponibilité + sync C1/C2/C3 + cycle 2 + point 1 (pistes/canaux) + corrections complémentaires du point 1 (architecture pistes/dossiers/références) : 12 groupes de tests PASS. » |
| Moteur comportemental (JUCE 8.0.4 réel pompé) | harnais `tests/engine-behaviour.test.cpp` lié aux objets JUCE réels (recette §3.3) | **`BEHAVIOUR_OK`** — T1→T12 inchangés + **T13** `replaceState` par identité, **T14** sync moteur/modèle par identité, **T15** divergence moteur/modèle, **T16** persistance `.alpha` complète |
| Syntaxe JUCE 8 | `tests/juce-syntax.sh` avec modules JUCE 8.0.4 réels, `-Werror` (Engine.h, Source/Main.cpp hôte WebView2, application de référence) | OK — **ce n'est pas une compilation MSVC** |
| Livrable | `python3 UI/AlphaStudio/build.py` | `UI/AlphaStudio/alpha-studio.html` : **1 253 084 octets** (version 0.5.2, pont natif apparié par identité) |
| Hygiène | `git diff --check` | propre |

### Détail des 83 tests JS (par fichier)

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
- `point1-complementary-ui` (**12 tests, corrections complémentaires du
  POINT 1 — volets 4 et 5, puis vérification indépendante**) : cohérence moteur ↔ pont ↔ interface pour
  l'architecture des pistes et des canaux, exécutée avec le pont natif réel
  dans le faux navigateur (`tests/support/harness.js`) :
  - p1cx1 — la hiérarchie de dossiers publiée par le moteur est appliquée à
    l'affichage (`parent`, `parentId`, `kids` dans l'ordre réel, `open`) et
    les 12 types ne sont pas dégradés par ce câblage.
  - p1cx2 — l'état ouvert/replié d'un dossier survit aux publications
    suivantes (conservé par identifiant, jamais réinventé).
  - p1cx3 — `structureIssues` (réparations du noyau : cycle coupé, bus
    disparu réaffecté, id dupliqué régénéré) est exposé à l'interface avec
    `routingIssues`, et n'est **jamais** renvoyé dans le projet
    (`replaceState`) ; l'appartenance réelle, elle, est bien restituée.
  - p1cx4 — l'identité stable des bus (`busId` des pistes **et** des départs,
    `id` des bus) survit à l'aller-retour UI ↔ moteur ; pour un ancien projet
    sans identité, **aucun champ vide n'est inventé** (sinon `replaceState`
    écraserait l'identité réelle du modèle).
  - p1cx5 — `moveTrack`, `addBus` et `removeBus` passent par l'envoi
    **vérifié** : un refus du moteur (cycle de dossiers, bus introuvable)
    remonte avec son message réel et `ok:false` ; une acceptation renvoie
    `ok:true` et son `detail`.
  - p1cx6 — câblage réel de l'interface : rangement dans un dossier
    (`setTrackRouting` + `parent`), déplacement (`moveTrack` index/toIndex),
    duplication (`duplicateTrack`) et suppression (`removeTrack`) confirmées
    par le moteur ; une référence de dossier invalide ne masque plus une
    piste (`visibleTracks`).
  - p1cx7 — fenêtres : bus visés par **identité stable** (destination,
    `setBus`, `setBusRouting`), création/suppression de bus réelles (les
    annonces « non implémenté » et « bus fixes » ont disparu), départs
    transmis par `targetId`/`busId`, contrôle de structure étendu.
  - p1cx8 — pont : publication de `parent`/`kids`/`open`, signature d'état
    incluant type/appartenance/routage/départs (sinon aucun rafraîchissement),
    `structureIssues` exclu des données de projet, **livrable non périmé**.
  - p1cx9 — les **12 types** publiés 1:1 (aucune exclusion), identifiants
    uniques conservés, **représentation par type** vérifiée individuellement
    (dossier/marqueurs/tempo 26 px, règle 22 px, arrangeur 30 px ; canaux à
    événements à la hauteur réellement mémorisée dans le projet) et aucun type
    ne disparaît au retour vers le moteur (`replaceState`).
  - p1cx10 — **création des canaux** : les 12 types demandés depuis
    l'interface sont transmis tels quels au moteur (`channelType` vérifié pour
    chacun, nom présent), les entrées de menu transmettent réellement leur type
    (défaut corrigé : « Audio », « MIDI », « Instrument », « Dossier » et
    « Groupe » créaient tous une piste **audio**, et « FX » ouvrait le
    navigateur de greffons sans créer de canal), et le canal FX est créé
    réellement en stéréo — les formats mono/surround, non implémentés, sont
    annoncés comme tels sans rien créer.
  - p1cx11 — **pont natif apparié par identité** : un commit d'interface
    dont les canaux sont réordonnés, incomplets ou sans `parent` ne verse
    aucune propriété sur un autre canal (le commit positionnel versait le
    niveau/le bus/le routage d'une piste sur sa voisine) ; la ligne
    « Aucune piste » ne crée plus de canal fantôme `native_0`.
  - p1cx12 — **publication/commit cohérents** : `nativeIndex` vaut `-1` pour
    un identifiant inconnu (plus de conversion chiffre→indice), la signature
    de publication inclut `id` et `height` (un canal renommé ou redimensionné
    rafraîchit réellement l'affichage) et la sélection de l'interface n'est
    plus écrasée à chaque publication.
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
  interface fluide, audit A1→S9 — assertions de version **0.5.2** (iss,
  CMakeLists, Main.cpp, livrable HTML, workflow) après la montée 0.5.0 →
  0.5.1 → 0.5.2 ; `j2f` (cohérence sources J2-J6 / workflow / livrable)
  vérifie le nom d'installateur `ALPHAStudio-Setup-0.5.2-x64`.
- `verified-results` (8 tests) : vérification fonctionnelle des résultats
  (audit utilisateur) : envois vérifiés de bout en bout, persistance
  multi-format, médias disque-d'abord, `openRecent` réel.
- `disponibilite` (13 tests) : fonctions non implémentées annoncées comme
  telles ; Control Room réelle ; commandes réelles dans le livrable. Mise à
  jour cycle 2 : la mention « suivi de la carte de tempo non implémenté » a
  été remplacée par la vérification de l'implémentation **réelle**
  (`nativeChecked('setTrackTempo'`, `Engine::tempoTick`).

### Détail des 12 groupes C++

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
12. **point 1 intégral — références stables** (identité de bout en bout,
    routage validé, 12 types, migration) **et corrections complémentaires du
    POINT 1** (`testPoint1ComplementaryArchitecture`, 13 sous-groupes) :
    - 12.1 cycles de dossiers refusés **avant** modification (auto-
      appartenance, dossier inexistant, parent non-dossier, cycle direct
      A→B→A, cycle indirect A→B→C→A, déplacement d'un dossier dans son
      descendant, voie de timeline dans un dossier) — chaque refus laisse
      l'état et l'historique intacts.
    - 12.2 ancien projet **déjà cyclique** chargé : réparation bornée (un
      seul lien coupé par boucle, profondeur maximale conservée, aucune
      piste supprimée) et publiée dans `structureNotes` → `structureIssues`.
    - 12.3 suppression d'un dossier multi-niveaux : enfants réaffectés au
      dossier du dessus, aucun orphelin, aucune référence invalide.
    - 12.4 identifiants stables et uniques sur tout le cycle de vie
      (créations, duplications de pistes et de dossiers, renommages,
      déplacement réel avec sous-arbre, reload) ; la copie d'un dossier ne
      reprend pas les enfants de l'original.
    - 12.5 suppressions multi-référencées : piste référencée (destination de
      routage, cible de départ, dossier parent) et **bus référencé** —
      nettoyage/réaffectation réels, réparations signalées.
    - 12.6 les **12 types** vérifiés individuellement (création, type refusé
      inconnu, propriétés, comportement structurel, conversion, reload).
    - 12.7 identifiants dupliqués ou absents et bus d'anciens projets
      (sans `id`) : détectés et réparés à la normalisation.
    - 12.8 instantanés appariés par **ID stable** (suppression, rechargement).
    - 12.9 commit d'interface partiel (`replaceState`) : hiérarchie,
      routage et bus conservés quand les clés sont absentes.
    - 12.10 routage structurel : boucles refusées, destinations validées,
      reload restauré exactement.
    - 12.11 commandes **telles que l'interface les émet** : bus visé par
      identité stable (`setTrackRouting`/`addSend`/`setSend`/`setBus`/
      `setBusRouting` avec `busId`), `addBus`/`removeBus` réels (nom unique,
      type Groupe/FX obligatoire, au moins un bus conservé, références
      réaffectées et signalées), réordonnancement de bus suivi par identité
      et non par indice, sortie de dossier (racine), reload exact.
    - **12.12 `replaceState` apparié par identifiant stable** (défaut
      prioritaire de la vérification indépendante) — huit scénarios sur les
      valeurs réelles du modèle : réorganisation multi-pistes (ordre C, B, A,
      F, G, D appliqué, chaque piste gardant **son** `parent`, **sa**
      destination, **son** `busId`, mono/phase et départs) ; document partiel
      sans `parent` ni `outputTrackId` ni `busId` (hiérarchie et routage
      conservés) ; **clé présente mais vide** = modification volontaire
      (appartenance et destination réellement retirées) ; piste absente du
      document **conservée** avec note publiée ; **nouvelle piste sans id**
      (identifiant unique fabriqué, aucune propriété héritée d'une voisine) ;
      **ancien document sans AUCUN id** (repli positionnel historique, aucune
      note parasite) ; **référence disparue** (un document périmé qui déclare
      un dossier/une destination supprimé ne réintroduit rien, réparations
      publiées) ; **bus sans identifiant** dans le document (identité héritée
      par le nom, champs absents conservés).
    - **12.13 bus dans `replaceState`** — réorganisation des bus (ordre du
      document appliqué, chaque bus gardant son nom, son niveau et sa sortie
      physique, indices de pistes et de départs **résolus par id** dans le
      nouvel ordre) ; **document partiel** (deux bus sur quatre listés : les
      deux autres sont **conservés** avec note, aucune référence cassée) ;
      **ancien document sans id de bus** (appariement par nom, identifiants du
      projet retrouvés et non remplacés) ; clé déclarée vs absente sur un bus ;
      bus réellement **nouveau** (id unique, type FX).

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

### Détail du harnais comportemental moteur (T1–T16, `tests/engine-behaviour.test.cpp` ; T17–T22 en section 3.9 ; T23–T28 en section 3.10)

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
- **T12 — architecture pistes/dossiers/bus sur le moteur réel** (ajouté par
  les corrections complémentaires du POINT 1) : création de 5 canaux de types
  différents et vérification de leur appartenance **côté moteur ET côté
  modèle** ; cycles de dossiers refusés **sans aucun effet** sur le graphe ;
  type inconnu refusé (aucune piste fantôme créée) ; routage A→Groupe puis
  **déplacement réel** de la piste, mesuré dans le graphe
  (`countConn(graph, faderId, tapId) == 2`) ; bus créés et supprimés **par
  identité stable** avec recâblage mesuré et `structureIssues` publié ;
  **persistance `.alpha` réelle** : sauvegarde, divergence volontaire de
  l'état, rechargement → hiérarchie de dossiers, bus et routage restaurés,
  aucun cycle. Résultat : `T12 architecture pistes/dossiers/bus (moteur
  réel) : PASS` puis `BEHAVIOUR_OK`.

- **T13 — `replaceState` par identité stable sur le moteur réel**
  (`testReplaceStateIdentity`) : cinq scénarios exécutés sur un `AlphaEngine`
  vivant — commit **réordonné** (B, A, G, D : ordre appliqué, types/noms/
  appartenance/destination/bus remis sur **leur** canal, routage A→G
  **recâblé dans le graphe** (`countConn == 2`), modèle du noyau aligné) ;
  commit **partiel** (structure, bus et niveaux conservés, renommage appliqué) ;
  commit **incomplet** (les 4 canaux absents du document sont conservés,
  l'édition appliquée, la note « incomplet » publiée dans `structureIssues`) ;
  **nouvelle piste sans id** (identité unique, aucune propriété héritée, nœuds
  du graphe réellement créés) ; **référence disparue** (piste G supprimée puis
  redéclarée par un document périmé : `outputTrackId` vidé côté moteur **et**
  côté modèle, aucun canal recréé, réparation publiée). `pump()` audio réel
  après chaque scénario : la piste routée reste câblée, les 4 canaux sonnent.
  Résultat : `T13 replaceState par identité stable (moteur réel + graphe) :
  PASS`.
- **T14 — synchronisation moteur ↔ modèle par identité**
  (`testEngineIdentitySync`) : chaque canal doit rester attaché au **même
  objet** du moteur (donc aux mêmes nœuds `srcId`/`tapId`/`faderId`, aux mêmes
  greffons et aux mêmes voies de prise). Scénarios : suppression d'une piste
  **au milieu** (les canaux suivants gardent leurs nœuds, l'ordre du moteur
  suit le modèle) ; **déplacement** aller/retour (l'objet de chaque canal le
  suit) ; suppression d'un **bus au milieu** (les autres bus gardent leur
  objet, la piste concernée est **recâblée** sur un bus existant, mesuré) ;
  **réorganisation des bus depuis l'interface** (`replaceState` : ordre inversé
  appliqué au modèle **et** au moteur, chaque bus conserve ses nœuds, chaque
  piste reste câblée sur **son** bus) ; **enregistrement réel** (3 pistes
  armées → 3 voies, octets écrits, puis suppression d'une piste **pendant** la
  prise : sa voie est détachée, aucune voie ne référence le canal supprimé, les
  canaux survivants gardent **leur** fichier et leur prise est importée sur le
  bon canal). Résultat : `T14 synchronisation moteur/modèle par identité
  (pistes, bus, prises) : PASS`.
- **T15 — divergence moteur/modèle et `.alpha`** (`testEngineModelDivergence`) :
  un canal est retiré du **graphe seul** (sans commande du modèle), puis
  `syncCoreFromEngine` est exécuté : les propriétés que le moteur ne porte pas
  (hauteur, verrouillage, périphérique d'entrée, transposition) et les notes
  MIDI restent sur **leur** canal ; réalignement du moteur par identité ;
  sauvegarde `.alpha` puis rechargement → les trois canaux reviennent avec
  leurs identifiants, leurs hauteurs et leurs notes (modèle **et** moteur).
  Même scénario côté **bus** (retrait moteur seul, resynchronisation,
  réalignement). Résultat : `T15 divergence moteur/modèle et .alpha (identité
  des canaux) : PASS`.
- **T16 — persistance `.alpha` complète et compatibilité ascendante**
  (`testAlphaPersistence`) : projet réel (dossier, piste audio, instrument avec
  2 notes MIDI, groupe, bus ajouté, départ pré-fader vers le groupe et départ
  vers le bus, automation 2 points, EQ 3 bandes activé, dispositions/verrou/gel,
  quick control, **instantané de mixage** pris avant une modification de
  niveau) → `saveProject` → divergence volontaire → `loadProject` : tout
  revient sur le **bon** canal, y compris l'instantané, dont le **rappel après
  rechargement** restaure le niveau d'origine. Puis un `.alpha` **ancien**
  (écrit à la main, sans élément `<STATE>`) est chargé par le chemin historique
  (identifiants, hiérarchie de dossiers, mono/phase, entrée physique, départ,
  bus, tempo conservés) et son **ré-enregistrement** le migre en `.alpha`
  complet. Résultat : `T16 persistance .alpha complète + compatibilité
  ascendante : PASS`.

**Contre-preuves exécutées** (le code corrigé est nécessaire, les tests ne sont
pas décoratifs) : avec `AlphaProjectCore.h` de `HEAD~`, T13 échoue **15 fois**
puis **segmentation fault** (exit 139) ; avec `Engine.h` de `HEAD~`, T14/T15/T16
échouent **33 fois** (11 + 11 + 11, exit 1) ; en retirant seulement l'élément
`<STATE>` du `.alpha`, T15/T16 échouent **16 fois** ; avec la fusion des bus
antérieure, le scénario « document partiel » de 12.13 **avorte**
(`Assertion 'core.state.buses.size () == 4' failed`, exit 134) ; avec
`native-bridge.js` de `HEAD~`, `p1cx11` et `p1cx12` échouent (`AssertionError`).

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
- `tests/point1-native.test.js` (point1g) et `tests/j2-j6-native.test.js`
  (j2f) — vérification indépendante : point1g vérifiait la forme
  **positionnelle** de l'appariement moteur/modèle
  (`if (ti < core.state.tracks.size()) ts = core.state.tracks[ti];`) et la
  création des bus « au nombre »
  (`while (buses.size() < core.state.buses.size()) createBus();`), c'est-à-dire
  exactement le défaut corrigé. Ses assertions ont été **renforcées** vers la
  forme corrigée (`coreTrackIndexOf (t->id)`, `reconcileTracksWithCore()`,
  `reconcileBusesWithCore()`, `detachRecordingLanesOf()`, `sameInserts()`,
  élément `<STATE>` du `.alpha`) **et** l'absence des formes anciennes est
  désormais vérifiée ; j2f attend le nom d'installateur
  `ALPHAStudio-Setup-0.5.2-x64`. Aucun test n'a été supprimé, contourné ni
  assoupli.

### 3.4 CI des commits POINT 1 intégral (`f3f6bb2`, `94fbfc2`, `5a425f0`, `c2c67ab`)

Push vérifié le 28 novembre 2026 :

| Workflow | Run | Résultat |
|---|---|---|
| J1 Web Audio regression (suite JS complète + noyau C++ sur runner) | 46132972073 | **success** (24 s) |
| Windows JUCE/WebView2 build — jobs « Tests internes C++17, J1 et pont J2-J6 » et « Compilation Windows / WebView2 » (MSVC Release, ASIO SDK, Inno Setup, installation/désinstallation silencieuses) | 46132972085 | **success** (~4 min) — le moteur POINT 1 intégral (AlphaMidiDispatch, RecLane multi-pistes, ensureGraphIOChannels, taps pré-fader, .alpha étendu, statisticsJson verrouillé) compile avec **MSVC réel** sur `windows-2022` ; artefact installateur produit |

### 3.5 Résultats — corrections complémentaires du POINT 1 (sandbox, 28 novembre 2026)

Périmètre : architecture des pistes et des canaux (hiérarchie de dossiers,
intégrité des identifiants et des références, routage structurel, les 12
types, cohérence moteur ↔ pont ↔ interface). **Hors MIDI.** Toutes les
commandes ci-dessous ont été exécutées dans la sandbox ; aucune n'est
simulée.

| Vérification | Commande réelle | Résultat |
|---|---|---|
| Modèle C++ (12 groupes, dont 12.1→12.11 des corrections complémentaires) | `g++ -std=c++17 -Wall -Wextra -O1 -o /tmp/alpha-core-tests tests/alpha-core.test.cpp && /tmp/alpha-core-tests` | **12 groupes PASS** (RC=0), message final « … + corrections complémentaires du point 1 (architecture pistes/dossiers/références) : 12 groupes de tests PASS. » |
| Moteur comportemental (T1→T12, `AlphaEngine` réel pompé bloc par bloc) | recette §3.3 (JUCE 8.0.4 + objets mini-build) → `/tmp/alpha-engine-test/behaviour` | **`T12 architecture pistes/dossiers/bus (moteur réel) : PASS`** puis **`BEHAVIOUR_OK`** (RC=0) ; T1→T11 inchangés, **aucun test existant assoupli** |
| Tests JS (10 fichiers, dont le nouveau `point1-complementary-ui.test.js`) | `node --test tests/*.test.js` | **81 tests, 81 pass, 0 fail** |
| Suite complète | `JUCE_MODULES_DIR=/tmp/JUCE bash tests/run.sh` | **5/5 étapes vertes** (RC=0) |
| Syntaxe JUCE 8 `-Werror` (Engine.h, hôte WebView2, application de référence) | `JUCE_MODULES_DIR=/tmp/JUCE bash tests/juce-syntax.sh` | OK — **vérification syntaxique g++, pas une compilation MSVC** |
| Livrable regroupé | `python3 UI/AlphaStudio/build.py` | `UI/AlphaStudio/alpha-studio.html` : **1 248 814 octets** |
| Hygiène | `git diff --check` | propre |

Le test JS existant `j2s` (remplacement d'état C1/C2) a révélé un défaut réel
du pont : un champ `busId` **vide** était inventé sur chaque départ, ce qui
aurait écrasé l'identité réelle du bus déjà présente dans le modèle lors d'un
commit partiel. Le défaut a été **corrigé dans le code** (le champ n'est
ajouté que si le projet publie une identité) puis la suite relancée : le test
`j2s` n'a été ni modifié ni assoupli.

### 3.6 CI des corrections complémentaires du POINT 1 (push `7713033..1d4a68f`)

Push du 28 novembre 2026 contenant les commits `dfda979` (modèle + moteur +
tests C++) et `1d4a68f` (pont/UI + tests + docs). Les deux workflows ont
tourné sur la tête de push `1d4a68f19ab49aa211f06a7a36243f1c8d4b7882` :

| Workflow | Run | Jobs | Résultat |
|---|---|---|---|
| Windows JUCE/WebView2 build | **46179360294** | « Tests internes C++17, J1 et pont J2-J6 » (JUCE 8.0.4 cloné, `JUCE_MODULES_DIR` posé, `tests/run.sh` complet : 12 groupes C++, 80 tests JS, syntaxe JUCE `-Werror`) puis « Compilation Windows / WebView2 » (MSVC Release, ASIO SDK 2.3.4, Inno Setup, installation/désinstallation silencieuses) | **success** (3 min 56 s) |
| J1 Web Audio regression | **46179360295** | `bash tests/run.sh` (runner ubuntu, sans modules JUCE) | **success** (32 s) |

Ce que la CI prouve réellement : le modèle et le moteur des corrections
complémentaires (`canParent`, `repairParentHierarchy`, `moveTrack`,
`addBus`/`removeBus`, `BusState.id`/`TrackState.busId`/`SendState.busId`,
`dropReferencesTo`, `.alpha` avec `BUS`/`SEND`) **compilent avec MSVC réel en
Release `-Werror`** sur `windows-2022` et l'installateur est produit. Ce
qu'elle ne prouve pas : aucun son sur carte audio matérielle, aucun plugin
VST3 réel, aucune installation sur une machine utilisateur (W-1/W-2/W-3, C3).

### 3.7 CI des commits de finalisation (`54fe310`, `8fa6dc3`)

| Commit | Contenu | Workflow | Run | Résultat |
|---|---|---|---|---|
| `54fe310` | représentation fidèle des 12 types (pont) + test p1cx9 + docs | Windows JUCE/WebView2 build | **46179901343** | **success** (4 min 45 s) |
| `54fe310` | idem | J1 Web Audio regression | **46179901350** | **success** (26 s) |
| `8fa6dc3` | création des canaux fidèle au type choisi (12 types) + test p1cx10 + docs | Windows JUCE/WebView2 build (headSha `8fa6dc35a287295de9861240fe111feaef71925c`) | **46180355060** | **success** — jobs « Tests internes C++17, J1 et pont J2-J6 » **success** et « Compilation Windows / WebView2 » **success** |
| `8fa6dc3` | idem | J1 Web Audio regression | **46180355098** | **success** (33 s) |

Le job « Tests internes » de la CI rejoue `tests/run.sh` avec JUCE 8.0.4
réellement cloné (`JUCE_MODULES_DIR`) : 12 groupes C++, **81 tests JS** et la
syntaxe JUCE `-Werror` sont donc verts **sur le runner**, pas seulement en
sandbox. Le job « Compilation Windows / WebView2 » compile le moteur et l'hôte
en **MSVC Release** (ASIO SDK 2.3.4, WebView2 1.0.1901.177), construit
l'installateur Inno Setup et exécute une installation/désinstallation
silencieuse.

### 3.8 Résultats — vérification indépendante du POINT 1 et version 0.5.2 (commit `9c9f2d0`, 28 novembre 2026)

Périmètre : défauts structurels complémentaires du POINT 1 (architecture des
pistes, canaux, dossiers, bus) signalés par la vérification indépendante, plus
la synchronisation de version. Toutes les commandes ci-dessous ont été
exécutées ; aucune n'est simulée.

| Vérification | Commande réelle | Résultat |
|---|---|---|
| Modèle C++ (12 groupes, dont **12.12** et **12.13**) | `g++ -std=c++17 -Wall -Wextra -O1 -o /tmp/alpha-core-tests tests/alpha-core.test.cpp && /tmp/alpha-core-tests` | **12 groupes PASS** (RC=0), 0 échec |
| Moteur comportemental (**T1→T16**, `AlphaEngine` réel pompé) | recette §3.3 → `/tmp/alpha-engine-test/behaviour` | **`BEHAVIOUR_OK`** (RC=0) — T13, T14, T15, T16 PASS ; T1→T12 inchangés |
| Tests JS (10 fichiers) | `node --test tests/*.test.js` | **83 tests, 83 pass, 0 fail** |
| Suite complète | `JUCE_MODULES_DIR=/tmp/JUCE bash tests/run.sh` | **5/5 étapes vertes** (RC=0) |
| Livrable regroupé | `python3 UI/AlphaStudio/build.py` | `UI/AlphaStudio/alpha-studio.html` : **1 253 084 octets** |
| Cohérence de version | `grep -rn "0\.5\.1"` sur les sources, l'installateur, la CI, le livrable et les tests | **0 occurrence** hors mentions **historiques** (CHANGELOG 0.5.1, ISSUE_TRACKER colonne Version, ETAPES §8, POINT1-INTEGRAL §commits, runs CI 3.1/3.4) |
| Hygiène | `git diff --check` | propre |

CI du commit `9c9f2d0eea9b96cc2fb068ddd04f0df061736d69` :

| Workflow | Run | Jobs | Résultat |
|---|---|---|---|
| Windows JUCE/WebView2 build | **46187200706** | « Tests internes C++17, J1 et pont J2-J6 » (JUCE 8.0.4 cloné, `tests/run.sh` complet : 12 groupes C++, **83 tests JS**, syntaxe JUCE `-Werror`) puis « Compilation Windows / WebView2 » (MSVC **Release**, ASIO SDK 2.3.4, WebView2 1.0.1901.177, Inno Setup, installation/désinstallation silencieuses) | **success** (4 min 23 s) — les deux jobs verts |
| J1 Web Audio regression | **46187200700** | `bash tests/run.sh` (runner ubuntu) | **success** (35 s) |

Artefacts produits par la CI Windows : **`ALPHAStudio-Setup-0.5.2-x64`**
(9 278 034 octets — installateur aux métadonnées 0.5.2) et
`ALPHA-Studio-Windows` (12 199 128 octets).

La tête de branche (commit de documentation `3d4c73a`, hors filtres de chemins
du push) a été recompilée par un run déclenché manuellement :
**46188120868** — « Tests internes C++17, J1 et pont J2-J6 » **success** et
« Compilation Windows / WebView2 » **success**, artefact
**`ALPHAStudio-Setup-0.5.2-x64`** (9 279 297 octets). Ce que la CI prouve : le modèle,
le moteur et l'hôte WebView2 corrigés **compilent en MSVC Release `-Werror`**
sur `windows-2022`, les tests internes y sont rejoués verts et l'installateur
0.5.2 est construit puis installé/désinstallé silencieusement. Ce qu'elle ne
prouve pas : aucun son sur carte audio matérielle, aucun greffon VST3 réel,
aucune installation sur une machine utilisateur (W-1/W-2/W-3, C3).

### 3.9 Résultats — mission corrective finale POINT 1 : insertion et réconciliation PAR IDENTITÉ (commit `4081b64`, 28 novembre 2026)

Périmètre : défaut d'**insertion en tête/au milieu** d'une liste réordonnée
(pistes **et** bus) signalé par la vérification indépendante, plus l'inspection
obligatoire de **toute dépendance positionnelle restante** (`applyCoreState`,
`syncCoreFromEngine`, `syncInsertsToCore`, `syncClipsFromCore`,
`reconcileTracksWithCore`, `reconcileBusesWithCore`,
`reconcileInsertsWithCore`, `reconcileBusInsertsWithCore`, pistes armées, voies
d'enregistrement, départs et destinations de routage). Détail des défauts, des
causes exactes et des corrections : `POINT1-INTEGRAL.md` §10. Toutes les
commandes ci-dessous ont été réellement exécutées ; aucune n'est simulée.

| Vérification | Commande réelle | Résultat |
|---|---|---|
| Modèle C++ (12 groupes) | `g++ -std=c++17 -Wall -Wextra -O1 -o /tmp/alpha-core-tests tests/alpha-core.test.cpp && /tmp/alpha-core-tests` | **12 groupes PASS** (RC=0), 0 échec |
| Moteur comportemental (**T1 → T22**, `AlphaEngine` réel pompé) | recette §3.3 → `stdbuf -o0 /tmp/alpha-engine-test/behaviour` | **RC=0 — `BEHAVIOUR_OK`**, 0 ECHEC ; T17, T18, T19, T20, T21, **T22** PASS ; T1 → T16 **sans régression** |
| Tests JS (10 fichiers) | `node --test tests/*.test.js` | **83 tests, 83 pass, 0 fail** |
| Suite complète | `JUCE_MODULES_DIR=/tmp/JUCE bash tests/run.sh` | **5/5 étapes vertes** (RC=0) |
| Livrable regroupé | `python3 UI/AlphaStudio/build.py` (exécuté par `tests/run.sh`) | `UI/AlphaStudio/alpha-studio.html` : **1 253 084 octets**, **inchangé** (aucune édition d'`UI/AlphaStudio/src/*` ni de `native-bridge.js` dans cette mission) |
| Hygiène | `git diff --check` | **propre** (RC=0) |
| Périmètre des fichiers | `git status --porcelain` après commit | 3 fichiers : `Engines/ALPHA-Studio/Source/Engine.h`, `Engines/ALPHA-Studio/Source/AlphaProjectCore.h`, `tests/engine-behaviour.test.cpp` |

#### Nouveaux tests comportementaux (T17 → T22, 221 vérifications réelles)

Le harnais passe de 345 à **566 vérifications** (`CHECK`). Chaque vérification
porte sur des **valeurs réelles** : identifiants de nœuds du graphe audio
(`srcId`, `tapId`, `faderId`, nœuds de départ, nœuds d'insert — comparés par
`uid`), connexions réelles du graphe (`countConn`/`countFrom`/`countTo`), état
publié à l'interface (`stateJson()`) et fichiers de prise réellement écrits.
Aucune assertion sur la présence d'un nom de fonction ou d'une chaîne dans le
code source.

- **T17 — insertion d'une piste EN PREMIÈRE position** (4 pistes + groupe +
  dossier préexistants) : signatures de nœuds mémorisées **avant** ; chaque
  ancienne piste conserve **exactement** ses nœuds ; ordre final du moteur =
  ordre du modèle ; routages (`outputTrackId`, `parent`) et inserts restés sur
  leur propriétaire ; **aucun** nœud préexistant réaffecté à la piste neuve
  (comparaison de la liste complète des uid des canaux) ; aucune identité
  provisoire publiée ; graphe vivant après pompage.
- **T18 — insertion AU MILIEU + réorganisation simultanée** : identités et nœuds
  par piste ; inserts et départs restés au propriétaire initial ; appartenance
  et destination intactes ; niveaux et types restés sur leur canal ; connexions
  réelles groupe → membres mesurées (`countConn == 2`).
- **T19 — insertion et réorganisation des BUS** (bus neuf en **1re** position,
  puis **au milieu**) : chaque bus conserve SES nœuds (`id`, `tapId`, départs,
  inserts) ; le bus neuf a ses propres nœuds ; noms et sortie physique restés
  sur leur bus ; **les pistes pointent toujours vers les bons bus**, mesuré sur
  les connexions réelles `faderId → busHeadOf(bus)` (2 canaux) ; affectations
  `busId` conservées par identité ; signatures des pistes inchangées.
- **T20 — suppressions + insertions + réorganisation combinées** : les
  survivants gardent leur identité **et** leurs nœuds ; aucun objet supprimé ne
  réapparaît (uid absents du graphe) ; voies de prise et fichiers conservés ;
  aucune identité provisoire publiée.
- **T21 — enregistrement RÉEL pendant une modification structurelle** (3 pistes
  armées, prise démarrée dans le harnais, insertion **et** suppression pendant
  la prise) : voies de prise attachées aux **bons** objets et aux **bons
  fichiers** ; octets réellement écrits accessibles ; voie du canal supprimé
  **détachée** ; pompage audio réel pendant et après (aucun pointeur invalide ni
  corruption) ; aucune prise importée sur la piste ajoutée pendant
  l'enregistrement ; identités conservées jusqu'au bout de la prise.
- **T22 — inserts de bus : commandes réelles, identité et conservation** (40
  vérifications) : un greffon différent déclaré sur chaque bus **par identité**
  (`busId`) ; chaque bus porte SON greffon (nom **et** uid réels) ; **aucune
  piste** ne reçoit de greffon (moteur et modèle) ; `busId` inconnu **refusé**
  sans effet ; inserts **conservés après publication d'état** (`stateJson()`) et
  après `syncInsertsToCore()` ; réellement publiés à l'interface ; chaque
  greffon **suit son bus** lors d'une réorganisation ; survivants intacts après
  suppression d'un bus au milieu ; le greffon du bus supprimé ne réapparaît
  **sur aucun autre bus** ; publication honnête après suppression ; bypass
  inscrit sur le **bon** bus uniquement.

Les libellés de fin de test sont désormais **honnêtes** : `rapport()` n'affiche
`PASS` que si **aucune** vérification du test n'a échoué (`FAIL (n
vérification(s) en échec)` sinon). Aucun test existant (T1 → T16) n'a été
supprimé, contourné, désactivé ni affaibli.

#### Contre-preuves exécutées (le code corrigé est nécessaire)

| État du code | Résultat réel du harnais |
|---|---|
| `Engine.h` + `AlphaProjectCore.h` du commit `0c19f29` (schéma `pending_`), tests T17 → T22 présents | **RC=1 — 44 ECHEC** : T17 **4**, T18 **3**, T19 **10**, T20 **1**, T21 **6**, T22 **20**. Libellés réels : « A a conservé SES nœuds (src/tap/fader/départ) », « aucun nœud existant n'a été réaffecté à la nouvelle piste », « le bus 1/3/4 a conservé SES nœuds », « A/B/C toujours câblée sur SON bus », « tous les survivants ont conservé leurs nœuds », « chaque voie a conservé SON fichier après l'insertion », « la voie du canal supprimé est détachée », « aucune prise importée sur la piste ajoutée pendant l'enregistrement », « inserts de bus conservés après une publication d'état », « insert ajouté au bus 1 par identité », « bypass réellement inscrit sur le bus visé » |
| réconciliations corrigées, `resolveTrackOutput()` **inchangé** | **5 ECHEC** (T19 uniquement) : câblages piste → bus perdus — preuve que la résolution du bus **par nom** était un défaut **indépendant** |
| réconciliations + routage corrigés, `syncInsertsToCore()` et commandes d'insert **inchangés** | **20 ECHEC** (T22 uniquement) ; messages réels pré-correction : `addInsert {kind:"bus"}` → « Greffon introuvable dans la liste analysée : VST3\|Comp\|Alpha\|1001 — lancer « Périphériques ▸ Gestionnaire de greffons ▸ Analyser ». », `setInsertBypass {kind:"bus"}` → « Indice d'insert invalide » |
| code final `4081b64` | **RC=0 — `BEHAVIOUR_OK`**, T1 → T22 PASS |

#### CI du commit `4081b643301a11737f170415bc361bfc30f7c1bf`

| Workflow | Run | Jobs | Résultat |
|---|---|---|---|
| Windows JUCE/WebView2 build | **46191787217** | « Tests internes C++17, J1 et pont J2-J6 » (JUCE 8.0.4 cloné, `tests/run.sh` complet : 12 groupes C++, **83 tests JS**, syntaxe JUCE `-Werror`) puis « Compilation Windows / WebView2 » (MSVC **Release** VS 2022, ASIO SDK, WebView2, Inno Setup, **installation/désinstallation silencieuses**) | **success** (4 min 05 s) — les deux jobs verts, **15 étapes** du job Windows en `success` dont « Compiler ALPHA Studio », « Construire l'installateur Inno Setup 0.5.2 » et « Test silencieux installation / désinstallation » |
| J1 Web Audio regression | **46191787290** | `bash tests/run.sh` (runner ubuntu) | **success** (25 s) |

Artefacts produits par la CI Windows : **`ALPHAStudio-Setup-0.5.2-x64`**
(**9 280 953 octets** — installateur aux métadonnées 0.5.2) et
**`ALPHA-Studio-Windows`** (**12 202 297 octets**).

**Compilation de la TÊTE FINALE de la branche.** Le commit `4081b64` touche
`Engines/ALPHA-Studio/Source/**` et `tests/**` : les filtres de chemins du
workflow ont donc déclenché les deux runs ci-dessus **automatiquement** au push.
Le commit de documentation qui les suit (présents fichiers `.md`, hors filtres)
ne déclenche rien : un run `workflow_dispatch` est lancé **sur cette tête
finale** dès le push, afin que la compilation MSVC Release, l'installateur et
les tests d'installation/désinstallation silencieuses portent bien sur la tête
de branche et non sur un commit intermédiaire. Son identifiant, ses jobs et ses
artefacts sont reportés dans le **rapport final de mission** (12 points) rendu à
l'utilisateur, et dans `POINT1-INTEGRAL.md` §10.9.

Ce que la CI prouve : le modèle et le moteur corrigés **compilent en MSVC
Release `-Werror`** sur `windows-2022`, les tests internes (12 groupes C++ +
83 tests JS + syntaxe JUCE) y sont rejoués verts, l'installateur 0.5.2 est
construit puis installé/désinstallé silencieusement. Ce qu'elle ne prouve pas :
aucun son sur carte audio matérielle, aucun greffon VST3 réel chargé (donc
**instanciation** des inserts de bus non prouvée — leur identité, leur
conservation et leur publication le sont, T22), aucune installation sur une
machine utilisateur (W-1/W-2/W-3, C3).

### 3.10 Résultats — mission corrective finale POINT 1 : synchronisation RÉELLE des paramètres et de l'état binaire des inserts VST3 des bus (commit `b24e117`, 28 novembre 2026)

Tous les résultats ci-dessous sont des exécutions réelles dans la sandbox
(Linux, g++ 13, JUCE 8.0.4, `-O1`), le 28 novembre 2026. Détail des défauts,
causes et corrections : `POINT1-INTEGRAL.md` §11.

**Harnais comportemental moteur (`tests/engine-behaviour.test.cpp`, T1 → T28).**

| Suite | Résultat mesuré |
|---|---|
| Code HEAD `573f882` + T23→T28 (contre-preuve) | **45 ECHEC** (T23 : 9, T24 : 7, T25 : 9, T26 : 8, T27 : 7, T28 : 5), `BEHAVIOUR_ECHECS=45` |
| Code corrigé `b24e117`, suite complète T1 → T28 | **0 ECHEC**, `BEHAVIOUR_OK — tous les tests comportementaux moteur PASS`, exit 0 |

Les T23→T28 s'appuient sur un processeur de test déterministe
(`alphatest::GainPlugin`, sortie = entrée × Gain × (0,5 + Mix), compteurs
internes d'états appliqués/rejetés et de blocs traités) **réellement instancié
dans le graphe par le chemin de production** : `findPlugin` →
`AudioPluginFormatManager::createPluginInstanceAsync` (format de test
`ALPHA Test` enregistré dans le moteur) → `addBusInsert` →
`reconcileBusInsertsWithCore` → `applyInsertStateToProcessor` →
`AudioProcessorParameter::setValueNotifyingHost` /
`AudioProcessor::setStateInformation`. Aucun VST3 commercial n'étant
installable dans l'environnement, c'est le chemin réel de transmission qui est
vérifié, pas une simulation : les valeurs lues sont celles du **processeur
vivant** (`getParameters()[k]->getValue()` sur le nœud du graphe), les
identités d'instances sont les `nodeID` réels, et le T28 mesure le **signal
rendu** dans un fichier WAV (`renderOffline` + `windowRms`).

Vérifications clés réellement exécutées (extraits) :

- T23 : `setInsertParameter` 0,25 → le processeur vivant porte 0,25 (HEAD :
  resté 1,0) ; deux `applyCoreState` + `stateJson` ne ramènent pas la valeur ;
  seconde valeur 0,7 appliquée **sur la même instance** (même `nodeID`) ;
  bypass indépendant des paramètres.
- T24 : Gain 0,3 puis Mix 0,9 — chaque paramètre atteint SA cible, aucune
  réinitialisation croisée ; valeur 3,5 bornée à 1,0 sur le processeur ;
  indice 7 (au-delà des 2 paramètres réels) **refusé explicitement** par le
  modèle.
- T25 : état binaire (0,4 / 0,7) → `setStateInformation` REÇU (compteur +1)
  et paramètres réels chargés ; 2 réconciliations + publication : **aucune
  restauration inutile** (compteur stable) ; second état (0,9 / 0,2) appliqué
  sans changement d'identité (même `nodeID`) ; base64 invalide refusé par le
  modèle (rien de transmis) ; état décodable mais incompatible (4 octets)
  rejeté proprement par le greffon, paramètres vivants conservés, modèle
  republié sur l'état RÉEL.
- T26 : configuration complète (état 0,3/0,8 + bypass), déréglage volontaire,
  rechargement `.alpha` puis `.alphaproj` : instance recréée, paramètres
  RÉELS restaurés depuis le fichier, bypass restauré, réconciliation conserve.
- T27 : deux inserts sur le bus 1 + un sur le bus 2 ; `moveInsert` → **mêmes
  instances réordonnées** (nodeID croisés mesurés) ; paramètre appliqué au bon
  emplacement ; réorganisation des BUS (`std::swap` modèle + `applyCoreState`)
  → chaque bus garde SES inserts et leurs valeurs ; `removeInsert` → la bonne
  instance part, l'autre vit et reçoit ses valeurs.
- T28 : rendu hors ligne de référence (facteur 1,0) ; `setInsertParameter`
  Gain 0,25 → RMS mesuré **×0,25** dans le WAV ; Mix 1,0 → **×0,375** (effet
  indépendant du second paramètre) ; bypass → RMS = référence ; sortie de
  bypass → traitement paramétré repris ; le processeur compte les blocs
  réellement traités dans le graphe.

**Noyau C++17 (`tests/alpha-core.test.cpp`)** : 12 groupes PASS, exit 0
(validation base64 `isBase64Text`, `setInsertParameter` borné aux paramètres
réels, `setInsertState` validé — les commandes existantes J2→J6, audit v6,
sync C1/C2/C3 et POINT 1 restent vertes sans modification).

**Tests JS (`node --test tests/*.test.js`)** : **83/83 PASS** (pont natif,
UI, livrable, réparations 0.5, disponibilité). L'unique assertion statique
concernée par le refactor (`point1g` : appel `sameInserts (t->inserts,
wanted)` remplacé par la structure renforcée) est adaptée et **étendue**
(`sameInserts (loaded, wanted)` + `conserverInsertsDeclares` pistes ET bus +
`applyInsertStateToProcessor`) — aucune garantie retirée.

**`tests/run.sh`** : 5/5 — livrable `alpha-studio.html` reconstruit
(1 254 485 o, `setInsertParameter` et le bypass réel des inserts de bus
présents dans le livrable), syntaxe JS des sources, noyau C++, 83 tests JS,
syntaxe JUCE 8.0.4 (`Engine.h`, `AlphaWebMain.h`, `Main.cpp`), `git diff
--check` propre.

**CI du commit de code `b24e117`** (filtres `Engines/ALPHA-Studio/Source/**`
et `tests/**` → déclenchement automatique au push) : run **`46197404765`**
(Windows JUCE/WebView2 build) → **success** — les deux jobs verts, dont la
compilation **MSVC Release** du moteur corrigé, la construction de
l'installateur Inno Setup 0.5.2 et le **test silencieux
installation/désinstallation : success** ; run **`46197404766`** (J1 Web Audio
regression) → **success**. La tête finale de documentation (`41adb6c`) a reçu
le run `workflow_dispatch` **`46197635853`** → **success**, artefacts
**`ALPHAStudio-Setup-0.5.2-x64`** (**9 284 749 octets** — l'installateur
publié contient les corrections) et **`ALPHA-Studio-Windows`**
(**12 210 864 octets**). Détail dans `POINT1-INTEGRAL.md` §11.9 et le rapport
final de mission.

Ce que ces résultats ne prouvent toujours pas : aucun greffon VST3 **réel**
chargé (environnement sans modules), aucune carte audio matérielle, aucune
installation sur machine utilisateur (W-1/W-2/W-3, C3, D9 inchangés).

## 4. Ce qui N'A PAS été testé (limites honnêtes)

- **Chargement XML `.alpha` avec médias et plugins VST3 réels** : non testé —
  ne peut pas être déclaré validé (exigence utilisateur explicite).
- **Audio sur matériel** : ASIO sur carte réelle, latence, enregistrement
  multipiste, écoute Control Room sur moniteurs — aucun test matériel.
- **Compilation MSVC en local** : seule la CI Windows compile avec MSVC ; le
  sandbox ne fait que la vérification syntaxique JUCE 8 `-Werror` avec g++.
- **Installateur 0.5.2 sur une machine utilisateur** : installation/
  désinstallation silencieuses testées en CI uniquement (artefact
  `ALPHAStudio-Setup-0.5.2-x64`).
- **Audit visuel intégral des 59 fenêtres dans un vrai Chromium**
  (`pageerror`) : jamais effectué.
- **Vidéo** : verrouillée avant test Windows utilisateur confirmé.
- **Rendu sonore réel de l'architecture POINT 1** (modes de rendu par type
  de canal, sommation Groupe/FX, départs SendProcessor, sorties MIDI
  physiques, bus dynamiques) : code réel, compilation JUCE 8 `-Werror`,
  **harnais comportemental mesuré BEHAVIOUR_OK (T1–T12)** (échantillons et
  connexions du graphe vérifiés en sandbox, sections 3.3 et 3.5) — mais
  **aucun son sur carte audio matérielle ni périphérique MIDI physique** :
  la sandbox n'a pas de matériel (W-1/W-3).
- **Interface dans un vrai navigateur avec le moteur natif en ligne** : les
  câblages de l'interface (dossiers, déplacement, duplication, suppression,
  bus par identité stable) sont vérifiés par le pont natif réel lancé dans le
  faux navigateur `tests/support/harness.js` et par analyse de source ; aucun
  essai n'a été fait dans WebView2 réel ni dans Chromium (N-2).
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
