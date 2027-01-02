// The issues of this repository by app: gives an issue the label "app: NAME", closes the reports that an app works, and
// writes how many there are to issues.json on the branch "stats", which the Apps page of the firmware's site reads.
//   node .github/scripts/app-issues.mjs          (the workflow App issues; GH_TOKEN, GITHUB_REPOSITORY, GITHUB_EVENT_PATH)
// What people write in an issue is data here: it only picks one of the names below, and never reaches a shell.
import { readFileSync, readdirSync, existsSync } from 'node:fs';
import { pathToFileURL } from 'node:url';

const BUILT_IN = ['WEATHER', 'HEARD', 'FM RADIO', 'SYSTEM INFO', 'TASK MANAGER'];   // in the firmware's repository, on the same page
const plain = s => s.toUpperCase().replace(/[^A-Z0-9]/g, '');

export function appNames(dir = '.') {
  const out = new Map(BUILT_IN.map(n => [plain(n), n]));
  for (const d of readdirSync(dir)) {
    const f = `${dir}/${d}/manifest.json`;
    if (!existsSync(f)) continue;
    const m = JSON.parse(readFileSync(f, 'utf8'));
    for (const n of [d, m.title || '', m.name]) if (plain(n)) out.set(plain(n), m.name);
  }
  return out;
}

const field = (body, label) => (new RegExp(`^### ${label}[ \\t]*\\r?\\n+([^\\r\\n]*)`, 'm').exec(body || '')?.[1] || '').trim();

// { app, works, radio } of an issue; app '' when it does not say. Without the form: a title that starts with an app's name
export function sort(issue, names) {
  let app = names.get(plain(field(issue.body, 'App'))) || '';
  if (!app) {
    const words = (issue.title || '').split(/[^A-Za-z0-9+]+/).filter(Boolean);
    for (let n = Math.min(4, words.length); n && !app; n--) {
      const t = plain(words.slice(0, n).join(''));
      if (t.length > 2) app = names.get(t) || '';
    }
  }
  const radio = /^NRFB?\b/.exec(field(issue.body, 'Radio'))?.[0] || '';
  return { app, works: !!field(issue.body, 'What you tried') && !field(issue.body, 'What happens'), radio };
}

const labels = i => i.labels.map(l => l.name || l);
export const appOf = i => labels(i).find(l => l.startsWith('app: '))?.slice(5) || '';

// issues (the labels decide, so a person can correct one) -> { NAME: { open, works: { NRF, NRFB } } }; one person counts once for each radio
export function count(issues) {
  const apps = {}, seen = new Set();
  for (const i of issues) {
    const app = appOf(i), l = labels(i);
    if (!app || i.pull_request) continue;
    const a = apps[app] ||= { open: 0, works: {} };
    if (!l.includes('works')) a.open += i.state === 'open';
    else {
      const r = l.includes('NRFB') ? 'NRFB' : l.includes('NRF') ? 'NRF' : '', who = `${app}/${r}/${i.user?.login}`;
      if (r && !seen.has(who)) { seen.add(who); a.works[r] = (a.works[r] || 0) + 1; }
    }
  }
  return Object.fromEntries(Object.entries(apps).sort(([a], [b]) => a < b ? -1 : 1));
}

// The site counts an app put on a radio, and the thumbs tapped on its card, by the downloads of app-<name>.txt,
// vote-up-<name>.txt and vote-down-<name>.txt in the release "installs" (the firmware's web/lib/installs.js, the same
// name rule). -> the files not there yet
// ver-<name>-<major>.txt: installs and updates by big version number. -> those of the versions the apps have now
export function versions(dir = '.') {
  const out = BUILT_IN.map(n => [n, 1]);
  for (const d of readdirSync(dir)) {
    const f = `${dir}/${d}/manifest.json`;
    if (!existsSync(f)) continue;
    const m = JSON.parse(readFileSync(f, 'utf8')), major = parseInt(m.version, 10);
    if (major > 0) out.push([m.name, major]);
  }
  return out;
}

export const slug = n => n.toLowerCase().replace(/[^a-z0-9]+/g, '-').replace(/^-|-$/g, '');
export function missing(names, assets, vers = []) {
  const have = new Set(assets.map(a => a.name));
  return [...['web', 'android', 'windows', 'mac', 'linux'].map(w => `use-${w}.txt`), ...SOURCES.map(w => `from-${w}.txt`),
    ...[...new Set([...names.values()])].flatMap(n => ['app-', 'vote-up-', 'vote-down-'].map(p => `${p}${slug(n)}.txt`)),
    ...new Set(vers.map(([n, v]) => `ver-${slug(n)}-${v}.txt`))].filter(f => !have.has(f));
}

// the sources of visitors: SOURCES of the firmware's web/lib/installs.js
const SOURCES = ['facebook', 'instagram', 'reddit', 'youtube', 'github', 'google', 'bing', 'duckduckgo', 'chatgpt', 'claude',
  'gemini', 'copilot', 'perplexity', 'twitter', 'discord', 'direct', 'other'];

