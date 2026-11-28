# POINT 1 INTÉGRAL (A–T) — Rapport final

> **Mise à jour du 28 novembre 2026** : les **corrections complémentaires du
> POINT 1** (hiérarchie de dossiers, intégrité des identifiants et des
> références, routage structurel, les 12 types, cohérence moteur ↔ pont ↔
> interface) sont terminées et décrites en **section 7**. Les sections 1 à 6
> ci-dessous décrivent l'état du POINT 1 intégral au commit `5a425f0` et
> restent valables ; les compteurs de tests qu'elles citent (11 groupes C++,
> T1–T11, 71 tests JS, livrable 1 224 696 octets) sont ceux de cette étape et
> sont portés respectivement à **12 groupes**, **T1–T12**, **81 tests JS** et
> **1 248 814 octets** par la section 7.
>
> **Mise à jour du 28 novembre 2026 (vérification indépendante)** : les défauts
> structurels complémentaires du POINT 1 (identité stable de bout en bout,
> persistance `.alpha`, synchronisation moteur ↔ modèle) et la synchronisation
> de version **0.5.2** sont corrigés et décrits en **section 9** — rapport
> final unique de cette mission. Les compteurs sont alors **12 groupes C++**
> (dont 12.12 et 12.13), **T1–T16**, **83 tests JS** et **1 253 084 octets**.

**Date** : 28 novembre 2026 · **Branche** : `arena/42ddc677-alphastudio-mixte`
**Commits** : `f3f6bb2` (modèle) · `94fbfc2` (moteur) · `5a425f0` (UI/pont natif + finalisation moteur) — sur `012c712` (docs POINT 1 initial), après `6f57fd9`/`8599cc0` (0.5.1).

Ce rapport clôture la revue **intégrale** du POINT 1 : chaque couche
(modèle C++ → moteur JUCE → pont natif → UI → livrable) a été reprise
jusqu'à supprimer les défauts restants vérifiés dans le code, **sans aucune
simulation**. Chaque affirmation ci-dessous est couverte par un test
réellement exécuté (commandes en section 5).

---

## 1. Couche MODÈLE — `Engines/ALPHA-Studio/Source/AlphaProjectCore.h` (commit `f3f6bb2`)

| Ref | Correction | Preuve |
|---|---|---|
| §A | **Identités stables** : `makeTrackId` (balayage du maximum existant) partagé addTrack/duplicateTrack ; `trackIndexById`, `trackById` | 11 groupes C++ PASS |
| §A | **Références par ID stable partout** : `TrackState.outputTrackId` (destination), `parent` (dossier), `SendState.targetId` (cible de départ). Les indices (`outputBus` excepté) ne sont plus que des caches recalculés | idem |
| §B | **12 types de canaux réels** : `isValidChannelType` (audio, instrument, midi, group, fx, marker, folder, video, tempo, arrange, ruler, **automation**) ; `isLaneChannelType` / `isSummingChannelType` ; voies non audio neutralisées (pas d'armement, pas de départs, pas de destination) | idem |
| §C | **Routage validé** : `setTrackRouting` et `setSend`/`addSend` vérifient existence de la cible, type sommable (group/fx), **boucles détectées et refusées** (`outputChainCycles`), auto-routage interdit ; échec = refus explicite sans effet | idem |
| §C | **Remap après suppressions** : `remapTrackReferences` recalcule targetId/outputTrackId/parent ; réferences orphelines vidées explicitement (repli bus) | idem |
| §D | **Migration anciens projets** : `targetTrack` → `targetId`, routage par nom → id, `syncChannelFlags` | idem |
| §P | **`setChannelType` accepte `type` ET `channelType`** (`type` prioritaire) — corrige le défaut de contrat avec le pont (voir §4) | tests JS point1d |

## 2. Couche MOTEUR — `Engines/ALPHA-Studio/Source/Engine.h` (commit `94fbfc2` + finalisation `5a425f0`)

| Ref | Correction | Preuve |
|---|---|---|
| §E | **Répartiteur MIDI temps réel** : `AlphaMidiDispatch` — FIFO sans verrou, notes horodatées, **thread de pompage dédié**. Plus de `sendMessageNow` ni de pointeur `MidiOutput` brut dans le callback audio ; durée de vie sûre ; compteurs `midiDispatchSent`/`midiDispatchDropped` publiés | harnais T6 + statique point1f |
| §E1 | **Bus d'E/S du graphe alignés sur le périphérique actif** : `ensureGraphIOChannels()` (`discreteChannels(jlimit(2,32,n))`), nœuds IO recréés, rappelé depuis `changeListenerCallback`. Corrige le **refus réel** des connexions master → sortie quand le graphe démarrait à 0 in/0 out | probe4 + harnais T1 |
| §M | **Publication RT sûre** : plus aucun bloc audio abandonné sur try-lock ; instantané publié par révision (`dataRevision`, `publishData`) | harnais T5 |
| §B | **Rendu différencié étendu** : `renderModeForType` — mode 4 = voies non audio réellement muettes (jamais injectées dans le graphe) | harnais T1 |
| §F | **Prises pré-fader réelles** : nœud tap dédié **avant** le fader (piste ET bus), après inserts quand présents ; plus de retombe post-fader | harnais T4 |
| §N | **Routage par ID** (`findTrackIndexById`), repli nom seulement pour anciens projets ; **retour de chaque `addConnection` vérifié**, problèmes publiés dans `routingIssues` | harnais T2/T3/T8 |
| §K | **Sortie physique indisponible signalée** (jamais silencieuse) dans `routingIssues` | harnais T8/T9 |
| §J | **Enregistrement multi-pistes indépendant** : une `RecLane` par piste armée (voie/fichier/octets distincts), clips créés au stop | harnais T7 + probe5 (2 pistes → 2 voies, 307 200 octets/piste, 1 clip/piste) |
| §Q | **Concurrence réelle** : commandes structurelles pendant pompage (état cohérent, pompage continu) | harnais T11 |
| §D | `stateJson` enrichi : `routingIssues`, `recordingLanes`, `midiDispatchSent/Dropped` ; `syncCoreFromEngine` non destructif ; destructeur revu | harnais T1 + tests JS |
| §I | Mathématiques de canal mesurées : mono, inversion de polarité, panoramique | harnais T10 |
| — | `statisticsJson` sous verrou `source->lock` (plus de lecture concurrente de `clips`) | BEHAVIOUR_OK |
| — | Format `.alpha` enrichi : attributs `outTrackId`, `parent`, `tgtId` (SEND) — références stables persistées | juce-syntax + point1g |

## 3. Harnais comportemental — `tests/engine-behaviour.test.cpp` (nouveau)

Harnais **mesuré** (pas statique) : `AlphaEngine` réel construit avec le
graphe JUCE 8.0.4, pompé bloc par bloc, échantillons vérifiés. Résultat :
**`BEHAVIOUR_OK — tous les tests comportementaux moteur PASS`** (RC=0).

- **T1/T2/T3** — structure : 12 types publiés, voies non audio jamais
  injectées, routage A→Groupe par ID stable, boucle refusée + `routingIssues`.
- **T4** — départs pré/post-fader mesurés échantillon par échantillon.
- **T5** — §M : contention provoquée → aucun bloc abandonné.
- **T6** — §E : notes MIDI horodatées réellement pompées (sent > 0, dropped = 0).
- **T7** — §J : 2 pistes armées → 2 voies, 307 200 octets/piste, clips au stop.
- **T8/T9** — §K : sortie indisponible signalée ; rendu hors ligne WAV réel.
- **T10** — §I : mono/polarité/panoramique mesurés (L > 0,6 ; R < −0,6 ; L+R ≈ 0).
- **T11** — §Q : concurrence structurelle pendant pompage (> 50 blocs, cohérent).

API JUCE 8.0.4 vérifiée par sondes réelles (`/tmp/alpha-engine-test/`) :
probe4 (`setBusesLayout` accepte `discreteChannels`), probe5
(multi-enregistrement). Constat : `AudioGraphIOProcessor::setParentGraph`
dérive le play config des canaux totaux du graphe.

## 4. Couche UI / PONT NATIF (commit `5a425f0`)

| Ref | Correction | Fichier |
|---|---|---|
| §P (défaut réel corrigé) | Le pont envoyait `channelType`, le modèle ne lisait que `type` → **conversion de type ignorée en silence avec succès simulé**. Désormais : menu Type envoie `type` ET `channelType` ; modèle accepte les deux | native-bridge.js, windows.js, AlphaProjectCore.h |
| — | **Liste de pistes 1:1 avec l'instantané moteur** : plus aucune exclusion de `kind` (l'ancien filtre `kind !== 'folder'` masquait des canaux réels et désalignait les indices) | native-bridge.js (`trackRows`), src/windows.js (`nativeTrackIndex`), src/app.js (2 filtres `rows`) |
| §B | **12 types ajoutables** : `addTrack` transmet marker/tempo/video/arrange/ruler/automation/folder **réellement** (plus de dégradation en audio/group), noms français par type | native-bridge.js |
| §B | Menu « Type de canal » propose les 12 types (commande `setChannelType`) | src/windows.js |
| §C | Menu « Destination » : **Groupes ET FX**, envoi `outputTrackId` (ID stable) + `outputDevice` (nom) ; sortie principale = chaînes vides | src/windows.js |
| §A | `normaliseTrack` conserve `outputTrackId`/`parent` ; sends conservent `targetId` ; lignes UI exposent `outTrackId`/`parentId` | native-bridge.js |
| §N | `routingIssues` du moteur affichés en **toast** (signature anti-répétition `lastRoutingIssuesSignature`) | native-bridge.js |
| §J | `recordingLanes` copié dans `A.state` ; `NON_PROJECT_KEYS` étendu (routingIssues, recordingLanes, midiDispatchSent/Dropped) — jamais renvoyés au moteur | native-bridge.js |
| — | Livrable régénéré : `alpha-studio.html` = **1 224 696 octets** | build.py |

