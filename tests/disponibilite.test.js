'use strict';
/* =========================================================================
   AUDIT DE DISPONIBILITÉ (19/11) — ce qui est RÉEL doit être branché sur le
   moteur, ce qui ne l'est pas doit être annoncé comme tel.

   Trois familles de vérifications :
   1. aucune annonce de réussite inventée ne subsiste dans les sources ni dans
      le livrable reconstruit ;
   2. les fenêtres réellement disponibles envoient leurs commandes par le
      chemin VÉRIFIÉ (nativeChecked / nativeCheckedSay), et le moteur possède
      bien le traitement correspondant ;
   3. les fonctions non implémentées portent la mention explicite
      « non implémenté » — jamais un message laissant croire à un résultat.
   ========================================================================= */
const test = require('node:test');
const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');

const ROOT = path.resolve(__dirname, '..');
const read = (p) => fs.readFileSync(path.join(ROOT, p), 'utf8');

const ENGINE = read('Engines/ALPHA-Studio/Source/Engine.h');
const CORE = read('Engines/ALPHA-Studio/Source/AlphaProjectCore.h');
const MAIN = read('Source/Main.cpp');
const W1 = read('UI/AlphaStudio/src/windows.js');
const W2 = read('UI/AlphaStudio/src/windows2.js');
const W3 = read('UI/AlphaStudio/src/windows3.js');
const HTML = read('UI/AlphaStudio/alpha-studio.html');

/* ------------------------------------------------------------------ */
/* 1. Aucune réussite inventée ne subsiste                             */
/* ------------------------------------------------------------------ */
test('disponibilité — aucune annonce de réussite inventée (sources et livrable)', () => {
  const FAUX = [
    'horloge 48 000 Hz transmise',                  // VST System Link simulé
    'Application ReWire lancée',                     // ReWire simulé
    'MSG envoyé à',                                  // Machine Control simulé (protocole)
    '12 plug-ins, 3 codecs',                         // analyse de greffons inventée
    'Plugins_Alpha.xml',                             // export de liste inventé
    'Preset créé depuis la piste sélectionnée',      // preset de piste inventé
    'appliqué à la piste sélectionnée : inserts',    // application de preset inventée
    'Macro créée',                                   // macro inventée
    'Jeu de commandes stocké',                       // jeu de raccourcis inventé
    'Jeu de commandes enregistré sous le nom',       // fichier .xml inventé
    'Historique exporté comme traitement par lots',  // export d'historique inventé
    'les 10 dernières passes d’écriture sont listées', // Punch Log inventé
    'Touch Collect Assistant : arrondit',            // assistant inventé
    'Synchronisation enregistrée',                   // synchro externe inventée
    'Programme envoyé',                              // programme MIDI inventé
    'Alpha Reverb Space',                            // greffon fictif
    'OUT 15 / OUT 16',                               // affectations Control Room fictives
    'Sony 9-pin (Alpha)',                            // appareil de télécommande fictif
    'Nord Lead (externe)',                            // instrument externe fictif
    'Synchronisation ASIO appliquée',                 // synchro pilote inventée
    'Reset envoyé : tous les contrôleurs',            // reset MIDI inventé
    'Notes doublées retirées',                        // fusion de notes inventée
    'Modèle de piste exporté',                        // fichier .trackpreset inventé
    'deviennent indépendantes dans le projet natif',  // copie réelle inventée
    'est envoyée au contrôleur',                      // affectation Remote inventée
    'Démo_Alpha_01',                                  // projet récent fictif
    'Session_Mars_v3',                                // projet récent fictif
    'Montage_Pub_30s',                                // projet récent fictif
    'Maquette_Album_02'                               // projet récent fictif
  ];
  const APP = read('UI/AlphaStudio/src/app.js');
  const cibles = { 'windows.js': W1, 'windows2.js': W2, 'windows3.js': W3, 'app.js': APP, 'alpha-studio.html': HTML };
  for (const [nom, contenu] of Object.entries(cibles))
    for (const faux of FAUX)
      assert.ok(!contenu.includes(faux), `annonce inventée encore présente dans ${nom} : « ${faux} »`);
});