// the totals of one day, for the statistics page, and every file's count, a copy in case the release is ever lost
export function day(assets) {
  const sum = start => assets.filter(a => a.name.startsWith(start)).reduce((n, a) => n + a.download_count, 0);
  const files = Object.fromEntries(assets.filter(a => a.download_count).map(a => [a.name.replace(/\.txt$/, ''), a.download_count]));
  return { flashed: sum('new-'), updated: sum('update-'), apps: sum('app-'), files };
}

async function main() {
  const repo = process.env.GITHUB_REPOSITORY, api = async (path, method = 'GET', body) => {
    const r = await fetch(`https://api.github.com/repos/${repo}/${path}`, { method, body: body && JSON.stringify(body),
      headers: { Authorization: 'Bearer ' + process.env.GH_TOKEN, Accept: 'application/vnd.github+json', 'User-Agent': 'app-issues' } });
    if (r.status === 404 && method === 'GET') return null;
    if (!r.ok) throw new Error(`${method} ${path}: ${r.status} ${await r.text()}`);
    return r.status === 204 ? null : r.json();
  };
  const names = appNames(), all = [];
  for (let p = 1; ; p++) {
    const some = await api(`issues?state=all&per_page=100&page=${p}`);
    all.push(...some.filter(i => !i.pull_request));
    if (some.length < 100) break;
  }
  const event = process.env.GITHUB_EVENT_PATH ? JSON.parse(readFileSync(process.env.GITHUB_EVENT_PATH, 'utf8')) : {};
  for (const i of all) {
    // an app's label taken off by hand stays off
    if (appOf(i) || (event.action === 'unlabeled' && event.issue?.number === i.number)) continue;
    const s = sort(i, names);
    if (!s.app) continue;
    const add = ['app: ' + s.app, ...(s.works ? ['works', ...(s.radio ? [s.radio] : [])] : [])];
    i.labels = await api(`issues/${i.number}/labels`, 'POST', { labels: add });
    if (s.works && i.state === 'open') { await api(`issues/${i.number}`, 'PATCH', { state: 'closed', state_reason: 'completed' }); i.state = 'closed'; }
    console.log(`#${i.number}: ${add.join(', ')}`);
  }
  // how many radios: the downloads of the release "installs" (the firmware's web/lib/installs.js)
  const release = await api('releases/tags/installs'), assets = release?.assets || [];
  for (const name of release ? missing(names, assets, versions()) : []) {
    const r = await fetch(`https://uploads.github.com/repos/${repo}/releases/${release.id}/assets?name=${name}`, { method: 'POST', body: '1\n',
      headers: { Authorization: 'Bearer ' + process.env.GH_TOKEN, 'Content-Type': 'text/plain', 'User-Agent': 'app-issues' } });
    if (!r.ok) throw new Error(`upload ${name}: ${r.status} ${await r.text()}`);
    console.log('new tally file', name);
    await new Promise(done => setTimeout(done, 1000));      // GitHub limits how fast files are added
  }
  const files = Object.fromEntries(assets.map(a => [a.name.replace(/\.txt$/, ''), a.download_count]));
  const text = JSON.stringify({ installs: files, names: Object.fromEntries([...names.values()].map(n => [slug(n), n])), apps: count(all) }, null, 1) + '\n', content = Buffer.from(text).toString('base64');
  if (!await api('git/ref/heads/stats')) {        // a branch of its own, with nothing else in it
    const tree = await api('git/trees', 'POST', { tree: [{ path: 'issues.json', mode: '100644', type: 'blob', content: text }] });
    const c = await api('git/commits', 'POST', { message: 'issues by app', tree: tree.sha, parents: [] });
    await api('git/refs', 'POST', { ref: 'refs/heads/stats', sha: c.sha });
    return;
  }
  // the history: today's totals, one entry a day
  const kept = await api('contents/history.json?ref=stats');
  const history = kept ? JSON.parse(Buffer.from(kept.content, 'base64').toString()) : {};
  const today = new Date().toISOString().slice(0, 10), now = day(assets);
  if (assets.length && JSON.stringify(history[today]) !== JSON.stringify(now)) {
    history[today] = now;
    await api('contents/history.json', 'PUT', { message: 'counts of the day', branch: 'stats',
      content: Buffer.from(JSON.stringify(history, null, 1) + '\n').toString('base64'), ...(kept ? { sha: kept.sha } : {}) });
  }
  const old = await api('contents/issues.json?ref=stats');
  if (old && Buffer.from(old.content, 'base64').toString() === text) return;
  await api('contents/issues.json', 'PUT', { message: 'issues by app', branch: 'stats', content, ...(old ? { sha: old.sha } : {}) });
}

if (process.argv[1] && import.meta.url === pathToFileURL(process.argv[1]).href) await main();
