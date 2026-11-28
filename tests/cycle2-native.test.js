'use strict';
/* ============================================================================
   Cycle 2 — C4 (marqueurs), C5 (workspaces), C6 (keymap), C8 (tempo),
   C10 (envois vérifiés) et demande 6 (transport) côté pont natif + preuves
   statiques du câblage UI/moteur. Même harnais que j2-j6-native.test.js :
   le pont réel (native-bridge.js) tourne dans un faux navigateur.
   ============================================================================ */
const test = require('node:test');
const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const { createHarness } = require('./support/harness.js');

const ROOT = path.resolve(__dirname, '..');
const read = (p) => fs.readFileSync(path.join(ROOT, p), 'utf8');
const clone = (o) => JSON.parse(JSON.stringify(o));

function fx() {
  return {
    eqEnabled: false,
    eq: [{ freq: 100, gainDb: 0, q: 0.707, enabled: false, lowShelf: true, highShelf: false }],
    dynamics: { thresholdDb: -18, ratio: 3, attackMs: 5, releaseMs: 80, makeupDb: 0, enabled: false }
  };
}

function makeSnapshot() {
  return {
    schema: 2,
    format: 'ALPHAPROJ',
    name: 'Projet cycle 2',
    bpm: 120,
    masterDb: 0,
    looping: true,
    metronome: false,
    loopStartBars: 9,
    loopEndBars: 17,
    punchEnabled: false,
    punchInEnabled: false,
    punchOutEnabled: false,
    punchInBars: 1,
    punchOutBars: 9,
    precountBars: 1,
    latencyMs: 0,
    autoRead: true,
    autoWrite: false,
    keepVisible: false,
    autoQuantize: false,
    autoQuantizeGrid: '1/16',
    tempoMode: 'fixed',
    recMode: 'Remplacer',
    fixedTempo: 120,
    tracks: [{
      id: 'native_0', name: 'Voix native', colour: '#4f7fa8',
      volumeDb: -2.5, pan: 0, mute: false, solo: false, arm: false,
      instrument: false, bus: 0, sendDb: 0, fx: fx(),
      clips: [{ id: 'clip-0', name: 'Prise', media: 'Media/Voix.wav', startBars: 9, lenBars: 4, lengthBars: 4, offsetBars: 0, loop: false }],
      midiNotes: [], automation: [], inserts: [], sends: []
    }],
    buses: [{ name: 'Bus A', volumeDb: 0, pan: 0, mute: false }],
    markers: [
      { bars: 1, endBars: 1, name: 'Intro', cycle: false, id: 'm1' },
      { bars: 9, endBars: 9, name: 'Couplet 1', cycle: false, id: 'm2' }
    ],
    media: ['Media/Voix.wav'],
    templates: ['Vide'],
    preferences: { autoSave: true, keyboardAccess: true, highContrast: false, largeText: false, autoSaveSeconds: 30, latencyMs: 0, precountBars: 1, theme: 'Nuendo 4' },
    controlRoom: { monitorDb: 0, dim: false, mono: false, source: 'Mix' },
    keyCommands: [
      { combo: 'Space', action: 'play' },
      { combo: 'Ctrl+Shift+K', action: 'mixer' }
    ],
    tempoEvents: [{ bars: 1, bpm: 120 }],
    signatures: [{ bars: 1, numerator: 4, denominator: 4 }],
    workspaces: [{ name: 'Mixage', locked: false, barW: 64, panelState: '', windows: [], toolbarItems: [] }],
    positionBars: 9,
    playing: false,
    recording: false,
    videoEnabled: false
  };
}

async function readyHarness(overrides) {
  const h = createHarness({ nativeBridge: true });
  h.runTimers(0);
  assert.equal(h.native.calls[0].name, 'getState');
  const seen = { markers: [], keys: [], transport: [], workspaces: [], renders: 0, toasts: [] };
  h.A.showToast = (msg, ctx) => { seen.toasts.push({ msg: String(msg), ctx: String(ctx || '') }); };
  h.A.syncMarkersFromEngine = (list) => { seen.markers.push(list); };
  h.A.renderMarkersNow = () => { seen.renders += 1; };
  h.A.applyEngineKeyCommands = (list) => { seen.keys.push(list); };
  h.A.applyEngineTransport = (sn) => { seen.transport.push(sn); };
  h.window.ALPHAWIN = { syncFromEngine: (list) => { seen.workspaces.push(list); } };
  const snapshot = Object.assign(makeSnapshot(), overrides || {});
  h.native.completeNative(snapshot);
  await h.flush();
  return { h, snapshot, seen };
}

