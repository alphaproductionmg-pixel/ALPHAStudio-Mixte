# CHANGELOG — ALPHA Studio Mixte

Ce journal suit la gestion des versions du dépôt `ALPHAStudio-Mixte`.
Règle : chaque livraison fait évoluer le numéro de version dans les fichiers
de configuration (`CMakeLists.txt`, `installer/ALPHAStudio.iss`,
`Engines/ALPHA-Studio/Source/Engine.h`, `Source/Main.cpp`, livrable
`UI/AlphaStudio/alpha-studio.html`) et reçoit une note complète ici.
Les notes des versions précédentes sont conservées.

Statuts utilisés : **validé** (test réel exécuté et vert), **partiel**
(implémenté, tests automatiques verts, mais validation matérielle/médias
incomplète), **en attente de test Windows** (nécessite l'installateur sur
une machine Windows réelle avec médias et plugins VST3).

---

## 0.5.2 — 28 novembre 2026 (POINT 1 : architecture réelle des pistes et canaux)

Phase de correction POINT 1 (commits `ed7d378`, `9f7ba7f` et docs) : les six
anomalies vérifiées dans le code sont corrigées **de bout en bout**
(modèle C++ → moteur JUCE → pont natif → UI), sans simulation.
Tout le travail POINT 1 (intégral + corrections complémentaires + vérification
indépendante ci-dessous) est livré sous la version **0.5.2** : les
déclarations de version des sources, du livrable, de l'installateur et de la
CI sont synchronisées (voir « Synchronisation de version » plus bas).

### POINT 1 — mission corrective finale : synchronisation RÉELLE des paramètres et de l'état binaire des inserts VST3 des bus (commit `b24e117`)

Reprise du défaut signalé après la livraison `4081b64` : les **paramètres et
l'état binaire des inserts de bus n'atteignaient jamais l'instance VST3
vivante**. `reconcileBusInsertsWithCore()` (et `reconcileInsertsWithCore()`
pour les pistes) jugeait les inserts « identiques » via `sameInserts()` —
comparaison d'**identité seule** du greffon — puis n'appliquait **que le
bypass** ; `syncInsertsToCore()` écrasait ensuite la demande du modèle par les
valeurs du processeur (perte en silence). Détail complet, causes exactes,
contre-preuves et résultats : `POINT1-INTEGRAL.md` §11 et `TEST_REPORT.md`
§3.10. Version **0.5.2 conservée** (même livraison corrective).

- **Moteur (`Engine.h`)** — `Insert` porte l'état réellement appliqué
  (`appliedState`, `publishedState`, `appliedParams`, `enabled`) ;
  `applyInsertStateToProcessor()` applique à l'instance **vivante** : bypass
  réel (`bypassed || !enabled`), état binaire transmis **seulement s'il a
  changé** (jamais restauré à chaque réconciliation, instance jamais détruite
  ni remplacée), paramètres appliqués **par indice réel**
  (`setValueNotifyingHost`, valeur bornée 0..1, écriture seulement si
  différente) ; un état appliqué **porte** les paramètres (modèle repeuplé
  depuis le greffon vivant, plus d'écrasement par des `params[]` périmés).
- **Moteur — défaut lié majeur** : le moteur publiait ses états en base64
  **brut** mais les décodait avec `MemoryBlock::fromBase64Encoding` (format
  JUCE « taille.base64 ») : **il ne pouvait pas relire ses propres états**.
  `alphaStateFromBase64()` décode les **deux formats** avec flush réel du
  bloc. Anomalies publiées à l'interface (`insertIssues` dans `stateJson`) :
  état invalide ignoré, indice hors des paramètres réels, greffon déclaré
  introuvable.
- **Moteur — conservation des instances** : `conserverInsertsDeclares()` —
  les instances dont l'identité est toujours déclarée sont **conservées et
  remises dans l'ordre du modèle** ; seuls les greffons **manquants** sont
  instanciés (`restoreMissing{Track,Bus}Inserts`) : un simple `moveInsert` de
  bus ne détruit plus les greffons fonctionnels.
- **Moteur — persistance** : l'état **vivant** des inserts de bus (params
  réels, bypass, état binaire) est restitué au modèle par
  `buildStateFromEngine()` (sauvegardes `.alpha` via `<STATE>` et
  `.alphaproj`) et par `syncInsertsToCore()`, avec garde-fou d'instanciation
  asynchrone partielle ; `insertStateOf()` publie l'état « actif » réel ;
  `setInsertState` reclassé **structurel** (`needsStructural`).
- **Modèle (`AlphaProjectCore.h`)** — `setInsertParameter` : indice **refusé**
  au-delà des paramètres réels du greffon (`paramNames`) — plus aucune valeur
  fantôme ; `setInsertState` : état base64 **validé** (`isBase64Text`, brut et
  format JUCE) — état indécodable refusé explicitement.
- **Pont et UI** — `native-bridge.js` : `setInsertParameter`, `addInsert`,
  `removeInsert`, `moveInsert` ajoutés à `ENGINE_CHECKED_COMMANDS` (accusé
  vérifié du moteur) ; `windows3.js` : le bypass d'un insert de **bus** est
  une commande RÉELLE (`kind:"bus"` + `busId` + `insertIndex`) — plus un
  simple toast ; livrable `alpha-studio.html` reconstruit (1 254 485 o).
- **Tests** — T23→T28 (`tests/engine-behaviour.test.cpp`) avec un processeur
  de test déterministe (`alphatest::GainPlugin`, sortie = entrée × Gain ×
  (0,5 + Mix)) **réellement instancié dans le graphe par le chemin de
  production** : T23 paramètre transmis/conservé/non annulé, bypass
  indépendant ; T24 paramètres indépendants, bornage, indice fantôme refusé ;
  T25 état binaire appliqué sans changement d'identité, jamais restauré
  inutilement, états invalide/incompatible propres ; T26 persistance
  `.alpha`/`.alphaproj` ; T27 structure (mêmes `nodeID` après
  ajout/déplacement/suppression/réorganisation de bus, bonne cible par
  bus/emplacement) ; **T28 audio RÉEL mesuré dans le WAV** (RMS ×0,25 après
  `setInsertParameter`, ×0,375 pour le second paramètre, bypass = référence).
  **Contre-preuve** : les mêmes T23→T28 sur le code HEAD `573f882` produisent
  **45 ECHEC** ; après corrections, T1→T28 = **0 ECHEC** (`BEHAVIOUR_OK`),
  noyau 12 groupes PASS, `node --test` **83/83**, `tests/run.sh` 5/5,
  `git diff --check` propre. Aucun test supprimé ni affaibli (l'unique
  assertion statique concernée, `point1g`, est adaptée à la structure
  renforcée et étendue).
- **Limites honnêtes** — aucun VST3 commercial dans l'environnement de test
  (le chemin réel de transmission est vérifié avec le processeur de test, les
  mêmes fonctions moteur) ; un état refusé par un greffon réel n'est pas
  détectable comme tel par l'API VST3 (le modèle se resynchronise sur l'état
  vivant) ; FX mono/surround et compensation de latence des inserts (D9)
  toujours **non implémentées**.

