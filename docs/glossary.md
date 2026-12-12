---
title: Glossary
description: "One name for each part, screen and mode of the buzzer family: the German terms on screens and in manuals, the English terms in docs and the names in code."
audience: user
---

# Glossary

Every part, screen, button and mode has exactly one name. Screens, docs,
manuals, slides and games use the names in this file, and pictures label
parts with the same words as the tables next to them.

- Add a new term here before it appears on a screen or in a manual.
- Rename a term here first, then everywhere it appears, in the same pull
  request or in one that this file's change links.
- German is the language of the screens and manuals, English the language
  of the docs. The code name is the name in frames, the Buzzer API and the
  source.

## Buzzer

| German | English | Code | What it is |
|---|---|---|---|
| Buzzer | buzzer | participant | the device in a player's hand |
| Großer Knopf | big button | `buzz` | the round button on top; joins a session, answers a Schnellrunde |
| Ring | ring | `ring` | the light ring around the big button: invitation, time, status |
| Kreuz | cross | | the five keys below the big button |
| Hoch, Rechts, Runter, Links | up, right, down, left | `up`, `right`, `down`, `left` | the four directions of the cross, always green, blue, red, yellow |
| Mitte | centre | `enter` | the key in the middle of the cross, pink; held 1 s it takes an answer back |
| Säule | column | `column` | the row of lights along the side: brightness, battery, charging, update |
| Punkt | status dot | `dot` | the single status light |
| Seitentasten L1, L2, R1, R2 | side keys | `l1`, `l2`, `r1`, `r2` | keys on the sides, where fitted |
| Ein-Taste | power key | | switches the buzzer on and off |
| RESET | reset | | restarts the buzzer; press with a thin pen |
| Ladebuchse | USB-C port | | charging and the cable to a computer |
| Lehrer-Buzzer | teacher device | role `teacher` | a buzzer that runs the session instead of playing |

## Hub

| German | English | Code | What it is |
|---|---|---|---|
| Hub | hub | | the device with the touch screen that runs sessions and the radio network |
| Kopfzeile | header | | the top line: session name, mode, round state, hints such as KEIN NETZ |
| Geräteleiste | device strip | | the circles under the header, one per device in the session |
| Reiter Sitzung, Geräte, Hub | tabs | | the three tabs at the bottom |
| Blatt | sheet | | a page that opens over a tab, with its own title and a back arrow |
| Knopf | button | | a tappable field; manuals write its label in quotes: „Runde starten“ |
| Info | info sheet | | opens with the logo at the right of the header |
| USB-Laufwerk | USB drive | | the read-only drive the hub shows on a computer after „An Laptop“ |

## Modes

How the buzzers are used. The hub shows the mode in its header, and the
session log and the session report name it. The names below are a proposal
and wait for the owner's choice.

| German | English | Code | What it is |
|---|---|---|---|
| Hub-Modus | hub mode | `hub` | the hub alone, no computer: ask freely, show results, pull questions from the catalog |
| Folien-Modus | slides mode | `slides` | questions on slides of the presenter's own presentation |
| Leinwand-Modus | screen mode | `screen` | quiz, rounds and games on a browser screen at the projector |
| Eigenbau-Modus | build mode | `build` | the presenter's own program over the Buzzer API |

## Session

| German | English | Code | What it is |
|---|---|---|---|
| Sitzung | session | `session` | everything from the start to the end, with its login and its rounds |
| Anmeldung | login | `login` | players join with a key press |
| Runde | round | `round` | one question or task with its answers |
| Rundenart | round kind | `kind` | Ja / Nein, Auswahl, Skala, Schnellrunde, Schätzen, Position |
| Quiz | quiz | | rounds with points, from the catalog or from the presenter's own questions |
| Katalog | catalog | | the questions that come with the kit, to fill gaps and for demos |
| Eigene Fragen | own questions | | questions the presenter writes |
| Gruppe | group | | a class or team that gets each catalog question once |
| Spielleitung | presenter | | the person who runs the session |
| Spieler | player | `player` | a person with a buzzer in the session |
| Ergebnis | result | | what one session produced |
| Bericht | session report | | the result as slides, web page and table |
| Sichtbar, Verborgen, Geheim | visible, hidden, secret | `visible`, `hidden`, `secret` | the anonymity levels ([Anonymity](buzzer-api/anonymity.md)) |

## Programs and networks

| German | English | Code | What it is |
|---|---|---|---|
| Konsole | console | | the program on the computer for the browser screen and PowerPoint |
| Leinwand | screen | | the browser page on the projector |
| Brücke | bridge | | the program between other programs and the hub ([Buzzer API](buzzer-api/README.md)) |
| Spielwiese | playground | | the bridge's test page in the browser |
| Funknetz | radio network | `net` | the encrypted network of hub and buzzers |
| Netzschlüssel | network key | | the key of that network |
| WLAN | WiFi | | the router's network, for updates only |
