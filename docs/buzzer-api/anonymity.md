---
title: Anonymity
nav_order: 7
---

# Anonymity

Players can answer without anybody storing or evaluating who pressed what.
The gateway enforces this before any data reaches the computer, so no
program on the computer, the bridge included, can learn it.

## Two ways to be anonymous

- **Anonymous round**: `round.start` with `"anonymous": true` (`choice` and
  `scale`). It holds for every player of that round.
- **Anonymous player**: after joining, a player chooses with Up (name) or
  Down (anonymous). Without a choice a player plays anonymously. The player
  can change it while login is open; then it holds for the session.

## What the API sends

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
