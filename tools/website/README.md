# Website

The LightWitch website: every page of [`docs/`](../../docs/), the Buzzer API
playground and the downloads, built with [VitePress](https://vitepress.dev/).

```sh
cd tools/website
npm install
npm run dev       # http://localhost:5173/, reloads on changes in docs/
npm run build     # static site in .vitepress/dist/
npm run preview   # serves the build
```

- **Pages** come from `docs/` as they are. Every page needs front matter with
  `title`, `description` and `audience` (`user` or `developer`); the build
  stops and names the pages that lack it. `nav_order` sorts pages within
  their group.
- **Sidebar**: top-level pages under "For users" and "For developers" by
  `audience`, then one group per folder of `docs/`, its `README.md` as the
  group's own page.
- **Links**: relative links between pages work as on GitHub. Links that leave
  `docs/` (`../README.md`, `../src/…`) go to the file on GitHub. Heading ids
  follow GitHub, so `usb-link.md#sums-answered-tally` works on both.
- **Downloads**: the build reads the newest release from the GitHub API and
  strikes out download links to files it does not hold. Set `GITHUB_TOKEN`
  to avoid the API's rate limit; without access the links stay unchecked.
- **Added files**: the playground (`/playground/web/`) from
  `tools/buzzer-bridge`, the bridge as `/downloads/lightwitch-buzzer-bridge.tgz`
  (`npm pack`), the non-Markdown files of `docs/` (such as
  `buzzer-api/asyncapi.yaml`), and the lamp configurator at `/konfigurator/`
  when `tools/lamp-configurator/public` exists.
- **Base path**: `SITE_BASE` (default `/`), for example `/LightWitch/` on
  GitHub Pages.

`.github/workflows/website.yml` builds the site for pull requests (artifact
`website`) and deploys it to GitHub Pages from `main`, also after each firmware
release. One-time setup: Settings → Pages → Source: GitHub Actions.
