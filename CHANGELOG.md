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
