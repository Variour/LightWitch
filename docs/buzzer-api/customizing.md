---
title: Figures, icons and look
description: What an application can bring to the buzzers and the hub (avatars and their look on the LEDs, figures and pictograms, the hub's colours and logo, sounds) and how to check what a device can do.
audience: developer
nav_order: 10.7
---

# Figures, icons and look

LightWitch ships without content. A buzzer shows its number and neutral
colours, the hub a neutral look with numbered circles. An application
brings its own figures, pictograms, colours, logo and sounds and hands them
over through the interfaces on this page. Each part is optional; what an
application leaves out stays neutral.

## Overview

| What the application brings | Where it shows | How | Reference |
|---|---|---|---|
| An avatar per player, numbers 1-250 | the hub's circles, the application's own screen | a pick round, or `player.set` with `avatar` | [Pick round](rounds.md#pick-everyone-picks-an-avatar), [`player.set`](commands.md#playerset) |
| The look of each avatar: two colours, a pattern, a tempo | the buzzer's column while picking and between rounds | `show` with `looks` | [`show`](commands.md#show) |
| Figures: colour, ink and pictogram per number | the hub's circles in the strip, lists and cards | `/figuren/` on the hub's SD card | [Hub](../hub.md#look-and-figures-from-the-sd-card) |
| The hub's colours, logo and names | the hub's screen, the other hubs | `/stil/` on the hub's SD card | [Hub](../hub.md#look-and-figures-from-the-sd-card) |
| The files to start on the laptop, per system | the hub's Schnellstart | `/schnellstart/` on the hub's SD card | [Hub](../hub.md#what-the-sd-card-says-for-the-laptop) |
| Colours and pictures per buzzer during a game | ring, column and dot | scenes, flashes and direct mode | [Scenes](scenes.md), [Direct mode](direct.md) |
| Sounds: built-in sounds or notes of its own, volume | buzzers with a sounder | `sound.play`, `device.set` with `volume` | [Sound](sound.md) |

## Avatars

The application decides what an avatar is: a name, a picture, a figure in
a game. LightWitch keeps the number per buzzer and its look on the LEDs.

- Pick round: `round.start` with preset `pick`, `count` avatars and `cols`
  columns. The players move a frame over the grid with the direction keys
  and take an avatar with the centre key; the first one wins. The
  application draws the grid and the frames from
  [`input`](events.md#input) of type `pick` (`at`, `avatar`, `mark`).
- Set directly: `player.set` with `avatar` gives a player an avatar or takes it away,
  for example for fixed devices or after the application restarted.
- A player keeps the avatar for the session, also through renumbering,
  until it is released. [`player.joined`](events.md#playerjoined) and
  `player.changed` carry `avatar`. The bridge keeps avatars and looks and
  sends them again after the gateway restarts.
- Looks: `show` with `looks` sets per avatar the colours `a` (both ends of the
  column) and `b` (its middle), a `pattern` (`none`, `breathe`, `wave`,
  `sparkle`, `flicker`, `hop`, `beat`, `shimmer`, `dash`) and a `tempo`
  (`slow`, `medium`, `fast`). In a pick round the column shows the look of
  the avatar under the frame; between rounds it breathes softly in the
  player's own look.
- The clients wrap it: JavaScript `startPick`, `setPlayer`, `show`
  ([JavaScript](javascript.md)), Python `start_pick`, `set_player`,
  `show` ([Python](python.md)).

## Figures and the hub's look

The hub reads its colours, its symbols and the figures from the SD card at
start and whenever the card comes back. The formats are on the
[hub page](../hub.md#look-and-figures-from-the-sd-card):

```
/stil/stil.json          colours of the screen, names of the hubs
/stil/symbole.bin        Ja, Nein, Richtig, Falsch in the application's drawing
/figuren/figuren.json    name, colour, ink and look per figure number
/figuren/icons-<d>.bin   pictograms per figure, one file per diameter
```

A figure's optional `look` in `figuren.json` has the fields of a look of
`show` with `looks`; the hub hands the looks to the bridge when it reads the
card, so a hub without a computer shows them as well. With figures on the
card the hub also runs a pick round of its own
([Pick a figure](../hub.md#pick-a-figure)).

Number the figures like the avatars: the hub shows a buzzer's avatar, else
the figure with the number in the buzzer's name, else the figure with its
device number. Write the card with a tool of the application, so one
catalog feeds the hub, the application's screen and the avatar looks.

## What a device can do

Check what the gateway and each buzzer report before using a function:

- [`bridge.status`](events.md#bridgestatus) carries the gateway's
  `version`, `board` and `features`. Every gateway has every feature but
  `hub`, `settings` and `poll` (hubs only). A command or field the
  gateway's firmware lacks answers `unsupported`.
- [`player.joined`](events.md#playerjoined) carries each buzzer's
  `version`, `board` and `caps`, its list of
  [capability words](../compatibility.md#capability-words) (`keys`, `side`,
  `tilt`, `ring`, `column`, `dot`, `sound`, …). Offer side keys only to
  buzzers with `side`, tilt only to buzzers with `tilt` and sounds only to
  buzzers with `sound`.
- The bridge answers `unsupported` when a player lacks the capability a
  direct-mode command needs.
- In the simulator, `sim.add` with `board` and `caps` adds virtual buzzers
  of another kind ([Simulator](simulator.md)).