### POINT 1 — mission corrective finale : insertion et réconciliation PAR IDENTITÉ (commit `4081b64`)

Reprise du défaut signalé par la vérification indépendante : l'**insertion d'une
piste ou d'un bus en début ou au milieu** d'une liste réordonnée ne conservait
pas l'identité des objets moteur. Inspection étendue à **toute** dépendance
positionnelle restante du périmètre POINT 1 (pistes, bus, routages, inserts,
voies d'enregistrement, synchronisations). Détail complet, causes exactes,
contre-preuves et résultats : `POINT1-INTEGRAL.md` §10 et `TEST_REPORT.md` §3.9.

- **Moteur (`Engine.h`) — réconciliation par identité avec identité définitive
  dès la création.** `reconcileTracksWithCore()` et `reconcileBusesWithCore()`
  créaient l'objet neuf **en fin de liste** avec un identifiant provisoire
  `pending_<id>` que la remise en ordre (qui cherchait l'identifiant
  **définitif**) ne retrouvait **jamais** ; le filet
  `while (size() > core.size()) remove*(back())` pouvait alors détruire un canal
  légitime, et `applyCoreState()` ré-étiquetait **par indice** : nœuds
  `srcId`/`tapId`/`faderId`, départs, inserts, taps pré-fader, routages et voies
  de prise se retrouvaient **décalés d'un canal**. Désormais : un seul passage
  dans l'ordre du modèle, chaque entrée **consomme** l'objet qui porte son
  identifiant (une seule fois — un id dupliqué ne réaffecte jamais un canal
  existant), sinon un objet neuf reçoit **immédiatement** l'identifiant
  définitif ; seuls les objets **non consommés** sont détruits (avec leurs nœuds
  et leurs voies de prise) ; la remise en ordre **déplace les `unique_ptr`** —
  aucun nœud n'est recréé, transféré ni détruit inutilement.
- **Moteur — identités provisoires non ambiguës.** `createTrack()` posait
  `native_<n>` (même préfixe que le générateur du modèle) et `createBus()` un
  `bus_<n>` pouvant entrer en collision avec les identifiants de bus du projet :
  un objet du moteur pouvait provisoirement porter l'identité d'un canal du
  projet et être résolu comme destination de routage à sa place. Remplacés par
  `provisionalTrackId()` / `provisionalBusId()` (`engine_track_N`,
  `engine_bus_N`), unicité vérifiée côté **moteur et modèle**.
- **Moteur — `applyCoreState()` sans aucune écriture positionnelle.** Chaque
  objet du moteur est apparié à l'entrée du modèle qui porte **son identifiant**
  (pistes **et** bus), chaque entrée n'étant consommée qu'une fois ; un
  identifiant de modèle vide n'écrase plus l'identité d'un objet du moteur ; un
  objet non apparié ne reçoit aucun état.
- **Moteur — destination de piste résolue par identité avant le libellé.**
  `resolveTrackOutput()` comparait le libellé `outputDevice` aux **noms** des bus
  et retournait **avant** la résolution par `busId` : un bus renommé, homonyme ou
  réorganisé recâblait la piste sur **un autre bus** (audio sommé dans la
  mauvaise destination, sortie physique erronée). `busId` passe en premier ; le
  nom puis l'indice ne servent plus que de repli pour les anciens projets.
- **Moteur — inserts de bus conservés.** `syncInsertsToCore()` **effaçait par
  indice** les inserts de bus du modèle à chaque synchronisation, donc à chaque
  publication d'état vers l'interface (`stateJson()`), à chaque opération
  d'insert sur une **piste** et à la fin de l'analyse des greffons ; le modèle
  étant la seule source des inserts de bus, la réconciliation suivante retirait
  du graphe les greffons ainsi effacés. L'état réel des greffons de bus est
  désormais recopié **par identité** (`busId`), une déclaration en cours
  d'instanciation étant conservée.
- **Moteur — commandes d'insert de bus réellement acheminées.** `addInsert`,
  `removeInsert`, `moveInsert`, `setInsertBypass`, `setInsertParameter` et
  `setInsertState` portant sur un bus (`"kind":"bus"`) étaient détournés vers le
  chemin des inserts de **piste** (indice `index`, défaut `selectedTrack`) : le
  bus restait inchangé et, sur une machine où le greffon est analysé, le greffon
  aurait été ajouté à la piste. Ils passent maintenant par le modèle, qui les
  instancie dans le graphe **par identité de bus**.
- **Moteur — inserts pré-analysés appariés par identité.** Au chargement d'un
  `.alpha` ancien, `buildStateFromEngine()` les lisait **par position** dans la
  liste du moteur ; ils sont appariés par identité de piste, chaque entrée
  consommée une fois (durcissement : aucun comportement observable différent dans
  le chemin actuel, couvert par non-régression T16).
- **Modèle (`AlphaProjectCore.h`) — cible d'insert de bus par identité stable.**
  `insertBusIndex()` : `busId`/`id` accepté comme dans `setBus`, `setBusRouting`
  et `removeBus`, `busIndex` conservé en compatibilité, **busId inconnu refusé
  explicitement** (jamais replié sur un autre bus).
- **Modèle — libellé de destination cohérent.** `setTrack {field:"bus"}` laissait
  un libellé périmé (« Bus A ») sur une piste sommée dans un autre bus :
  affichage faux **et** repli par nom du moteur sur le mauvais bus. Le libellé
  suit désormais le bus réellement affecté (un canal sommé dans un Groupe/FX
  conserve le nom du Groupe).
- **Tests comportementaux (`tests/engine-behaviour.test.cpp`) — T17 → T22, 221
  vérifications réelles** sur les identifiants de nœuds du graphe, les connexions
  réelles, l'état publié et les fichiers de prise écrits : insertion d'une piste
  **en première position** (T17), insertion **au milieu** + réorganisation
  simultanée (T18), insertion et réorganisation des **bus** avec routages mesurés
  sur les connexions du graphe (T19), suppressions + insertions + réorganisation
  **combinées** (T20), **enregistrement réel** pendant une modification
  structurelle (T21), **inserts de bus** : commandes réelles, identité et
  conservation (T22). Les libellés de fin de test sont désormais honnêtes
  (`rapport()` : `PASS` seulement si aucune vérification du test n'a échoué).
  **Contre-preuve** : avec `Engine.h`/`AlphaProjectCore.h` du commit `0c19f29`,
  ces tests échouent — **44 ECHEC** (T17 4, T18 3, T19 10, T20 1, T21 6, T22 20) ;
  avec les seules réconciliations corrigées, T19 échoue encore **5 fois**
  (routage par nom) ; avec le routage corrigé mais `syncInsertsToCore()`
  inchangé, T22 échoue **20 fois**. Après corrections : **T1 → T22 PASS**.
- **Non-régression** : aucun test existant supprimé, contourné, désactivé ni
  affaibli ; noyau C++ **12 groupes PASS**, JS **83/83**, `tests/run.sh` **5/5**,
  `git diff --check` propre. **Version 0.5.2 conservée** (corrections de défauts
  à l'intérieur de la même livraison, aucune nouvelle fonctionnalité visible ni
  rupture de format).

### POINT 1 — vérification indépendante : identité stable de bout en bout, version 0.5.2

Reprise des défauts structurels constatés par la vérification indépendante du
POINT 1, puis inspection complémentaire de tout le périmètre (pistes, canaux,
dossiers, bus, départs, instantanés, persistance). Détail complet :
`POINT1-INTEGRAL.md` §9.

- **Modèle (`AlphaProjectCore.h`) — `replaceState()` n'utilise plus les
  indices.** La fusion d'un document d'interface apparie désormais chaque piste
  par **identifiant stable** (`id`), jamais par position : un tableau
  réordonné, incomplet, partiel ou contenant une piste nouvelle ne peut plus
  verser les propriétés d'une piste sur une autre. Les références structurelles
  **déclarées** (`parent`, `outputTrackId`, `busId`, `sends`) sont reprises
  telles quelles — une clé présente mais vide reste une modification
  volontaire, une clé absente conserve la valeur du projet — puis validées sur
  l'état **fusionné complet** (et non sur le document seul, dont la
  normalisation effaçait à tort appartenance, destination et départs). Les
  pistes que le document ne liste pas sont **conservées** dans leur ordre
  relatif avec une note publiée dans `structureNotes` (la suppression passe par
  `removeTrack`). Les anciens documents sans **aucun** identifiant retombent sur
  l'appariement positionnel historique, sans note parasite ; une piste nouvelle
  sans id reçoit un identifiant unique et n'hérite d'aucune propriété.
- **Modèle — fusion des bus par identité.** Même règle pour les bus :
  appariement par `id` (sinon par nom pour un document antérieur à l'identité
  stable), champs conservés selon les clés réellement déclarées par l'entrée
  **appariée** (plus de lecture par indice, qui pouvait croiser deux bus), et
  bus du projet non listés **conservés** avec note. La réorganisation des bus
  est réelle : l'ordre du document est appliqué, les identifiants et les
  références des pistes/départs suivent par id.
- **Moteur (`Engine.h`) — synchronisation modèle ↔ moteur par identité.**
  `applyCoreState()` suivait le modèle **au nombre** d'éléments (destruction des
  objets excédants en fin de liste, puis ré-étiquetage **par indice**) : après
  la suppression ou le déplacement d'un canal au milieu, l'état propre à chaque
  objet du moteur — instances de greffons, nœuds de prise pré-fader, voies
  d'enregistrement armées — restait attaché à un **autre** canal. Remplacé par
  `reconcileTracksWithCore()` / `reconcileBusesWithCore()` : les objets dont
  l'identifiant a disparu sont retirés, ceux du modèle remis dans l'ordre réel,
  seuls les identifiants nouveaux créent un objet. Les derniers appariements
  positionnels (`syncCoreFromEngine`, `syncInsertsToCore`, `syncClipsFromCore`,
  `reconcileInsertsWithCore`, `reconcileBusInsertsWithCore`, sélection des
  pistes armées) sont passés par identité (`coreTrackIndexOf` /
  `coreBusIndexOf`) ; la réconciliation des inserts compare aussi **l'identité
  du greffon** (`sameInserts`), plus seulement le nombre.