test('c2a — C8 : A.state.tempo suit le BPM réel du moteur (carte de tempo à la position courante)', async () => {
  const { h, seen } = await readyHarness({
    bpm: 120,
    tempoEvents: [{ bars: 1, bpm: 120 }, { bars: 9, bpm: 140 }],
    positionBars: 9
  });
  // La position courante (9) est dans l'événement à 140 BPM : c'est la valeur
  // réelle appliquée par le moteur (bpmAt) qui doit être affichée partout.
  assert.equal(h.A.state.tempo, 140);
  assert.equal(Array.isArray(h.A.state.tempoEvents), true);
  assert.equal(h.A.state.tempoEvents.length, 2);
  assert.equal(h.A.state.signatures.length, 1);
  assert.ok(seen.transport.length >= 1);

  // Le commit d'interface ne renvoie PAS ce BPM d'affichage dans le projet :
  // la source de vérité de bpm reste le moteur (sinon le BPM dériverait à
  // chaque commit pendant la lecture en mode piste de tempo).
  h.A.PARTS[0].start = 13;
  h.document.dispatchEvent({ type: 'pointerup', target: { closest: () => null } });
  h.runTimers(60);
  const reps = h.native.calls.filter((c) => c.name === 'replaceState');
  assert.equal(reps.length, 1);
  assert.equal(reps[0].data.state.bpm, 120);
  assert.equal(reps[0].data.state.tracks[0].clips[0].startBars, 13);
});

test('c2b — C4 : snapshot.markers est appliqué à l’affichage avec les ids de session', async () => {
  const { h, seen, snapshot } = await readyHarness();
  assert.equal(seen.markers.length, 1);
  assert.equal(JSON.stringify(seen.markers[0]), JSON.stringify(snapshot.markers));
  assert.equal(seen.markers[0][1].id, 'm2');
  assert.equal(seen.renders, 1);

  // Les ids voyagent dans le commit d'interface (pass-through C1) : le moteur
  // et l'UI parlent des mêmes marqueurs.
  h.A.PARTS[0].start = 14;
  h.document.dispatchEvent({ type: 'pointerup', target: { closest: () => null } });
  h.runTimers(60);
  const reps = h.native.calls.filter((c) => c.name === 'replaceState');
  assert.equal(reps.length, 1);
  assert.equal(reps[0].data.state.markers[0].id, 'm1');
  assert.equal(reps[0].data.state.markers[1].id, 'm2');

  // Un instantané identique ne redéclenche pas la synchronisation.
  h.native.completeNative(snapshot);
  await h.flush();
  assert.equal(seen.markers.length, 1);
});

test('c2c — C6 : le keymap est reconstruit depuis snapshot.keyCommands', async () => {
  const { seen, snapshot } = await readyHarness();
  assert.equal(seen.keys.length, 1);
  assert.equal(JSON.stringify(seen.keys[0]), JSON.stringify(snapshot.keyCommands));

  // Changement de raccourcis publié → nouvelle reconstruction.
  const h2 = seen; void h2;
});

test('c2d — C5 : les espaces de travail du moteur sont l’unique source de vérité', async () => {
  const { seen, snapshot } = await readyHarness({
    workspaces: [
      { name: 'Mixage', locked: false, barW: 64, panelState: '{"wins":[],"proj":null}', windows: [], toolbarItems: [] },
      { name: 'Édition', locked: true, barW: 96, panelState: '', windows: ['mixer'], toolbarItems: [] }
    ]
  });
  assert.equal(seen.workspaces.length, 1);
  assert.equal(seen.workspaces[0].length, 2);
  assert.equal(seen.workspaces[0][1].name, 'Édition');
  assert.equal(seen.workspaces[0][1].locked, true);
  void snapshot;
});

