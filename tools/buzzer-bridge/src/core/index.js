// Everything the bridge needs that runs in Node and in the browser.
export { BridgeCore, API_VERSION } from './bridge.js';
export { ApiHost, errorData } from './api.js';
export { GatewayLink } from './gateway-link.js';
export { ManualClock, systemClock } from './clock.js';
export { ApiError } from './errors.js';
export { PRESETS } from './presets.js';
export { BOARDS, BOARD_CAPS, CAP_WORDS, playerCaps, requireCaps } from './caps.js';
export { SimGateway } from '../sim/sim-gateway.js';

import { BridgeCore } from './bridge.js';
import { ApiHost } from './api.js';
import { GatewayLink } from './gateway-link.js';
import { systemClock } from './clock.js';
import { SimGateway } from '../sim/sim-gateway.js';

// A bridge on a transport; with simulate a simulated gateway and buzzers.
// client: the name the gateway's hello gets (a hub shows it); mode: the
// mode it names (`presentation`, `showtime`, `api`; GatewayLink); needs:
// the capability words after 1.0 the program cannot work without; diagnose:
// where the diagnostic log goes (Diagnose; in Node a DiagnoseFile), null: none.
export function createBridge({ transport = null, simulate = 0, named = 0.5, clock = systemClock, random = Math.random, version, client = 'buzzer-bridge', mode = null, needs = null, diagnose = null } = {}) {
  const sim = transport ? null : new SimGateway({ clock, random });
  const link = new GatewayLink(transport ?? sim, { clock, client, mode, needs });
  const core = new BridgeCore(link, { clock, random, version, diagnose });
  const host = new ApiHost(core, { sim });
  if (sim && simulate > 0) sim.add({ count: simulate, named });
  return {
    link,
    core,
    host,
    sim,
    start: () => {
      core.diagnose.start();
      link.start();
    },
    stop: async () => {
      core.diagnose.stop(); // first: the gateway is not lost, the run ends
      await link.stop();
    },
  };
}
