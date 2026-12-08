// Reads the pages of docs/ and their front matter (title, description,
// audience, nav_order) and turns them into the sidebar.
import fs from 'node:fs';
import path from 'node:path';
import { parse } from 'yaml';

export interface Page {
  file: string; // relative to docs/, e.g. buzzer-api/README.md
  link: string; // site path, e.g. /buzzer-api/
  title: string;
  audience: string;
  order: number;
}

// Not pages of their own: the site home and the GitHub index of the docs.
const SKIP = new Set(['index.md', 'README.md']);

function walk(dir: string, base = ''): string[] {
  const files: string[] = [];
  for (const e of fs.readdirSync(path.join(dir, base), { withFileTypes: true })) {
    if (e.name.startsWith('.') || e.name === 'images' || e.name === 'public') continue;
    const rel = base ? `${base}/${e.name}` : e.name;
    if (e.isDirectory()) files.push(...walk(dir, rel));
    else if (e.name.endsWith('.md') && !SKIP.has(rel)) files.push(rel);
  }
  return files;
}

export function frontMatter(text: string): Record<string, unknown> {
  const m = /^---\r?\n([\s\S]*?)\r?\n---\r?\n/.exec(text);
  return m ? (parse(m[1]) ?? {}) : {};
}

export const pageLink = (file: string) => '/' + file.replace(/(^|\/)README\.md$/, '$1').replace(/\.md$/, '');

// Every page needs title, description and audience (docs/README.md).
export function readPages(srcDir: string): Page[] {
  const pages: Page[] = [];
  const problems: string[] = [];
  for (const file of walk(srcDir).sort()) {
    const fm = frontMatter(fs.readFileSync(path.join(srcDir, file), 'utf8'));
    const missing = ['title', 'description', 'audience'].filter((k) => !fm[k]);
    if (fm.audience && fm.audience !== 'user' && fm.audience !== 'developer') missing.push('audience: user or developer');
    if (missing.length) problems.push(`docs/${file}: ${missing.join(', ')}`);
    pages.push({
      file,
      link: pageLink(file),
      title: String(fm.title ?? file),
      audience: String(fm.audience ?? 'developer'),
      order: Number(fm.nav_order ?? 100),
    });
  }
  if (problems.length) throw new Error(`front matter incomplete:\n  ${problems.join('\n  ')}`);
  return pages;
}

const byOrder = (a: Page, b: Page) => a.order - b.order || a.title.localeCompare(b.title);
const items = (list: Page[]) => list.sort(byOrder).map((p) => ({ text: p.title, link: p.link }));

// Top-level pages by audience, then one group per folder; a folder's README
// is the group's own link.
export function sidebar(pages: Page[]) {
  const top = pages.filter((p) => !p.file.includes('/'));
  const groups = [
    { text: 'For users', items: items(top.filter((p) => p.audience === 'user')) },
    { text: 'For developers', items: items(top.filter((p) => p.audience === 'developer')) },
  ];
  const folders = [...new Set(pages.filter((p) => p.file.includes('/')).map((p) => p.file.split('/')[0]))].sort();
  for (const folder of folders) {
    const readme = pages.find((p) => p.file === `${folder}/README.md`);
    groups.push({
      text: readme?.title ?? folder.replace(/-/g, ' ').replace(/^\w/, (c) => c.toUpperCase()),
      link: readme?.link,
      collapsed: false,
      items: items(pages.filter((p) => p.file.startsWith(`${folder}/`) && p !== readme)),
    } as (typeof groups)[number]);
  }
  return groups.filter((g) => g.items.length);
}
