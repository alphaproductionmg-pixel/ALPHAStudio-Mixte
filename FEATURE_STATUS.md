# FEATURE_STATUS — ALPHA Studio 0.5.2

État honnête des fonctionnalités au 28 novembre 2026, après les corrections de l'option 7.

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
| POINT 1 — types de canaux du modèle (audio/instrument/midi/group/fx/marker/folder/video/tempo/arrange/ruler), mono/phase par canal, départs avec cible FX/Groupe validée, bus dynamiques | ✅ | groupe C++ point 1 (11 groupes) |
| POINT 1 intégral — références par ID stable (outputTrackId/parent/SendState.targetId), routage validé (existence/type/boucles/auto refusées), **12 types** (+automation), voies non audio neutralisées, migration anciens projets, remapTrackReferences | ✅ | 11 groupes C++ alpha-core (`-Wall -Wextra`) |
| Chargement projets XML `.alpha` (inserts VST3, C3) | ⏳ | code + tests unitaires verts, **non validé sans test réel médias + VST3 sur Windows** |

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
| POINT 1 intégral — §E répartiteur MIDI RT (AlphaMidiDispatch : FIFO sans verrou + thread pompe dédié, plus de sendMessageNow dans le callback), §M publication RT sûre (dataRevision, aucun bloc abandonné sur try-lock), §B mode 4 voies non audio muettes, §F/N/K taps pré-fader dédiés (piste ET bus) + routage par ID + boucles refusées + routingIssues, §J enregistrement multi-pistes (voie/fichier/clip par piste armée), §E1 bus E/S du graphe alignés (ensureGraphIOChannels), statisticsJson sous verrou, .alpha avec outTrackId/parent/tgtId | 🟡 | harnais comportemental `engine-behaviour.test.cpp` T1–T11 : **BEHAVIOUR_OK** (mesures audio réelles en sandbox : T10 mono/polarité échantillon par échantillon, T4 départs pré/post-fader, T7 multi-enregistrement 2 voies/2 clips, T5 aucun bloc abandonné, T6 MIDI horodaté pompé, T11 concurrence structurelle) ; rendu sur carte matérielle = W-3 |
| Hôte VST3 (inserts, scan, bypass, routing bus) | ⏳ | nécessite le test Windows avec plugins réels |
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
| POINT 1 intégral (UI) — liste de pistes 1:1 avec l'instantané (aucun kind exclu : folder/marker/tempo affichés et sélectionnables), 12 types ajoutables avec noms français, menu Type envoie `type` ET `channelType` (défaut §P corrigé : conversion réellement appliquée), menu Destination Groupes+FX par `outputTrackId`, routingIssues en toast, recordingLanes dans l'état UI | ✅ | tests JS 71/71 (point1-native mis à jour) + run.sh 5/5 |
| Fonctions non implémentées annoncées comme telles (ReWire, VST System Link, 9-pin, Process Tempo, Tempo Record, macros, Touch Collect, entrée timecode) | ✅ (honnêteté) / ❌ (fonctions) | test disponibilité ; les fonctions elles-mêmes restent non implémentées |

## 4. Livrable et installation

| Élément | Statut | Preuve / limite |
|---|---|---|
| Livrable `alpha-studio.html` reconstruit (build.py) | ✅ | 1 206 702 octets, tests de contenu |
| Installateur `ALPHAStudio-Setup-0.5.2-x64.exe` | ⏳ | construit par la CI à chaque push ; installation réelle utilisateur à faire en 0.5.2 |
| Bootstrapper WebView2 Evergreen | ✅ | test silencieux CI |
| Mentions tierces (THIRD_PARTY_NOTICES) | ✅ | présentes, SDK Steinberg non redistribué |


## Option 7 — tempo et signatures (branche isolée, CI Windows 0.5.2 validée, test audio matériel restant)

| Fonction | État du code | Vérification |
|---|---|---|
| Conversion mesure → secondes avec changements de signature | Implémentée | Tests C++ noyau passés sur CI |
| Conversion secondes → mesure avec carte de tempo et métrique | Implémentée | Tests aller-retour fractionnaires passés sur CI |
| Mode FIX : tempo fixe + changements de signature | Implémenté | Tests dédiés passés sur CI |
| Mode TRACK : suivi des événements de tempo à la position réelle | Implémenté via segments publiés atomiquement | Test C++ exécutable du constructeur et du suivi réel ; CI interne PASS |
| Clips audio, durées/décalages, punch, prises, boucles, seek et espaces de travail | Convertis via la carte tempo/signature du projet | Tests de conversions du noyau PASS ; graphe temps réel/hardware à valider |
| Automation temps réel | `currentBar` fractionnaire exact mis à jour avant chaque bloc audio ; découpage aux changements de tempo | Test C++ exécutable de la position fractionnaire ; validation complète du graphe/hardware restante |
| Métronome : frontière de chaque temps calculée depuis la carte, accent de mesure et enveloppe conservée entre blocs | Implémenté dans le moteur | Test C++ exécutable des frontières de temps ; rendu audio matériel restant |
| Boucles en mode TRACK/FIX | Positions recalculées selon la carte et le taux d'échantillonnage ; découpage temps réel et hors ligne aux frontières tempo/boucle | Test de transport et compilation Windows en cours |
| Affichage de la carte de tempo | Courbe réelle depuis snapshot moteur | Suite JavaScript : 80/80 PASS |
| Timecode depuis le curseur | Conversion via `secondsAtBar`, tempo/métrique réels et cadence projet ; frames normalisées | Test de contrat JavaScript 80/80 PASS |
| Édition UI des événements tempo/signature | Éditeur ajouté ; signatures limitées aux mesures entières ; courbe plate en mode fixe | Tests JavaScript : 80/80 PASS |
| Tests matériels audio Windows | Non exécutés | À effectuer sur la machine utilisateur avant validation finale |