- **Moteur — suppression d'une piste pendant une prise.** `removeTrack()`
  détache les voies d'enregistrement du canal supprimé
  (`detachRecordingLanesOf`) : plus de pointeur vers un objet libéré lu par
  `rebuildConnections()` / `recordingLaneTrackId()`, la prise déjà écrite est
  conservée sur disque et les canaux survivants gardent **leur** fichier.
- **Persistance `.alpha` complète.** Le format XML n'écrivait qu'une partie du
  canal : notes MIDI, automation, état FX/EQ/dynamique, **instantanés de
  mixage**, disposition (hauteur/visibilité), verrouillage, gel, transposition,
  périphérique d'entrée et quick controls étaient perdus, `loadProject()`
  reconstruisant le modèle depuis le moteur. L'état **intégral** du modèle
  (même sérialisation que le `.alphaproj`) est désormais embarqué dans
  l'élément `<STATE>` du `.alpha` et restauré en priorité au chargement ; les
  attributs XML restent écrits et un `.alpha` antérieur (sans `<STATE>`) se
  charge toujours par le chemin historique — un ancien projet ré-enregistré est
  migré en `.alpha` complet.
- **Pont natif (`native-bridge.js`)** — publication et commit appareillés par
  identité (déjà corrigés dans cette phase) : `buildProjectState` n'envoie plus
  de canal fantôme, `nativeIndex` vaut `-1` pour un identifiant inconnu (plus de
  conversion chiffre→indice), la signature de publication inclut `id` et
  `height`, et la sélection de l'interface n'est plus écrasée à chaque
  publication.
- **Synchronisation de version 0.5.2** — `CMakeLists.txt` (`project VERSION`,
  `VERSION`/`SOVERSION` de la cible), `installer/ALPHAStudio.iss`
  (`MyAppVersion`, `MyAppExeName`, sortie `ALPHAStudio-Setup-0.5.2-x64`),
  `.github/workflows/windows-build.yml` (nom d'artefact et d'installateur),
  `Engines/ALPHA-Studio/Source/Engine.h` (`alphaStudioVersion`),
  `Source/Main.cpp` (métadonnées affichées), `UI/AlphaStudio/src/app.js`,
  `src/body.html`, `src/layout.js` et le livrable régénéré
  `UI/AlphaStudio/alpha-studio.html`, `UI/AlphaStudio/native-bridge.js`
  (`appVersion` / `data-alpha-version`), `Integration/README.md`,
  `THIRD_PARTY_NOTICES.md`, `ARCHITECTURE.md`, `FEATURE_STATUS.md`,
  `ISSUE_TRACKER.md` et les assertions de version des tests
  (`tests/repair-0.5.test.js`, `tests/j2-j6-native.test.js`). Les mentions
  `0.5.1` **historiques** (livraisons précédentes, runs CI passés) sont
  conservées telles quelles.

### Tests de la vérification indépendante POINT 1 (tous exécutés)

- **Modèle C++ (`tests/alpha-core.test.cpp`) : 12 groupes PASS**, dont le
  groupe `testPoint1ComplementaryArchitecture` étendu de **12.12** (huit
  scénarios `replaceState` : réorganisation multi-pistes, document partiel sans
  `parent`/`outputTrackId`/`busId`, clé présente mais vide, piste absente du
  document, nouvelle piste sans id, ancien document sans **aucun** id,
  référence disparue, bus sans id) et de **12.13** (bus : réorganisation,
  document partiel avec bus conservés, ancien document sans id apparié par nom,
  clé déclarée vs absente, bus réellement nouveau).
