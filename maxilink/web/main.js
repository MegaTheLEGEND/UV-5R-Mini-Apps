// MAXI LINK's page: the PC's voice to the radio. 8000 samples a second, IMA ADPCM in lines of 30 ms (maxilink.c says how)
const it = /^it/i.test(navigator.language);
const T = it ? {
  src: 'Cosa trasmettere', phrase: 'Frase di prova (12 secondi)', mic: 'Microfono del PC', tone: 'Tono a 1000 Hz (10 secondi)', file: 'Un file audio',
  tx: 'TRASMETTI', stop: 'FERMA', listen: 'Ascolta la radio dal PC', quiet: 'Smetti di ascoltare',
  idle: 'Pronto', on: 'In trasmissione', rx: 'In ricezione', none: 'La radio non risponde', hear: ['', 'RX AUDIO non è su INTERNAL', 'ingresso audio occupato', 'ascolto acceso', 'audio al PC'], lost: 'pezzi persi', gaps: 'buchi', buf: 'riserva',
  warn: 'Trasmette davvero sul canale della radio, a potenza bassa. Usa un carico fittizio o un canale libero dove puoi trasmettere. Massimo 55 secondi. Un tasto qualunque della radio ferma tutto.',
  why: { BUSY: 'Il canale è occupato', 'PC SILENT': 'Dal PC non arriva più audio', 'TIME OUT': 'Tempo massimo raggiunto', STOPPED: 'Fermato dalla radio', END: 'Finito', ENDED: 'Fermato dalla radio' },
  nofile: 'Scegli prima un file', nomic: 'Microfono non disponibile', badfile: 'Questo file non si apre',
} : {
  src: 'What to transmit', phrase: 'Test phrase (12 seconds, Italian)', mic: "The PC's microphone", tone: 'A 1000 Hz tone (10 seconds)', file: 'An audio file',
  tx: 'TRANSMIT', stop: 'STOP', listen: 'Hear the radio on the PC', quiet: 'Stop listening',
  idle: 'Ready', on: 'On the air', rx: 'Receiving', none: 'The radio does not answer', hear: ['', 'RX AUDIO is not on INTERNAL', 'the sound input is taken', 'listening', 'sound to the PC'], lost: 'lines lost', gaps: 'gaps', buf: 'waiting',
  warn: "It does transmit on the radio's channel, at low power. Use a dummy load, or a free channel you may transmit on. 55 seconds at most. Any key of the radio stops it.",
  why: { BUSY: 'The channel is busy', 'PC SILENT': 'No sound came from the PC', 'TIME OUT': 'The longest time is over', STOPPED: 'Stopped on the radio', END: 'Done', ENDED: 'Ended by the radio' },
  nofile: 'Choose a file first', nomic: 'No microphone', badfile: 'This file does not open',
};
const $ = id => document.getElementById(id);
$('l-src').textContent = T.src; $('warn').textContent = T.warn; $('listen').textContent = T.listen; $('tx').textContent = T.tx;
for (const k of ['phrase', 'mic', 'tone', 'file']) $('s-' + k).textContent = T[k];

const STEP = [7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55, 60, 66, 73, 80, 88, 97, 107, 118, 130, 143, 157, 173, 190, 209, 230, 253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658, 724, 796, 876, 963, 1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066, 2272, 2499, 2749, 3024, 3327, 3660, 4026, 4428, 4871, 5358, 5894, 6484, 7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767];
const NEXT = [-1, -1, -1, -1, 2, 4, 6, 8], BLOCK = 240, MS = 30;
let pred = 0, index = 0, seq = 0;

function six(bytes) {
  let w = 0, k = 0, s = '';
  for (const b of bytes) for (w |= b << k, k += 8; k >= 6; w >>= 6, k -= 6) s += String.fromCharCode(48 + (w & 63));
  return k ? s + String.fromCharCode(48 + (w & 63)) : s;
}
function line(x) {
  const head = [pred & 255, pred >> 8 & 255, index], data = new Uint8Array(BLOCK / 2);
  for (let i = 0; i < BLOCK; i++) {
    let st = STEP[index], e = x[i] - pred, c = 0, q = st >> 3;
    if (e < 0) { c = 8; e = -e; }
    if (e >= st) { c |= 4; e -= st; q += st; }
    if (e >= st >> 1) { c |= 2; e -= st >> 1; q += st >> 1; }
    if (e >= st >> 2) { c |= 1; q += st >> 2; }
    pred = Math.max(-32767, Math.min(32767, c & 8 ? pred - q : pred + q));
    index = Math.max(0, Math.min(88, index + NEXT[c & 7]));
    data[i >> 1] |= c << (i & 1 ? 4 : 0);
  }
  return 'A' + String.fromCharCode(48 + (seq++ & 63)) + six(head) + six(data);
}

