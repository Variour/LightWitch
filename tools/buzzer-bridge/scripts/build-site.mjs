// Builds the static website of the Buzzer API: the docs of docs/buzzer-api/
// as HTML pages and the playground with the bridge core and the simulator.
// Output: site/ (any static host). Usage: npm run site [-- --out DIR]
// DIR must be empty, missing, or an earlier output of this script.
import fs from 'node:fs/promises';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { parseArgs } from 'node:util';
import { marked } from 'marked';

const HERE = path.dirname(fileURLToPath(import.meta.url));
const TOOL = path.resolve(HERE, '..');
const DOCS = path.resolve(TOOL, '../../docs/buzzer-api');
const REPO_DOCS = 'https://github.com/Variour/LightWitch/blob/main/docs/';
const MARKER = '.buzzer-api-site';
const { values: opt } = parseArgs({ options: { out: { type: 'string', default: path.join(TOOL, 'site') } } });
const OUT = path.resolve(opt.out);

function frontMatter(text) {
  const m = /^---\n([\s\S]*?)\n---\n/.exec(text);
  if (!m) return { meta: {}, body: text };
  const meta = Object.fromEntries(m[1].split('\n').map((l) => l.split(/:\s*/, 2)).filter((p) => p.length === 2));
  return { meta, body: text.slice(m[0].length) };
}

const pageName = (file) => (file === 'README.md' ? 'index.html' : file.replace(/\.md$/, '.html'));

// Links between the docs point to the pages; links to other docs of the
// repository point to GitHub.
function fixLinks(html) {
  return html.replace(/href="([^"#:]+?\.md)(#[^"]*)?"/g, (all, target, hash = '') => {
    if (target.startsWith('../')) return `href="${REPO_DOCS}${target.slice(3)}${hash}"`;
    return `href="${pageName(target)}${hash}"`;
  });
}

// Headings get the ids GitHub gives them, so links like events.html#sessionstate
// work on the site as they do in the repository.
function headingIds(html) {
  const seen = new Map();
  return html.replace(/<h([1-6])>([\s\S]*?)<\/h\1>/g, (all, level, inner) => {
    const text = inner.replace(/<[^>]+>/g, '').replace(/&[a-z]+;|&#\d+;/g, '');
    const base = text.toLowerCase().trim().replace(/[^\p{L}\p{N}\s_-]/gu, '').replace(/\s/g, '-');
    const n = seen.get(base) ?? 0;
    seen.set(base, n + 1);
    return `<h${level} id="${n ? `${base}-${n}` : base}">${inner}</h${level}>`;
  });
}

const layout = ({ title, nav, body }) => `<!doctype html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>${title} · Buzzer API</title>
<link rel="stylesheet" href="docs.css">
</head>
<body>
<nav><a class="home" href="index.html">Buzzer API</a>${nav}<a href="playground/web/">Playground</a><a href="asyncapi.yaml">asyncapi.yaml</a></nav>
<main>${body}</main>
</body>
</html>
`;

const CSS = `:root{--fg:#1d2330;--muted:#5d6677;--line:#d9dde5;--accent:#2457d6;font-family:system-ui,-apple-system,"Segoe UI",sans-serif;color:var(--fg)}
body{margin:0;display:grid;grid-template-columns:220px 1fr;min-height:100vh}
nav{border-right:1px solid var(--line);padding:20px 16px;display:flex;flex-direction:column;gap:6px;background:#f6f7f9}
nav a{color:var(--fg);text-decoration:none;font-size:15px}nav a:hover{color:var(--accent)}nav .home{font-weight:700;margin-bottom:10px}
main{max-width:860px;padding:24px 40px 80px;line-height:1.55}
h1{font-size:30px}h2{margin-top:36px;border-bottom:1px solid var(--line);padding-bottom:4px}h3{margin-top:28px}
code{font-family:ui-monospace,Menlo,monospace;font-size:.9em;background:#f1f3f6;padding:1px 4px;border-radius:4px}
pre{background:#f1f3f6;padding:12px 14px;border-radius:8px;overflow:auto}pre code{background:none;padding:0}
img{max-width:100%;height:auto}
table{border-collapse:collapse;margin:12px 0;font-size:14px}th,td{border:1px solid var(--line);padding:6px 10px;text-align:left;vertical-align:top}th{background:#f6f7f9}
@media(max-width:800px){body{grid-template-columns:1fr}nav{border-right:0;border-bottom:1px solid var(--line)}main{padding:16px}}`;

async function copyDir(from, to, filter = () => true) {
  await fs.mkdir(to, { recursive: true });
  for (const e of await fs.readdir(from, { withFileTypes: true })) {
    const a = path.join(from, e.name);
    const b = path.join(to, e.name);
    if (e.isDirectory()) await copyDir(a, b, filter);
    else if (filter(e.name)) await fs.copyFile(a, b);
  }
}

// Writes into OUT only when it is new, empty or an earlier build.
async function prepareOut() {
  let entries = [];
  try {
    entries = await fs.readdir(OUT);
  } catch {
    // missing: created below
  }
  if (entries.length && !entries.includes(MARKER)) throw new Error(`${OUT} holds other files; pick an empty --out`);
  await fs.mkdir(OUT, { recursive: true });
  await fs.writeFile(path.join(OUT, MARKER), 'built by tools/buzzer-bridge/scripts/build-site.mjs\n');
}

await prepareOut();
const files = (await fs.readdir(DOCS)).filter((f) => f.endsWith('.md'));
const pages = [];
for (const file of files) {
  const { meta, body } = frontMatter(await fs.readFile(path.join(DOCS, file), 'utf8'));
  pages.push({ file, title: meta.title ?? file, order: Number(meta.nav_order ?? 99), body });
}
pages.sort((a, b) => a.order - b.order);
const nav = pages.map((p) => `<a href="${pageName(p.file)}">${p.title}</a>`).join('');
for (const p of pages) {
  const html = headingIds(fixLinks(marked.parse(p.body)));
  await fs.writeFile(path.join(OUT, pageName(p.file)), layout({ title: p.title, nav, body: html }));
}
await fs.writeFile(path.join(OUT, 'docs.css'), CSS);
await fs.copyFile(path.join(DOCS, 'asyncapi.yaml'), path.join(OUT, 'asyncapi.yaml'));
for (const f of (await fs.readdir(DOCS)).filter((n) => n.endsWith('.svg'))) await fs.copyFile(path.join(DOCS, f), path.join(OUT, f));
// The playground keeps its relative imports: playground/web -> playground/src.
await copyDir(path.join(TOOL, 'web'), path.join(OUT, 'playground/web'));
await copyDir(path.join(TOOL, 'src/core'), path.join(OUT, 'playground/src/core'), (n) => n.endsWith('.js'));
await copyDir(path.join(TOOL, 'src/sim'), path.join(OUT, 'playground/src/sim'), (n) => n.endsWith('.js'));
console.log(`site: ${pages.length} pages and the playground in ${OUT}`);
