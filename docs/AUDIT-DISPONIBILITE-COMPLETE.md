# ALPHA Studio — Audit de disponibilité complet (19/11/2026)

> **Objet** : distinguer sans ambiguïté ce qui est **réellement disponible**
> (implémenté dans le moteur C++/JUCE et confirmé de bout en bout), ce qui est
> **interface seule** (fenêtre présente, comportement local honnête, aucun
> effet moteur), et ce qui est **absent / non implémenté** (annoncé comme tel
> dans l'interface, jamais simulé).
>
> **Règle d'or appliquée partout** : l'interface n'annonce une réussite que si
> le moteur la confirme (`sendChecked` → `commandResult {ok, error, detail}`).
> Là où la fonction réelle n'existe pas, l'écran affiche « non implémenté »
> avec la raison, au lieu d'un faux succès.
>
> **Aucune acceptation finale** : tout ce qui est marqué « RÉEL (code) » est
> écrit, testé en automatisé (Node, noyau C++17, syntaxe JUCE 8, CI Windows)
> mais **la validation Windows sur machine réelle (ASIO, MIDI matériel, VST3,
> WebView2) reste à faire par l'utilisateur**. La vidéo reste verrouillée
> jusqu'au test final confirmé.

## Chiffres clés

| Indicateur | Valeur |
|---|---|
| Commandes moteur uniques (noyau + Engine.h + Main.cpp) | **197** (dont 78 mutateurs du noyau pur C++17) |
| Fenêtres/dialogues enregistrés dans l'interface | **60** (13 + 24 + 15 + 8) |
| Fenêtres raccordées au moteur par envoi **vérifié** | 33 |
| Tests automatisés | **53 tests JS** (dont 11 dédiés « disponibilité ») + **8 groupes C++17** — tous verts |
| Livrable | `UI/AlphaStudio/alpha-studio.html` (1 173 250 octets, régénéré par `build.py`) |
| Faux succès restants dans les sources et le livrable | **0** (vérifié par `tests/disponibilite.test.js`, liste noire de 20 chaînes) |

---

## 1. DISPONIBLE — réel dans le moteur (validation Windows en attente)

Chaque ligne cite la commande moteur qui exécute réellement l'opération et
l'écran qui l'appelle par le chemin vérifié.

### 1.1 Projet, transport et édition

| Fonction | Commandes réelles | Preuve |
|---|---|---|
| Ouvrir / enregistrer / fermer un projet, `.alphaproj` schema 3 | `saveProject`, `closeProject`, `replaceState` | round-trip octet-stable testé (groupe j2a) |
| Historique illimité, annuler/rétablir, saut d'historique | `undo`, `redo`, `jumpHistory`, `getHistory` | groupe j2b ; fenêtre Historique des traitements |
| Transport complet (lecture, arrêt, enregistrement, cycle, métronome, seek) | `play`, `stop`, `record`, `cycle`, `metronome`, `seek`, `tempo` | protocole JUCE 8 testé |
| Punch in/out, précompte, options d'enregistrement | `setRecordingOptions` | noyau pur, testé |
| Édition multi-pistes (couper, déplacer, étirer, dupliquer, coller) | `splitClip`, `moveClip`, `stretchClip`, `duplicateClip`, `pasteClips`, `setClipStart`, `setClipLength` | groupe j2c |
| Pistes (ajout, suppression, doublage, nom, couleur, type, routage, layout) | `addTrack`, `removeTrack`, `duplicateTrack`, `setTrack`, `setTrackColour`, `setChannelType`, `setTrackRouting`, `setTrackLayout`, `removeEmptyTracks` | noyau pur, testé |
| Marqueurs (ajout, renommage, suppression) | `addMarker`, `renameMarker`, `removeMarker`, `setMarkers` | fenêtre Marqueurs |
| Boucle et position en mesures | `setLoop`, `setTransportState` | état publié (`loopStartBars`, `positionBars`) |
| Carte de tempo et signatures **réelles** | `addTempoEvent`, `removeTempoEvent`, `addSignature`, `setTempo`, `bpmAt` | groupe 8 (`testAuditDisponibilite`) : 7/8 accepté, 4/3 refusé |
| Timecode de projet (position de départ + cadence 23,976→30 ips) | `setTimecode` | refus vérifié sur chaîne invalide ; utilisé par export XML FCP, fiche projet et MMC locate |
| Instantanés / espaces de travail | `storeSnapshot`, `recallSnapshot`, `deleteSnapshot`, `storeWorkspace`, `recallWorkspace`, `deleteWorkspace`, `setUiLayout` | persistés dans le projet C++ |
| Raccourcis clavier mémorisés dans le projet | `setKeyCommand`, `removeKeyCommand`, `resetKeyCommands` | groupe 8 : CRUD complet testé |
| Informations projet (auteur, fréquence, résolution, timecode) | `setProjectInfo` | fenêtre Configuration du projet — envoi vérifié |
| Préférences | `setPreferences` | fenêtre Préférences |
| Sauvegarde auto, backup, restauration | `autosave`, `backupProject`, `restoreAutosave` | Main.cpp + noyau |

### 1.2 Audio, mixage et traitement

| Fonction | Commandes réelles | Preuve |
|---|---|---|
| Graphe audio JUCE réel (ASIO/WASAPI), gains, pan, mute/solo | `setMaster`, `setBus`, bus {volumeDb, pan, mute} | `refreshMix`, `monitorGainDb` (Engine.h) |
| **Control Room réel** : MAIN/A/B/C + casque, Dim, Talkback, mono | `setControlRoom` | gain d'écoute appliqué au mix ; écrêtage et refus de monitor inconnu testés (groupe 8) ; fenêtres Mixer Control Room + Connexions VST ▸ Studio |
| EQ 4 bandes + dynamique complète par piste | `setFx` | threshold/ratio/attack/release/makeup persistés |
| Inserts VST3 réels, bypass, paramètres, état | `addInsert`, `removeInsert`, `setInsertBypass`, `setInsertParameter`, `setInsertState`, `getInsert` | `KnownPluginList` JUCE, navigateur natif |
| Sends / départs | `addSend`, `removeSend`, `setSend` | fenêtre Réglages de canal |
| Routage de bus modifiable | `setBusRouting` | fenêtre Connexions VST ▸ Group/FX (paire de sortie suivante du pilote réel) |
| Traitements hors ligne (normalisation mesurée, fondu in/out, gain) | `processClip`, `splitAtSilences`, `detectSilence`, `detectTransients`, `markersFromSilences` | fenêtre Traitement par lot : chaîne séquentielle, arrêt sur échec, résumé confirmé (8 tests fonctionnels) |
| Fondus et fondus enchaînés | `processClip {op: fadeIn/fadeOut}` | fenêtre Fondu / Fondu enchaîné — envoi vérifié |
| Détection de tempo | `detectTempo` | Pool + Éditeur d'échantillons |
| **Quantification MIDI réelle** | `quantizeMidi {trackIndex, gridBars}` | fenêtre Setup de quantize ▸ OK : la grille (1/1…1/64, triolets, pointée) est convertie en mesures et appliquée aux notes de la piste sélectionnée |
| Édition MIDI réelle (notes, transposition, vélocité, longueur) | `setMidiNotes`, `transposeMidi`, `storeMidiModifier`, `applyMidiModifier` | Éditeur de clavier, Transposer, Vélocité, Modificateurs MIDI — tout passe par le noyau, historisé et annulable |
| Éditeur logique / Input Transformer / Project LE | `storeLogicalRule`, `applyLogicalEdit`, `deleteLogicalRule` | règles stockées dans le projet, `lastLogicalTouched` publié |
| Quick Controls (8 emplacements persistés) | `setQuickControl`, `applyQuickControl` | reset des 8 affects confirmé un par un |
| **Journal des traitements réel** | `getProcessLog`, `setPerformanceLog`, `setPunchLog`, `clearProcessLog`, `exportProcessLog` | lignes {when, command, track, bars, ok, detail, offline, automation} ; export CSV natif |
| Statistiques et spectre réels | `getStatistics`, `getSpectrum`, `getPeaks` | crête/RMS/facteur de crête mesurés par le moteur |
| Performances (CPU, disque) réelles | `getPerformance`, `resetPerformancePeaks` | callback audio natif |
| Export du mixage (rendu réel) + annulation | rendu Engine.h, `cancelRender` | fenêtre Exportation du mixage |
| Mesureur maître + remise à zéro | `resetMeters` | Mixer |

### 1.3 MIDI matériel et synchronisation machine

| Fonction | Commandes réelles | Preuve |
|---|---|---|
| Entrées MIDI réelles (ouverture, monitoring) | `setMidiInput`, `refreshMidiInputs`, `getMidiDevices` | MIDI Device Manager, Moniteur MIDI (événements du callback natif) |
| **Sortie MIDI réelle** | `setMidiOutputDevice` | octets écrits sur le périphérique ; état publié `state.midiDevices` |
| **MMC réel** (play, stop, ff, rewind, record, pause, locate) | `machineControl` → `machineControlReal` | SysEx 0x7F…06 écrits sur la sortie ouverte ; octets hex + compteur publiés dans `state.mmc` ; sans sortie ouverte → échec réel annoncé |
| **Messages MIDI canal réels** (program change, CC) | `sendMidiMessage` → `sendMidiMessageReal`, `midiCC`, `midiNote` | refus réel si aucune sortie ouverte |

### 1.4 Médias, échanges et greffons

| Fonction | Commandes réelles | Preuve |
|---|---|---|
| Indexation RÉELLE d'un dossier Windows | `indexMediaFolder`, `chooseMediaFolder` | chaque fichier lu (durée, fréquence, canaux), liste bornée à 500 |
| Import réel de média | `importAudio`, `importMediaFile`, `importAudioData`, `importMidiData` | MediaBay, Pool, Import Medium |
| Gestion réelle des médias | `renameMedia`, `removeMedia`, `verifyMedia`, `revealMedia`, `emptyTrash` | Pool / Nettoyage — les événements qui référencent suivent |
| Export / import OMF **et** AAF réels | `exportOmf`, `importOmf` via `runHeavyExchange` (Main.cpp) | essences WAV rendues, timecode inclus ; AAF écriture annoncée non implémentée |
| Export XML Final Cut Pro | Main.cpp (échange natif) | timecode projet réel inclus |
| Scan VST3 réel + inventaire exporté | `scanPlugins`, `getPlugins`, `exportPluginList`, `addPluginFolder(Dialog)`, `removePluginFolder` | Informations sur les plug-ins : dossiers réellement analysés, XML écrit par dialogue natif |
| Éditeur de greffon natif | `openPluginEditor`, `pluginBrowser`, `setPluginProgram` | Instruments VST / Réglages de canal |
| Périphériques audio (pilote, tampon, latences, canaux) | `getAudioDevices`, `setAudioDevice`, `setAudioDeviceType`, `setAudioChannels`, `asioPanel`, `audioSettings` | Configuration des périphériques ; latences réelles publiées |
| Impression feuille de montage | `printSheet` (Main.cpp) | Feuille de pistes |

---

## 2. PARTIEL — une partie réelle, le reste annoncé honnêtement

| Domaine | Ce qui est réel | Ce qui manque (annoncé dans l'interface) |
|---|---|---|
| Synchronisation | Timecode projet, MMC locate, sorties MIDI | Émission/réception **MTC**, verrouillage du transport sur horloge externe, LTC |
| Automation | Lecture des courbes depuis l'état natif, Punch Log réel | Écriture de courbes depuis le panneau d'automation (A105) |
| Greffons | VST3 complet | **VST2 impossible** (JUCE 8 l'a abandonné — A19, aucune annonce VST2) ; compensation de délai du graphe à valider en audio réel (A24) |
| MediaBay / Loop / Sound Browser | Indexation réelle d'un dossier, import réel au double-clic | Les lignes affichées par défaut sont un **catalogue d'exemple** (mentionné dans la barre d'état de la fenêtre) ; bibliothèque persistante de médias, balises/attributs enregistrés dans le moteur |
| Modèle MIDI | Notes, transposition, vélocité persistés | CC / program change / sysex non persistés (A129) |
| Raccourcis | Affectations persistées dans le projet | Presets de jeux de commandes, **macros** non implémentés (A115) |
| Import Medium | Sélecteur de fichiers Windows réel, import moteur | Les options « copier / convertir / découper » locales ne sont pas encore transmises au moteur à l'import |
| Tests | 53 JS + 8 groupes C++ verts, CI Windows verte | Aucune preuve matérielle : seul le **test intégral Windows** tranchera (A74) |

---

## 3. INTERFACE SEULE — fenêtre présente, aucun effet moteur (dit à l'écran)

Ces fenêtres manipulent un état **local** (affichage, filtres, sélection) et le
disent. Aucune n'annonce une action moteur qu'elle n'exécute pas.

| Fenêtre | Comportement |
|---|---|
| Feuille de pistes | Mise en page locale (colonnes, pages, épaisseur de trait) ; l'impression passe par `printSheet` réel |
| Éditeur de parties audio | Bascules d'affichage locales (Solo Editor, Scrub, boucles, bordures) — libellées « interface » |
| Navigateur de projet | Arbre et filtres locaux ; l'ajout de piste est réel (`addTrack`) |
| Inspector Setup | Visibilité des sections de l'inspecteur (local) |
| Personnaliser les menus | Visibilité des entrées de menu (local) |
| Track Controls Settings | Choix des contrôles de piste affichés (local) |
| Statistiques (volet réglages) | Périmètre/étendue locaux ; la mesure elle-même est réelle (`getStatistics`) |
| Aide-mémoire | Document statique ; impression native réelle (`print`) |
| Fenêtre Vidéo | **Verrouillée** : « Vidéo non implémentée dans cette version (ajout prévu après le test final confirmé) » ; `setVideoEnabled` répond par l'erreur de verrouillage côté moteur |

## 4. NON IMPLÉMENTÉ — absent du moteur, annoncé explicitement à l'écran

Rien n'est simulé ; chaque fenêtre concernée affiche la mention « non
implémenté » avec la raison. Chaînes vérifiées par `tests/disponibilite.test.js`.

| Fonction | Fenêtre | Mention affichée |
|---|---|---|
| ReWire | ReWire | technologie abandonnée par Steinberg, aucune liaison implémentée |
| VST System Link | VST System Link | aucune liaison inter-application, aucun moteur |
| Télécommande Sony 9-pin (RS-422) | Machine Control | aucun pilote série, protocole non implémenté |
| Écriture AES31 | Export OMF/AAF | « aucun code d'écriture dans le moteur » |
| Presets de piste | Presets de piste | aucune création/application/stockage dans le moteur |
| Process Tempo / Tempo Record / transport sur carte de tempo | Éditeur de piste de tempo | affichage réel des événements ; réécriture du tempo non implémentée |
| Macros, Touch Collect Assistant | Commandes clavier | non implémentés |
| Routage surround | Surround Panner | aperçu local uniquement, aucun bus surround dans le moteur, mix stéréo |
| FX externes (envoi/retour matériel, compensation de délai) | Connexions VST ▸ FX externes | aucun envoi/retour matériel dans le moteur |
| Ajout/suppression de bus | Connexions VST ▸ Group/FX | les bus sont fixes (routage, nom, volume réels) |
| Presets de quantize personnalisés | Setup de quantize | aucun stockage de preset dans le moteur |
| Presets de configuration des périphériques, ajout/retrait de périphériques | Configuration des périphériques | annoncé « interface » |
| MTC / LTC / verrouillage externe | Synchronisation | non implémenté (voir §2) |
| Vidéo | Fenêtre Vidéo | verrouillée jusqu'au test final confirmé (décision utilisateur) |

---

## 5. Garde-fous automatisés (pérennité de l'audit)

1. **`tests/disponibilite.test.js` (11 tests)** — liste noire de 20 annonces
   inventées (ex. « Alpha Reverb Space », « OUT 15 / OUT 16 », « Nord Lead
   (externe) », « Synchronisation ASIO appliquée ») vérifiée absente des
   sources **et** du livrable ; chaque fenêtre réelle doit passer par
   `nativeChecked`/`nativeCheckedSay` avec sa commande moteur ; chaque fonction
   non implémentée doit porter sa mention explicite.
2. **`tests/verified-results.test.js` (8 tests fonctionnels)** — la réussite
   n'est annoncée que sur `commandResult {ok:true}` ; échec moteur = message
   réel affiché ; batch séquentiel avec arrêt sur échec ; moteur hors ligne =
   aucun faux succès.
3. **Noyau C++17 (8 groupes)** — round-trips `.alphaproj`, Control Room
   (écrêtage, refus de monitor inconnu), timecode (accepté/refusé), raccourcis
   (CRUD), tempo/signatures (7/8 accepté, 4/3 refusé), échecs sans effet.
4. **`tests/run.sh`** — reconstruit le livrable, vérifie la syntaxe de toutes
   les sources, compile et exécute le noyau, lance les 53 tests JS, contrôle la
   syntaxe JUCE 8 (`-Wall -Wextra -Werror`) et l'intégrité du HTML unique.

## 6. Ce qui reste ouvert (honnête)

- **Test intégral Windows par l'utilisateur** : audio ASIO réel, MIDI matériel,
  VST3 installés, WebView2 — seule étape capable de transformer « RÉEL (code) »
  en « validé ».
- Liste détaillée des bugs observés sur machine réelle (à produire pendant ce test).
- Points PARTIEL du §2 (MTC, automation écriture, CC persistés, options d'import).
- Vidéo : exclue tant que le test final n'est pas confirmé.
