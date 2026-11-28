const test = require('node:test');
const assert = require('node:assert/strict');
const fs = require('node:fs');

const read = (path) => fs.readFileSync(path, 'utf8');
const engine = read('Engines/ALPHA-Studio/Source/Engine.h');
const core = read('Engines/ALPHA-Studio/Source/AlphaProjectCore.h');
const tempoMap = read('Engines/ALPHA-Studio/Source/TempoTransport.h');
const app = read('UI/AlphaStudio/src/app.js');
const windows = read('UI/AlphaStudio/src/windows.js');

test('la carte tempo est publiée sans lire ProjectState depuis le thread audio', () => {
  assert.match(engine, /publishTempoMap\s*\(/);
  assert.match(engine, /alpha::buildTempoSegments/);
  assert.match(tempoMap, /buildTempoSegments\s*\(const ProjectState& state/);
  assert.match(engine, /refreshAudioTempoMap\s*\(/);
  assert.match(tempoMap, /tempoMapRevision/);
  assert.match(engine, /nextTempoBoundaryAfter\s*\(/);
  assert.match(engine, /transport\.refreshAudioTempoMap\(\);/);
});

test('la lecture temps réel et le rendu découpent aux frontières tempo/métrique', () => {
  assert.match(engine, /nextTempoBoundaryAfter\s*\(pos\)/);
  assert.ok(engine.includes('nextTempoBoundaryAfter (renderPos'));
  assert.match(engine, /updateMusicalPosition\s*\(/);
  assert.ok(engine.includes('updateMusicalPosition (renderPos'));
});

test('automation utilise la position musicale fractionnaire réelle', () => {
  assert.match(engine, /const double bars = clock->currentBar\.load/);
  assert.doesNotMatch(engine, /samplesPerBar = .*clock->beatSamples/);
});

test('le métronome suit les frontières musicales exactes', () => {
  assert.match(engine, /beatKeyAtSample\s*\(/);
  assert.match(engine, /sampleAtBars\s*\(beatStartBar\)/);
});

test('le détecteur de métronome compare le temps avant de mémoriser sa nouvelle valeur', () => {
  const start = engine.indexOf('const int64 beatKey =');
  const end = engine.indexOf('const int64 offSamples', start);
  assert.ok(start >= 0 && end > start);
  const block = engine.slice(start, end);
  assert.ok(block.indexOf('if (beatKey != previousBeat || i == 0)') <
            block.indexOf('previousBeat = beatKey'));
});

test('le mode fixe conserve la carte Track pour un retour ultérieur', () => {
  const setTempo = core.match(/static bool setTempo\s*\([\s\S]*?static bool setLoop/);
  const setFixed = core.match(/static bool setFixedTempo\s*\([\s\S]*?static bool setTrackTempo/);
  const setMode = core.match(/static bool setTempoMode\s*\([\s\S]*?static bool setFixedTempo/);
  assert.ok(setTempo && setFixed && setMode);
  assert.doesNotMatch(setTempo[0], /tempoEvents\s*=/);
  assert.doesNotMatch(setFixed[0], /tempoEvents\s*=/);
  assert.doesNotMatch(setMode[0], /tempoEvents\s*=/);
});

test('les signatures sont limitées aux positions de mesure entière et aux dénominateurs supportés', () => {
  assert.match(core, /Un changement de signature doit commencer au début d'une mesure entière/);
  assert.match(core, /v\.denominator != 2 && v\.denominator != 4 && v\.denominator != 8 && v\.denominator != 16/);
  assert.match(windows, /data-sigbar value="1" type="number" min="1" step="1"/);
  assert.match(windows, /!Number\.isInteger\(bars\)/);
});

test('la ligne de tempo affiche le tempo actif en mode fixe et la carte en mode piste', () => {
  assert.match(app, /const activeTempoEvents = state\.tempoMode === 'track'/);
});

test('le timecode utilise la conversion réelle tempo/signature', () => {
  const start = app.indexOf('setTimecode: () =>');
  const end = app.indexOf('quantize: () =>', start);
  assert.ok(start >= 0 && end > start);
  const action = app.slice(start, end);
  assert.match(action, /secondsAtBar \(bars\)/);
  assert.match(action, /const fps = Math.max/);
  assert.match(action, /totalFrames % fps/);
  assert.doesNotMatch(action, /\(bars - 1\) \* 4 \* 60/);
});
