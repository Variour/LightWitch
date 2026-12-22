# Buzzer picture

The one picture of the buzzer for every screen, manual, slide and game
([glossary, "Pictures"](../../docs/glossary.md#pictures)). A state and a
look go in, SVG text comes out. One file without dependencies,
`buzzer-picture.js`, runs unchanged in browsers, in Node 20 or later and in
Bun.

## Use

```js
import { buzzerSvg, crossSvg, keySvg } from './buzzer-picture.js';

// A choice with four answers on a dark slide, five of eight ring places lit.
const svg = buzzerSvg({
  ground: '#0f2557',
  keys: { up: 'on', right: 'on', down: 'on', left: 'on' },
  ring: ['#ffffff', '#ffffff', '#ffffff', '#ffffff', '#ffffff'],
  labels: [
    { part: 'up', note: 'Antwort A' },
    { part: 'right', note: 'Antwort B' },
    { part: 'down', note: 'Antwort C' },
    { part: 'left', note: 'Antwort D' },
  ],
  height: 320,
});

// A key in running text, 1em high.
const line = `Drück ${keySvg('up')} für Ja.`;
```

### State

| Field | Value |
|---|---|
| `pose` | `hochkant` (default) or `quer`: big button right, Säule on top |
| `ground` | colour the picture sits on; picks the tones of lines and marks |
| `paper` | `true` fills the picture with the ground colour |
| `keys` | `{ up, right, down, left, enter, buzz, l1, l2, r1, r2 }`: `off`, `on` or `chosen`, by the direction the player sees; missing keys are off; a colour `#rrggbb` shows the key lit as a game sets its LED |
| `map` | physical key to the direction it stands for, for a buzzer turned against its key mapping |
| `ring` | 8 colours from the top clockwise, `null` for off |
| `column` | 21 colours from the bottom, `null` for off |
| `dot` | colour of the status dot |
| `labels` | `[{ part, name, note, side }]`: a line from the part to its name (default from the Buzzer table); `note` is a line or a list of lines under the name; part `cross` names the Kreuz as a whole |
| `labelSize` | height of the names in millimetres (default 5.2); notes are three quarters of it |
| `height` | height in pixels; default 4 pixels per millimetre |
| `ids` | `false` leaves out the id attributes when a page shows several pictures; `data-part` stays |
| `idPrefix` | prefix for the id attributes |
| `title` | accessible name |

### Look

`LOOK` holds the defaults; a design overrides any of them: `form` (`rev2`,
or `rev1` for the square big button with four corner lights), `body`,
`edge`, `button`, `caps` (keys that do nothing), `ledOff`, `ink` (labels on
a light ground), `paper`, `sideKeys` (`l1`, `l2`, `r1`, `r2` where fitted;
on Rev 2 `r1` is the Hilfe-Taste at the bottom edge, red in a yellow ring),
`font`, `textFont` and `charWidth` (average glyph width in em, for placing
labels). `keys` holds the key colours of a design: `{ dark: { up, right,
down, left, enter }, light: { … } }`, `#rrggbb` each; what it leaves out
keeps `KEY_COLORS`. The design gives the LEDs the same colours (the hub
sends them, `docs/hub.md`, `tasten`).

### Other functions

- `crossSvg(state, look)`: the Kreuz alone, all keys on unless `state.keys`
  says otherwise.
- `keySvg(part, { state, ground, size, title }, look)`: one key, the big
  button, the Hilfe-Taste (`r1`) or another side key as a sign in running
  text.
- `markSvg(part, { ground, size, title }, look)`: the mark of a label alone
  (triangle, Mitte, big button, Ring, Säule, Kreuz, Punkt), for legends in
  running text next to a picture.
- `keyColor(part, ground, look)`: the key colour on that ground.

## Other languages

`bin/buzzer-picture.mjs` reads a request as JSON on stdin and writes the SVG:

```
echo '{"kind":"buzzer","state":{"keys":{"up":"on"}}}' | node bin/buzzer-picture.mjs > up.svg
```

`kind` is `buzzer`, `cross` or `key` (with `part` and `options`). A JSON
array of requests gives a JSON array of SVG strings.

## Copies

Applications keep a copy of `buzzer-picture.js` with a sync script and a
`SOURCE` line naming the LightWitch commit ([repositories](../../docs/repositories.md)).
The playground's copy is `tools/buzzer-bridge/web/buzzer-picture.js`:
`npm run picture` in `tools/buzzer-bridge` renews it, and the tests there
compare the two.

## Change the drawing

Edit `buzzer-picture.js`, then redraw `docs/pictures` and run the tests:

```
node scripts/docs-pictures.mjs
npm test
```
