'use strict';
/* CORRECTIONS COMPLÉMENTAIRES DU POINT 1 (volet 5) — cohérence
   moteur ↔ pont ↔ interface pour l'architecture des pistes et des canaux.

   Vérifications RÉELLES exécutées ici (pont natif lancé dans un faux
   navigateur, source de l'interface analysée) :
     • la hiérarchie de dossiers publiée par le moteur est appliquée à
       l'affichage (parent / kids / open) et l'état replié survit au
       rafraîchissement suivant ;
     • les réparations structurelles du noyau (structureIssues) sont exposées
       à l'interface et ne sont JAMAIS renvoyées dans le projet ;
     • l'identité stable des bus (busId) survit à l'aller-retour UI ↔ moteur,
       et aucun champ vide n'est inventé pour un ancien projet sans identité ;
     • les nouvelles commandes (moveTrack, addBus, removeBus) passent par
       l'envoi VÉRIFIÉ : un échec du moteur n'est jamais présenté comme un
       succès ;
     • l'interface câble réellement les dossiers, le déplacement, la
       duplication et la suppression au moteur (plus de modification locale
       annoncée comme accomplie). */
const test = require('node:test');
const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const { createHarness } = require('./support/harness.js');

const ROOT = path.resolve(__dirname, '..');
const read = (p) => fs.readFileSync(path.join(ROOT, p), 'utf8');
const clone = (o) => JSON.parse(JSON.stringify(o));

const APP = read('UI/AlphaStudio/src/app.js');
const WIN = read('UI/AlphaStudio/src/windows.js');
const BRIDGE = read('UI/AlphaStudio/native-bridge.js');
const HTML = read('UI/AlphaStudio/alpha-studio.html');

function fx() {
  return {
    eqEnabled: false,
    eq: [
      { freq: 100, gainDb: 0, q: 0.707, enabled: true, lowShelf: true, highShelf: false },
      { freq: 500, gainDb: 0, q: 0.707, enabled: true, lowShelf: false, highShelf: false },
      { freq: 2400, gainDb: 0, q: 0.707, enabled: true, lowShelf: false, highShelf: false },
      { freq: 8000, gainDb: 0, q: 0.707, enabled: true, lowShelf: false, highShelf: true }
    ],
    dynamics: { thresholdDb: -18, ratio: 3, attackMs: 5, releaseMs: 80, makeupDb: 0, enabled: false }
  };
}

function baseTrack(i, over) {
  return Object.assign({
    id: 'native_' + i,
    name: 'Piste ' + i,
    colour: '#4f7fa8',
    volumeDb: -6, pan: 0, mute: false, solo: false, arm: false, instrument: false,
    bus: 0, sendDb: 0, fx: fx(), clips: [], midiNotes: [], automation: [],
    channelType: 'audio', mono: false, phaseInvert: false, outputDevice: '',
    midiChannel: 1, inputChannel: 0, sends: [], inserts: [], quickControls: [],
    height: 64, visible: true, frozen: false, locked: false,
    transposeSemitones: 0, delaySamples: 0, outputChannel: 0
  }, over || {});
}

/* Projet publié par le moteur : un dossier réel avec deux enfants, un Groupe
   et un FX, et quatre bus à identité stable. */
function makeSnapshot(over) {
  const snap = {
    schema: 2, format: 'ALPHAPROJ', name: 'Test architecture POINT 1',
    createdUtc: '', modifiedUtc: '', bpm: 120, masterDb: 0,
    looping: false, metronome: false, loopStartBars: 1, loopEndBars: 9,
    punchEnabled: false, punchInBars: 1, punchInEnabled: false, punchOutBars: 9, punchOutEnabled: false,
    precountBars: 1, latencyMs: 0,
    tracks: [
      baseTrack(0, { id: 'native_20', name: ' couplets', kind: 'folder', channelType: 'folder' }),
      baseTrack(1, { id: 'native_21', name: 'VOIX LEAD', parent: 'native_20', busId: 'bus-b', bus: 1, height: 88 }),
      baseTrack(2, { id: 'native_22', name: 'GUITARE', parent: 'native_20', busId: 'bus-b', bus: 1,
        outputTrackId: 'native_23', outputDevice: 'Sous-mix Voix',
        sends: [{ bus: 2, busId: 'bus-c', db: -6, preFader: true, enabled: true, targetTrack: 3, targetId: 'native_24' }] }),
      baseTrack(3, { id: 'native_23', name: 'Sous-mix Voix', kind: 'group', channelType: 'group', busId: 'bus-a', bus: 0 }),
      baseTrack(4, { id: 'native_24', name: 'FX Réverb', kind: 'fx', channelType: 'fx', busId: 'bus-d', bus: 3 })
    ],
    buses: [
      { id: 'bus-a', index: 0, name: 'Bus A', volumeDb: 0, pan: 0, mute: false, solo: false, mono: false, channelType: 'group', outputDevice: 'Sortie principale', outputChannel: 0, sends: [], inserts: [] },
      { id: 'bus-b', index: 1, name: 'Bus B', volumeDb: 0, pan: 0, mute: false, solo: false, mono: false, channelType: 'group', outputDevice: 'Sortie principale', outputChannel: 0, sends: [], inserts: [] },
      { id: 'bus-c', index: 2, name: 'Bus C', volumeDb: 0, pan: 0, mute: false, solo: false, mono: false, channelType: 'group', outputDevice: 'Sortie principale', outputChannel: 0, sends: [], inserts: [] },
      { id: 'bus-d', index: 3, name: 'Bus D', volumeDb: 0, pan: 0, mute: false, solo: false, mono: false, channelType: 'fx', outputDevice: 'Sortie principale', outputChannel: 0, sends: [], inserts: [] }
    ],
    markers: [], media: [], templates: [], preferences: {}, controlRoom: {},
    positionBars: 1, playing: false, recording: false,
    sampleRate: 48000, device: 'Carte simulée', status: 'Moteur POINT 1 prêt',
    projectPath: '', autosavePath: '', projectLengthBars: 84,
    history: [], historyCount: 0, historyIndex: 0, canUndo: false, canRedo: false, dirty: false,
    routingIssues: [], structureIssues: [],
    videoEnabled: false, videoPolicy: 'after_final_confirmed_test'
  };
  return Object.assign(snap, over || {});
}

