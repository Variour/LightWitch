// The file of the diagnostic log (src/core/diagnose.js): one JSONL file per
// run in the folder given, buzzer-YYYY-MM-DD-HHMMSS.jsonl. A long run goes on
// in ...-2.jsonl and so on; when a file is opened, the oldest files of this
// kind go until the folder keeps to its limit.
import fs from 'node:fs';
import path from 'node:path';

const FILE_BYTES = 10 * 1024 * 1024;
const FOLDER_BYTES = 100 * 1024 * 1024;
const NAME_RE = /^buzzer-(\d{4}-\d{2}-\d{2}-\d{6})(?:-(\d+))?\.jsonl$/;

const two = (n) => String(n).padStart(2, '0');

// Local time with its offset, as the hub's technical log has local time.
function stamp(d) {
  const off = -d.getTimezoneOffset();
  const abs = Math.abs(off);
  return `${d.getFullYear()}-${two(d.getMonth() + 1)}-${two(d.getDate())}T${two(d.getHours())}:${two(d.getMinutes())}:${two(d.getSeconds())}.${String(d.getMilliseconds()).padStart(3, '0')}` +
    `${off < 0 ? '-' : '+'}${two(Math.floor(abs / 60))}:${two(abs % 60)}`;
}

export class DiagnoseFile {
  // Creates the folder and the file; throws when that fails. onError gets the
  // error that ends the writing later (disk full), the bridge runs on.
  constructor(dir, { fileBytes = FILE_BYTES, folderBytes = FOLDER_BYTES, now = () => new Date(), onError = () => {} } = {}) {
    this.dir = path.resolve(dir);
    this.fileBytes = fileBytes;
    this.folderBytes = folderBytes;
    this.now = now;
    this.onError = onError;
    this.failed = false;
    this.fd = null;
    this.part = 0;
    const d = now();
    this.run = `${d.getFullYear()}-${two(d.getMonth() + 1)}-${two(d.getDate())}-${two(d.getHours())}${two(d.getMinutes())}${two(d.getSeconds())}`;
    fs.mkdirSync(this.dir, { recursive: true });
    this._open();
  }

  write(entry) {
    if (this.fd === null) return;
    const line = Buffer.from(`${JSON.stringify({ at: stamp(this.now()), ...entry })}\n`);
    try {
      if (this.size > 0 && this.size + line.length > this.fileBytes) this._open();
      fs.writeSync(this.fd, line);
      this.size += line.length;
    } catch (err) {
      this.failed = true;
      this.close();
      this.onError(err);
    }
  }

  close() {
    if (this.fd === null) return;
    try {
      fs.closeSync(this.fd);
    } catch {
      // the disk is gone
    }
    this.fd = null;
  }

  // The next file of this run, after making room for it.
  _open() {
    this.close();
    this._clean();
    for (;;) {
      this.part++;
      this.path = path.join(this.dir, `buzzer-${this.run}${this.part > 1 ? `-${this.part}` : ''}.jsonl`);
      try {
        this.fd = fs.openSync(this.path, 'wx');
        this.size = 0;
        return;
      } catch (err) {
        if (err.code !== 'EEXIST') throw err; // a second bridge of the same second
      }
    }
  }

  _clean() {
    const files = [];
    for (const name of fs.readdirSync(this.dir)) {
      const m = NAME_RE.exec(name);
      if (m) files.push({ file: path.join(this.dir, name), run: m[1], part: Number(m[2] ?? 1) });
    }
    files.sort((a, b) => (a.run === b.run ? b.part - a.part : a.run < b.run ? 1 : -1));
    let left = this.folderBytes - this.fileBytes;
    for (const { file } of files) {
      const { size } = fs.statSync(file);
      left -= size;
      if (left < 0) fs.rmSync(file, { force: true });
    }
  }
}
