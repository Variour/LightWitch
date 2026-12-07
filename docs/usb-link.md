# USB link

A LightWitch device speaks NDJSON on its USB serial port (USB-Serial-JTAG on
the ESP32-C5/S3, the UART bridge on the ESP32). One JSON object per line, at
most 512 bytes per line in both directions (2048 to a gateway with `caps`,
see "Scenes and direct mode"). Commands carry `"ns"` and
`"cmd"`, replies and events carry `"ns"` and `"ev"`, and an optional `"id"`
(integer, or a string of 1-16 characters) is echoed in the reply.

Builds with `FEATURE_GAME=1` (esp32dev, esp32s3, esp32c5) have the link; the
esp32c3 build does not.

## Namespaces

| Namespace | Version | Who | Purpose |
|---|---|---|---|
| `link` | 0 | any device | `hello`, `ping`, `bye` |
| `game` | 0 | bridge | game session and rounds (gateway protocol v0) |
| `config` | 0 | any device | WiFi list, charge target, maintenance AP |
| `test` | 0 | any device | factory test |
| `fleet` | 0 | bridge | fleet commands to the mesh, status of every device |

- `link hello` makes the device the bridge until its next restart. Its reply
  lists every namespace: `"spaces":{"link":0,"game":0,"config":0,"fleet":0,"test":0}`.
- Any device can be the bridge. On a Buzzerboard, while the link is open after
  `hello`, a soft white pulse runs from the USB-C end down the column over the
  device's own colours (`config look`), or over blue without them.
- A `config` or `test` line opens the link without `hello`, so a device
  answers on USB without becoming the bridge (factory test, setup).
- `game` and `fleet` need a `hello` first; without it they get the error `no_hello`.
- While the link is open, log lines stay off the port. The link closes after
  10 s without a line; send `link ping` every few seconds to keep it open.
- Lines that are not JSON objects with `ns` (boot messages, log lines before
  the link opens) are not part of the protocol.

## Errors

`{"ns":"link","ev":"error","id":…,"code":"…","refNs":"…","refCmd":"…","field":"…","msg":"…"}`

Codes of the gateway protocol (`bad_json`, `bad_field`, `unknown_ns`,
`unknown_cmd`, `line_too_long`, `version`, `session_active`, `no_session`,
...) plus:

| Code | Meaning |
|---|---|
| `no_hello` | `game` or `fleet` without a `link hello` |
| `unsupported` | `config ap` on a device that runs a fallback AP (every board except the Buzzerboard) |
| `store_failed` | the WiFi list or the charge target could not be saved |
| `busy` | `fleet`: earlier commands are still being repeated; `test`: another test runs |
| `no_usb` | `test charge` without USB power and a charger |
| `session_active` | `fleet` (except `brightness`) while the bridge runs a game session; `test leds/keys/charge` on a participant in a session |

## `game` (bridge): additions

