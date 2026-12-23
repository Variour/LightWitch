---
title: USB link
description: NDJSON protocol of the USB serial port and the device states of the Buzzerboard.
audience: developer
---

# USB link

A LightWitch device speaks NDJSON on its USB serial port (USB-Serial-JTAG on
the ESP32-C5/S3, the UART bridge on the ESP32, TinyUSB CDC on the ESP32-S3
hub next to its SD card drive). One JSON object per line, at
most 2048 bytes per line to the device and 512 from it (see "Scenes and
direct mode"). Commands carry `"ns"` and
`"cmd"`, replies and events carry `"ns"` and `"ev"`, and an optional `"id"`
(integer, or a string of 1-16 characters) is echoed in the reply.

Builds with `FEATURE_GAME=1` (esp32c5, esp32c6 and the hubs esp32c5-hub,
esp32s3-hub) have the link; the lamp builds esp32c3, esp32dev and esp32s3
do not.

## Namespaces

| Namespace | Version | Who | Purpose |
|---|---|---|---|
| `link` | 0 | any device | `hello`, `ping`, `bye` |
| `game` | 0 | bridge | game session and rounds (gateway protocol v0) |
| `config` | 0 | any device | WiFi list, charge target, maintenance AP |
| `test` | 0 | any device | factory test |
| `fleet` | 0 | bridge | fleet commands to the mesh, status of every device |
| `hub` | 0 | hub as bridge | catalog questions for the hub's session log, the group picked at the hub, the client's settings on the hub's screen |
| `core` | 0 | any device | network key, key offer, pairing ([Protocol](protocol.md#security)) |

- `link hello` makes the device the bridge until its next restart, except on
  a participant in a session: its link answers, it stays a participant (a
  laptop it charges on cannot take it over). A hub shows the program's name
  from `"client":"game-console"` (printable ASCII, up to 23 characters) in its
  Einstellungen. `"mode"` (since 2026-12-12, optional) names how the program
  uses the devices ([glossary](glossary.md), "Modes"): `"presentation"`,
  `"showtime"` or `"api"`; a quiz console sends `presentation` or `showtime`,
  any other program `api`. The hub reads a hello without a known mode as
  `api`, or as `showtime` from the
  client `game-console`. It shows the mode in its header
  and writes it into the session log's folder name ([hub.md](hub.md),
  "Session log"). `"time"` (since 2026-12-22, optional) is the computer's time
  in UTC, whole seconds since 1970; a hub without a better source takes it for
  its clock ([hub.md](hub.md#date-and-time)). Send it with every hello; other
  devices and older firmware ignore it. `"caps"` and `"needs"` (since
  2026-12-22, optional) let a hub say which part is older (see "Which part is
  older"). Its reply
  lists every namespace: `"spaces":{"link":0,"game":0,"config":0,"fleet":0,"test":0}`,
  and the features beyond them in `caps` ([compatibility.md](compatibility.md),
  "USB link feature words"): `"lage2"` for
  `hold` `waehlen`, `allow`, `hold` with `idle` and `belegung` (see "`hold` in
  `game round`"), `"latejoin"` for a login that stays
  open for the whole session (see "Goodbye"), `"room"`
  for the room colour in the `session` line (see "Room colour"), `"raise"`
  for `raise` in `game round` and the `help` line (see
  "Melden" and "Help key"), `"multi"` for a list in `correct` (see
  "Several right answers"), `"pause"` for `game pause` (see "Pause"), `"share"` for `game share`
  (see "Shared buzzers"), and on a hub `"hub"` for the
  `game hub` lines (see "The hub's own actions"). A hub also lists `"hub":0` in `spaces` and
  `"settings"`, `"poll"`, `"corrections"`, `"mark"`, `"flow"` and `"fit"` in `caps` (see "`hub`
  (hub as bridge)"). Every gateway of release 1.0 lists all words but the hub's; a client
  checks only those. The reply also carries the
  gateway's own `ver`, `board` and `hw` (see "Version, board and
  capabilities").
- Any device can be the bridge. On a Buzzerboard, while the link is open after
  `hello`, a soft white pulse runs from the USB-C end down the column over the
  device's own colours (`config look`), or over blue without them.
- A `config` or `test` line opens the link without `hello`, so a device
  answers on USB without becoming the bridge (factory test, setup).
- `game` and `fleet` need a `hello` first; without it they get the error `no_hello`.
- While the link is open, log lines stay off the port. The link closes after
  10 s without a line; send `link ping` every few seconds to keep it open.
- A hub ends a session of the console's 30 s after the link closed (`link
  bye`, 10 s without a line, "Laptop trennen"), unless the console sends
  `link hello` again or "Offen halten" at the hub keeps it (owner,
  2026-12-11). End the session with `game end` before `link bye` when the
  console quits on purpose.
- At boot the device sends `{"ns":"link","ev":"boot"}` once, on a line of
  its own. Its link is closed then: a host that kept the port open across the
  restart sends `link hello` again.
- Lines that are not JSON objects with `ns` (boot messages, log lines before
  the link opens) are not part of the protocol.

## Which part is older

The program sees in the reply to `link hello` whether the gateway has what it
needs. A hub says the same on its screen, on the page with the laptop and in
Einstellungen, and names what to update. It speaks up where something does not
fit; the link and the session go on.

`{"ns":"link","cmd":"hello","link":0,"id":1,"client":"game-console","caps":["lage2","avatar","pause","share"],"needs":["settings"]}`

- `caps`: every feature word the program knows, the same words as in the
  reply. `needs`: the ones it cannot work without. Both are optional arrays of
  strings; a program without them gets no hint.
- "Hub ist älter als das Programm auf dem Laptop": `link` is newer than the
  hub's, or `needs` holds a word the hub does not have.
- "Das Programm auf dem Laptop ist älter als der Hub": `link` is older than
  the hub's, or `caps` lacks `pause` or `share`, which a tap at the hub brings
  into the program's session.
- After `link bye` or the error `version` the hint stays for two minutes, for
  a program that stops on it.
- A hub that does this lists `"fit"` in `caps`; other devices and older
  firmware ignore both fields.

The bridge sends `caps` with every hello, and `needs` when the program that
embeds it names them (`createBridge({ needs })`).

## Errors

`{"ns":"link","ev":"error","id":…,"code":"…","refNs":"…","refCmd":"…","field":"…","msg":"…"}`

Codes of the gateway protocol (`bad_json`, `bad_field`, `unknown_ns`,
`unknown_cmd`, `line_too_long`, `version`, `session_active`, `no_session`,
...) plus:

| Code | Meaning |
|---|---|
| `no_hello` | `game` or `fleet` without a `link hello` |
| `unknown_round` | `hub correct` or `hub strike` for a round the hub does not have, of another kind or struck (see "`hub` (hub as bridge)") |
| `unsupported` | `config ap` on a device that runs a fallback AP (every board except the Buzzerboard) |
| `store_failed` | the WiFi list, the charge target, a Hall calibration or the vibration level could not be saved |
| `busy` | `fleet`: earlier commands are still being repeated; `test`: another test runs, the key is still being measured (`hall-cal`), a test sound plays (`sound`) or a test pattern runs (`vibration`) |
| `no_usb` | `test charge` without USB power and a charger |
| `no_hall` | `test hall` and `hall-cal` on a device without Hall keys, or for a key whose sensor does not answer |
| `no_sound` | `test sound` on a device without a piezo |
| `no_vibration` | `test vibration` and `config vibration` on a device without the vibration motor's driver |
| `no_readings` | `test hall-cal`: the sensor stopped delivering readings for 15 s |
| `cal_incomplete` | `test hall-cal` `save` before `rest` and `pressed` were measured on this link |
| `no_sensor` | `test motion` on a device without a motion sensor |
| `session_active` | `fleet` (except `brightness` and `volume`) while the bridge runs a game session; `test leds/keys/charge/light/hall/hall-cal/sound/vibration/motion` on a participant in a session |
| `hub_role` | `game session` and `mesh test` on a tutor hub, starting a session on a main hub while another main hub without a room of its own is in reach, and starting `mesh test` while any other main hub is in reach ([hub.md](hub.md#several-hubs)); `msg` says which |
| `hub_local` | every `game` and `hub` command while the hub runs a session started at the hub (see "The hub's own session") |
| `no_settings` | `hub setting` before a `hub settings` with a title |
| `unknown_card` | `hub card` for a `key` that the last `hub flow` did not name |
| `updating` | `game session` while the device's own update runs, from `fleet update` on until the update ends; send it again once the device is back |
| `link_closed` | `link hello` for 60 s after "Laptop trennen" at the hub; `msg` names the seconds left |

## `game` (bridge): additions

Additions to the gateway protocol v0 (firmware spec "Lage v0" and the
owner's decisions of 2026-11-10). Everything else in `game` is as in the
gateway protocol.

### Version, board and capabilities (`ver`, `board`, `hw`, 2026-12-08)

From firmware 1.0.0, `join` and `device` lines and the `link hello` reply
carry the device's identity:

- `ver`: the firmware version, `1.0.0` for a release, `1.0.0-pr.522.311`
  for a PR build, `1.0.0-dev` for a local build.
- `board`: `buzzerboard-rev1`, `buzzerboard-rev2`, `hub-c5-lcd35`,
  `hub-s3-lcd35` or `unknown`.
- `hw`: the capability mask as a number; bit n is the word with bit n in
  [compatibility.md](compatibility.md) ("Capability words"). It is the
  board profile plus the device's equipment (`config equip`).

`{"ns":"game","ev":"device","n":7,"mac":"02:00:00:00:00:07","fw":"4a45fc32","proto":2,"bat":81,"chg":false,"rssi":-48,"round":0,"seq":1,"named":true,"chosen":false,"ver":"1.0.0","board":"buzzerboard-rev1","hw":2291}`

On the radio: the last 15 bytes of `QuizStatus`
([mesh-compatibility.md](mesh-compatibility.md)).

### Orientation (`lage`)

A Buzzerboard in a game session reads its orientation sensor
(LSM6DS3TR-C accelerometer, every 100 ms). Directions are as seen by the
person holding the device:

| `lage` | Held | up | right | down | left | trigger left / right |
|---|---|---|---|---|---|---|
| `hochkant` | upright in one hand, USB-C at the top | UP | RIGHT | DOWN | LEFT | - |
| `quer` | landscape, buzzer right, LED column at the top | LEFT | UP | RIGHT | DOWN | L2 / L1 |
| `quer-links` | landscape, buzzer left, LED column at the bottom | RIGHT | DOWN | LEFT | UP | R1 / R2 |
| `liegend` | flat on a table, front up | UP | RIGHT | DOWN | LEFT | - |

- Owner, 2026-11-28: only a clear tilt counts. The device stands on an edge
  when at least half of gravity lies in the front's plane (30 degrees out of
  flat, also held at a slant toward the face) and that part lies within
  30 degrees of the edge's axis. Flat, front up: `liegend`. A new orientation
  counts after 2 s of stable holding. Upside down (USB-C at the bottom),
  front down and anything in between are no orientation: the last one stays.
- Owner, 2026-12-07: a device turns only when the console asks for it, never
  by itself. With `hold` `frei` the key mapping in use stays, whatever the
  device does. The console asks with `hold` `waehlen` (players choose) or
  sets one orientation for everyone with `hochkant`, `quer` or `liegend`
  (see "`hold` in `game round`").
- With `hold` `waehlen` (owner, 2026-11-28): one white light runs around the
  ring toward the turn and Enter pulses white. Enter takes the new
  orientation; while the offer shows, Enter does nothing else (no release,
  no anonymous result). `liegend` keeps the key mapping in use and offers
  nothing.
- The device shows a switch once: the direction colours (up green, right
  blue, down red, left yellow) run once around the D-pad and on to their
  keys, then one LED runs through the column in its new reading direction.
  The keys take the new mapping at once. `hochkant` and `liegend` share a
  mapping and switch without it.
- Until an orientation is known the device reads its keys as in
  `hochkant`. Devices other than the Buzzerboard have no sensor and never
  report one.
- Key colours in `game round` belong to logical keys: `"keys":{"up":"green"}`
  lights the key that is up as the device is held (in `hochkant` and
  `liegend` the UP key, as before).
- Choice rounds: answers 1-4 stay up, right, down, left, and their keys
  light in the direction colours above, by logical direction: free dimmed,
  the given one bright, the others off. Right and wrong show on the ring and
  the column, never on a key: the right key keeps its colour. The console
  may keep sending colour names in `keys`; for choice the device ignores
  them and takes only the key names. Up and Down of a scale light green and
  red.
- The LED column fills in reading direction: from the bottom in `hochkant`
  and `liegend`, from the left in `quer` and in `quer-links` (as held).

`join`, `device` and `value` lines carry `"lage"` when the device knows its
orientation, and leave it out otherwise:

- `join`, `device`: `lage` is the orientation the device stands in.
  `belegung` is its key mapping in use (`hochkant` until one is chosen). A
  device sends its
  status at once when it takes a new orientation and when its key mapping
  changes, so a `device` line follows right away.
- `value`: `lage` is the key mapping the input was read in.

A `device` line also carries `"rest"` after `lage` when the device reports
its rest state (provisional, [Technical log](techlog.md#rest-state)):
`still`, `restless`, `held`, `carried` or `face-down`. It is left out in an
anonymous round.

`{"ns":"game","ev":"device","n":7,"mac":"02:00:00:00:00:07","fw":"4a45fc32","proto":2,"bat":81,"chg":false,"rssi":-48,"round":23417,"seq":2,"named":true,"chosen":false,"lage":"quer","belegung":"quer"}`

### `live`: keys and orientation during login

Owner, 2026-11-28: while login is open and no round runs, an admitted
device reports the keys it holds and its orientation on every change, for a
live view of the devices on the login screen. Never during a round (idle
only), so no answer leaves a device this way. The device sends each new
state three times (at 0, 150 and 450 ms), so one of them misses the
bridge's invite hop; the same line may come up to three times. The teacher
device sends none.

`{"ns":"game","ev":"live","n":7,"keys":["up","buzz"],"lage":"quer","pose":"quer"}`

| Field | Meaning |
|---|---|
| `keys` | the physical keys held now (`buzz`, `up`, `down`, `left`, `right`, `enter`, `l1`, `l2`, `r1`, `r2`), `[]` for none |
| `lage` | the orientation whose key mapping applies; left out for none yet (reads as `hochkant`) |
| `pose` | the orientation the device stands in; left out for none. Differs from `lage` while the key mapping stays (`frei`, `fest`), a new orientation waits for Enter, and for `liegend` |

### `hold` in `game round`

| `hold` | Devices |
|---|---|
| `frei` (default, may be left out) | keep the key mapping in use; they never offer or switch by themselves |
| `waehlen` | offer a new orientation, Enter takes it (see above) |
| `auto` | follow their orientation by themselves after 1 s; `liegend` keeps the mapping |
| `hochkant`, `quer`, `liegend` | every device takes this orientation's key mapping at once, without turning or Enter (owner, 2026-12-07: the console sets it for everyone, e.g. "lay down" or "take it in your hand"). Until a device stands in it, it is locked: keys do nothing and nothing is reported. `quer-links` counts as `quer` and takes its own mapping. |
| `fest` | the key mapping in use when the round opens stays for the whole round |

- `allow` (optional, absent = all): the orientations that count, a list of
  `hochkant`, `quer`, `quer-links` and `liegend`, each at most once. With `waehlen` only these
  are offered, with `auto` only these are followed. With `hochkant`, `quer`
  or `liegend` these meet the request; the list must hold the hold's
  orientation (for `quer`: `quer` or `quer-links`). Not with `frei` and
  `fest` (`bad_field`). On the radio in the high nibble of the `QuizState`
  `hold` byte (bit 4 hochkant to bit 7 liegend, 0 = all).
- Also with `idle` (since 2026-12-07), all but `fest`: the console asks
  between rounds, e.g. `waehlen` at the start or `liegend` to lay the
  devices down. Like type, keys and scale, `hold` and `allow` are fixed for a
  running round (`round_fixed`); a new request takes a new round id.
- A device that does not stand in the requested orientation, also between
  rounds: the status dot pulses slowly white, and one white light runs
  around the ring once per 1.4 s in the direction to turn the device
  (clockwise from `hochkant` to `quer`); to or from `liegend` the ring
  pulses white. While a round is announced or open it is locked as well:
  key LEDs and column off. A closed round shows its result in any
  orientation. The moment it comes to stand in it, the ring glows green for
  1 s; between rounds Enter then pulses white until it is pressed, as the
  confirmation for the console's turn message. The console sees who meets
  the request from `lage` in the `device` lines.
- Only a known orientation that does not match locks a device. A device
  without a known orientation (no sensor, or none accepted yet) is never
  locked; its inputs carry no `lage`.

### `firstOnly` in `game round`

`{"ns":"game","cmd":"round","round":23418,"type":"choice","phase":"open","keys":{"up":"white","right":"white","down":"white","left":"white"},"firstOnly":true}`

| `firstOnly` | Devices |
|---|---|
| `false` (default, may be left out) | one press gives the answer, Enter releases it (see "One press gives the answer"); the last answer given counts |
| `true` | only each device's first answer counts |

- For `race`, `scale` and `choice` (`bad_field`, "only for race, scale and
  choice"); a boolean (`bad_field`, "firstOnly must be a boolean"). Like
  type, keys, scale and `hold`, `firstOnly` is fixed for a running round:
  send the same value with every `game round` line of the round
  (`round_fixed`).
- `choice`: the first answer key pressed is the answer; the other answer
  keys go dark and do nothing.
- `scale`: Up and Down set the value as usual; it goes out 1 s after the
  last tap (instead of 150 ms) and then stays, further taps do nothing.
- `race`: one press counts anyway.
- The bridge keeps each device's first value with its `t` and ignores later
  reports of that device in the round, so `value` lines carry only the
  first answer. A device that restarts in the round shows the answer the
  bridge holds.
- On the radio the flag is bit 0 of the `QuizState` header `flags`.

### `input` in `game round`

Optional. Sets the round's input rule instead of the preset of `type`
(docs/game-building-blocks.md). The bridge sends it to the devices as
`QuizRules` (message type 47) with each `QuizState` of a burst and every
2 s after one; devices without it run the preset.

`{"ns":"game","cmd":"round","round":23424,"type":"choice","phase":"open","keys":{"buzz":"white","enter":"white"},"input":{"mode":"pick","values":{"buzz":1,"enter":2}}}`

- `mode`: `once`, `pick`, `counter` or `log`. `log` goes with type `move`, and only with it.
- `values` (once, pick, log): key name to value 1-254; every key must be in `keys`.
- `up`, `down`, optional `confirm` (counter): key names from `keys`.
- `min`, `max`, `firstDown`, `firstUp` (counter): `min <= firstDown <= firstUp <= max`, 0-254.
- `repeat` (counter): holding `up` or `down` steps on.
- `sendDelayMs`: 0-5000, absent 0.
- `release` (pick, and counter with `"confirm":"enter"`): Enter held for 1 s releases the value given; not with `firstOnly`, and in `pick` Enter takes no value (`bad_field`, "release: pick without a value on enter or counter with confirm enter, not with firstOnly"). Absent false. On the radio bit 2 of the `QuizRules` `flags`.
- The rule takes `firstOnly` from the round. A round keeps its `input` like its `keys`.

### One press gives the answer, Enter releases it

Owner, 2026-11-18 (`gestaltung-buzzer/SYSTEM.md`, "Entscheidungen v7"). The presets of `choice` and of `scale` with `"confirm":"enter"` use `release` unless the round has `firstOnly`.

- `choice`: a direction key gives the answer at once; the other keys then do nothing. Enter held for 1 s releases the answer, then every answer key is free again. A `choice` whose `keys` name `enter` has five answers: Enter is answer 5 and the first press stays.
- `scale` with `"confirm":"enter"`: Up and Down set the value, Enter gives it, Enter held for 1 s releases it.
- The centre key (owner, 2026-12-07: shown as "Mitte" with its symbol, an X without a centre, four lines toward the corners between the directions; `enter` on the link): a press counts when it is let go, and only when no direction key was held during it. A tap never releases an answer; held for 1 s it releases it at once. While it is held toward a release, Enter brightens from Aktiv toward full and the column fills white in reading direction; full means released, and the whole column flashes white for 0.3 s. Let go before, the column goes dark and nothing happens. This keeps a press of the centre key "to confirm" right after an answer, or rolling over the D-pad, from taking the answer back.
- A release goes out as a report with value 255 and a new `valueSeq`. The bridge then holds no value for the device and its `value` line carries `"v":null`: count the device as not answered. The device keeps resending the release until the echo shows no value.

### `anonymous` in `game round`

`{"ns":"game","cmd":"round","round":23425,"type":"choice","phase":"closed","keys":{"up":"white","right":"white","down":"white","left":"white"},"correct":2,"anonymous":true}`

- For `choice`, `scale`, `votes` and `move` (`bad_field`, "only for scale, choice, votes and move"), a boolean (`bad_field`, "anonymous must be a boolean"); absent false. Fixed for a running round like `firstOnly` (`round_fixed`).
- Devices show that an answer is in, not which one (owner, 2026-12-21), so nobody beside the player reads it:
  - `choice`: with an answer the answer keys go dark, the ring and Enter light white; Enter pulses until the echo confirms it. After the close Enter stays white, dimmed.
  - `votes`: the own votes are white, one group per vote; the keys glow while votes are free, whatever got a vote.
  - `scale`: the value stands on the column in white for 2 s after each press, with `"confirm":"enter"` until Enter logs it in; then the ring alone shows white. The next press shows the value again. A `via` `"tilt"` scale shows it all the time, in white.
  - `show` layers: `$choice` is white, a `bar` with `$value` follows the rule for `scale`.
- After the resolution they show no result colours: the ring warm white faint, Enter breathes white; pressing Enter shows the result for 3 s. A rainbow scale shows the right step as well.
- On the radio bit 3 of the `QuizState` header `flags`.
- Owner, 2026-11-22: an anonymous question holds for every player, and nothing may tie an answer to a device. The link sends no `value` line for this round, only the sums of every device with `"scope":"round"`, see "Sums" below.
- The bridge keeps each device's value in RAM for the echo until the next round, as in every round. The reports on the radio still carry the device number.
- In a `move` round (owner, 2026-12-07, Felder ganz anonym): every device but the Presenter-Buzzer sends its `key` lines under a pseudonym with its colour mark, in both anonymity modes, see "Colour marks in move rounds" below. The Presenter-Buzzer's lines keep its number.

### Three levels of anonymity (owner, 2026-12-04)

| Level | Who | What the link sends |
|---|---|---|
| 1 visible | every player who made no choice (the default) and every player who chose the name | lines with the number |
| 2 hidden | a player who chose anonymous, in the anonymity mode `hidden` (the default) | lines with the number and `"hidden":true` |
| 3 secret | a player who chose anonymous, in the anonymity mode `secret`; every player in an anonymous question (`anonymous` in `game round`) | sums and pseudonyms, never the number |

Level 2 is the regular anonymity of a quiz: the console keeps everything and
only hides it, and the player can lift it at any time by choosing the name,
also for the answers given before. Level 3 is for secret votes and stays out of
the regular game; nothing ties an answer to a device there.

### Players who play anonymously (owner, 2026-12-04)

A device plays anonymously by its own choice when its player chose
anonymous (`"named":false`, see "Named or anonymous" below). The teacher
device never counts as such, a device whose status has not arrived yet
always. In the anonymity mode `secret` (see "Anonymity mode") no line ties
a value or a key press of such a device to its number:

| Round | What the link sends for it |
|---|---|
| `choice`, `scale`, `votes` | no `value` line; its values go into the sums with `"scope":"self"`, and only while at least 3 admitted devices play anonymously by their own choice. Below that its values do not leave the bridge. |
| `race` | `value` lines under a pseudonym: `{"ns":"game","ev":"value","n":4711,"anon":true,"round":23419,"v":1,"vseq":1,"t":412,"arr":2,"late":false}`, without `rssi`, `bat` and `lage` |
| `letgo` | `value` lines under the pseudonym, without `rssi`, `bat` and `lage`, as in `race` |
| `move` | `key` lines under the pseudonym, without `lage`: `{"ns":"game","ev":"key","n":4711,"anon":true,"round":23417,"key":"up","kseq":3}`. `key` is the key as the device read it. Presses of an earlier round stay out. |

- The pseudonym is a number of 1000-9999, drawn by the bridge at random the
  first time the device appears in a round, unique in the round, and new in
  every round. Keep no score across rounds for a pseudonym.
- `winner` in `game round` and `n` in `game answering` take the pseudonym
  of the running round; the bridge puts the device's number on the radio.
  Another pseudonym gives `bad_field` ("winner must be 0-999 or a pseudonym
  of this round", "n must be 0-999, a pseudonym of this round, or null").
- `join`, `device`, `live` and `teacher` lines keep the number: the console
  sees who takes part, never what the device answered.
- A device chooses during login only, so its choice holds for a whole round.

### Colour marks in move rounds (owner, 2026-12-07)

In a `move` round each device that plays under a pseudonym gets a colour
mark: every device but the Presenter-Buzzer in an anonymous round, each device
that plays anonymously by its own choice in any other. Its ring lights in the
mark for the whole round, and its `key` lines carry it, so the console draws
the pill of the pseudonym in the same colours and every player finds their
own:

`{"ns":"game","ev":"key","n":4711,"anon":true,"round":23417,"key":"up","kseq":3,"mark":["red","blue"]}`

- `mark` lists one colour, or two: then the ring shows the first on its
  upper right and lower left quarter (rev 1: those corners), the second on
  the other two. Draw such a pill
  in both colours.
- Colours: `red`, `green`, `yellow`, `blue`, `magenta`, `cyan`. The bridge
  gives each colour alone first, then pairs of two, unique in the round; past
  21 devices marks repeat. It draws them at random and hands them out in
  random order, so a mark says nothing about the device number. New in every
  round, like the pseudonym.
- In the mode `hidden` a device that plays anonymously by its own choice
  carries its mark in its `key` lines with the number and `"hidden":true`.
- On the radio the bridge sends the marks as `QuizMarks` (type 62) with each
  `QuizState` page of a burst and every 2 s after one.

### Room colour (`color` in the `session` line, owner, 2026-12-10)

Every device that can bridge a session has a room colour: yellow from the
factory, the standard session's colour (owner, 2026-12-15); on a hub
changeable under Hub, Einstellungen, Raumfarbe outside a session, and a hub
that keeps a room of its own beside another takes a colour no other room in
reach has. The bridge's invites and admissions carry it; a device's
invite ring pulses in it, a member shows it when it joins and on the centre
key between rounds. The `session` line names it as `"color"`: `turquoise`,
`green`, `yellow`, `orange`, `red`, `pink` or `blue`. The console cannot set
it. When the hub changes it, a `session` line without `id` follows.

### Anonymity mode (`anonymity` in `game session`, owner, 2026-12-04)

`game session` takes `"anonymity":"hidden"` (absent: hidden) or
`"anonymity":"secret"`; the `session` event says which mode applies:

`{"ns":"game","cmd":"session","session":4711,"channel":6,"login":true,"anonymity":"hidden"}`
`{"ns":"game","ev":"session","session":4711,"channel":6,"fleet":0,"login":true,"active":true,"anonymity":"hidden","ask":false}`

| Mode | Devices that play anonymously by their own choice |
|---|---|
| `hidden` | every `value` and `key` line with the number, as for named devices, plus `"hidden":true`; no sums and no pseudonyms for them |
| `secret` | as in "Players who play anonymously": sums, pseudonyms, nothing with their number |

- Show nothing of a `hidden` line with the player. Once the device plays
  visibly (`"named":true` in its next `device` line), show all of it, also
  its earlier answers of the session. Back to anonymous hides it all again.
- An anonymous question (`anonymous` in `game round`) stays summed in both
  modes.
- A changed mode applies from the next round; the running round keeps its
  mode. Send `anonymity` with every `game session` of the session.
- Tell the players which mode applies before they choose: in `hidden` the
  console keeps who pressed what.

`{"ns":"game","ev":"value","n":7,"round":23419,"v":1,"vseq":1,"t":412,"arr":2,"late":false,"rssi":-48,"bat":81,"hidden":true}`

### Asking for the choice (`ask` in `game session`, owner, 2026-12-04)

`"ask":true` in `game session` (absent: false) asks every player to choose
name or anonymous now. Only with `"login":true`; the bridge drops it when
login closes or with the next `game session` without it.

`{"ns":"game","cmd":"session","session":4711,"channel":6,"login":true,"anonymity":"hidden","ask":true}`

- The devices offer the choice only while the console asks. Without it
  Up and Down do nothing at login, and a device plays visibly.
- Show the players what the choice means while asking: the console shows
  a slide that explains the level and lists who has chosen
  (`"chosen":true` in `join` and `device`).
- Ask only when the presenter wants it; a regular quiz does not ask.
- `"ask":"yes"` gives `bad_field` ("ask must be a boolean").
- On the radio: bit 0 of `inviteFlags` in `QuizInvite`; a device keeps the
  choice open for as long as it keeps the login open after an invite.

### Sums (`answered`, `tally`)

`choice`, `scale` and `votes` report the summed devices (every device in an
anonymous round, else the devices that play anonymously by their own
choice) in two lines. `scope` says which group: `round` or `self`.

- `{"ns":"game","ev":"answered","round":23425,"scope":"round","count":9}`
  whenever the number of their answers changes, also while the round is open,
  and once at the start of the round with 0.
- Once the round is closed: one `tally` line per value whose count changed,
  `{"ns":"game","ev":"tally","round":23425,"scope":"round","v":2,"count":4,"answered":9}`.
  `v` is the slot of the key (`choice`, 1-5) or the scale value, `count`
  the devices holding it now, `answered` the summed devices with a value.
  In a `votes` round `v` is the answer (1 up, 2 right, 3 down, 4 left),
  `count` the votes on it and `answered` the summed devices with at least
  one vote.
  At the close every value of the round's range comes once, also with
  `count` 0; after that only changes.
- Late values and releases do not count.
- After `link hello` the round's `answered` comes again, and its `tally`
  lines too if it is closed.
- Close a round before the next one starts: the next round ends its sums.

### `ended` in `game round`

`{"ns":"game","cmd":"round","round":23431,"type":"idle","ended":true}`

- Only for `idle` (`bad_field`, "only for idle"), a boolean (`bad_field`, "ended must be a boolean"); absent false. Fixed for a running round like `anonymous` (`round_fixed`).
- Owner, 2026-11-28: a block of the quiz ended ("Runde beendet"). The console sends it with the final standings of each block. The devices fill the column once in white in reading direction (1.5 s), then the column goes dark and the ring glows steady white at the dimmed level until the next state. While login is open, the naming display takes precedence.
- On the radio bit 4 of the `QuizState` header `flags`. Devices before this flag ignore it and stay dark as in every idle round.

### Presenter-Buzzer (`game` event `teacher`)

Owner, 2026-11-18: one Rev-1 buzzer per session can be the Presenter-Buzzer. Since 2026-12-08 it is a remote and plays in no round (it sends no `value` lines); it stays easy to spot.

- Set the role on the device with `config role` (below). The device stores it and joins every session on its own when invited, without a buzz press and without an animal name.
- `join` and `device` lines of the teacher end with `"teacher":true`. Admit it like any device.
- A key held for 1 s arrives as `{"ns":"game","ev":"teacher","n":2,"mac":"aa:bb:cc:dd:ee:ff","key":"right","hold":true}`. `key` is the key name as in `keys`; `hold` is always true. The centre key held is the pause (see "Pause") and sends none.
- Console mapping: Right held = next, Left held = back, buzz held while a round is open = close it, a direction held in a closed `choice` = mark that answer correct and resolve.
- The device shows no round; its keys light for the hub's stages (hub.md, "Presenter-Buzzer"). A look the console sends to its number shows. Its status dot flashes white twice every 2 s (the warnings of the dot come first); between rounds every fourth column LED glows faintly white. While a key is held toward its hold, the column fills white in reading direction over 1 s; full means sent, the whole column flashes white for 0.3 s and the held key lights white until it is let go.
- On the radio type 48 `QuizTeacher`: `hold` 0 for every press (the hub's remote; the link passes it on to no console), `hold` 1 for a hold; bit 5 of the `QuizStatus` flags, see [mesh-compatibility.md](mesh-compatibility.md).

### Goodbye from a device (`game` event `bye`, owner 2026-12-10)

Login can stay open for the whole session: latecomers join with a press,
and players come and go with the power key. A member that goes says so:

- `{"ns":"game","ev":"bye","n":7,"mac":"aa:bb:cc:dd:ee:ff","off":true}`: switched off with the power key (or fleet `off`). The device keeps its number and its session; switched on while the session runs, it joins again by itself (`join` with `"rejoin":true`). Show it as away until then.
- `{"ns":"game","ev":"bye","n":7,"mac":"aa:bb:cc:dd:ee:ff","off":false}`: it left the session at the device (buzz and Enter held 3 s). Its number is free; the gateway has dropped it from its table, as after a `release`.
- One line per goodbye; the gateway drops the further copies. The hub counts a device switched off as away at once.
- While a round is announced or open, or a device is in direct mode, the gateway leaves its channel for invites only every 3 s instead of every 300 ms.
- On the radio the `QuizStatus` header `flags`, see [mesh-compatibility.md](mesh-compatibility.md).
- `link hello` lists `"latejoin"` in `caps`.

### Melden (`raise` in `game round`, owner 2026-12-15)

Raising hands in a normal lesson: a race round with `"raise":true`, the
key `buzz` alone, without `firstOnly` and `input`; anything else gets
`bad_field` `raise` ("only for race with keys buzz alone").

`{"ns":"game","cmd":"round","round":812,"type":"race","phase":"open","keys":{"buzz":"white"},"raise":true}`

- Buzz raises the hand: a `value` line with `"v":1` and `arr`, the place
  in the order of arrival. The centre key held 1 s puts it down: `"v":null`,
  `"arr":0`. Raised again, it gets a new `arr` at the end of the line.
- `game answering` calls a device on: its hand goes down (`"v":null`), it
  shows green and raises no hand until `answering` names another device
  or 0. `ms` is not needed.
- The device shows a raised hand white until the gateway echoes it, then
  yellow; the next in line also lights the column yellow. The others show
  a dim yellow ring.
- The `state` line carries `"raise":true`. On the radio bit 0 of `flags2`
  in `QuizState`; the echo of a raised hand is its place in line, 1-126
  (1 = next), see [compatibility.md](compatibility.md#quizstate-flags2).
- A new round takes every hand down.

### Help key (`game help`, owner 2026-12-15)

A device's help key (R1 on Rev 2, Up and Down held 2 s on Rev 1, see
[hub.md](hub.md#help-key)) marks a problem with a running number 1-255.

- A member of the session: one line per number,
  `{"ns":"game","ev":"help","n":7,"mac":"aa:bb:cc:dd:ee:ff","seq":12}`.
- Outside the session the device's fleet `status` line carries `help`
  (see "`status` event").
- The device sends the number in its status for 60 s, at once and twice
  more in a session; a second press within 10 s makes no new number. Take
  each number of a device once.

### The hub's own actions (`game hub`, owner 2026-12-07)

The hub runs a session and its rounds from its touch screen, with or
without a console. Without a console the hub leads: it admits devices, runs
its rounds and takes the Presenter-Buzzer as its remote (hub.md,
"Presenter-Buzzer"). It stores the session and picks it up again after a
restart.

With a console connected and a session the console started, the console
leads. The hub applies its actions to
the bridge at once and reports each in one `game hub` line, sent before the
`session` or `state` lines the action causes. Take each
action over as if the console had sent it. Next and back are wishes (`do`):
carry them out in the console.

| Line | The hub |
|---|---|
| `{"ns":"game","ev":"hub","did":"start","round":51234,"preset":"choice","answers":3,"anonymous":true,"seconds":30}` | started a round of its own; `anonymous` and `seconds` only when set; `"multi":true` for a Quizfrage with several right answers; `"votes":3` with the preset `votes`; `"min":0,"max":10` with the preset `scale` |
| `{"ns":"game","ev":"hub","did":"close","round":51234}` | closed the open round |
| `{"ns":"game","ev":"hub","did":"correct","round":51234,"correct":2}` | marked answer slot 2 correct and closed the round; `"correct":[1,3]` for several right answers; `"correct":null`: took the Auflösung back, the round stays closed |
| `{"ns":"game","ev":"hub","did":"verdict","round":51234,"n":7,"verdict":"wrong"}` | rated number 7's race answer (`right` or `wrong`); `"verdict":null` took that verdict back, with `"n":0` every one. One player wins a race: with a new `right` the winner before has no verdict; the round's winner is the player rated `right`, else the last one rated `wrong` |
| `{"ns":"game","ev":"hub","did":"corrected","round":51230,"correct":[1,3],"struck":false,"src":"teacher"}` | corrected an earlier round of the session: how it stands now. A `choice` has `correct` (a slot, a list or `null`), a race `"verdicts":[[7,1],[12,0]]` (number, 1 right or 0 wrong); `struck` true: the round counts nowhere. `src`: `hub`, `teacher` (its Presenter-Buzzer) or `tutor` (a Tutor-Hub). The buzzers show nothing of it |
| `{"ns":"game","ev":"hub","did":"call","round":51234,"n":7}` | called number 7 on in a `raise` round (`game answering`); `"n":0` for nobody |
| `{"ns":"game","ev":"hub","did":"release","n":7,"mac":"aa:bb:cc:dd:ee:ff"}` | took a device out of the session |
| `{"ns":"game","ev":"hub","did":"login","on":true}` | opened (`true`) or closed (`false`) login |
| `{"ns":"game","ev":"hub","did":"ask","on":true}` | asked the anonymous players whether they play with their name; `false` when that ended with login |
| `{"ns":"game","ev":"hub","did":"mode","anonymity":"secret"}` | set the anonymity mode (`hidden` or `secret`) |
| `{"ns":"game","ev":"hub","did":"end","session":4711}` | ended session 4711, after a confirmation on the hub, one minute after a restart without a device or console coming back, or 30 s after the link closed |
| `{"ns":"game","ev":"hub","do":"next"}` | Weiter pressed |
| `{"ns":"game","ev":"hub","do":"back"}` | Zurück pressed |

Presets of `did start`:

| `preset` | Round |
|---|---|
| `choice`, `answers` 2 | Ja/Nein: Up green, Down red |
| `choice`, `answers` 3 | Up green, Right blue, Down red |
| `choice`, `answers` 4 | Up green, Right blue, Down red, Left yellow |
| `votes`, `answers` 2-4, `votes` 3 | Stimmen verteilen over the answers of `choice` with the same `answers` and colours, 3 votes each (see "Votes rounds") |
| `buzz` | race on the buzz key (white); never `anonymous` |
| `raise` | Melden: race on the buzz key with `raise` (see "Melden"); never `anonymous`, no `seconds` |
| `scale`, `min`, `max` | 1-10, 1-5 or 0-10 with Up and Down, in the default colours |
| `pick`, `count`, `cols` | a pick round over the figures on the hub's card (see "Pick rounds and avatars"); the hub does not count it as a round |

- `seconds`: the hub closes the round after that time and sends `did close`.
  In `choice` and `scale` the devices without an answer see the time run
  down (`game countdown`).
- Race without a console: the hub gives the fastest device the answer
  (`game answering` without a time limit); Nein hands it to the next fastest.
- A device the hub asked to join (its device menu "Reinholen") has
  `"hub":true` at the end of its `join` line. The hub admits it itself when
  it leads; with a console, admit it like any device.
- `did end` (owner, 2026-12-08): the hub keeps the end of a session it did
  not start. After every `link hello` it sends `did end` again, before the
  `session` line, until another session of a console runs: a console that
  still has that session ends it as well.
- After a restart the hub picks up its stored session (`session` line with
  `"active":true`) without its round. A console that still has that session
  sends `game session` again; the hub ends a picked-up session after one
  minute in which neither a device of it came back nor a `game session`
  arrived. Compare `uptimeMs` of the `link hello` reply with the last one to
  see the restart.
- `did ask` (owner, 2026-12-07): a device that plays anonymously becomes
  visible only by a press on that device. While the hub asks, those devices
  offer the choice during login (bit 1 of `inviteFlags`, see
  [mesh-compatibility.md](mesh-compatibility.md)); a device that chooses
  its name sends `"named":true` in its next `device` line.

### The hub's own session (`local`, owner 2026-12-08)

A session started at the hub's screen is the hub's own, also with a
console on the cable: the hub leads it, and the console waits until it
ends at the hub ([hub.md](hub.md#at-the-laptop)).

| Line | Meaning |
|---|---|
| `{"ns":"game","ev":"hub","local":true}` | the hub runs a session of its own; after `link hello` it comes before the `session` line |
| `{"ns":"game","ev":"hub","local":false}` | that session ended; a `session` line with `"active":false` follows |

While it runs:

- every `game` and `hub` command answers `hub_local`; `link`, `fleet`,
  `config` and `core` work as before
- no `game` lines go out besides these two, and the `session` line after
  `link hello` says `"active":false`
- after `local` `false` the console sends its session and round again, as
  after a restart of the gateway

### `verdict` in `game round` (race)

`{"ns":"game","cmd":"round","round":23419,"type":"race","phase":"closed","keys":{"buzz":"white"},"winner":7,"verdict":"wrong"}`

| `verdict` | Winner's device |
|---|---|
| `right` (default, may be left out) | celebrates, then ring and column green |
| `wrong` | the quizmaster rated the winner's answer wrong: the column shows "wrong" (see the display below), no celebration |

- Only for `race` with a `winner` other than 0 (`bad_field`, "only for race with
  a winner"); `right` or `wrong` (`bad_field`, "verdict must be right or
  wrong"). Like `winner` it may change while the round runs; send it with
  every line that carries the winner.
- For a race the quizmaster rates, send the winner together with the
  rating: `winner` alone starts the celebration.
- On the radio: bit 1 of the `QuizState` header `flags`.

### Answer time in a race (`game answering`)

`{"ns":"game","cmd":"answering","id":12,"n":7,"ms":10000}` →
`{"ns":"game","ev":"answering","id":12,"n":7,"ms":10000}`

- The race device `n` answers now and has `ms` (1000-60000) for it; `ms`
  0 (or left out) means no time limit: the device shows the green pulse of
  the first half until it is rated, and its time never runs out. `"n":0` or
  `"n":null` ends it. `bad_field` ("n must be 0-999 or null", "ms must be 0
  or 1000-60000"), `no_session`, `bad_phase` ("answering only in a race
  round"). The same `n` and `ms` again change nothing; a new `n` or `ms`
  starts the time again.
- The answer time starts when the bridge takes the command. The bridge
  sends the device, the answer time and the time left in every `QuizState`
  (radio `proto` 2).
- Device: for the first half of the time the full column and the ring glow
  green and pulse softly once per second (a warning, not a countdown); in
  the second half the column runs down evenly in reading direction and
  turns from green to the soft orange red, the ring in the same colour.
  Time over: ring and column orange red for 0.6 s, then the column alone
  ("wrong"). Once the device answered, the display stays as it was. The
  other devices show nothing new.
- While the winner so far is rated `wrong`, the other devices that pressed
  keep their ring (white, blue once confirmed); once a winner is right they
  go dark as before.
- Rating: send `game round` with `winner` = `n` and `verdict` as above;
  `winner` on the answering device ends its answer time display. For the
  next in line after `wrong` or time over, send `game answering` with its
  number.
- Race with answer keys: `keys` may add 2-5 answer keys to `buzz`, as in
  a choice (see "Answer keys" below):
  `{"ns":"game","cmd":"round","round":23421,"type":"race","phase":"open","keys":{"buzz":"white","up":"white","right":"white","down":"white","left":"white"}}`.
  Only the answering device takes them, during its answer time and in any
  phase: they glow white at Aktiv, the first press is the answer (no change
  of mind) and shows like a chosen answer, its column stops where it was.
  The answer comes as a `value` line with `"v"` 1-4 (as in a choice), `t`
  its moment and `"answer":true`; `late` is true after the answer time.
  The bridge takes one answer per device and answer time; the race order
  (`arr`) stays. The console rates it (`verdict`).
- Without `game answering` a race works as before: the winner is green.
- On the radio the device with the turn is `turn` in `QuizState`, with
  `turnMs` and `turnLeftMs` (see mesh-compatibility.md). The field is not
  tied to races: a turn-based round can give one device its keys the same
  way, each press then a key event as in a move round.

### Countdown for the devices without an answer (`game countdown`)

`{"ns":"game","cmd":"countdown","id":13,"ms":10000}` →
`{"ns":"game","ev":"countdown","id":13,"ms":10000}`

- In an open `choice`, `votes`, `scale` or `race` (in a race while no device
  has the turn, not in Melden; `bad_phase`, "countdown only in an open
  choice, votes, scale or race"): `ms` 1000-60000 starts it when the bridge takes the command, 0
  ends it (`bad_field`, "ms must be 0 or 1000-60000"). The same `ms` again
  changes nothing. The console still closes the round itself.
- On the radio it is `turn` 0 with `turnMs` and `turnLeftMs`.
- Device without an answer (not in a rainbow scale; in a race until it
  presses): the ring is the clock, white at Aktiv, ceil(8 · left / ms) of its
  8 places clockwise from the top (rev 1: ceil(4 · left / ms) corners from
  the upper right). In a `choice` the clock stays in the answer's colour
  once the device answered (anonymous: white); in a `votes` round it shows on every device,
  brighter once its votes are all given; in a `scale` a device with a value shows its
  value as before; in a `race` a device that pressed shows its press.

### Answer keys, Enter to log in

- `choice` since 2026-11-18: Enter releases the answer given (see "One
  press gives the answer"). A `choice` whose `keys` name `enter` has five
  answers: Enter is answer 5 and the first press stays. A race with answer
  keys takes Enter as answer 5 as before.
- Answer keys of a `choice` (and of a race with answer keys): any 2-5 of
  `up` (answer 1), `right` (2), `down` (3), `left` (4) and `enter` (5, the
  centre key), e.g. `up` and `down` for true or false. The answer number
  stays with the key: true/false on Up/Down gives the values 1 and 3, and
  `correct` must be the answer of one of the round's keys (`bad_field`,
  "correct must be the answer of one of the keys"). Other sets get
  `bad_field` ("choice takes 2-5 of up, right, down, left, enter"). The device shows the
  centre key like the other answer keys (white at Aktiv, chosen: pulse toward its
  colour, rose, RGB 255, 40, 150).
  `{"ns":"game","cmd":"round","round":23422,"type":"choice","phase":"open","keys":{"up":"white","right":"white","down":"white","left":"white","enter":"white"}}`
- `scale` with `"confirm":"enter"` (`bad_field`, "only for scale", "confirm
  must be enter"): Up and Down set the value on the device only; Enter logs
  it in: the value goes out at once and then stays, further keys do nothing.
  Enter glows white at Aktiv once a value is set; the ring shows the
  confirmed value as in every scale. Without Enter no value goes out. On the
  radio the scale's `keyMask` holds Enter as well.
  `{"ns":"game","cmd":"round","round":23423,"type":"scale","phase":"open","keys":{"up":"white","down":"white"},"min":0,"max":10,"confirm":"enter"}`

### Several right answers (`correct` as a list, owner 2026-12-19)

`{"ns":"game","cmd":"round","round":23424,"type":"choice","phase":"closed","keys":{"up":"white","right":"white","down":"white","left":"white"},"correct":[1,3]}`

- A list of answer numbers in `correct` resolves a `choice` with several
  right answers. Every player still gives one answer; each right one counts.
  Each number must be the answer of one of the round's keys (`bad_field`,
  "correct must list answers of the keys"), the list must hold at least one
  (`bad_field`, "correct must list at least one answer"), and it goes with
  `choice` in phase `closed` only (`bad_field`, "a list only for choice in
  phase closed"). A list of one answer is the same as that number.
- The devices light every right key green and count the own answer right
  when it is one of them.
- On the radio bit 3 of the `QuizState` `flags2`; `correct` then carries a
  mask, bit v − 1 for the answer v ([compatibility.md](compatibility.md#quizstate-flags2)).
  A device whose capabilities lack `multi` reads one right answer only.
- `link hello` lists `"multi"` in `caps`.

### The scale's column (`colors`, `mark`, `gaps` in `game round`)

Owner, 2026-11-14 ("LED-Leiste"). They replace `redMax` and `greenMin` of
the gateway protocol.

`{"ns":"game","cmd":"round","round":23419,"type":"scale","phase":"open","keys":{"up":"white","down":"white"},"min":0,"max":10,"colors":[{"from":0,"to":10,"color":["#ff0000","#00ff00"]}],"gaps":true}`

| Field | Values | Left out |
|---|---|---|
| `min`, `max` | `min` 0-98, `max` above it and at most 99, at most 41 values (`bad_field`, "max - min + 1 must be <= 41") | required |
| `colors` | 1 zone up to one per value: `{"from","to","color"}` within `min`-`max` without overlaps; `color` one `#rrggbb` or a list of 1-41 spread evenly from `from` to `to` | lilac (RGB 160, 0, 255) for the 0 of a scale from 0, the other values the rainbow below spread from red to blue |
| `mark` | `true`: only the own value lights; `false`: every value up to it | `false` for `min` 0, else `true` |
| `gaps` | `true`: the first LED of each group of two or more LEDs stays dark | `false` |

- `bad_field` for `colors`: "colors must be a list of zones {from, to,
  color}", "colors takes 1 zone up to one per value", "a zone is {from, to,
  color}", "a zone runs from min-max to from-max", "color must be #rrggbb or
  a list of them", "color lists 1-41 colours", "zones overlap"; with
  `display` `rainbow` "rainbow takes its own colours". `mark` and `gaps`:
  "mark must be true or false", "gaps must be true or false". All four only
  for `scale` (`bad_field`, "only for scale"); fixed for a running round
  like the other scale fields (`round_fixed`).
- A value outside every zone keeps its default colour. The gateway raises
  every colour to full strength (its largest channel to 255): dark and
  bright come from the levels below, so a gradient differs by hue and
  white.
- Column, every scale (owner, levels 2026-12-16, stages 2026-12-19): each
  value glows in its colour at Grund (with `gaps` the first LED of each
  group dark), the own value at Highlight (see "Brightness stages" under
  "Display in rounds"). The own value pulses down to Aktiv until
  confirmed. A scale from 0 gives the 0 its own LED (LED1 in reading
  direction); it lights at Highlight while 0 is the value and stays at
  Grund once a value above it is chosen, also when filling. With `mark` false every value below the
  own one lights at full brightness in its own colour.
- Up to as many values as the column has LEDs (21 on rev 2, 24 on rev 1)
  each value lights its group of LEDs, the groups differ by at most one
  LED. With more values (up to 41) the value sits at value · (LEDs - 1) /
  (values - 1): the nearest LED lights at full brightness and, while the
  value lies between two LEDs, the neighbour on its side at Aktiv (0-30 on
  21 LEDs: LED 0, 1, 1, 2, 3, 3, 4 for 0-6). Filling lights every LED up to
  the value at full brightness, the upper one of the two around it at Aktiv.
- On the radio: `QuizState` `scaleLook` (bit 0 mark, bit 1 gaps, bit 2 own
  colours, bit 3 the marked middle of the hub's own Skala rounds) and, with `colors`, a `QuizPalette` frame with one colour per
  value after each state (see mesh-compatibility.md).

### Start value of a scale (`start` in `game round`)

`{"ns":"game","cmd":"round","round":23424,"type":"scale","phase":"open","keys":{"up":"white","down":"white"},"min":0,"max":10,"start":0}`

| `start` | First tap |
|---|---|
| left out | the first tap sets the middle, as before |
| `min`-`max` | Up sets `start` + 1, Down `start` - 1; at `max` Up and at `min` Down set `start` itself |

- Only for a zone scale with keys (`bad_field`, "only for scale with keys
  and zones"), within `min`-`max` (`bad_field`, "start must be min-max").
  Fixed for a running round like the other scale fields (`round_fixed`).
- Before the first tap the column shows `start` steadily in its colour;
  the device reports nothing until a tap. Count a device without a
  value as `start`.
- With `"confirm":"enter"`, Enter glows from the open on and logs in the
  value shown, also `start` itself.
- On the radio: bit 7 of the `QuizState` header `flags`; `correct` carries
  the start value.

### Rainbow scale (`display` in `game round`)

`{"ns":"game","cmd":"round","round":23420,"type":"scale","phase":"open","keys":{"up":"white","down":"white"},"min":1,"max":21,"display":"rainbow"}`

| `display` | Scale |
|---|---|
| `zones` (default, may be left out) | `min`-`max` with `colors`, `mark` and `gaps` (see "The scale's column") |
| `rainbow` | 21 steps in the rainbow colours below, for estimates: `min` 1 and `max` 21, no `colors` |

- Only for `scale` (`bad_field`, "only for scale"; "display must be zones or
  rainbow"). `rainbow` takes `min` 1 and `max` 21 (`bad_field`, "rainbow
  takes min 1 and max 21") and no `colors` (`bad_field`, "rainbow takes its
  own colours"); `mark` (default true) and `gaps` as in every scale. Fixed
  for a running round like the other scale fields.
- The value is the step, 1-21; step 1 is where the column starts in reading
  direction (from LED1 in `hochkant`). Each step lights its group of column
  LEDs: one on rev 2, one or two on rev 1 (21 steps over 24 LEDs).
- Resolution: `correct` 1-21 in phase `closed`, the right step (`bad_field`,
  "correct must be 1-21, in phase closed").
- On the radio: bit 2 of the `QuizState` header `flags`; `correct` carries
  the right step.
- Device, open: the whole column shows the rainbow at Grund, Up and Down
  white at Aktiv. Before the first tap no step is
  chosen; the first tap sets step 11, the middle, as in every scale.
  Holding Up or Down steps on after 400 ms, once per 120 ms (in every scale
  round). The chosen step shows like a chosen answer at full brightness: steady white
  until confirmed, then a pulse between white and its colour, and the ring
  in its colour. `firstOnly` works as in every scale.
- Device, result: the right step pulses between white and its colour. On
  the right step the device celebrates (see the display below), and its
  ring shows the right result (green waves clockwise). One step off: the own step in its colour and one soft
  green pulse of the ring. Further off: the own step in orange red (the
  "wrong" colour).

The 21 colours, hue 0-230° (red to blue) in even steps (owner,
2026-11-14; RGB at full brightness; the device scales them to its
brightness, the console's screen and the slides use them as they are). A
scale's default colours follow the same rule for its number of values:
value k of n at hue 230 · k / (n - 1), the 0 of a scale from 0 lilac.

| Step | RGB | Hex |
|---|---|---|
| 1 | 255, 0, 0 | `#ff0000` |
| 2 | 255, 49, 0 | `#ff3100` |
| 3 | 255, 98, 0 | `#ff6200` |
| 4 | 255, 147, 0 | `#ff9300` |
| 5 | 255, 196, 0 | `#ffc400` |
| 6 | 255, 244, 0 | `#fff400` |
| 7 | 217, 255, 0 | `#d9ff00` |
| 8 | 168, 255, 0 | `#a8ff00` |
| 9 | 119, 255, 0 | `#77ff00` |
| 10 | 70, 255, 0 | `#46ff00` |
| 11 | 21, 255, 0 | `#15ff00` |
| 12 | 0, 255, 28 | `#00ff1c` |
| 13 | 0, 255, 77 | `#00ff4d` |
| 14 | 0, 255, 125 | `#00ff7d` |
| 15 | 0, 255, 174 | `#00ffae` |
| 16 | 0, 255, 223 | `#00ffdf` |
| 17 | 0, 238, 255 | `#00eeff` |
| 18 | 0, 189, 255 | `#00bdff` |
| 19 | 0, 140, 255 | `#008cff` |
| 20 | 0, 91, 255 | `#005bff` |
| 21 | 0, 42, 255 | `#002aff` |

### Tilt as the source of a scale (`via` in `game round`)

`{"ns":"game","cmd":"round","round":23430,"type":"scale","phase":"open","via":"tilt","keys":{},"min":1,"max":21,"display":"rainbow"}`

`{"ns":"game","cmd":"round","round":23431,"type":"scale","phase":"open","via":"tilt","keys":{},"min":0,"max":10}`

| `via` | Value |
|---|---|
| `keys` (default, may be left out) | Up and Down, as in every scale |
| `tilt` | the device's tilt; Up and Down do nothing, on every device |

- Only for `scale` (`bad_field`, "only for scale"; "via must be keys or
  tilt"). With `tilt`, `keys` is the empty object `{}` (`bad_field`,
  "scale with via tilt takes no keys"), without `confirm` (`bad_field`,
  "only for scale with keys") and without `"firstOnly":true` (`bad_field`,
  "not with via tilt"). Colours and rainbow work as in every scale. Fixed for
  a running round like the other scale fields (`round_fixed`).
- Hold the device upright in front of you and turn it in its own plane
  like a steering wheel: fully left (-90 degrees) is `min`, fully right
  (+90 degrees) is `max`, upright is the middle. The steps are spread
  evenly over the 180 degrees.
- The device reads its accelerometer 25 times per second while the round
  is open, smooths over 150 ms and changes a step once the angle passes the
  step's border by a quarter of a step. Held flat, or turned past 90
  degrees, the step stays.
- A new step goes out at once, then at most 3 times per second (the newest
  each time), as a `value` line like every scale value; `t` is the moment of
  the step. The value the bridge holds at the close counts, as in every
  round.
- The orientation at the open stays for the round, as with `hold` `fest`:
  no change animation, the column keeps its reading direction.
- Display, open: the whole column glows at Aktiv in the colour of the own
  value, white LEDs mark the value's place (its group, or the nearest LED
  with more values than LEDs), and the ring takes the colour once the
  bridge confirmed the value. Closed: as in every scale.
- Devices without an orientation sensor take no part.
- The key mapping in use at the open stays for the round, and the device
  offers no new orientation (hold `frei`) while it runs.
- On the radio: bit 6 of the `QuizState` header `flags`, `keyMask` 0.

### Named or anonymous (`named`, `chosen`)

While the console asks for it (`ask` in `game session`) and no round other
than `idle` runs, a participant chooses: Up plays with the device's animal
name, Down anonymously. Without a choice it plays visibly. It can choose
again for as long as the console asks; the choice stays with the session
entry, also across a restart in the session, and a new session starts
without a choice.

- `join` and `device` lines carry `"named"` and `"chosen"`:
  `{"ns":"game","ev":"device","n":7,"mac":"02:00:00:00:00:07","fw":"4a45fc32","proto":2,"bat":81,"chg":false,"rssi":-48,"round":0,"seq":1,"named":true,"chosen":false}`

| `named` | `chosen` | Meaning |
|---|---|---|
| `true` | `false` | no choice, plays visibly (level 1) |
| `true` | `true` | chose the name (level 1) |
| `false` | `true` | chose anonymous (level 2 or 3, after the anonymity mode) |

- Anonymous devices reach the console with `"hidden":true`, or as sums or
  under a pseudonym, see "Anonymity mode".
- A choice sends a status at once, so a `device` line follows right away.
- On the radio: `QuizStatus` `flags` bit 4 (name chosen), bit 6 (anonymous
  chosen); without bit 6 the device plays visibly.
- Display while the console asks: Up and Down white at Aktiv; the chosen
  key pulses once per second between white and green (Up) or dimmed white
  (Down); the ring glows green (named) or white at Aktiv (anonymous). The
  green ring after the admission shows first, for 2 s.

### Pause (`game pause`)

Owner, 2026-12-21: one pause for the whole session, from the program, the
hub or the Presenter-Buzzer ([hub.md](hub.md#pause)).

`{"ns":"game","cmd":"pause","id":23,"on":true,"hold":"quer"}` →
`{"ns":"game","ev":"pause","id":23,"on":true,"by":"program"}`

`{"ns":"game","cmd":"pause","id":24,"on":false}` →
`{"ns":"game","ev":"pause","id":24,"on":false,"by":"program"}`

- `on` is required (`bad_field`, "on must be a boolean"; `no_session`). The
  same value again changes nothing; the reply then names who started the
  running pause.
- `hold` (optional, `frei`, `waehlen`, `auto`, `hochkant`, `quer` or
  `liegend`): how a program's game in direct mode is held; the hub shows it
  on its Pausenblatt. Send it again with `"on":true` when a pause starts at
  the hub.
- Every other change comes as a line of its own:
  `{"ns":"game","ev":"pause","on":true,"by":"hub"}`. `by` is `program`, `hub`
  or `presenter`, left out when a new round ended the pause. After
  `link hello` the line follows the session line.
- The Presenter-Buzzer starts and ends it with the centre key held for 1 s;
  while it runs, its big button ends it and every other key rests. The
  console gets no `teacher` line for these presses.
- The round stands still: `sinceOpenMs`, the answer time and the times in
  `value` lines leave the pause out. A press from before the pause that
  arrives later counts, a press in the pause does not.
- The devices show the keys of the round at Grund and a held key at
  Highlight, and send `live` lines for held keys and orientation as in an
  open login. A device in direct mode goes on sending its lines; the
  program holds its game.
- A new round (any type but `idle`) and the end of the session end the
  pause.
- On the radio: `QuizState` `flags2` bit 4.

### Shared buzzers (`game share`)

Owner, 2026-12-21: several people take turns at one buzzer
([shared-buzzers.md](shared-buzzers.md)).

`{"ns":"game","cmd":"share","id":25,"mode":"ask"}` →
`{"ns":"game","ev":"share","id":25,"mode":"ask"}`

- `mode` is required: `off`, `ask` (the people set their number at the
  buzzer) or `on` (`bad_field`; `no_session`). `bad_field` also while a
  buzzer has a number above 500.
- Every other change comes as a line of its own, without `id`: at the hub,
  or `on` once the first round after `ask` starts. After `link hello` the
  line follows the session line.
- While the option is on, `device` lines carry `"people":2`, the number of
  people at that buzzer. The field is left out until the buzzer reported it.
- `value` lines of a `choice`, `votes` or `scale` round (without `via`
  "tilt") carry the number of the person in `n`: person 1 the buzzer's own,
  persons 2-4 the numbers 500 + (n - 1) · 3 + (person - 1). `admit` takes
  numbers up to 500 meanwhile.
- `off` drops the answers of the persons 2-4 in the running round.
- On the radio: `QuizState` `flags2` bits 5 and 6, `QuizStatus` header
  `flags` bits 2-4.

### Answer review (`game review`)

`{"ns":"game","cmd":"review","id":21,"on":true}` →
`{"ns":"game","ev":"review","id":21,"on":true}`

`{"ns":"game","cmd":"review","id":22,"on":false}` →
`{"ns":"game","ev":"review","id":22,"on":false}`

- `"on":true` releases the review for every device, `"on":false` ends it
  (`bad_field`, "on must be a boolean"; `no_session`). It stays released
  across rounds until `"on":false` or the end of the session; the same value
  again changes nothing. Send it again after a bridge restart. Release it
  where the players should look, e.g. on the standings slide.
- Device: while released and no round is open, holding the centre key shows
  the device's last questions on its column, one of its 21 places per
  question (rev 2: one LED, rev 1: one or two of its 24): the oldest where
  the column starts in reading direction (LED1 in `hochkant`), the newest
  on top. Letting go shows the normal display again. With more than 21
  questions it shows the newest 21. In an
  open round, and on the race device that answers, the centre key works as
  before. While the device offers a new orientation (hold `waehlen`), the
  centre key only takes it when let go, and the review does not show. The
  Presenter-Buzzer shows its own review like any device (since 2026-12-07).

| LED | Question |
|---|---|
| green, RGB 0, 255, 0 | right |
| orange red, RGB 77, 24, 0 | wrong |
| faint white, RGB 13, 13, 13 | not answered |
| dark | no question |

The colours are scaled to the device's brightness like every display.

| Round | Counts | Right |
|---|---|---|
| `choice` with `correct` (quiz, true or false) | once `correct` comes | the own answer is `correct` or in its list; no answer: not answered |
| `race` | once it has a `winner` or is closed | the winner as rated (`verdict`); a device keeps the last rating it had as the winner; every other device: not answered |
| `scale` with `"display":"rainbow"` and `correct` | once `correct` comes | the own step is at most 2 steps off `correct` (the steps that score points: 3 exact, 2 one off, 1 two off); no step: not answered |
| `choice` without `correct` (poll), `votes`, zone `scale`, `move`, `letgo`, `idle` | never | |
| any round with `anonymous` | never | |

- Every device keeps its review in RAM from its join on, named and anonymous
  players alike; each join starts it empty. Nothing goes over the radio per
  device.
- On the radio: bit 5 of the `QuizState` header `flags`.

### Display in rounds (Buzzerboard)

Brightness stages (owner, 2026-12-19, `src/led/Brightness.h`): every LED
shows one of four stages, the same in every zone: Aus, Grund (about 5 %:
there, not meant), Aktiv (about 30 %: can be pressed or counts now) and
Highlight (full: the own answer, the result). A pulse or wave runs between
two neighbouring stages; "half as bright" is one stage lower. The device
brightness sets Highlight; Aktiv follows in proportion, Grund up to the
factory brightness (4 %) as well and above it with the square root of the
brightness only (owner, 2026-12-17): from 4 % to 100 % Highlight gets 25
times brighter, Grund 5 times. Each stage keeps a floor per LED, so the
stages stay apart at the lowest brightness and a colour keeps its hue:
Grund at least half an LED step, Aktiv at least one step and twice Grund,
Highlight at least three steps and three times Aktiv. Each zone (Säule,
Ring, the four directions, Mitte, Punkt) has its own gain, set by eye once
per board revision with `test light` (see `test`).

| Device brightness | Grund | Aktiv | Highlight (LED steps) |
|---|---|---|---|
| 3 | 0.5 | 1 | 3 |
| 10 (factory) | 0.5 | 3 | 10 |
| 38 | 1 | 11 | 38 |
| 255 | 2.5 | 77 | 255 |

Colours from the console (scenes, `game direct`, `game leds`, looks) pass
through the same stages: a colour's largest channel names its stage (13
Grund, 77 Aktiv, 255 Highlight, straight lines between them).

| Round | Open, no answer | Answer, not yet confirmed | Answer confirmed by the bridge's echo |
|---|---|---|---|
| `choice` | answer keys in their direction colours at Aktiv; Enter shows the Farbkarussell (below); the ring is the clock: white, the whole ring, or ceil(8 · left / ms) of its 8 places clockwise from the top while a `countdown` runs (rev 1 shows two places per corner, so ceil(4 · left / ms) corners from the upper right) | the given key in its colour, pulsing; the others off; Enter steady in that colour at Aktiv | the given key steady in its colour at Highlight; the clock on the ring in that colour; Enter steady in that colour at Aktiv, turning white and brightening toward full while held toward the 1 s that releases |
| `scale` | Up and Down white at Aktiv; the column shows the scale at Grund; the ring is the clock while a `countdown` runs, as in `choice` | Up and Down stay; the column shows the value in its colour, pulsing (see "The scale's column") | Up and Down stay; the column shows the value at full brightness; the ring glows steadily in its colour |
| `race` | the ring white at Aktiv from the announced start, dark before it | the ring steady white | the ring steady blue |

- With `firstOnly` the other answer keys (Up and Down in `scale`) go dark
  once the device has sent its answer.
- Farbkarussell (owner, 2026-12-15): in an open `choice` without an answer
  Enter invites a press of the keys around it. It shows the colours of the
  round's answer keys one after the other in answer order (up, right, down,
  left: clockwise around the cross, held upright or sideways), 1 s each,
  fading over 0.4 s from the colour before. Its LEDs hold Grund and a light
  raises them to Aktiv, once around per second, clockwise from the top: rev 2
  has three LEDs under Enter (above, the window with the status dot, below),
  rev 1 one, which pulses once per second. The answer key whose colour
  Enter shows glows up from Aktiv to Highlight and back within its second. Every
  device counts from the round's start, so a room shows the same colour at
  the same time. Not before the announced start and not in a round with
  Enter as an answer. A press of Enter glows white as on a dark key; a
  status dot with a warning (no gateway, orientation) keeps the warning.
  Anonymous rounds show it the same way: the device shows only the round's
  colours and its own answer.
- `choice` after closing: the given key yellow at Aktiv, the ring warm white
  (RGB 255, 170, 90) for 2 s, then off. With `correct`: the right key (every right
  key of a list) steady green at Highlight; the own key pulses in its colour. The ring shows the
  result until the next state, the same on every board (owner, 2026-11-14;
  clockwise means good, counterclockwise no or nothing): 80 ms in the full
  colour, then over 0.3 s into a wave. Right: green at Aktiv, two spots
  at Highlight turn clockwise once per second, each LED sways slightly
  (after the celebration). Wrong: orange red one stage lower, the flash at
  Aktiv, the wave at Grund with one spot at Aktiv counterclockwise once per
  3.2 s. No answer: violet (RGB 120, 0, 255) at Grund, one spot at Aktiv
  slowly counterclockwise once per 4 s. A moving
  spot follows the angle of the ring LEDs and fades between the two LEDs
  around it. The countdown runs on the ring, not on the column, in `choice`
  and `scale`.
- The chosen key and the ring stay after the round closes, until the result:
  `winner` in `race` (the winner's column green and the right result on
  the ring, or the column "wrong" with `verdict` `wrong`).
- "Wrong" (a wrong answer, a race winner rated wrong) is no punishment: the
  column shows orange red, RGB 77, 24, 0 (`#4d1800`), one stage below the
  green of a right answer (RGB 0, 255, 0): Aktiv against Highlight.
- Celebration: a device that answered right (`choice` with `correct`) and
  the race winner celebrate for 2 s: a bright head runs up the column twice
  (once per second, in reading direction) and leaves it green, the ring
  shows the right result. Then the result shows.
- Race start: with `openInMs` the device stays dark until the announced
  start, then the ring lights, as the clock while a `game countdown` runs. Use `openInMs` of at least 200 ms
  (the bridge repeats a new state after 50 and 150 ms): every device then
  knows the start in time, even when it missed the first frame.
- Announced rounds, joining, the green ring after admission, the status dot,
  locked devices and move rounds are unchanged.

### Move rounds (`"type":"move"`)

`{"ns":"game","cmd":"round","round":23417,"type":"move","phase":"open","keys":{"up":"white","right":"white","down":"white","left":"white"},"hold":"quer"}`

- `keys`: `up`, `right`, `down` and `left`, optionally with `enter` and
  `buzz` (`bad_field`, "move takes up, right, down and left, optionally
  with enter and buzz"). Phases as for other rounds.
  `{"ns":"game","cmd":"round","round":23418,"type":"move","phase":"open","keys":{"up":"white","right":"white","down":"white","left":"white","enter":"white","buzz":"white"}}`
- While open, each press of a key of the round is one key event (no
  auto-repeat); enter and buzz only when they are in `keys`. The device numbers its presses
  with `kseq`: 8 bit, per device and round, 1-255, after 255 comes 1 (0
  never occurs); a new join starts again at 1. It keeps up to 8
  unacknowledged presses and sends them again until the bridge's echo
  shows them. A `kseq` is new when it is 1-127 ahead of the last one, mod
  256.
- The bridge writes each press exactly once, in order per device:

`{"ns":"game","ev":"key","n":7,"round":23417,"key":"right","kseq":12,"lage":"quer"}`

| Field | Meaning |
|---|---|
| `n` | device number |
| `round` | the round the press belongs to |
| `key` | `up`, `right`, `down`, `left`: logical with `lage`, the physical key without it; `enter`, `buzz` |
| `kseq` | the device's press counter |
| `lage` | the orientation the press was read in; left out when unknown |
| `mark` | the device's colour mark in this round, see "Colour marks in move rounds"; left out when it has none |

- The bridge passes a press on once its line has room in the bridge's queue
  (64 presses); the device repeats the others. Key lines come before
  `device` and `value` lines.
- The game logic (positions, winner) stays in the console.
- Device display (provisional): the keys of the round glow dimmed in the
  round's key colour while open, buzz on the ring; a press pulses its key
  (buzz: the ring) until acknowledged. A device with a colour mark shows the
  mark on the ring for the whole round instead, open and closed; a buzz
  press pulses the mark.
- With both `enter` and `buzz` in `keys`, holding them does not leave the
  session while the round is announced or open; the 3 s of the leave
  combination count from the close on.

### Letgo rounds (`"type":"letgo"`)

For "who holds out longest": every player holds the buzzer before the
start, lets go after it, and the console decides who wins.

`{"ns":"game","cmd":"round","round":23440,"type":"letgo","phase":"announced","keys":{"buzz":"white"}}`
`{"ns":"game","cmd":"round","round":23440,"type":"letgo","phase":"open","keys":{"buzz":"white"},"openInMs":200}`
`{"ns":"game","cmd":"round","round":23440,"type":"letgo","phase":"closed","keys":{"buzz":"white"}}`

- `keys`: exactly `buzz` (`bad_field`, "letgo takes exactly buzz"). Phases
  as for other rounds; the start is the open plus `openInMs`, on the round
  clock as in a race. Send the open when the console starts its rising
  value.
- Device: before the start (announced, or open before `openInMs` has
  passed) holding the buzzer reports `"v":1`, letting go reports `"v":0`.
  A device that holds at the start is in; letting go after the start
  reports `"v":2` once, with `t` = the moment it let go (ms since the
  start). Presses after the start, and every edge after `"v":2` or after the
  close, do nothing. A device still holding at the close keeps `"v":1`.

`{"ns":"game","ev":"value","n":7,"round":23440,"v":2,"vseq":3,"t":5230,"arr":2,"late":false,"rssi":-51,"bat":80}`

| `v` | Meaning |
|---|---|
| no value | never held |
| 0 | held and let go before the start: not in |
| 1 | holding (at the close: held to the end) |
| 2 | let go after the start, at `t` |

- Display: before the start the ring glows white at Aktiv; held, steady
  white. After the start a held buzzer pulses white once per second (still
  in); let go, the ring glows blue and the column blue at Aktiv (secured). A
  device that does not hold at the start stays dark. A device that restarts
  in the round shows `"v":2` again from the bridge's echo.
- While the round is announced or open, holding buzz and the centre key
  does not leave the session; the 3 s of the leave combination count from
  the close on.
- On the radio: `roundType` 5.

### Votes rounds (`"type":"votes"`, owner 2026-12-19)

"Stimmen verteilen": every player has 2-6 votes and puts them on up to four
answers, several on the same answer too. What lights at the close counts;
votes not given lapse. A poll: no `correct`, no points.

`{"ns":"game","cmd":"round","round":23501,"type":"votes","phase":"open","votes":3,"keys":{"up":"white","right":"white","down":"white","left":"white"}}`

- `votes`: required, 2-6, the votes per player (`bad_field`, "votes must be
  2-6"); only in this type (`bad_field`, "only for votes"). Fixed
  for a running round like `keys`.
- `keys`: 2-4 of `up`, `right`, `down`, `left` (`bad_field`, "votes takes
  2-4 of up, right, down, left"). Enter is no answer here.
- `input`, `firstOnly`, `correct` and `winner` do not go with this type;
  `anonymous` and `game countdown` do.
- Device: each press of an answer key adds a vote at once. With every vote
  given a press changes nothing and flashes the column white once. Enter
  held for 1 s takes back every vote. A tap on Enter does nothing.
- Each change goes out as the device's whole spread, as one line:

`{"ns":"game","ev":"value","n":7,"round":23501,"votes":[2,1,0,0],"vseq":3,"t":5230,"arr":2,"late":false,"rssi":-51,"bat":80}`

- `votes`: the votes on up, right, down, left, in this order, always four
  numbers; `null` once the device took every vote back (count it as not
  answered). There is no `v` in these lines.
- Anonymous round and devices that play anonymously by their own choice:
  no `value` line, only the sums (see "Sums").
- Display: the column shows the own votes from the bottom in the answer
  colours, ordered up, right, down, left, the free votes faint white, one
  group per vote with a dark LED between groups (21 places on rev 1 and
  rev 2). A new vote pulses until the echo confirms it. Answer keys glow
  faint while votes are free, bright with an own vote; with every vote
  given the keys without a vote go dark. Enter runs the colour carousel
  while votes are free and stands white once all are given. The ring is
  the clock as in a `choice`. After the close the ring glows warm white as
  in a poll and the column keeps the own spread dimmed.
- The devices never show a sum of the group.
- A device whose capabilities lack `votes` sits the round out.
- On the radio: `roundType` 6, `scaleMax` = votes per player, the spread as
  one byte in `QuizReport.value` and the echo
  ([mesh-compatibility.md](mesh-compatibility.md)).

### Pick rounds and avatars (`"type":"pick"`, owner 2026-12-08)

For events with neutral devices that all look alike: in a pick round every
player picks an avatar (a figure of the application) with the keys. The
bridge runs the round itself and keeps each device's avatar for the
session. What an avatar shows (name, picture, figure) is the
application's; the bridge knows numbers 1-250 and, per number, a look for
the device's LEDs.

`{"ns":"game","cmd":"round","round":23450,"type":"pick","phase":"open","count":24,"cols":6}`

- `count` (1-100): the avatars 1 to `count`; `cols` (1-20): the columns of
  the grid the console draws them on, row by row. Leave out `keys`,
  `input` and `anonymous`; the bridge sets the four directions and Enter
  (white). Phases as for other rounds; `count` and `cols` are fixed while
  the round runs.
- Each device has a frame on the grid. It starts on the device's own
  avatar, else on the first avatar that no device has and no other frame
  stands on; a device that joins during the round gets its frame then. A
  direction moves the frame one place and stops at the edge, Enter takes the
  avatar under the frame unless another device has it (the first one wins).
  Enter on another free avatar swaps the device's avatar. Presses go to the
  bridge only, there are no `key` lines.
- On every change the bridge writes one `pick` line per device:

`{"ns":"game","ev":"pick","n":7,"round":23450,"at":5,"avatar":3,"mark":["red","blue"]}`

| Field | Meaning |
|---|---|
| `n` | device number |
| `at` | the avatar under its frame |
| `avatar` | its avatar, 0 = none yet |
| `mark` | the colour mark of its frame, as on its ring (see "Colour marks in move rounds"); draw the frame in these colours |

- The avatar stays with the device for the session, also through renumbering,
  and ends with its release or the session. `device` lines carry it as
  `"avatar":3`, left out while there is none.
- `game state` reports the round as `"type":"pick"`. On the radio it is a
  move round (`roundType` 4) with a colour mark for every device.

Set or take away a device's avatar, for example to restore them after the
bridge restarted (any time in a session, also for a number that has not
joined yet):

`{"ns":"game","cmd":"avatar","n":7,"avatar":3}` → `{"ns":"game","ev":"avatar","n":7,"avatar":3}`

- `avatar` 0 takes it away. An avatar another device has gives `bad_field`
  ("another device has this avatar").

The look of each avatar on the devices (owner, 2026-12-08: the figure's
colours and pulsing), up to 6 per line:

`{"ns":"game","cmd":"looks","first":1,"looks":[{"a":"#ff7000","b":"#ffd000","pattern":"breathe","tempo":"slow"},null]}` → `{"ns":"game","ev":"looks","first":1,"count":2}`

| Field | Meaning |
|---|---|
| `a`, `b` | colours: `a` at both ends of the column, `b` in its middle |
| `pattern` | `none`, `breathe`, `wave`, `sparkle`, `flicker`, `hop`, `beat`, `shimmer` or `dash` |
| `tempo` | `slow`, `medium` or `fast`; `medium` when left out |

- `null` drops that avatar's look. The bridge keeps the looks until it
  restarts; send them after `link hello`.
- Device display: in a pick round the column shows the look of the avatar
  under the frame (dimmed while it is not the device's own), the ring the
  frame's colour mark. Taking an avatar lights the ring green for 1 s and
  the look at full brightness. Between rounds a device with an avatar and a
  look lets its column breathe softly in that look; a device without one
  breathes in its own colours as in standby (owner, 2026-12-15).
- On the radio the bridge sends the looks as `QuizLooks` (type 64) after
  each `QuizState` page of a pick round; in an idle state with each page of
  a burst, every 2 s and after a look changed.
- `link hello` lists `"avatar"` in `caps`.

## Roles (`caps` "role")

The roles of a device for the session (#573, docs/glossary.md: Bediener:in,
Kind), from the bridge's `player.set` or from the hub's device card:

`{"ns":"game","cmd":"role","n":7,"operator":true,"kid":false}` → `{"ns":"game","ev":"role","n":7,"operator":true,"kid":false}`

- `operator` and `kid` are each optional; one left out stays.
- Only a device that plays visibly and is not the Presenter-Buzzer operates;
  else `bad_field` on `operator`. A device that turns anonymous or becomes
  the Presenter-Buzzer stops operating.
- `device` lines carry `"operator":true` and `"kid":true`, left out while
  false; a role set at the hub comes as a new `device` line.
- The roles stay with the device through renumbering and end with its
  release or the session.
- `link hello` lists `"role"` in `caps`.

## Scenes and direct mode (`caps`)

Buzzer API level 2 (scenes) and level 3 (direct mode). A gateway lists them
in its reply to `link hello` as `caps`; the bridge reports them as
`gateway.features` (docs/buzzer-api/).

`{"ns":"link","ev":"hello","id":1,"link":0,"spaces":{"link":0,"game":0,"config":0,"fleet":0,"test":0,"core":0,"mesh":0},"caps":["lage2","avatar","role","direct","scene","beat","tilt","count","votes","sound","latejoin","room","raise","pause"],"fw":"b51d0001","mac":"02:5a:00:00:00:00","proto":2,"ver":"1.0.0","board":"buzzerboard-rev2","hw":2291,"uptimeMs":5120}`

Every gateway of release 1.0 lists all these words; a hub adds `hub`,
`settings`, `poll`, `corrections`, `mark`, `flow` and `fit`. The bridge uses a gateway only when its hello names
`ver` 1 or later and every one of these words; it sends `link bye` to any
other and says hello again after the gateway's next `link boot`.

| Cap | Lines |
|---|---|
| `scene` | `show` in `game round`, `game scene`, `game effect` |
| `direct` | `game direct`, `game leds`, the events `raw` and `sensor` |
| `beat` | `game beat`, `game hold`, the event `timing`; `game effect` reaches devices in direct mode; up to 60 devices in direct mode |
| `sound` | `game sound`, `fleet volume` ([sound.md](sound.md)) |
| `tilt` | `game tilt`, the event `tilt` |
| `count` | `game count`, the event `count` |

A gateway takes lines of up to 2048 bytes, so a `game round`
with `show` fits; its lines to the computer stay below 320 bytes. A longer
line gets `line_too_long`, "line longer than 2048 bytes".

The radio frames behind these lines (message types 54-59, 61 and 65) are in
docs/game-building-blocks.md, "Scenes and direct mode: frames 54-59",
"Beat and hold: frame 61", "Tilt: frame 65" and "Counting".

### Layers

`show` in `game round` and in `game scene` is made of layers, 0-4 per list,
drawn bottom to top over a dark device (`[]` keeps every LED dark):

`{"zone":"ring","pattern":"fill","color":"#ffaa00"}`

| Field | Values |
|---|---|
| `zone` | `all`, `column`, `ring`, `dot`, `keys`. `keys`: the LEDs of the round's keys among `up`, `right`, `down`, `left`, `enter`; all five in `game scene`. `all`: column, ring, dot and those keys |
| `pattern` | `off` (dark, without `color`), `fill`, `pulse` (between Aktiv and Highlight, once per second), `blink` (once per second; its dark half leaves the layers below), `bar` (column only, with `level`), `run` (column only: a head runs up in reading direction once per second), `timer` (column, or ring places clockwise from the top: the share left of `game countdown`, of the device's own answer time in state `turn`; full without one) |
| `color` | `#rrggbb` (either case). In `game round` also `$choice` (the direction colour of the own answer's key; nothing without an own answer) and `$key` (zone `keys` only: each key in its direction colour, see "Answer keys") |
| `level` | `bar` only: 0-1, the lit share of the column; in `game round` also `"$value"`: (value - min + 1) / (max - min + 1) for the device's value, before the first tap its start value |

The status dot's gateway warning and hold lock, the orientation offer, the
name choice and the change animation stay over the layers.

### `show` in `game round` (cap `scene`)

`{"ns":"game","cmd":"round","round":23450,"type":"choice","phase":"open","keys":{"left":"white","right":"white","enter":"white"},"input":{"mode":"pick","values":{"left":4,"right":2},"release":true},"show":{"open":[{"zone":"keys","pattern":"fill","color":"$key"}],"chosen":[{"zone":"ring","pattern":"fill","color":"$choice"}],"right":[{"zone":"all","pattern":"blink","color":"#00ff00"}]}}`

- `show`: device state to layers. A device draws the layers of its state;
  a state left out shows the display of the round type as before.
- States, the first that applies:

| State | Device |
|---|---|
| `announced` | phase `announced` |
| `right`, `wrong` | `race`: the device is the `winner`, by `verdict`. A closed `choice` with `correct`, not anonymous: whether the key of the own answer is the key of `correct` or of one answer in its list (answer slots up 1, right 2, down 3, left 4, enter 5) |
| `turn` | `race`: the device answers now (`game answering`) |
| `closed` | phase `closed` |
| `chosen` | an own answer, value or buzz (with a confirm key: once given); not in `move` |
| `open` | otherwise |

- An anonymous round with its resolution shows the house style.
- Not with `idle` (`bad_field`, "omit show for idle"). A round keeps its
  `show` like its `keys` (`round_fixed`). The reply is the usual `state`
  event.
- Errors: `bad_field` with `field` `show`; `msg` names the state and what
  is wrong, e.g. "open: color must be #rrggbb, $choice or $key".

### `game scene` (cap `scene`)

A look for devices while no round runs.

`{"ns":"game","cmd":"scene","id":5,"targets":[3,7],"show":[{"zone":"column","pattern":"bar","color":"#00ffff","level":0.5}]}` →
`{"ns":"game","ev":"scene","id":5,"targets":[3,7]}`

`{"ns":"game","cmd":"scene","id":6,"targets":null,"show":null}` →
`{"ns":"game","ev":"scene","id":6,"targets":null}`

| Field | Values |
|---|---|
| `targets` | required: `null` (every admitted device but the Presenter-Buzzer, also devices admitted later) or a list of 1-60 numbers 1-999 |
| `show` | required: 0-4 layers without `$choice`, `$key` and `$value`, or `null` (back to rest) |

- Each device shows the newest `game scene` that names it, until the next
  `game round` with a type other than `idle`. A `null` target list replaces
  every earlier look. A Presenter-Buzzer shows a look only when `targets`
  lists it.
- Layers only while the round is `idle` (`bad_phase`, "scene only while no
  round runs (type idle)"); `show` `null` works any time.
- At most 8 different looks at once (`busy`, "at most 8 different scenes at
  once"); the same layers for more devices count once.
- A gateway restart ends every look; the bridge sends them again after
  `link hello`.
- Errors: `bad_field` `targets`; `bad_field` `show`; `no_session`. The reply
  echoes `targets`.

### `game effect` (cap `scene`)

A flash of the whole device over whatever it shows, also during a round.

`{"ns":"game","cmd":"effect","id":7,"targets":null,"effect":"flash","color":"#ffffff","ms":300}` →
`{"ns":"game","ev":"effect","id":7,"targets":null}`

| Field | Values |
|---|---|
| `targets` | required, as in `game scene` |
| `effect` | required: `flash` |
| `color` | required: `#rrggbb` |
| `ms` | required: 100-2000 |

- With cap `beat` a device in direct mode shows the flash over its picture;
  before, it shows none. A device starts at most one flash per 333 ms and
  leaves out one that comes sooner.
- Errors: `bad_field` with `targets`, `effect`, `color` or `ms`;
  `no_session`. The reply echoes `targets`.

### `game sound` (cap `sound`)

A sound on the targeted devices that have a sounder (Buzzerboard rev 2,
[sound.md](sound.md)); every other device ignores it.

`{"ns":"game","cmd":"sound","id":8,"targets":null,"sound":"right"}` →
`{"ns":"game","ev":"sound","id":8,"targets":null}`

`{"ns":"game","cmd":"sound","id":9,"targets":[3,7],"notes":[{"hz":3000,"to":5000,"ms":200,"level":80},{"hz":0,"ms":50},{"hz":4000,"ms":300,"noise":true,"toLevel":0}]}`

| Field | Values |
|---|---|
| `targets` | required, as in `game scene` |
| `sound` | a built-in sound's name or number 1-24 (sound.md) |
| `notes` | instead of `sound`: 1-16 notes |

A note: `hz` required, 0 (a rest) or 200-12000; `ms` required, 1-5000;
`to` 200-12000, a glide, not on a rest; `level`, `toLevel` 0-100 (default
100 all through); `noise` boolean.

- The bridge sends one `QuizSound` frame twice, 30 ms apart; a new sound
  takes the place of the repeat of the one before.
- Errors: `bad_field` with `targets`, `sound`, `notes`, `hz`, `to`, `ms`,
  `level`, `toLevel` or `noise`; `too_long` (`notes`) when the targets
  and the notes do not fit one radio frame; `no_session`. The reply echoes
  `targets`.

### `game direct` (cap `direct`)

`{"ns":"game","cmd":"direct","id":8,"n":3,"on":true}` →
`{"ns":"game","ev":"direct","id":8,"n":3,"on":true,"layout":{"column":21,"ring":8,"dot":1,"keys":["up","right","down","left","enter"]}}`

| Field | Values |
|---|---|
| `n` | required: an admitted device 1-999 |
| `on` | required: boolean |

- `"on":true`: the device leaves its round and any look, shows only what
  `game leds` sends (dark until the first), and reports its key edges as
  `raw` and every orientation it takes as `sensor`. The value it held in the
  round goes out as `value` `null`; its reports count again only after
  `"on":false`, as a new answer. The same `on` again changes nothing.
- Only a device that plays visibly, or the Presenter-Buzzer: one that plays
  anonymously, or has sent no status yet, gets `anonymous`, "n plays
  anonymously and takes no part in direct mode".
- At most 60 devices at once with cap `beat`, else 10 (`busy`, "at most 60
  devices in direct mode at once").
- `"on":false`: back to the running round or the look. The end of the
  session, a release and a gateway restart end direct mode too (a device
  leaves it 5 s after the gateway last named it); the bridge sends it again
  after `link hello`.
- `layout`: the zones of `game leds`, `keys` in its order. The layout is
  the same on every board: the column's 21 places and the ring's 8 places.
  Rev 2 shows one place per LED; rev 1 spreads the 21 places over its 24
  column LEDs and shows two ring places on each corner (their mean).

Many devices at once: `n` as a list of 1-60 numbers, one line for all of
them.

`{"ns":"game","cmd":"direct","id":9,"n":[3,4,7],"on":true}` →
`{"ns":"game","ev":"direct","id":9,"on":true,"failed":[{"n":7,"code":"anonymous"}],"count":2,"layout":{…}}`

- Each device as with one `n`; `count` the devices switched, `failed` up to
  8 devices with their error code (`anonymous`, `busy`, `no_session`).
- Without a session the whole line gets `no_session`.
- `layout` as for one device: every device in direct mode has the same
  zones.

### `game leds` (cap `direct`)

The whole picture of a device in direct mode.

`{"ns":"game","cmd":"leds","n":3,"fill":"#000000","column":["#ff0000","#00ff00"],"ring":"#ffffff","dot":"#ff2896","keys":{"enter":"#ffaa00"}}`

| Field | Values |
|---|---|
| `n` | required: a device in direct mode (`bad_phase`, "n is not in direct mode") |
| `fill` | `#rrggbb` for every LED |
| `column` | `#rrggbb`, or a list of 1-21 places from the bottom |
| `ring` | `#rrggbb`, or a list of 1-8 places, 45° apart: 0 at the top, then clockwise (rev 1: 0 and 1 upper right, 2 and 3 lower right, 4 and 5 lower left, 6 and 7 upper left) |
| `dot` | `#rrggbb` |
| `keys` | object `up`, `right`, `down`, `left`, `enter` → `#rrggbb` |

- Every LED starts dark, then `fill`, then the zones; a list sets its first
  LEDs and leaves the rest. Positions as built (upright: USB-C at the top),
  not turned with the orientation.
- `bad_field` names the field. Reply only to a line with `id`:
  `{"ns":"game","ev":"leds","id":9,"n":3}`.
- The gateway sends each line at once. After every `QuizState` it repeats
  the newest pictures, with cap `beat` up to 10 of them in turn. Send at most
  20 lines per second per device (the bridge does).

### Events `raw` and `sensor` (cap `direct`)

`{"ns":"game","ev":"raw","n":3,"key":"enter","edge":"down"}`

`{"ns":"game","ev":"sensor","n":3,"lage":"quer"}`

- `raw`: a key of a device in direct mode went `down` or `up`. `key`: the
  physical key (`buzz`, `up`, `down`, `left`, `right`, `enter`, `l1`, `l2`,
  `r1`, `r2`; never `power`), not turned with the orientation. The leave
  combination (buzz and enter held) still leaves the session.
- `sensor`: a device in direct mode takes a new orientation (held 2 s;
  `lage` as in "Orientation").
- In order, each once.

### `game beat` (cap `beat`)

The beat of a device in direct mode, timed and rated on the device.

`{"ns":"game","cmd":"beat","n":3,"period":500,"color":"#00ffff","perfect":40,"good":100,"keys":["buzz"],"restart":true}`

| Field | Values |
|---|---|
| `n` | required: a device in direct mode (`bad_phase`, "n is not in direct mode") |
| `period` | required: 333-2000 ms from full moment to full moment, or `null` to end the beat |
| `color` | with a period, required: `#rrggbb` of the filling column |
| `perfect`, `good` | with a period, required: half window in ms, 1 ≤ `perfect` ≤ `good` ≤ period / 2 |
| `keys` | the physical keys that count, 1-10 of `buzz`, `up`, `down`, `left`, `right`, `enter`, `l1`, `l2`, `r1`, `r2`; default `["buzz"]` |
| `restart` | boolean, default false: true starts the beat anew now |
| `fill` | `up` (default) or `center`: from LED1, or from both ends of the column to the middle |
| `base` | 0-100, default 0: percent of the column that stays lit, kept in 1/31 steps |

- The column fills over each period in `color` from `base` to full, over
  the picture of `game leds`: from LED1, or with `center` from both ends to
  the middle. The target is white: with `up` the ring LEDs above the buzz key, with
  `center` the middle of the column until the fill reaches it. After each
  rated press the ring shows the rating for 220 ms (perfect green, good
  yellow, miss and double the orange red of a wrong answer).
- Without `restart` a running beat keeps the period of the column filling
  now and takes the new one from the next full moment; a beat that does not
  run starts now. Its first full moment comes one period after the start.
- Each line counts once on the device, also when the gateway repeats it.
  The gateway sends it at once and with every beat and hold after every
  `QuizState`.
- `bad_field` names the field. Reply only to a line with `id`:
  `{"ns":"game","ev":"beat","id":10,"n":3}`.

### `game hold` (cap `beat`)

`{"ns":"game","cmd":"hold","n":3,"key":"enter","ms":1000,"color":"#ffffff"}`

| Field | Values |
|---|---|
| `n` | required: a device in direct mode |
| `ms` | required: 200-5000, or `null` to end the hold |
| `key` | with `ms`, required: a physical key as in `game beat` |
| `color` | with `ms`, required: `#rrggbb` |

- While the key is held the column fills from LED1 over `ms` in `color`;
  full, it is white for 300 ms, then the column shows the beat or the
  picture again until the key goes up. Let go earlier: at once. The hold
  covers the beat's column while it shows.
- One hold per device; a new line replaces it. Reply only to a line with
  `id`: `{"ns":"game","ev":"hold","id":11,"n":3}`.

### Event `timing` (cap `beat`)

`{"ns":"game","ev":"timing","n":3,"key":"buzz","offset":-12,"period":500,"rating":"perfect","beat":17}`

- A key of the beat went down on a device in direct mode. Each press
  belongs to the nearer full moment: `beat` counts the full moments from 1
  since the beat (re)started, `offset` is the ms from that full moment
  (negative = early), `period` the period that ended in it. `rating`:
  `perfect` or `good` within that half window, else `miss`; `double` for
  every further press of the same full moment.
- Comes in order with `raw` and `sensor`; the `raw` of the key edge comes as
  well.

### `game tilt` (cap `tilt`)

`{"ns":"game","cmd":"tilt","n":3,"hz":20,"zero":true}`

| Field | Values |
|---|---|
| `n` | required: a device in direct mode |
| `hz` | required: 5-20 reports per second at most, or `null` to end the tilt |
| `zero` | boolean, default false: true makes the posture now zero |

- A device takes its posture as zero when the tilt starts and with `zero`;
  a new `hz` while the tilt runs keeps the zero. At most 12 devices have
  tilt at once (`busy`, "at most 12 devices with tilt at once").
- Each line counts once on the device; the gateway sends it like `game
  beat`. Reply only to a line with `id`: `{"ns":"game","ev":"tilt","id":12,"n":3}`.

### Event `tilt` (cap `tilt`)

`{"ns":"game","ev":"tilt","t":[[3,-12,40],[7,0,0]]}`

- `t` lists `[n, x, y]` per device with tilt whose report came since the
  last line: `x` leaning to the right, `y` forward, away from the player,
  each -100 to 100 for 45° either way, against the posture at zeroing,
  right and forward as the player sees the device in the orientation it had
  then. The gateway writes at most one line per 50 ms, each device in it
  once with its newest report.
- A device reports `0, 0` first after zeroing, then a change of at least 2
  at most `hz` times a second, and its tilt once a second while it stays.

### `game count` (cap `count`)

`{"ns":"game","cmd":"count","n":3,"on":true}`

| Field | Values |
|---|---|
| `n` | required: a device in direct mode |
| `on` | required: true turns counting on, false ends it |

- With counting on, the device sends the first press of its buzz key as
  `raw` `down` and `up`, counts every further press and sends their number
  as the event `count` every 500 ms. Once 500 ms pass without a press, the
  next press is a first press again.
- A press it counts sends no `raw` and no `timing`, also not its release.
  The other keys send `raw` as before.
- `on` false sends the presses still counted at once. Leaving direct mode
  ends counting.
- The gateway sends it like `game beat`. Reply only to a line with `id`:
  `{"ns":"game","ev":"count","id":13,"n":3}`.

### Event `count` (cap `count`)

`{"ns":"game","ev":"count","n":3,"key":"buzz","presses":5}`

- `presses`: how often a device with counting on pressed `key` (`buzz`)
  since its last `count` line, or since the first press, which came as
  `raw`. 1-255.
- Comes in order with `raw`, `sensor` and `timing`.

## Device states (Buzzerboard, outside a game session)

| State | When | Behaviour |
|---|---|---|
| `active` | normal operation | keys, LEDs and mesh as usual; no fallback AP on the Buzzerboard |
| `charging` | USB power and no host data link (no link traffic, the USB-Serial-JTAG sees no host) | keys do nothing except Up and Down (brightness), no AP, no WiFi except for an update, charging display at low brightness, radio only for fleet frames |
| `standby` | on battery, 8 h without key, session, USB or host link | LEDs and LED rail off, radio listens 500 ms of every second, fleet frames only |

- A session invite ends `charging` while it shows: the device is `active`,
  shows the invite ring and joins with BUZZ like a device on battery. In a
  session a device on USB plays on; after the session it is in `charging`
  again.
- In `charging` and `standby` the device handles no `Presence`, `Hello` or
  mesh beacon, but each counts as "peer heard" for the channel search, so a
  device that boots on the charger takes the channel of the devices around it.

- From `standby` a key, a session invite, USB power or a host link brings the device back.
- Dimmed before standby: on battery, `active` or as a participant in a game
  session, after 10 min without a key press, a movement or a round the LEDs
  show at the lowest step they can: every colour channel at most 1/255, so
  everything lit stays faintly lit. The device stays `active` (FleetStatus
  and `fleet status` report no state of their own for it).
  - Back to the set brightness: a key press (that press only wakes, as from
    `standby`), a movement (the accelerometer at least 0.1 g away from the
    reading at the last movement for 300 ms: lifting or tilting the device,
    a knock or typing at the table passes sooner), a session invite, a
    change of the session's state (joining, admitted, a new round, a phase
    or result of the round) and the console's `brightness`.
  - The brightness holds while USB power or a host link is present, an
    update or factory test runs, an invite shows, a round is announced or
    open, the console asks for named or anonymous (`ask`) or the mesh test
    runs.
  - In a session the devices dim between rounds; the next round brings them
    back. Charging mode keeps its display as it is.
  - A movement only ends the dimmed mode; the 8 h until `standby` count key
    presses, sessions, USB and host links only.
- Up and Down step the brightness in every state outside a session, on the
  press: active, `charging` and `standby`. Down at the lowest step switches
  the LEDs off, Up switches them on again. The display shows the new
  brightness at once; idle, the calm breath's bar is as wide and bright as
  the new step. A press that wakes the device (from `standby` or sleep) only
  wakes it, and while a session invite shows Up and Down do nothing. On a
  participant in a session Up and Down stay answer keys; Helligkeit stellen
  steps the brightness there.
- Helligkeit stellen (owner, 2026-12-17, `src/fleet/BrightKey.h`): in a
  session R2 opens it on boards with R2 (Rev 2); on Rev 1 Left and Right
  held together for 2 s open it, the column filling while they are held.
  While it is open:
  - Up steps the brightness up and Down down through the steps, down to the
    lowest step; the step is stored like a step outside a session.
  - The column shows the step in white from LED1, Up lights green at the
    step above, Down red at the step below.
  - It closes after 3 s without a key, with R2, with any other key, which
    then counts in the round, and when a round opens.
  - A round that uses a side key, and direct mode, keep R2 as their key.
- Calm breath: active and idle outside a session (no invite, update, test or
  maintenance AP), the column breathes calmly in the device's own colours
  (`config look`: its end and middle colour; without them the colour of the
  default group's idle pattern). Ring, keys and status dot stay dark.
  - The brightness sets the bar's width and intensity: 4 LEDs in the middle
    at the lowest step, the whole column at 100 %.
  - The battery sets the dynamics: a full cell breathes about every 5 s,
    deep, wide and at full intensity, its colours drift faster; an empty cell
    about every 12 s, shallow and at 60 %, its colours barely move.
  - Every breath spreads the bar out from the middle. The colours drift at
    random between the two colours, in changing directions, and each breath
    is up to 12 % longer or shorter, so devices side by side do not breathe
    in step.
  - The frame carries fractions of LED steps, which the driver shows over
    time. The darkest point of a breath stays at 6 LED steps or more (at
    most the peak): at a low brightness the bar breathes by its width. The
    edge fades over two LEDs, an edge LED switches on at 2 steps or more.
- The battery level shows only on a key press: outside a session the centre
  key (every board) or R2 (side keys) shows it on the column for 3 s.
- Every key hold fills the column white while it is held (owner,
  2026-12-15), in two lengths: 1 s for the centre key taking an answer back,
  a Presenter-Buzzer's command and R2 bringing the configured brightness back;
  3 s for Buzz + centre key leaving the session and L1 + R2 opening the
  maintenance AP. In a session it fills in reading direction, otherwise from
  LED1. When a hold goes off the column shows white for 0.3 s. Outside a
  session Buzz + centre key held 5 s looks for another hub
  ([Hub](hub.md#buzzers-of-another-hub)).
- The power key held on battery counts down instead (owner, 2026-12-15): the
  whole column lights white and shrinks from both ends to the middle over
  3 s; then the LEDs stay dark and letting go switches the device off.
- Every view of the battery level (key press, charging, full, switched off)
  runs as one even gradient from red at LED1 to green, at every brightness:
  it shows at 4 LED steps or more, and each LED shows its colour as it is
  (fractions on the output grid of the temporal dithering).
- `standby` ends in ESP deep sleep once the battery is at 80 % or below
  (without a battery percentage: VBAT at or below 4.02 V). In sleep the
  device wakes on BUZZ, UP, DOWN, LEFT, ENTER or POWER, and every 60 s on a
  timer: with USB it boots (charging mode), with VBAT below 3.5 V or after 7
  days in sleep it enters ship mode (wake: POWER about 1 s, or USB).
- After a key wake from sleep the device goes to standby after 5 min instead
  of 8 h, unless a further key press, a session invite, USB power or a host
  link follows; then the 8 h apply. Going back to sleep from there keeps
  counting toward the 7 days. A device taken off USB always gets the 8 h.
- Weak USB supply: in charging mode, if the battery keeps discharging (IBAT
  below -40 mA) for 60 s while USB power is present, the device turns its
  LEDs off, lets the radio listen 500 ms of every second and sets error bit
  9, until USB is unplugged.
- Charging starts off at boot and goes on once VBAT shows a cell (above
  2.8 V, at least 15 s after charging went off). Without a cell it stays
  off and the battery reads as unknown (`bat` and `vbat` `null`).
- Input current limit 2 A with the ILIM pin off, at every USB source;
  charge current 1000 mA. On a weaker source VBUS sags to 4.6 V (VINDPM)
  and the charger takes less.
- VBAT below 3.3 V for 30 s on USB (any state): ESP deep sleep while the
  charger charges on; the 60 s timer wake boots again from VBAT 3.5 V.
- The low-battery cut-off (below 3.3 V for 30 s on battery → ship mode)
  applies in every state.
- A device without a charger is always `active`.
- Only a detected Buzzerboard sends FleetStatus and acts on fleet commands.

### Build flags for a bring-up image

The times and levels above can be shortened with `-D` build flags (defaults
in `src/fleet/FleetConfig.h`), e.g. in `PLATFORMIO_BUILD_FLAGS` or a local
`build_flags` line, without changing `platformio.ini`:

| Flag | Default | Meaning |
|---|---|---|
| `FLEET_DIM_MS` | 600000 (10 min) | on battery without key, movement or round until the LEDs dim |
| `FLEET_INACTIVE_MS` | 28800000 (8 h) | on battery without activity until standby |
| `FLEET_WAKE_INACTIVE_MS` | 300000 (5 min) | the same after a key wake from sleep |
| `FLEET_SLEEP_TO_SHIP_S` | 604800 (7 days) | time in sleep until ship mode |
| `FLEET_STORAGE_PERCENT` | 80 | battery percentage at which standby ends in sleep |
| `FLEET_STORAGE_MV` | 4020 | the same as VBAT, without a battery percentage |

## `config` (any device)

| Command | Reply |
|---|---|
| `{"ns":"config","cmd":"wifi","id":1,"networks":[{"ssid":"Office","pass":"…"}]}` | `{"ns":"config","ev":"wifi","id":1,"ok":true,"count":1}` |
| `{"ns":"config","cmd":"charge","id":2,"target":"event"}` | `{"ns":"config","ev":"charge","id":2,"ok":true,"target":"event"}` |
| `{"ns":"config","cmd":"ap","id":3,"minutes":10}` | `{"ns":"config","ev":"ap","id":3,"ok":true,"minutes":10}` |
| `{"ns":"config","cmd":"get","id":4}` | `{"ns":"config","ev":"config","id":4,"wifiCount":1,"token":true,"target":"store","look":true,"name":"buzzer-12-koi","number":12,"fw":"4a45fc32","role":"player","ver":"1.0.0","board":"buzzerboard-rev1","hw":2291,"side":false,"autoUpdate":true,"vibration":null,"vibrationMotors":null}` |
| `{"ns":"config","cmd":"token","id":5,"token":"github_pat_…"}` | `{"ns":"config","ev":"token","id":5,"ok":true,"token":true}` |
| `{"ns":"config","cmd":"look","id":6,"leds":["#ffffff","#ff0800",…,"#ff0800"]}` | `{"ns":"config","ev":"look","id":6,"ok":true,"leds":24}` |
| `{"ns":"config","cmd":"name","id":7,"name":"buzzer-12-koi"}` | `{"ns":"config","ev":"name","id":7,"ok":true,"name":"buzzer-12-koi"}` |
| `{"ns":"config","cmd":"role","id":8,"role":"teacher"}` | `{"ns":"config","ev":"role","id":8,"ok":true,"role":"teacher"}` |
| `{"ns":"config","cmd":"equip","id":9,"side":true}` | `{"ns":"config","ev":"equip","id":9,"ok":true,"side":true}` |
| `{"ns":"config","cmd":"autoupdate","id":10,"on":false}` | `{"ns":"config","ev":"autoupdate","id":10,"ok":true,"on":false}` |
| `{"ns":"config","cmd":"vibration","id":11,"level":1}` | `{"ns":"config","ev":"vibration","id":11,"ok":true,"level":1,"motors":1}` |

- `wifi` replaces the whole list: 0-5 networks, `ssid` 1-32 bytes, `pass` `""`
  (open network) or 8-63 bytes. Passwords are never echoed or logged. Five
  long entries do not fit one 512-byte line. The list takes effect at the
  next connection (an update, a restart). The devices use 2.4 GHz only:
  enter networks that offer 2.4 GHz.
- `token`: the GitHub token the device sends with release and PR downloads
  (0-127 bytes, `""` clears it), the same setting as **Personal access
  token** in the web UI. Set it on every device before a fleet `update`:
  GitHub allows 60 anonymous API requests per hour and IP address, and a
  device makes up to 3 per update. The reply and `get` only say whether a
  token is set; it is never echoed or logged.
- `charge`: `store` (charger VREG 4.05 V, about 80 %) or `event` (4.20 V,
  100 %). Stored in NVS, default `store`, applied at once; `store_failed`
  (nothing changed) if NVS does not take it. Lowering the target while VBAT
  is above the new VREG on USB trips the charger's battery over-voltage
  protection: it stops charging until VBAT has come down. That is expected
  and not reported as an error (up to 4.25 V).
- `ap`: the maintenance AP (SSID = device name, password = the AP password
  from the device config) for `minutes` (1-60, default 10), on the current
  radio channel. Buzzerboard only; it has no fallback AP. Holding L1 + R2 for
  3 s in active state opens it for 10 minutes as well. While it is open the
  status LED pulses blue slowly.
- `look`: the device's own colours on the score column, 24 `"#rrggbb"`
  from LED1 to the USB-C end, or `[]` to remove them. Stored in NVS. Active
  and idle, the calm breath shows in these colours (see "Calm breath").
- `name`: the device name, the same setting as the name in the web UI: the
  mDNS host (`<name>.local`), the maintenance AP's SSID and the MQTT client.
  1-31 of `a-z`, `0-9` and `-`, not starting or ending with `-`. Stored in
  the config file, it applies from the next restart. Without one a device is
  `light-` and the last 6 hex digits of its MAC.
- `role`: `player` or `teacher` (the Presenter-Buzzer, see "Presenter-Buzzer" above). Stored in NVS, default `player`. Outside a session it applies at once, in a session from the next one; `store_failed` if NVS does not take it.
- `equip` (Buzzerboard): what the device has on top of its board. `side`: side keys
  `l1`, `l2`, `r1`, `r2` fitted on a rev 1 board, at the places of rev 2.
  Stored in NVS, kept across updates, applied at once; the capability
  `side` follows in `hw` (a rev 2 board always has it). `store_failed` if
  NVS does not take it.
- `autoupdate` (Buzzerboard): `on` switches the automatic update of this
  Buzzerboard on or off. Stored in NVS, default on. A device that runs a release looks for
  a newer release with the same major version 10 minutes after the start
  and then every 24 h, and installs it when it is in no session, standby
  or test, is not the bridge, has had no key press for 10 minutes, and has
  a WiFi network and USB or at least 3.5 V. From the download on, the LEDs
  show the update as in `fleet update`. PR and local builds do not update
  themselves.
- `vibration` (Buzzerboard rev 2, [vibration.md](vibration.md)): `level`
  0-3 sets how strongly the vibration motor runs: 0 Aus (also for the hub's
  locate), 1 Leicht, 2 Mittel, 3 Stark; `motors` 1 or 2 says whether
  Vibrationsmotor A is fitted besides B
  ([Two motors](vibration.md#two-motors)). Give one or both. Stored in NVS,
  defaults level 2 and motors 1, applied at once; the reply has both.
  `store_failed` if NVS does not take it.
- `get`: `name` is the device name; `look` says whether own colours are set; `number` is `null` without a device number; `fw` is the firmware
  build (first 4 bytes of the app image's SHA-256, as in `link hello`); `role` is `player` or `teacher`; `ver`, `board`, `hw` as in "Version, board and capabilities"; on a Buzzerboard `side` says whether side keys are fitted, `autoUpdate` whether the automatic update is on, `vibration` the vibration level and `vibrationMotors` the number of motors (both `null` without the motor's driver).

## `fleet` (bridge)

| Command | Mesh frame |
|---|---|
| `{"ns":"fleet","cmd":"update","id":5,"source":"release"}` | every device installs the latest release |
| `{"ns":"fleet","cmd":"update","id":5,"source":"pr","pr":481}` | every device installs the build of PR 481 |
| `{"ns":"fleet","cmd":"charge","id":6,"target":"event"}` | every device sets its charge target |
| `{"ns":"fleet","cmd":"off","id":7}` | every device on battery enters ship mode; devices on USB ignore it |
| `{"ns":"fleet","cmd":"ap","id":8,"mac":"02:00:00:00:00:11"}` | that device opens its maintenance AP for 10 minutes |
| `{"ns":"fleet","cmd":"brightness","id":9,"level":8}` | every device sets its LED brightness |
| `{"ns":"fleet","cmd":"volume","id":10,"level":6}` | every device with a sounder sets its volume (cap `sound`) |
| `{"ns":"fleet","cmd":"op","id":11,"op":"identify","arg":10,"targets":["02:00:00:00:00:11"]}` | a device op of the hub's menus, to the listed devices or every device |

Each is answered with `{"ns":"fleet","ev":"sent","id":…}` once queued. The
bridge sends every command three times, 300-700 ms apart, with one nonce;
devices act once per nonce within 30 s. Devices with a mesh route send the
commands on ([mesh-routing.md](mesh-routing.md)). Buzzerboards and hubs
with a detected touch chip act on fleet commands, and every hub build acts
on `update`, with its own firmware file. In a game session devices act only
on `brightness`, `volume` and `op`.

- `update`: after its three repeats the bridge also sends the command on
  every other WiFi channel (1-13, three copies per channel 400 ms apart,
  about 15 s), so devices that stay on another channel get it too. For that
  it leaves its WiFi connection and connects again afterwards, first to the
  same access point on the same channel. A device
  needs a WiFi network and, on battery, VBAT of at least 3.5 V. It connects
  WiFi for the update (also from charging mode), waits until the connection
  has held for 3 s, installs and restarts. A device that runs the requested
  build already stays as it is. Every request to GitHub gets up to three
  tries, 2 s apart, while the connection fails, GitHub answers 5xx or the
  answer to the release lookup stops for 30 s; then the update ends with
  `lookup_failed`. A
  download that breaks off (30 s without data, or the connection ends early)
  goes on from the byte where it broke off, until three tries in a row bring
  no new bytes; before each new try WiFi has to hold for 3 s again. A
  Buzzerboard or hub whose filesystem image fails after its firmware
  restarts into the new firmware and reports `upd` `idle` with `updErr`
  `download_failed`; it loads the image at its next look for updates (a hub
  once a day, a Buzzerboard with auto-update) or with the next `update` of
  the same version, without a restart. A lamp keeps the firmware it had. The
  fleet command does not need the device's "PR installs" setting. A hub needs its WiFi set with
  `config wifi`. A Buzzerboard bridge or
  a hub bridge updates itself too, once the repeats and the channel sweep
  are out and it is back on its WiFi, the hub with its own firmware file.
  A hub restarts first and installs the update right after that start,
  which runs without web server, mDNS and ArduinoOTA; if no new firmware
  comes of it, the hub restarts into normal operation;
  the console
  reconnects after the bridge's restart. While its own update runs a
  device starts no session (`game session` answers `updating`) and takes
  no invite. Without
  a GitHub token a Buzzerboard or hub reads the version from the release's
  `version.txt` and makes a GitHub API call only for a release without that
  file; a lamp makes one call per update. All of them download the files from
  the release's public download URLs. A new
  firmware counts as installed once it has run for 20 s, on a Buzzerboard or
  hub also with its radio up and the keys, the Hall keys, the display and the
  touch controller working that worked before the update; after 60 s without
  one of them the device goes back to its previous firmware
  (`rolled_back`). WiFi, the SD card, a hub in reach and the battery level
  play no part. Leave the devices on for a minute after their restart.

  The Buzzerboard LEDs show the update:
  - from the command on: one ring LED runs round in blue, the status dot is
    blue, and the column fills blue with the download;
  - restarted with the new firmware: ring, column and status dot green;
  - the requested build ran already: ring and status dot green;
  - failed: the ring blinks red, the status dot is red, and the column
    shows the error number (`updErr` in the `status` event) as red LEDs
    from LED1.

  The result shows for 10 minutes; a key press ends it and does nothing
  else.
- `charge`: a Buzzerboard bridge sets its own charge target too.
- `off`, `ap`: not applied to the bridge itself (it runs on USB). A device
  in charging mode ignores `ap`.
- `volume`: `level` 0-10 (0 silent, default 2), stored on each device with
  a sounder ([sound.md](sound.md)); devices without one ignore it. Also
  during a session, like `brightness`. A Buzzerboard bridge sets its own
  volume too.
- `brightness`: `level` 0-255, the scale of every LightWitch brightness (8 is
  about 3 %, the Buzzerboard default; one LED step is 1/255). Each device
  sets it as the brightness override of its LEDs, the same setting Up and
  Down change (stored in the flash only when it changes, 2 s after the last
  change): it overrides the brightness of the device's group (the
  "room"), and the keys go on from there. 0 switches the LEDs off as Down
  does. A Buzzerboard bridge sets its own brightness too, at once. Also
  while the bridge runs a game session: then it sends the command on the
  session channel, the participants act on it (their session display
  follows the brightness, at least 2) and the reply is `sent` as well; the
  other fleet commands still get `session_active`. Devices outside the
  session only get it while they listen on that channel.
- `op`: the device ops the hub sends from its device menus, with the same
  frame. `op` one of `identify` (`arg` seconds of blinking, 0 stops),
  `light` (`arg` 0 dark, 1 lit), `role` (`arg` 1 Presenter-Buzzer, 0 player;
  the device follows this gateway's room), `anonymous` (the device plays
  anonymously in its session), `lage` (`arg` 1 `hochkant`, 2 `quer`,
  3 `quer-links`, 4 `liegend`, 0 the rounds decide), `park` (`arg` 1
  parked, 0 back), `reboot`, `info`, `autoupdate` (`arg` 1 on, 0 off),
  `equip` (`arg` the entry, 1 side keys; `value` 1 fitted, 0 not), `save`
  (`arg` power saving 0 off, 1 gentle, 2 strong), `join` (the device joins
  this bridge's session without a key press), `move` (as `join`, also from
  another session, which it leaves first), `forget` (the device deletes
  its network key and restarts), `vibration` (`arg` the vibration level
  0 Aus, 1 Leicht, 2 Mittel, 3 Stark, stored on each device with the
  motor's driver, [vibration.md](vibration.md); devices without one
  ignore it) or `trace` (the device sends its event memory, see
  "`trace` event"). `arg` 0-255 and `value` 0-65535, both
  default 0. `targets`: up to 32 MACs, without it every device; `join`,
  `move`, `forget` and `trace` only with `targets`, `join` and `move` only in a
  session (`no_session`). Also during a session. The bridge does not
  apply an op to itself. The devices answer every op but `reboot`, `join`,
  `move`, `forget`, `vibration` and `trace` with an `info` line.

### `info` event

What a device reports about itself: its answer to an `op`, and once 2-6 s
after it starts. Only from devices in radio range of the bridge.

`{"ns":"fleet","ev":"info","mac":"02:00:00:00:00:11","n":12,"name":"Kiwi","teacher":false,"anonymous":false,"dark":false,"parked":false,"session":true,"identify":false,"usb":false,"autoUpdate":true,"lage":"hochkant","lageSet":null,"uptimeS":812,"heapKb":104,"channel":6,"txDbm":20,"hops":1,"bat":64,"fw":"4a45fc32","ver":"1.0.0-pr.570.463","board":"buzzerboard-rev1","hw":31,"rssi":-52}`

| Field | Meaning |
|---|---|
| `n` | device number, `null` without one |
| `name` | the device name |
| `teacher`, `anonymous`, `dark`, `parked`, `session`, `identify`, `usb`, `autoUpdate` | its state |
| `lage` | the orientation it stands in, `lageSet` the one set with `op lage`; `null` for none |
| `uptimeS`, `heapKb`, `channel`, `txDbm` | uptime in s, free internal heap in KB, WiFi channel, transmit power |
| `hops` | mesh hops to the gateway, `null` without a route |
| `bat` | battery percent, `null` without a battery |
| `fw` | firmware build; `ver`, `board`, `hw` from firmware 1.0.0 |
| `rssi` | signal strength at the bridge |

### `status` event

One line per device that sent a FleetStatus frame, the latest value per
device (like `game value`): after every new frame, and all of them again
after `link hello`. A Buzzerboard bridge lists itself too (`rssi` 0).

`{"ns":"fleet","ev":"status","mac":"02:00:00:00:00:11","n":12,"state":"charging","bat":64,"vbat":3912,"chg":"charging","target":"store","usb":true,"usbData":false,"ibat":412,"used":0,"wifi":true,"fw":"4a45fc32","upd":"idle","pct":0,"updErr":"","err":0,"help":0,"rssi":-48,"age":2}`

| Field | Meaning |
|---|---|
| `mac` | the device |
| `n` | device number, `null` without one |
| `state` | `active`, `charging`, `standby` |
| `bat` | battery percent, `null` if unknown |
| `vbat` | battery voltage in mV, `null` if unknown |
| `chg` | `charging`, `full`, `discharging`, `fault`, or `none` (no charger) |
| `target` | `store` or `event` |
| `usb` | USB power present |
| `usbData` | a computer on the USB data lines (link traffic or USB frames from a host); `usb` without `usbData` is a charger |
| `ibat` | mean battery current in mA since the device's previous status, positive while charging; `null` if unknown or from firmware without the power report ([Technical log](techlog.md)) |
| `used` | mAh taken out since the last full charge; `null` if unknown (not full since a cold start) |
| `wifi` | at least one WiFi network configured |
| `fw` | firmware build, 8 hex digits |
| `upd` | last fleet update: `idle`, `checking`, `downloading`, `installing` (written, restarting), `failed` |
| `pct` | update progress 0-100 |
| `updErr` | why the last fleet update failed: `""`, `no_wifi` (1, no network configured), `wifi_failed` (2, no configured network reachable), `low_battery` (3), `failed` (4, other), `lookup_failed` (5, the release lookup at GitHub), `no_file` (6, the release has no file for this build), `download_failed` (7, download or flash write; with `upd` `idle` the firmware is installed and only its web interface is still to come), `rolled_back` (8, the new firmware restarted during its trial or lacked a part of the device, and the previous one runs again), `restarted` (9, the device restarted while it checked or downloaded, or restarted itself after checking for 10 minutes); the number is the count of red column LEDs |
| `err` | error bits, see below |
| `help` | running number 1-255 of the last [help key](hub.md#help-key) press, for 60 s; 0 for none. Take each number of a device once |
| `rssi` | of the last frame at the bridge; for a status passed on over the mesh, as the device's parent received it |
| `age` | seconds since that frame |

A device that reports them also has `rest` (its rest state, provisional, as
in the `device` line, `null` when unknown), `failed` (sends without an ACK,
0-65535, runs on past the end) and `switches` (parent changes, 0-255, runs
on) between `help` and `rssi`.

### `trace` event

The [event memory](techlog.md#event-memory) of a device, after op `trace` or
with a help mark, as the parts come in. Each part comes twice; take the first
by `mac`, `id`, `part` and `from`. In a game session too.

`{"ns":"fleet","ev":"trace","mac":"02:00:00:00:00:11","n":12,"id":5,"mark":3,"part":0,"parts":2,"now":61234,"from":0,"e":[[60630,4,3355460626],[60891,6,268435457]]}`

| Field | Meaning |
|---|---|
| `id` | the same in every line of one answer |
| `mark` | running number of the help mark, 0 when fetched |
| `part`, `parts` | the radio frame, from 0 |
| `now` | the device's clock in 0.1 s when it sent the part |
| `from`, `e` | the entries of the part from this one on, up to 13 a line: time on the same clock, kind, value ([protocol.md](protocol.md#event-memory)) |
| `crash` | in place of `from` and `e`, the last panic: `{"at":…,"pc":…,"reason":"…","bt":[…]}` |

### Error bits (`err`)

| Bit | Name | Meaning |
|---|---|---|
| 0 | charger offline | the charger is configured but does not answer |
| 1 | TS cold | battery NTC cold, charging suspended (on USB only) |
| 2 | TS hot | battery NTC hot, charging suspended (on USB only) |
| 3 | thermal shutdown | the charger IC is in thermal shutdown |
| 4 | battery fault | battery over-current or over-voltage protection |
| 5 | safety timer | the charge safety timer expired (on USB only) |
| 6 | supply fault | VBUS over-voltage or VSYS short/over-voltage |
| 7 | TS bias fault | NTC bias reference fault, e.g. no NTC (on USB only) |
| 8 | low battery | on battery below 3.5 V |
| 9 | weak supply | charging mode: USB power present but the battery discharges (see above) |

Bits 0-7 make `chg` `fault` while USB power is present. Bit 4 is left out
while VBAT is between a lowered charge voltage and 4.25 V (see `config charge`).

## `test` (any device, factory test)

| Command | Reply |
|---|---|
| `{"ns":"test","cmd":"info","id":1}` | `info`, see below |
| `{"ns":"test","cmd":"leds","id":2}` | `{"ns":"test","ev":"leds","id":2,"ok":true}` when done |
| `{"ns":"test","cmd":"keys","id":3}` | `{"ns":"test","ev":"keys","id":3,"ok":true}`, then `{"ns":"test","ev":"key","key":"l1"}` per press |
| `{"ns":"test","cmd":"keys-end","id":4}` | `{"ns":"test","ev":"keys-end","id":4,"ok":true}` |
| `{"ns":"test","cmd":"charge","id":5}` | `{"ns":"test","ev":"charge","id":5,"ok":true,"samples":30,"ibus":441,"ibat":612,"vbus":4990}` after 10 s |
| `{"ns":"test","cmd":"reboot","id":6}` | `{"ns":"test","ev":"reboot","id":6,"ok":true}`, then a restart into normal operation |
| `{"ns":"test","cmd":"display","id":7}` | `display`, see below (hubs only) |
| `{"ns":"test","cmd":"screen","id":8}` | `screen` lines, then `{"ns":"test","ev":"screen","id":8,"ok":true}` (hubs only) |
| `{"ns":"test","cmd":"hall","id":9}` | `hall`, then `field` lines, see below (Hall keys only) |
| `{"ns":"test","cmd":"hall-end","id":10}` | `{"ns":"test","ev":"hall-end","id":10,"ok":true}` |
| `{"ns":"test","cmd":"hall-cal","key":"l1","step":"rest","id":11}` | `hall-cal` with the mean, see below |
| `{"ns":"test","cmd":"sound","step":"cues","id":12}` | `tone` lines, then `{"ns":"test","ev":"sound","id":12,"ok":true,"step":"cues","n":24}` (piezo only) |
| `{"ns":"test","cmd":"sound-end","id":13}` | `{"ns":"test","ev":"sound-end","id":13,"ok":true,"stopped":true}` |
| `{"ns":"test","cmd":"light","id":14}` | `{"ns":"test","ev":"light","id":14,"ok":true,"zone":"column","stage":"highlight","level":0,"gains":{"column":255,"ring":255,"directions":255,"enter":255,"dot":255}}`, then a `light` line per press (Buzzerboard) |
| `{"ns":"test","cmd":"light-end","id":15}` | `{"ns":"test","ev":"light-end","id":15,"ok":true,"gains":{"column":230,"ring":255,"directions":186,"enter":255,"dot":120}}` |
| `{"ns":"test","cmd":"vibration","id":16}` | `pattern` lines, then `vibration` with what the driver reported, see below (vibration motor only) |
| `{"ns":"test","cmd":"vibration-end","id":17}` | `{"ns":"test","ev":"vibration-end","id":17,"ok":true,"stopped":true}` |
| `{"ns":"test","cmd":"vibration","id":18,"steps":[{"mv":3300,"ms":120},{"mv":3300,"ms":30,"flip":true},{"ms":150},{"mv":3300,"ms":120,"coil":"A"}]}` | `{"ns":"test","ev":"pattern","i":0,"n":1,"steps":4,"ms":420,"ok":true}`, then `vibration` as for id 16 |

- `info`:
  `{"ns":"test","ev":"info","id":1,"mac":"…","fw":"4a45fc32","n":12,"charger":{"found":true,"rev":1,"fault":0},"vbat":3912,"vbus":5012,"ibus":420,"ibat":380,"ts":58.9,"tsC":25.1,"tdie":31.5,"chg":"charging","led":"spi","imu":{"id":106,"g":[0.012,-0.020,1.003]}}`.
  Voltages in mV, currents in mA (`ibat` positive while charging), `ts` in %
  of the TS bias and `tsC` in °C (USB only, else `null`), `tdie` in °C,
  `charger.fault` the charger's FAULT_Status_0 register, `imu.id` the
  WHO_AM_I value (106 = 0x6A), `imu.g` one accelerometer reading in g.
  Without a charger reading the measurements are `null`; without an IMU `imu` is `null`.
  `led` names the wire light 0's frames go out on: `spi` (SPI with DMA),
  `rmt` (the RMT fallback) or `direct` (no temporal dithering); `null` for a
  WS2801 light. The start log says the same in its `[led] light 0` line.
- `leds`: all LEDs (34 on rev 1, 36 on rev 2) white, red, green, blue at the display brightness, at least 8 (0.6 s each),
  then one white LED runs along the chain (60 ms per LED).
- `keys`: each key lights an LED while the test runs: BUZZ the ring, the
  D-pad keys their own LED, L1, L2, R1, R2 and POWER every other column LED
  from the USB-C end. Keys do nothing else meanwhile.
- `charge`: charges at the `event` target for 10 s with the LEDs dark and
  returns the mean IBUS, IBAT and VBUS of the charger ADC samples; `ok`
  is `false` without samples.
- `display` (hubs): draws and sends three fixed loads `n` frames each and
  answers with the times per frame in µs:
  `{"ns":"test","ev":"display","id":7,"ok":true,"spiHz":48000000,"n":12,"full":[81234,90321,52011,55120,133245,144010,431],"small":[…],"same":[…]}`.
  Each load lists draw (average, maximum), send (average, maximum), screen
  (average, maximum) and the rows sent per frame. Draw is the time to draw
  the frame, send to compare it with the last one and hand the changed rows
  to SPI, screen from the start of drawing until the last pixel is out.
  `full` switches between the tabs Sitzung, Ablauf and Geräte, `small` turns a
  note in the header on and off, `same` draws the same frame again.
  `spiHz` is the panel's SPI clock. The hub draws its own page again
  afterwards.
- `screen` (hubs): the frame on the screen, 64 pixels of a row per line,
  RGB565 big-endian in base64, top row first:
  `{"ns":"test","ev":"screen","y":0,"x":64,"px":"…"}` (320 × 480: 2400 lines;
  in Querformat 480 × 320, the last line of a row 32 pixels).
  With `"info":true` the frame is Einstellungen (page Hub), drawn for this; the screen
  stays as it is. Read the lines as they come (about 0.5 MB).
- `hall` (Buzzerboard rev 2, [hall-keys.md](hall-keys.md)): the keys and
  their calibration, then every `ms` (20-1000, default 50) one `field` line
  until `hall-end`:
  `{"ns":"test","ev":"hall","id":9,"ok":true,"ms":50,"keys":[{"key":"l1","found":true,"rangeMt":133,"cal":{"rest":[12,-40,1530],"pressed":[20,-35,3120],"press":55,"release":35}},{"key":"l2","found":true,"rangeMt":133,"cal":null}]}`,
  `{"ns":"test","ev":"field","ms":51230,"l1":{"raw":[14,-41,2310],"t":125,"down":false},"l2":{"raw":[3,8,1475],"t":null,"down":false}}`.
  `raw` is X, Y, Z in counts (`rangeMt` mT = 32768), `t` the travel 0-255
  (`null` without a calibration), `ms` the device's uptime. A key without a
  sensor is missing from `field`. Keys keep working meanwhile.
- `hall-cal`: `key` `l1` or `l2`, `step`:
  - `rest` (key released) or `pressed` (key held fully down): averages `n`
    readings (10-1000, default 100, 100 per second) and answers
    `{"ns":"test","ev":"hall-cal","id":11,"ok":true,"key":"l1","step":"rest","n":100,"mean":[12,-40,1530],"sd":[3.1,2.8,1.9],"mt":[0.049,-0.162,6.217]}`
    (`sd` in counts, `mt` the mean in mT). The link keeps both until it
    closes; a later `rest` or `pressed` replaces its own.
  - `save`: checks rest and pressed of this link session and stores them,
    with `press` and `release` in % (defaults 55 and 35):
    `{"ns":"test","ev":"hall-cal","id":14,"ok":true,"key":"l1","step":"save","spanMt":6.46,"noiseMt":0.0081,"ratio":797,"press":55,"release":35}`.
    A calibration that fails a check answers `"ok":false` with `error`
    `cal_span`, `cal_noise` or `cal_thresholds` and stays unstored.
  - `clear`: removes the stored calibration; the key stays up until the next
    `save`.
- `sound` (Buzzerboard rev 2, [sound.md](sound.md)): plays test sounds one
  after the other, whatever the sound rules say:
  - `cues`: the 24 built-in sounds, 0.8 s apart;
  - `sweep`: 1000 to 8000 Hz in steps of 250 Hz, 0.4 s each, 0.3 s apart;
  - `levels`: 4000 Hz at volume 1 to 10;
  - `tone`: one tone, `hz` 200-12000, `ms` 50-3000 (default 400).

  `volume` 1-10 (default: the device's stored volume; `levels` sets its own)
  and `eq` (default `true`; `false` leaves out the pitch correction to
  measure the piezo itself). Per sound one line as it starts:
  `{"ns":"test","ev":"tone","i":3,"n":29,"hz":1750,"volume":6,"eq":false,"ok":true}`
  (`cue` instead of `hz` for a built-in sound). The stored volume stays as
  it is. `sound-end` stops early.
- `light` (Buzzerboard, owner 2026-12-19): the brightness test picture for
  setting the zone gains by eye, once per board revision in its case (see
  "Brightness stages" under "Display in rounds"). Every LED shows white at
  one stage, each zone with its gain; `level` 1-255 sets the device
  brightness for the picture (default: the display brightness, `level` 0
  in the replies). The keys go to the picture: Links and Rechts choose the
  zone (`column`, `ring`, `directions`, `enter`, `dot`), which goes dark for
  0.3 s; Hoch and Runter raise or lower its gain by a tenth (8-255); Mitte
  steps the stage from Highlight to Aktiv to Grund and back. Every press
  answers with a `light` line without `id` and the state after it:
  `{"ns":"test","ev":"light","zone":"dot","stage":"active","level":0,"gains":{"column":230,"ring":255,"directions":186,"enter":255,"dot":120}}`.
  Keep the zone that looks darkest at Highlight at 255 and lower the
  others until each stage looks alike in every zone. `light-end` answers
  with the gains reached; the device takes its own gains again
  (`kZoneGain` in `src/game/GameConfig.h`, where the values go for good).
  Refused on a participant in a session (`session_active`).
- `vibration` (Buzzerboard rev 2, [vibration.md](vibration.md)): plays the
  vibration patterns one after the other, 0.7 s apart, whatever the rules
  say:
  - `pattern`: `all` (default) or one of `tap`, `double`, `tick`, `right`,
    `winner`, `wrong`, `locate` (one round);
  - `level` 1-3 (default: the stored level, 2 if it is 0);
  - `motors` 1 or 2 (default: the stored number),
    [Two motors](vibration.md#two-motors);
  - or instead raw steps without the kick and the minimum, to measure the
    motor: `steps`, 1-8 steps played one after the other. Each has `ms`
    10-2000 and `mv` 500-3300 (a step without `mv` is a pause); a step with
    `mv` takes `to` 500-3300 (a ramp from `mv` to `to` over the step, in
    steps of 10 ms), `coil` `A`, `B` (default) or `AB` (both coils, 71 %
    each) and `flip` `true` (the step starts with the coil's polarity
    reversed, a brake; about 5 ms of it the motor is off). One step can
    also stand in the command itself, with `mv`.

  Per pattern one line as it starts:
  `{"ns":"test","ev":"pattern","i":3,"n":7,"pattern":"right","level":2,"motors":1,"ok":true}`
  (for one raw step `mv`, `ms` and `coil` instead, for several `steps` and
  `ms`, their sum), at the end
  `{"ns":"test","ev":"vibration","id":16,"ok":true,"n":7,"found":true,"version":64,"readsOk":true,"ifcnt":5,"mscnt":262,"amp":999,"coil":"B","wakes":4,"vsys":3912}`.
  `found` says whether the driver chip answered at the start with `version`
  64 (0x40); `readsOk` whether the last wake read the chip back; `ifcnt` the
  writes the chip took after that wake; `mscnt` where the last turn of the
  sine table ended, `coil` the coil it turned to and `amp` that coil's share
  there in permille; `wakes` since the start; `vsys` the VSYS reading in mV
  the voltages were scaled to (`null` without one: 4600 mV). The stored
  level and number of motors stay as they are. `vibration-end` stops
  early.
- `motion`: see "Motion recording" below.
- The link closing ends a running test.

### Motion recording

`test motion` records the raw readings of the motion sensor, to set the
thresholds of the [rest state](techlog.md#rest-state) from real situations
(LightWitch #601). Outside a session, on any device with the sensor:

`{"ns":"test","cmd":"motion","id":16,"s":60,"tap":false}`

`s`: how long, 1-300 s (default 60). `tap` true also counts knocks with the
sensor's own detection, which runs it at 416 Hz for the recording. The device
answers `{"ns":"test","ev":"motion","id":16,"ok":true,"s":60,"tap":false}`,
then about twice a second a line with up to 13 readings at 26 Hz:

`{"ns":"test","ev":"motion","mg":[[512,-3,12,998],[550,-2,12,1001]],"spread":4.1,"rest":"still","knocks":0}`

`mg`: each reading as milliseconds since the start and X, Y, Z in mg on the
board's axes. `spread` (mg) and `rest` are what the detector makes of them,
`knocks` counts since the start. At the end, or on
`{"ns":"test","cmd":"motion-end","id":17}`, comes
`{"ns":"test","ev":"motion-end","ok":true,"samples":1560,"knocks":0}`. Keep
sending `link ping` during the recording, as on any open link.

## `hub` (hub as bridge)

The hub logs every session on its SD card and keeps, per group, which
catalog questions were played (docs/hub.md, "Groups on the SD card" and
"Session log"). Send `hub question` for each catalog question a round asks:
the hub logs the question with the round and counts it as played in the
group picked at the hub.

| Command | Reply |
|---|---|
| `{"ns":"hub","cmd":"question","id":1,"round":51234,"qid":"z-x-001","question":"…","answers":["…","…","…"],"correct":2,"category":"…","solution":"…"}` | `{"ns":"hub","ev":"question","id":1,"round":51234,"known":false}` |
| `{"ns":"hub","cmd":"round","id":8,"round":51235,"poll":true}` | `{"ns":"hub","ev":"round","id":8,"round":51235,"poll":true}` |
| `{"ns":"hub","cmd":"correct","id":9,"round":51230,"correct":[1,3]}` | `{"ns":"hub","ev":"correct","id":9,"round":51230,"correct":[1,3]}` |
| `{"ns":"hub","cmd":"correct","id":10,"round":51231,"n":7,"verdict":"right"}` | `{"ns":"hub","ev":"correct","id":10,"round":51231,"n":7,"verdict":"right"}` |
| `{"ns":"hub","cmd":"strike","id":11,"round":51230,"on":true}` | `{"ns":"hub","ev":"strike","id":11,"round":51230,"on":true}` |
| `{"ns":"hub","cmd":"mark","id":12,"seq":3,"label":"test-3"}` | `{"ns":"hub","ev":"mark","id":12,"seq":3}` |
| `{"ns":"hub","cmd":"group","id":2}` | `{"ns":"hub","ev":"group","id":2,"name":"Schule/5A"}` |

- `question`: send it right before or after the `game round` of that round,
  before the round closes. `round` is the id from `game round`, `qid` the
  catalog's `round.id` (1-47 bytes). `question` is required. `answers` (2-4,
  in the catalog's order) and `correct` (1 to the number of answers) go with
  a question that has options; leave both out for one without, such as an
  estimate on a scale. `category` and `solution` are optional. The hub logs the answers by
  direction as the console's answer slots place them (two answers on Up and
  Down). It keeps the texts for its log only and cuts them to 203 bytes
  (question), 83 (each answer), 31 (category) and 127 (solution). Keep the
  whole line within 512 bytes; leave `solution` out when it does not fit.
- `known`: `true` when the picked group, a group above it or a group below
  it already played the question. The hub counts it as played either way.
- `round`: send `"poll":true` with the `game round` that opens a `choice`
  without a right answer (an Abstimmung). The hub then names the round
  "Abstimmung" and shows one Ergebnisbalken per answer once it closes, as
  for its own Abstimmung; `"poll":false` takes it back. `round` is the id
  from `game round`. A hub lists `"poll"` in `caps` of its reply to `link
  hello`.
- `correct` and `strike` (#589, docs/glossary.md, "Corrections") put an
  earlier round of the session right; the running one changes with `game
  round`. `correct` takes the right answers of a `choice` (a slot 1-5, a
  list, or `null` for none), or with `n` the `verdict` on a number that
  pressed in a race (`right`, `wrong` or `null` to take it back). `strike`
  with `on` true: the round counts nowhere; false lets it count again. The
  hub counts its points again and adds a row to the session log, the
  buzzers show nothing. `unknown_round`: the hub has no such round (it
  keeps the newest 24 and forgets them on a restart), it is one of another
  kind, or it is struck. A hub lists `"corrections"` in `caps` of its reply
  to `link hello`.
- `mark`: a marker of the client for the hub's [technical log](techlog.md)
  (row `marke`, "Marke Nr. 3 vom Programm: test-3"). `seq` 1-255 is the
  client's running number, `label` optional, 1-23 letters, digits, `.`, `_`
  or `-`. A hub lists `"mark"` in `caps`.
- `group`: the level picked at the hub as a path below `/gruppen` on the
  card, `null` for the top level ("Ohne Gruppe"). The hub sends the `group`
  event without `id` after `hello` and whenever the level changes; the level
  changes only between sessions.

### Settings of the client

A client puts its own settings on the hub's screen, and the hub sends a
value picked there back. The hub shows each setting by its label and type and
does not know what it means; the client stays the owner of every value. A
hub lists `"settings"` in `caps` of its reply to `link hello`.

| Command | Reply |
|---|---|
| `{"ns":"hub","cmd":"settings","id":3,"title":"Quiz"}` | `{"ns":"hub","ev":"settings","id":3}` |
| `{"ns":"hub","cmd":"setting","id":4,"key":"voting","label":"Themenwahl","type":"switch","value":1}` | `{"ns":"hub","ev":"setting","id":4,"key":"voting","value":1}` |
| `{"ns":"hub","cmd":"setting","id":5,"key":"perRound","label":"Fragen je Runde","type":"number","min":1,"max":20,"value":4}` | `{"ns":"hub","ev":"setting","id":5,"key":"perRound","value":4}` |
| `{"ns":"hub","cmd":"setting","id":6,"key":"time","label":"Antwortzeit","type":"choice","options":["10 s","20 s","30 s"],"value":1}` | `{"ns":"hub","ev":"setting","id":6,"key":"time","value":1}` |
| `{"ns":"hub","cmd":"setting","id":7,"key":"perRound","value":5}` | `{"ns":"hub","ev":"setting","id":7,"key":"perRound","value":5}` |

- `settings` starts a new list under `title` (1-31 bytes) and takes the
  previous one off the screen; `"title":null` takes the list off without a
  new one. Send `settings` after every `hello`: the hub forgets the list on
  `hello` and when the link closes.
- `setting` adds a setting at the end of the list or changes the one with
  the same `key` in place. The list shows up to 16 settings in the order the
  client sent them. `key` has 1-23 letters, digits, `.`, `_` or `-`;
  `label` has 1-31 bytes. `help` (optional, 0-191 bytes) says what the
  setting does in a sentence or two; a tap on the label shows it with the
  setting. `pin` (optional, `true`) shows the setting on the hub's session
  page too, beside the session's own state; the hub shows the first two
  pinned settings there. `value` is an integer:
  - `switch`: `0` (off) or `1` (on).
  - `number`: from `min` to `max` (integers, `min` < `max`); the hub steps by
    `step` (1 to `max` - `min`, default 1) and shows `unit` (0-7 bytes,
    optional) after the number.
  - `choice`: the index of the option in `options` (2-16 strings of 1-15
    bytes each), from 0.
- A `setting` with only `key` and `value` sets the value of a setting the
  list already has.
- A value picked at the hub arrives as an event without `id`:
  `{"ns":"hub","ev":"setting","key":"perRound","value":5}`. The hub shows it
  as waiting until the client sends the setting with its value; after 3 s
  without that, the hub shows the client's value again. Send the setting
  back with the value the client keeps, also when it keeps the old one.

### The client's Ablauf

A client puts its Ablauf on the hub's screen: what runs now and what comes,
one card each (#593). The client owns the list and its rules. The hub shows
it, sends every tap on it back and shows what the client then sends. A hub
lists `"flow"` in `caps` of its reply to `link hello`.

| Command | Reply |
|---|---|
| `{"ns":"hub","cmd":"flow","id":3,"title":"Quiz","keys":[1,3,4],"more":4,"add":true}` | `{"ns":"hub","ev":"flow","id":3}` |
| `{"ns":"hub","cmd":"choices","id":4,"of":"category","from":0,"n":3,"labels":["Erdkunde","Sport","Tiere"]}` | `{"ns":"hub","ev":"choices","id":4}` |
| `{"ns":"hub","cmd":"card","id":5,"key":3,"kind":"question","title":"Erdkunde: Inseln","line":"Frage 2 von 4","can":["down","skip","category"],"after":true,"category":0}` | `{"ns":"hub","ev":"card","id":5,"key":3}` |
| `{"ns":"hub","cmd":"text","id":6,"key":3,"question":"Welche Insel ist größer?","answers":["Rügen","Usedom"]}` | `{"ns":"hub","ev":"text","id":6,"key":3}` |

- `flow` replaces the one before as a whole; a field it leaves out is off.
  Send it after every `hello`: the hub forgets the list on `hello` and when
  the link closes.
  - `title`: 1-31 bytes, or `null` to take the list off the screen.
  - `keys`: the cards in their order, up to 12 numbers from 1 to 255, each
    once. A card that stays keeps its content, whatever its place; one that
    is not named is forgotten. A new one needs a `card` line.
  - `more` (0-255): so many cards come after these. `add` (`true`): something
    can go in before the first card that comes. `free` (`true`): after the
    cards the quiz goes on with Zufallsfragen.
  - `undo` (1-47 bytes): the title of the card `undo` brings back. `why`
    (1-95 bytes): why nothing can be changed now.
  - `seq` and `note` answer a tap, see below.
- `choices` fills one of the lists to choose from: `of` is `category`,
  `game`, `style` or `break`, `n` (0-32) the entries of the whole list,
  `from` the place of the first one in this line, `labels` 1-31 bytes each.
  `from` 0 starts the list anew, a long list follows in more lines. A list
  holds until the next one or `"title":null`.
- `card`: `kind` is `question`, `game`, `standings`, `break` or `step`; the
  hub shows any other word as `step`. `title` has 1-47 bytes, `line` 0-63.
  `now`, `locked` and `after` are `true` or left out: it runs now, nothing on
  it can be changed, something can go in behind it. `can` lists what goes with
  it out of `up`, `down`, `skip`, `remove`, `redraw`, `category`, `style`; the
  hub leaves out a word it does not know. `category` and `style` are places in
  their list, `styles` the places this question can take.
- `text`: the question (0-203 bytes) and up to 5 answers (0-83 bytes each) of
  a card someone opened. Leave the solution out. Send it again when the card
  gets another question and its `card` line stays the same.
- Send lines that belong together in one go, `flow` first, then `choices`,
  then `card`. The hub draws once they are all in.
- A tap arrives as an event without `id`:
  `{"ns":"hub","ev":"flow","seq":7,"do":"category","key":3,"value":1,"src":"hub","name":"Hub 1"}`,
  `{"ns":"hub","ev":"flow","seq":8,"do":"add","what":"break","value":0,"after":3,"src":"tutor","name":"Hub 2"}`.
  `do` is a word of `can` or `add`, `undo`, `open`; `value` the place in the
  list, from 0; `what` is `question`, `game`, `standings` or `break`; `after`
  the card it goes behind, 0 as the next one, left out: the client finds the
  place. `src` is `hub` or `tutor`, `name` that hub's name.
- Answer every tap but `open` with a `flow` line that carries its `seq`, also
  when nothing changed; `note` (1-95 bytes) says why the client refused it.
  Answer `open` with `text`, or with `flow`, `seq` and `note` when the card
  has left. The hub shows a tap as waiting until then; after 3 s without an
  answer it shows the list as it was.
- The main hub numbers the taps, its Tutor-Hubs' too, and passes the list and
  the answers on to them ([hub.md](hub.md#with-a-console)).

## `core` (any device)

The network key of the device on the cable ([Protocol](protocol.md#security)).
No line carries the key. The Buzzer API has these as `network.*`.

| Command | Reply |
|---|---|
| `{"ns":"core","cmd":"status","id":1}` | `status`, see below |
| `{"ns":"core","cmd":"offer","id":2}` | `{"ns":"core","ev":"offer","id":2,"created":false,"net":"5a3c","s":10}` |
| `{"ns":"core","cmd":"pair","on":true,"id":3}` | `{"ns":"core","ev":"pair","id":3,"phase":"searching"}` |
| `{"ns":"core","cmd":"forget","id":4}` | `{"ns":"core","ev":"forget","id":4}` |

- `status`: first one line without `id` for each device in radio range
  without a key, heard in the last 2 minutes (at most 16):
  `{"ns":"core","ev":"keyless","mac":"…","name":"buzzer-7","board":"buzzerboard-rev1","version":"1.0.0","rssi":-58,"age":4}`,
  then the reply
  `{"ns":"core","ev":"status","id":1,"keyed":true,"net":"5a3c","epoch":12,"otherNet":false,"offering":false,"stats":{"sent":812,"taken":790,"otherNet":0,"check":0,"replay":41,"refused":0},"keyless":1}`.
  `net` is the network id, `null` without a key; `otherNet` is `true` when
  frames of another network came in the last minute; `keyless` counts the
  `keyless` lines before the reply.
- `offer`: sends the key for 10 s to every device without one in radio
  range. A device without a key creates one first (`created` true); it
  answers `other_net` instead when it heard another network in the last
  minute. Use it once, at home, when the buzzers move to 1.0.
- `pair`: `on` true starts pairing a device without a key (needs a key of
  its own, else `no_key`), `false` ends it. While it runs, each change
  comes as a line without `id`:
  `{"ns":"core","ev":"pair","phase":"showing","mac":"…","name":"buzzer-7","dirs":["up","left","left","down"]}`.
  `phase` is `off`, `searching`, `showing` (the person presses the centre
  key and then `dirs` on that device), `done` or `failed`.
- `forget`: deletes the key. The device then takes the next `offer` or a
  pairing.

## `mesh` (any device)

Multi-hop forwarding and the mesh test (docs/mesh-routing.md).

| Command | Reply |
|---|---|
| `{"ns":"mesh","cmd":"test","mode":"tree","s":300,"id":1}` | `{"ns":"mesh","ev":"test","id":1,"mode":"tree","s":300}` |
| `{"ns":"mesh","cmd":"test","mode":"off","id":2}` | `{"ns":"mesh","ev":"test","id":2,"mode":"off","s":0}` |
| `{"ns":"mesh","cmd":"power","mode":"max","id":3}` | `{"ns":"mesh","ev":"power","id":3,"mode":"max"}` |
| `{"ns":"mesh","cmd":"status","id":4}` | `status`, see below |
| `{"ns":"mesh","cmd":"nodes","id":5}` | `{"ns":"mesh","ev":"nodes","id":5,"root":true,"count":10}`, then one `node` event per device |

- `test`: `mode` is `tree` (normal speed), `slow` (slow motion) or `off`;
  `s` 10-3600, default 300. The device that receives it becomes the root for
  the test, every device in reach takes the test over within about a second
  and shows it on its LEDs until `s` runs out or `off` comes. Among hubs only
  the main hub runs it ([hub.md](hub.md#several-hubs)); a tutor hub answers
  `hub_role`.
- `power`: `max` puts the whole mesh on full transmit power (carried in the
  root's beacons), `auto` goes back to adaptive power. Not stored.
- `status`:
  `{"ns":"mesh","ev":"status","id":4,"root":false,"hops":2,"parent":"…","parentRssi":-61,"tx":6,"txMax":19,"powerMax":false,"children":1,"roundOpen":false,"test":"tree","testLeft":212,"sent":812,"relayed":95,"failed":3,"switches":2,"overflow":0,"neighbors":[{"mac":"…","n":4,"hops":1,"rssi":-61,"loss":67,"prr":96,"age":0}]}`.
  `hops` and `parent` are `null` without a route, `loss` is the path loss in
  dB, `prr` the share of the neighbour's beacons received in %.
- `node` (from the root's table):
  `{"ns":"mesh","ev":"node","mac":"…","n":7,"parent":"…","hops":2,"rssi":-61,"tx":6,"children":0,"neighbors":4,"bat":81,"usb":false,"mobile":false,"sent":812,"relayed":0,"failed":3,"switches":2,"lost":false,"age":1}`.
  `lost` is `true` when the device has not reported for 7 s during the test
  (65 s outside it). While the test runs, each new report follows as a
  `node` event.