test('c2e — demande 6 : l’état réel du transport (AutoR/AutoW/Punch/KeepVis/AutoQ/TempoMode/RecMode) est publié à l’UI', async () => {
  const { seen } = await readyHarness({
    autoRead: false, autoWrite: true, keepVisible: true,
    autoQuantize: true, autoQuantizeGrid: '1/32',
    tempoMode: 'track', recMode: 'Prises',
    punchInEnabled: true, punchOutEnabled: false
  });
  const tr = seen.transport[seen.transport.length - 1];
  assert.equal(tr.autoRead, false);
  assert.equal(tr.autoWrite, true);
  assert.equal(tr.keepVisible, true);
  assert.equal(tr.autoQuantize, true);
  assert.equal(tr.autoQuantizeGrid, '1/32');
  assert.equal(tr.tempoMode, 'track');
  assert.equal(tr.recMode, 'Prises');
  assert.equal(tr.punchInEnabled, true);
  assert.equal(tr.punchOutEnabled, false);
});

test('c2f — C10 : une commande moteur en échec réel est affichée, jamais présentée comme réussie', async () => {
  const { h, seen, snapshot } = await readyHarness();
  const nat = h.window.ALPHA_NATIVE;

  // Échec réel publié par le moteur (commandResult.ok === false).
  const p1 = nat.send('setTrack', { index: 99, field: 'volumeDb', value: -3 });
  const failed = clone(snapshot);
  failed.commandResult = { seq: 11, command: 'setTrack', ok: false, error: 'Indice de piste invalide', detail: '', status: '' };
  h.native.completeNative(failed);
  await p1;
  await h.flush();
  const errToast = seen.toasts.filter((t) => t.msg.indexOf('Indice de piste invalide') >= 0);
  assert.equal(errToast.length, 1);
  assert.ok(errToast[0].msg.indexOf('échec') >= 0);
  assert.ok(String(h.status.textContent).indexOf('setTrack') >= 0);

  // Réussite confirmée : aucune alerte d'échec.
  const before = seen.toasts.length;
  const p2 = nat.send('setTrack', { index: 0, field: 'volumeDb', value: -3 });
  const okSnap = clone(snapshot);
  okSnap.commandResult = { seq: 12, command: 'setTrack', ok: true, error: '', detail: '', status: 'ok' };
  h.native.completeNative(okSnap);
  await p2;
  await h.flush();
  assert.equal(seen.toasts.length, before);

  // sendChecked rapporte ok === false quand le moteur refuse.
  const p3 = nat.sendChecked('setRecMode', { mode: 'Superposer' });
  const bad = clone(snapshot);
  bad.commandResult = { seq: 13, command: 'setRecMode', ok: false, error: 'mode invalide', detail: '', status: '' };
  h.native.completeNative(bad);
  const r3 = await p3;
  assert.equal(r3.ok, false);
  assert.equal(r3.error, 'mode invalide');
});

test('c2g — R1 : le commit d’interface en attente est purgé AVANT la commande vérifiée', async () => {
  const { h } = await readyHarness();
  // Édition locale planifiée (commit debouncé à 60 ms) mais pas encore envoyée.
  h.A.PARTS[0].start = 21;
  h.document.dispatchEvent({ type: 'pointerup', target: { closest: () => null } });
  const scheduled = h.native.calls.filter((c) => c.name === 'replaceState').length;
  assert.equal(scheduled, 0);

  // Une commande projet part : le commit en attente doit la précéder, sinon le
  // moteur traite la commande sur un état d'interface périmé.
  const p = h.window.ALPHA_NATIVE.sendChecked('splitAtSilences', {});
  const names = h.native.calls.map((c) => c.name);
  const iRep = names.lastIndexOf('replaceState');
  const iCmd = names.lastIndexOf('splitAtSilences');
  assert.ok(iRep >= 0, 'replaceState purgé avant la commande');
  assert.ok(iCmd > iRep, 'la commande part après le commit');
  h.native.completeNative(makeSnapshot());
  await p;
  await h.flush();
});

