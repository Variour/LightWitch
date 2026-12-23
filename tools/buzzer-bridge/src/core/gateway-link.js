// The bridge's side of the gateway's USB link (internal protocol,
// docs/usb-link.md): says hello on every (re)open, keeps the link alive with
// ping, matches replies to commands by `id`, and passes every gateway event on.
//
// Transport: { start(), stop(), write(text), on(name, fn) } emitting 'open'
// (info), 'close', 'data' (Uint8Array | string) and 'status' (text). The
// serial port (src/node/serial.js) and the simulator (src/sim/sim-gateway.js)
// are transports.
import { Emitter } from './emitter.js';
import { systemClock } from './clock.js';
import { KNOWN_CAPS, helloTooOld } from './gateway-info.js';
import { LineSplitter, parseLine, serialize } from './lines.js';

const HELLO_RETRY_MS = 2000;
const PING_IDLE_MS = 2000; // ping every 2 s when nothing else goes out
const SILENCE_MS = 6000; // no line for this long: say hello again
const TICK_MS = 250;

export class GatewayLink extends Emitter {
  // client: the program's name for the gateway's `link hello` (a hub shows
  // who is on the cable), such as `buzzer-bridge`. mode: how the program
  // uses the devices, `presentation`, `showtime` or `api` (docs/usb-link.md;
  // a hub shows it and logs it). needs: the capability words after release
  // 1.0 the program cannot work without.
  constructor(transport, { clock = systemClock, client = null, mode = null, needs = null } = {}) {
    super();
    this.transport = transport;
    this.clock = clock;
    this.client = client;
    this.mode = mode;
    this.needs = needs;
    this.refusal = null; // the gateway's answer to a refused hello (msg), until a hello succeeds
    this.state = 'closed'; // closed | handshake | connected | refused (a gateway before 1.0)
    this.port = null; // transport info from 'open'
    this.hello = null; // last hello reply
    this.transportStatus = '';
    this.nextId = 1;
    this.pending = new Map();
    this.splitter = new LineSplitter();
    this.lastTx = 0;
    this.lastRx = 0;
    this.helloId = null;
    this.helloSentAt = 0;
    this.timer = null;

    transport.on('open', (info) => this._onOpen(info));
    transport.on('close', () => this._onClose());
    transport.on('data', (chunk) => this._onData(chunk));
    transport.on('status', (text) => {
      this.transportStatus = text;
      this.emit('status', text);
    });
  }

  start() {
    this.timer = this.clock.setInterval(() => this._tick(), TICK_MS);
    this.transport.start();
  }

  async stop() {
    this.clock.clearInterval(this.timer);
    this.timer = null;
    if (this.state === 'connected') {
      try {
        await this.request({ ns: 'link', cmd: 'bye' }, { timeoutMs: 500, retries: 0 });
      } catch {
        // closing anyway
      }
    }
    this._failAll();
    await this.transport.stop();
    this.state = 'closed';
  }

  get connected() {
    return this.state === 'connected';
  }

  // Sends a command and resolves with the gateway's reply (the event with the
  // same id). Rejects with { code, msg, field } on an error line, after
  // `retries` resends without reply ('timeout'), or 'offline'.
  request(command, opts) {
    return this.requestAll([command], opts)[0];
  }

  // Sends several commands in one write, so the gateway reads them in the
  // same pass, and returns one promise per command. A resend after a
  // timeout goes out on its own.
  requestAll(commands, { timeoutMs = 2000, retries = 1 } = {}) {
    const batch = [];
    const promises = commands.map(
      (command) =>
        new Promise((resolve, reject) => {
          if (this.state !== 'connected') {
            reject(Object.assign(new Error('gateway not connected'), { code: 'offline' }));
            return;
          }
          const attempt = (left, into) => {
            const id = this.nextId++;
            const timer = this.clock.setTimeout(() => {
              this.pending.delete(id);
              if (left > 0 && this.state === 'connected') attempt(left - 1, null);
              else reject(Object.assign(new Error(`no reply to ${command.ns} ${command.cmd}`), { code: 'timeout' }));
            }, timeoutMs);
            this.pending.set(id, { resolve, reject, timer });
            if (into) into.push({ ...command, id });
            else this._write({ ...command, id });
          };
          attempt(retries, batch);
        }),
    );
    if (batch.length) this._write(...batch);
    return promises;
  }

