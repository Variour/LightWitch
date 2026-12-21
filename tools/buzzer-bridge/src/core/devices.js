// What the bridge knows about every buzzer the gateway hears, player or not
// (docs/buzzer-api/events.md#devicechanged): the fleet status it sends
// outside a session, whether it waits to be admitted, the details it
// answers a device command with (device.do info) and its place in the mesh
// during a mesh test. Each change goes out as device.changed with the whole
// record.
import { capsFromMask } from './caps.js';
import { orientationFromGateway, restFromGateway } from './names.js';

const isInt = (v) => Number.isInteger(v);
const num = (v) => (isInt(v) ? v : null);
const text = (v) => (typeof v === 'string' && v !== '' ? v : null);
const flag = (v) => (typeof v === 'boolean' ? v : null);

export class Devices {
  constructor(core) {
    this.core = core;
    this.map = new Map(); // mac -> record
  }

  list() {
    return [...this.map.values()].sort((a, b) => (a.buzzer < b.buzzer ? -1 : 1)).map(copy);
  }

  _get(mac) {
    let d = this.map.get(mac);
    if (!d) this.map.set(mac, (d = { buzzer: mac, number: null, waiting: null, status: null, info: null, mesh: null }));
    return d;
  }

  _changed(d) {
    this.core._event('device.changed', copy(d));
  }

  // The gateway's fleet `status` line.
  onStatus(ev) {
    const d = this._get(ev.mac);
    if (isInt(ev.n)) d.number = ev.n;
    d.status = {
      state: text(ev.state),
      battery: num(ev.bat),
      voltage: num(ev.vbat),
      charging: text(ev.chg),
      target: text(ev.target),
      usb: flag(ev.usb),
      wifi: flag(ev.wifi),
      firmware: text(ev.fw),
      update: text(ev.upd),
      progress: num(ev.pct),
      updateError: text(ev.updErr),
      error: num(ev.err),
      // Reported by firmware with an event memory (docs/buzzer-api/events.md).
      rest: restFromGateway(ev.rest),
      failed: num(ev.failed),
      switches: num(ev.switches),
      rssi: num(ev.rssi),
      age: num(ev.age),
    };
    this._changed(d);
  }

  // A buzzer waits for player.admit (admission manual).
  onWaiting(w) {
    const d = this._get(w.buzzer);
    if (isInt(w.number)) d.number = w.number;
    d.waiting = { lead: w.lead, battery: w.battery, charging: w.charging, firmware: w.firmware };
    this._changed(d);
  }

  // It no longer waits: admitted, or the session ended.
  onAdmitted(mac) {
    const d = this.map.get(mac);
    if (!d || !d.waiting) return;
    d.waiting = null;
    this._changed(d);
  }

  // The gateway's fleet `info` line.
  onInfo(ev) {
    const d = this._get(ev.mac);
    if (isInt(ev.n)) d.number = ev.n;
    d.info = {
      name: text(ev.name),
      teacher: flag(ev.teacher),
      anonymous: flag(ev.anonymous),
      dark: flag(ev.dark),
      parked: flag(ev.parked),
      session: flag(ev.session),
      identify: flag(ev.identify),
      usb: flag(ev.usb),
      autoUpdate: flag(ev.autoUpdate),
      orientation: orientationFromGateway(ev.lage) ?? null,
      orientationSet: orientationFromGateway(ev.lageSet) ?? null,
      uptimeS: num(ev.uptimeS),
      heapKb: num(ev.heapKb),
      channel: num(ev.channel),
      txDbm: num(ev.txDbm),
      hops: num(ev.hops),
      battery: num(ev.bat),
      firmware: text(ev.fw),
      version: text(ev.ver),
      board: text(ev.board),
      caps: isInt(ev.hw) ? capsFromMask(ev.hw) : null,
      rssi: num(ev.rssi),
    };
    this._changed(d);
  }

  // The gateway's mesh `node` line during a mesh test.
  onMesh(ev) {
    const d = this._get(ev.mac);
    if (isInt(ev.n)) d.number = ev.n;
    d.mesh = {
      parent: text(ev.parent),
      hops: num(ev.hops),
      rssi: num(ev.rssi),
      tx: num(ev.tx),
      children: num(ev.children),
      neighbors: num(ev.neighbors),
      battery: num(ev.bat),
      usb: flag(ev.usb),
      mobile: flag(ev.mobile),
      sent: num(ev.sent),
      relayed: num(ev.relayed),
      failed: num(ev.failed),
      switches: num(ev.switches),
      lost: flag(ev.lost),
      age: num(ev.age),
    };
    this._changed(d);
  }
}

function copy(d) {
  return {
    ...d,
    waiting: d.waiting && { ...d.waiting },
    status: d.status && { ...d.status },
    info: d.info && { ...d.info, caps: d.info.caps && [...d.info.caps] },
    mesh: d.mesh && { ...d.mesh },
  };
}
