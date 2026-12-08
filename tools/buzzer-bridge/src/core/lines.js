// NDJSON lines of the gateway's USB link (docs/usb-link.md): a gateway with
// the feature "scene" takes lines of up to 2048 bytes (older firmware 512).
export const LINE_MAX = 2048;

// Splits a byte or text stream into lines. Accepts "\n" and "\r\n". Lines
// longer than maxLen are dropped whole, up to their line end.
export class LineSplitter {
  constructor(maxLen = 64 * 1024) {
    this.maxLen = maxLen;
    this.buf = '';
    this.discard = false;
    this.decoder = new TextDecoder();
  }

  push(chunk) {
    const text = typeof chunk === 'string' ? chunk : this.decoder.decode(chunk, { stream: true });
    const lines = [];
    let start = 0;
    for (;;) {
      const nl = text.indexOf('\n', start);
      if (nl < 0) break;
      let line = this.buf + text.slice(start, nl);
      this.buf = '';
      start = nl + 1;
      if (this.discard) {
        this.discard = false;
        continue;
      }
      if (line.endsWith('\r')) line = line.slice(0, -1);
      if (line.length <= this.maxLen) lines.push(line);
    }
    if (!this.discard) {
      this.buf += text.slice(start);
      if (this.buf.length > this.maxLen) {
        this.buf = '';
        this.discard = true;
      }
    }
    return lines;
  }
}

// A protocol line, or null for anything else (boot messages, log lines).
export function parseLine(line) {
  if (!line || line[0] !== '{') return null;
  try {
    const obj = JSON.parse(line);
    return obj && typeof obj === 'object' && !Array.isArray(obj) && typeof obj.ns === 'string' ? obj : null;
  } catch {
    return null;
  }
}

export function serialize(obj) {
  return `${JSON.stringify(obj)}\n`;
}