  // Sends a command that takes no reply (game leds); false while not connected.
  send(command) {
    if (this.state !== 'connected') return false;
    this._write(command);
    return true;
  }

  _write(...objs) {
    this.lastTx = this.clock.now();
    for (const obj of objs) this.emit('tx', obj);
    this.transport.write(objs.map(serialize).join(''));
  }

  _sayHello() {
    this.state = 'handshake';
    this.helloId = this.nextId++;
    this.helloSentAt = this.clock.now();
    this._write({
      ns: 'link',
      cmd: 'hello',
      link: 0,
      ...(this.client ? { client: this.client } : {}),
      ...(this.mode ? { mode: this.mode } : {}),
      // The laptop's time in UTC seconds: a hub without WiFi dates its log by it.
      time: Math.floor(Date.now() / 1000),
      // For a hub that says which part is older.
      caps: KNOWN_CAPS,
      ...(this.needs?.length ? { needs: this.needs } : {}),
      id: this.helloId,
    });
    this.emit('change');
  }

  _onOpen(info) {
    this.port = info ?? null;
    this.splitter = new LineSplitter();
    this.lastRx = this.clock.now();
    this._sayHello();
  }

  _onClose() {
    this.state = 'closed';
    this.port = null;
    this.refusal = null;
    this._failAll();
    this.emit('disconnected');
    this.emit('change');
  }

  _failAll() {
    for (const [id, p] of this.pending) {
      this.clock.clearTimeout(p.timer);
      p.reject(Object.assign(new Error('gateway disconnected'), { code: 'offline' }));
      this.pending.delete(id);
    }
  }

  _onData(chunk) {
    for (const line of this.splitter.push(chunk)) {
      const ev = parseLine(line);
      if (!ev || typeof ev.ev !== 'string') continue;
      this.lastRx = this.clock.now();
      this.emit('rx', ev);
      this._onEvent(ev);
    }
  }

  _onEvent(ev) {
    if (ev.ns === 'link' && ev.ev === 'boot') {
      // The gateway restarted and the port stayed open: hello again and take
      // the replay.
      if (this.state !== 'closed') this._sayHello();
      return;
    }
    if (ev.ns === 'link' && ev.ev === 'error' && this.state === 'handshake' && ev.id === this.helloId) {
      // The gateway refuses the hello: a hub closed the link at its screen
      // ("Laptop trennen", `link_closed`). The hello goes out again.
      this.refusal = ev.msg || ev.code || 'hello refused';
      this.emit('status', this.refusal);
      return;
    }
    if (ev.ns === 'link' && ev.ev === 'hello') {
      if (this.state !== 'connected' || ev.id === this.helloId) {
        // A gateway before release 1.0 gets `bye` and waits for its next
        // boot (an update) or a new port.
        const old = helloTooOld(ev);
        if (old) {
          if (this.state === 'refused') return;
          const wasConnected = this.state === 'connected';
          this.state = 'refused';
          this.hello = null;
          this.refusal = old;
          this._failAll();
          this._write({ ns: 'link', cmd: 'bye' });
          if (wasConnected) this.emit('disconnected');
          this.emit('status', old);
          this.emit('change');
          return;
        }
        this.hello = ev;
        this.refusal = null;
        this.state = 'connected';
        this.emit('hello', ev);
        this.emit('change');
      }
      return;
    }
    if (this.state === 'refused') return;
    if (ev.id !== undefined && this.pending.has(ev.id)) {
      const p = this.pending.get(ev.id);
      this.pending.delete(ev.id);
      this.clock.clearTimeout(p.timer);
      if (ev.ns === 'link' && ev.ev === 'error') {
        p.reject(Object.assign(new Error(ev.msg || ev.code), { code: ev.code, field: ev.field, msg: ev.msg }));
      } else {
        p.resolve(ev);
      }
    }
    this.emit('event', ev);
  }

  _tick() {
    const now = this.clock.now();
    if (this.state === 'handshake' && now - this.helloSentAt >= HELLO_RETRY_MS) {
      this._sayHello();
      return;
    }
    if (this.state !== 'connected') return;
    if (now - this.lastRx >= SILENCE_MS) {
      // The gateway closed its side or restarted without the port going
      // away: hello again and take the replay.
      this._sayHello();
      return;
    }
    if (now - this.lastTx >= PING_IDLE_MS) {
      this.request({ ns: 'link', cmd: 'ping' }, { timeoutMs: 1500, retries: 0 }).catch(() => {});
    }
  }
}
