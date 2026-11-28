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