Tests JS statiques mis à jour (couplage assumé à l'architecture) :
`point1f` exige désormais `AlphaMidiDispatch`/`dataRevision` et **interdit**
`sendMessageNow(`/`MidiOutput*` dans `TrackSource` ; `j2s` attend `targetId`
dans les départs normalisés.

## 5. Résultats de validation (toutes commandes exécutées)

| Vérification | Commande | Résultat |
|---|---|---|
| Modèle C++ | `g++ -std=c++17 -Wall -Wextra -O1 -o /tmp/alpha-core-tests tests/alpha-core.test.cpp && /tmp/alpha-core-tests` | **11 groupes PASS** |
| Moteur comportemental | recette §3 (JUCE 8.0.4, mini-build) → `/tmp/alpha-engine-test/behaviour` | **BEHAVIOUR_OK**, RC=0 |
| Tests JS | `node --test` (9 fichiers) | **71/71 PASS** |
| Suite complète | `JUCE_MODULES_DIR=/tmp/JUCE bash tests/run.sh` | **5/5 étapes vertes**, RC=0 |
| Syntaxe JUCE 8 | `JUCE_MODULES_DIR=/tmp/JUCE bash tests/juce-syntax.sh` | OK (`-Werror`) |
| Livrable | `python3 UI/AlphaStudio/build.py` | 1 224 696 octets |

## 6. Limites honnêtes — reste « à valider sur Windows »

Rien de ce qui suit n'est simulé ; chaque point est suivi dans
`ISSUE_TRACKER.md` :

| ID | Objet | État |
|---|---|---|
| **W-1 / W-3** | Audio matériel : ASIO carte réelle, latence, écoute Control Room, **rendu sonore de l'architecture POINT 1 sur carte audio** et périphériques MIDI physiques | harnais mesuré vert en sandbox (**T1–T12**, section 7) ; aucun matériel — test utilisateur Windows requis |
| **C3** | Chargement `.alpha` avec médias et plugins VST3 réels | code + tests unitaires verts ; NON validé sans test réel |
| **W-2** | Installateur sur machine utilisateur | artefact CI ; installation réelle à faire |
| **V-1** | Vidéo | verrouillée jusqu'au test Windows confirmé |
| **N-2** | Audit visuel intégral des 59 fenêtres dans un vrai Chromium | jamais effectué |
| **D9 (§H)** | Compensation de latence des inserts VST3 | **jamais implémentée** (décision produit ; nécessite VST3 réels pour mesurer) |
| ✅ vérifié | CI Windows (MSVC) des commits POINT 1 intégral : runs 46132972073 (J1 regression) et 46132972085 (Windows JUCE/WebView2 build) — **succès** (TEST_REPORT §3.4) | fermé |

---

## 7. CORRECTIONS COMPLÉMENTAIRES DU POINT 1 (volets 1–8)

Périmètre : **architecture des pistes et des canaux** — hiérarchie de
dossiers, intégrité des identifiants et des références sur tout le cycle de
vie, routage structurel, les 12 types, cohérence modèle ↔ moteur ↔ pont ↔
interface, docs et tests. **Hors MIDI.** Méthode : inspection du code,
correction réelle de chaque défaut constaté, protection par validation,
puis tests réellement exécutés (jamais de simulation, jamais de test
existant assoupli).

### 7.1 Défauts réels constatés, causes exactes et état final

| # | Défaut constaté dans le code | Cause exacte | État |
|---|---|---|---|
| a | **Cycles de dossiers possibles** : une piste pouvait devenir son propre dossier, un dossier pouvait être rangé dans l'un de ses descendants (A→B→A et A→B→C→A) ; `moveTrack` n'existait pas et `setTrackRouting` écrivait `parent` sans aucune vérification | `parent` affecté directement, sans validation préalable ni détection de cycle ; parcours de la chaîne des parents inexistant | **Corrigé + testé** (12.1, 12.2, 12.3, T12) |
| b | **Ancien projet cyclique réparé en silence, ou non réparé** : le chargement d'un document contenant déjà un cycle pouvait boucler, et les notes de réparation n'atteignaient jamais l'interface | `stateFromJson` normalise (donc répare et note) puis `resetTo` **vide** `structureNotes` et re-normalise un état déjà propre : les notes étaient perdues | **Corrigé + testé** (12.2, p1cx3) |
| c | **`addTrack` acceptait n'importe quel type** et n'importe quel parent : un type inconnu créait une piste fantôme rendue comme audio ; une voie de timeline pouvait être rangée dans un dossier | absence de `isValidChannelType` et de `canParent` à la création | **Corrigé + testé** (12.6, T12) |
| d | **`setChannelType` ne gérait pas les conséquences structurelles** : convertir un dossier en piste laissait ses enfants orphelins (invisible à l'écran), convertir une voie en type non-sommant laissait des pistes routées vers elle | conversion appliquée au seul champ `channelType` | **Corrigé + testé** (12.6) |
| e | **Instantanés (snapshots) appariés par indice** : après suppression ou rechargement, un instantané rappelait l'état d'**une autre piste** ; identité de canal absente des instantanés | appariement positionnel, aucun `id` enregistré | **Corrigé + testé** (12.8) |
| f | **`replaceState` (commit d'interface partiel) écrasait la structure** : `parent`, `outputTrackId` et le bus n'étaient pas fusionnés par présence de clé, donc un commit de fader pouvait vider l'appartenance et la destination | fusion par présence de clé implémentée pour les autres sections seulement | **Corrigé + testé** (12.9, p1cx4) |
| g | **Bus référencés par INDICE** entre moteur et modèle : supprimer ou réordonner un bus déplaçait **silencieusement** les pistes et les départs vers un autre bus ; aucune commande ne créait ni supprimait de bus, donc la suppression d'un bus référencé était impossible à garantir ; le format `.alpha` ne persistait **aucun bus** | `BusState` sans identifiant ; `TrackState.bus`/`SendState.bus` comme seules références ; `createBus` sans id unique ; XML `.alpha` sans élément BUS | **Corrigé des deux côtés + testé** (12.5, 12.11, T12 : sauvegarde `.alpha` → divergence volontaire → rechargement → bus, hiérarchie et routage restaurés, graphe recâblé) |
| h′ | **Représentation des types non fidèle** : toutes les lignes publiées par le moteur recevaient la même hauteur (64 px), y compris les voies d'organisation et de timeline (dossier, marqueurs, tempo, règle, arrangeur) qui sont des lignes fines dans l'interface, et la hauteur réellement mémorisée dans le projet (`setTrackLayout`) était ignorée | `applyState` fixait `h: 64` pour toutes les pistes natives | **Corrigé + testé** (p1cx1, p1cx9) |
| h | **Interface non câblée sur la structure réelle** : le pont publiait `parentId` mais jamais `parent`/`kids`/`open` (donc les dossiers du projet n'étaient **jamais visibles** et un dossier « replié » ne masquait rien) ; la signature d'état ignorait type/appartenance/destination/départs (un changement structurel confirmé par le moteur ne rafraîchissait **aucun** affichage) ; `structureIssues` n'était pas exposé ; les menus de bus routaient **par nom** ; duplication et suppression de piste restaient de simples modifications locales annoncées comme accomplies ; une piste dont le dossier avait disparu devenait **définitivement invisible** | `applyState` ne propageait pas la hiérarchie ; `visibleTracks` exigeait un dossier existant ET ouvert ; `ENGINE_CHECKED_COMMANDS` sans `moveTrack`/`addBus`/`removeBus` ; `windows.js` visait les bus par nom ou par indice | **Corrigé + testé** (p1cx1→p1cx10, 10 tests) |
| i | **Type de canal perdu à la création depuis les menus** : dans le menu contextuel de la zone de montage, les entrées « Audio », « MIDI », « Instrument », « Dossier » et « Groupe » appelaient `addTrack` **sans argument** → toutes créaient une piste **audio** ; l'entrée « FX » appelait `addFX`, qui ouvre le navigateur de greffons de la piste sélectionnée et ne crée **aucun** canal FX. Même défaut dans « Projet ▸ Ajouter un canal FX » : Mono/Stéréo/Surround 5.1 appelaient `addFX` avec un argument **ignoré** (format perdu en silence, aucun canal créé) | entrées de menu sans `a:` ; `addFX` (commande hôte `showPluginBrowser`) pris pour une création de canal ; `actions.addFX` du pont ignorant son argument | **Corrigé + testé** (p1cx10) |

### 7.2 Corrections par couche

**Modèle — `Engines/ALPHA-Studio/Source/AlphaProjectCore.h`**

- **Validation AVANT modification** : `canParent(index, folderId, err)` —
  dossier existant et réellement de type `folder`, jamais la piste
  elle-même, jamais un descendant (cycles direct **et** indirect), jamais
  une voie de timeline. Appelée par `setTrackRouting`, `moveTrack` et
  `addTrack`. Un refus renvoie son erreur explicite et ne modifie **rien**
  (ni état, ni historique).
- **Parcours borné** : `parentChainCycles` et `isDescendantOf` sont bornés
  par le nombre de pistes — aucune boucle infinie possible, même sur une
  hiérarchie déjà corrompue.
- **Réparation au chargement** : `repairParentHierarchy` coupe **un seul
  lien** par boucle (préservation maximale de la profondeur), ne supprime ni
  ne déplace aucune piste, et publie chaque réparation dans
  `structureNotes` → `apiState.structureIssues`. `load()` conserve les notes
  produites par `stateFromJson` (défaut b).
- **Identité stable des bus** : `BusState.id` (`makeBusId`, unique),
  `TrackState.busId`, `SendState.busId` ; toute affectation passe par
  `assignTrackBus`/`assignSendBus` (indice **et** identité mis à jour
  ensemble) ; `busIndexById` ; migration des anciens projets (bus sans `id`,
  départs sans `busId`).
- **Nouvelles commandes réelles** : `moveTrack` (position **et** dossier,
  sous-arbre déplacé niveau par niveau — un dossier reste au-dessus de ses
  enfants —, sélection suivie par identifiant), `addBus` (nom unique non
  vide, type `group`/`fx` obligatoire, plafond 64), `removeBus` (au moins un
  bus conservé ; **toutes** les références — pistes, départs de pistes et
  départs de bus — réaffectées au bus restant, réparation signalée).
- **Validations étendues** : `setBus` accepte `id`/`busId` (renommage à nom
  unique non vide), `setBusRouting` accepte `id`/`busId` et refuse un type
  invalide, `setTrackRouting` accepte `busId` (inconnu → refus explicite),
  `addSend`/`setSend` acceptent `busId` et `targetId`.
- **Suppressions propres** : `removeTrack` réaffecte les enfants d'un dossier
  supprimé au dossier du dessus et nettoie destinations et départs ;
  `dropReferencesTo` **conserve** les départs (niveau, pré/post-fader,
  activation, bus) en vidant uniquement `targetId`/`targetTrack`, et vide
  `outputTrackId` (retombée sur le bus) : aucune configuration utilisateur
  n'est détruite.
- **Identifiants de piste** : présents et uniques après chargement
  (doublons régénérés, premier porteur conservé).
- **Instantanés à identité complète** (id, type, dossier, destination, bus,
  mono, phase) rappelés **par ID stable**.
- **`replaceState`** : `parent`, `outputTrackId` et `busId` fusionnés par
  présence de clé ; `resetTo` vide `structureNotes` (notes du chargement
  courant uniquement).

**Moteur — `Engines/ALPHA-Studio/Source/Engine.h`**

- `Track.busId` et `Bus.busId` ; `createBus` attribue un identifiant unique ;
  `findBusIndexById` ; résolutions stables (`resolveTrackOutput`,
  `resolveSendTarget`) — l'indice n'est plus l'identité de routage.
- `applyCoreState` suit le nombre de bus du modèle et recopie les
  identifiants ; `syncCoreFromEngine` **restitue les bus au modèle** (ils
  n'étaient pas remontés).
- **Persistance `.alpha` réelle des bus** : éléments `BUS` et `SEND`,
  attribut `busId` sur les pistes et les départs.

**Pont natif — `UI/AlphaStudio/native-bridge.js`**

- `applyState` publie la hiérarchie réelle : `parent` (propriété lue par
  `visibleTracks`/`renderTracks`), `parentId`, `kids` (enfants dans l'ordre
  réel du projet), `open` (état ouvert/replié **conservé par identifiant**
  entre deux publications), `busId`/`busIndex`, et une **représentation fidèle
  par type** : voies d'organisation/timeline en lignes fines (dossier 26,
  marqueurs 26, tempo 26, règle 22, arrangeur 30 — mêmes valeurs que les voies
  locales de l'interface), canaux à événements à la **hauteur réelle mémorisée
  dans le projet** (`height`, 64 px par défaut).
- La **signature d'état** inclut désormais `channelType`, `kind`, `parent`,
  `outputTrackId`, `bus`, `busId` et les départs (`targetId`, `busId`,
  niveau, pré/post-fader, activation) : un changement structurel confirmé
  par le moteur rafraîchit réellement l'affichage.
- `structureIssues` publié sur `A.state` et affiché avec `routingIssues`
  (aucune réparation silencieuse) ; ajouté à `NON_PROJECT_KEYS` — jamais
  renvoyé dans le projet.
- `normaliseTrack` conserve `busId` (piste et départs) **uniquement si le
  projet en publie un** : aucun champ vide inventé, donc aucun écrasement de
  l'identité réelle du modèle par un commit partiel.
- Nouvelles commandes **vérifiées** : `nativeMoveTrack`, `nativeAddBus`,
  `nativeRemoveBus` ; `moveTrack`, `addBus`, `removeBus` ajoutés à
  `ENGINE_CHECKED_COMMANDS` (confirmation `commandResult` exigée).

**Interface — `UI/AlphaStudio/src/app.js`**

- `visibleTracks` : une appartenance **invalide** (dossier introuvable) est
  traitée comme une appartenance absente — la piste reste visible au lieu de
  disparaître définitivement.
- Nouvelles actions câblées au moteur : `trackToFolder` (rangement dans un
  dossier / sortie vers la racine, `setTrackRouting` vérifié, garde-fous
  locaux hors ligne : auto-appartenance, dossier inexistant, cycle),
  `moveTrackBy`/`moveTrackUp`/`moveTrackDown` (`moveTrack` vérifié,
  sous-arbre inclus).
- Menus de piste et de dossier : « Ranger dans un dossier » (liste réelle des
  dossiers du projet, dossier courant coché, « Sortir du dossier (racine) »),
  « Monter/Descendre la piste », idem pour un dossier.
- `dupTrack` et `delTrack` passent par `duplicateTrack`/`removeTrack`
  **vérifiés** quand le moteur est en ligne : plus de piste dupliquée ou
  supprimée uniquement dans l'affichage, plus d'identifiant inventé
  localement, et le nettoyage des références est fait par le modèle.
- **Création des canaux fidèle au type choisi** : le menu contextuel de la zone
  de montage propose les **12 types** et transmet réellement chacun d'eux
  (`a: 'audio'`, `'midi'`, `'instrument'`, `'group'`, `'fx'`, `'folder'`,
  `'marker'`, `'tempo'`, `'arrange'`, `'ruler'`, `'video'`, `'automation'`) ;
  nouvelle action `addFxChannel` — le canal FX **stéréo est créé réellement**
  (`addTrack`, `channelType: 'fx'`, envoi vérifié) et les formats que le moteur
  n'implémente pas (FX mono, surround 5.1) sont annoncés **non implémentés**
  sans rien créer ; le navigateur de greffons reste accessible sous son vrai
  intitulé (« Affecter un greffon à la piste sélectionnée… »).
- Le repli Web (pont natif absent) annonce explicitement que la ligne créée est
  **locale et non inscrite dans un projet** : aucun succès moteur supposé.

**Fenêtres — `UI/AlphaStudio/src/windows.js`**

- Réglages de canal : destination « Bus » demandée par **identité stable**
  (`busId`) au lieu du nom ; départs auxiliaires transmis avec `targetId` et
  `busId` ; libellé d'un départ résolu par identité (un indice périmé ne
  ment plus sur la destination).
- Connexions VST : bus visés par identité stable (`setBus`, `setBusRouting`),
  **création réelle** d'un bus (« Ajouter un bus » n'est plus annoncé non
  implémenté), **suppression réelle** par ligne (✕) avec réaffectation
  publiée par le moteur ; note « les bus sont fixes » supprimée.
- « Vérifier le routage » étendu en **contrôle de structure** : pistes vers
  bus inexistant, départs vers bus ou cible inexistante, appartenances de
  dossier invalides, auto-routages, identifiants dupliqués, bus hors des
  sorties actives ; les réparations publiées par le noyau sont rappelées.

### 7.3 Protections ajoutées (règles désormais invariantes)

1. Aucune appartenance de dossier n'est écrite sans `canParent` ; un refus ne
   modifie ni l'état ni l'historique.
2. Toute chaîne de parents est parcourue avec un garde-fou borné par le
   nombre de pistes : aucune boucle infinie, même sur un document corrompu.
3. Toute affectation de bus passe par `assignTrackBus`/`assignSendBus`
   (indice + identité ensemble) ; un `busId` inconnu est **refusé**, jamais
   replié sur un autre bus.
4. Toute référence (destination, cible de départ, dossier) est par
   **identifiant stable** ; les indices sont des caches recalculés par
   `remapTrackReferences`.
5. Toute réparation structurelle est **publiée** (`structureIssues`) et
   affichée ; aucune n'est silencieuse.
6. Aucune commande structurelle de l'interface n'annonce de succès sans
   `commandResult.ok === true` du moteur.
7. Un projet sans identité de bus ne reçoit **aucun champ vide inventé** par
   le pont (sinon un commit partiel écraserait l'identité réelle).

### 7.4 Tests exécutés et résultats (volet 7)

| Vérification | Commande | Résultat |
|---|---|---|
| Modèle C++ — **12 groupes** (dont 12.1→12.11) | `g++ -std=c++17 -Wall -Wextra -O1 -o /tmp/alpha-core-tests tests/alpha-core.test.cpp && /tmp/alpha-core-tests` | **12 groupes PASS**, RC=0 |
| Moteur comportemental — **T1→T12** | recette §3 → `/tmp/alpha-engine-test/behaviour` | **`T12 … : PASS`** puis **`BEHAVIOUR_OK`**, RC=0 |
| Tests JS — **81** (10 fichiers, dont `point1-complementary-ui.test.js`, 10 nouveaux) | `node --test tests/*.test.js` | **81/81 PASS** |
| Suite complète — 5 étapes | `JUCE_MODULES_DIR=/tmp/JUCE bash tests/run.sh` | **5/5 vertes**, RC=0 |
| Syntaxe JUCE 8 `-Werror` | `bash tests/juce-syntax.sh` | OK (g++, **pas** MSVC) |
| Livrable | `python3 UI/AlphaStudio/build.py` | **1 248 814 octets** |

Exigences de test du mandat, toutes couvertes par des tests réellement
exécutés : A→B→A ; A→B→C→A ; déplacement dans un descendant ; suppression
d'un dossier parent multi-niveaux ; conversion dossier→piste ; chargement
d'un ancien projet avec cycle ; opérations refusées sans corruption ;
créations multiples et duplications (pistes et groupes) ; renommage et
déplacement ; suppression d'une piste multi-référencée et d'un bus
référencé ; sauvegarde/rechargement ; détection de références inexistantes
ou dupliquées ; les 12 types vérifiés individuellement (création, identité,
propriétés, comportement structurel, **représentation**, save/reload,
compatibilité dossiers/groupes/bus, conversion) ; save/reload du routage
exact ; intégration moteur ↔ interface.

**Aucun test existant n'a été supprimé, contourné ni assoupli.** Le test JS
`j2s` a révélé un défaut réel du pont (champ `busId` vide inventé sur chaque
départ) : le **code** a été corrigé, puis la suite relancée verte.

### 7.5 Limites restantes (inchangées, honnêtes)

W-1 / W-3 (audio matériel et périphériques MIDI physiques), C3
(chargement `.alpha` avec médias et VST3 réels), W-2 (installateur sur
machine utilisateur), V-1 (vidéo verrouillée), N-2 (audit visuel des 59
fenêtres dans un vrai navigateur), N-3/N-4, D9 (compensation de latence des
inserts, jamais implémentée). S'y ajoute : les câblages d'interface sont
vérifiés avec le pont natif réel dans le faux navigateur de test et par
analyse de source, **pas** dans WebView2 réel.

### 7.6 Fichiers modifiés, commits et CI

Fichiers : `Engines/ALPHA-Studio/Source/AlphaProjectCore.h`,
`Engines/ALPHA-Studio/Source/Engine.h`, `UI/AlphaStudio/native-bridge.js`,
`UI/AlphaStudio/src/app.js`, `UI/AlphaStudio/src/windows.js`,
`UI/AlphaStudio/alpha-studio.html` (livrable régénéré),
`tests/alpha-core.test.cpp`, `tests/engine-behaviour.test.cpp`,
`tests/point1-complementary-ui.test.js` (nouveau), `tests/run.sh`,
`POINT1-INTEGRAL.md`, `FEATURE_STATUS.md`, `ISSUE_TRACKER.md`,
`TEST_REPORT.md`, `CHANGELOG.md`.

Commits (branche `arena/42ddc677-alphastudio-mixte`, tous poussés) :

| Commit | Contenu |
|---|---|
| `dfda979` | modèle + moteur + tests C++ (volets 1→4 : hiérarchie de dossiers, intégrité des références, bus stables, 12 types) |
| `1d4a68f` | pont + UI + tests JS + docs (volet 5 : hiérarchie appliquée à l'affichage, bus par identité stable, commandes vérifiées) |
| `54fe310` | représentation fidèle des 12 types (volet 4) + test p1cx9 + docs |
| `8fa6dc3` | création des canaux fidèle au type choisi (volets 4 et 5) + test p1cx10 + docs |
| `65125d5` | traçabilité CI (volet 8) : `TEST_REPORT.md` §3.7 et §7.6 — documentation seule |

Runs CI (tous **success**, détails en `TEST_REPORT.md` §3.6 et §3.7) :
**46179360294** / **46179360295** (`1d4a68f`), **46179901343** /
**46179901350** (`54fe310`), **46180355060** / **46180355098** (`8fa6dc3`,
headSha `8fa6dc35a287295de9861240fe111feaef71925c`) — le job Windows compile
le moteur et l'hôte en **MSVC Release** (ASIO SDK 2.3.4, WebView2) et produit
l'installateur Inno Setup avec installation/désinstallation silencieuses ; le
job « Tests internes » rejoue `tests/run.sh` avec JUCE 8.0.4 réel (12 groupes
C++, 81 tests JS, syntaxe `-Werror`).

Le commit `65125d5` ne modifie que `TEST_REPORT.md` et `POINT1-INTEGRAL.md` :
il ne déclenche donc **aucun** run CI — les deux workflows sont filtrés par
chemins (`Source/**`, `Engines/ALPHA-Studio/Source/**`, `UI/AlphaStudio/**`,
`tests/**`, `installer/**`, `docs/**`, workflows) et les fichiers Markdown de
la racine n'y figurent pas. Ce n'est pas une régression : le dernier commit de
code, `8fa6dc3`, est vert sur les deux workflows.

## 8. RAPPORT FINAL — corrections complémentaires du POINT 1 (volet 8)

### 8.1 Ce qui a été fait

Dix défauts réels ont été constatés, corrigés et **couverts par un test
exécuté**, sur les quatre couches :

| # | Couche | Défaut réel | Correction | Preuve |
|---|---|---|---|---|
| a | modèle | un dossier pouvait devenir son propre descendant (`parent` écrit sans contrôle) | `canParent` vérifié avant toute écriture de `parent` (`addTrack`, `setTrackParent`, `moveTrack`, `replaceState`) | 12.1, 12.6, T12 |
| b | modèle | un ancien projet cyclique était « réparé » en silence | `repairParentHierarchy` détache réellement le cycle et **publie** `structureNotes` | 12.2, T12 |
| c | modèle | `addTrack` acceptait n'importe quel type et n'importe quel parent | type parmi les 12 validés, parent existant et capable d'accueillir | 12.6, T12 |
| d | modèle | `setChannelType` ne changeait rien de structurel | conséquences réelles (voies, routage, capacités de dossier) | 12.6 |
| e | modèle | instantanés appariés **par indice** | appariement **par identifiant** + `remapTrackReferences` | 12.8 |
| f | modèle | `replaceState` écrasait `parent`/`outputTrackId`/`bus` | fusion par identifiant, champs structurels conservés | 12.9, p1cx9 |
| g | modèle/moteur | bus repérés **par indice**, pas d'`addBus`/`removeBus`, `.alpha` sans bus | `BusState.id`, `TrackState.busId`, `SendState.busId`, `addBus`/`removeBus`, `BUS`/`SEND` dans `.alpha` | 12.4, 12.10, 12.11, T12 |
| h | UI/pont | interface non câblée sur la structure réelle (`parent`/`kids`/`open` non publiés, signature incomplète, `structureIssues` non exposé, bus par nom, duplication/suppression locales, piste invisible si son dossier disparaissait) | publication complète, `openByFolder`, bus par **identité**, commandes **vérifiées**, appartenance invalide → racine | p1cx1→p1cx8, T12 |
| h′ | pont | **représentation non fidèle** : toutes les lignes natives à 64 px (hauteur du projet ignorée, voies de timeline non fines) | `LANE_HEIGHTS` par type (dossier/marqueurs/tempo 26, règle 22, arrangeur 30) + hauteur réellement mémorisée pour les canaux à événements | p1cx1, p1cx9 |
| i | UI | **type de canal perdu à la création** : les entrées de menu « Audio/MIDI/Instrument/Dossier/Groupe » appelaient `addTrack` **sans argument** (toutes créaient une piste audio) et « FX » ouvrait le navigateur de greffons sans créer de canal ; « Ajouter un canal FX » Mono/Stéréo/Surround transmettait un format **ignoré** | menu proposant les **12 types** avec transmission réelle de chacun ; `addFxChannel` crée réellement le canal FX stéréo (`channelType: 'fx'`, envoi vérifié) et annonce **non implémenté** pour mono/surround sans rien créer ; repli Web annoncé comme ligne locale | p1cx10 |

### 8.2 Les 12 types — vérifiés individuellement

`audio`, `instrument`, `midi`, `group`, `fx`, `folder`, `sampler`, `marker`,
`tempo`, `video`, `arrange`, `ruler` (+ `automation` comme voie d'automation) :
création (12.6, p1cx10), identité et unicité des identifiants (12.4, p1cx1,
p1cx9), propriétés (12.6, p1cx9), comportement structurel — capacités de
dossier, cycles refusés, suppression avec nettoyage des références (12.1, 12.3,
12.5, T12), **représentation** par type (p1cx9), save/reload `.alpha` (12.10,
T12), compatibilité dossiers/groupes/bus (12.7, 12.11, p1cx5, p1cx7) et
conversion de type (12.6, `setChannelType` avec conséquences structurelles).

### 8.3 Résultats finaux (toutes commandes réellement exécutées)

| Vérification | Commande | Résultat |
|---|---|---|
| Modèle C++17 | `g++ -std=c++17 -Wall -Wextra -O1 -o /tmp/alpha-core-tests tests/alpha-core.test.cpp && /tmp/alpha-core-tests` | **12 groupes PASS** |
| Moteur réel (JUCE 8.0.4 pompé) | harnais `tests/engine-behaviour.test.cpp` lié aux objets JUCE réels | **« T12 architecture pistes/dossiers/bus (moteur réel) : PASS »** puis **BEHAVIOUR_OK** (T1–T12) |
| Tests JS | `node --test tests/*.test.js` | **81 tests, 81 pass, 0 fail** (dont 10 nouveaux `point1-complementary-ui`) |
| Suite complète | `JUCE_MODULES_DIR=/tmp/JUCE bash tests/run.sh` | **5/5 étapes vertes** |
| Livrable | `python3 UI/AlphaStudio/build.py` | **1 248 814 octets** |
| Syntaxe JUCE `-Werror` | `tests/juce-syntax.sh` | OK (g++ ; MSVC réel = CI) |
| Propreté | `git diff --check` | propre |
| CI Windows (MSVC Release, ASIO SDK 2.3.4, WebView2, Inno Setup) | run **46180355060** sur `8fa6dc3` | **success** — les deux jobs verts |
| CI J1 | run **46180355098** sur `8fa6dc3` | **success** (33 s) |

### 8.4 Ce qui reste ouvert (honnête, inchangé)

- **C3 / W-3** : aucun son n'a été mesuré sur carte audio matérielle, aucun
  greffon VST3 réel chargé — la CI compile et installe, elle ne joue pas.
- **W-1 / W-2** : installation sur une machine utilisateur non exécutée
  (seulement installation/désinstallation silencieuses sur le runner).
- **N-2 / N-3 / N-4 / N-5** : limites déjà documentées (dont N-5, canaux FX
  mono/surround **non implémentés** — désormais annoncés comme tels au lieu
  d'être perdus en silence).
- **V-1** : piste vidéo publiée et verrouillée, pas de décodage vidéo réel.
- **D9** : latence des inserts jamais implémentée.

Le point 2 n'a **pas** été commencé.

---

## 9. RAPPORT FINAL UNIQUE — vérification indépendante du POINT 1 (version 0.5.2)

**Date** : 28 novembre 2026 · **Branche** : `arena/42ddc677-alphastudio-mixte`
**Commit des corrections** : `9c9f2d0` (code + tests + version 0.5.2), sur
`6d0e393` ; la documentation (présent fichier, `CHANGELOG.md`,
`TEST_REPORT.md`, `FEATURE_STATUS.md`, `ISSUE_TRACKER.md`, `ARCHITECTURE.md`)
est poussée dans le commit suivant de la même branche.
**Version livrée** : **0.5.2** — installateur CI `ALPHAStudio-Setup-0.5.2-x64`.

Périmètre strict : POINT 1 (architecture des pistes, canaux, dossiers, bus).
Le **POINT 2 n'a pas été commencé**.

### 9.1 Défauts constatés, cause technique exacte et correction réalisée

| # | Couche | Défaut constaté (vérifié dans le code) | Cause technique exacte | Correction réalisée | Preuve exécutée |
|---|---|---|---|---|---|
| 1 | modèle | `replaceState()` versait les propriétés d'une piste sur une **autre** dès que le document d'interface était réordonné, incomplet ou contenait une piste nouvelle ; les pistes non listées **disparaissaient** ; les références structurelles déclarées (`parent`, `outputTrackId`, `busId`, `sends`) étaient effacées par la normalisation du document seul | Boucle `for (i < tj.array.size() && i < next.tracks.size() && i < s.tracks.size())` avec `next.tracks[i]`/`s.tracks[i]` : **appariement par indice**. De plus `stateFromJson` normalise le document **isolément** : sur un document partiel, les pistes dont le type n'est pas déclaré y valent `audio`, donc la réparation du chargeur effaçait appartenance/destination/départs pourtant valides une fois le projet fusionné, et `resetTo` vidait ensuite `structureNotes` | Fusion par **identifiant stable** : table `oldById` + marquage `used[]`, aucune reprise par position ; références **déclarées** reprises telles quelles (`e.has(...)`) puis validées sur l'état **fusionné complet** par `remapTrackReferences()` ; notes du chargeur filtrées (une régénération d'id concernant une piste **appariée** est un artefact, pas une réparation) ; clé absente = valeur conservée, clé **présente même vide** = modification volontaire ; pistes non listées **conservées** en fin de liste dans leur ordre relatif projet avec note publiée ; **repli positionnel** uniquement si le document ne contient **aucun** id (anciennes données, sans corruption ni note parasite) ; piste nouvelle sans id → identifiant unique fabriqué (`idFabrique`), **aucune** propriété héritée ; aucune référence vers piste/bus supprimé n'est réintroduite | groupe C++ **12.12** (8 scénarios) ; harnais moteur **T13** ; contre-preuve : `AlphaProjectCore.h` antérieur → **15 échecs puis SEGV (exit 139)** |
| 2 | modèle | Bus fusionnés **par indice** dans `replaceState()` ; un document partiel **supprimait en silence** les bus non listés puis les pistes étaient réaffectées au bus 0 | `for (i < bj.array.size() && i < next.buses.size())` avec `next.buses[i]` — alors que `stateFromJson` peut **ajouter** des bus (document ancien sans id complété à quatre, liste vide remplacée par les bus par défaut) : les clés « déclarées » étaient lues sur la mauvaise entrée. Et aucune règle de conservation des bus absents (contrairement aux pistes) | Appariement par **identité** (id, sinon nom pour un document antérieur à l'identité stable, entrées du document marquées utilisées) ; champs conservés selon les clés réellement déclarées par l'entrée **appariée** ; résolution du bus du projet par id puis par nom ; bus non listés **conservés** dans leur ordre relatif avec note publiée ; réorganisation réelle (ordre du document appliqué, indices de pistes et de départs **résolus par id** par `remapTrackReferences`) | groupe C++ **12.13** ; harnais moteur **T14 §5** ; contre-preuve : fusion antérieure → `Assertion 'core.state.buses.size () == 4' failed` (**exit 134**) |
| 3 | moteur | Après suppression ou déplacement d'un canal **au milieu**, l'état propre à chaque objet du moteur (instances de greffons, nœuds de prise pré-fader, **voies d'enregistrement armées**) restait attaché à un **autre** canal ; un canal supprimé pouvait emporter l'objet d'un canal encore présent dans le projet | `applyCoreState()` suivait le modèle **au nombre** (`while (tracks.size() < core.state.tracks.size()) createTrack(); while (tracks.size() > …) removeTrack (tracks.back().get());`) puis **ré-étiquetait les survivants par indice** (`t->id = cs.id`, `tracks[i] ↔ core.state.tracks[i]`) : la destruction portait sur la **fin** de liste, pas sur le canal disparu | `reconcileTracksWithCore()` / `reconcileBusesWithCore()` : retrait des objets dont l'identifiant a **disparu** du modèle, remise en ordre **réelle** des objets existants (déplacement du `unique_ptr`, les nœuds du graphe ne bougent pas), création des **seuls** identifiants nouveaux (id provisoire `pending_…` non ambigu) ; `rebuildConnections()` recâble ensuite | harnais **T14** (nœuds `srcId`/`tapId`/`faderId` comparés avant/après) ; contre-preuve : `Engine.h` antérieur → **33 échecs** (T14 11, T15 11, T16 11) |
| 4 | moteur | Appariements **positionnels** restants entre moteur et modèle : la base du modèle dans `syncCoreFromEngine` (`if (ti < core.state.tracks.size()) ts = core.state.tracks[ti];`), `syncInsertsToCore`, `syncClipsFromCore`, `reconcileInsertsWithCore`, `reconcileBusInsertsWithCore` et la sélection des pistes armées ; la réconciliation des inserts ne comparait que le **nombre** de greffons | Ces fonctions sont aussi appelées **isolément** (changement d'état d'un greffon, chargement asynchrone, armement d'une prise) : à cet instant les deux listes peuvent diverger, et l'indice versait alors clips, disposition ou inserts d'un canal sur un autre | `coreTrackIndexOf(id)` / `coreBusIndexOf(id)` partout (repli positionnel seulement pour un objet du moteur **sans identifiant**) ; `sameInserts()` compare l'**identité du greffon** (uid, chemin ou nom — mêmes clés que `findPlugin`) et non le nombre | harnais **T15** (divergence provoquée : retrait d'un canal du graphe seul, puis resynchronisation et `.alpha`) ; contre-preuve : `Engine.h` antérieur → T15 **11 échecs** |
| 5 | moteur | Supprimer une piste **pendant une prise** laissait une voie d'enregistrement pointer vers un objet **libéré** (`RecLane.track` brut), lu par `rebuildConnections()`, `recordingLaneTrackId()` et l'import de fin de prise | `removeTrack()` détruisait le `Track` sans détacher les voies armées qui le référençaient | `detachRecordingLanesOf(t)` appelé en tête de `removeTrack()` : arrêt du processeur, retrait du nœud du graphe, voie effacée, `recTrack` de compatibilité réaligné, **prise déjà écrite conservée sur disque** et statut explicite ; les canaux survivants gardent **leur** fichier et leur prise est importée sur le bon canal | harnais **T14 §4** (3 voies armées, octets écrits, piste du milieu supprimée pendant la prise, `pump()` audio réel, arrêt et import vérifiés) |
| 6 | persistance | Un aller/retour `.alpha` **effaçait** les notes MIDI, l'automation, l'état FX/EQ/dynamique, les **instantanés de mixage**, la disposition (hauteur/visibilité), le verrouillage, le gel, la transposition, le périphérique d'entrée et les quick controls | `saveProject()` n'écrivait qu'un sous-ensemble du canal en attributs XML (`TRACK`/`SEND`/`CLIP`/`INSERT`/`BUS`) et `loadProject()` reconstruisait le modèle **depuis le moteur** (`syncCoreFromEngine`) : ce que le moteur ne porte pas était perdu | État **intégral** du modèle embarqué dans l'élément `<STATE>` du `.alpha` (`alpha::stateToJson (buildStateFromEngine()).dump()` — mêmes sérialisation et normalisations que le `.alphaproj`) et **restauré en priorité** au chargement (`core.load` → `applyCoreState(true)`), avec signalement des médias réellement introuvables ; attributs XML historiques **toujours écrits** ; `.alpha` antérieur (sans `<STATE>`) chargé par le chemin existant, puis **migré** au ré-enregistrement ; `buildStateFromEngine()` extrait la construction de l'état pour que la sauvegarde ne réinitialise plus l'historique (`resetTo`) | harnais **T16** (projet réel complet, sauvegarde → divergence volontaire → rechargement, **instantané rappelé après rechargement**, ancien `.alpha` écrit à la main, migration) ; contre-preuve : sans `<STATE>` → **16 échecs** (T15 4, T16 12) |
| 7 | pont natif | Un commit d'interface réordonné/incomplet versait les propriétés sur un **autre** canal ; la ligne « Aucune piste » créait un canal fantôme `native_0` ; `nativeIndex` convertissait un **chiffre** d'identifiant en indice ; la sélection de l'interface était écrasée à chaque publication ; la signature d'état ignorait `id` et `height` | Appariement **positionnel** côté `buildProjectState`/commit, regex d'indice, publication sans identité | Appariement par **identité** de bout en bout, `nativeIndex = -1` pour un identifiant inconnu, aucun canal fantôme, signature incluant `id` et `height`, sélection conservée quand les canaux sont publiés | tests JS **p1cx11** et **p1cx12** ; contre-preuve : `native-bridge.js` antérieur → les deux tests échouent (`AssertionError`) |
| 8 | version | Le rapport de mission annonçait **0.5.2** alors que `CMakeLists.txt`, `installer/ALPHAStudio.iss`, `.github/workflows/windows-build.yml`, `Engine.h`, `Source/Main.cpp`, `native-bridge.js`, `UI/AlphaStudio/src/*`, le livrable, `Integration/README.md`, `THIRD_PARTY_NOTICES.md` et les assertions de version des tests déclaraient **0.5.1** | Montée de version annoncée dans les docs sans synchronisation des déclarations ; le livrable embarqué (seule copie lue par WebView2) portait encore l'ancienne version | Version réellement livrée = **0.5.2**, décidée d'après la règle de versionnement **déjà écrite** dans `CHANGELOG.md` (chaque livraison fait évoluer le numéro dans CMakeLists, iss, Engine.h, Main.cpp et le livrable) — aucune version inventée : toutes les déclarations synchronisées, assertions de version des tests mises à jour (`repair-0.5`, `j2f`), livrable **régénéré** (`python3 UI/AlphaStudio/build.py` → **1 253 084 octets**), mentions **historiques** 0.5.1 conservées (CHANGELOG 0.5.1, runs CI, colonne Version d'`ISSUE_TRACKER`, `ETAPES` §8) | `grep -rn "0\.5\.1"` : plus aucune occurrence dans les sources, l'installateur, la CI, le livrable ou les tests ; CI Windows run **46187200706** → artefact **`ALPHAStudio-Setup-0.5.2-x64`** |

Aucun de ces défauts n'a été traité par un commentaire ou par un test
superficiel : chaque correction est un **comportement** du modèle, du moteur,
du pont ou du format de persistance, vérifié sur les valeurs réelles après
exécution.

### 9.2 Inspection complémentaire du POINT 1 (au-delà des deux défauts signalés)

Points du périmètre revus et **vérifiés verts** (aucune anomalie réelle
restante trouvée en plus de celles du tableau 9.1) : création/suppression de
pistes et de dossiers (12.3, 12.4, T12), conversion entre les **12 types**
(12.6, p1cx9, p1cx10), hiérarchie de dossiers et cycles (12.1, 12.2, T12),
routage pistes/groupes/FX validé (12.10, T12, T13), identifiants stables des
bus et création/suppression/réorganisation (12.5, 12.7, 12.11, **12.13**, T14),
départs auxiliaires pré/post-fader avec cible validée (12.11, T4, T13),
instantanés et restauration du mixage appariés par id (12.8, **T16**),
synchronisation modèle ↔ moteur JUCE (**T14**, **T15**), synchronisation pont
natif ↔ interface (p1cx1→p1cx12), sauvegarde/fermeture/rechargement `.alpha`
(T12, **T16**), compatibilité des anciens projets — `.alphaproj` sans ids,
`.alpha` sans `<STATE>`, documents sans aucun identifiant (12.2, 12.7, 12.12
scénario 6, **T16**).

### 9.3 Fichiers modifiés (commit `9c9f2d0`)

| Fichier | Nature de la modification |
|---|---|
| `Engines/ALPHA-Studio/Source/AlphaProjectCore.h` | `replaceState()` : fusion des pistes et des **bus** par identité, références déclarées, conservation des canaux/bus non listés, repli positionnel borné, filtrage des notes artefacts |
| `Engines/ALPHA-Studio/Source/Engine.h` | `reconcileTracksWithCore`/`reconcileBusesWithCore`, `coreTrackIndexOf`/`coreBusIndexOf`, `sameInserts`, `detachRecordingLanesOf`, appariements par identité (`syncCoreFromEngine`, `syncInsertsToCore`, `syncClipsFromCore`, `reconcile(Bus)InsertsWithCore`, pistes armées), `buildStateFromEngine`, `.alpha` avec élément `<STATE>` et chargement prioritaire, `alphaStudioVersion = "0.5.2"` |
| `UI/AlphaStudio/native-bridge.js` | appariement par identité (publication et commit), `nativeIndex = -1`, aucun canal fantôme, signature `id`+`height`, sélection conservée, `appVersion` 0.5.2 |
| `UI/AlphaStudio/alpha-studio.html` | livrable **régénéré** (1 253 084 octets) |
| `UI/AlphaStudio/src/app.js`, `src/body.html`, `src/layout.js` | version affichée 0.5.2 |
| `tests/alpha-core.test.cpp` | groupes **12.12** (8 scénarios `replaceState`) et **12.13** (bus) |
| `tests/engine-behaviour.test.cpp` | harnais **T13**, **T14**, **T15**, **T16** |
| `tests/point1-complementary-ui.test.js` | tests **p1cx11**, **p1cx12** |
| `tests/point1-native.test.js` | assertions de `point1g` **renforcées** sur la forme corrigée (+ interdiction des formes anciennes) |
| `tests/repair-0.5.test.js`, `tests/j2-j6-native.test.js` | assertions de version 0.5.2 (iss, workflow, CMake, `Main.cpp`, livrable, installateur) |
| `CMakeLists.txt`, `installer/ALPHAStudio.iss`, `installer/THIRD_PARTY_NOTICES.md`, `.github/workflows/windows-build.yml`, `Source/Main.cpp`, `Integration/README.md` | version 0.5.2 (projet, cible, installateur, nom de sortie et artefacts CI, métadonnées affichées) |
| `CHANGELOG.md`, `TEST_REPORT.md`, `POINT1-INTEGRAL.md`, `FEATURE_STATUS.md`, `ISSUE_TRACKER.md`, `ARCHITECTURE.md` | documentation (commit docs de la même branche) |

**Aucun test existant supprimé, contourné ni assoupli.** Le seul test modifié
(`point1g`, statique) vérifiait précisément la forme **positionnelle** corrigée
: ses assertions ont été portées sur la forme corrigée **et** complétées par
l'interdiction explicite des formes anciennes.

### 9.4 Résultats réellement exécutés

| Vérification | Commande | Résultat |
|---|---|---|
| Modèle C++17 | `g++ -std=c++17 -Wall -Wextra -O1 -o /tmp/alpha-core-tests tests/alpha-core.test.cpp && /tmp/alpha-core-tests` | **12 groupes PASS** (RC=0), dont 12.12 et 12.13 |
| Moteur réel (JUCE 8.0.4 pompé) | harnais `tests/engine-behaviour.test.cpp` lié aux objets JUCE réels | **`BEHAVIOUR_OK`** (RC=0) — T13, T14, T15, T16 PASS ; T1→T12 inchangés |
| Tests JS | `node --test tests/*.test.js` | **83 tests, 83 pass, 0 fail** |
| Suite complète | `JUCE_MODULES_DIR=/tmp/JUCE bash tests/run.sh` | **5/5 étapes vertes** |
| Livrable | `python3 UI/AlphaStudio/build.py` | **1 253 084 octets** |
| Cohérence de version | `grep -rn "0\.5\.1"` (sources, installateur, CI, livrable, tests) | **0 occurrence** hors mentions historiques documentées |
| Hygiène | `git diff --check` | propre |
| **Compilation Windows Release** | CI run **46187200706** sur `9c9f2d0eea9b96cc2fb068ddd04f0df061736d69` | **success** (4 min 23 s) — job « Tests internes C++17, J1 et pont J2-J6 » **success** (12 groupes C++, **83 tests JS**, syntaxe JUCE `-Werror`) et job « Compilation Windows / WebView2 » **success** (MSVC **Release**, ASIO SDK 2.3.4, WebView2 1.0.1901.177, Inno Setup, installation/désinstallation silencieuses) |
| Artefacts CI | `gh api …/runs/46187200706/artifacts` | **`ALPHAStudio-Setup-0.5.2-x64`** (9 278 034 o) et `ALPHA-Studio-Windows` (12 199 128 o) |
| CI J1 | run **46187200700** | **success** (35 s) |
| **Compilation Windows Release de la tête de branche** (commit docs `3d4c73a`) | run **46188120868** déclenché par `workflow_dispatch` (les fichiers `.md` racine ne sont pas dans les filtres de chemins du push) | **success** — les deux jobs verts ; artefact **`ALPHAStudio-Setup-0.5.2-x64`** (9 279 297 o) et `ALPHA-Studio-Windows` (12 199 127 o) |

### 9.5 Contre-preuves (le code corrigé est nécessaire)

| Code remis dans son état antérieur | Tests rejoués | Résultat observé |
|---|---|---|
| `AlphaProjectCore.h` (`git show HEAD~:…`) | harnais moteur complet | T13 : **15 échecs** puis **faute de segmentation** (exit **139**) |
| `Engine.h` (`git show HEAD~:…`) | harnais moteur complet | **33 échecs** — T14 : 11, T15 : 11, T16 : 11 (exit 1) |
| `Engine.h` corrigé **moins** l'élément `<STATE>` du `.alpha` | harnais moteur complet | **16 échecs** — T15 : 4, T16 : 12 |
| `AlphaProjectCore.h` corrigé **moins** la fusion des bus par identité | `alpha-core` | 12.13 **avorte** : `Assertion 'core.state.buses.size () == 4' failed` (exit **134**) |
| `native-bridge.js` (`git show HEAD~:…`) | `node --test --test-name-pattern="p1cx11|p1cx12"` | **2 échecs** (`AssertionError`) |

### 9.6 Version finale et commits

- **Version finale : 0.5.2** — cohérente entre les sources (`Engine.h`,
  `CMakeLists.txt`, `Source/Main.cpp`), le pont et le livrable
  (`appVersion`, `data-alpha-version`, `alpha-studio.html` régénéré),
  l'installateur (`MyAppVersion`, sortie `ALPHAStudio-Setup-0.5.2-x64`), la CI
  (noms d'artefacts) et les docs. Aucun numéro de version n'a été inventé : la
  règle de versionnement du dépôt (`CHANGELOG.md`, en-tête) est appliquée, et
  la version annoncée est **réellement construite** par la CI Windows.
- **Commit contenant l'ensemble des corrections** : `9c9f2d0` (modèle, moteur,
  pont natif, livrable, installateur, CI, tests) — documentation dans le commit
  suivant de la même branche.

### 9.7 Limitations restantes (honnêtes, inchangées)

- **C3 / W-3** : aucun son mesuré sur carte audio matérielle, aucun greffon
  VST3 réel chargé ; la `.alpha` avec **médias et inserts VST3 réels** n'est
  donc pas validée (le format et l'identité des canaux le sont, T16).
- **W-1 / W-2** : installation sur une machine utilisateur non exécutée
  (seulement installation/désinstallation silencieuses sur le runner CI).
- **N-2 / N-3 / N-4 / N-5** : audit visuel des 59 fenêtres dans un vrai
  navigateur jamais effectué ; interface non essayée dans WebView2 réel avec le
  moteur natif en ligne ; matrice d'audit v6 partiellement résolue.
- **V-1** : piste vidéo publiée et verrouillée, aucun décodage vidéo réel.
- **D9** : compensation de latence des inserts jamais implémentée.
- **Canaux FX mono/surround** : **non implémentés** et annoncés comme tels
  (aucun canal créé silencieusement).

Le **POINT 2 n'a pas été commencé** : cette mission s'est limitée au périmètre
POINT 1, conformément à la demande.

## 10. RAPPORT FINAL UNIQUE — mission corrective finale POINT 1 : insertion et réconciliation PAR IDENTITÉ

**Campagne** : suite directe du §9 (même branche, version **0.5.2** conservée).
**Branche** : `arena/42ddc677-alphastudio-mixte` · **Commit des corrections** :
`4081b64` (moteur + modèle + tests comportementaux), sur `0c19f29`.
La documentation (présent fichier, `CHANGELOG.md`, `TEST_REPORT.md`,
`FEATURE_STATUS.md`, `ISSUE_TRACKER.md`) est poussée dans le commit suivant de
la même branche, et la **tête finale** est recompilée par la CI Windows.

Périmètre strict : **POINT 1**. Le **POINT 2 n'a pas été commencé** et le
périmètre des autres options n'a pas été modifié.

### 10.1 Défaut principal signalé — cause technique exacte et correction

**Symptôme visé** : insertion d'une piste ou d'un bus **en début** ou **au
milieu** d'une liste réordonnée → mauvais objet moteur/piste, perte ou
déplacement d'inserts, taps pré-fader mal raccordés, voies d'enregistrement mal
associées, routage incorrect.

**Cause technique exacte, vérifiée ligne à ligne dans `Engine.h` `0c19f29`** :

1. `reconcileTracksWithCore()` créait l'objet neuf **en fin de liste** avec un
   identifiant provisoire `"pending_" + id`, puis cherchait à le remettre en
   ordre en comparant `tracks[k]->id` à **l'identifiant définitif** du modèle :
   `"pending_x" != "x"`, donc **jamais apparié**. Toute insertion en tête ou au
   milieu laissait le canal neuf en queue de liste.
2. Le filet `while (tracks.size() > core.state.tracks.size()) removeTrack (tracks.back().get());`
   détruisait alors **le dernier** objet — un canal légitime — dès que les
   tailles divergeaient.
3. `applyCoreState()` ré-étiquetait ensuite **PAR INDICE**
   (`const auto& cs = core.state.tracks[i]; t->id = alphaString (cs.id);`) :
   chaque objet du moteur recevait l'identité du canal à la même **position**,
   donc `srcId`, `tapId`, `faderId`, nœuds de départ, inserts, taps pré-fader,
   routages et voies de prise se retrouvaient **décalés d'un canal** — exactement
   les conséquences listées dans la demande.
4. Même mécanisme pour les bus (`reconcileBusesWithCore()` +
   `buses[i]->busId = alphaString (core.state.buses[i].id)`), avec en plus
   `while (buses.size() > core.state.buses.size() && ! buses.empty()) removeBus (buses.back().get());`.

**Correction appliquée** (`Engine.h`) :

- Réconciliation en **UN passage dans l'ordre du modèle** : chaque entrée du
  modèle **consomme** l'objet moteur qui porte SON identifiant (suivi
  `consommes`/`dejaPris` : un objet déjà consommé ne peut pas l'être deux fois,
  donc un identifiant dupliqué côté modèle ne réaffecte jamais un canal
  existant) ; sinon un objet **neuf** est créé et reçoit **IMMÉDIATEMENT**
  l'identifiant définitif du modèle — plus aucun `pending_…`.
- Les objets **non consommés** sont les seuls détruits (canal réellement supprimé
  du modèle), avec leurs nœuds (`srcId`, `tapId`, `faderId`, nœuds de départ,
  inserts) et leurs voies de prise (`detachRecordingLanesOf`).
- La remise en ordre **déplace les `unique_ptr`** : les nœuds du graphe ne sont
  ni recréés, ni transférés d'un canal à l'autre, ni détruits/reconstruits.
- Une entrée du modèle **sans identifiant** (donnée ancienne) consomme un objet
  provisoire du moteur (`engine_track_*` / `engine_bus_*`) à défaut d'en créer un.
- Filet de sécurité : tout objet qui resterait non apparié est **détaché du
  graphe avant destruction** (aucun nœud orphelin, aucune fuite de connexion).
- `applyCoreState()` n'écrit plus par position : chaque objet du moteur est
  apparié à l'entrée du modèle qui porte **son identifiant**, chaque entrée
  n'étant consommée qu'**une fois** (`entreePrise` / `busPris`) ; un identifiant
  de modèle vide n'écrase plus l'identité d'un objet du moteur ; un objet non
  apparié ne reçoit **aucun** état.

### 10.2 Défauts LIÉS découverts par l'inspection obligatoire (et corrigés)

La demande imposait de ne pas s'arrêter au défaut d'insertion et d'inspecter
toute dépendance positionnelle restante. Huit défauts réels supplémentaires ont
été constatés dans le code, puis corrigés et testés.

| # | Couche | Défaut constaté (code vérifié) | Cause technique exacte | Correction | Preuve |
|---|---|---|---|---|---|
| 1 | moteur | Identités provisoires **ambiguës** : un objet créé par le moteur pouvait porter provisoirement l'identité d'un canal du projet et être résolu comme destination de routage à sa place | `createTrack()` posait `"native_" + tracks.size()` — **le même préfixe que le générateur du modèle** (`makeTrackId()`) ; `createBus()` calculait un `maxN` sur les `bus_N` existants, schéma **identique aux ids de bus du modèle** | `provisionalTrackId()` / `provisionalBusId()` : préfixes moteur distincts (`engine_track_N`, `engine_bus_N`), unicité vérifiée côté **moteur ET modèle** | T17–T22 (aucune identité provisoire publiée : `stateJson()` ne contient plus `pending_`) |
| 2 | moteur | Une piste était recâblée sur **un autre bus** que celui du modèle après renommage, homonymie ou réorganisation des bus | `resolveTrackOutput()` comparait le **libellé** `outputDevice` aux **noms** des bus et **retournait avant** la résolution par `busId` | `busId` (identité stable) résolu **AVANT** tout ; nom puis indice uniquement en **repli** pour les anciens projets sans identité | **T19** : contre-preuve ciblée — réconciliations corrigées mais `resolveTrackOutput()` inchangé → **5 ECHEC** (câblages piste→bus) |
| 3 | modèle | `setTrack {field:"bus"}` laissait un **libellé de destination périmé** (« Bus A ») sur une piste sommée dans un autre bus : affichage faux **et** repli par nom du moteur sur le mauvais bus | `assignTrackBus()` pose indice + `busId` mais ne touche pas `outputDevice`, contrairement à `setTrackRouting` | le libellé suit le bus réellement affecté (un canal sommé dans un Groupe/FX conserve le nom du Groupe, sa destination réelle) | **T19** (routages mesurés sur les connexions du graphe) |
| 4 | moteur | Les **inserts de bus** du modèle étaient **effacés PAR INDICE** à chaque synchronisation — donc à chaque publication d'état vers l'interface (`stateJson()`), à chaque opération d'insert sur une **piste** et à la fin de l'analyse des greffons ; la réconciliation suivante retirait alors du graphe les greffons ainsi effacés | `syncInsertsToCore()` se terminait par `for (i < buses.size() && i < core.state.buses.size()) core.state.buses[i].inserts.clear();` — le modèle est pourtant la **seule source** des inserts de bus (aucune commande ne les ajoute au graphe) | état réel des greffons de bus recopié **PAR IDENTITÉ** (`coreBusIndexOf(busId)`) ; une déclaration dont l'instanciation est encore en cours (liste du moteur vide) est **conservée** ; facteur commun `insertStateOf()` | **T22** : contre-preuve — `Engine.h`/`AlphaProjectCore.h` de `0c19f29` → **20 ECHEC** |
| 5 | moteur | Les commandes d'insert portant sur un **bus** (`"kind":"bus"`) étaient **détournées vers le chemin des inserts de piste** : elles visaient la piste sélectionnée (`index`, défaut `selectedTrack`) et le bus restait inchangé — sur une machine où le greffon est analysé, le greffon aurait été ajouté **à la piste** | `if (cmd == "addInsert") { addInsertReal (jInt (p, "index", core.state.selectedTrack), …) }` sans examiner `kind` ; `removeInsert`, `moveInsert`, `setInsertBypass`, `setInsertParameter` idem | ces commandes, quand `kind == "bus"`, passent par le modèle (`dispatchCore(cmd, p, true)`) qui les instancie réellement dans le graphe **par identité de bus** (`reconcileBusInsertsWithCore`) | **T22** : pré-correction, `addInsert {kind:"bus"}` répondait `Greffon introuvable dans la liste analysée : VST3|Comp|Alpha|1001…` et `setInsertBypass {kind:"bus"}` répondait `Indice d'insert invalide` |
| 6 | modèle | La cible d'un insert de bus ne pouvait être désignée que **PAR INDICE** (`busIndex`) : un bus réordonné/supprimé recevait les greffons d'un autre | `insertTarget()` et `commitInserts()` lisaient `jInt (p, "busIndex", …)` alors que `setBus`, `setBusRouting` et `removeBus` acceptent déjà l'identité stable | `insertBusIndex()` : `busId`/`id` accepté (identité stable), `busIndex` en compatibilité, **busId inconnu refusé explicitement** (jamais replié sur un autre bus) | **T22** (`busId` inconnu → commande refusée, rien n'est écrit) |
| 7 | moteur | `buildStateFromEngine()` appareillait les inserts **pré-analysés** au chargement d'un `.alpha` ancien **PAR POSITION** dans la liste du moteur | `if (loadedInserts != nullptr && ti < loadedInserts->size()) ts.inserts = (*loadedInserts)[ti];` | `LoadedInserts = vector<pair<String, vector<InsertState>>>` : appariement **par identité de piste**, chaque entrée consommée une fois (`insertsUtilises`) | T16 (chargement/migration `.alpha`) non régressé ; durcissement sans changement observable dans le chemin actuel (l'ordre de création y est garanti identique) — déclaré comme tel |
| 8 | moteur | Filets de destruction **positionnels** (`remove*(back())`) capables de détruire un canal légitime | voir §10.1 points 2 et 4 | supprimés : la destruction ne porte que sur les objets **non consommés** par l'appariement | T20 (suppressions + insertions + réorganisation simultanées) |

### 10.3 Tests comportementaux ajoutés (`tests/engine-behaviour.test.cpp`)

**221 vérifications réelles** ajoutées (T17 → T22), portant sur les
**identifiants de nœuds du graphe audio** (`srcId`, `tapId`, `faderId`, nœuds de
départ, nœuds d'insert), les **connexions réelles** du graphe
(`countConn`/`countFrom`/`countTo`), l'**état publié** (`stateJson()`) et les
**fichiers de prise réellement écrits** — jamais sur la présence d'une chaîne
dans le code source. Le fichier passe de 345 à **566 vérifications**.

| Test | Scénario | Ce qui est mesuré |
|---|---|---|
| **T17** | insertion d'une piste **EN PREMIÈRE position** (4 pistes + groupe + dossier préexistants) | signatures de nœuds mémorisées **avant** ; chaque ancienne piste conserve **exactement** ses nœuds (`srcId/tapId/faderId` + départs + inserts) ; ordre final du moteur = ordre du modèle ; routages et inserts restés sur leur propriétaire ; **aucun** nœud préexistant réaffecté à la piste neuve (comparaison de la liste complète des uid) ; aucune identité provisoire publiée ; graphe vivant après `pump()` |
| **T18** | insertion **AU MILIEU** + **réorganisation simultanée** | identités et nœuds par piste ; inserts et départs restés au propriétaire initial ; appartenance (`parent`) et destination (`outputTrackId`) intactes ; niveaux restés sur leur canal ; types restés sur leur canal ; connexions réelles groupe→membres (2 canaux) |
| **T19** | insertion et réorganisation des **BUS** (bus neuf en **1re** position, puis **au milieu**) | chaque bus conserve SES nœuds (`id`, `tapId`, départs, inserts) ; le bus neuf a ses propres nœuds ; noms et sortie physique restés sur leur bus ; **les pistes pointent toujours vers les bons bus** — mesuré sur les connexions réelles `faderId → busHeadOf(bus)` (2 canaux) ; affectations `busId` conservées par identité ; signatures des pistes inchangées |
| **T20** | **suppression au milieu + insertion ailleurs + réorganisation simultanée** | survivants gardent leur identité **et** leurs nœuds ; aucun objet supprimé ne réapparaît (uid absents du graphe) ; voies de prise et fichiers conservés ; aucune identité provisoire publiée |
| **T21** | **enregistrement réel** pendant une modification structurelle (3 pistes armées, prise démarrée dans le harnais, insertion + suppression pendant la prise) | voies de prise attachées aux **bons** objets et aux **bons fichiers** ; octets réellement écrits accessibles ; voie du canal supprimé **détachée** ; aucun pointeur invalide ni corruption (pompage audio réel pendant et après) ; aucune prise importée sur la piste ajoutée pendant l'enregistrement ; identités conservées jusqu'au bout de la prise |
| **T22** | **inserts de bus** : commandes réelles, identité et conservation | un greffon différent déclaré sur chaque bus **par identité** (`busId`) ; chaque bus porte SON greffon (nom + uid réels) ; **aucune piste** ne reçoit de greffon (moteur et modèle) ; `busId` inconnu **refusé** sans effet ; inserts **conservés après publication d'état** (`stateJson()`) et après `syncInsertsToCore()` ; publiés à l'interface ; chaque greffon **suit son bus** lors d'une réorganisation ; survivants intacts après suppression d'un bus au milieu ; le greffon du bus supprimé ne réapparaît **sur aucun autre bus** ; publication honnête après suppression ; bypass inscrit sur le **bon** bus uniquement |

Les libellés de fin de test sont désormais **honnêtes** : `rapport()` n'affiche
`PASS` que si **aucune** vérification du test n'a échoué (`FAIL (n
vérification(s) en échec)` sinon). Aucun test existant (T1 → T16) n'a été
supprimé, contourné, désactivé ni affaibli ; les garanties T13 → T16 sont
intégralement conservées et toujours vertes.

### 10.4 Contre-preuves exécutées (le code corrigé est nécessaire)

| État du code | Tests | Résultat réel |
|---|---|---|
| `Engine.h` + `AlphaProjectCore.h` du commit `0c19f29` (schéma `pending_`), tests T17 → T22 | harnais comportemental complet | **exit 1 — 44 ECHEC** : T17 **4**, T18 **3**, T19 **10**, T20 **1**, T21 **6**, T22 **20**. Libellés réels : nœuds non conservés après insertion en tête/au milieu (pistes **et** bus), câblages départs/faders perdus, voies de prise pointant sur les mauvais fichiers, voie non détachée après `removeTrack`, prise importée sur la mauvaise piste, inserts de bus effacés par la publication d'état, commandes d'insert de bus détournées |
| réconciliations corrigées, `resolveTrackOutput()` **inchangé** | T19 | **5 ECHEC** — « A toujours câblée sur SON bus (2 canaux) », « B toujours câblée sur SON bus », « C … », « B toujours câblée sur le bus Effets », « A toujours câblée sur le bus Retours » : preuve que la résolution par **nom** du bus était un défaut **indépendant** |
| réconciliations + routage corrigés, `syncInsertsToCore()`/commandes d'insert **inchangés** | T22 | **20 ECHEC** (voir §10.2 lignes 4, 5 et 6) |
| code final `4081b64` | T1 → T22 | **exit 0 — `BEHAVIOUR_OK`**, 0 ECHEC |

### 10.5 Fichiers modifiés (commit `4081b64`)

| Fichier | Modifications |
|---|---|
| `Engines/ALPHA-Studio/Source/Engine.h` | `provisionalTrackId()`/`provisionalBusId()` (nouveaux) ; `createTrack()`/`createBus()` (identité provisoire non ambiguë, bloc `maxN` supprimé) ; `resolveTrackOutput()` (bus par identité avant le libellé) ; `reconcileTracksWithCore()`/`reconcileBusesWithCore()` (réécrits : appariement par identité, identité définitive dès la création, remise en ordre par déplacement de `unique_ptr`, filets de détachement) ; `applyCoreState()` (appariement par identité avec consommation unique, pistes **et** bus) ; `insertStateOf()` (nouveau) ; `syncInsertsToCore()` (inserts de bus par identité, plus d'effacement par indice) ; `buildStateFromEngine()`/`syncCoreFromEngine()`/`loadProject()` (`LoadedInserts` apparié par identité) ; routage vers le modèle des commandes d'insert `kind:"bus"` |
| `Engines/ALPHA-Studio/Source/AlphaProjectCore.h` | `insertBusIndex()` (nouveau) ; `insertTarget()`/`commitInserts()` (bus visé par identité stable, busId inconnu refusé) ; `setTrack {field:"bus"}` (libellé de destination cohérent avec le bus réel) |
| `tests/engine-behaviour.test.cpp` | T17, T18, T19, T20, T21, **T22** (221 vérifications) + helpers `trackSignature`, `busSignature`, `uidNodesCanaux`, `uidsPiste`, `jsonArray`, `docState`, `entreeId`, `entreeNeuve`, `insertBusNom`, `nbInsertsBus`, `insertBusUid`, `rapport` |

Aucune modification d'`UI/AlphaStudio/src/*` ni de `native-bridge.js` : le
livrable embarqué `alpha-studio.html` n'avait pas à être régénéré (vérifié :
`git status` ne liste que les trois fichiers ci-dessus).

### 10.6 Résultats réellement exécutés (sandbox Linux, JUCE 8)

| Suite | Commande | Résultat |
|---|---|---|
| Noyau C++ (modèle) | `g++ -std=c++17 -Wall -Wextra -O1 -o /tmp/alpha-core-tests tests/alpha-core.test.cpp && /tmp/alpha-core-tests` | **exit 0 — 12 groupes de tests PASS** |
| Comportementaux moteur | `g++ -std=c++17 -O1 -pthread … tests/engine-behaviour.test.cpp … && /tmp/alpha-engine-test/behaviour` | **exit 0 — `BEHAVIOUR_OK`, T1 → T22 PASS, 0 ECHEC** |
| Tests JS (pont, UI, persistance, native) | `node --test tests/*.test.js` | **83 tests, 83 pass, 0 fail** |
| Intégration complète | `JUCE_MODULES_DIR=/tmp/JUCE bash tests/run.sh` | **exit 0 — 5/5** (livrable régénéré, syntaxe JS, noyau C++, J1 + pont J2 → J6 + POINT 1 volet 5, syntaxe JUCE 8 + propreté + grep de contrôle) |
| Propreté du diff | `git diff --check` | **exit 0** (aucune erreur de blanc) |

### 10.7 Compilation Windows Release MSVC, WebView2 et installateur

Le commit `4081b64` touche `Engines/ALPHA-Studio/Source/**` et `tests/**` : les
filtres de chemins du workflow ont déclenché **automatiquement** au push

- **run `46191787217`** (« Windows JUCE/WebView2 build ») → **success** en
  4 min 05 s : job « Tests internes C++17, J1 et pont J2-J6 » **success**
  (JUCE 8.0.4 cloné, `tests/run.sh` complet : 12 groupes C++, 83 tests JS,
  syntaxe JUCE `-Werror`) et job « Compilation Windows / WebView2 » **success**
  avec ses **15 étapes** vertes — paquet WebView2 pour JUCE 8.0.4, SDK ASIO
  Steinberg, bootstrapper WebView2 Evergreen, configuration CMake **Visual
  Studio 17 2022 / x64**, **`cmake --build build --config Release`** (MSVC
  Release), copie de `WebView2Loader.dll`, préparation du dossier installable,
  **construction de l'installateur Inno Setup 0.5.2**, publication des deux
  artefacts et **test silencieux installation / désinstallation** ;
- **run `46191787290`** (« J1 Web Audio regression », runner ubuntu) →
  **success** en 25 s.

Artefacts : **`ALPHAStudio-Setup-0.5.2-x64`** = **9 280 953 octets**,
**`ALPHA-Studio-Windows`** = **12 202 297 octets**.

Le commit de documentation qui suit (fichiers `.md` racine, hors filtres de
chemins) ne déclenche rien : un run **`workflow_dispatch` est lancé sur cette
tête finale** dès le push, pour que la compilation porte sur la tête de branche
et non sur un commit intermédiaire. Son identifiant et ses résultats sont
reportés dans le rapport final de mission (12 points) et en §10.9. Détail
complet : `TEST_REPORT.md` §3.9.

### 10.8 Limites réellement restantes (honnêtes)

- **Aucun greffon VST3 réel** dans le harnais Linux : les inserts de bus sont
  vérifiés au niveau du **modèle**, de l'**état publié** et de l'**identité des
  bus** (T22) ; leur **instanciation** dans le graphe (`findPlugin` →
  `createPluginInstanceAsync`) reste à valider sur une machine Windows avec des
  greffons analysés (limite **C3/W-3**, inchangée).
- **Aucune carte audio matérielle** : les mesures sont faites sur le graphe
  JUCE en sandbox (limites C3/W-3).
- **W-1/W-2** : installation sur une machine utilisateur non exécutée
  (installation/désinstallation silencieuses sur le runner CI uniquement).
- **N-2 → N-5** : audit visuel des 59 fenêtres dans un vrai navigateur jamais
  effectué ; interface non essayée dans WebView2 réel avec le moteur natif en
  ligne.
- **V-1** : piste vidéo publiée et verrouillée, aucun décodage vidéo réel.
- **D9** : compensation de latence des inserts jamais implémentée.
- **Canaux FX mono/surround** : **non implémentés** et déclarés comme tels.
- Le durcissement §10.2 ligne 7 (`LoadedInserts` par identité) n'a **pas** de
  comportement observable différent dans le chemin de chargement actuel (l'ordre
  de création y est garanti identique) : il est couvert par non-régression T16,
  et non par un test qui échouerait avant correction. Déclaré comme tel.

### 10.9 Version finale, commits et CI

- **Version : 0.5.2 conservée** — aucune nouvelle version n'est justifiée par la
  règle de versionnement du dépôt (`CHANGELOG.md`, en-tête) : il s'agit de
  corrections de défauts du POINT 1 à l'intérieur de la même livraison, sans
  nouvelle fonctionnalité visible ni rupture de format. Toutes les déclarations
  (`CMakeLists.txt`, `installer/ALPHAStudio.iss`, `.github/workflows/windows-build.yml`,
  `Engine.h`, `Source/Main.cpp`, `native-bridge.js`, livrable) restent à 0.5.2.
- **Commit des corrections** : `4081b64` (code + tests) — documentation dans le
  commit suivant de la même branche.
- **CI Windows du commit de code** : run **`46191787217`** → **success**
  (MSVC Release, installateur 0.5.2, installation/désinstallation silencieuses),
  artefacts **`ALPHAStudio-Setup-0.5.2-x64`** (9 280 953 o) et
  **`ALPHA-Studio-Windows`** (12 202 297 o) ; run **`46191787290`**
  (« J1 Web Audio regression ») → **success**.
- **CI de la TÊTE FINALE** : run `workflow_dispatch` déclenché sur le commit de
  documentation (tête de branche) — identifiant et résultats dans le rapport
  final de mission et `TEST_REPORT.md` §3.9.

Le **POINT 2 n'a pas été commencé** ; ce rapport attend la **vérification
indépendante** avant tout passage au POINT 2.

---

## 11. RAPPORT FINAL — mission corrective finale POINT 1 : synchronisation RÉELLE des paramètres et de l'état binaire des inserts VST3 des bus

Mission exclusive (le POINT 2 n'a pas été commencé). Base : tête `573f882`
(livraison précédente « insertion et réconciliation PAR IDENTITÉ »). Commit de
code : **`b24e117`**. Version : **0.5.2 conservée** (même livraison corrective,
règle `CHANGELOG.md`).

### 11.1 Défaut principal signalé — cause technique exacte

`reconcileBusInsertsWithCore()` (et `reconcileInsertsWithCore()` pour les
pistes, même schéma) concluait « inserts identiques » via `sameInserts()` —
qui ne compare que l'**identité du greffon** (taille de la liste, nœud non
nul, uid numérique / chemin du module / nom réel) — puis n'appliquait **que
`node->setBypassed(wanted[k].bypassed)`** avant de `continue`r. Conséquences
réelles, vérifiées par l'audit puis par contre-preuve chiffrée (§11.5) :

1. `setInsertParameter` (bus) mettait à jour `params[]` du modèle ; la
   réconciliation ne transmettait **rien** au processeur VST3 vivant ;
2. la publication d'état suivante (`stateJson()` → `syncInsertsToCore()`)
   recopiait le modèle **depuis le processeur** (`insertStateOf`) : la valeur
   demandée était **écrasée** — modification perdue en silence ;
3. `setInsertState` était classé **non structurel** (`needsStructural`
   renvoyait `false`) : aucune réconciliation ne suivait, l'état binaire
   n'atteignait jamais l'instance, et la sync suivante l'écrasait aussi ;
4. `addBusInsert()` appliquait `setStateInformation` à la création mais
   **jamais** les `params[]` déclarés par le modèle.

### 11.2 Défauts LIÉS découverts par l'inspection obligatoire (tous corrigés)

- **D-A — formats base64 incompatibles entre l'écriture et la lecture du
  moteur** : le moteur publiait les états de greffons en base64 **brut**
  (`Base64::toBase64` dans `insertStateOf` et `buildStateFromEngine`) mais les
  décodait avec `MemoryBlock::fromBase64Encoding`, qui exige le format JUCE
  **« taille.base64 »** (`toBase64Encoding`). Un état publié par le moteur
  n'était donc **jamais décodable par le moteur lui-même** : même avec la
  réconciliation corrigée, `setStateInformation` aurait reçu un bloc vide.
  Corrigé par `alphaStateFromBase64()` : décodage **tolérant aux deux
  formats** (JUCE « taille.base64 » des `.alpha` antérieurs et base64 brut du
  modèle/`.alphaproj`/interface), avec `flush()` réel du flux — sans flush, le
  bloc conserve la **capacité allouée** (32 o) au lieu des octets décodés et un
  état court était transmis avec des octets parasites.
- **D-B — destruction des instances lors d'un simple réordonnancement** :
  toute différence de liste (ajout, suppression, **déplacement**) faisait
  détruire la chaîne entière puis la recréer. Pour un insert de bus, un
  `moveInsert` détruisait donc des greffons fonctionnels. Corrigé par
  `conserverInsertsDeclares()` : les instances dont l'identité est toujours
  déclarée sont **conservées et remises dans l'ordre du modèle** ; seuls les
  greffons **manquants** sont instanciés (`restoreMissingTrackInserts` /
  `restoreMissingBusInserts`), avec signalement explicite des greffons
  déclarés mais introuvables (`insertIssues`).
- **D-C — état binaire appliqué puis écrasé par les `params[]` périmés** :
  après application d'un état (qui **porte** les paramètres du greffon), la
  passe de paramètres repoussait les `params[]` publiés par une
  synchronisation **antérieure**. Corrigé : quand un état est appliqué, le
  modèle est immédiatement repeuplé depuis les valeurs **réelles** du
  processeur et la passe de paramètres est sautée.
- **D-D — persistance des inserts de bus** : `buildStateFromEngine()`
  (sauvegarde `.alpha` via `<STATE>` et `.alphaproj` via `portableState`)
  conservait les inserts de bus **du modèle** sans restituer l'état **vivant**
  des greffons (contrairement aux pistes) : une sauvegarde écrite avant une
  publication d'état perdait les réglages réels. Corrigé : l'état vivant est
  restitué quand l'instanciation est complète, avec garde-fou asynchrone
  (liste moteur plus courte que le modèle = instanciation en cours → la
  déclaration du modèle est conservée intacte, côté sync ET côté sauvegarde).
- **D-E — `enabled` décoratif** : l'état « actif/inactif » publié n'était pas
  recopié dans `insertStateOf` et ne pilotait rien. Corrigé : `Insert.enabled`
  suit le modèle, le bypass **réel** du nœud = `bypassed || !enabled`, et
  `insertStateOf` publie la valeur réelle.
- **D-F — aucune validation des états/indices côté modèle** :
  `setInsertState` acceptait n'importe quelle chaîne (état indécodable persisté
  puis ignoré en silence) ; `setInsertParameter` fabriquait des valeurs pour
  des indices **au-delà des paramètres réels** du greffon. Corrigés :
  `isBase64Text()` (base64 brut + format JUCE) refuse explicitement un état
  invalide ; un indice ≥ `paramNames.size()` (greffon instancié) est refusé
  avec son erreur — aucune valeur fantôme.
- **D-G — pont de commandes incomplet** : `setInsertParameter`, `addInsert`,
  `removeInsert`, `moveInsert` absents de `ENGINE_CHECKED_COMMANDS`
  (`native-bridge.js`) : succès affichés sans accusé vérifiable du moteur.
  Corrigé (+ livrable `alpha-studio.html` reconstruit via `build.py`).
- **D-H — bypass d'insert de bus dans l'UI** : simple toast « commandé par la
  table de mixage », rien n'était transmis. Corrigé (`windows3.js`) : commande
  RÉELLE `setInsertBypass {kind:"bus", busId, insertIndex}` avec accusé
  vérifié ; l'identité stable du bus (`b.id` publié) est portée par chaque
  instance affichée.

### 11.3 Fonctionnement réel après corrections

- **Paramètres** : chaque `setInsertParameter` (piste ou bus) atteint
  l'instance vivante — `AudioProcessorParameter::setValueNotifyingHost` sur
  l'**indice réel** dans l'ordre `getParameters()` (le même ordre que la
  sérialisation), valeur **bornée à [0,1]** (format normalisé VST3), écriture
  seulement si la valeur du processeur en diffère (aucune notification
  inutile, paramètres non modifiés conservés). Le bypass est **indépendant**
  des paramètres (T23 §6). Les réconciliations et publications ultérieures ne
  ramènent jamais une valeur en arrière : `Insert.appliedParams` et la
  référence « déjà appliqué » de `syncInsertsToCore` rendent le cycle
  modèle → processeur → modèle **convergent**.
- **État binaire** : transmis à l'instance (`setStateInformation`)
  **uniquement** s'il diffère du dernier état transmis (`appliedState`) et du
  dernier état **publié** (`publishedState`) — jamais restauré à chaque
  réconciliation, l'instance fonctionnelle n'est **ni détruite ni remplacée**
  (mêmes `nodeID` mesurés, T25/T27). États invalides : base64 indécodable
  **refusé par le modèle** (erreur explicite) ; état décodable mais refusé par
  le greffon : traité proprement (le processeur de test le rejette sans rien
  changer), l'anomalie est publiée (`insertIssues`), le modèle republié porte
  ensuite l'état **réel** du greffon.
- **Structure** : ajout/suppression/déplacement d'inserts et réorganisation
  des bus conservent les **mêmes instances** (nodeID identiques mesurés) ;
  chaque paramètre atteint le greffon du **bon bus** et du **bon emplacement**.
- **Audio** : la chaîne réelle piste → inserts de bus → prise → fader → sortie
  traite le signal avec les valeurs appliquées : rendu hors ligne mesuré dans
  le WAV, RMS ×0,25 après `setInsertParameter(0,25)` (facteur exact du
  processeur de test), second paramètre audible indépendamment (×0,375),
  bypass = signal de référence, sortie de bypass = traitement paramétré (T28).

### 11.4 Tests comportementaux ajoutés (T23 → T28, `tests/engine-behaviour.test.cpp`)

Aucun greffon VST3 commercial n'est installable dans l'environnement de test :
le chemin **réel** de transmission est vérifié avec un processeur de test
déterministe (`alphatest::GainPlugin`, format `alphatest::TestFormat`)
**réellement instancié dans le graphe par le code de production** (findPlugin →
AudioPluginFormatManager → addBusInsert → réconciliation →
`setValueNotifyingHost`/`setStateInformation`). Sortie = entrée × Gain ×
(0,5 + Mix) ; compteurs internes : états appliqués, états rejetés, blocs audio
traités. **T28 n'est pas une comparaison de structures** : le signal rendu est
mesuré échantillon par échantillon dans le fichier WAV.

| Test | Objet | Résultat |
|---|---|---|
| T23 | Paramètre transmis à l'instance réelle, conservé par le modèle, non annulé par réconciliations/publications ; bypass indépendant ; instance non recréée | PASS |
| T24 | Paramètres multiples indépendants (bonne cible, aucune réinitialisation croisée), bornage réel 0..1, indice inexistant refusé | PASS |
| T25 | État binaire appliqué SANS changement d'identité ; jamais restauré inutilement ; nouvelle version réellement appliquée ; états invalide/incompatible traités proprement | PASS |
| T26 | Persistance `.alpha` ET `.alphaproj` : params/bypass/état restaurés sur l'instance recréée, réconciliation conserve | PASS |
| T27 | Structure : ajout/suppression/`moveInsert` + réorganisation des bus — MÊMES instances (nodeID), chaque valeur atteint le bon bus/emplacement | PASS |
| T28 | Traitement audio RÉEL : RMS mesuré ×0,25 / ×0,375 / bypass = référence ; blocs réellement traités comptés | PASS |

### 11.5 Contre-preuve chiffrée (le code corrigé est nécessaire)

Les **mêmes** T23→T28 exécutés sur le code **HEAD non corrigé** (`573f882`,
fichiers moteur restaurés depuis Git, harnais identique) :
**45 ECHEC** — T23 : 9, T24 : 7, T25 : 9, T26 : 8, T27 : 7, T28 : 5
(`BEHAVIOUR_ECHECS=45`). Sur le code corrigé : **0 ECHEC**, T1→T28
(`BEHAVIOUR_OK`). Les échecs HEAD incluent les preuves directes du défaut :
« le PROCESSEUR RÉEL a reçu la valeur 0,25 (avant correction : resté à 1,0) »,
« la publication d'état n'écrase PAS la valeur », « setStateInformation REÇU
par le processeur », ratios RMS de T28 non conformes.

### 11.6 Régressions obligatoires (aucun test supprimé ni affaibli)

- Harnais natif complet **T1 → T28** : 0 ECHEC (`BEHAVIOUR_OK`) — T13–T22
  (insertion/réconciliation par identité, enregistrement pendant modification
  structurelle, inserts de bus) conservés et réexécutés tels quels.
- Noyau C++17 (`tests/alpha-core.test.cpp`) : 12 groupes PASS.
- `node --test tests/*.test.js` : **83/83**. La seule assertion statique
  concernée par le refactor (`point1g` : `sameInserts (t->inserts, wanted)`)
  est **adaptée à la structure renforcée** (identité comparée dans
  `conserverInsertsDeclares`, état appliqué via `applyInsertStateToProcessor`)
  — garantie conservée et étendue, maintenant prouvée comportementalement par
  T23→T28.
- `tests/run.sh` : 5/5 (livrable reconstruit, syntaxe JS, noyau, pont, syntaxe
  JUCE 8.0.4, `git diff --check`).

### 11.7 Fichiers modifiés (commit `b24e117`)

- `Engines/ALPHA-Studio/Source/Engine.h` — `Insert` étendu (appliedState,
  publishedState, appliedParams, enabled) ; `applyInsertStateToProcessor` ;
  `alphaStateFromBase64` ; `conserverInsertsDeclares` ;
  `restoreMissing{Track,Bus}Inserts` ; `manquants` ; `applyDeclared*Insert` ;
  réconciliations piste/bus ; `syncInsertsToCore` (référence « déjà appliqué »
  + garde-fou asynchrone) ; `insertStateOf` (enabled réel) ;
  `buildStateFromEngine` (état vivant des inserts de bus) ;
  `needsStructural` (setInsertState structurel) ; `insertIssues` publié.
- `Engines/ALPHA-Studio/Source/AlphaProjectCore.h` — `isBase64Text` /
  `isBase64Body` ; `setInsertParameter` borné aux paramètres réels ;
  `setInsertState` validé.
- `UI/AlphaStudio/native-bridge.js` — `ENGINE_CHECKED_COMMANDS` +=
  setInsertParameter, addInsert, removeInsert, moveInsert.
- `UI/AlphaStudio/src/windows3.js` — bypass réel des inserts de bus
  (busId porté par l'instance) ; `UI/AlphaStudio/alpha-studio.html`
  reconstruit (`build.py`, 1 254 485 o).
- `tests/engine-behaviour.test.cpp` — T23→T28 + processeur/format de test
  déterministes (+662 lignes).
- `tests/point1-native.test.js` — assertion statique adaptée/renforcée.

### 11.8 Limitations restantes (honnêtes)

- La vérification avec des greffons **VST3 commerciaux** reste à faire sur
  Windows (aucun module VST3 installable dans la sandbox) ; le chemin de
  transmission testé est exactement celui de production (mêmes fonctions
  moteur, mêmes commandes), seuls le format et le processeur diffèrent.
- Un état binaire **refusé par un greffon réel** (taille/contenu incompatible)
  ne peut pas être détecté comme tel par le moteur (l'API VST3 ne renvoie pas
  d'échec) : le greffon reste fonctionnel avec son état vivant, et la
  publication suivante remet le modèle sur l'état réel (comportement vérifié
  avec le processeur de test, qui signale ses rejets).
- Les valeurs de paramètres sont transmises en **normalisé 0..1** (format
  VST3) ; les greffons exposant des paramètres non normalisables suivent leur
  propre conversion interne.
- FX mono/surround : **non implémentées** (déclaration inchangée).
- La compensation de latence des inserts (D9) reste non implémentée.

### 11.9 Version finale, commits et CI

- **Version 0.5.2 conservée** (même livraison corrective).
- **Commit de code** : `b24e117` — CI push : run **`46197404765`**
  (Windows JUCE/WebView2 build) → **success** (les deux jobs : « Tests
  internes C++17, J1 et pont J2-J6 » et « Compilation Windows / WebView2 »,
  dont MSVC Release, installateur Inno Setup 0.5.2, **test silencieux
  installation/désinstallation : success**) et run **`46197404766`**
  (J1 Web Audio regression) → **success**.
- **Commit de documentation** : `41adb6c` — CI `workflow_dispatch`
  **`46197635853`** sur cette tête → **success** (mêmes jobs verts),
  artefacts **`ALPHAStudio-Setup-0.5.2-x64`** (**9 284 749 octets**,
  installateur contenant les corrections) et **`ALPHA-Studio-Windows`**
  (**12 210 864 octets**). Le présent complément de résultats fait l'objet du
  commit suivant (documentation seule, hors filtres de chemins de la CI).
- Résultats détaillés : `TEST_REPORT.md` §3.10.

Le **POINT 2 n'a pas été commencé** ; ce rapport attend la **vérification
indépendante** avant tout passage au POINT 2.