async function ready(over) {
  const h = createHarness({ nativeBridge: true });
  h.runTimers(0);
  assert.equal(h.native.calls[0].name, 'getState');
  const snapshot = makeSnapshot(over);
  h.native.completeNative(snapshot);
  for (let k = 0; k < 6; k++) await h.flush();
  return { h, snapshot };
}

const rows = (h) => h.A.TRACKS.slice(4);
const rowById = (h, id) => rows(h).filter((t) => t.id === id)[0];

/* ------------------------------------------------------------------ 1 */
test('p1cx1 — dossiers du moteur appliqués à l’affichage (parent / kids / open)', async () => {
  const { h } = await ready();
  const r = rows(h);
  assert.equal(r.length, 5);
  const folder = rowById(h, 'native_20');
  assert.ok(folder, 'le dossier publié par le moteur doit apparaître dans la liste');
  assert.equal(folder.kind, 'folder');
  assert.equal(folder.channelType, 'folder');
  assert.equal(folder.open, true, 'un dossier publié est ouvert par défaut');
  // Les enfants sont listés dans l'ordre réel du projet (puces d'un dossier replié).
  assert.equal(JSON.stringify(folder.kids), JSON.stringify(['native_21', 'native_22']));
  // L'appartenance réelle est publiée sur les DEUX propriétés lues par l'UI.
  ['native_21', 'native_22'].forEach((id) => {
    const t = rowById(h, id);
    assert.equal(t.parent, 'native_20', 'parent (lu par visibleTracks/renderTracks)');
    assert.equal(t.parentId, 'native_20', 'parentId (copie publiée)');
    assert.equal(t.open, undefined, 'une piste n’a pas d’état ouvert/replié');
  });
  // Le type des canaux n'est pas dégradé par le câblage des dossiers.
  assert.equal(rowById(h, 'native_23').kind, 'group');
  assert.equal(rowById(h, 'native_24').kind, 'fx');
  // Représentation : une ligne de dossier reste fine (convention de
  // l'interface) même si le projet mémorise une hauteur ; un canal qui porte
  // des événements prend la hauteur réelle du projet.
  assert.equal(folder.h, 26, 'un dossier est une ligne fine');
  assert.equal(rowById(h, 'native_21').h, 88, 'la hauteur mémorisée du projet est respectée');
  assert.equal(rowById(h, 'native_22').h, 64, 'hauteur par défaut d’un canal à événements');
});

/* ------------------------------------------------------------------ 2 */
test('p1cx2 — état ouvert/replié d’un dossier conservé entre deux publications', async () => {
  const { h } = await ready();
  // L'utilisateur replie le dossier dans l'interface.
  rowById(h, 'native_20').open = false;
  // Le moteur republie l'état (un réglage a changé : la signature diffère).
  const next = makeSnapshot();
  next.tracks[1].volumeDb = -3.5;
  h.window.ALPHA_NATIVE.requestState();
  h.native.completeNative(next);
  for (let k = 0; k < 6; k++) await h.flush();
  assert.equal(rowById(h, 'native_20').open, false, 'le dossier reste replié après rafraîchissement');
  assert.equal(JSON.stringify(rowById(h, 'native_20').kids), JSON.stringify(['native_21', 'native_22']));
  // Puis il le rouvre : l'état suit, sans être réinventé à chaque publication.
  rowById(h, 'native_20').open = true;
  const next2 = makeSnapshot();
  next2.tracks[1].volumeDb = -9;
  h.window.ALPHA_NATIVE.requestState();
  h.native.completeNative(next2);
  for (let k = 0; k < 6; k++) await h.flush();
  assert.equal(rowById(h, 'native_20').open, true);
});

