---
title: Rounds
description: The round presets choice, votes, scale, buzz, raise, letgo, move, pick, pause and custom with their options.
audience: developer
nav_order: 6
---

# Rounds

`round.start` takes a preset and its options. The buzzers handle input and
display on their own: a press shows at once, the gateway confirms it, and
the bridge reports it.

## `choice`: multiple choice, polls, moods

`{"preset": "choice", "answers": 4}`

| Option | Values | Default |
|---|---|---|
| `answers` | 2-5, or a list of keys such as `["up","down"]` | 4 |
| `anonymous` | boolean | false |
| `firstOnly` | boolean: the first answer stays | false |

- A count takes the keys in answer order: 2 → up, down (yes / no);
  3 → up, right, down; 4 → up, right, down, left; 5 → plus center.
- One press gives the answer at once. The center key takes it back, then
  every answer key is free again (not with `firstOnly`, and not when center
  is an answer).
- The keys light in the direction colours; the given one bright, the others
  off. Right and wrong show on the ring and column after
  [`round.set`](commands.md#roundset) with `reveal`. Send `reveal` again to
  correct the running round, [`round.correct`](commands.md#roundcorrect) an
  earlier one.
- Events: [`input`](events.md#input) of type `choice` and `release`,
  `round.tally`.

## `votes`: spread votes over the answers

`{"preset": "votes", "answers": 4, "votes": 3}`

"Stimmen verteilen" (owner, 2026-12-19): every player has several votes and
puts them on the answers, several on the same answer too.

| Option | Values | Default |
|---|---|---|
| `answers` | 2-4, or a list of directions such as `["up","down","left"]` | 4 |
| `votes` | 2-6: the votes per player | 3 |
| `anonymous` | boolean | false |

- A count takes the keys in answer order: 2 → up, down; 3 → up, right,
  down; 4 → up, right, down, left. The center key is no answer here, and
  there is no `firstOnly` and no right answer.
- Each press of an answer key adds a vote at once. With every vote given a
  press changes nothing. Holding the center key for 1 s takes back every
  vote. What lights when the round closes counts; votes not given lapse.
- The column shows the own votes in the answer colours, ordered up, right,
  down, left, and the free votes faint white; the keys glow while votes are
  free. The buzzers never show the group's votes.
- Events: [`input`](events.md#input) of type `votes` and `release`,
  `round.tally` with the votes per answer.
- Needs the gateway feature `votes` (every gateway of release 1.0).

## `scale`: rate, estimate, agree

`{"preset": "scale", "min": 1, "max": 10}`

| Option | Values | Default |
|---|---|---|
| `min`, `max` | 0-99, at most 41 values | 1, 10 |
| `colors` | zones of colour on the column, see below | lilac for 0, the rest red to blue |
| `show` | `fill`: every value up to the own one lights; `mark`: only the own one | `fill` from `min` 0, else `mark` |
| `gaps` | boolean: the first LED of each group stays dark, to count values when filling | false |
| `display` | `zones` or `rainbow` (21 steps, min 1, max 21) | `zones` |
| `via` | `keys` (Up and Down) or `tilt` (the buzzer's tilt) | `keys` |
| `start` | the value the column shows before the first tap (`min`-`max`, zones and keys only) | the middle |
| `confirm` | boolean: Up and Down set, center gives the value, center again takes it back | false |
| `anonymous`, `firstOnly` | boolean | false |

- The column shows the whole scale very dark, each value in its colour,
  and the own value at full brightness. A scale from 0 gives the 0 its own
  LED; it lights while 0 is the value. Up to 21 values each value lights a
  group of LEDs; with more (up to 41) the LED nearest to the value lights
  and its neighbour on the value's side at half brightness.
- `colors` lists zones `{"from": 0, "to": 10, "color": "green"}`, each
  within `min`-`max`, without overlaps. `color` is a colour (a palette name
  of [Scenes](scenes.md#display-sceneshow), `answer.<key>` or `#rrggbb`) or a list of
  colours spread evenly from `from` to `to`. One zone over the whole range
  gives a gradient, one zone per value a colour per value. A value outside
  every zone keeps its default colour. The buzzers raise every colour to
  full strength; dark and bright come from the column's levels.
  Example: red to green over 0-10:
  `{"preset": "scale", "min": 0, "max": 10, "colors": [{"from": 0, "to": 10, "color": ["red", "green"]}]}`.
- `display` `rainbow` takes `show` and `gaps`, no `colors`.
- Events: `input` of type `value` and `release`, `round.tally`.
- With `start`, a player who never taps reports nothing: count them as
  `start` if the game wants that.
- The round data's `scale.start` shows the start value in force (null:
  the first tap sets the middle).

## `buzz`: who is first

`{"preset": "buzz"}` or, with answers for the player who answers,
`{"preset": "buzz", "answers": 4}`

- Everybody presses the big button; an `input` of type `buzz` comes per
  player with `rank` and `ms`.
- Pick who answers with `round.set` `answering` (optionally with
  `seconds`), then rate with `winner` and `verdict`. With `answers`, the
  answering player answers on the cross: type `answer`.
- Rate any player again with `winner` and `verdict`, null takes the rating
  back; in an earlier round with
  [`round.correct`](commands.md#roundcorrect).

## `raise`: raising hands (Melden)

`{"preset": "raise"}`, for a normal lesson: a player raises the hand with
the big button and waits to be called on.

- A raised hand comes as an `input` of type `raise` with `rank`: the
  order of the line, the lowest rank is next. Holding the center key for
  1 s puts the hand down: an `input` of type `release`. Raised again, the
  hand goes to the end of the line with a new `rank`.
- Call a player on with `round.set` `answering`: the player's hand goes
  down (`release`), the buzzer shows green, and the player raises no hand
  until `answering` names another player or null. The others keep their
  places and may raise their hands meanwhile.
- The buzzers show a raised hand as a white ring until the gateway
  confirms it, then yellow; the next in line also lights the column
  yellow. Everybody else sees a dim yellow ring: hands may go up.
- A new `raise` round takes every hand down. The round has no time and no
  options; it stays open until the next round.

## `letgo`: who holds out longest

`{"preset": "letgo", "announce": true}`, then `round.set` with `open` true
(optionally with `startInMs` for a shared start after the open; or
`startInMs` on `round.start` instead of `announce`).

- Players hold the big button before the start. Letting go after the start
  reports an `input` of type `hold` with `state: "released"` and the
  moment `ms`. Letting go before the start is `out`. A player still
  holding when the round closes stays `holding`.
- The game decides who wins.

## `move`: steering and racing games

`{"preset": "move"}`

| Option | Values | Default |
|---|---|---|
| `anonymous` | boolean: every player but the lead device under a pseudonym | false |

- Every press of a direction key is one `input` of type `key`, in order
  per player, with no auto-repeat. The game logic (positions, collisions,
  winner) stays in your program.
- Every player under a pseudonym (an anonymous round, or a player who chose
  anonymous) gets a colour mark: their buzzer's ring lights in it for the
  whole round, and their `key` inputs carry it as `mark`, one colour
  or two. Draw the player's figure in the same colours, so everyone finds
  their own. See [anonymity.md](anonymity.md#colour-marks-in-move).

## `pick`: everyone picks an avatar

`{"preset": "pick", "count": 24, "cols": 6}`

For events with neutral buzzers that all look alike: every player picks an
avatar, a figure of your game, before the game starts.

| Option | Values | Default |
|---|---|---|
| `count` | 1-100: the avatars 1 to `count` | required |
| `cols` | 1-20: the columns of the grid you draw them on, row by row | required |

- Draw the avatars 1 to `count` on a grid of `cols` columns, avatar 1 top
  left. Each player has a frame on it: it starts on the player's own
  avatar, else on the first one that nobody has and no other frame stands
  on. The directions move the frame one place and stop at the edge, the
  centre key takes the avatar under it unless another player has it (the
  first one wins). The centre key on another free avatar swaps the
  player's avatar.
- Every move and every take is one [`input`](events.md#input) of type
  `pick`: `at` is the avatar under the frame, `avatar` the player's own,
  `mark` the frame's colours. Draw each frame in its `mark` colours: every
  buzzer's ring shows its mark for the whole round.
- The avatar belongs to the player for the session, also when the number
  changes, and ends with `player.release` or the session. Players carry it
  as `avatar` (`player.joined`, `player.changed`, `state.get`). Set or take
  it away yourself with [`player.set`](commands.md#playerset).
- What an avatar is (name, picture, figure) is up to your game. The buzzers
  can show its colours: with [`show`](commands.md#show) `looks` the
  column shows the look of the avatar under the frame during the round, and
  between rounds a buzzer whose player has an avatar lets its column breathe
  softly in that look.

## `pause`

`{"preset": "pause"}`: no round; the buzzers rest; this ends the running
round.
With `"ended": true` they show that a block of the game ended.

## `custom`: your own input rule

For game ideas the presets do not cover, give the type, the keys and an
input rule. The buzzer runs the rule by itself, so input stays fast with
hundreds of players.

```json
{"preset": "custom", "type": "choice", "keys": ["buzz", "center"],
 "input": {"mode": "pick", "values": {"buzz": 1, "center": 2}}}
```

| Field | Meaning |
|---|---|
| `type` | `choice`, `scale`, `buzz`, `letgo`, `move`: decides which inputs come (types `choice`, `value`, `buzz`, `hold`, `key`) |
| `keys` | the keys that take part: `buzz`, `up`, `right`, `down`, `left`, `center` |
| `input.mode` | `once` (the first key with a value gives it), `pick` (any key with a value, may change), `counter` (Up/Down count), `log` (every press, with type `move` only) |
| `input.values` | key to value 1-254 (`once`, `pick`, `log`) |
| `input.up`, `input.down`, `input.confirm` | keys of a `counter` |
| `input.min`, `input.max`, `input.firstDown`, `input.firstUp` | counter range and first values, 0-254 |
| `input.repeat` | holding Up or Down steps on (counter) |
| `input.release` | the center key takes the value back (`pick`, or `counter` with confirm center) |
| `input.sendDelayMs` | 0-5000: send after this pause (counter: after the last tap) |

The rule's details are in [game-building-blocks.md](../game-building-blocks.md).

## Orientation (`hold`, `allow`)

Buzzers can be held upright, sideways or lie flat; the directions always
count as the player sees them. A buzzer turns its key mapping only when the
game asks for it. `hold` sets the request of a round, also of a `pause`
between rounds:

| `hold` | Meaning |
|---|---|
| `free` (default) | the key mapping in use stays |
| `choose` | the buzzer offers the orientation it stands in; the center key takes it. Use it once at the start, e.g. with a `pause` after the login |
| `auto` | the buzzer takes a new orientation by itself after 1 s |
| `upright`, `sideways`, `flat` | every buzzer takes this mapping at once, e.g. "lay the buzzers down" (`flat`) or "take them in your hand" (`upright`). A buzzer that does not stand in it takes no input until it does and shows on its ring which way to turn |
| `fixed` | the mapping in use when the round opens stays (not with `pause`) |

`allow` lists the orientations that count: `upright`, `sideways`,
`sideways-left`, `flat`, each once. With `choose` and `auto` only these are
taken; with `upright`, `sideways` and `flat` these meet the request, and the
list holds the hold's orientation (for `sideways`: `sideways` or
`sideways-left`). Without `allow` all count; `sideways` is then met by
`sideways` and `sideways-left`.

Each player's `meets` (in `player.joined` and `player.changed`) says who
meets the request: true or false while a round or pause asks with `choose`,
`upright`, `sideways` or `flat`, else null. With `choose` a player meets it
once the buzzer took the orientation it stands in (`mapping` equals
`orientation`, or it lies flat).

## What the buzzers show

The look follows the house style of the firmware and is the same for every
game: a ring for the clock and status, the column for values and results,
the keys in their direction colours. A dark key pressed glows faintly white
for 0.35 s (the buzz key on a dark ring lights the ring): the buzzer is on,
the key does nothing right now, and the press counts for nothing. A game
picks presets and options, not LED patterns. For key bindings and display
rules of your own, see
[Scenes](scenes.md).
