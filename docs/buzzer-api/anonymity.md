---
title: Anonymity
description: How players stay anonymous in the levels visible, hidden and secret, and what the API reports in each.
audience: developer
nav_order: 7
---

# Anonymity

Every player plays visibly unless they choose otherwise. A player can choose
to play anonymously while the presenter asks for it, and the session decides
how far that goes: hidden from the screen (level 2) or kept secret from the
computer itself (level 3).

![Anonymity in three levels: what the buzzer, the gateway and the computer pass on for each level](anonymity.svg)

## Three levels

| Level | Who | What a client gets |
|---|---|---|
| 1 visible | every player without a choice (the default) and every player who chose the name | input events with the number |
| 2 hidden | a player who chose anonymous, in the anonymity mode `hidden` (the default) | input events with the number and `"hidden": true` |
| 3 secret | a player who chose anonymous, in the anonymity mode `secret`; every player in an anonymous round | sums, and pseudonyms in buzz, letgo, move and action scenes |

- Level 2 is the regular anonymity of a game. The computer knows who
  pressed what and does not show it. The player can lift it at any time by
  choosing the name, also for the answers given before.
- Level 3 is for secret votes and stays out of the regular game. The
  gateway enforces it before any data reaches the computer, so no program
  on the computer, the bridge included, can learn who pressed what.

## Choosing

- Without a choice a player plays visibly. The buzzers offer no choice
  until the presenter asks.
- [`session.set`](commands.md#sessionset) `{"ask": true}` asks every player
  to choose now: Up plays with the device's name, Down anonymously. It
  opens login, since the buzzers learn it from the login invites. Players
  choose while no round runs; ask between rounds.
- Show what the choice means while asking, for example on a slide that
  explains the level in use and lists who has chosen
  ([`player.joined`](events.md#playerjoined) and
  [`player.changed`](events.md#playerchanged) carry `chosen`). Ask everybody
  to decide actively.
- Ask again whenever players may change their choice; `session.set`
  `{"ask": false}` or `{"login": false}` ends the asking. A new session starts without choices.
- Ask only when the presenter wants it. A regular game does not ask, and
  everybody plays visibly.

Example texts for the slide:

- level 2: "Anonym heißt: dein Name wird nicht gezeigt. Gespeichert wird es
  trotzdem, und du kannst ihn jederzeit freigeben, auch rückwirkend."
- level 3: "Anonym heißt: niemand speichert, wer was gedrückt hat."

## The anonymity mode

The session has one anonymity mode. Set it with
[`session.open`](commands.md#sessionopen) (`"anonymity"`, default `hidden`)
or change it with [`session.set`](commands.md#sessionset) `anonymity`; a
change applies from the next round. [`session.state`](events.md#sessionstate)
always says which mode applies.

| | `hidden` (level 2) | `secret` (level 3) |
|---|---|---|
| Who knows an anonymous player's answers | the bridge and every client, with `"hidden": true` | nobody; the computer gets sums or pseudonyms |
| What a game shows | sums: nothing tied to the player | sums, pseudonyms |
| The player switches to their name | everything of the session, earlier answers and points included | from then on with the name |
| Data kept after the game | whatever the game stores | none tied to the player |

- An anonymous round stays summed in both modes.

## Two ways to be anonymous

- **Anonymous round**: `round.start` with `"anonymous": true` (`choice`,
  `votes`, `scale`, `move`, and [scenes](scenes.md) with choose, adjust or action).
  It holds for every player of that round, always at level 3; in `move` and
  action scenes the lead device keeps its number. In `choice`, `votes` and
  `scale` the buzzer shows in white that an answer is in, not which one; a
  scale shows its value for 2 s after each press, with `confirm` until the
  center key gives it.
- **Anonymous player**: a player who chose Down while the presenter asked.
  It holds for the session until the player chooses again.

## What the API sends at level 2 (`hidden`)

Every input event of an anonymous player carries the player's number and
`"hidden": true`, in every preset.

- [`round.tally`](events.md#roundtally) counts a hidden answer in
  `answered` (and in `anonymous.answered`) while the round is open, and in
  `counts` once it is closed.
- Show nothing of a `hidden` event tied to the player: leave it out of
  names, rankings and points shown.
- Keep the player's answers, so that lifting the hiding can show them.
  When [`player.changed`](events.md#playerchanged) reports `"named": true`,
  show everything of that player, also the earlier rounds of the session.
  Back to `"named": false` hides it again.

## What the API sends at level 3 (`secret`)

| Round | Visible player | Anonymous player or anonymous round |
|---|---|---|
| `choice`, `votes`, `scale` | `input` of type `choice`, `votes` or `value` with the number | no input event; the answer counts in `round.tally`: in `answered` while open, in `counts` once closed |
| `buzz`, `letgo`, `move`, action scenes | input events with the number | input events with a **pseudonym**: a random number 1000-9999, new in every round, with `"anonymous": true` and without orientation, signal or battery |

- Sums of anonymous players need at least 3 anonymous players in the
  session. With fewer, their answers stay on the buzzers (each player still
  sees their own answer and result).
- `winner` and `answering` of `round.set` take the pseudonym; the gateway puts
  the right buzzer on the radio.
- Keep no score for a pseudonym beyond its round: a new round draws new
  pseudonyms.
- `player.joined` shows that a player plays anonymously (`"named": false`),
  so a screen can count them, but no event ties such a player's answer to the
  number.

## Colour marks in `move`

In a `move` round the screen draws one figure per player, so an anonymous
player needs a way to find their own figure. Every player under a
pseudonym gets a colour mark for the round: the ring of their buzzer lights
in it, and their [`input`](events.md#input) events of type `key` carry it:

`{"type": "key", "source": "buzzer", "round": 51234, "player": 4711, "anonymous": true, "key": "up", "mark": ["red", "blue"]}`

- `mark` holds one colour or two of `red`, `green`, `yellow`, `blue`,
  `magenta`, `cyan`. With two, the ring shows them in opposite quarters:
  draw the figure in both.
- The gateway gives each colour alone first, then pairs, unique in the round
  (21 marks), at random and in random order, so a mark says nothing about
  the buzzer. New in every round, like the pseudonym.
- A player who chose anonymous gets a mark in every `move` round, also at
  level 2 (`hidden`); the lead device never does.
- The mark shows on the buzzer, so anybody who looks at it knows the
  player's figure. It is meant for moods and warm-ups, where the room sees
  the picture and nobody's name.
- An action scene with its own `show` draws its layers in place of the
  mark: give the states of the scene layers when the screen draws no
  figures, so anonymous players look like everybody else.

## Why counts come only after closing

If a bar grows the moment a person visibly presses, everybody in the room
knows what that person chose. So while a round is open, anonymous answers
show only in the number of answers, at level 2 and at level 3.

## Limits

- What a player shows on their own buzzer, anybody looking at it can see.
- The gateway keeps each buzzer's current answer in memory during the round,
  to confirm it to the buzzer and to handle changes. At level 3 it sends no
  such assignment over USB and forgets it with the next round.
- The radio frames between buzzer and gateway carry the buzzer's number.