/* ------------------------------------------------------------------ 3 */
test('p1cx3 — réparations structurelles exposées à l’UI, jamais renvoyées dans le projet', async () => {
  const note1 = 'Hiérarchie réparée : « GUITARE » a perdu son appartenance à « VOIX LEAD » (cycle de dossiers).';
  const note2 = 'Bus bus-x disparu : « VOIX LEAD » réaffectée au bus « Bus A ».';
  const { h } = await ready({ structureIssues: [note1, note2], routingIssues: ['Connexion refusée : sortie 7-8 indisponible'] });
  assert.equal(JSON.stringify(h.A.state.structureIssues), JSON.stringify([note1, note2]),
    'les réparations du noyau doivent être publiées à l’interface');
  assert.equal(JSON.stringify(h.A.state.routingIssues),
    JSON.stringify(['Connexion refusée : sortie 7-8 indisponible']));
  // Un commit d'interface renvoie le projet SANS les notes (elles ne sont pas
  // des données de projet) et SANS écraser la hiérarchie réelle.
  rows(h)[1].db = -4.2;                       // édition réelle d'un fader
  h.document.dispatchEvent({ type: 'change', target: { closest: () => null } });
  h.runTimers(60);
  const reps = h.native.calls.filter((c) => c.name === 'replaceState');
  assert.ok(reps.length >= 1, 'un commit d’interface doit partir');
  const st = reps[reps.length - 1].data.state;
  assert.equal('structureIssues' in st, false, 'structureIssues n’appartient pas au projet');
  assert.equal('routingIssues' in st, false, 'routingIssues n’appartient pas au projet');
  assert.equal(st.tracks[1].parent, 'native_20', 'l’appartenance réelle est restituée au moteur');
  assert.equal(st.tracks[2].parent, 'native_20');
  assert.equal(st.tracks[0].channelType, 'folder');
  assert.equal(st.tracks[1].volumeDb, -4.2, 'l’édition de l’interface est bien transmise');
});

/* ------------------------------------------------------------------ 4 */
test('p1cx4 — identité stable des bus conservée à l’aller-retour (et jamais inventée)', async () => {
  const { h } = await ready();
  rows(h)[2].db = -7.5;                       // édition réelle → commit d'interface
  h.document.dispatchEvent({ type: 'change', target: { closest: () => null } });
  h.runTimers(60);
  const reps = h.native.calls.filter((c) => c.name === 'replaceState');
  assert.ok(reps.length >= 1);
  const st = reps[reps.length - 1].data.state;
  // Pistes : l'identité du bus fait foi, l'indice n'est qu'un cache.
  assert.equal(st.tracks[1].busId, 'bus-b');
  assert.equal(st.tracks[1].bus, 1);
  assert.equal(st.tracks[3].busId, 'bus-a');
  assert.equal(st.tracks[4].busId, 'bus-d');
  // Départs auxiliaires : cible ET bus par identité stable.
  assert.equal(st.tracks[2].sends[0].busId, 'bus-c');
  assert.equal(st.tracks[2].sends[0].targetId, 'native_24');
  assert.equal(st.tracks[2].outputTrackId, 'native_23');
  // Les bus du projet conservent leur identifiant (pass-through). Comparaison
  // par JSON : les objets viennent du contexte vm (prototypes d'un autre realm).
  assert.equal(JSON.stringify(st.buses.map((b) => b.id)),
    JSON.stringify(['bus-a', 'bus-b', 'bus-c', 'bus-d']));

  // Ancien projet SANS identité de bus : aucun champ vide n'est inventé (sinon
  // replaceState écraserait l'identité réelle déjà présente dans le modèle).
  const h2 = createHarness({ nativeBridge: true });
  h2.runTimers(0);
  const old = makeSnapshot();
  old.tracks.forEach((t) => { delete t.busId; (t.sends || []).forEach((sd) => { delete sd.busId; }); });
  old.buses.forEach((b) => { delete b.id; });
  h2.native.completeNative(old);
  for (let k = 0; k < 6; k++) await h2.flush();
  h2.A.TRACKS.slice(4)[1].db = -2.5;          // édition réelle → commit d'interface
  h2.document.dispatchEvent({ type: 'change', target: { closest: () => null } });
  h2.runTimers(60);
  const reps2 = h2.native.calls.filter((c) => c.name === 'replaceState');
  assert.ok(reps2.length >= 1);
  const st2 = reps2[reps2.length - 1].data.state;
  assert.equal('busId' in st2.tracks[1], false, 'aucun busId vide inventé sur une piste');
  assert.equal('busId' in st2.tracks[2].sends[0], false, 'aucun busId vide inventé sur un départ');
  assert.equal(st2.tracks[1].bus, 1, 'l’indice de bus reste transmis pour les anciens projets');
});