- **Moteur réel (`tests/engine-behaviour.test.cpp`) : `BEHAVIOUR_OK`**, avec
  trois nouveaux harnais comportementaux — **T13** `testReplaceStateIdentity`
  (commit réordonné/partiel/incomplet, nouvelle piste sans id, référence
  disparue, recâblage **mesuré dans le graphe**, `pump()` audio réel),
  **T14** `testEngineIdentitySync` (suppression d'une piste **et** d'un bus au
  milieu, déplacement, réorganisation des bus depuis l'interface : chaque canal
  garde **ses propres nœuds** `srcId/tapId/faderId`, prises d'enregistrement
  réelles écrites puis voie du canal supprimé détachée), **T15**
  `testEngineModelDivergence` (listes moteur/modèle volontairement divergentes,
  resynchronisation et `.alpha` : les valeurs non portées par le moteur restent
  sur leur canal) et **T16** `testAlphaPersistence` (aller/retour `.alpha`
  complet : notes MIDI, automation, FX, disposition, verrou/gel, quick control,
  départs, dossiers, bus, **instantané rappelé après rechargement**, plus la
  compatibilité ascendante d'un `.alpha` sans état embarqué et sa migration).
- **Contre-preuves réellement exécutées** (le code corrigé est nécessaire) :
  avec `AlphaProjectCore.h` de `HEAD`, T13 échoue **15 fois** puis provoque une
  **faute de segmentation** (exit 139) ; avec `Engine.h` de `HEAD`, les trois
  nouveaux harnais échouent **33 fois** (T14 : 11, T15 : 11, T16 : 11, exit 1) ;
  sans le seul élément `<STATE>` du `.alpha` (le reste du code corrigé), T15/T16
  échouent **16 fois** ; avec la fusion des bus antérieure, le scénario
  « document partiel » de 12.13 **avorte** (`Assertion … buses.size () == 4
  failed`, exit 134) ; avec `native-bridge.js` de `HEAD`, les tests d'interface
  `p1cx11`/`p1cx12` échouent (`AssertionError`).
- **Interface/pont (JS) : 83 tests PASS** (10 fichiers) — dont
  `tests/point1-complementary-ui.test.js` (12 tests, `p1cx11` et `p1cx12`
  ajoutés pour l'appariement par identité du pont) ; livrable régénéré
  (`python3 UI/AlphaStudio/build.py`) : **1 253 084 octets**.
- `JUCE_MODULES_DIR=/tmp/JUCE bash tests/run.sh` : **5/5 étapes vertes**.
- **Aucun test existant supprimé, contourné ni assoupli.** Le test statique
  `point1g` vérifiait la forme **positionnelle** de l'appariement
  moteur/modèle (`if (ti < core.state.tracks.size()) ts = …`) et la création des
  bus « au nombre » : ses assertions ont été **renforcées** vers la forme
  corrigée (appariement par `coreTrackIndexOf`, `reconcileTracksWithCore` /
  `reconcileBusesWithCore`, `detachRecordingLanesOf`, `sameInserts`, élément
  `<STATE>` du `.alpha`) et l'absence des formes anciennes est désormais
  vérifiée.
- **Non testé** (inchangé, limites honnêtes) : carte audio et MIDI physiques
  (W-1/W-3), `.alpha` avec médias et VST3 réels (C3), installateur sur machine
  utilisateur (W-2), vidéo (V-1), audit visuel navigateur (N-2), interface
  dans WebView2 réel avec le moteur natif en ligne (N-5).

### POINT 1 intégral (A–T) — finalisation complète, commits `f3f6bb2`, `94fbfc2`, `5a425f0`

Revue intégrale du mandat POINT 1 : chaque couche a été reprise jusqu'à
supprimer les défauts restants vérifiés dans le code, avec tests réels.

- **Modèle (`AlphaProjectCore.h`, commit `f3f6bb2`)** — références par **ID
  stable** partout : `TrackState.outputTrackId` (destination Groupe/FX),
  `parent` (appartenance dossier), `SendState.targetId` (cible de départ) ;
  les indices ne sont plus que des caches recalculés. `setTrackRouting` /
  `setSend` **validés** (existence, type sommable, boucles détectées et
  refusées, auto-routage interdit). **12 types de canaux réels**
  (`isValidChannelType`) avec voies non audio neutralisées (pas d'armement,
  pas de départs) ; migration des anciens projets (`targetTrack` →
  `targetId`, routage par nom → id). Nouveaux utilitaires :
  `makeTrackId`, `trackIndexById`, `trackById`, `outputChainCycles`,
  `remapTrackReferences`. `tests/alpha-core.test.cpp` : 11 groupes PASS
  (dont le groupe « point 1 intégral » étendu : IDs stables, validation du
  routage, 12 types, migration).
- **Moteur (`Engine.h`, commit `94fbfc2`)** —
  - §E **répartiteur MIDI temps réel** : plus de `sendMessageNow` ni de
    pointeur `MidiOutput` brut dans le callback audio ; `AlphaMidiDispatch`
    (FIFO sans verrou, thread de pompage dédié, notes horodatées) remplace
    l'envoi direct ; compteurs `midiDispatchSent`/`midiDispatchDropped`
    publiés.
  - §M **publication RT sûre** : plus aucun bloc audio abandonné sur
    `try-lock` ; instantané publié par révision (`dataRevision`,
    `publishData`).
  - §B rendu différencié étendu : **mode 4 = voies non audio** (marker,
    tempo, vidéo, arrange, règle, automation, dossier) réellement muettes.
  - §F/N/K **prises pré-fader réelles** (nœud tap dédié avant le fader,
    piste ET bus), routage résolu **par ID** (`findTrackIndexById`), boucles
    de sortie refusées, **connexions du graphe vérifiées** et problèmes
    publiés dans `routingIssues`.
  - §J **enregistrement multi-pistes indépendant** : une voie
    (`RecLane`) par piste armée, fichier et octets distincts, clips créés au
    stop (vérifié : 2 pistes → 2 voies, 307 200 octets/piste, 1 clip/piste).
  - §E1 **bus d'E/S du graphe alignés sur le périphérique actif**
    (`ensureGraphIOChannels`, `discreteChannels`) : corrige le refus réel
    des connexions master → sortie quand le graphe démarrait à 0 in/0 out.
  - §D `stateJson` enrichi (`routingIssues`, `recordingLanes`, compteurs
    MIDI) ; destructeur et `syncCoreFromEngine` revus.
  - **Harnais comportemental mesuré** `tests/engine-behaviour.test.cpp`
    (T1–T11) : `BEHAVIOUR_OK` — inclut la preuve audio (panoramique :
    L > 0,6 et R < −0,6 avec L+R ≈ 0) et le multi-enregistrement.
  - `statisticsJson` désormais sous verrou `source->lock` (accès concurrent
    aux clips supprimé) ; format `.alpha` enrichi des références stables
    (`outTrackId`, `parent`, `tgtId` des départs).
- **UI / pont natif (commit `5a425f0`)** —
  - Liste de pistes **1:1 avec l'instantané moteur** : plus aucune exclusion
    de `kind` (pont, `windows.js`, `app.js`) — les voies folder/marker/tempo
    sont affichées et sélectionnables comme les autres.
  - **12 types ajoutables et convertibles** : `addTrack` transmet le type
    réel (marker/tempo/vidéo/arrange/règle/automation/dossier ne sont plus
    dégradés en audio/group), noms français par type ; le menu « Type de
    canal » propose les 12 types.
  - **Défaut §P corrigé** : le pont envoyait `channelType` alors que le
    modèle ne lisait que `type` → la conversion était ignorée en silence
    avec succès simulé. Désormais double clé (UI envoie `type` ET
    `channelType`, modèle accepte les deux, `type` prioritaire).
  - **Routage par ID stable jusqu'à l'UI** : menu Destination (Groupes ET
    FX) envoie `outputTrackId` + `outputDevice` ; `normaliseTrack` conserve
    `outputTrackId`/`parent`/`targetId`.
  - `routingIssues` du moteur affichés en toast (signature anti-répétition) ;
    `recordingLanes` copié dans l'état UI.
  - Tests statiques mis à jour : `sendMessageNow`/`MidiOutput*` interdits
    dans `TrackSource`, `AlphaMidiDispatch`/`dataRevision` vérifiés.

### Tests POINT 1 intégral (tous exécutés)

- Modèle C++ : **11 groupes PASS** (`alpha-core.test.cpp`, `-Wall -Wextra`).
- Moteur comportemental : **BEHAVIOUR_OK** (T1–T11, harnais JUCE 8.0.4 réel).
- JS : **71 tests PASS** (`node --test`, 9 fichiers).
- `JUCE_MODULES_DIR=/tmp/JUCE bash tests/run.sh` : **5/5 étapes vertes**.
- Livrable régénéré : `alpha-studio.html` = **1 224 696 octets**.
- **Non testé** : rendu sur carte audio matérielle (W-1/W-3), chargement
  `.alpha` avec médias + VST3 réels (C3), installateur sur machine
  utilisateur (W-2), vidéo (V-1, verrouillée), audit visuel Chromium (N-2).
  Voir `POINT1-INTEGRAL.md` (rapport final T).

### POINT 1 — corrections complémentaires (architecture des pistes et canaux, hors MIDI), commit `dfda979` + UI/pont/docs

Reprise complète du périmètre « architecture des pistes et des canaux » :
dix défauts réels constatés dans le code, corrigés de bout en bout
(modèle → moteur → pont → interface → livrable), protégés par validation et
couverts par des tests réellement exécutés. Détail complet :
`POINT1-INTEGRAL.md` §7.

- **Modèle (`AlphaProjectCore.h`)** —
  - **Hiérarchie de dossiers validée AVANT chaque modification**
    (`canParent`) : dossier existant et réellement de type `folder`, jamais
    la piste elle-même, jamais un descendant (cycles **direct A→B→A** et
    **indirect A→B→C→A**), jamais une voie de timeline. Un refus renvoie son
    erreur explicite et ne modifie **rien** (ni état, ni historique).
    Parcours des parents **borné** par le nombre de pistes : aucune boucle
    infinie possible, même sur un document déjà corrompu.
  - **Réparation au chargement** (`repairParentHierarchy`) : un ancien projet
    cyclique est réparé en coupant **un seul lien** par boucle (profondeur
    maximale conservée, aucune piste supprimée ni déplacée) et chaque
    réparation est **publiée** (`structureNotes` → `structureIssues`) ;
    `load()` ne perd plus ces notes (elles étaient effacées par `resetTo`).
  - **Identité stable des bus** : `BusState.id` (`makeBusId`, unique),
    `TrackState.busId`, `SendState.busId`, affectation uniquement par
    `assignTrackBus`/`assignSendBus` (indice **et** identité ensemble),
    `busIndexById`, migration des anciens projets (bus sans `id`, départs
    sans `busId`). Supprimer ou réordonner un bus ne déplace plus
    silencieusement des pistes vers un autre bus.
  - **Nouvelles commandes réelles** : `moveTrack` (position **et** dossier,
    sous-arbre déplacé niveau par niveau — un dossier reste au-dessus de ses
    enfants —, sélection suivie par identifiant), `addBus` (nom unique non
    vide, type Groupe/FX obligatoire, plafond 64), `removeBus` (au moins un
    bus conservé, **toutes** les références réaffectées et réparation
    signalée). `setBus`, `setBusRouting`, `setTrackRouting`, `addSend` et
    `setSend` acceptent l'identité stable (`id`/`busId`) et **refusent** un
    identifiant inconnu.
  - **Suppressions propres** : `removeTrack` réaffecte les enfants d'un
    dossier supprimé au dossier du dessus et nettoie destinations et
    départs ; `dropReferencesTo` **conserve** les départs (niveau,
    pré/post-fader, activation, bus) en vidant seulement la cible, et vide
    `outputTrackId` (retombée sur le bus) : aucune configuration utilisateur
    n'est détruite. Identifiants de piste présents et uniques après
    chargement (doublons régénérés).
  - **Conversions de type structurelles** : dossier→piste remonte les
    enfants, une voie de timeline perd toute appartenance, un canal non
    Groupe/FX ne peut plus être destination ; `addTrack` refuse un type
    inconnu (plus de piste fantôme).
  - **Instantanés à identité complète** (id, type, dossier, destination,
    bus, mono, phase) rappelés **par ID stable** ; `replaceState` fusionne
    `parent`, `outputTrackId` et `busId` par présence de clé (un commit de
    fader ne vide plus la structure).
- **Moteur (`Engine.h`)** — `Track.busId` et `Bus.busId`, `createBus` à
  identifiant unique, `findBusIndexById`, résolutions **stables**
  (`resolveTrackOutput`, `resolveSendTarget`), `applyCoreState` recopie les
  identités de bus, `syncCoreFromEngine` **restitue les bus au modèle**, et
  le format `.alpha` persiste réellement les bus (éléments `BUS`/`SEND` +
  attribut `busId`) : sauvegarde → rechargement restaure bus, hiérarchie et
  routage.
- **Pont natif (`native-bridge.js`)** — `applyState` publie la hiérarchie
  réelle (`parent`, `parentId`, `kids` dans l'ordre du projet, `open`
  conservé par identifiant, `busId`/`busIndex`, hauteurs par type) ; la
  signature d'état inclut type, appartenance, destination, bus et départs
  (un changement structurel confirmé rafraîchit **réellement** l'affichage) ;
  `structureIssues` publié sur l'état UI, affiché avec `routingIssues` et
  exclu des données de projet renvoyées ; `busId` conservé à l'aller-retour
  **uniquement s'il existe** (aucun champ vide inventé) ; nouvelles commandes
  vérifiées `nativeMoveTrack`/`nativeAddBus`/`nativeRemoveBus` et
  `moveTrack`/`addBus`/`removeBus` ajoutés aux commandes à confirmation.
- **Interface (`src/app.js`)** — une référence de dossier invalide ne masque
  plus **définitivement** une piste (`visibleTracks`) ; nouvelles actions
  câblées au moteur : `trackToFolder` (rangement / sortie vers la racine),
  `moveTrackBy`/`moveTrackUp`/`moveTrackDown` (déplacement réel avec
  sous-arbre) ; menus de piste et de dossier « Ranger dans un dossier »,
  « Monter/Descendre » ; **duplication et suppression passent par le moteur**
  (`duplicateTrack`/`removeTrack` vérifiés) au lieu de modifications locales
  annoncées comme accomplies.
- **Fenêtres (`src/windows.js`)** — bus visés par **identité stable**
  (destination du canal, `setBus`, `setBusRouting`) au lieu du nom ou de
  l'indice ; départs transmis avec `targetId`/`busId` et libellés résolus par
  identité ; **création et suppression de bus réelles** dans « Connexions VST »
  (les annonces « non implémenté » et « les bus sont fixes » ont disparu) ;
  « Vérifier le routage » devient un **contrôle de structure** (bus
  inexistant, départ orphelin, appartenance invalide, auto-routage,
  identifiant dupliqué, sortie hors des canaux actifs) qui rappelle les
  réparations publiées par le noyau.
- **Création des canaux fidèle au type choisi** (`src/app.js`) : défaut réel
  corrigé — dans le menu contextuel de la zone de montage, « Audio », « MIDI »,
  « Instrument », « Dossier » et « Groupe » appelaient `addTrack` **sans
  argument** (toutes ces entrées créaient une piste **audio**) et « FX »
  appelait `addFX`, qui ouvre le navigateur de greffons de la piste
  sélectionnée sans créer aucun canal. Le menu propose désormais les **12
  types** et transmet réellement chacun d'eux. De même, « Projet ▸ Ajouter un
  canal FX » (Mono/Stéréo/Surround 5.1) appelait `addFX` avec un argument
  **ignoré** : nouvelle action `addFxChannel` — le canal FX **stéréo est créé
  réellement** dans le moteur (`addTrack`, `channelType: 'fx'`, envoi
  vérifié), les formats non implémentés (FX mono, surround 5.1) sont annoncés
  comme tels **sans rien créer**, et le navigateur de greffons reste accessible
  sous son vrai intitulé. Le repli Web (pont natif absent) annonce
  explicitement que la ligne créée est locale et non inscrite dans un projet.
- **Représentation fidèle des 12 types** dans le pont : les voies
  d'organisation et de timeline (dossier, marqueurs, tempo, règle,
  arrangeur) reçoivent leurs hauteurs de ligne fines — mêmes valeurs que les
  voies locales de l'interface (26/26/26/22/30 px) — et les canaux à
  événements prennent la **hauteur réellement mémorisée dans le projet**
  (`setTrackLayout`), 64 px par défaut ; avant, toutes les lignes natives
  faisaient 64 px et la hauteur du projet était ignorée.
- **Livrable** régénéré : `alpha-studio.html` = **1 248 814 octets**.

### Tests des corrections complémentaires (tous exécutés)

- Modèle C++ : **12 groupes PASS** — nouveau groupe
  `testPoint1ComplementaryArchitecture` (12.1 cycles de dossiers refusés sans
  effet ; 12.2 ancien projet cyclique chargé et réparé ; 12.3 suppression
  d'un dossier multi-niveaux ; 12.4 identifiants stables et uniques sur tout
  le cycle de vie ; 12.5 suppressions multi-référencées, piste **et** bus ;
  12.6 les **12 types** vérifiés individuellement ; 12.7 identifiants
  dupliqués/absents et bus anciens ; 12.8 instantanés par ID stable ;
  12.9 commit d'interface partiel ; 12.10 routage structurel ; 12.11
  commandes telles que l'interface les émet).
- Moteur comportemental : **`T12 architecture pistes/dossiers/bus (moteur
  réel) : PASS`** puis **`BEHAVIOUR_OK`** (T1–T12) — création de 5 canaux,
  appartenance vérifiée côté moteur **et** modèle, cycles refusés sans effet,
  type inconnu refusé, routage A→Groupe puis déplacement réel **mesuré dans
  le graphe**, bus créés/supprimés par identité stable avec recâblage mesuré,
  persistance `.alpha` (sauvegarde → divergence volontaire → rechargement).
- JS : **81 tests PASS** (10 fichiers) — nouveau
  `tests/point1-complementary-ui.test.js` (10 tests : dossiers appliqués à
  l'affichage, état replié conservé, `structureIssues` exposé et non
  renvoyé, identité des bus à l'aller-retour et aucun champ vide inventé,
  `moveTrack`/`addBus`/`removeBus` vérifiés, câblage des menus et actions,
  bus par identité stable dans les fenêtres, livrable non périmé, **les 12
  types publiés 1:1 avec leur représentation vérifiée individuellement**, et
  **création des canaux : les 12 types réellement transmis depuis les
  menus**) ; `tests/run.sh` intègre ce fichier aux étapes 2 et 4.
- `JUCE_MODULES_DIR=/tmp/JUCE bash tests/run.sh` : **5/5 étapes vertes**
  (le nouveau fichier de tests est intégré aux étapes 2 et 4).
- Syntaxe JUCE 8 `-Werror` : OK (vérification g++, **pas** une compilation
  MSVC — celle-ci est faite par la CI Windows).
- **Aucun test existant supprimé, contourné ni assoupli.** Le test `j2s` a
  révélé un défaut réel du pont (champ `busId` vide inventé sur chaque
  départ, qui aurait écrasé l'identité réelle du modèle lors d'un commit
  partiel) : le **code** a été corrigé puis la suite relancée verte.
- **Non testé** : inchangé — carte audio matérielle et MIDI physique
  (W-1/W-3), `.alpha` avec médias + VST3 réels (C3), installateur sur
  machine utilisateur (W-2), vidéo (V-1), audit visuel dans un vrai
  navigateur (N-2), et l'interface dans WebView2 réel avec le moteur natif en
  ligne (N-5).

### Corrections

- **Types de canaux différenciés dans le moteur** : `TrackSource` à modes de
  rendu réels (audio = clips seuls ; instrument = clips + notes MIDI vers les
  greffons instruments insérés via connexion MIDI réelle du graphe, synthé
  intégré seulement en repli ; MIDI = aucun audio, envoi réel au
  périphérique physique sur le canal choisi ; Groupe/FX = source
  silencieuse, clips non décodés). `setChannelType` est structurel :
  convertir un canal retire réellement ses clips du moteur.
- **Vraie architecture Group/FX** : bus dynamiques (`createBus`/`removeBus`,
  plus de limite à 4), un nœud `SendProcessor` dédié par départ (niveau dB
  réel, activé/coupé, prise pré-fader après inserts ou post-fader), inserts
  de bus réels, plafond d'inserts moteur aligné sur le modèle (8), faux
  départ `volDb + sendDb` supprimé du fader, solo/mono de bus réels, sortie
  physique individuelle par bus, CC MIDI 11/1 recâblés sur les départs
  réels, export hors ligne sans arrosage MIDI physique.
- **Routage démontré et réel** : piste → inserts → fader → destination
  résolue par nom (Groupe avec sommation et détection de cycle, Bus, sinon
  master) ; départs vers canaux FX/Groupe avec cible validée par le modèle ;
  bus → inserts → fader → sortie physique ou master ; entrée
  d'enregistrement = paire physique de la piste armée.
- **Identité préservée dans le pont natif** : les 11 types de canaux
  (audio/instrument/midi/group/fx/marker/folder/video/tempo/arrange/ruler)
  sont publiés et renvoyés tels quels (plus de réduction à audio/midi) ;
  `trackRows` aligné sur les canaux publiés ; résolution des indices par
  position réelle (le chiffre d'un id `native_N` n'est plus jamais pris pour
  un indice) ; mono/phase/destination/canaux MIDI/entrée/départs transitent
  sans perte.
- **Ids uniques** : `newTrackId()` partagé addTrack/duplicateTrack, clips
  dupliqués suffixés, id conservé moteur → pont → commits → modèle
  (`syncCoreFromEngine` non destructif) et dans le format `.alpha`
  (id/type/mono/phase/out/midich/inch + éléments SEND).
- **Synchronisation réelle quand les propriétés/types changent** :
  `applyCoreState` applique type/mono/phase/routage/sends et suit le nombre
  de bus du modèle ; UI : `addTrack` crée le canal natif avec son
  `channelType`, menus Type/Destination/Entrée réels (confirmation moteur),
  bascules Phase Ø et Mono écrites dans le projet, départs lus de l'état
  réel avec leur cible.

### Tests

- Noyau C++ : **11 groupes PASS** (nouveau groupe « point 1 » : ids uniques,
  types, mono/phase, départs avec cible validée, clamp dynamique des bus,
  persistance et fusion).
- JS : **71 tests PASS** dont nouveau `tests/point1-native.test.js` (7
  tests : identité publiée, id unique de bout en bout, clamp dynamique,
  commandes réelles de canal, création native avec type, preuves statiques
  moteur et synchronisation).
- Compilation JUCE 8 `-Werror` (Engine.h, hôte WebView2, application de
  référence) : OK. `python3 UI/AlphaStudio/build.py` : livrable régénéré.
- **Non testé** : rendu sonore réel de l'architecture (aucune carte audio en
  sandbox) — suivi dans ISSUE_TRACKER (W-3), à valider sur Windows avec
  médias et VST3, comme le chargement `.alpha` (C3).

## 0.5.1 — 19 novembre 2026 (cycle 2 : synchronisation UI↔moteur et transport réel)

Version livrée sur la branche `arena/42ddc677-alphastudio-mixte`,
commits `25107da` (C1/C2/C3), `9e295fe` (cycle 2, 7 points) et le commit de
montée de version 0.5.1.

### Les 7 points du cycle 2

1. **C4 — Marqueurs fiables (validé par tests)**
   - Chaque marqueur porte un `id` de session unique attribué par le noyau
     (`ProjectState::assignMarkerIds`).
   - `removeMarker` / `renameMarker` / déplacement ciblent **l'id d'abord**
     (`markerTarget` : id → markerIndex → bars+nom → bars → index) ; un index
     erroné ne peut plus supprimer ou renommer le mauvais marqueur (R2).
   - L'UI applique `snapshot.markers` dans `applyState` et resynchronise ses
     lignes depuis le moteur (`syncMarkersFromEngine`) ; les lignes UI
     conservent l'id de session (`MARKERS = [bars, nom, cycle, endBars, id]`).
   - Undo/Redo restaure l'id exact du marqueur ; `markersFromSilences` passe
     par `setMarkers` qui attribue des ids uniques.
   - Round-trip `.alphaproj` des ids vérifié en C++.

2. **C6 — Raccourcis synchronisés (validé par tests)**
   - Le keymap UI est **reconstruit depuis `snapshot.keyCommands`**
     (`applyEngineKeyCommands`) à chaque changement d'état : les raccourcis
     personnalisés sont restaurés au chargement du projet.
   - Canonicalisation des combos (`Ctrl/Maj/Alt` + touches DOM, « Espace »)
     avec tables `ENGINE_TO_CANON` / `CANON_TO_ENGINE` ; alias d'actions
     moteur→UI (`mixer→mix`, `automation→auto`, `muteSelected→mute`,
     `deleteSelected→del`, `duplicateSelected→duplicate`).
   - Enregistrement par `setKeyCommand` vérifié avec rollback en cas d'échec ;
     `setKeyCommand` noyau remplace sans doublon ; `removeKeyCommand` et
     `resetKeyCommands` reconstruits depuis le moteur.
   - **Conflits résolus** : `defaultKeyCommands` du noyau est aligné sur les
     affectations réelles de l'interface (Ctrl+M = Marqueurs, F3 = Mixer,
     F5/Alt+B = MediaBay, F6 = Loop Browser, Alt+X = diviser au curseur,
     Suppr = supprimer, Ctrl+D = dupliquer, 0 = stop). Les anciens défauts
     (Ctrl+M = mute, F6 = automation, Ctrl+E, Ctrl+Shift+Z) produisaient des
     combos fantômes affichés sans effet.

3. **C8 — Tempo et signatures synchronisés (validé par tests)**
   - `A.state.tempo` est mis à jour depuis l'état réel du moteur
     (`bpmAt(positionBars)` en mode piste, `fixedTempo` en mode fixe) ; c'est
     une valeur d'affichage qui n'est **jamais renvoyée** au moteur dans
     `replaceState` (le moteur reste seul maître du bpm — suppression de
     l'écho `base.bpm` qui créait des commits fantômes).
   - `setTempo` noyau synchronise `tempoEvents[0]`, `fixedTempo` et `bpmAt` ;
     `addTempoEvent` / `removeTempoEvent` maintiennent la carte réelle.
   - Arrangeur, barre de transport et fenêtres tempo lisent la même source
     (`snapshot.tempoEvents`, `snapshot.signatures`).

4. **C5 — Workspaces : source de vérité unique (validé par tests)**
   - `core.state.workspaces` du moteur est la source de vérité ; le
     localStorage n'est qu'un cache de démarrage. `ALPHAWIN.syncFromEngine`
     resynchronise les fenêtres à chaque snapshot.
   - `storeWorkspace` / `recallWorkspace` / `updateWorkspace` /
     `deleteWorkspace` passent par envoi vérifié avec rollback de l'UI en cas
     d'échec ; restauration du dernier espace après fermeture/réouverture.

5. **C10 — Fin des envois non vérifiés (validé par tests)**
   - ~85 commandes modifiant le projet ou le moteur passent par
     `sendChecked`/`nativeChecked` : l'UI attend la confirmation réelle
     `{seq, command, ok, error, detail, status}` publiée par
     `Engine::command` et n'affiche un succès que si `ok === true` ; sinon
     toast d'erreur réel et rollback quand l'UI avait optimistiquement changé.
   - **Commandes hôtes** (`Main.cpp` : sélecteurs de fichiers Windows,
     impression, corbeille, export WAV, réglages audio/ASIO, MediaBay,
     bibliothèque de projets, `revealMedia`) : nouvelle API
     `Engine::reportHostCommand` publie la même confirmation réelle ;
     `revealMedia` rapporte un **échec réel** si le média est introuvable.
   - R1 : `sendChecked` purge le commit différé (debounce 60 ms) avant
     d'envoyer la commande — plus de concurrence état-périmé/état-nouveau.

6. **Transport réellement connecté au moteur (validé par tests)**
   - AutoR : coupe réellement la lecture des courbes d'automation
     (`refreshMix` restaure les faders). AutoW : écrit un point d'automation
     réel sur la piste sélectionnée pendant la lecture. KeepVisible publié et
     persisté. AutoQ : quantifie réellement l'import MIDI
     (`quantizeMidiEvents`, grille validée 1/4…1/16, refus sinon).
   - TempoMode `fixed`/`track` réel : `Engine::tempoTick` (appelé par le
     timer de l'hôte) suit la carte de tempo pendant la lecture en mode piste
     ; mode invalide refusé.
   - RecMode `Remplacer`/`Prises`/`Conserver` : « Remplacer » supprime
     réellement les événements de la piste dans la zone enregistrée avant
     prise ; valeur invalide refusée sans effet.
   - Punch In/Out **indépendants** (`punchInEnabled`, `punchOutEnabled`,
     positions réelles appliquées via `setRecordingOptions`) ; l'ancien champ
     `punchEnabled` arme les deux par compatibilité.
   - **`setFixedTempo` utilise la valeur choisie** (validée 20–400 BPM,
     refusée hors limites sans effet) au lieu d'imposer 120 BPM ; l'action UI
     « Tempo fixe » demande la valeur réelle.
   - Éditeur de piste de tempo : les boutons Fixed/Track pilotent le moteur
     (`setFixedTempo` / `setTrackTempo`) par envoi vérifié ; l'affichage suit
     le mode publié. La mention « suivi de la carte de tempo non implémenté »
     a disparu car le suivi est réel (`tempoTick`).

7. **Vérifications transverses**
   - R1 (concurrence sync/commandes) et R2 (alignement index UI↔moteur)
     corrigés et testés (voir points 5 et 1).
   - C1/C2/C3 (remplaceState fusionnant, pont pass-through, chargement
     `.alpha`) re-vérifiés verts par les tests `sync C1/C2/C3`.
   - **Le chargement XML `.alpha` n'est PAS déclaré validé** : il reste en
     attente du test réel sur Windows avec médias et plugins VST3.

### Améliorations et corrections incluses dans 0.5.1 (avant le cycle 2)

- **C1/C2/C3** (`25107da`) : `replaceState` fusionnant par présence de clé
  (aucune section effacée : keyCommands, tempoEvents, signatures, timecode,
  workspaces, snapshots, recents, logicalRules, midiModifiers, pluginFolders,
  inserts VST3, sends, quickControls, routage) ; pont pass-through
  clone-then-strip sans perte ; chargement `.alpha` synchronisé
  (`syncCoreFromEngine`, inserts VST3 dans `core.state`) ; punch moteur
  préservé.
- **Honnêteté UI + projets récents** (`0c1584a`) : `openRecent` implémenté
  dans le moteur, menu « Ouvrir récemment » dynamisé depuis `state.recents`,
  noms de projets fictifs supprimés, titre et barre d'état câblés au projet
  réel, toasts « NON IMPLÉMENTÉ » explicites.
- **Audit de disponibilité complet** (`b094281`) : connexions VST réelles,
  quantification MIDI réelle, envois vérifiés (Quick Controls, modificateurs,
  vélocité, Project Setup), faux succès résiduels supprimés.

### Tests réellement effectués pour 0.5.1

- **Noyau C++17** : `tests/alpha-core.test.cpp` compilé avec
  `g++ -std=c++17 -Wall -Wextra -O1` et exécuté — **10 groupes PASS**
  (J2→J6, audit v6, disponibilité, sync C1/C2/C3, cycle 2 C4/C6/C8/transport
  avec persistance `.alphaproj` et fusion `replaceState`).
- **JavaScript** : `node --test` — **64/64 tests verts**, dont 8 nouveaux
  `tests/cycle2-native.test.js` (tempo affichage-only, marqueurs avec ids,
  keymap reconstruit, workspaces moteur, transport publié, échec C10 → toast,
  purge R1, preuves statiques du câblage) sur harnais vm avec pont natif
  simulé (`tests/support/harness.js`).
- **Syntaxe JUCE 8.0.4 réelle** : `tests/juce-syntax.sh` avec
  `JUCE_MODULES_DIR` — Engine.h, hôte WebView2 (`Source/Main.cpp`) et
  application de référence, `-Werror`. Ce n'est **pas** une compilation MSVC.
- **CI GitHub Actions** : workflow « J1 Web Audio regression » (succès) et
  workflow « Windows JUCE/WebView2 build » (succès : compilation MSVC
  Release, ASIO SDK 2.3.4, installateur Inno Setup, installation/
  désinstallation silencieuses).
- **Livrable** : `python3 UI/AlphaStudio/build.py` —
  `UI/AlphaStudio/alpha-studio.html` reconstruit (≈ 1,21 Mo), `git diff
  --check` propre.

### Limites connues de 0.5.1 (non validé sans test réel Windows)

- Chargement de projets XML `.alpha` avec médias et plugins VST3 réels.
- Rendu audio/matériel : ASIO sur carte réelle, latence, enregistrement
  multipiste, écoute Control Room sur moniteurs.
- Vidéo : **verrouillée** tant que le test Windows utilisateur n'est pas
  confirmé.
- Fonctions annoncées « non implémenté » dans l'UI (ReWire, VST System Link,
  pilotage 9-pin, Process Tempo, Tempo Record, macros, Touch Collect
  Assistant, entrée timecode) — inchangées, volontairement non simulées.

---

## 0.5.0 — 19 novembre 2026 (version installable et réparation)

Notes conservées (détail : `ETAPES.md` §7, `docs/INSTALLATION-0.5.0.md`,
`docs/TRIAGE-AUDIT-UTILISATEUR-0.5.0.md`).

- Installateur Windows x64 Inno Setup 6 : `ALPHAStudio-Setup-0.5.0-x64.exe`,
  bootstrapper WebView2 Evergreen conditionnel, installation/désinstallation
  silencieuses testées en CI (`windows-2022`).
- ASIO réel : SDK Steinberg 2.3.4 téléchargé par la CI (jamais redistribué),
  sélecteur natif `AudioDeviceSelectorComponent`, panneau de contrôle ASIO ;
  repli WASAPI/DirectSound.
- Fenêtre native unique Full HD, gestion DPI, échelles UI/polices natives
  (`uiScale`, `fontScale`), suppression de l'effet « fenêtre dans la fenêtre »
  (fausse barre de titre HTML masquée en mode natif, menus/contexte/ barre
  d'état WebView2 neutralisés).
- Audit A1→S9 corrigé ; entrées de menu non implémentées marquées
  « non disponible » avec statut honnête ; export d'une seule piste corrigé.
- Correction du test silencieux de l'installateur.

## 0.4.0 et antérieures — historique

- **0.4.0** : base auditée par l'utilisateur (`d1e81fb`) ; moteur J1→J6
  (noyau C++17 J2→J6 : projet, historique illimité undo/redo/jump, édition
  multi-pistes, médias, punch, automation, EQ, dynamique, LUFS, modèle MIDI,
  préférences, Control Room), pont WebView2, CI Windows initiale réussie,
  avertissements MSVC/CMake supprimés.
- **Audit v6** (`279abeb`, `9c85258`, `7f4969e`) : matrice de 140 lignes —
  86 corrigées dans le code, 50 partielles, 4 non résolues
  (`docs/AUDIT-V6-MATRICE.md`).
- **Revue utilisateur 19/11** (`8937b7c`) : commandes vérifiées de bout en
  bout, persistance réelle multi-format, médias disque-d'abord, batch
  séquentiel confirmé, tests fonctionnels de résultats.
