// What the bridge reads from the gateway's own lines: the features its hello
// names and the counters of its pong (docs/usb-link.md).

// Sorted feature names: `verdict` and `countdown` from radio proto 2 on,
// `fleet`, `config`, `hub`, `core` and `mesh` when the hello lists those
// namespaces at version 0, and every entry of the hello's `caps`.
export function gatewayFeatures(hello) {
  const f = new Set();
  if (Number.isInteger(hello?.proto) && hello.proto >= 2) {
    f.add('verdict');
    f.add('countdown');
  }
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