let run = null, said = '', file = null, hearing = false;
const show = (text, cls = '') => { $('state').textContent = text; document.body.className = cls; };
const source = () => document.querySelector('input[name=src]:checked').value;
const level = x => { let p = 0; for (const v of x) p = Math.max(p, Math.abs(v)); $('vu').value = p / 32768; };
const wait = ms => new Promise(r => setTimeout(r, ms));
function post(x) { level(x); radio.post(line(x)).catch(() => {}); }

async function samples(kind) {
  if (kind === 'phrase') return new Int16Array(await radio.asset('prova.raw'));
  if (kind === 'tone') return Int16Array.from({ length: 80000 }, (_, i) => 12000 * Math.sin(i * Math.PI / 4));
  if (!file) throw new Error(T.nofile);
  const ctx = new OfflineAudioContext(1, 8, 8000);              // decodes to 8000 a second by itself
  const a = await ctx.decodeAudioData(await file.arrayBuffer()).catch(() => { throw new Error(T.badfile); });
  const n = Math.min(a.length, 54 * 8000), out = new Int16Array(n);
  for (let c = 0; c < a.numberOfChannels; c++) { const d = a.getChannelData(c); for (let i = 0; i < n; i++) out[i] += Math.max(-1, Math.min(1, d[i])) * 32767 / a.numberOfChannels; }
  return out;
}

async function start() {
  if (run) return;
  const me = run = { on: true }, kind = source();
  $('tx').textContent = T.stop;
  said = '';
  try {
    let x = null, left = [];
    if (kind !== 'mic') x = await samples(kind);
    else await radio.mic(s => {
      if (!me.air) return;
      for (const v of s) left.push(v);
      while (left.length >= BLOCK) post(left.splice(0, BLOCK));
    }).catch(() => { throw new Error(T.nomic); });
    if (!me.on) return;
    pred = index = seq = 0;
    await radio.send('T');
    for (let i = 0; i < 40 && !said; i++) await wait(25);         // "TX", or why not
    if (said !== 'TX') throw new Error(T.why[said] || said || T.none);
    me.air = true;
    show(T.on, 'tx');
    if (x) {
      const t0 = performance.now();
      for (let i = 0; me.on && i + BLOCK <= x.length; i += BLOCK) {
        const due = t0 + i / BLOCK * MS - 120 - performance.now();   // four lines ahead
        if (due > 0) await wait(due);
        post(x.subarray(i, i + BLOCK));
      }
    } else while (me.on) await wait(50);
    me.air = false;
    await radio.post('E');
    for (let i = 0; i < 60 && said === 'TX'; i++) await wait(25);
    show(T.why[said] || said || T.idle);
  } catch (e) { show(e.message); }
  finally {
    me.air = false;
    if (kind === 'mic') radio.mic(null).catch(() => {});
    run = null;
    hold = performance.now() + 2500;
    $('vu').value = 0;
    $('tx').textContent = T.tx;
  }
}
const stop = () => { if (run) run.on = false; };
$('tx').addEventListener('click', () => (run ? stop() : start()));
$('file').addEventListener('change', e => { file = e.target.files[0] || null; });
document.querySelectorAll('input[name=src]').forEach(r => r.addEventListener('change', () => { $('file').hidden = source() !== 'file'; }));
$('listen').addEventListener('click', async () => {
  try { hearing = await radio.listen(!hearing); } catch { hearing = false; }
  $('listen').textContent = hearing ? T.quiet : T.listen;
});

let hold = 0;
radio.onMessage(m => {
  said = m;
  if (m !== 'TX' && run) { run.on = false; }
});
async function look() {                                     // how it is, when nothing is being sent
  if (!run) {
    try {
      const l = (await radio.send('?')).find(s => s.startsWith('LINK')) || '', g = k => (l.match(new RegExp(`${k} (\\d+)`)) || [])[1] || '0';
      if (!run && performance.now() > hold) show(/^LINK RX/.test(l) ? T.rx : T.idle, /^LINK RX/.test(l) ? 'rx' : '');
      $('stats').textContent = `${T.lost} ${g('lost')}/${+g('lines') + +g('lost')} · ${T.gaps} ${g('gaps')} · cpu ${g('cpu')}% · max ${g('max')} µs · chip ${g('write')} µs ${+g('chip') ? `${(+g('chip')).toString(16)}: ${(+g('was')).toString(16)} > ${(+g('is')).toString(16)}` : 'OK'}${T.hear[+g('listen')] ? ' · ' + T.hear[+g('listen')] : ''}`;
    } catch { if (!run) show(T.none); }
  }
  setTimeout(look, 1000);
}
look();