/* ------------------------------------------------------------------ */
/* 2. Fenêtres RÉELLES : commandes envoyées par le chemin vérifié       */
/* ------------------------------------------------------------------ */
test('disponibilité — Control Room : réglages réels envoyés et confirmés', () => {
  // la fenêtre envoie setControlRoom par le chemin vérifié, jamais en aveugle
  assert.match(W2, /nativeCheckedSay\('setControlRoom'/);
  assert.ok(!/nativeSend\('setControlRoom'/.test(W2), 'setControlRoom ne doit pas partir sans vérification');
  // le moteur applique réellement le chemin d'écoute (niveau, Dim, talkback, listen)
  assert.match(ENGINE, /double monitorGainDb\(\) const/);
  assert.match(ENGINE, /if \(cr\.dim\) db \+= cr\.dimDb;/);
  assert.match(ENGINE, /if \(cr\.talkback\) db \+= jlimit \(-60\.0, 0\.0, cr\.talkDb\)/);
  assert.match(ENGINE, /const bool listenOk = \(! listen\) \|\| trackIndex == listenIndex;/);
  assert.match(ENGINE, /master->setMono \(core\.state\.controlRoom\.mono\)/);
  // le noyau accepte, borne et valide tous les réglages
  assert.match(CORE, /if \(p\.has \("activeMonitor"\)\)/);
  assert.match(CORE, /Chemin d'écoute inconnu/);
  assert.match(CORE, /monCDb/);
  assert.match(CORE, /talkDb/);
});

test('disponibilité — Machine Control : MMC réellement écrit sur une sortie MIDI', () => {
  assert.match(W3, /nativeCheckedSay\('machineControl'/);
  assert.match(W3, /nativeCheckedSay\('setMidiOutputDevice'/);
  // sans sortie ouverte, l'interface n'envoie rien et l'annonce clairement
  assert.match(W3, /Aucune sortie MIDI ouverte : l’ordre/);
  // le moteur ouvre vraiment la sortie et écrit les octets SysEx MMC
  assert.match(ENGINE, /String machineControlReal \(const alpha::JsonValue& p\)/);
  assert.match(ENGINE, /MidiOutput::openDevice \(identifier\)/);
  assert.match(ENGINE, /midiOut->sendMessageNow \(MidiMessage::createSysExMessage \(payload, n\)\)/);
  assert.match(ENGINE, /Aucune sortie MIDI ouverte : l'ordre/);
  assert.match(ENGINE, /String sendMidiMessageReal \(const alpha::JsonValue& p\)/);
  assert.match(ENGINE, /midiOut->sendMessageNow \(MidiMessage \(bytes, twoBytes \? 2 : 3\)\)/);
  assert.match(ENGINE, /if \(cmd == "machineControl"\) return machineControlReal \(p\);/);
  assert.match(ENGINE, /if \(cmd == "sendMidiMessage"\) return sendMidiMessageReal \(p\);/);
  assert.match(ENGINE, /out\["messagesSent"\] = alpha::JsonValue \(\(double\) mmcSentCount\.load\(\)\);/);
});

test('disponibilité — journal réel des traitements (historique et Punch Log)', () => {
  // l'interface lit le journal publié par le moteur
  assert.match(W1, /nativeSend\('getProcessLog', \{ limit: 200 \}\)/);
  assert.match(W1, /nativeCheckedSay\('clearProcessLog'/);
  assert.match(W1, /nativeCheckedSay\('exportProcessLog'/);
  assert.match(W1, /deviceState\(\)\.punchLog/);
  assert.match(W1, /nativeCheckedSay\('setPunchLog'/);
  // le moteur journalise réellement chaque commande confirmée
  assert.match(ENGINE, /logCommand \(name, payloadText, error\.isEmpty\(\), commandDetail\);/);
  assert.match(ENGINE, /void logCommand \(const String& name, const String& payloadText, bool ok, const String& detail\)/);
  assert.match(ENGINE, /alpha::JsonValue processLogJson \(int limit, bool automationOnly\) const/);
  assert.match(ENGINE, /bool exportProcessLog \(const File& f, bool automationOnly\)/);
  assert.match(ENGINE, /j\["processLog"\] = processLogJson \(12, false\);/);
  assert.match(ENGINE, /j\["punchLog"\] = processLogJson \(punchLogEnabled \? punchLogEntries : 0, true\);/);
  // l'export passe par un véritable sélecteur puis une écriture réelle
  assert.match(MAIN, /command == "exportProcessLog"/);
  assert.match(MAIN, /eng\.exportProcessLog \(f, automationOnly\)/);
});

test('disponibilité — informations sur les greffons : analyse réelle et export réel', () => {
  assert.match(W3, /nativeCheckedSay\('scanPlugins'/);
  assert.match(W3, /nativeCheckedSay\('exportPluginList'/);
  assert.match(W3, /deviceState\(\)\.plugins/);
  assert.match(W3, /nativeCheckedSay\('setInsertBypass'/);
  assert.match(ENGINE, /bool exportPluginList \(const File& f\)/);
  assert.match(ENGINE, /out\["codecs"\] = codecs;/);
  assert.match(MAIN, /command == "exportPluginList"/);
  assert.match(MAIN, /eng\.exportPluginList \(f\)/);
});

test('disponibilité — OMF : la fenêtre déclenche le véritable échange de fichiers', () => {
  assert.match(W3, /nativeCheckedSay\('exportOmf'/);
  assert.match(W3, /nativeCheckedSay\('importOmf'/);
  assert.match(W3, /Choisissez le dossier de destination : le rendu réel des essences WAV démarre/);
  // le moteur rend réellement les essences et écrit le descripteur
  assert.match(ENGINE, /bool exportOmfPackage \(const File& dir, String& report\)/);
  assert.match(ENGINE, /OMFDescriptor\.xml/);
  assert.match(MAIN, /safe->runHeavyExchange \(kind, result\)/);
});

test('disponibilité — timecode projet réel (Synchronisation, export XML, MMC locate)', () => {
  assert.match(W3, /nativeCheckedSay\('setTimecode'/);
  assert.match(CORE, /static bool setTimecode \(ProjectState& s, const JsonValue& p, std::string& err\)/);
  assert.match(CORE, /Timecode invalide/);
  assert.match(CORE, /Images par seconde incompatibles/);
  assert.match(CORE, /\{ "setTimecode", "Timecode du projet", setTimecode \}/);
  // la cadence du projet est réellement utilisée par l'export XML Final Cut Pro
  assert.match(ENGINE, /const double fps = jlimit \(1\.0, 100\.0, core\.state\.info\.timecodeFps\);/);
  assert.match(ENGINE, /if \(cmd == "setTimecode"\)/);
});

test('disponibilité — tempo, signatures et raccourcis : écritures réelles vérifiées', () => {
  assert.match(W2, /nativeCheckedSay\('addTempoEvent'/);
  assert.match(W2, /nativeCheckedSay\('removeTempoEvent'/);
  assert.match(W2, /state\.tempoEvents|tempoEvents/g);
  assert.match(W2, /nativeChecked\('setKeyCommand'/);
  assert.match(W2, /nativeChecked\('removeKeyCommand'/);
  assert.match(W2, /nativeChecked\('resetKeyCommands'/);
  assert.match(CORE, /static bool removeKeyCommand \(ProjectState& s, const JsonValue& p, std::string& err\)/);
  assert.match(CORE, /\{ "removeKeyCommand", "Retirer un raccourci", removeKeyCommand \}/);
  assert.match(W3, /nativeCheckedSay\('addSignature'/);
  assert.match(W3, /nativeCheckedSay\('addTempoEvent'/);
});

test('disponibilité — périphériques MIDI : ports réels du système', () => {
  assert.match(W3, /nativeCheckedSay\('setMidiInput'/);
  assert.match(W3, /nativeCheckedSay\('setMidiOutputDevice'/);
  assert.match(W3, /nativeCheckedSay\('sendMidiMessage'/);
  assert.match(W3, /nativeCheckedSay\('refreshMidiInputs'/);
  assert.match(ENGINE, /out\["outputOpen"\] = alpha::JsonValue \(midiOut != nullptr\);/);
  assert.match(ENGINE, /void loadMidiOutputPref\(\)/);
  assert.match(ENGINE, /loadMidiOutputPref\(\);       \/\/ réouvre réellement la sortie MIDI mémorisée/);
});

/* ------------------------------------------------------------------ */
/* 3. Non implémenté : annoncé explicitement, jamais simulé            */
/* ------------------------------------------------------------------ */
test('disponibilité — fonctions non implémentées annoncées comme telles', () => {
  const MENTIONS = [
    [W3, /ReWire NON IMPLÉMENTÉ/],
    [W3, /VST System Link NON IMPLÉMENTÉ/],
    [W3, /Pilotage 9-pin \(RS-422\)', 'non implémenté/],
    [W3, /aucun code d’écriture dans le moteur/],
    [W3, /Presets de piste NON IMPLÉMENTÉS/],
    [W2, /Process Tempo : non implémenté/],
    [W2, /Tempo Record : non implémenté/],
    /* Le suivi de la carte de tempo est désormais RÉEL (cycle 2, demande 6) :
       Engine::tempoTick recalcule la position suivant bpmAt() pendant la
       lecture en mode piste, et les boutons Fixed/Track de l'éditeur de piste
       de tempo pilotent le moteur par envoi vérifié. La mention honnête
       « n'est pas implémenté » a donc été supprimée de l'interface — elle
       serait devenue un faux aveu. Vérification du réel à la place : */
    [W2, /nativeChecked\('setTrackTempo'/],
    [ENGINE, /void tempoTick\(\)/],
    [W3, /aucune entrée de timecode n’est implémentée dans le moteur/],
    [W2, /Macros NON IMPLÉMENTÉES|macros NON IMPLÉMENTÉES/],
    [W1, /Touch Collect Assistant : non implémenté/],
    [ENGINE, /Vidéo verrouillée/]
  ];
  for (const [contenu, re] of MENTIONS) assert.match(contenu, re);
  // le livrable reprend ces mentions explicites
  assert.ok(HTML.includes('non implémenté'), 'le livrable doit annoncer les fonctions non implémentées');
  assert.ok(HTML.includes('Vidéo verrouillée') || HTML.includes('verrouillée'), 'verrou vidéo annoncé');
});

test('disponibilité — livrable reconstruit avec les capacités réelles', () => {
  for (const commande of ['setControlRoom', 'machineControl', 'setMidiOutputDevice', 'sendMidiMessage',
    'getProcessLog', 'clearProcessLog', 'exportProcessLog', 'setPunchLog', 'exportPluginList',
    'scanPlugins', 'setInsertBypass', 'setTimecode', 'addTempoEvent', 'removeTempoEvent',
    'setKeyCommand', 'removeKeyCommand', 'resetKeyCommands', 'addSignature', 'exportOmf', 'importOmf'])
    assert.ok(HTML.includes(commande), `commande réelle absente du livrable : ${commande}`);
  assert.ok(HTML.length > 1000000, 'livrable reconstruit (taille cohérente)');
});

test('disponibilité — projets récents : commande openRecent réelle, menu dynamique', () => {
  const APP = read('UI/AlphaStudio/src/app.js');
  // le moteur charge réellement le projet récent (Engine.h)
  assert.match(ENGINE, /String openRecentReal/);
  assert.match(ENGINE, /cmd == "openRecent"/);
  // l'UI passe par l'envoi vérifié et régénère le menu depuis state.recents
  assert.match(APP, /sendChecked\('openRecent'/);
  assert.match(APP, /function recentItems\(\)/);
  assert.match(APP, /st\.recents/);
});

test('disponibilité — MIDI/Remote/warp : mentions non implémenté explicites (app.js)', () => {
  const APP = read('UI/AlphaStudio/src/app.js');
  for (const mention of [
    'Reset des contrôleurs MIDI : NON IMPLÉMENTÉ',
    'Supprimer les notes doublées : NON IMPLÉMENTÉ',
    'Quantifier les longueurs de notes : NON IMPLÉMENTÉ',
    'Legato : NON IMPLÉMENTÉ',
    'Exporter un modèle de piste : NON IMPLÉMENTÉ',
    'Rendre les copies indépendantes : NON IMPLÉMENTÉ',
    'Périphériques Remote / contrôleur tactile : NON IMPLÉMENTÉ',
    'Synchronisation externe : NON IMPLÉMENTÉE'
  ]) assert.ok(APP.includes(mention), 'mention manquante dans app.js : ' + mention);
});
