# FEATURE_STATUS — ALPHA Studio 0.5.2

État honnête des fonctionnalités au 28 novembre 2026, après le cycle 2, le
POINT 1 (architecture réelle des pistes et canaux), le POINT 1 intégral (A–T),
les **corrections complémentaires du POINT 1** (hiérarchie de dossiers,
intégrité des identifiants et des références, routage structurel, les 12
types, cohérence moteur ↔ pont ↔ interface — détail : `POINT1-INTEGRAL.md`
§7), la **vérification indépendante** (§9), la **mission corrective finale
POINT 1 : insertion et réconciliation PAR IDENTITÉ** (§10, commit `4081b64`)
et la **mission corrective finale POINT 1 : synchronisation RÉELLE des
paramètres et de l'état binaire des inserts VST3 des bus** (§11, commit
`b24e117`).

**Légende des statuts** (aucun statut n'est gonflé artificiellement) :

- ✅ **Validée** : implémentée dans le moteur/noyau ET couverte par des tests
  automatisés réellement exécutés et verts (C++17 `alpha-core.test.cpp`,
  `node --test`, syntaxe JUCE 8 `-Werror`) et/ou par la CI Windows
  (compilation MSVC + installateur + installation silencieuse).
- 🟡 **Partielle** : implémentée et testée automatiquement, mais la validation
  exige du matériel/médias réels non disponibles dans l'environnement de test
  (carte son ASIO, fichiers audio, plugins VST3, moniteurs).
- ⏳ **En attente de test Windows** : nécessite le test réel sur machine
  Windows avec l'installateur, médias et VST3 avant toute déclaration de
  validation.
- ❌ **Non implémentée** : annoncée comme telle dans l'interface (toasts et
  libellés « non implémenté / non disponible »), vérifié par
  `tests/disponibilite.test.js`. Jamais simulée.

> Rappel : « validée » ne signifie pas « validée sur matériel audio réel ».
> Aucune validation audio/micro sur matériel n'a encore eu lieu ; le test
> intégral Windows utilisateur reste l'étape finale avant acceptation.

## 1. Noyau projet (C++)

