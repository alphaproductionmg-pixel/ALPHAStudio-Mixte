# POINT 1 INTÉGRAL (A–T) — Rapport final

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
| **W-1 / W-3** | Audio matériel : ASIO carte réelle, latence, écoute Control Room, **rendu sonore de l'architecture POINT 1 sur carte audio** et périphériques MIDI physiques | harnais mesuré vert en sandbox ; aucun matériel — test utilisateur Windows requis |
| **C3** | Chargement `.alpha` avec médias et plugins VST3 réels | code + tests unitaires verts ; NON validé sans test réel |
| **W-2** | Installateur sur machine utilisateur | artefact CI ; installation réelle à faire |
| **V-1** | Vidéo | verrouillée jusqu'au test Windows confirmé |
| **N-2** | Audit visuel intégral des 59 fenêtres dans un vrai Chromium | jamais effectué |
| **D9 (§H)** | Compensation de latence des inserts VST3 | **jamais implémentée** (décision produit ; nécessite VST3 réels pour mesurer) |
| ✅ vérifié | CI Windows (MSVC) des commits POINT 1 intégral : runs 46132972073 (J1 regression) et 46132972085 (Windows JUCE/WebView2 build) — **succès** (TEST_REPORT §3.4) | fermé |