/* ------------------------------------------------------------------ 5 */
test('p1cx5 — moveTrack / addBus / removeBus passent par l’envoi VÉRIFIÉ', async () => {
  const { h } = await ready();
  assert.equal(typeof h.A.nativeMoveTrack, 'function');
  assert.equal(typeof h.A.nativeAddBus, 'function');
  assert.equal(typeof h.A.nativeRemoveBus, 'function');
  // Les trois commandes exigent une confirmation du moteur (commandResult) :
  // aucune n'est en envoi simple.
  assert.match(BRIDGE, /moveTrack: 1, addBus: 1, removeBus: 1,/);

  const { snapshot } = { snapshot: makeSnapshot() };
  const answer = (command, ok, error, detail) => {
    const snap = clone(snapshot);
    snap.commandResult = { seq: 7, command: command, ok: ok, error: error || '', detail: detail || '', status: '' };
    return snap;
  };

  // 1. Déplacement REFUSÉ par le moteur (cycle de dossiers) : l'échec réel
  //    remonte tel quel, rien n'est présenté comme accompli.
  const moved = h.A.nativeMoveTrack(0, { toIndex: 3 });
  assert.equal(h.native.calls[h.native.calls.length - 1].name, 'moveTrack');
  assert.equal(h.native.calls[h.native.calls.length - 1].data.index, 0);
  assert.equal(h.native.calls[h.native.calls.length - 1].data.toIndex, 3);
  h.native.completeNative(answer('moveTrack', false, 'Appartenance refusée : « couplets » est un descendant de « VOIX LEAD » — le déplacement créerait un cycle de dossiers'));
  const r1 = await moved;
  await h.flush();
  assert.equal(r1.ok, false);
  assert.match(r1.error, /cycle de dossiers/);

  // 2. Déplacement ACCEPTÉ : confirmation explicite du moteur.
  const moved2 = h.A.nativeMoveTrack(1, { toIndex: 0 });
  h.native.completeNative(answer('moveTrack', true, '', 'Piste déplacée'));
  const r1b = await moved2;
  await h.flush();
  assert.equal(r1b.ok, true);
  assert.equal(r1b.detail, 'Piste déplacée');

  // 3. Création d'un bus : commande vérifiée, identité stable publiée ensuite.
  const added = h.A.nativeAddBus({ name: 'Bus E' });
  assert.equal(h.native.calls[h.native.calls.length - 1].name, 'addBus');
  assert.equal(h.native.calls[h.native.calls.length - 1].data.name, 'Bus E');
  h.native.completeNative(answer('addBus', true, '', 'Bus créé'));
  const r2 = await added;
  await h.flush();
  assert.equal(r2.ok, true);

  // 4. Suppression d'un bus par identité stable.
  const removed = h.A.nativeRemoveBus({ busId: 'bus-d' });
  assert.equal(h.native.calls[h.native.calls.length - 1].name, 'removeBus');
  assert.equal(h.native.calls[h.native.calls.length - 1].data.busId, 'bus-d');
  h.native.completeNative(answer('removeBus', true, '', '1 référence(s) réaffectée(s)'));
  const r3 = await removed;
  await h.flush();
  assert.equal(r3.ok, true);

  // 5. Suppression refusée (bus introuvable) : l'erreur du moteur est rendue.
  const removed2 = h.A.nativeRemoveBus({ busId: 'bus-inexistant' });
  h.native.completeNative(answer('removeBus', false, 'Suppression refusée : bus introuvable (id bus-inexistant)'));
  const r4 = await removed2;
  await h.flush();
  assert.equal(r4.ok, false);
  assert.match(r4.error, /bus introuvable/);
});