Additions to the gateway protocol v0 (firmware spec "Lage v0" and the
owner's decisions of 2026-11-10). Everything else in `game` is as in the
gateway protocol.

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
- With `hold` `frei` a new orientation does not switch by itself (owner,
  2026-11-28): one white light runs around the ring toward the turn and
  Enter pulses white. Enter takes the new orientation; while the offer shows,
  Enter does nothing else (no release, no anonymous result). `liegend` keeps
  the key mapping in use and offers nothing.
- The device shows the switch once: the direction colours (up green, right
  blue, down red, left yellow) run once around the D-pad and on to their
  keys, then one LED runs through the column in its new reading direction.
  Then the new key mapping applies.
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

- `join`, `device`: the device's orientation. A device sends its status at
  once when it takes a new orientation, so a `device` line follows right away.
- `value`: the orientation the input was read in.

`{"ns":"game","ev":"device","n":7,"mac":"02:00:00:00:00:07","fw":"4a45fc32","proto":2,"bat":81,"chg":false,"rssi":-48,"round":23417,"seq":2,"named":true,"chosen":false,"lage":"quer"}`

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
| `pose` | the orientation the device stands in; left out for none. Differs from `lage` while a new orientation waits for Enter (and for `liegend`) |

### `hold` in `game round`

| `hold` | Devices |
|---|---|
| `frei` (default, may be left out) | offer a new orientation, Enter takes it (see above) |
| `auto` | follow their orientation by themselves after 2 s; `liegend` keeps the mapping |
| `hochkant`, `quer`, `liegend` | in any other orientation the device is locked: keys do nothing and nothing is reported. `quer-links` counts as `quer`. The device takes the orientation by itself. |
| `fest` | the key mapping in use when the round opens stays for the whole round |

- `auto` is new on 2026-11-28: a device with older firmware drops a round
  state that carries it. Flash every device before sending `auto`.
- Not with `idle` (`bad_field`, "omit hold for idle"). Like type, keys and
  scale, `hold` is fixed for a running round (`round_fixed`).
- A locked device, while the round is announced or open: key LEDs, ring
  and column off, the status dot pulses slowly white (provisional). A closed
  round shows its result in any orientation.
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
`QuizRules` (message type 47) after each `QuizState`; devices without it
run the preset.

`{"ns":"game","cmd":"round","round":23424,"type":"choice","phase":"open","keys":{"buzz":"white","enter":"white"},"input":{"mode":"pick","values":{"buzz":1,"enter":2}}}`

- `mode`: `once`, `pick`, `counter` or `log`. `log` goes with type `move`, and only with it.
- `values` (once, pick, log): key name to value 1-254; every key must be in `keys`.
- `up`, `down`, optional `confirm` (counter): key names from `keys`.
- `min`, `max`, `firstDown`, `firstUp` (counter): `min <= firstDown <= firstUp <= max`, 0-254.
- `repeat` (counter): holding `up` or `down` steps on.
- `sendDelayMs`: 0-5000, absent 0.
- `release` (pick, and counter with `"confirm":"enter"`): Enter releases the value given; not with `firstOnly`, and in `pick` Enter takes no value (`bad_field`, "release: pick without a value on enter or counter with confirm enter, not with firstOnly"). Absent false. On the radio bit 2 of the `QuizRules` `flags`.
- The rule takes `firstOnly` from the round. A round keeps its `input` like its `keys`.

### One press gives the answer, Enter releases it

Owner, 2026-11-18 (`gestaltung-buzzer/SYSTEM.md`, "Entscheidungen v7"). The presets of `choice` and of `scale` with `"confirm":"enter"` use `release` unless the round has `firstOnly`.

- `choice`: a direction key gives the answer at once; the other keys then do nothing. Enter releases the answer, then every answer key is free again. A `choice` whose `keys` name `enter` has five answers: Enter is answer 5 and the first press stays.
- `scale` with `"confirm":"enter"`: Up and Down set the value, Enter gives it, Enter again releases it.
- A release goes out as a report with value 255 and a new `valueSeq`. The bridge then holds no value for the device and its `value` line carries `"v":null`: count the device as not answered. The device keeps resending the release until the echo shows no value.

### `anonymous` in `game round`

`{"ns":"game","cmd":"round","round":23425,"type":"choice","phase":"closed","keys":{"up":"white","right":"white","down":"white","left":"white"},"correct":2,"anonymous":true}`

- For `choice` and `scale` (`bad_field`, "only for scale and choice"), a boolean (`bad_field`, "anonymous must be a boolean"); absent false. Fixed for a running round like `firstOnly` (`round_fixed`).
- Devices show the round as usual while it is open. After the resolution they show no result colours: the given key dimmed in its colour, the ring warm white faint, Enter breathes white; pressing Enter shows the result for 3 s.
- On the radio bit 3 of the `QuizState` header `flags`.
- Owner, 2026-11-22: an anonymous question holds for every player, and nothing may tie an answer to a device. The link sends no `value` line for this round, only the sums of every device with `"scope":"round"`, see "Sums" below.
- The bridge keeps each device's value in RAM for the echo until the next round, as in every round. The reports on the radio still carry the device number.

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
| `choice`, `scale` | no `value` line; its values go into the sums with `"scope":"self"`, and only while at least 3 admitted devices play anonymously by their own choice. Below that its values do not leave the bridge. |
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

`choice` and `scale` report the summed devices (every device in an
anonymous round, else the devices that play anonymously by their own
choice) in two lines. `scope` says which group: `round` or `self`.

- `{"ns":"game","ev":"answered","round":23425,"scope":"round","count":9}`
  whenever the number of their answers changes, also while the round is open,
  and once at the start of the round with 0.
- Once the round is closed: one `tally` line per value whose count changed,
  `{"ns":"game","ev":"tally","round":23425,"scope":"round","v":2,"count":4,"answered":9}`.
  `v` is the slot of the key (`choice`, 1-5) or the scale value, `count`
  the devices holding it now, `answered` the summed devices with a value.
  At the close every value of the round's range comes once, also with
  `count` 0; after that only changes.
- Late values and releases do not count.
- After `link hello` the round's `answered` comes again, and its `tally`
  lines too if it is closed.
- Close a round before the next one starts: the next round ends its sums.

### Teacher device (`game` event `teacher`)

Owner, 2026-11-18: one Rev-1 buzzer per session can be the teacher device. It is a remote for the console and gives no answers.

- Set the role on the device with `config role` (below). The device stores it and joins every session on its own when invited, without a buzz press and without an animal name.
- `join` and `device` lines of the teacher end with `"teacher":true`. Admit it like any device and leave it out of every tally.
- Every key press of the teacher arrives as `{"ns":"game","ev":"teacher","n":2,"mac":"aa:bb:cc:dd:ee:ff","key":"right","hold":false}`. `key` is the key name as in `keys`; `hold` is true for a key held for 0.8 s and false for a short press. A held key sends no short press.
- Console mapping in v1: Right short = next, Left short = back, buzz short while a round is open = close it, a direction held in a closed `choice` = mark that answer correct and resolve.
- The device lights only keys that do something, in white: Right and Left while no round is open, the status dot while the buzz key closes the open round, the round's direction keys in a closed `choice` without `correct`. A held key is bright. The column shows one white LED per given answer, the ring is the round's clock.
- On the radio type 48 `QuizTeacher` and bit 5 of the `QuizStatus` flags, see [mesh-compatibility.md](mesh-compatibility.md).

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
  phase: they glow white at 40 %, the first press is the answer (no change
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

- In an open `choice` or `scale` (`bad_phase`, "countdown only in an open
  choice or scale"): `ms` 1000-60000 starts it when the bridge takes the
  command, 0 ends it (`bad_field`, "ms must be 0 or 1000-60000"). The same
  `ms` again changes nothing. The console still closes the round itself.
- On the radio it is `turn` 0 with `turnMs` and `turnLeftMs`.
- Device without an answer (not in a rainbow scale): the column runs down
  evenly in reading direction, white at 40 %. Devices with an answer show
  their answer as before.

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
  centre like the other answer keys (white at 40 %, chosen: pulse toward its
  colour, rose, RGB 255, 40, 150).
  `{"ns":"game","cmd":"round","round":23422,"type":"choice","phase":"open","keys":{"up":"white","right":"white","down":"white","left":"white","enter":"white"}}`
- `scale` with `"confirm":"enter"` (`bad_field`, "only for scale", "confirm
  must be enter"): Up and Down set the value on the device only; Enter logs
  it in: the value goes out at once and then stays, further keys do nothing.
  Enter glows white at 40 % once a value is set; the ring shows the
  confirmed value as in every scale. Without Enter no value goes out. On the
  radio the scale's `keyMask` holds Enter as well.
  `{"ns":"game","cmd":"round","round":23423,"type":"scale","phase":"open","keys":{"up":"white","down":"white"},"min":0,"max":10,"redMax":3,"greenMin":7,"confirm":"enter"}`

### Start value of a scale (`start` in `game round`)

`{"ns":"game","cmd":"round","round":23424,"type":"scale","phase":"open","keys":{"up":"white","down":"white"},"min":0,"max":10,"redMax":3,"greenMin":7,"start":0}`

| `start` | First tap |
|---|---|
| left out | the first tap sets the middle, as before |
| `min`-`max` | Up sets `start` + 1, Down `start` - 1; at `max` Up and at `min` Down set `start` itself |

- Only for a zone scale with keys (`bad_field`, "only for scale with keys
  and zones"), within `min`-`max` (`bad_field`, "start must be min-max").
  Fixed for a running round like the other scale fields (`round_fixed`).
- Before the first tap the column shows `start` steadily in its zone
  colour; the device reports nothing until a tap. Count a device without a
  value as `start`.
- With `"confirm":"enter"`, Enter glows from the open on and logs in the
  value shown, also `start` itself.
- On the radio: bit 7 of the `QuizState` header `flags`; `correct` carries
  the start value.

### Rainbow scale (`display` in `game round`)

`{"ns":"game","cmd":"round","round":23420,"type":"scale","phase":"open","keys":{"up":"white","down":"white"},"min":1,"max":24,"display":"rainbow"}`

| `display` | Scale |
|---|---|
| `zones` (default, may be left out) | as in the gateway protocol: `redMax` and `greenMin`, the column in the zone colour |
| `rainbow` | 24 steps in the rainbow colours below, for estimates: `min` 1 and `max` 24, no `redMax` and `greenMin` |

- Only for `scale` (`bad_field`, "only for scale"; "display must be zones or
  rainbow"). `rainbow` takes `min` 1 and `max` 24 (`bad_field`, "rainbow
  takes min 1 and max 24") and no `redMax` or `greenMin` (`bad_field`,
  "omit redMax and greenMin for rainbow"). Fixed for a running round like
  the other scale fields.
- The value is the step, 1-24; step 1 is where the column starts in reading
  direction (from LED1 in `hochkant`).
- Resolution: `correct` 1-24 in phase `closed`, the right step (`bad_field`,
  "correct must be 1-24, in phase closed").
- On the radio: bit 2 of the `QuizState` header `flags`; `correct` carries
  the right step.
- Device, open: the whole column shows the rainbow at 20 % of the
  brightness, Up and Down white at 40 %. Before the first tap no step is
  chosen; the first tap sets step 13 (Up) or 12 (Down), as in every scale.
  Holding Up or Down steps on after 400 ms, once per 120 ms (in every scale
  round). The chosen step shows like a chosen answer: steady white until
  confirmed, then a pulse between white and its colour, and the ring in its
  colour. `firstOnly` works as in every scale.
- Device, result: the right step pulses between white and its colour. On
  the right step the device celebrates (see the display below), then its
  ring stays green. One step off: the own step in its colour and one soft
  green pulse of the ring. Further off: the own step in orange red (the
  "wrong" colour).

The 24 colours (RGB at full brightness; the device scales them to its
brightness, the console's screen and the slides use them as they are):

| Step | RGB | Hex |
|---|---|---|
| 1 | 255, 0, 0 | `#ff0000` |
| 2 | 255, 52, 0 | `#ff3400` |
| 3 | 255, 103, 0 | `#ff6700` |
| 4 | 255, 155, 0 | `#ff9b00` |
| 5 | 255, 207, 0 | `#ffcf00` |
| 6 | 251, 255, 0 | `#fbff00` |
| 7 | 200, 255, 0 | `#c8ff00` |
| 8 | 148, 255, 0 | `#94ff00` |
| 9 | 96, 255, 0 | `#60ff00` |
| 10 | 44, 255, 0 | `#2cff00` |
| 11 | 0, 255, 7 | `#00ff07` |
| 12 | 0, 255, 59 | `#00ff3b` |
| 13 | 0, 255, 111 | `#00ff6f` |
| 14 | 0, 255, 163 | `#00ffa3` |
| 15 | 0, 255, 214 | `#00ffd6` |
| 16 | 0, 244, 255 | `#00f4ff` |
| 17 | 0, 192, 255 | `#00c0ff` |
| 18 | 0, 140, 255 | `#008cff` |
| 19 | 0, 89, 255 | `#0059ff` |
| 20 | 0, 37, 255 | `#0025ff` |
| 21 | 15, 0, 255 | `#0f00ff` |
| 22 | 67, 0, 255 | `#4300ff` |
| 23 | 118, 0, 255 | `#7600ff` |
| 24 | 170, 0, 255 | `#aa00ff` |

### Tilt as the source of a scale (`via` in `game round`)

`{"ns":"game","cmd":"round","round":23430,"type":"scale","phase":"open","via":"tilt","keys":{},"min":1,"max":24,"display":"rainbow"}`

`{"ns":"game","cmd":"round","round":23431,"type":"scale","phase":"open","via":"tilt","keys":{},"min":0,"max":10,"redMax":3,"greenMin":7}`

| `via` | Value |
|---|---|
| `keys` (default, may be left out) | Up and Down, as in every scale |
| `tilt` | the device's tilt; Up and Down do nothing, on every device |

- Only for `scale` (`bad_field`, "only for scale"; "via must be keys or
  tilt"). With `tilt`, `keys` is the empty object `{}` (`bad_field`,
  "scale with via tilt takes no keys"), without `confirm` (`bad_field`,
  "only for scale with keys") and without `"firstOnly":true` (`bad_field`,
  "not with via tilt"). Zones and rainbow work as in every scale. Fixed for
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
- Display, open: the whole column glows at 20 % in the colour of the own
  value (its rainbow step, or its zone colour), a white LED marks the
  value's place (the rainbow step, or the top of the zone scale's fill), and
  the ring takes the colour once the bridge confirmed the value. Closed: as
  in every scale.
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
| `false` | `false` | firmware before 2026-12-04 without a choice: plays anonymously |

- Anonymous devices reach the console with `"hidden":true`, or as sums or
  under a pseudonym, see "Anonymity mode".
- A choice sends a status at once, so a `device` line follows right away.
- On the radio: `QuizStatus` `flags` bit 4 (name chosen), bit 6 (anonymous
  chosen), bit 7 (plays visibly without a choice). A device without bit 7
  runs firmware before 2026-12-04 and plays anonymously unless bit 4 is set.
- Display while the console asks: Up and Down white at 40 %; the chosen
  key pulses once per second between white and green (Up) or dimmed white
  (Down); the ring glows green (named) or white at 40 % (anonymous). The
  green ring after the admission shows first, for 2 s.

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
  the device's last questions on its column, one LED per question: the
  oldest where the column starts in reading direction (LED1 in `hochkant`),
  the newest on top. Letting go shows the normal display again. With more
  questions than the 24 LEDs of the column it shows the newest 24. In an
  open round, and on the race device that answers, the centre key works as
  before. While the device offers a new orientation, the centre key only
  takes it (hold `frei`), also while it is held on. The teacher device shows
  no review.

| LED | Question |
|---|---|
| green, RGB 0, 255, 0 | right |
| orange red, RGB 128, 40, 0 | wrong |
| faint white, RGB 13, 13, 13 | not answered |
| dark | no question |

The colours are scaled to the device's brightness like every display.

| Round | Counts | Right |
|---|---|---|
| `choice` with `correct` (quiz, true or false) | once `correct` comes | the own answer is `correct`; no answer: not answered |
| `race` | once it has a `winner` or is closed | the winner as rated (`verdict`); a device keeps the last rating it had as the winner; every other device: not answered |
| `scale` with `"display":"rainbow"` and `correct` | once `correct` comes | the own step is at most 2 steps off `correct` (the steps that score points: 3 exact, 2 one off, 1 two off); no step: not answered |
| `choice` without `correct` (poll), zone `scale`, `move`, `letgo`, `idle` | never | |
| any round with `anonymous` | never | |

- Every device keeps its review in RAM from its join on, named and anonymous
  players alike; each join starts it empty. Nothing goes over the radio per
  device.
- On the radio: bit 5 of the `QuizState` header `flags`.

### Display in rounds (Buzzerboard)

Every level is scaled to the device's brightness (at least one LED step).

| Round | Open, no answer | Answer, not yet confirmed | Answer confirmed by the bridge's echo |
|---|---|---|---|
| `choice` | answer keys white at 40 %; the ring is the clock: white, all four corners, or ceil(4 · left / ms) corners clockwise from the upper right while a `countdown` runs | the given key yellow, pulsing; the others off; Enter white at 25 % | the given key steady yellow at 90 %; the clock on the ring in yellow; Enter white at 25 % while it can release |
| `scale` | Up and Down white at 40 % | Up and Down stay; the column shows the value in its zone colour, pulsing | Up and Down stay; the column shows the value; the ring glows steadily in the zone colour |
| `race` | the ring white at 40 % from the announced start, dark before it | the ring steady white | the ring steady blue |

- With `firstOnly` the other answer keys (Up and Down in `scale`) go dark
  once the device has sent its answer.
- `choice` after closing: the given key yellow at 20 %, the ring warm white
  (RGB 255, 170, 90) for 2 s, then off. With `correct`: the right key steady
  green at 60 %; the own key pulses green (right, with the celebration) or
  orange red (wrong, one wave around the ring); without an answer the ring
  shows violet (RGB 120, 0, 255). The countdown no longer runs on the
  column in `choice`.
- The chosen key and the ring stay after the round closes, until the result:
  `winner` in `race` (the winner's ring and column
  green, or the column "wrong" with `verdict` `wrong`).
- "Wrong" (a wrong answer, a race winner rated wrong) is no punishment: the
  column shows orange red, RGB 128, 40, 0 (`#802800`), half as bright as the
  green of a right answer (RGB 0, 255, 0), both scaled to the brightness.
- Celebration: a device that answered right (`choice` with `correct`) and
  the race winner celebrate for 2 s: a bright head runs up the column twice
  (once per second, in reading direction) and leaves it green, the ring
  pulses softly between green and white. Then the result shows.
- Race start: no countdown. With `openInMs` the device stays dark until the
  announced start, then the ring lights. Use `openInMs` of at least 200 ms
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

- The bridge passes a press on once its line has room in the bridge's queue
  (64 presses); the device repeats the others. Key lines come before
  `device` and `value` lines.
- The game logic (positions, winner) stays in the console.
- Device display (provisional): the keys of the round glow dimmed in the
  round's key colour while open, buzz on the ring; a press pulses its key
  (buzz: the ring) until acknowledged.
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

- Display: before the start the ring glows white at 40 %; held, steady
  white. After the start a held buzzer pulses white once per second (still
  in); let go, the ring glows blue and the column blue at 20 % (secured). A
  device that does not hold at the start stays dark. A device that restarts
  in the round shows `"v":2` again from the bridge's echo.
- While the round is announced or open, holding buzz and the centre key
  does not leave the session; the 3 s of the leave combination count from
  the close on.
- On the radio: `roundType` 5.

## Scenes and direct mode (`caps`)

Buzzer API level 2 (scenes) and level 3 (direct mode). A gateway lists them
in its reply to `link hello` as `caps`; the bridge reports them as
`gateway.features` (docs/buzzer-api/). A gateway that sends no `caps` has
none of the lines in this section. Gateway and buzzers need the same
firmware for them.

`{"ns":"link","ev":"hello","id":1,"link":0,"spaces":{"link":0,"game":0},"fw":"b51d0001","mac":"02:5a:00:00:00:00","proto":2,"uptimeMs":5120,"caps":["direct","scene","beat"]}`

| Cap | Lines |
|---|---|
| `scene` | `show` in `game round`, `game scene`, `game effect` |
| `direct` | `game direct`, `game leds`, the events `raw` and `sensor` |
| `beat` | `game beat`, `game hold`, the event `timing`; `game effect` reaches devices in direct mode; up to 60 devices in direct mode |

A gateway with `caps` takes lines of up to 2048 bytes, so a `game round`
with `show` fits; its lines to the computer stay below 320 bytes. A longer
line gets `line_too_long`, "line longer than 2048 bytes".

The radio frames behind these lines (message types 54-59 and 61) are in
docs/game-building-blocks.md, "Scenes and direct mode: frames 54-59" and
"Beat and hold: frame 61".

### Layers

`show` in `game round` and in `game scene` is made of layers, 0-4 per list,
drawn bottom to top over a dark device (`[]` keeps every LED dark):

`{"zone":"ring","pattern":"fill","color":"#ffaa00"}`

| Field | Values |
|---|---|
| `zone` | `all`, `column`, `ring`, `dot`, `keys`. `keys`: the LEDs of the round's keys among `up`, `right`, `down`, `left`, `enter`; all five in `game scene`. `all`: column, ring, dot and those keys |
| `pattern` | `off` (dark, without `color`), `fill`, `pulse` (between 20 % and full, once per second), `blink` (once per second; its dark half leaves the layers below), `bar` (column only, with `level`), `run` (column only: a head runs up in reading direction once per second), `timer` (column, or ring corners clockwise from the upper right: the share left of `game countdown`, of the device's own answer time in state `turn`; full without one) |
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
| `right`, `wrong` | `race`: the device is the `winner`, by `verdict`. A closed `choice` with `correct`, not anonymous: whether the key of the own answer is the key of `correct` (answer slots up 1, right 2, down 3, left 4, enter 5) |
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
| `targets` | required: `null` (every admitted device but the teacher device, also devices admitted later) or a list of 1-60 numbers 1-999 |
| `show` | required: 0-4 layers without `$choice`, `$key` and `$value`, or `null` (back to rest) |

- Each device shows the newest `game scene` that names it, until the next
  `game round` with a type other than `idle`. A `null` target list replaces
  every earlier look. A teacher device shows a look only when `targets`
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

### `game direct` (cap `direct`)

`{"ns":"game","cmd":"direct","id":8,"n":3,"on":true}` →
`{"ns":"game","ev":"direct","id":8,"n":3,"on":true,"layout":{"column":24,"ring":4,"dot":1,"keys":["up","right","down","left","enter"]}}`

| Field | Values |
|---|---|
| `n` | required: an admitted device 1-999 |
| `on` | required: boolean |

- `"on":true`: the device leaves its round and any look, shows only what
  `game leds` sends (dark until the first), and reports its key edges as
  `raw` and every orientation it takes as `sensor`. The value it held in the
  round goes out as `value` `null`; its reports count again only after
  `"on":false`, as a new answer. The same `on` again changes nothing.
- Only a device that plays visibly, or the teacher device: one that plays
  anonymously, or has sent no status yet, gets `anonymous`, "n plays
  anonymously and takes no part in direct mode".
- At most 60 devices at once with cap `beat`, else 10 (`busy`, "at most 60
  devices in direct mode at once").
- `"on":false`: back to the running round or the look. The end of the
  session, a release and a gateway restart end direct mode too (a device
  leaves it 5 s after the gateway last named it); the bridge sends it again
  after `link hello`.
- `layout`: the zones of the device, `keys` in the order of `game leds`.

### `game leds` (cap `direct`)

The whole picture of a device in direct mode.

`{"ns":"game","cmd":"leds","n":3,"fill":"#000000","column":["#ff0000","#00ff00"],"ring":"#ffffff","dot":"#ff2896","keys":{"enter":"#ffaa00"}}`

| Field | Values |
|---|---|
| `n` | required: a device in direct mode (`bad_phase`, "n is not in direct mode") |
| `fill` | `#rrggbb` for every LED |
| `column` | `#rrggbb`, or a list of 1-24 from LED1 at the bottom |
| `ring` | `#rrggbb`, or a list of 1-4: lower left, upper left, upper right, lower right |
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

- The column fills from LED1 over each period in `color`, over the picture
  of `game leds`. At each full moment the ring is white for 90 ms; after
  each rated press it shows the rating for 220 ms (perfect green, good
  yellow, miss and double the orange red of a wrong answer).
- Without `restart` a running beat keeps the period of the column filling
  now and takes the new one from the next full moment; a beat that does not
  run starts now. Its first full moment comes one period after the start.
- Each line counts once on the device, also when the gateway repeats it.
  The gateway sends it at once, twice more 40 ms apart, and with every
  beat and hold after every `QuizState`.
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

## Device states (Buzzerboard, outside a game session)

| State | When | Behaviour |
|---|---|---|
| `active` | normal operation | keys, LEDs and mesh as usual; no fallback AP on the Buzzerboard |
| `charging` | USB power and no host data link (no link traffic, the USB-Serial-JTAG sees no host) | keys do nothing except Up and Down (brightness), no AP, no WiFi except for an update, charging display at low brightness, radio only for fleet frames |
| `standby` | on battery, 8 h without key, session, USB or host link | LEDs and LED rail off, radio listens 500 ms of every second, fleet frames only |

- From `standby` a key, a session invite, USB power or a host link brings the device back.
- Up and Down step the brightness in every state outside a session, on the
  press: active, `charging` and `standby`. Down at the lowest step switches
  the LEDs off, Up switches them on again. Except in `charging` the column
  then shows the battery level for 3 s at the new brightness, as with R2. A
  press that wakes the device (from `standby` or sleep) only wakes it, and
  while a session invite shows Up and Down do nothing. On a participant in a
  session Up and Down stay answer keys.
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
| `{"ns":"config","cmd":"get","id":4}` | `{"ns":"config","ev":"config","id":4,"wifiCount":1,"token":true,"target":"store","look":true,"name":"buzzer-12-koi","number":12,"fw":"4a45fc32","role":"player"}` |
| `{"ns":"config","cmd":"token","id":5,"token":"github_pat_…"}` | `{"ns":"config","ev":"token","id":5,"ok":true,"token":true}` |
| `{"ns":"config","cmd":"look","id":6,"leds":["#ffffff","#ff0800",…,"#ff0800"]}` | `{"ns":"config","ev":"look","id":6,"ok":true,"leds":24}` |
| `{"ns":"config","cmd":"name","id":7,"name":"buzzer-12-koi"}` | `{"ns":"config","ev":"name","id":7,"ok":true,"name":"buzzer-12-koi"}` |
| `{"ns":"config","cmd":"role","id":8,"role":"teacher"}` | `{"ns":"config","ev":"role","id":8,"ok":true,"role":"teacher"}` |

- `wifi` replaces the whole list: 0-5 networks, `ssid` 1-32 bytes, `pass` `""`
  (open network) or 8-63 bytes. Passwords are never echoed or logged. Five
  long entries do not fit one 512-byte line. The list takes effect at the
  next connection (an update, a restart).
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
  radio channel. Buzzerboard only; it has no fallback AP. Holding L1 + R1 for
  3 s in active state opens it for 10 minutes as well. While it is open the
  status LED pulses blue slowly.
- `look`: the device's own colours on the score column, 24 `"#rrggbb"`
  from LED1 to the USB-C end, or `[]` to remove them. Stored in NVS. Active
  and idle, the column breathes these colours at the display brightness
  instead of the idle pattern, in turn with the battery level.
- `name`: the device name, the same setting as the name in the web UI: the
  mDNS host (`<name>.local`), the maintenance AP's SSID and the MQTT client.
  1-31 of `a-z`, `0-9` and `-`, not starting or ending with `-`. Stored in
  the config file, it applies from the next restart. Without one a device is
  `light-` and the last 6 hex digits of its MAC.
- `role`: `player` or `teacher` (the teacher device, see "Teacher device" above). Stored in NVS, default `player`. Outside a session it applies at once, in a session from the next one; `store_failed` if NVS does not take it.
- `get`: `name` is the device name; `look` says whether own colours are set; `number` is `null` without a device number; `fw` is the firmware
  build (first 4 bytes of the app image's SHA-256, as in `link hello`); `role` is `player` or `teacher`.

## `fleet` (bridge)

| Command | Mesh frame |
|---|---|
| `{"ns":"fleet","cmd":"update","id":5,"source":"release"}` | every device installs the latest release |
| `{"ns":"fleet","cmd":"update","id":5,"source":"pr","pr":481}` | every device installs the build of PR 481 |
| `{"ns":"fleet","cmd":"charge","id":6,"target":"event"}` | every device sets its charge target |
| `{"ns":"fleet","cmd":"off","id":7}` | every device on battery enters ship mode; devices on USB ignore it |
| `{"ns":"fleet","cmd":"ap","id":8,"mac":"02:00:00:00:00:11"}` | that device opens its maintenance AP for 10 minutes |
| `{"ns":"fleet","cmd":"brightness","id":9,"level":8}` | every device sets its LED brightness |

Each is answered with `{"ns":"fleet","ev":"sent","id":…}` once queued. The
bridge sends every command three times, 300-700 ms apart, with one nonce;
devices act once per nonce. Only Buzzerboards act on fleet commands, and
in a game session only on `brightness`.

- `update`: a device needs a WiFi network and, on battery, VBAT of at least
  3.5 V. It connects WiFi for the update (also from charging mode), shows the
  update on its LEDs, installs and restarts. A device that runs the requested
  build already stays as it is. The fleet command does not need the device's
  "PR installs" setting. A Buzzerboard bridge updates itself too, after its
  three repeats are out; the console reconnects after the bridge's restart.
- `charge`: a Buzzerboard bridge sets its own charge target too.
- `off`, `ap`: not applied to the bridge itself (it runs on USB). A device
  in charging mode ignores `ap`.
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

### `status` event

One line per device that sent a FleetStatus frame, the latest value per
device (like `game value`): after every new frame, and all of them again
after `link hello`. A Buzzerboard bridge lists itself too (`rssi` 0).

`{"ns":"fleet","ev":"status","mac":"02:00:00:00:00:11","n":12,"state":"charging","bat":64,"vbat":3912,"chg":"charging","target":"store","usb":true,"wifi":true,"fw":"4a45fc32","upd":"idle","pct":0,"updErr":"","err":0,"rssi":-48,"age":2}`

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
| `wifi` | at least one WiFi network configured |
| `fw` | firmware build, 8 hex digits |
| `upd` | last fleet update: `idle`, `checking`, `downloading`, `installing` (written, restarting), `failed` |
| `pct` | update progress 0-100 |
| `updErr` | why the last fleet update failed: `""`, `no_wifi`, `wifi_failed`, `low_battery`, `failed` |
| `err` | error bits, see below |
| `rssi` | of the last frame at the bridge |
| `age` | seconds since that frame |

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

- `info`:
  `{"ns":"test","ev":"info","id":1,"mac":"…","fw":"4a45fc32","n":12,"charger":{"found":true,"rev":1,"fault":0},"vbat":3912,"vbus":5012,"ibus":420,"ibat":380,"ts":58.9,"tsC":25.1,"tdie":31.5,"chg":"charging","imu":{"id":106,"g":[0.012,-0.020,1.003]}}`.
  Voltages in mV, currents in mA (`ibat` positive while charging), `ts` in %
  of the TS bias and `tsC` in °C (USB only, else `null`), `tdie` in °C,
  `charger.fault` the charger's FAULT_Status_0 register, `imu.id` the
  WHO_AM_I value (106 = 0x6A), `imu.g` one accelerometer reading in g.
  Without a charger reading the measurements are `null`; without an IMU `imu` is `null`.
- `leds`: all 34 LEDs white, red, green, blue at the display brightness, at least 8 (0.6 s each),
  then one white LED runs along the chain (60 ms per LED).
- `keys`: each key lights an LED while the test runs: BUZZ the ring, the
  D-pad keys their own LED, L1, L2, R1, R2 and POWER every other column LED
  from the USB-C end. Keys do nothing else meanwhile.
- `charge`: charges at the `event` target for 10 s with the LEDs dark and
  returns the mean IBUS, IBAT and VBUS of the charger ADC samples; `ok`
  is `false` without samples.
- The link closing ends a running test.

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
  and shows it on its LEDs until `s` runs out or `off` comes.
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
