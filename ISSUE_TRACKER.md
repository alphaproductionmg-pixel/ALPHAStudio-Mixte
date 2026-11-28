# ISSUE_TRACKER — ALPHA Studio

Suivi des problèmes identifiés par les revues utilisateur et les audits,
avec leur état réel au 19 novembre 2026 (version 0.5.1). Aucun statut n'est
gonflé : « résolu » signifie corrigé dans le code ET couvert par un test
réellement exécuté et vert. Les résolutions qui exigent du matériel/médias
réels restent « à valider sur Windows ».

Références : revues utilisateur (points C…), concurrence/index (R…),
audit v6 (`docs/AUDIT-V6-MATRICE.md`), audit de disponibilité
(`docs/AUDIT-DISPONIBILITE-COMPLETE.md`), triage 0.5.0
(`docs/TRIAGE-AUDIT-UTILISATEUR-0.5.0.md`).

## Problèmes résolus (tests verts)

| ID | Problème | Correction | Preuve | Version |
|---|---|---|---|---|
| C1 | `replaceState` écrasait des sections entières (keyCommands, tempoEvents, workspaces…) | Fusion par présence de clé : clé absente = valeur conservée, clé présente = intention réelle de l'UI | groupe C++ « sync C1/C2/C3 » | 0.5.1 |
| C2 | Pont WebView2 perdait des champs entre moteur et UI | Pass-through clone-then-strip dans `buildProjectState`/`applyState` ; punch moteur préservé | groupe C++ sync + tests JS | 0.5.1 |
| C4 | Marqueurs UI désynchronisés : `removeMarker`/`renameMarker` ciblaient le mauvais marqueur ; casse après Undo/Redo et `markersFromSilences` | Ids de session uniques (`assignMarkerIds`), ciblage id > markerIndex > bars+nom > bars > index (`markerTarget`), UI resynchronisée depuis `snapshot.markers` | groupe C++ cycle 2 ; test JS c2b | 0.5.1 |
| C5 | Workspaces divergents entre localStorage et `core.state` | Source de vérité unique = `core.state.workspaces` (localStorage = cache) ; save/recall/update vérifiés avec rollback ; `ALPHAWIN.syncFromEngine` | test JS c2d | 0.5.1 |
| C6 | Raccourcis personnalisés non restaurés ; keymap UI désynchronisé ; doublons/conflits | Keymap reconstruit depuis `snapshot.keyCommands` ; combos canoniques + alias ; `setKeyCommand` vérifié avec rollback ; `defaultKeyCommands` noyau aligné sur les binds UI réels (suppression des combos fantômes Ctrl+M/mute, Enter/stop, Ctrl+E, F6/automation, Home/End moteur) | groupe C++ cycle 2 ; test JS c2c | 0.5.1 |
| C8 | `A.state.tempo` figé / désynchronisé du moteur ; BPM affichés divergents entre arrangeur, transport et fenêtres tempo | `tempo` mis à jour depuis `bpmAt(positionBars)` / `fixedTempo` ; jamais renvoyé au moteur (écho `base.bpm` supprimé) ; `setTempo` synchronise tempoEvents[0]+fixedTempo ; fenêtres tempo lisent le snapshot | groupe C++ cycle 2 ; test JS c2a | 0.5.1 |
| C10 | `send()` non vérifiés : une commande échouée pouvait être présentée comme réussie | ~85 commandes en `sendChecked`/`nativeChecked` avec confirmation `{seq, command, ok, error, detail, status}` ; échec → toast réel + rollback ; commandes hôtes `Main.cpp` confirmées via `Engine::reportHostCommand` (dont échec réel de `revealMedia`) | tests JS c2f/c2g + assertions cycle2-native | 0.5.1 |
| R1 | Concurrence entre commit différé (debounce 60 ms) et commandes vérifiées : état périmé envoyé après la commande | `sendChecked` purge le commit en attente AVANT d'envoyer la commande | test JS c2g | 0.5.1 |
| R2 | Désalignement index UI↔moteur (marqueurs) : index erroné accepté et appliqué au mauvais élément | L'id de session gagne toujours sur un index erroné dans `markerTarget` | groupe C++ cycle 2 | 0.5.1 |
| Transport-1 | AutoR/AutoW/KeepVis/AutoQ/TempoMode/RecMode/Punch In-Out stockés mais sans effet réel | Effets moteur réels : refreshMix (AutoR), écriture automation (AutoW), quantification import MIDI (AutoQ), `tempoTick` (mode piste), purge zone enregistrée (RecMode Remplacer), punch In/Out indépendants | groupe C++ cycle 2 ; assertions Engine.h/Main.cpp | 0.5.1 |
| Transport-2 | « Tempo fixe » imposait 120 BPM au lieu de la valeur sélectionnée | `setFixedTempo` utilise la valeur choisie (validée 20–400, refusée sans effet sinon) ; l'UI demande la valeur réelle | groupe C++ cycle 2 | 0.5.1 |
| 0.5.0-A | Impression « fenêtre dans la fenêtre », commandes de navigateur visibles | Fenêtre native unique, fausse barre de titre masquée, contexte/statut/erreur WebView2 neutralisés | triage 0.5.0 + tests repair | 0.5.0 |
| 0.5.0-B | Menus « non implémentés » actifs et trompeurs | `unavailableActions`, libellé « non disponible », toasts honnêtes | tests disponibilité | 0.5.0 |

## Problèmes ouverts / à valider

| ID | Problème | État | Étape requise |
|---|---|---|---|
| C3 | Chargement projets XML `.alpha` | Code implémenté (inserts VST3 synchronisés dans `core.state`) et tests unitaires verts, **NON validé** | Test réel sur Windows avec médias et plugins VST3 — interdit de le déclarer validé avant ce test |
| W-1 | Validation audio matérielle (ASIO carte réelle, latence, enregistrement multipiste, Control Room sur moniteurs) | Aucune validation sur matériel | Test utilisateur Windows |
| W-2 | Installateur 0.5.1 sur machine utilisateur | Construit par la CI (artefact `ALPHAStudio-Setup-0.5.1-x64.exe`), non installé par l'utilisateur | Installation + test réel |
| V-1 | Vidéo | **Verrouillée** | Ne sera déverrouillée qu'après test Windows utilisateur confirmé |
| N-1 | Fonctions non implémentées (ReWire, VST System Link, pilotage 9-pin RS-422, Process Tempo, Tempo Record, macros, Touch Collect Assistant, entrée timecode) | Annoncées honnêtement dans l'UI, jamais simulées ; vérifié par `tests/disponibilite.test.js` | Décision produit : développer ou retirer |
| N-2 | Audit visuel intégral des 59 fenêtres dans un vrai Chromium (`pageerror`) | Jamais effectué | Audit navigateur réel |
| N-3 | Audit v6 : 50 lignes partielles, 4 non résolues (sur 140) | Documenté dans `docs/AUDIT-V6-MATRICE.md` | Cycles de correction suivants |
| N-4 | Validation audio/micro sur matériel, acceptation explicite utilisateur | En attente | Test intégral Windows + acceptation |
