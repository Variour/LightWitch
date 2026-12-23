// What the bridge reads from the gateway's own lines: the features its hello
// names and the counters of its pong (docs/usb-link.md).

// The capability words every gateway of release 1.0 names in its hello.
// `hub`, `settings`, `poll`, `mark` and `flow` come from hubs only.
export const BASELINE_CAPS = ['avatar', 'beat', 'count', 'direct', 'lage2', 'latejoin', 'multi', 'raise', 'role', 'room', 'scene', 'sound', 'tilt', 'votes'];

// Every capability word this bridge knows. Its hello names them, so a hub can
// say which part is older (docs/usb-link.md, "Which part is older").
export const KNOWN_CAPS = [...BASELINE_CAPS, 'corrections', 'flow', 'hub', 'mark', 'pause', 'poll', 'settings', 'share'];

// Why the bridge does not use this gateway, or null: release 1.0 is the
// baseline, a gateway names its version 1 or later and every word of
// BASELINE_CAPS.
export function helloTooOld(hello) {
  const ver = typeof hello?.ver === 'string' ? hello.ver : null;
  const major = ver ? Number.parseInt(ver, 10) : Number.NaN;
  const fw = typeof hello?.fw === 'string' ? ` ${hello.fw}` : '';
  if (!(major >= 1)) return `the gateway's firmware${fw} is older than release 1.0: update it`;
  const caps = Array.isArray(hello.caps) ? hello.caps : [];
  const missing = BASELINE_CAPS.filter((c) => !caps.includes(c));
  if (missing.length) return `the gateway's firmware ${ver} lacks ${missing.join(', ')} of release 1.0: update it`;
  return null;
}

// Sorted feature names: `fleet`, `config`, `hub`, `core` and `mesh` when
// the hello lists those namespaces at version 0, and every entry of the
// hello's `caps`.
export function gatewayFeatures(hello) {
  const f = new Set();
  for (const ns of ['fleet', 'config', 'hub', 'core', 'mesh']) if (hello?.spaces?.[ns] === 0) f.add(ns);
  if (Array.isArray(hello?.caps)) for (const c of hello.caps) if (typeof c === 'string') f.add(c);
  return [...f].sort();
}

const num = (v) => (Number.isInteger(v) ? v : null);

export const statsOf = (pong) => ({
  uptimeMs: num(pong.uptimeMs),
  rxFrames: num(pong.rxFrames),
  txFrames: num(pong.txFrames),
  rxOverflow: num(pong.rxOverflow),
  dropped: num(pong.dropped),
});
