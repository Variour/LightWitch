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

## Writing

Rules for screens, manuals, slides and pictures:

- No middle dots (·) and no vertical bars (|) as separators in titles,
  headers, footers, labels or lists. Show what belongs apart through
  layout: separate lines, columns, spacing. A colon joins two parts that
  belong together ("Anhang: Minispiele", "Runde 2: Schätzen").
- A page reference never stands in a heading or a label line. It sits at
  the bottom right of its box or row and links to the page; in running
  text it is a link too.
- Manuals count pages ("Seite 12"); a step number is page and step
  ("12.3").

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
| Seitentasten L1, L2, R2 | side keys | `l1`, `l2`, `r2` | keys on the sides, where fitted; R1 is the Hilfe-Taste |
| Hilfe-Taste | help key | `r1`, cap `help` | the small round key at the bottom edge (Rev 2), red in a yellow ring; one press marks a problem or calls for help, in every state, and is never a game key. Rev 1: Hoch and Runter held together for 2 s (owner, 2026-12-15, #603) |
| Helligkeit stellen | brightness setting | `fleet::BrightKey` | in a session: R2 opens it (Rev 2), Links and Rechts held together for 2 s (Rev 1); the Säule shows the step, Hoch lights green at the step above, Runter red at the step below, each press one step. It closes after 3 s without a key, with R2, with any other key (which counts in the round) and when a round opens; a round that uses a side key keeps R2 (owner, 2026-12-17) |
| Stufen Aus, Grund, Aktiv, Highlight | stages off, base, active, highlight | `brightness::kOff`, `kBase`, `kActive`, `kHighlight`; `base`, `active`, `highlight` on the link | the four brightness stages every LED shows, the same in every zone: Grund (about 5 %) there but not meant, Aktiv (about 30 %) can be pressed or counts now, Highlight (full) the own answer and the result; half as bright is one stage lower (owner, 2026-12-19, [USB link](usb-link.md)) |
| Lichtzone | light zone | `game::LightZone`; `column`, `ring`, `directions`, `enter`, `dot` on the link | a group of LEDs with one gain: Säule, Ring, the four directions, Mitte, Punkt |
| Helligkeits-Testbild | brightness test picture | USB `test light` | every LED white at one stage; Links and Rechts choose the Lichtzone, Hoch and Runter set its gain, Mitte steps the stage; for setting the gains by eye once per board revision |
| Ein-Taste | power key | | switches the buzzer on and off |
| RESET | reset | | restarts the buzzer; press with a thin pen |
| Ladebuchse | USB-C port | | charging and the cable to a computer |
| Bauart V1, V2 | build V1, V2 | `ident.board` (`kBoardBuzzerRev1`, `kBoardBuzzerRev2`) | which board a buzzer has: V1 is Rev 1, V2 is Rev 2. The tag V1 or V2 on its tile, „Bauart V2“ on its card, „V2 (Buzzerboard Rev 2)“ under Ausstattung (#625) |
| Hochkant, Quer, Liegend | upright, sideways, flat | `hochkant`, `quer`, `liegend` | how a buzzer is held: hochkant is the default for every question; quer (big button right) only when the screen or a game asks, as in all minigames ([USB link](usb-link.md)) |
| Presenter-Buzzer | presenter buzzer | role `teacher` | a buzzer that runs the session instead of playing; until 2026-12-17 Lehrer-Buzzer, renamed beside the Tutor-Hub (owner) |

## Hub

| German | English | Code | What it is |
|---|---|---|---|
| Hub | hub | | the device with the touch screen that runs sessions and the radio network |
| Kopfzeile | header | | the top line: the hub's name, the session (Sitzung A) or TUTOR in its colour, the battery, hints such as KEIN NETZ |
| Geräteleiste | device strip | | the circles under the header, one per device in the session, by place; in a round only those still to answer, „+x“ when they do not fit; a tap opens Teilnehmende (owner, 2026-12-15) |
| Teilnehmende | participants list | | the Geräteleiste opened: place, name and right answers of the session, in a round who answered and who is missing; a tap on a person opens the card. Anonymous rounds count for nobody |
| Einstellungszeile | settings line | | the line under the Geräteleiste while the hub leads a session: Anonym, Zeit, Auflösung, Töne, each an Einstellungsfeld; it changes during the round too (owner, 2026-12-15) |
| Einstellungsfeld | settings field | `HubUi::SetField` | one setting in a line of them: its name above, its value below, a triangle when a tap opens its Einstellungsliste; the value in amber away from the standard, a lock while it waits for the session's end. The same at Sitzung, Alle Geräte and Gerät > Mehr (owner, 2026-12-16) |
| Einstellungsliste | settings list | `HubUi::SetList` | what an Einstellungsfeld opens under its line: name, a tag for what it holds for („FÜR SITZUNG A“, „FÜR ALLE GERÄTE“, „FÜR WAL“), one sentence on what it says, its choices with what each means or its steps with − and +, when it takes effect |
| Töne | sounds | `game::Tones` | the fourth field of the Einstellungszeile: Nur Sieger (from the start), Alle, Aus; which sounds the buzzers of the session play (owner, 2026-12-16) |
| Standard | standard | `display::HubStandards` | Lautstärke, Helligkeit or Ladeziel set under Alle Geräte for every device: sent to all in reach, stored there, given once to devices that come later; a value for one device under Mehr holds until the next standard (owner, 2026-12-16) |
| Nach Einsatzzeit | by event time | `HubStandards::kChargeAuto` | the third Ladeziel: the hub picks 80 % or voll per device from „Wie lange läuft es noch?“ and what a charge to 80 % lasts on it, with 20 % reserve (owner, 2026-12-16) |
| Antwortfeld | answer field | `HubUi::Field` | in a round on Sitzung one per answer around the ring, as on the cross: key, count and the figures of those who chose it; all the same size while empty, each grows away from the ring as figures line up in it, „+x“ in its last place when full (owner, 2026-12-16); a Zufallsfrage's field also carries its answer, across the width up and down, beside the ring right and left (owner, 2026-12-17); a closed Abstimmung shows Ergebnisbalken in their place |
| Ergebnisbalken | result bar | `HubUi::_voteBars` | on Sitzung once an Abstimmung closes (also the console's, `hub round` with `poll`), one per answer below a smaller ring, in the order of the cross with the Mitte last: as long as its count against the answer chosen most, which stands in its key's full colour (each of them in a tie), the others fainter; count and share at the right, the figures of those who chose it inside, „+x“ in its last place; none in an anonymous round (owner, 2026-12-17) |
| Auswahlkreis | choice circle | | the round mark at the left of an Antwortfeld the hub takes a tap on: empty until the field is picked as the right answer, then filled with a tick; amber with an amber frame on every field while the right answer is missing (owner, 2026-12-17) |
| Aktion wählen | action picker | | the button on Sitzung and the sheet it opens: the tiles Frage, Skala, Hot Button and the row Zufallsfrage (owner, 2026-12-15; Frage 2026-12-19) |
| Frage | question tile | `HubUi::_questionTile` | the first tile of Aktion wählen and of „In den Ablauf“: the rows Antworten (2, 3, 4), Richtige Antworten (0, 1, mehrere) and Stimmen (1, 3), every value open, a tap picks it; under each number of Richtige Antworten what it makes (0 Abstimmung, 1 and mehrere Quizfrage), Stimmen 3 makes the Abstimmung Stimmen verteilen and is greyed out with a right answer; Starten, the amber button in the upper part, names the round with its answers („Quizfrage starten“, „Abstimmung starten“, „… anhängen“ in „In den Ablauf“) and starts it; mehrere from 3 Antworten; first 4 Antworten, 1 richtige, 1 Stimme (owner, 2026-12-19) |
| Nochmal | again | | starts the round that ran last once more |
| Weiter | next | | after a round: the console's next step, the Ablauf's first step (named on the button), the Zufallsquiz's next question, else back to the session's page |
| Auflösen | resolve | | closes a Quizfrage once its right answer is picked, with mehrere richtig once two or more are picked; „Auflösen, nur am Hub“ where Auflösung is Nur am Hub |
| Bediener-Haken | operator hook | | the small check mark at the upper right of a Bediener's circle; a „K“ at the lower right marks a Kind in the device list (#573) |
| Reiter Sitzung, Ablauf, Geräte | tabs | `HubUi::Page` | the three tabs at the bottom (owner, 2026-12-12, #590); whatever starts a round at the hub shows it on Sitzung, and Sitzung carries a dot while a round runs and another tab shows (owner, 2026-12-17) |
| Ablauf | flow | `HubView::plan`, `HubUi::Page::Regie` | the tab with what comes next and how to change it (called Regie until 2026-12-17; in Showtime the next items, at the hub its flow, #593) and the list on it: Zufallsfragen and the hub's own rounds mixed, "+ Zufallsfrage" and "+ Eigene Frage" add to it, Weiter and Stellen start its first step; the sheet of "+ Eigene Frage" is titled „In den Ablauf“ |
| Zur Runde | to the round | | on Ablauf the line of the round running now; a tap shows it on Sitzung (owner, 2026-12-17) |
| Als Nächstes | up next | | the coming steps of the Ablauf on the tab Ablauf, the first with „Stellen“; the round running stands above them with „Zur Runde“ (#593). Also the question the Zufallsquiz offers next, below a resolved one. The list of a console comes with #593 |
| Stellen | ask | | starts the first step of the Ablauf, between rounds; the hub then shows the round on Sitzung (owner, 2026-12-17) |
| Überspringen | skip | | the hub draws another Zufallsfrage in place of the one offered |
| Presenter-Zeile | presenter line | `HubUi::_drawKeys`, `display::PresenterCtx` | the line above the tabs on Sitzung, Ablauf and Geräte while a Presenter-Buzzer is in the session: its figure and name, then each key that acts now with what it does; the big key does what the amber button does and carries its word („Weiter“, „Stellen“, „Schließen“), the others for example „Überspringen“, „Zurück“, „Richtige“; with the laptop „1 S HALTEN“ and the held keys; a press lights the figure's ring and its entry for 1.5 s; a tap opens the sheet Presenter-Buzzer. A hub button that does what the big key does carries the big key's mark (owner, 2026-12-17) |
| Schritt, der weiterführt | step that leads on | `Btn::Primary` | the one button filled in amber on a page: what moves the session on; every other button is an option and outlined, the Einstellungsfelder have a thin line (owner, 2026-12-17) |
| Blatt | sheet | | a page that opens over a tab, with its own title and a back arrow |
| Alle Geräte | all devices sheet | | the button with an arrow at the top of Geräte and the sheet it opens: the Standards Lautstärke, Helligkeit and Ladeziel, Presenter, Akku, the update of outdated devices, light and switch off for all, Funknetz prüfen, Gerät aufnehmen and Zeichen erklärt (owner, 2026-12-15, 2026-12-16) |
| Gerät aufnehmen | take in a device | | the sheet that gives a device without the network key the key; opens from the last tile of Geräte and from Alle Geräte; without a key of the hub's own the tile opens the network first |
| Knopf | button | | a tappable field; manuals write its label in quotes: „Aktion wählen“ |
| Info | info sheet | | part of Einstellungen (#590): the rows Strom, SD-Karte, Laptop and Firmware on its page Hub |
| Hilferuf | help call | `input` type `help` | the red strip over every tab after a press of the Hilfe-Taste: who, how long ago, „OK“ takes it away |
| Einstellungen | settings sheet | | opens with the gear at the right of the header (no logo there since 2026-12-16); holds name, role, radio network, USB drive, power, firmware, display, info, later WLAN and the delete levels; replaces the tab Hub (#590) |
| USB-Laufwerk | USB drive | | the read-only drive the hub shows on a computer after „An Laptop“ |

## Pictures

One picture of the buzzer serves Rev 1 and Rev 2, on every screen, in every
manual, on slides and in games. `tools/buzzer-picture`
draws it from a state (pose, keys, ring, column, labels) and a look (the
design's colours, Rev 1 or Rev 2, side keys). Applications keep a copy of
that file and draw no buzzer of their own.

| File | What it shows |
|---|---|
| [pictures/buzzer.svg](pictures/buzzer.svg) | the whole buzzer hochkant from above: Säule, Ring, Großer Knopf, Kreuz |
| [pictures/buzzer-quer.svg](pictures/buzzer-quer.svg) | the same held quer |
| [pictures/buzzer-parts.svg](pictures/buzzer-parts.svg) | hochkant with every part named |
| [pictures/buzzer-quer-parts.svg](pictures/buzzer-quer-parts.svg) | quer with the parts a game names |
| [pictures/cross.svg](pictures/cross.svg) | the Kreuz alone, for key mappings next to a screen or a slide |

- Keys are square caps in their colour with an equilateral triangle at the
  outer edge; the Mitte is a pink cap with an X without its middle (owner,
  2026-12-15).
- Key colours: on a dark ground the hub's screen tones (green, blue, red,
  yellow, magenta in `src/game/RoomColor.h`), on a light ground darker
  tones of the same colours. A design may set its own (look `keys`); it
  then gives the LEDs its colours too (`docs/hub.md`, `tasten`).
- A key is off (grey cap, kept in its place), on (its colour) or chosen
  (white with a border in its colour). Held quer, each key takes the colour
  of the direction the player sees. Where a game lights a key in its own
  colour (direct mode), the picture shows that colour.
- Ring: 8 places from the top clockwise; Rev 1 shows them on its 4 corners,
  two places a corner from the top right. Säule: 21 places from the bottom.
- Element ids for labels and highlights: `body`, `column`, `ring`, `buzz`,
  `dot`, `cross`, `up`, `right`, `down`, `left`, `enter`, `l1`, `l2`,
  `r1`, `r2`; every part also carries `data-part`.
- Label a key with its name from the Buzzer table or with what it does in
  this moment ("richtig", "weiter", "zurück"), next to the key and joined
  by a thin line.
- Name keys by words in every manual, never by numbers, and never map
  numbers to keys ("Antwort 1 ist Hoch"). The line ends on the key, the
  label stands on the key's side and carries a mark in the key's shape and
  colour: Hoch green triangle, Rechts blue, Runter red, Links yellow, Mitte
  pink square with a cross (owner, 2026-12-15). A label for the Kreuz as
  a whole ends on the key left of the Mitte and carries a plus.
- Show the keys that do nothing in the moment grey; keep the layout.
- The hub reads no SVG: it draws the shapes and colours of
  `pictures/buzzer.svg` with its own primitives (`HubUi::_buzzerPic`, #620)
  and labels keys with the marks above, without lines at its size. A change
  to the picture changes that function too.

## Modes

How the buzzers are used. The hub shows the mode in its header, and the
session log and the session report name it. Every mode works with the
presenter's own questions, slides, quizzes and games; the kit's catalog and
examples fill gaps and serve demos.

| German | English | Code | What it is |
|---|---|---|---|
| Direkt | direct | `direct` | the hub alone, no computer: free questions, scales with a chosen range, questions from the catalog, a quiz block in between |
| Präsentation | presentation | `presentation` | question slides in the presenter's own presentation, designed in the presentation program (PowerPoint today; Keynote and LibreOffice Impress planned); the console runs alongside |
| Showtime | showtime | `showtime` | quizzes, rounds and games in real time on a browser screen at the projector |
| API | API | `api` | the presenter's own program over the Buzzer API |

## Session

| German | English | Code | What it is |
|---|---|---|---|
| Sitzung | session | `session` | everything from the start to the end, with its login and its rounds |
| Sitzung A | session letter | | the session's name on the hub: A in the room colour of a new hub (yellow), B, C … for breakouts in their colour; the session number stays in the radio frames and logs (owner, 2026-12-15) |
| Anmeldung | login | `login` | players join with a key press |
| Runde | round | `round` | one question or task with its answers |
| Rundenart | round kind | `kind` | Ja / Nein, Auswahl, Skala, Schnellrunde, Schätzen, Position, Melden, Video begleiten |
| Melden | raise | preset `raise` | hands up in a normal lesson: the big button raises a hand, Mitte takes it down; the hub lists the hands in their order with the time each waits, the first marked; no points, no verdict, no end time |
| Drannehmen | call on | `answering` | the presenter picks a raised hand: that buzzer shows it is its turn, its hand goes down |
| Alle runter | all hands down | | starts the Melden round afresh: every hand goes down |
| Quiz | quiz | | rounds with points, from the catalog or from the presenter's own questions |
| Quizfrage | quiz question | | a round with one or mehrere richtige Antworten: 4 Antworten, 3 Antworten or Wahr/Falsch; the hub asks for the right answer before Auflösen; the Frage with 1 or mehrere Richtige Antworten |
| Mehrere richtig | several right | `multi` | a Quizfrage with more than one Richtige Antwort, from 3 Antworten: every player gives one answer, each right one counts; the hub ticks each right answer; while a device of an older firmware plays it resolves at the hub only and names those devices (owner, 2026-12-19) |
| Abstimmung | poll | | a round without a right answer: Ja / Nein, 3 or 4 Antworten; the Frage with 0 Richtige Antworten |
| Stimmen verteilen | votes | preset `votes` | an Abstimmung in which every Spieler has 2-6 Stimmen (3 at the hub, row Stimmen of the Frage) and puts them on the Antworten with the cross, several on the same one too; Mitte held 1 s takes them all back; what lights at the close counts, Stimmen not given lapse (owner, 2026-12-19) |
| Stimme | vote | | one of the Stimmen a Spieler puts on the Antworten in Stimmen verteilen |
| Hot Button | hot button | | Schnellrunde and Melden as one tile in Aktion wählen |
| Zufallsfrage | random question | | a question from the Katalog out of the allowed categories, started from Aktion wählen or as a step of the Ablauf |
| Zufallsquiz | random quiz | | catalog questions one after another in a session; its categories are the allowed categories on Ablauf; the hub's own rounds in between keep it |
| Katalog | catalog | | the questions that come with the kit, to fill gaps and for demos |
| Bonus | bonus | | catalog categories not for every audience (a level other than `familie` and `standard`), listed below the regular ones; each is switched on by itself, never at the level Kinder, and all are off after a hub start and at the end of a session (#592) |
| Eigene Fragen | own questions | | questions the presenter writes |
| Gruppe | group | | a class or team that gets each catalog question once |
| Spielleitung | presenter | | the person who runs the session |
| Spieler | player | `player` | a person with a buzzer in the session |
| Rolle | role | | what a device does in the session: Teilnehmer, Bediener or Presenter-Buzzer; set on its card at the hub (#573) |
| Teilnehmer | participant | | the role of a Spieler who plays and answers; the default |
| Bediener | operator | `operator` | a Spieler who also moves the session on between rounds; holds for one session (#573) |
| Kind | kid | `kid` | a Spieler marked as a child, so games and the quiz can balance for it; holds for one session (#573) |
| Bedienen | operating | | the session's setting on the hub: Nur Presenter, Mit Bedienern, Alle; who besides the hub and the Presenter-Buzzer moves the session on in „Bereit“ (#573) |
| Protokoll | session log | `protokoll.csv`, `HubLog` | what the hub writes for each session on the SD card, a folder in the `sitzungen` of the picked group; also the entry on Sitzung and in a group's sheet and the sheet it opens: the group's saved sessions, deleted one by one at the bin after a confirmation (owner, 2026-12-16, #622; before „Ergebnisse löschen“) |
| Auswertung | evaluation sheet | | the sheet behind „So kommst du an die Auswertung“ in Protokoll: how the Protokoll comes about and where a computer finds protokoll.csv (#622) |
| Ergebnis | result | | what one session produced |
| Bericht | session report | | the result as slides, web page and table |
| Ergebnisordner | result folder | | „Ergebnis freigeben“ puts it on the hub's USB drive: the Bericht as slides and web page and the table, each with names and anonymous; nobody picks formats (owner, 2026-12-12) |
| Video begleiten | follow a video | `video` | a round as long as a video: every press of the Großer Knopf marks the moment of the video (owner, 2026-12-15) |
| Zeitkurve | time curve | | the result of Video begleiten: how many players pressed in each stretch of the video, and per topic of the Videoskript |
| Videoskript | video script | | the topics of a video, each with the time it starts, such as „1:20 Grundlagen“ |
| Richtige Antwort | right answer | `correct` | the answer of an Auswahl or Ja / Nein that counts as right, with mehrere richtig each of them; the target of a Skala or Schätzen |
| Urteil | verdict | `verdict` | richtig or falsch for one player in a Schnellrunde |
| Auflösung | reveal | `reveal` | showing what was right, on every buzzer („An alle“) or only at the hub („Nur am Hub“: the buzzers keep showing their own choice) |
| Korrigieren | correct | `correction` | changing a right answer, a verdict or the Auflösung afterwards ([Corrections](#corrections)) |
| Streichen | strike | `strike` | a round stays in the log and counts nowhere ([Corrections](#corrections)) |
| Sichtbar, Anonym, Hardware-anonym | visible, hidden, secret | `visible`, `hidden`, `secret` | the anonymity levels ([Anonymity](buzzer-api/anonymity.md)); until 2026-12-15 Verborgen and Geheim (owner, 2026-12-15) |

## Kit papers

| German | English | Code | What it is |
|---|---|---|---|
| Anleitung | manual | | the same printed guide in every kit, without fields that change per kit |
| Rückmeldebogen | feedback form | | page of the Anleitung with tick boxes, filled in by the borrower |
| Verleihbogen | lending form | | a sheet of its own, kept by the lender: devices, to whom, when, where, out and return |
| Ladekabel | charging cable | | grey, charges only |
| Datenkabel | data cable | | blue, connects the hub to a computer |

## Programs and networks

| German | English | Code | What it is |
|---|---|---|---|
| Konsole | console | | the program on the computer for the browser screen and the presentation program |
| Leinwand | screen | | the browser page on the projector |
| Brücke | bridge | | the program between other programs and the hub ([Buzzer API](buzzer-api/README.md)) |
| Spielwiese | playground | | the bridge's test page in the browser |
| Funknetz | radio network | `net` | the encrypted network of hub and buzzers |
| Netzschlüssel | network key | | the key of that network |
| WLAN | WiFi | | the router's network, for updates only |

## Corrections

A mistake in a round can be put right at any time and on every path, and
the record keeps both the mistake and the correction. The rule holds for
every mode, every round kind, every device and every program.

What can be corrected:

- the Richtige Antwort of an Auswahl or Ja / Nein, and the target of a
  Skala or Schätzen
- the Urteil on each player of a Schnellrunde, also on players who came
  before the current one
- the Auflösung: shown, taken back, on every buzzer or only at the hub
- whether the round counts: Streichen, and taking a Streichen back

The players' own presses stay as they were.

When:

- from the moment a round is set up: before it opens, while it is open,
  after it closes and after the Auflösung
- for every earlier round of the session, also after later rounds
- after the session ended, in the hub's or the console's list of sessions;
  a correction after „Ergebnis freigeben“ needs a new release, which
  replaces the released files

Who:

- in Direkt the hub, its Presenter-Buzzer and a Tutor-Hub; the hub that leads
  the session orders the corrections, the last one counts
- in Präsentation and Showtime the console and the hub next to it
- in API the presenter's program

What follows:

- buzzers that show the Auflösung show the corrected one
- points, standings, awards, slides and the screen follow at once
- the session log gets a line of its own for each correction: time,
  round, old value, new value and where it came from (`hub`, `teacher`,
  `tutor`, `console`, `api`); no line is changed or deleted
- the session report, its table and every program that reads the log use
  the last value of each round and mark the round as corrected; a struck
  round shows as struck and counts nowhere