| Fonctionnalité | Statut | Preuve / limite |
|---|---|---|
| Projet `.alphaproj` JSON : save/load/round-trip | ✅ | groupes C++ j2a, cycle 2 |
| Historique illimité undo/redo/jump | ✅ | groupe C++ j2b ; ids marqueurs restaurés (cycle 2) |
| `replaceState` fusionnant par présence de clé (C1) | ✅ | groupe C++ sync C1/C2/C3 |
| Édition multi-pistes, médias, revert | ✅ | groupe C++ j2c |
| Punch, automation, EQ, dynamique, LUFS (modèle) | ✅ | groupe C++ j3/j4 |
| Modèle MIDI, préférences, Control Room (état) | ✅ | groupe C++ j5/j6 |
| Marqueurs : ids de session, ciblage id>index (C4/R2) | ✅ | groupe C++ cycle 2 + test JS c2b |
| Raccourcis : set/remove/reset, sans doublon (C6) | ✅ | groupe C++ cycle 2 + test JS c2c |
| Tempo : setTempo/setFixedTempo (20–400)/setTempoMode/add/removeTempoEvent (C8) | ✅ | groupe C++ cycle 2 + test JS c2a |
| Signatures : addSignature, signatureAt | ✅ | groupe C++ cycle 2 |
| Transport persisté : autoRead/Write/KeepVisible/AutoQ(+grille)/RecMode/Punch In-Out | ✅ | groupe C++ cycle 2 |
| POINT 1 — ids de piste uniques (addTrack/duplicateTrack après suppressions), clips dupliqués suffixés | ✅ | groupe C++ point 1 |
| POINT 1 — types de canaux du modèle (audio/instrument/midi/group/fx/marker/folder/video/tempo/arrange/ruler), mono/phase par canal, départs avec cible FX/Groupe validée, bus dynamiques | ✅ | groupe C++ point 1 (suite actuelle : 12 groupes) |
| POINT 1 intégral — références par ID stable (outputTrackId/parent/SendState.targetId), routage validé (existence/type/boucles/auto refusées), **12 types** (+automation), voies non audio neutralisées, migration anciens projets, remapTrackReferences | ✅ | 12 groupes C++ alpha-core (`-Wall -Wextra`) |
| POINT 1 complémentaire — **hiérarchie de dossiers validée AVANT modification** (`canParent` : auto-appartenance, dossier inexistant, parent non-dossier, cycle direct A→B→A, cycle indirect A→B→C→A, déplacement d'un dossier dans son descendant, voie de timeline dans un dossier) ; refus = erreur explicite et **zéro effet** (état et historique intacts) ; parcours des parents borné (aucune boucle infinie) | ✅ | groupes C++ 12.1/12.3 ; harnais moteur T12 |
| POINT 1 complémentaire — **réparation au chargement** d'un ancien projet cyclique : un seul lien coupé par boucle, profondeur maximale conservée, aucune piste supprimée, réparation **publiée** (`structureNotes` → `structureIssues`, plus jamais perdue par `resetTo`) | ✅ | groupe C++ 12.2 ; test JS p1cx3 |
| POINT 1 complémentaire — **identité stable des bus** (`BusState.id`, `TrackState.busId`, `SendState.busId`, `assignTrackBus`/`assignSendBus`, `busIndexById`, migration des bus et départs anciens) ; **`addBus`/`removeBus` réels** (nom unique non vide, type Groupe/FX obligatoire, plafond 64, au moins un bus conservé, toutes les références réaffectées et signalées) ; `setBus`/`setBusRouting`/`setTrackRouting`/`addSend`/`setSend` acceptent `busId` et **refusent** un id inconnu | ✅ | groupes C++ 12.5/12.7/12.11 |
| POINT 1 complémentaire — **`moveTrack` réel** (position et/ou dossier, sous-arbre déplacé niveau par niveau, sélection suivie par identifiant) ; suppressions propres (`removeTrack` réaffecte les enfants au dossier du dessus, `dropReferencesTo` conserve les départs en vidant la cible) ; identifiants de piste présents et uniques après chargement | ✅ | groupes C++ 12.3/12.4/12.5 |
| POINT 1 complémentaire — **conversions de type structurelles** (dossier→piste remonte les enfants, voie de timeline perd l'appartenance, canal non Groupe/FX ne peut plus être destination, type inconnu refusé à la création) ; **instantanés rappelés par ID stable** ; `replaceState` fusionnant `parent`/`outputTrackId`/`busId` | ✅ | groupes C++ 12.6/12.8/12.9 |
| POINT 1 (vérification indépendante) — **`replaceState` apparié par identifiant stable** : réorganisation, document partiel/incomplet, nouvelle piste sans id, ancien document sans **aucun** id, clé absente vs clé présente mais vide, pistes non listées conservées avec note, aucune référence vers piste/bus supprimé | ✅ | groupe C++ **12.12** (8 scénarios) ; harnais moteur **T13** |
| POINT 1 (vérification indépendante) — **bus fusionnés par identité** (id, sinon nom pour un document ancien), champs conservés selon les clés de l'entrée appariée, bus non listés **conservés** avec note, réorganisation réelle avec indices de pistes/départs résolus par id | ✅ | groupe C++ **12.13** ; harnais moteur **T14** §5 |
| POINT 1 (mission corrective finale) — **cible d'un insert de bus par identité stable** (`insertBusIndex` : `busId`/`id` accepté, `busIndex` en compatibilité, busId inconnu **refusé** explicitement) et **libellé de destination cohérent** (`setTrack {field:"bus"}` suit le bus réellement affecté, un canal sommé dans un Groupe/FX conserve le nom du Groupe) | ✅ | groupe C++ (12 groupes PASS, non-régression) ; harnais moteur **T22** (commandes réelles, busId inconnu refusé, bypass inscrit sur le bon bus) et **T19** ; contre-preuve : `AlphaProjectCore.h` de `0c19f29` → T22 **20 échecs** |
| Enregistrement/fermeture/rechargement `.alpha` : état **intégral** embarqué (élément `<STATE>` = sérialisation `.alphaproj`) — notes MIDI, automation, FX, **instantanés de mixage**, disposition, verrou/gel, transposition, périphérique d'entrée, quick controls, départs, dossiers, bus ; `.alpha` antérieur chargé par le chemin historique puis **migré** au ré-enregistrement | ✅ (format) / ⏳ (médias + VST3 réels) | harnais moteur **T16** ; médias et greffons VST3 réels = C3/W-3 |
| Chargement projets XML `.alpha` avec médias et inserts VST3 réels (C3) | ⏳ | code + tests unitaires verts, **non validé sans test réel médias + VST3 sur Windows** |

## 2. Moteur audio JUCE (Engine.h / Main.cpp)

| Fonctionnalité | Statut | Preuve / limite |
|---|---|---|
| Compilation MSVC Release + syntaxe JUCE 8 `-Werror` | ✅ | CI Windows succès ; `tests/juce-syntax.sh` |
| Lecture/stop/record/seek, position en mesures | 🟡 | dispatch réel testé en syntaxe/harnais ; rendu audio réel non testé sur carte |
| `tempoTick` : suivi réel de la carte de tempo en mode piste | 🟡 | logique testée (C++ bpmAt) ; comportement temps réel à confirmer sur Windows |
| AutoR : coupe la lecture des courbes (refreshMix) | 🟡 | idem |
| AutoW : écriture de points d'automation pendant la lecture | 🟡 | idem |
| RecMode « Remplacer » : purge des événements chevauchés | 🟡 | logique noyau testée ; prise audio réelle à tester |
| AutoQ : quantification réelle de l'import MIDI | 🟡 | quantizeMidiEvents testé en C++ ; import MIDI réel à tester |
| Punch In/Out indépendants appliqués à l'enregistrement | 🟡 | état + `setRecordingOptions` ; prise réelle à tester |
| ASIO (SDK 2.3.4), WASAPI/DirectSound, panneau ASIO | 🟡 | intégration CI (compilation, SDK) ; **aucun test sur matériel audio** |
| Sorties MIDI, MMC (machineControl) | 🟡 | commandes réelles ; jamais « MTC réel » (MMC seulement) |
| Rendu/export WAV, stems, export piste | 🟡 | code réel + sélecteurs Windows ; export réel à tester |
| POINT 1 — architecture différenciée des canaux : modes de rendu réels (audio/instrument/MIDI physique/Groupe-FX silencieux), MIDI du graphe vers les instruments insérés | 🟡 | code réel + compilation JUCE 8 `-Werror` + tests statiques point1f/point1g ; **rendu sonore à tester sur Windows** (W-3) |
| POINT 1 — routage réel : Groupes par nom avec sommation et détection de cycle, départs pré/post-fader (nœud SendProcessor par départ, cible FX/Groupe), bus dynamiques avec inserts et sortie physique individuelle | 🟡 | idem (W-3) |
| POINT 1 — mono/inversion de phase réels par canal, entrée d'enregistrement = paire physique de la piste armée, CC 11/1 sur les départs réels, export hors ligne sans MIDI physique | 🟡 | idem (W-3) |
| POINT 1 intégral — §E répartiteur MIDI RT (AlphaMidiDispatch : FIFO sans verrou + thread pompe dédié, plus de sendMessageNow dans le callback), §M publication RT sûre (dataRevision, aucun bloc abandonné sur try-lock), §B mode 4 voies non audio muettes, §F/N/K taps pré-fader dédiés (piste ET bus) + routage par ID + boucles refusées + routingIssues, §J enregistrement multi-pistes (voie/fichier/clip par piste armée), §E1 bus E/S du graphe alignés (ensureGraphIOChannels), statisticsJson sous verrou, .alpha avec outTrackId/parent/tgtId | 🟡 | harnais comportemental `engine-behaviour.test.cpp` T1–T12 : **BEHAVIOUR_OK** (mesures audio réelles en sandbox : T10 mono/polarité échantillon par échantillon, T4 départs pré/post-fader, T7 multi-enregistrement 2 voies/2 clips, T5 aucun bloc abandonné, T6 MIDI horodaté pompé, T11 concurrence structurelle) ; rendu sur carte matérielle = W-3 |
| POINT 1 (vérification indépendante, moteur) — **synchronisation par identité** : `reconcileTracksWithCore()`/`reconcileBusesWithCore()` (les objets du moteur suivent les identifiants du modèle, plus le nombre puis l'indice), `coreTrackIndexOf`/`coreBusIndexOf` dans `syncCoreFromEngine`, `syncInsertsToCore`, `syncClipsFromCore`, `reconcileInsertsWithCore`, `reconcileBusInsertsWithCore` et la sélection des pistes armées, `sameInserts()` (identité du greffon, pas seulement le nombre), `detachRecordingLanesOf()` (voies de prise détachées du canal supprimé) | ✅ (structure) / 🟡 (rendu matériel) | harnais **T14** (suppression au milieu, déplacement, réorganisation des bus, 3 voies de prise puis piste supprimée pendant la prise) et **T15** (listes divergentes, `.alpha`) ; contre-preuve : `Engine.h` antérieur → 33 échecs ; rendu sur carte matérielle = W-3 |
| POINT 1 (mission corrective finale, moteur) — **insertion et réconciliation PAR IDENTITÉ** : `reconcileTracksWithCore()`/`reconcileBusesWithCore()` réécrits (un passage dans l'ordre du modèle, chaque entrée consomme l'objet qui porte SON identifiant — une seule fois, identité **définitive** dès la création, seuls les objets non consommés sont détruits avec leurs nœuds et leurs voies de prise, remise en ordre par déplacement de `unique_ptr` = aucun nœud recréé ni transféré) ; identités provisoires moteur **non ambiguës** (`provisionalTrackId()`/`provisionalBusId()` : `engine_track_N`/`engine_bus_N`, plus de collision avec `native_N`/`bus_N` du modèle) ; `applyCoreState()` **sans aucune écriture positionnelle** (appariement par identité, consommation unique, pistes ET bus) ; `resolveTrackOutput()` résout le bus **par identité avant le libellé** ; inserts de bus **conservés** (`syncInsertsToCore` par identité, plus d'effacement par indice) ; commandes d'insert `kind:"bus"` réellement acheminées au modèle puis au graphe ; `LoadedInserts` apparié par identité | ✅ (structure, identité, graphe) / 🟡 (instanciation VST3 et rendu matériel) | harnais **T17** (insertion en tête), **T18** (insertion au milieu + réorganisation), **T19** (bus : tête, milieu, ordre, routages mesurés sur les connexions réelles), **T20** (suppressions + insertions + réorganisation combinées), **T21** (enregistrement réel pendant la modification), **T22** (inserts de bus) — 221 vérifications ; contre-preuves : `0c19f29` → **44 échecs** (T17 4, T18 3, T19 10, T20 1, T21 6, T22 20), réconciliations seules corrigées → T19 encore **5 échecs** (routage par nom), routage corrigé → T22 encore **20 échecs** ; instanciation VST3 réelle = C3/W-3 |
| POINT 1 complémentaire (moteur) — `Track.busId`/`Bus.busId`, `createBus` à identifiant unique, `findBusIndexById`, **résolutions stables** (`resolveTrackOutput`, `resolveSendTarget`), `applyCoreState` recopie les identités de bus, `syncCoreFromEngine` **restitue les bus au modèle**, format `.alpha` persistant réellement les bus (éléments `BUS`/`SEND` + attribut `busId`) | 🟡 | harnais **T12** : appartenance vérifiée côté moteur ET modèle, cycles refusés sans effet sur le graphe, déplacement réel mesuré dans le graphe (`countConn == 2`), bus créés/supprimés par identité avec recâblage mesuré, `.alpha` sauvegardé → divergence volontaire → rechargé (hiérarchie/bus/routage restaurés) ; rendu sur carte matérielle = W-3 |
| Hôte VST3 (inserts, scan, bypass, routing bus) | ⏳ | nécessite le test Windows avec plugins réels |
| POINT 1 (correction finale, moteur) — **synchronisation RÉELLE des paramètres et de l'état binaire des inserts (pistes ET bus)** : `applyInsertStateToProcessor()` applique bypass, état binaire (seulement s'il a changé) et paramètres (indice réel, valeur bornée, `setValueNotifyingHost`) à l'instance VIVANTE ; instances **conservées** lors des réordonnancements (`conserverInsertsDeclares`, seuls les manquants instanciés) ; décodage tolérant des états (`alphaStateFromBase64` — le moteur ne pouvait pas relire son propre base64 brut) ; état vivant persisté dans `.alpha`/`.alphaproj` ; anomalies publiées (`insertIssues`) | ✅ | harnais **T23→T28** (0 échec ; contre-preuve HEAD : **45 échecs**) avec processeur de test déterministe réellement instancié dans le graphe ; **T28 = audio mesuré** (RMS ×0,25 / ×0,375 / bypass) ; VST3 commerciaux à valider sur Windows |
| POINT 1 (correction finale, modèle) — `setInsertParameter` borné aux **paramètres réels** du greffon (indice fantôme refusé), `setInsertState` **validé** (base64 brut et format JUCE, état invalide refusé explicitement) | ✅ | noyau 12 groupes PASS + harnais T24/T25 |
| POINT 1 (correction finale, pont/UI) — `setInsertParameter`, `addInsert`, `removeInsert`, `moveInsert` dans `ENGINE_CHECKED_COMMANDS` (accusé vérifié du moteur) ; bypass d'insert de **bus** = commande RÉELLE (`kind:"bus"` + `busId`) au lieu d'un toast ; livrable reconstruit | ✅ | `node --test` **83/83**, livrable 1 254 485 o |
| WebView2 : fenêtre native unique, DPI, échelles UI/polices | 🟡 | installateur testé silencieusement en CI ; usage réel confirmé une fois par l'utilisateur (0.5.0), à re-confirmer en 0.5.2 |
| Confirmation réelle des commandes hôtes (`reportHostCommand`) | ✅ | tests JS c2f/c2g + assertions cycle2-native |
| Vidéo | ❌ verrouillée | verrouillée avant test Windows utilisateur confirmé |

## 3. Interface (UI/AlphaStudio)

| Fonctionnalité | Statut | Preuve / limite |
|---|---|---|
| 59 fenêtres natives de l'application (ouverte/fermée/rendues depuis l'état) | 🟡 | tests harnais JS ; audit visuel intégral dans un vrai Chromium jamais fait |
| C4 UI : lignes marqueurs avec id, del/rename par id, resync moteur | ✅ | test JS c2b |
| C6 UI : keymap reconstruit depuis snapshot.keyCommands, combos canoniques, rollback | ✅ | tests JS c2c + cycle2-native |
| C8 UI : A.state.tempo = bpmAt(position), jamais renvoyé ; fenêtres tempo alignées | ✅ | tests JS c2a |
| Éditeur piste de tempo : Fixed/Track pilotent le moteur (envoi vérifié) | ✅ | test JS cycle2-native (assertions câblage) |
| C5 UI : workspaces = core.state.workspaces, localStorage cache, rollback | ✅ | test JS c2d |
| C10 UI : ~85 commandes en `sendChecked`, échec → toast réel, jamais de faux succès | ✅ | tests JS c2f + repair/disponibilité |
| R1 : purge du commit différé avant commande vérifiée | ✅ | test JS c2g |
| Projets récents réels (`openRecent`, menu depuis state.recents) | ✅ | test JS verified-results |
| POINT 1 — identité réelle des canaux affichée (type exact, id unique, mono/phase/routage/départs publiés et renvoyés sans perte) ; commandes nativeSend/nativeSetType/nativeRoute/nativeBusRouting ; addTrack crée le canal natif avec son type ; menus Type/Destination/Entrée et bascules Phase Ø/Mono écrits dans le projet | ✅ | tests JS point1a→point1e (7 tests) |
| POINT 1 intégral (UI) — liste de pistes 1:1 avec l'instantané (aucun kind exclu : folder/marker/tempo affichés et sélectionnables), 12 types ajoutables avec noms français, menu Type envoie `type` ET `channelType` (défaut §P corrigé : conversion réellement appliquée), menu Destination Groupes+FX par `outputTrackId`, routingIssues en toast, recordingLanes dans l'état UI | ✅ | tests JS 81/81 (point1-native mis à jour) + run.sh 5/5 |
| POINT 1 complémentaire (pont) — **hiérarchie de dossiers appliquée à l'affichage** (`parent` réellement publié, `parentId`, `kids` dans l'ordre du projet, `open` conservé par identifiant entre deux publications) ; **représentation fidèle des 12 types** (voies d'organisation/timeline en lignes fines, canaux à événements à la hauteur réelle mémorisée dans le projet) ; signature d'état incluant type/appartenance/destination/bus/départs (un changement structurel confirmé **rafraîchit** l'affichage) ; `structureIssues` publié sur l'état UI, affiché avec `routingIssues` et **jamais renvoyé dans le projet** ; `busId` (pistes et départs) conservé à l'aller-retour **uniquement s'il existe** ; `nativeMoveTrack`/`nativeAddBus`/`nativeRemoveBus` en envoi **vérifié** | ✅ | tests JS p1cx1→p1cx5, p1cx8, p1cx9, p1cx10 (pont natif réel dans le harnais) |
| POINT 1 complémentaire (UI) — **création des canaux fidèle au type choisi** : menu contextuel de la zone de montage proposant les **12 types** avec transmission réelle de chacun (avant : Audio/MIDI/Instrument/Dossier/Groupe créaient tous une piste audio et « FX » ouvrait le navigateur de greffons), canal FX **stéréo créé réellement** (`addFxChannel`), formats FX mono/surround annoncés **non implémentés** sans rien créer, repli Web annoncé comme local | ✅ | test JS p1cx10 (12 `channelType` vérifiés à l'envoi) |
| POINT 1 complémentaire (UI) — dossiers opérables depuis les menus de piste (« Ranger dans un dossier », « Sortir du dossier (racine) », « Monter/Descendre »), déplacement réel par `moveTrack` (sous-arbre inclus), **duplication et suppression confirmées par le moteur** (`duplicateTrack`/`removeTrack`) au lieu de modifications locales annoncées comme accomplies, une référence de dossier invalide ne masque plus définitivement une piste | ✅ | tests JS p1cx6 (+ garde-fous locaux hors ligne : auto-appartenance, dossier inexistant, cycle) |
| POINT 1 complémentaire (fenêtres) — bus visés par **identité stable** (destination du canal, `setBus`, `setBusRouting`), départs transmis avec `targetId`/`busId` et libellés résolus par identité, **création et suppression de bus réelles** dans « Connexions VST », contrôle de **structure** étendu (bus inexistant, départ orphelin, appartenance invalide, auto-routage, identifiant dupliqué, sortie hors des canaux actifs, réparations rappelées) | ✅ | test JS p1cx7 ; commandes vérifiées (jamais de succès sans `commandResult.ok`) |
| POINT 1 complémentaire — interface essayée dans **WebView2 réel / Chromium** avec le moteur natif en ligne | ⏳ | câblages vérifiés avec le pont natif réel dans le faux navigateur de test et par analyse de source ; aucun essai dans un vrai navigateur (N-2/N-5) |
| Fonctions non implémentées annoncées comme telles (ReWire, VST System Link, 9-pin, Process Tempo, Tempo Record, macros, Touch Collect, entrée timecode) | ✅ (honnêteté) / ❌ (fonctions) | test disponibilité ; les fonctions elles-mêmes restent non implémentées |

## 4. Livrable et installation

| Élément | Statut | Preuve / limite |
|---|---|---|
| Livrable `alpha-studio.html` reconstruit (build.py) | ✅ | 1 248 814 octets, tests de contenu (dont vérification anti-bundle-périmé dans `point1-complementary-ui.test.js`) |
| Installateur `ALPHAStudio-Setup-0.5.2-x64.exe` | ⏳ | construit par la CI (run **46187200706**, 9 278 034 octets) ; installation réelle utilisateur à faire en 0.5.2 |
| Version **0.5.2** cohérente de bout en bout (CMake, cible, installateur, workflow CI, `Engine.h`, `Main.cpp`, pont natif, `UI/AlphaStudio/src/*`, livrable régénéré 1 253 084 octets, docs) | ✅ | `grep -rn "0\.5\.1"` : plus aucune occurrence dans les sources, le livrable ou les tests (mentions historiques conservées dans les docs) ; tests `repair-0.5` et `j2f` verts |
| Bootstrapper WebView2 Evergreen | ✅ | test silencieux CI |
| Mentions tierces (THIRD_PARTY_NOTICES) | ✅ | présentes, SDK Steinberg non redistribué |
