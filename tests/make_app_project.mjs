// Writes tests/data/app_project.json with the MAX Tracker web app's own code (trackerUtils, defaultBank, projectFile):
//   MT_SRC=<max-tracker>/src node --import ./tests/register.mjs tests/make_app_project.mjs > tests/data/app_project.json
// Builds a MAX Tracker project with the app's own code (trackerUtils, defaultBank, projectFile.serializeProject).
const L = process.env.MT_SRC + '/lib/';
const U = await import(L + 'trackerUtils.js');
const B = await import(L + 'defaultBank.js');
const P = await import(L + 'projectFile.js');
const tracks = [0, 1, 2, 3, 4].map((i) => U.defaultTrackConfig(i, false));
tracks[0].engine = 'juno106'; tracks[1].engine = 'td3'; tracks[2].engine = 'sawtooth'; tracks[3].engine = 'kick';
tracks[4].engine = 'maxsynth'; tracks[4].defaultInst = 2;
tracks[1].midiChannel = 5; tracks[1].instMode = 'midi';
let bank = B.applyBuiltInKit(Array(48).fill(null), 0);
const p0 = U.emptyPattern(16, 5);
const p1 = U.emptyPattern(32, 5);
p0.tracks[0][0] = { ...U.emptyStep(), note: 'C-4', vol: 100, chord: 'Cm|0.3.7' };
p0.tracks[0][8] = { ...U.emptyStep(), note: 'off' };
p0.tracks[1][0] = { ...U.emptyStep(), note: 'C-2', inst: 1, fx1: 'RT', fxVal1: 0 };
p0.tracks[1][4] = { ...U.emptyStep(), note: 'D#2', fx1: 'GL', fxVal1: 1, fx2: 'SD', fxVal2: 64 };
p0.tracks[2][2] = { ...U.emptyStep(), note: 'G-5', vol: 50, pr: 0 };
p0.tracks[3][0] = { ...U.emptyStep(), note: 'C-3' };
p0.tracks[4][12] = { ...U.emptyStep(), note: 'E-4', cc1: 74, ccv1: 20 };
p1.tracks[0][31] = { ...U.emptyStep(), note: 'B-3' };
p1.tracks[3][0] = { ...U.emptyStep(), dBd: 120, dCh: 80 };
const s = { bpm: 126, playMode: 'song', masterVolume: 0.9, patterns: [p0, p1], song: [0, 1, 1], bank, tracks, theme: 'phosphor', stepJump: 1 };
process.stdout.write(JSON.stringify(P.serializeProject(s), null, 1));