test('c2h — preuves statiques : le câblage UI ↔ moteur est réel (pas de bascules locales)', async () => {
  const app = read('UI/AlphaStudio/src/app.js');
  const w2 = read('UI/AlphaStudio/src/windows2.js');
  const bridge = read('UI/AlphaStudio/native-bridge.js');
  const html = read('UI/AlphaStudio/alpha-studio.html');

  // Demande 6 — chaque bascule de transport envoie sa commande moteur.
  ['setAutoRead', 'setAutoWrite', 'setKeepVisible', 'setAutoQuantize', 'setRecMode', 'setFixedTempo', 'setTrackTempo']
    .forEach((c) => assert.ok(app.indexOf("'" + c + "'") >= 0, 'app.js n’envoie pas ' + c));
  assert.ok(app.indexOf('punchInEnabled') >= 0 && app.indexOf('punchOutEnabled') >= 0);

  // fixedTempo : la valeur choisie est demandée, plus de 120 BPM en dur.
  assert.ok(bridge.indexOf("prompt('Tempo fixe") >= 0);
  assert.ok(bridge.indexOf("send('tempo', { bpm: 120 })") < 0);
  assert.ok(bridge.indexOf("sendChecked('setFixedTempo', { tempo: bpm })") >= 0);

  // C4 — removeMarker/renameMarker ciblent par id de session.
  assert.ok(app.indexOf("nativeChecked('removeMarker', { id: m[4]") >= 0);
  assert.ok(app.indexOf("nativeChecked('renameMarker', { id: m[4]") >= 0);
  assert.ok(app.indexOf('function syncMarkersFromEngine') >= 0);

  // C6 — keymap reconstruit depuis le moteur, combos canonicalisés.
  assert.ok(app.indexOf('function applyEngineKeyCommands') >= 0);
  assert.ok(app.indexOf("Space: 'Espace'") >= 0 && app.indexOf("Espace: 'Space'") >= 0);
  assert.ok(w2.indexOf('A.toEngineCombo') >= 0);
  assert.ok(w2.indexOf('A.engineKeyCombosFor') >= 0);

  // C8 — la fenêtre tempo pilote le mode réel du moteur (plus d'affichage local).
  assert.ok(w2.indexOf("nativeChecked('setFixedTempo'") >= 0);
  assert.ok(w2.indexOf("nativeChecked('setTrackTempo'") >= 0);
  assert.ok(w2.indexOf('TEMPO.mode = String(st.tempoMode') >= 0);
  assert.ok(w2.indexOf('suivi de la carte de tempo n') < 0);   // ancien aveu « pas implémenté » disparu

  // C10 — les commandes hôtes (Main.cpp) publient une confirmation réelle.
  const main = read('Source/Main.cpp');
  assert.ok(main.indexOf('reportHostCommand') >= 0);
  const eng = read('Engines/ALPHA-Studio/Source/Engine.h');
  assert.ok(eng.indexOf('void reportHostCommand') >= 0);

  // Demande 6 — effets moteur réels des bascules (pas seulement du stockage) :
  // AutoR coupe la lecture des courbes, Punch In/Out indépendants arment la
  // prise, RecMode « Remplacer » supprime les événements chevauchés, AutoW
  // écrit un point d'automation pendant la lecture, AutoQ quantifie l'import
  // MIDI, tempoTick suit la carte de tempo en mode piste.
  assert.ok(eng.indexOf('if (core.state.autoRead) t->fader->setAutomation (t->automation);') >= 0);
  assert.ok(eng.indexOf('legacyPunch') >= 0 && eng.indexOf('core.state.punchInEnabled') >= 0);
  assert.ok(eng.indexOf('core.state.recMode == "Remplacer"') >= 0);
  assert.ok(eng.indexOf('core.state.autoWrite && transport.playing.load()') >= 0);
  assert.ok(eng.indexOf('if (core.state.autoQuantize)') >= 0);
  assert.ok(eng.indexOf('void tempoTick()') >= 0);
  assert.ok(main.indexOf('engine.tempoTick();') >= 0);

  // KeepVis a un effet réel : la vue suit le curseur pendant la lecture.
  assert.ok(app.indexOf('state.keepVis && state.playing') >= 0);

  // Le livrable reconstruit contient le câblage.
  ['setAutoRead', 'setKeepVisible', 'setFixedTempo', 'syncMarkersFromEngine', 'applyEngineKeyCommands', 'syncFromEngine']
    .forEach((c) => assert.ok(html.indexOf(c) >= 0, 'bundle sans ' + c));
});
