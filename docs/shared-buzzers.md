---
title: Shared buzzers
description: Several people take turns at one buzzer, for a group with more people than buzzers.
audience: user
---

# Shared buzzers

With more people than buzzers, several of them share one (Buzzer teilen,
owner, 2026-12-21). It is an option for the exception and off in every new
session: one buzzer per person stays the rule.

## Switch it on

At the hub: the tile „Buzzer teilen“ in the session sheet. From a program:
[`session.set`](buzzer-api/commands.md#shared-buzzers) `shared`, or
[`game share`](usb-link.md#shared-buzzers-game-share).

| Setting | What it does |
|---|---|
| Aus (`off`) | every buzzer is one player |
| Zahl am Buzzer einstellen (`ask`) | the people set at their buzzer how many they are, 1-4: Hoch adds one, Runter takes one away, the ring shows the parts. The next round ends the question and turns the setting to An |
| An (`on`) | the numbers stand; choose the question again to change them |

A buzzer keeps its number of people while the option is on, also through a
restart. It forgets it 10 s after the option went off.

## Answer and pass on

In a question, a Stimmen verteilen and a Skala (`choice`, `votes`, `scale`
without tilt) each person answers in turn:

| Key | What it does |
|---|---|
| directions | the answer, the votes or the value of the person whose turn it is |
| Großer Knopf | the next person: done with the value, or not here right now |
| Mitte held 1 s | takes back the last answer; that person is on again |

An answer shows for 1.2 s, then the next person is on. With Stimmen
verteilen that is after the last vote, with a Skala after Mitte (where the
round confirms with it) or 5 s after the last step. A second press on a
complete answer counts for nobody.

Every other round takes the buzzer as one player: Schnellrunde, Melden,
letting go, moving, tilting, picking a figure, and every game in direct mode.

## The ring

The ring shows whose turn it is by its place and its colour. The part of
the person who is on pulses, a given answer glows, a person still to come
glows faintly.

| People | Parts, from the top clockwise |
|---|---|
| 2 | person 1 the right side, person 2 the left side |
| 3 and 4 | a quarter each, person 1 from the top to the right |

| Person | Colour on the ring | On a screen |
|---|---|---|
| 1 | cyan | `#2fc6e0` |
| 2 | magenta | `#f062b8` |
| 3 | white | `#f4f6fb` |
| 4 | orange | `#ff9a3c` |

## Anonymous rounds

In an anonymous round every part of the ring is white, and so are the keys
and the column. The rules of [anonymity](buzzer-api/anonymity.md) hold for
every person: the gateway passes on sums, and nothing on the way says which
person at which buzzer pressed what. Pass the buzzer on once the ring goes
to the next part. A shared buzzer shows no result of an anonymous round.

A person who plays anonymously by their own choice makes the whole buzzer
anonymous.

## Numbers

Each person is a player with an own number, so reports, echo, tallies and
scores work per person.

- Person 1 has the number *n* of the buzzer.
- Persons 2-4 have 500 + (*n* - 1) · 3 + (person - 1): buzzer 1 has 501-503,
  buzzer 2 has 504-506. Buzzers with the numbers 1-166 can be shared.
- While the option is on, no buzzer gets a number above 500.
- The number, the avatar and the roles belong to the buzzer: name person 1
  to change them or to release the buzzer.

Names: „Fuchs“ is person 1 at the buzzer Fuchs, „Fuchs 2“ the second one.

## On the radio

No frame of its own ([compatibility.md](compatibility.md#quizstate-flags2)):

| Frame | Field |
|---|---|
| `QuizState` | `flags2` bit 5: the option is on; bit 6: the people set their number. The echo of the persons 2-4 follows in states with `echoFirst` from 501 on |
| `QuizStatus` | header `flags` bits 2-4: the people at the buzzer, 0 = not said |
| `QuizReport` | the header's origin is the number of the person |
| `HubState` | `pause` bits 2-3: the setting, 0 `off`, 1 `on`, 2 `ask` |

A buzzer with older firmware plays along as one player.