/* ------------------------------------------------------------------ 6 */
test('p1cx6 — interface : dossiers, déplacement, duplication et suppression câblés au moteur', () => {
  // Hiérarchie de dossiers opérable depuis l'interface (menus de piste).
  assert.match(APP, /trackToFolder: \(arg\) =>/, 'action de rangement dans un dossier absente');
  assert.match(APP, /nativeCheckedSay\('setTrackRouting', \{ index: idxNat, parent: folder \}/,
    'le rangement d’une piste doit passer par la commande vérifiée du moteur');
  assert.match(APP, /Ranger dans un dossier/, 'le menu de piste doit proposer le rangement dans un dossier');
  assert.match(APP, /Ouvrir \/ fermer le dossier/, 'le menu de dossier doit conserver l’ouverture/fermeture');

  // Déplacement RÉEL d'une piste (position) par la commande validée du modèle.
  assert.match(APP, /moveTrackBy: \(id, delta\) =>/, 'action de déplacement absente');
  assert.match(APP, /nativeCheckedSay\('moveTrack', \{ index: from, toIndex: to \}/,
    'le déplacement doit passer par moveTrack (position + sous-arbre)');
  assert.match(APP, /moveTrackUp: \(id\) => ACTIONS\.moveTrackBy\(id, -1\)/);
  assert.match(APP, /moveTrackDown: \(id\) => ACTIONS\.moveTrackBy\(id, 1\)/);
  assert.match(APP, /Monter la piste/);
  assert.match(APP, /Descendre la piste/);

  // Duplication et suppression ne sont plus de simples modifications locales
  // annoncées comme accomplies : elles passent par le moteur quand il est en ligne.
  assert.match(APP, /dupTrack: \(id\) => \{[\s\S]{0,1400}?nativeCheckedSay\('duplicateTrack', \{ index: idxNat \}/,
    'la duplication doit être confirmée par le moteur');
  assert.match(APP, /delTrack: \(id\) => \{[\s\S]{0,1400}?nativeCheckedSay\('removeTrack', \{ index: idxNat \}/,
    'la suppression doit être confirmée par le moteur (nettoyage des références)');

  // Une référence de dossier invalide ne masque plus définitivement une piste.
  const vis = APP.match(/function visibleTracks\(\)[\s\S]{0,1200}?\n {2}\}/);
  assert.ok(vis, 'visibleTracks introuvable');
  assert.match(vis[0], /const folder = trackById\(t\.parent\);/);
  assert.match(vis[0], /return !folder \|\| folder\.open !== false;/);
  assert.ok(!/!t\.parent \|\| \(trackById\(t\.parent\) && trackById\(t\.parent\)\.open\)/.test(APP),
    'l’ancien filtre (piste masquée si le dossier est introuvable) doit avoir disparu');
});

/* ------------------------------------------------------------------ 7 */
test('p1cx7 — fenêtres : bus visés par identité stable, création et suppression réelles', () => {
  // Destination d'un canal vers un bus : par ID stable, plus par nom.
  assert.match(WIN, /bid \? \{ index: ti, busId: bid, outputTrackId: '' \}/,
    'le menu de destination doit viser le bus par identifiant stable');
  assert.ok(!/setTrackRouting', \{ index: ti, outputDevice: String\(bb\.name/.test(WIN),
    'l’ancien routage de bus par NOM doit avoir disparu');
  // Réglage, renommage et routage d'un bus par identité stable.
  assert.match(WIN, /nativeCheckedSay\('setBus',\n\s*Object\.assign\(bid \? \{ busId: bid \} : \{ index: st\.sel \}/);
  assert.match(WIN, /Object\.assign\(bid \? \{ busId: bid \} : \{ index: i \}, \{ outputChannel: nextCh/);
  // Création et suppression RÉELLES (annoncées « non implémentées » avant).
  assert.match(WIN, /nativeCheckedSay\('addBus', \{ name: 'Bus ' \+ String\.fromCharCode/);
  assert.match(WIN, /nativeCheckedSay\('removeBus', \{ busId: bid \}/);
  assert.ok(!/Ajouter un bus : non implémenté/.test(WIN),
    'l’ajout de bus est réel : l’annonce « non implémenté » doit avoir disparu');
  assert.ok(!/bus sont fixes \(aucun ajout\/suppression dans le moteur\)/.test(WIN),
    'la note « bus fixes » doit avoir disparu');
  // Départs auxiliaires : cible et bus transmis par identité stable.
  assert.match(WIN, /if \(tid\) patch\.targetId = tid; else patch\.targetTrack = tgt >= 0 \? tgt : -1;/);
  assert.match(WIN, /if \(bid\) patch\.busId = bid;/);
  // Contrôle de structure : références réelles vérifiées, réparations rappelées.
  assert.match(WIN, /structure incohérente détectée/i);
  assert.match(WIN, /structureIssues/);
});

/* ------------------------------------------------------------------ p1cx9 */
test('p1cx9 — les 12 types publiés 1:1 et représentés individuellement', async () => {
  // Un projet contenant les 12 types de canaux du modèle.
  const TYPES = [
    ['audio', 'AUDIO'], ['instrument', 'INSTRUMENT'], ['midi', 'MIDI'],
    ['group', 'GROUPE'], ['fx', 'FX'], ['folder', 'DOSSIER'],
    ['marker', 'MARQUEURS'], ['tempo', 'TEMPO'], ['arrange', 'ARRANGEUR'],
    ['ruler', 'RÈGLE'], ['video', 'VIDÉO'], ['automation', 'AUTOMATION']
  ];
  const snap = makeSnapshot();
  snap.tracks = TYPES.map(([kind, name], i) => baseTrack(i, {
    id: 'native_1' + i, name: name, kind: kind, channelType: kind, height: 70
  }));
  const h = createHarness({ nativeBridge: true });
  h.runTimers(0);
  h.native.completeNative(snap);
  for (let k = 0; k < 6; k++) await h.flush();
  const r = rows(h);
  assert.equal(r.length, 12, 'les 12 types sont publiés 1:1 (aucune exclusion)');
  assert.equal(JSON.stringify(r.map((t) => t.kind)), JSON.stringify(TYPES.map((e) => e[0])));
  assert.equal(JSON.stringify(r.map((t) => t.channelType)), JSON.stringify(TYPES.map((e) => e[0])));
  assert.equal(JSON.stringify(r.map((t) => t.id)),
    JSON.stringify(TYPES.map((x, i) => 'native_1' + i)), 'identifiants uniques conservés');
  // Représentation par type : voies d'organisation/timeline fines, canaux à
  // événements à la hauteur mémorisée dans le projet.
  const heightOf = (kind) => r.filter((t) => t.kind === kind)[0].h;
  assert.equal(heightOf('folder'), 26);
  assert.equal(heightOf('marker'), 26);
  assert.equal(heightOf('tempo'), 26);
  assert.equal(heightOf('ruler'), 22);
  assert.equal(heightOf('arrange'), 30);
  ['audio', 'instrument', 'midi', 'group', 'fx', 'video', 'automation'].forEach((k) =>
    assert.equal(heightOf(k), 70, 'hauteur réelle du projet pour le type « ' + k + ' »'));
  // Aucun type ne disparaît au retour vers le moteur (commit d'interface).
  h.A.TRACKS.slice(4)[0].db = -11;
  h.document.dispatchEvent({ type: 'change', target: { closest: () => null } });
  h.runTimers(60);
  const reps = h.native.calls.filter((c) => c.name === 'replaceState');
  assert.ok(reps.length >= 1);
  const st = reps[reps.length - 1].data.state;
  assert.equal(st.tracks.length, 12);
  assert.equal(JSON.stringify(st.tracks.map((t) => t.channelType)),
    JSON.stringify(TYPES.map((e) => e[0])));
  assert.equal(st.tracks[0].volumeDb, -11, 'l’édition est transmise');
});

/* ------------------------------------------------------------------ p1cx8 */
test('p1cx8 — pont : hiérarchie et identité publiées, bundle à jour', () => {
  // Le pont publie la hiérarchie réelle (pas seulement une copie locale).
  assert.match(BRIDGE, /parent: parentId,/, 'le pont doit publier « parent » (lu par visibleTracks)');
  assert.match(BRIDGE, /row\.kids = nativeTracks\.filter\(\(o\) => o\.parent === row\.id\)\.map\(\(o\) => o\.id\);/);
  assert.match(BRIDGE, /openByFolder/, 'l’état ouvert/replié doit être conservé par identifiant');
  assert.match(BRIDGE, /'structureIssues'/, 'structureIssues doit être exclu des données de projet renvoyées');
  assert.match(BRIDGE, /A\.state\.structureIssues = structureIssues;/);
  assert.match(BRIDGE, /channelType: t\.channelType, kind: t\.kind, parent: t\.parent,/,
    'la signature d’état doit inclure type, appartenance et routage (sinon aucun rafraîchissement)');
  // Le livrable regroupé n'est pas périmé : il contient les nouveaux câblages.
  ['trackToFolder', 'nativeMoveTrack', 'nativeAddBus', 'nativeRemoveBus',
    'structureIssues', 'openByFolder', 'data-cdelbus'].forEach((k) =>
    assert.ok(HTML.includes(k), 'bundle alpha-studio.html périmé : « ' + k + ' » absent (lancer build.py)'));
});

/* ------------------------------------------------------------------ p1cx10 */
test('p1cx10 — création des canaux : les 12 types réellement transmis depuis les menus', async () => {
  const { h, snapshot } = await ready();
  // Le pont transmet le type choisi pour les 12 types du modèle (aucune
  // dégradation en audio/group, aucune perte du format choisi).
  const TYPES = ['audio', 'midi', 'instrument', 'group', 'fx', 'folder',
    'marker', 'tempo', 'arrange', 'ruler', 'video', 'automation'];
  TYPES.forEach((kind) => h.A.ACTIONS.addTrack(kind));
  const sent = h.native.calls.filter((c) => c.name === 'addTrack');
  assert.equal(sent.length, TYPES.length, 'une commande addTrack par type demandé');
  assert.equal(JSON.stringify(sent.map((c) => c.data.channelType)), JSON.stringify(TYPES),
    'channelType transmis tel quel pour les 12 types');
  assert.ok(sent.every((c) => typeof c.data.name === 'string' && c.data.name.length > 0),
    'chaque canal est créé avec un nom');
  const answer = clone(snapshot);
  answer.commandResult = { seq: 21, command: 'addTrack', ok: true, error: '', detail: '', status: '' };
  h.native.completeNative(answer);
  await h.flush();

  // Menus de l'interface : le type choisi est TRANSMIS (défaut réel corrigé :
  // les entrées « Ajouter une piste » de la zone de montage n'avaient aucun
  // argument, donc Audio/MIDI/Instrument/Dossier/Groupe créaient tous une
  // piste audio, et « FX » ouvrait le navigateur de greffons).
  TYPES.forEach((kind) =>
    assert.ok(APP.includes("{ t: '" + (kind === 'fx' ? 'Canal FX' : kind) + "', act: 'addTrack', a: '" + kind + "' }") ||
      APP.includes("act: 'addTrack', a: '" + kind + "'"),
      'l’entrée de menu du type « ' + kind + ' » doit transmettre son type'));
  assert.ok(!/\{ t: 'Groupe', act: 'addTrack' \}/.test(APP),
    'les entrées de menu sans argument (type perdu) doivent avoir disparu');
  assert.ok(!/\{ t: 'FX', act: 'addFX' \}/.test(APP),
    '« FX » ne doit plus ouvrir le navigateur de greffons au lieu de créer un canal FX');

  // Canal FX : création réelle en stéréo, formats non implémentés annoncés
  // comme tels (aucun succès simulé, rien de créé).
  assert.match(APP, /addFxChannel: \(fmt\) => \{/);
  assert.match(APP, /ACTIONS\.addTrack\('fx'\);/);
  assert.match(APP, /non impl\\u00e9ment\\u00e9 \\u2014 le moteur ne ' \+/);
  assert.match(APP, /mi\('Mono', '', 'addFxChannel', 'mono'\)/);
  assert.match(APP, /mi\('Surround 5\.1', '', 'addFxChannel', 'surround'\)/);
  // Le navigateur de greffons reste disponible, mais sous son vrai intitulé.
  assert.match(APP, /mi\('Affecter un greffon \\u00e0 la piste s\\u00e9lectionn\\u00e9e\\u2026', '', 'addFX'\)/);
});

/* ------------------------------------------------------------------ p1cx11 */
async function readyWithClips() {
  const snap = makeSnapshot();
  snap.tracks[1].clips = [{ id: 'clip_21', name: 'Voix prise 1', media: 'Media/voix.wav', startBars: 1, lengthBars: 4 }];
  snap.tracks[2].clips = [{ id: 'clip_22', name: 'Guitare prise 1', media: 'Media/guitare.wav', startBars: 5, lengthBars: 8 }];
  return ready({ tracks: snap.tracks });
}

test('p1cx11 — commit d’interface apparié par identité : aucune propriété versée sur un autre canal', async () => {
  const { h } = await readyWithClips();
  // Réorganisation réelle de la liste affichée (ordre inverse de l’instantané) :
  // c’est le cas d’un déplacement accepté par le moteur et pas encore republié,
  // ou d’un tri local de la liste.
  const ordre = ['native_24', 'native_23', 'native_22', 'native_21', 'native_20'];
  const reordered = ordre.map((id) => rowById(h, id));
  assert.equal(reordered.length, 5);
  h.A.TRACKS.splice(4, h.A.TRACKS.length - 4, ...reordered);
  rows(h)[2].db = -9.5;                       // édition sur GUITARE (native_22)
  h.document.dispatchEvent({ type: 'change', target: { closest: () => null } });
  h.runTimers(60);
  const reps = h.native.calls.filter((c) => c.name === 'replaceState');
  assert.ok(reps.length >= 1, 'un commit d’interface doit partir');
  const st = reps[reps.length - 1].data.state;
  assert.equal(st.tracks.length, 5, 'les 5 canaux du projet, et aucun autre');
  assert.equal(JSON.stringify(st.tracks.map((t) => t.id)), JSON.stringify(ordre),
    'l’ordre de l’interface est transmis avec l’identité de CHAQUE canal');
  const byId = Object.create(null);
  st.tracks.forEach((t) => { byId[t.id] = t; });
  // Chaque canal garde SES propriétés structurelles, jamais celles du même rang.
  assert.equal(byId['native_20'].channelType, 'folder');
  assert.equal(byId['native_23'].channelType, 'group');
  assert.equal(byId['native_24'].channelType, 'fx');
  assert.equal(byId['native_20'].name, ' couplets', 'le nom du dossier suit son canal');
  assert.equal(byId['native_21'].name, 'VOIX LEAD');
  assert.equal(byId['native_22'].name, 'GUITARE');
  assert.equal(byId['native_21'].parent, 'native_20');
  assert.equal(byId['native_22'].parent, 'native_20');
  assert.equal(byId['native_21'].busId, 'bus-b');
  assert.equal(byId['native_22'].busId, 'bus-b');
  assert.equal(byId['native_23'].busId, 'bus-a');
  assert.equal(byId['native_24'].busId, 'bus-d');
  assert.equal(byId['native_22'].outputTrackId, 'native_23');
  assert.equal(byId['native_21'].height, 88, 'la hauteur mémorisée suit SON canal');
  assert.equal(byId['native_22'].sends.length, 1);
  assert.equal(byId['native_22'].sends[0].targetId, 'native_24');
  assert.equal(byId['native_22'].sends[0].busId, 'bus-c');
  assert.equal(byId['native_21'].sends.length, 0, 'les départs d’un autre canal ne sont pas versés ici');
  // L’édition atteint SON canal, pas celui qui occupe le même rang.
  assert.equal(byId['native_22'].volumeDb, -9.5);
  assert.notEqual(byId['native_21'].volumeDb, -9.5);
  assert.notEqual(byId['native_24'].volumeDb, -9.5);
  // Événements rattachés à la piste dont ils portent l’identifiant.
  assert.equal(JSON.stringify((byId['native_21'].clips || []).map((c) => c.id)), JSON.stringify(['clip_21']));
  assert.equal(JSON.stringify((byId['native_22'].clips || []).map((c) => c.id)), JSON.stringify(['clip_22']));
  assert.equal((byId['native_20'].clips || []).length, 0);
  assert.equal((byId['native_24'].clips || []).length, 0);

  // Projet vide : la ligne d’affichage « Aucune piste » ne doit créer AUCUN
  // canal fantôme dans le projet (avant : un canal « native_0 » nommé
  // « Aucune piste » était envoyé au moteur à la première édition).
  const h2 = createHarness({ nativeBridge: true });
  h2.runTimers(0);
  h2.native.completeNative(makeSnapshot({ tracks: [] }));
  for (let k = 0; k < 6; k++) await h2.flush();
  const lignes = h2.A.TRACKS.slice(4);
  assert.equal(lignes.length, 1, 'une seule ligne d’affichage « Aucune piste »');
  assert.equal(lignes[0].id, 'voix');
  lignes[0].db = -3;                                   // édition sur la ligne d’affichage
  h2.A.state.cycle = true;                             // édition réelle du projet
  h2.document.dispatchEvent({ type: 'change', target: { closest: () => null } });
  h2.runTimers(60);
  const reps2 = h2.native.calls.filter((c) => c.name === 'replaceState');
  assert.ok(reps2.length >= 1, 'le commit d’interface doit partir');
  const st2 = reps2[reps2.length - 1].data.state;
  assert.equal(st2.tracks.length, 0, 'aucun canal fantôme créé pour une ligne d’affichage');
  assert.equal(st2.looping, true, 'l’édition réelle du projet est transmise');
});

/* ------------------------------------------------------------------ p1cx12 */
test('p1cx12 — sélection conservée entre deux publications, identité et hauteur dans la signature', async () => {
  const { h } = await ready();
  // L’utilisateur choisit GUITARE.
  h.A.state.selectedTrack = 'native_22';
  h.A.state.selTracks = ['native_22'];
  // Le moteur republie après une édition de niveau (signature différente) : la
  // sélection ne doit PAS revenir sur la première piste — sinon la commande
  // suivante (suppression, duplication, routage, départ) agit sur un canal que
  // l’utilisateur n’a pas choisi.
  const next = makeSnapshot();
  next.tracks[1].volumeDb = -3.5;
  h.window.ALPHA_NATIVE.requestState();
  h.native.completeNative(next);
  for (let k = 0; k < 6; k++) await h.flush();
  assert.equal(h.A.state.selectedTrack, 'native_22', 'la sélection survit à la publication');
  assert.equal(JSON.stringify(h.A.state.selTracks), JSON.stringify(['native_22']));

  // Identité dans la signature : un canal dont SEUL l’identifiant change
  // (mêmes noms, mêmes valeurs) doit tout de même rafraîchir la liste.
  const renamed = JSON.parse(JSON.stringify(makeSnapshot()).split('native_20').join('native_99'));
  h.window.ALPHA_NATIVE.requestState();
  h.native.completeNative(renamed);
  for (let k = 0; k < 6; k++) await h.flush();
  assert.ok(rowById(h, 'native_99'), 'le canal renommé par identifiant est publié à l’affichage');
  assert.equal(rowById(h, 'native_99').channelType, 'folder');
  assert.equal(JSON.stringify(rowById(h, 'native_99').kids), JSON.stringify(['native_21', 'native_22']),
    'les enfants suivent l’identifiant réel du dossier');
  assert.equal(h.A.state.selectedTrack, 'native_22', 'la sélection d’un canal inchangé survit');

  // Hauteur dans la signature : un changement de hauteur mémorisée dans le
  // projet doit rafraîchir la représentation de la ligne.
  const plusHaute = makeSnapshot();
  plusHaute.tracks[1].id = 'native_99';
  plusHaute.tracks[1].channelType = 'folder';
  plusHaute.tracks[1].kind = 'folder';
  plusHaute.tracks[2].height = 120;
  h.window.ALPHA_NATIVE.requestState();
  h.native.completeNative(plusHaute);
  for (let k = 0; k < 6; k++) await h.flush();
  assert.equal(rowById(h, 'native_22').h, 120, 'la hauteur publiée est appliquée à la ligne');

  // Canal sélectionné supprimé : la sélection du PROJET est reprise (jamais un
  // rang inventé), puis la première ligne à défaut.
  const sansGuitare = makeSnapshot();
  sansGuitare.tracks = sansGuitare.tracks.filter((t) => t.id !== 'native_22');
  sansGuitare.tracks[0].id = 'native_99';
  sansGuitare.tracks[0].channelType = 'folder';
  sansGuitare.tracks[0].kind = 'folder';
  sansGuitare.tracks[1].parent = 'native_99';
  sansGuitare.selectedTrack = 1;
  h.window.ALPHA_NATIVE.requestState();
  h.native.completeNative(sansGuitare);
  for (let k = 0; k < 6; k++) await h.flush();
  assert.equal(h.A.state.selectedTrack, sansGuitare.tracks[1].id,
    'canal disparu : la sélection publiée par le moteur est reprise');
  assert.ok(rowById(h, h.A.state.selectedTrack), 'la sélection pointe sur un canal réellement affiché');
});
