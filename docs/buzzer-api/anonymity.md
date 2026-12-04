---
title: Anonymity
nav_order: 7
---

# Anonymity

Players can answer without anybody storing or evaluating who pressed what.
In the mode `strict` the gateway enforces this before any data reaches the
computer, so no program on the computer, the bridge included, can learn it.
In the mode `hidden` the computer knows who pressed what and only does not
show it, and a player can lift that later, also for earlier answers.

## Two modes

The session has one anonymity mode. Set it with
[`session.open`](commands.md#sessionopen) (`"anonymity"`, default `strict`)
or change it with [`session.anonymity`](commands.md#sessionanonymity); a
change applies from the next round. [`session.state`](events.md#sessionstate)
always says which mode applies.

| | `strict` | `hidden` |
|---|---|---|
| Who knows an anonymous player's answers | nobody; the computer gets sums or pseudonyms | the bridge and every client, with `"hidden": true` |
| What a game shows | sums, pseudonyms | the same: nothing tied to the player |
| The player switches to their name | from then on with the name | everything of the session, earlier answers and points included |
| Data kept after the game | none tied to the player | whatever the game stores |

- Tell the players which mode applies before they choose, in words, for
  example on the login screen: `strict` "Anonym heißt: niemand speichert,
  wer was gedrückt hat." `hidden` "Anonym heißt: dein Name wird nicht
  gezeigt. Gespeichert wird es trotzdem, und du kannst ihn jederzeit
  freigeben, auch rückwirkend."
- A player switches with Up and Down whenever login is open and no round
  runs ([`session.open`](commands.md#sessionopen) opens it again).
- An anonymous round stays summed in both modes.
- A gateway that does not report a mode (firmware before this API) sends
  anonymous players' answers with their number: the bridge reports
  `hidden` for it.

## Two ways to be anonymous

- **Anonymous round**: `round.start` with `"anonymous": true` (`choice` and
  `scale`). It holds for every player of that round.
- **Anonymous player**: after joining, a player chooses with Up (name) or
  Down (anonymous). Without a choice a player plays anonymously. The player
  can change it while login is open; then it holds for the session.

## What the API sends in the mode `strict`

| Round | Named player | Anonymous player or anonymous round |
|---|---|---|
| `choice`, `scale` | `input.choice` / `input.value` with the number | no input event; the answer counts in `round.tally`: in `answered` while open, in `counts` once closed |
| `buzz`, `letgo`, `move` | input events with the number | input events with a **pseudonym**: a random number 1000-9999, new in every round, with `"anonymous": true` and without orientation, signal or battery |

- Sums of anonymous players need at least 3 anonymous players in the
  session. With fewer, their answers stay on the buzzers (each player still
  sees their own answer and result).
- `round.winner` and `round.answering` take the pseudonym; the gateway puts
  the right buzzer on the radio.
- Keep no score for a pseudonym beyond its round: a new round draws new
  pseudonyms.
- `player.joined` shows that a player plays anonymously (`"named": false`),
  so a screen can count them, but no event ties such a player's answer to the
  number.

## What the API sends in the mode `hidden`

Every input event of an anonymous player carries the player's number and
`"hidden": true`, in every preset. An anonymous round sends sums as in
`strict`.

- Show nothing of a `hidden` event tied to the player: count it, put it in
  the bars, leave it out of names, rankings and points shown.
- Keep the player's answers, so that a switch to the name can show them.
  When [`player.changed`](events.md#playerchanged) reports `"named": true`,
  show everything of that player, also the earlier rounds of the session.
  Back to `"named": false` hides it again.

## Why counts come only after closing

If a bar grows the moment a person visibly presses, everybody in the room
knows what that person chose. So while a round is open, anonymous answers
show only in the number of answers.

## Limits

- What a player shows on their own buzzer, anybody looking at it can see.
- The gateway keeps each buzzer's current answer in memory during the round,
  to confirm it to the buzzer and to handle changes. It sends no such
  assignment over USB and forgets it with the next round.
- The radio frames between buzzer and gateway carry the buzzer's number.
