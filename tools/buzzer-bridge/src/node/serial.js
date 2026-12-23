// USB serial transport for GatewayLink. Opens the given path, or the only
// Espressif port, and reopens it whenever it comes back (gateway unplugged
// or restarted: USB-Serial-JTAG enumerates anew).
//
// The port is opened with the serialport defaults and DTR/RTS are never set
// afterwards. POSIX asserts DTR and RTS together on open; Windows opens with
// DTR on and RTS off. An ESP32 behind USB-Serial-JTAG resets only while RTS
// is on and DTR is off, which neither default reaches.
import { EventEmitter } from 'node:events';
import fs from 'node:fs';
import path from 'node:path';

export const ESPRESSIF_VID = '303a';
const RETRY_MS = 1000;

async function loadSerialPort() {
  // Loaded on demand, so the simulator runs without the native binding.
  const mod = await import('serialport');
  return mod.SerialPort ?? mod.default.SerialPort;
}

// On Linux the port list comes from udevadm (part of systemd/udev).
function checkLister() {
  if (process.platform !== 'linux') return;
  const dirs = (process.env.PATH || '').split(path.delimiter);
  if (!dirs.some((d) => d && fs.existsSync(path.join(d, 'udevadm'))))
    throw new Error('udevadm is missing, so ports cannot be listed; name the port with --port');
}

// Every serial port with the Espressif USB vendor id.
export async function listGatewayPorts() {
  checkLister();
  const SerialPort = await loadSerialPort();
  const ports = await SerialPort.list();
  return ports.filter((p) => (p.vendorId || '').toLowerCase() === ESPRESSIF_VID);
}

export class SerialTransport extends EventEmitter {
  constructor({ path: fixedPath = null } = {}) {
    super();
    this.fixedPath = fixedPath;
    this.port = null;
    this.stopped = false;
    this.timer = null;
  }

  start() {
    this.stopped = false;
    this._attempt();
  }

  async stop() {
    this.stopped = true;
    clearTimeout(this.timer);
    const port = this.port;
    this.port = null;
    if (port && port.isOpen) await new Promise((resolve) => port.close(() => resolve()));
  }

  write(text) {
    if (this.port && this.port.isOpen) this.port.write(text);
  }

  _status(text) {
    this.emit('status', text);
  }

  _retry() {
    if (this.stopped) return;
    clearTimeout(this.timer);
    this.timer = setTimeout(() => this._attempt(), RETRY_MS);
  }

  async _attempt() {
    if (this.stopped || this.port) return;
    let portPath = this.fixedPath;
    try {
      const SerialPort = await loadSerialPort();
      if (!portPath) {
        const esp = await listGatewayPorts();
        if (esp.length === 0) {
          this._status('no gateway on USB (Espressif 303a), waiting');
          this._retry();
          return;
        }
        if (esp.length > 1) {
          this._status(`several Espressif ports: ${esp.map((p) => p.path).join(', ')}; pick one with --port`);
          this._retry();
          return;
        }
        portPath = esp[0].path;
      }
      this._status(`opening ${portPath}`);
      const port = new SerialPort({ path: portPath, baudRate: 115200, autoOpen: false });
      await new Promise((resolve, reject) => port.open((err) => (err ? reject(err) : resolve())));
      if (this.stopped) {
        port.close(() => {});
        return;
      }
      this.port = port;
      port.on('data', (chunk) => this.emit('data', chunk));
      port.on('close', () => {
        if (this.port !== port) return;
        this.port = null;
        this._status(`${portPath} closed, waiting for the gateway`);
        this.emit('close');
        this._retry();
      });
      port.on('error', () => {
        // 'close' follows when the device is gone.
      });
      this._status(`connected to ${portPath}`);
      this.emit('open', { path: portPath, simulated: false });
    } catch (err) {
      this._status(`port ${portPath ?? ''} not open: ${err.message}; retrying`);
      this._retry();
    }
  }
}
