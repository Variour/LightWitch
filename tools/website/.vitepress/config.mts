// Website of LightWitch: the pages of docs/, the Buzzer API playground and the
// downloads. Build: npm run build (output .vitepress/dist).
import { execFileSync } from 'node:child_process';
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { defineConfig } from 'vitepress';
import type { Plugin } from 'vite';
import { readPages, sidebar } from './pages';

const REPO = 'Variour/LightWitch';
const HERE = path.dirname(fileURLToPath(import.meta.url));
const ROOT = path.resolve(HERE, '../../..');
const DOCS = path.join(ROOT, 'docs');
const BRIDGE = path.join(ROOT, 'tools/buzzer-bridge');
const CONFIGURATOR = path.join(ROOT, 'tools/lamp-configurator/public');
const DOWNLOAD = `https://github.com/${REPO}/releases/latest/download/`;
const BASE = process.env.SITE_BASE ?? '/';

// The newest firmware release, read once per build. The downloads page marks
// files that it does not hold.
async function latestRelease() {
  const headers: Record<string, string> = { Accept: 'application/vnd.github+json', 'User-Agent': 'lightwitch-website' };
  if (process.env.GITHUB_TOKEN) headers.Authorization = `Bearer ${process.env.GITHUB_TOKEN}`;
  try {
    const res = await fetch(`https://api.github.com/repos/${REPO}/releases/latest`, { headers, signal: AbortSignal.timeout(10000) });
    if (!res.ok) throw new Error(`HTTP ${res.status}`);
    const r = await res.json();
    return { tag: r.tag_name as string, date: (r.published_at as string).slice(0, 10), url: r.html_url as string, assets: r.assets.map((a: { name: string }) => a.name) as string[] };
  } catch (err) {
    console.warn(`website: latest release not read (${(err as Error).message}), downloads stay unchecked`);
    return null;
  }
}
const release = await latestRelease();

// Heading ids as GitHub makes them, so links like usb-link.md#sums-answered-tally
// work on the site and in the repository alike.
const slugify = (s: string) => s.trim().toLowerCase().replace(/[^\p{L}\p{M}\p{N}\p{Pc} -]/gu, '').replace(/ /g, '-');

// Relative links that leave docs/ (../README.md, ../src/...) go to the file
// on GitHub. Links to files this build adds (/downloads/, /playground/) bypass
// the page router. Download links to files the latest release lacks get marked.
function links(md: import('markdown-it')) {
  md.core.ruler.push('lightwitch-links', (state) => {
    const file = path.relative(DOCS, state.env.path ?? '').split(path.sep).join('/');
    for (const block of state.tokens) {
      for (const t of block.children ?? []) {
        if (t.type !== 'link_open') continue;
        const href = t.attrGet('href') ?? '';
        if (href.startsWith(DOWNLOAD) && release && !release.assets.includes(href.slice(DOWNLOAD.length))) {
          t.attrJoin('class', 'lw-missing');
          t.attrSet('title', `not in ${release.tag}`);
        }
        if (/^\/(downloads|playground)\//.test(href)) {
          t.attrSet('href', BASE + href.slice(1));
          t.attrSet('target', '_self');
        }
        if (/^([a-z][\w+.-]*:|\/|#)/i.test(href) || !href) continue;
        const [target, hash = ''] = href.split('#');
        const repoPath = path.posix.normalize(path.posix.join('docs', path.posix.dirname(file), target));
        if (repoPath.startsWith('docs/')) continue;
        const kind = repoPath.endsWith('/') ? 'tree' : 'blob';
        t.attrSet('href', `https://github.com/${REPO}/${kind}/main/${repoPath}${hash ? `#${hash}` : ''}`);
      }
    }
  });
}

// The pages live outside this package: their imports (vue, vitepress) resolve
// as if they came from here.
function resolveFromHere(): Plugin {
  return {
    name: 'lightwitch-resolve-from-website',
    enforce: 'pre',
    resolveId(id, importer, options) {
      if (!importer?.startsWith(DOCS) || /^[./\0]/.test(id)) return null;
      return this.resolve(id, path.join(HERE, 'config.mts'), { ...options, skipSelf: true });
    },
  };
}

function copyDir(from: string, to: string, keep: (name: string) => boolean) {
  for (const e of fs.readdirSync(from, { withFileTypes: true })) {
    if (e.name.startsWith('.')) continue;
    const a = path.join(from, e.name);
    const b = path.join(to, e.name);
    if (e.isDirectory()) copyDir(a, b, keep);
    else if (keep(e.name)) {
      fs.mkdirSync(to, { recursive: true });
      fs.copyFileSync(a, b);
    }
  }
}

export default defineConfig({
  title: 'LightWitch',
  description: 'Firmware for ESP32 lights, quiz buzzers and hubs, with the Buzzer API for games.',
  lang: 'en',
  base: BASE,
  srcDir: DOCS,
  // docs/README.md is the index on GitHub; the site has its home page and the sidebar.
  srcExclude: ['README.md'],
  rewrites: (id) => id.replace(/(^|\/)README\.md$/, '$1index.md'),
  ignoreDeadLinks: [/^https?:\/\/(localhost|127\.0\.0\.1)[:/]/],
  vite: {
    plugins: [resolveFromHere()],
    // The server build loads Vue from this package's node_modules at run time.
    ssr: { external: ['vue', 'vue/server-renderer'] },
  },
  markdown: {
    anchor: { slugify },
    headers: { slugify },
    config: links,
  },
  themeConfig: {
    nav: [
      { text: 'Downloads', link: '/downloads' },
      { text: 'Buzzer API', link: '/buzzer-api/' },
      { text: 'Playground', link: '/playground/web/index.html', target: '_self' },
    ],
    sidebar: sidebar(readPages(DOCS)),
    outline: [2, 3],
    search: { provider: 'local' },
    socialLinks: [{ icon: 'github', link: `https://github.com/${REPO}` }],
    release,
  },
  // Files the pages link to (asyncapi.yaml, JSON), the playground with the
  // bridge core and simulator, the buzzer bridge as an npm package, and the
  // lamp configurator at /konfigurator/ where its printed links point.
  buildEnd({ outDir }) {
    copyDir(DOCS, outDir, (name) => !name.endsWith('.md'));
    if (fs.existsSync(CONFIGURATOR)) copyDir(CONFIGURATOR, path.join(outDir, 'konfigurator'), () => true);
    copyDir(path.join(BRIDGE, 'web'), path.join(outDir, 'playground/web'), () => true);
    for (const dir of ['core', 'sim']) {
      copyDir(path.join(BRIDGE, 'src', dir), path.join(outDir, 'playground/src', dir), (name) => name.endsWith('.js'));
    }
    const tmp = fs.mkdtempSync(path.join(os.tmpdir(), 'lw-pack-'));
    const tgz = execFileSync('npm', ['pack', '--silent', '--pack-destination', tmp], { cwd: BRIDGE, encoding: 'utf8' }).trim().split('\n').pop()!;
    fs.mkdirSync(path.join(outDir, 'downloads'), { recursive: true });
    fs.copyFileSync(path.join(tmp, tgz), path.join(outDir, 'downloads/lightwitch-buzzer-bridge.tgz'));
    fs.rmSync(tmp, { recursive: true, force: true });
  },
});
