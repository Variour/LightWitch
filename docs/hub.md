---
title: Hub
description: "The display hub between the presenter's laptop and the buzzers: sessions and rounds at the hub, device menus, Presenter-Buzzer, quiz from the SD card, session log, firmware updates and battery."
audience: user
---

# Hub

The hub is a touch display that sits between the presenter's laptop and the
buzzers. The laptop runs the quiz console and talks to the hub over one USB
cable; the hub talks to the buzzers by radio and shows the session, the
devices and the radio state on its screen.

Two boards run the hub firmware:

| Board | Firmware file | USB drive | Status |
|---|---|---|---|
| Waveshare ESP32-C5-Touch-LCD-3.5 | `firmware-esp32c5-hub.bin` | no | in use |
| Waveshare ESP32-S3-Touch-LCD-3.5 (not the 3.5B) | `firmware-esp32s3-hub.bin` | yes | in use |

Board details for developers: [ESP32-C5 hub](boards/waveshare-esp32-c5-touch-lcd-3.5.md),
[ESP32-S3 hub](boards/waveshare-esp32-s3-touch-lcd-3.5.md).

### The hub's name

Each hub has a name: the first row of its Einstellungen and the name the
other hubs show (`HubSync`). It leads the header, followed in a session by
SITZUNG A where it fits beside the rest of the header. A hub that still has
the default
`light-` name takes a name from the factory at its next start: one of
Hubi, Hubbel, HubiQui, Hubo, Hubsi, Hubine, Hubertus, Hubertine, Hubix,
Hubbo, Hubsala, Hubert, Hubschrauber, Hubraum, Hubwagen, Hubble and
Hubelino, picked by the last three bytes of its MAC, so hubs with
neighbouring MACs get different names.
An SD card can bring a list of names of its own (`namen` in
[`stil.json`](#look-and-figures-from-the-sd-card)): the hub then takes the
name for its MAC from that list, the same way, in place of the default
name, the factory name or a name an earlier card gave it.
To change it, tap "Name" in Einstellungen: up to 15 bytes (umlauts count
two). The hub uses it at once; its host name in the WLAN (mDNS, OTA) follows
at the next start, in lower case with ä, ö, ü, ß as ae, oe, ue, ss and a
space as "-" (`src/config/HostName.h`, for every device).

## Run a session at the hub

The hub runs a session and its rounds from its screen, also without a
laptop. A session the console starts is the console's: the console leads,
and the hub's actions reach the console as well ([usb-link.md](usb-link.md),
"The hub's own actions"). A session started at the hub is the hub's own:
the hub leads it, and a console on the cable waits until it ends
([At the laptop](#at-the-laptop)).

The screen has three zones under the header (owner, 2026-12-19), all of
them always on screen, from top to bottom:

| Zone | What it shows |
|---|---|
| Geräte | schmal the Geräteleiste: the devices of the session as circles, paged sideways with small dots under them when they do not fit. Groß the counts (dabei, fehlen, nicht dabei, veraltet) and every device as a tile, "Alle Geräte" at the top and "Gerät aufnehmen" as the last tile ([Devices](#devices)) |
| Jetzt | what happens now: the settings line (Anonym, Zeit, Auflösung, Töne), how many are in, the round running with its Antwortfelder or, between rounds, Zuletzt with "Nochmal" and "Aktion wählen", and a battery warning; with a laptop the console's settings with "Zurück" and "Weiter". Outside a session the two ways to start one: the laptop on the cable ("Mit Laptop") or "Sitzung starten" at the hub ("Hier am Hub, auch ohne Laptop"), beside it the small key "Ohne Sitzung" with Feedback at the exit and two games ([room-games.md](room-games.md); while Feedback runs it reads "Feedback 14"), the group of the next session and how many buzzers are awake; while none is, how to wake one ([No buzzer awake](#no-buzzer-awake)); "Protokoll" with the picked group's saved sessions ([Session log](#session-log)), "Letzte Sitzung" with the session that just ended ([After the session](#after-the-session)) and, with a computer on the cable of an S3 hub, "An Laptop" ([USB drive](#usb-drive-esp32-s3-hub)). Schmal one line with the round's state |
| Ablauf | the Zeitstrahl: the past rounds, the Jetzt-Marke with the round running and the planned steps, with Play at the bottom left, in Querformat at the bottom right ([Ablauf: the Zeitstrahl](#ablauf-the-zeitstrahl)). With a laptop the console leads: its own Ablauf on the same Zeitstrahl ([With a console](#with-a-console)), from a console without one its mode, with "Zurück", "Weiter" and its settings. A tutor hub shows and changes the main hub's list, without one it names the main hub that leads |

A tap on a schmal zone makes it groß and the other two schmal, in a glide
of 300 ms. Each zone has its own blue: Geräte the darkest, Jetzt the
lightest, Ablauf between them with a grid of dots. Only the start of a
round makes Jetzt groß by itself; anything else leaves the zones as they
are. A swipe sideways pages Geräte and the Zeitstrahl.

A tap on the island in the middle of the header (owner, 2026-12-19)
drops Einstellungen in from the top over the zones, everything of the hub
itself. Page "Hub": Name, Rolle ([Several hubs](#several-hubs)), Funknetz
with the network and the radio channel ("Netz 57e5, Kanal 6"; [Set up the
network](#set-up-the-network)), WLAN with the network's name and state
("Zuhause, verbunden"; [WLAN for updates](#wlan-for-updates)), Strom ([Battery](#battery)), SD-Karte with "An
Laptop", Laptop (the console's mode or the program's name, with "Trennen"),
Firmware (its version, or "Neue Version"; [Update over the
internet](#update-over-the-internet)) and "Zurücksetzen" ([Hand the kit
on](#hand-the-kit-on)). Page "Anzeige": the display brightness (kept after a
restart), Ausrichtung ([Querformat](#querformat)), Akku oben (Prozent or Restzeit, the hub's battery in the header;
the percent while it charges), Figuren (Fest or Wählen), Raumfarbe
([Rooms](#rooms)) and the radio's transmit power. Page "Mehr": the
[Schnellstart](#schnellstart), Datum und
Uhrzeit ([Date and time](#date-and-time)), what the hub does without a touch
([Dim and switch off by itself](#dim-and-switch-off-by-itself)) and "Diagnose
speichern" ([Save a diagnosis](#save-a-diagnosis)). While Einstellungen are
open the gear is amber, also for the sheets opened from there (Funknetz,
WLAN, Firmware, Name, Rolle), and they start right under the amber band, without the
Geräteleiste. The cross or the island again closes them.

### No buzzer awake

After weeks in the case the buzzers are switched off. Outside a session,
while the hub hears no device, Jetzt says "Kein Buzzer wach" and shows how
to wake one: hold its Ein-Taste for a second, or put it on the charging
cable. The picture marks the Ein-Taste on the build this hub knows, on both
builds until it knows one:

| Build | Ein-Taste |
|---|---|
| V1 (Rev 1) | at the right edge, below the big button |
| V2 (Rev 2) | at the top edge, right of the Ladebuchse |

Geräte groß shows the same, under the tiles of other hubs. "Sitzung starten"
appears with the first free device; with only Feedback-Buzzers awake the
title is "Kein freier Buzzer". In the first 45 s after its start the hub says
"Suche Buzzer …" with the same help: buzzers that are on report in that time.
"Buzzer eines anderen Hubs" under the help takes in a kit that came without
its hub ([Buzzers of another hub](#buzzers-of-another-hub)).

The hub remembers the buzzers it had in reach (NVS `hub`/`known`, up to 64).
While some of them are missing, Jetzt counts them: "4 von 12 Buzzern wach".
A buzzer comes off the list with "Netz verlassen" or after five starts of the
hub in which others came and it did not.

### Schnellstart

Whoever holds the hub for the first time taps "Schnellstart" (#582): in Jetzt
while no laptop is on the cable, also on "Kein Buzzer wach", or in
Einstellungen, page "Mehr". Four ways lead to the first question:

| Way | Steps |
|---|---|
| Quiz hier am Hub | wake the buzzers and start the session, everybody presses the Großer Knopf, the first question |
| Mit PowerPoint | the hub on the laptop, the files, the program, start the presentation, everybody presses the Großer Knopf |
| Eigenes Quiz am Laptop | the same with a quiz in the program |
| Selbst programmieren (DevKit) | the hub on the laptop, the files, the program or the bridge, open the playground |

Every page is one step: what to do, what happens then, a picture and the
button that does it ("Sitzung starten", "An Laptop", "Frage stellen"). The
hub goes on by itself once it sees the step done:

| Step | Done when |
|---|---|
| wake and start | the session runs |
| Großer Knopf | every buzzer in reach is in for 3 s; with the laptop the first round ends the Schnellstart |
| first question | the round is on; Jetzt takes over |
| the hub on the laptop | a laptop is on the cable. With power and no laptop for 5 s the page asks for the Datenkabel |
| files | the laptop has the SD card, or a program is connected |
| program | a program is connected on the cable |
| start in the program | the laptop's session runs |

- Steps that are done already are left out: with the program connected, the
  laptop's way starts at the presentation.
- "Weiter" goes on by hand, the arrow a step back. A step gone back to
  stays until "Weiter".
- "Schon kopiert" skips the files when the program is on the laptop from the
  last time.
- When the cable or the program is gone for 6 s before the session, the
  Schnellstart goes back to that step. The end of the hub's session leads
  back to the first one.
- The cross closes the sheet and keeps the place. The row then says "Mit
  PowerPoint, Schritt 3 von 5", and a tap goes on there. The place ends with
  a restart of the hub.

The C5 hub has no USB drive: its files step asks for the SD card in the
laptop's card reader ("Sie steckt"), and the page after the program offers
"SD-Karte ist zurück", which reads the card again. On a tutor hub the
Schnellstart waits: the main hub starts the sessions.

#### What the SD card says for the laptop

The steps at the laptop name the files to start when the SD card brings
`/schnellstart/schnellstart.json` (up to 4 KB, read together with the
[look](#look-and-figures-from-the-sd-card)). Without the file they say it in
general words. Example ([examples/schnellstart.json](examples/schnellstart.json)):

```json
{"format":"hub-schnellstart/1","ordner":"",
 "start":{"mac":"Start Mac.command","windows":"Start Windows.cmd",
  "linux":"Start Linux.sh"},
 "wieder":"Quizprogramm starten",
 "danach":{"powerpoint":"Klick auf der Startseite auf „Präsentation“ und wähle deine Datei.",
  "quiz":"Klick auf der Startseite auf „Quiz“ und schreib deine Fragen.",
  "devkit":"Klick auf der Startseite auf „Spielwiese“."}}
```

Every key but `format` is optional:

| Key | What the hub shows |
|---|---|
| `ordner` | the folder of the files, empty for the top level; up to 31 bytes |
| `start` | the file to double-click for `mac`, `windows` and `linux`; up to 39 bytes each |
| `wieder` | the name of what starts the program once it is on the laptop; up to 47 bytes |
| `danach` | the step in the program, one or two short sentences for `powerpoint`, `quiz` and `devkit`; up to 127 bytes each |

An umlaut counts two bytes, „ and “ three each. A longer text is cut.

### Querformat

Einstellungen > Anzeige > Ausrichtung turns the screen (owner,
2026-12-19): Hochformat (320 × 480, the standard) or Querformat
(480 × 320, the hub turned to the right). The hub keeps the choice after a
restart. In Querformat the zones keep their order from top to bottom,
schmal Geräte 40 px, Jetzt 56 and Ablauf 66 high:

| Zone groß | In Querformat |
|---|---|
| Geräte | the tiles in four columns, nine devices and "Gerät aufnehmen" without paging; "Gerät aufnehmen" on two lines |
| Jetzt | two columns: at the left the settings line as 2 × 2 fields, the state in words and the buttons; at the right the round with its Antwortfelder around the ring, between rounds the ring, Zuletzt and "Sitzung". The Presenter-Zeile spans both at the bottom |
| Ablauf | the Zeitstrahl at the left with the cards in full height, at the right a column with the moves of the picked Karte, "Nochmal als Nächstes" for a past round, else "+ Zufallsfrage", "+ Eigene Frage" and the Kategorien; Play at its foot, as wide as the column |

Play stands at the bottom right in Querformat, schmal and groß. Every
Blatt fits on one page (owner, 2026-12-20): it starts right under the
header, without the Geräteleiste, and uses the width. Where the Hochformat
rows do not fit under each other, the Blatt sets them side by side or in
two columns (Einstellungen, Akku, Aktion wählen, the Kartenblatt), Alle
Geräte and Wer fehlt list the devices in two columns, a long list pages
with "Seite 1/2". The field lists open over the whole screen.

Modes ([glossary](glossary.md), "Modes"): Direkt is the hub without a
program on the cable, or a session the hub leads; with a program it is the
mode the program names in `link hello` ([usb-link.md](usb-link.md)):
Präsentation, Showtime, or API for any other program.

The header is a narrow band in the blue of Geräte (owner, 2026-12-19).
In the middle sits the island, dark, with the hub's name and the gear; it
opens Einstellungen. At the left, in a session, SITZUNG A on the session's
colour (owner, 2026-12-15): A in yellow, the room colour of a new hub; a
room of its own in its colour gets the next letter, B, C …
([Rooms](#rooms)); the letter alone where it does not fit. The session
number stays inside: in the radio frames, the pseudonyms and the logs; the
session folders go by date and content. A tutor hub shows TUTOR on that
colour instead. The left side opens the session sheet (login, teachers,
Figuren wählen, asking anonymous players, end). At the right the hub's own
battery always has its place, in percent or as the runtime left
(Einstellungen > Anzeige > Akku oben; [Battery](#battery)), and it opens
Einstellungen too; in the corner the card's logo (`/stil/logo.bin`,
[Look and figures from the SD card](#look-and-figures-from-the-sd-card)),
none without one. Beside SITZUNG A, in the accent where it fits: KEIN NETZ while the hub has no network key, for a
moment GESENDET, AN KONSOLE or AN HAUPT-HUB after a button sent something,
and SD! when the session log could not write a row (Einstellungen then
shows "Fehler" at SD-Karte). The round's state shows in Jetzt, the mode
in Einstellungen. Rows that open a choice
carry a pencil (change) or a plus (add) at their right end. Long lists page
with an arrow left and right of "Seite 1/3". Devices show the figure's name
from the card ("Löwe"), else the name from their network name.

A tap frames what it hit in white at once; the page with the result
follows right after.

The Geräteleiste, Geräte schmal, shows the devices of the session
(outside a session the devices in reach) as circles, by place, the right
answers of the session first (owner, 2026-12-15). In a round each player
stands at one place only (owner, 2026-12-19): once it answers it leaves the
Geräteleiste and Geräte groß and flies to its answer in Jetzt in 400 ms, so
who is still in the Geräteleiste is who is missing (in a Skala that is
Sichtbar Geräte groß keeps everyone, with the number); it says "Alle haben
abgegeben" once nobody is left. The Presenter-Buzzer stays; an anonymous
round names nobody. The circles carry no ring for pressed, right or wrong:
the place says it, and Alle Geräte fills each row in the device's state. A
circle is at least 22 px; more devices page sideways. A tap on Geräte
schmal makes it groß. With figures on the SD card (see "Look and figures
from the SD card") a circle has its figure's colour and pictogram, else it
is neutral with the device's number; a dashed ring marks a device out of
reach, a second ring the Presenter-Buzzer. Anonymous devices stay neutral
with their number. In the lists an anonymous device goes by "Anonym" and a
number that is new in every round, as in the bridge's lines.

1. "Sitzung starten". Anmeldung is open from the start: each player presses
   a key on their buzzer and is in. "Anmeldung schließen" and "Anmeldung
   öffnen" are on the sheet "Sitzung". How many are in stands
   large as x/y inside the ring in the middle of the page (owner,
   2026-12-15); a tap on it makes Geräte groß. While login is open, y
   counts the devices in reach, and below the ring the hub says what to
   press and names the devices in reach that are not in yet (#621).
2. The settings line under the strip holds what applies to the rounds
   (owner, 2026-12-15). Each field opens a list that says what its choices
   mean:
   - Anonym: Sichtbar (hub and screen show who pressed what), Anonym (only
     sums, the count every 5 s) or Hardware-anonym (nobody stores who pressed what, no
     program either; no evaluation per person, no correction of single
     answers). In both anonymous kinds the buzzers show white that an
     answer is in, not which one (owner, 2026-12-21). The [session
     log](#session-log) holds sums in every kind.
   - Zeit: ohne, 15, 30 or 60 s; not for Melden. The buzzers without an
     answer show the time left on the ring, in a Schnellrunde until they
     press (owner, 2026-12-17). Below the choices "Startet" says when:
     sofort or nach dem Vorlesen ([Read aloud, then the
     time](#read-aloud-then-the-time)).
   - Auflösung: An alle (every buzzer shows whether it was right) or Nur am
     Hub (hub and log know the right answer, the buzzers keep showing their
     own choice).
   - Töne (owner, 2026-12-16): Nur Sieger:innen (the default: only a device that
     is right or wins the Schnellrunde beeps), Alle (every sound of the
     round: pressing, the last 5 s, right or wrong) or Aus. Only Bauart V2
     has a piezo; its volume is under Alle Geräte > Alle bedienen.
   They hold until changed and change during a round as well: Zeit then
   runs from the tap; Anonym only goes on in a running round, which from
   then on hides who answered, and stays on for it. Töne holds at once.
   Every field and list of the hub looks the same ([Settings
   menu](#settings-menu)).
3. "Aktion wählen" in Jetzt opens the tiles Frage, Skala (1 bis 10, 1 bis
   5, 0 bis 10) and Hot Button (Schnellrunde, [Melden](#melden)) (owner,
   2026-12-19).
   The tile Frage has three rows, every value open: Antworten 2, 3 or 4 (2
   are up and down, 3 add right, 4 add left), Richtige Antworten 0 or ab 1,
   and Stimmen 1 or 3. Under each choice of Richtige Antworten stands what
   it makes: 0 an Abstimmung, ab 1 a Quizfrage, whose right answers are
   tapped during the question, one or more. Stimmen 3 makes the Abstimmung
   [Stimmen verteilen](#stimmen-verteilen), a dot per vote beside the
   number; with a Quizfrage the row is greyed out. A tap picks the value.
   The amber button Starten in the upper part of the tile names the round
   with its answers ("Abstimmung starten, 4 Antworten", "Abstimmung
   starten, 4 Antworten, 3 Stimmen", "Quizfrage starten, Wahr/Falsch", with
   2 Antworten Ja / Nein or Wahr/Falsch) and starts it. The rows keep the
   last choice; the first is 4 Antworten, Quizfrage, 1 Stimme. On Skala
   and Hot Button the arrows page through the variants and the name
   starts the variant shown; every start closes the sheet. "Zufallsfrage"
   asks a question from the SD card out of the allowed categories, its
   pencil picks them ([Quiz at the hub](#quiz-at-the-hub)).
   "Kennenlernfrage" opens the questions for workshops
   ([Kennenlernfragen](#kennenlernfragen)). The same tiles
   plan a card in Ablauf, on a grey sheet ([Ablauf: the
   Zeitstrahl](#ablauf-the-zeitstrahl)). "Figuren wählen" on the sheet
   "Sitzung" starts a [pick round](#pick-a-figure).
4. While a round runs, x/y large inside the ring in the middle counts who
   answered. The ring is one closed ring as on the buzzer: it runs down
   with the time, else it fills with the share that answered; in an
   anonymous Auswahl it shows the counts so far in the answers' colours.
   It carries 48 radial lines between a thin whole edge inside and
   outside (owner, 2026-12-16). The count stands in the title type with
   its word close below, centred in the ring.
   The answers sit around it as on the cross: up above, down below, right
   and left beside it, each an Antwortfeld with its key and its count, all
   the same size and close to the ring while empty. Where the round shows
   who answered, each figure lines up in its answer's field and the field
   grows away from the ring: up and down beside the key, first wider, then
   a second row; right and left below the key, within the ring's height.
   The figures are 20 px while all fit, else 16 px; a field that is still
   too small counts the rest in its last place ("+3") (owner, 2026-12-16).
   Anonymous rounds show the counts every 5 s and only once 3 more answers
   came in. A Skala shows its bars below the ring and the average at the
   right beside the ring; with up to 11 values the figures of those who
   chose a value stand in its bar from the bottom, "+3" in the last place
   when they do not fit; where a bar has room for one figure only, the
   bars show the counts alone. Anonymous rounds and wider scales show bars
   only (owner, 2026-12-17). On the Säule of a buzzer the values of a Skala
   stand apart and the middle one glows brighter (the 5 of 1 bis 10 and 0
   bis 10, the 3 of 1 bis 5), so everyone counts the own number from it. The
   0 lights its LEDs at the foot; without an answer no value lights up. In a round that is Sichtbar, Geräte groß shows each number
   large beside the name as soon as it is in, those without one first
   (owner, 2026-12-21).
5. A Quizfrage asks for its right answers: "Richtige Antwort antippen".
   Its Antwortfelder are buttons, each with an Auswahlkreis at the left;
   while no right answer is tapped the fields carry the amber (frame and
   empty circle) and Play has no step (owner, 2026-12-17). Each tap during
   the question marks an answer as right or takes the mark out, one or
   more (owner, 2026-12-19): "1 richtige angetippt, weitere gehen auch.",
   then "2 richtige angetippt, nochmal nimmt zurück.". Only the
   hubs show the marks, the buzzers show nothing. From the first mark Play
   reads "Auflösen" (with Auflösung Nur am Hub "Auflösen, nur am Hub"): it
   closes the round and shows the result with every marked answer. Without
   a mark "Runde schließen" closes it, or the time limit does, and the
   right answers can be tapped then; "Ohne Auflösung weiter" moves on
   without one. After the Auflösung a tap on an answer adds a forgotten
   right one or takes one out; taking out the last takes the Auflösung back
   (#589). A Zufallsfrage brings its one right answer; a tap on another
   answer changes it. Every player still gives one answer, each right one
   counts, and "6 von 9 richtig" counts all who chose one of them. While a
   device of an older firmware plays, a round with several right answers
   resolves at the hub only ("Auflösen, nur am Hub"), and the line above the
   buttons names the
   devices that need the update. An Abstimmung has no right answer. Once it
   closes, by "Runde schließen" or the time limit, the ring gets smaller
   and below it each answer gets an Ergebnisbalken, in the order of the
   cross with the Mitte last: as long as its count against the answer
   chosen most, which stands in its key's full colour (in a tie each of
   them), the others fainter. Count and share (whole percent that add up
   to 100) stand at the right, the figures of those who chose it inside
   the bar, "+3" in its last place when they do not fit; an anonymous
   round shows bars and numbers only (owner, 2026-12-17). An Abstimmung
   of the laptop looks the same once the console names it one (`hub
   round`, see [usb-link.md](usb-link.md)). [Stimmen
   verteilen](#stimmen-verteilen) counts votes in its fields and bars. In a
   Schnellrunde the hub names the first one with the figure as soon as
   they press ("Löwe war zuerst"; an anonymous round says "Gedrückt!").
   After closing the figure stands in the ring with "Ist Wal
   richtig?"; answer with Ja or Nein, and Nein moves to the next fastest
   (#619). Below stand all who pressed in their order (numbers in an
   anonymous round), a tick or a cross on each one already rated. A tap on
   one asks about that one again, so every Urteil can change (#589); one
   player wins a round. "Urteil zurück" takes the last Urteil back.
   The settings line holds after the result too: Auflösung An alle shows a
   result that was only at the hub on the buzzers, Nur am Hub takes it off
   them.
6. "Nochmal" starts the same round again; "Weiter" goes back to the
   pause, where "Zuletzt" keeps the last round's result with "Nochmal"; a
   Zufallsfrage stands there with its category.
   With a flow in Ablauf, "Weiter" starts its next step instead and names
   it; Jetzt then has "Aktion" and "Weiter" in place of "Aktion wählen". In
   the hub's own session the one step that leads on (Stellen, Schließen,
   Auflösen, Weiter) sits on Play ([Play](#play)); Jetzt keeps the same
   buttons as options in their frame.

### Proberunde

One press before the first round shows whether every buzzer works (owner,
2026-12-21). While no round has run yet, Jetzt offers "Proberunde" with
"Starten"; in a Zufallsquiz it is on the sheet "Sitzung" until the first
question. It works without an SD card and without a laptop.

The hub asks "Leuchtet dein Buzzer?" with Ja and Nein. Jetzt is marked
"PROBE" and shows how many can answer, who has "Noch nichts gedrückt" and
who is "Nicht erreichbar". Once all are in, "Alle können antworten"
stands there. The amber button leads straight on: "Erste Runde" starts the
flow's first card or opens "Aktion wählen", "Erste Frage" the Zufallsquiz.
"Beenden" goes back. The Proberunde has no points and no round number and
stands neither in the Protokoll nor in the list of questions played.

### Read aloud, then the time

With a time set, choose once when it starts (owner, 2026-12-21): in the
list of the field Zeit, or beside the time of the Zufallsquiz. The choice
holds for both and stays after a restart.

- sofort: the time runs from the start of the round.
- nach dem Vorlesen: the round opens without a clock. Everyone can answer
  already; read the question aloud, then tap "Zeit starten", the one amber
  button in Jetzt, or press the Großer Knopf of the Presenter-Buzzer.
  "Schließen" ends the round without the time.

A Schnellrunde always has its time from the start, because there the first
press counts: read the question first, then start the round. Rounds of the
console keep the time the console gives them.

### When everybody has answered

A round of the hub's own closes by itself once every buzzer in reach has
answered (owner, 2026-12-21, as at the laptop). Jetzt counts down: "Alle
haben geantwortet, schließt in 3 s". Until then answers can still change,
and each change starts the 3 s again. "Offen lassen" keeps the round open
until you close it; a round opened again stays open as well. A Zufallsfrage
waits closed for "Auflösen".

It does not count down in Melden, in a Pause, in the Proberunde, and while
the time waits for "Zeit starten".

### Stimmen verteilen

An Abstimmung where every person has 3 votes and puts them on the
answers, several on one answer too (owner, 2026-12-19, round type `votes`,
see [usb-link.md](usb-link.md)). The hub starts it from the tile Frage
with Richtige Antworten 0 and Stimmen 3; the number is fixed at the hub,
the console and the [Buzzer API](buzzer-api/rounds.md) take 2 to 6.

- The round's line reads "ABSTIMMUNG 3 Stimmen", the line below "20 von 27
  Stimmen vergeben": the votes cast of all there are. The ring counts the
  persons with one vote or more.
- Each Antwortfeld counts the votes on it, and each vote is a figure in
  it: two votes on Up put the figure there twice. The strip keeps those
  without a vote.
- Anonymous, the fields show counts only, every 5 s and only once 3
  persons changed their votes since the counts shown, so the counts never
  show one person's votes. A [Tutor-Hub](#at-the-tutor-hub) gets the counts the
  main hub shows. The ring shows them in the answers' colours against all
  votes there are.
- Closed, the Ergebnisbalken count votes, the figures stand in them once
  per vote, the share is of all votes cast.
- Devices of an older firmware (capability `votes` missing, see
  [compatibility.md](compatibility.md)) sit the round out; the line above
  the buttons names them ("Nicht dabei, alte Firmware: Wal").
- Zuletzt reads "22 Stimmen"; the steps in Ablauf and Nochmal keep the
  votes ("Abstimmung, 3 Stimmen").
- The [session log](#session-log) writes "Abstimmung (4), 3 Stimmen" as the
  kind and "Hoch 9 | Rechts 6 | Runter 3 | Links 4 (22 von 27 Stimmen)" as
  the result.

### Ablauf: the Zeitstrahl

Ablauf plans what comes next (owner, 2026-12-15, 2026-12-19): a Zeitstrahl
from left to right, with Zufallsfragen from the SD card and the hub's own
rounds mixed.

- Every card carries the symbol of its kind of round (owner, 2026-12-19):
  a speech bubble for a Frage asked at the hub, its dots the answers in the
  keys' colours; a die for a Zufallsfrage; bars for a Skala; a button for
  Hot Button; a hand for Melden. What has a right answer (Quizfrage,
  Zufallsfrage) carries a green tick, Stimmen verteilen a badge with three
  dots. The same symbols stand in Zuletzt and on the tiles of "Aktion
  wählen".
- Left of the Jetzt-Marke stand the past rounds of the session as small
  cards: their symbol and their result ("5/9" right, or how many answered).
  On the Marke stands the round running now as a card in Jetzt's blue: its
  symbol, its name and its steps Gestellt, Zu and, for a Quizfrage,
  Aufgelöst; a tap on it makes Jetzt groß. Right of the Marke come the
  planned steps as cards, the next one first.
- Schmal, Ablauf shows Play and right of it the Marke and the next cards.
  Groß, the cards grow; the next Zufallsfrage shows its category and its
  text, only on the hub, with "Überspringen", which draws another one. A
  swipe sideways or the arrows under the Zeitstrahl page it.
- "+ Zufallsfrage" puts a question from the allowed categories at the end;
  the box beside Play names them with the level, its pencil changes them.
  The hub draws the question once it is the next card. "+ Eigene Frage"
  opens the tiles of "Aktion wählen" titled "In den Ablauf" and puts the
  round at the end. The "+" right of the Marke puts a card in as the next
  one (sheet "Als Nächstes").
- A tap on a planned card picks it: "Früher", "Später" and "Entfernen"
  move it or take it out, "Als Nächstes" makes it the next one. Where a
  card left, "Rückgängig" stands for 5 s and puts it back at its place with
  its settings (owner, 2026-12-19); any other change of the list ends it. "Ändern"
  opens its sheet ("Karte ändern", "Karte 2 von 4") and replaces it in its
  place. A tap on a past round shows its result with "Nochmal als
  Nächstes" (a Zufallsfrage: "Zufallsfrage als Nächstes"), which plans the
  same round again as the next card, and "Korrigieren" ([Correct a past
  round](#correct-a-past-round)).
- The sheet of a card is grey with a grey frame, the tiles' buttons white
  ("… anhängen", "… als Nächstes", "… übernehmen"); the sheet of "Aktion
  wählen" in Jetzt keeps the amber, so a planned card never looks like the
  round running. Its first line holds the card's own Anonym, Zeit and
  Auflösung, each "wie vorher" until set; a tap opens the same list as the
  settings line in Jetzt, tagged "FÜR DIESE KARTE", with "Wie vorher"
  first (owner, 2026-12-19).
  A card names its set values in the accent (schmal an accent dot). When it
  starts, its set values become the settings line's values, and the fields
  they changed carry a frame in the accent while its round shows; values
  "wie vorher" take the settings line as it stands then, so a change in
  Jetzt holds for every later card "wie vorher".
- Play starts the next card ([Play](#play)), which flies into Jetzt and
  becomes the card on the Marke. A step starts only between rounds; the
  settings line applies to it as to "Aktion wählen".
- In a running Zufallsquiz the cards come first; after them the quiz goes
  on with its next question. A Zufallsfrage of the list outside the quiz
  asks that one question; "Weiter" after it goes back to the session.
- The list lives on the main hub and empties when the session ends or a
  laptop takes over. Its Tutor-Hubs show and change the same list ([At the
  tutor hub](#at-the-tutor-hub)).
- A card changed at a Tutor-Hub says so once it is picked: "zuletzt" and that
  hub's name at the top right of Ablauf.

### With a console

With a laptop the Ablauf is the console's (#593): the Zeitstrahl shows the
same cards as the Pult, the running one on the Jetzt-Marke. Every change
tapped here goes to the console, which decides and sends its list back. The
hub shows only the buttons the console offers for a card.

- A card names the category and the keyword of its question ("Erdkunde:
  Inseln"), never the question. Behind the last card stands how many more
  come ("und 4 weitere") or that Zufallsfragen follow.
- A tap picks a card: "Früher", "Später", "Entfernen" and "Überspringen".
  "Öffnen" opens it with the whole question and its answers, without the
  solution. There "Andere Frage" takes another one of the same category,
  "Kategorie" and "Art der Frage" change it. Read a question here with the
  hub turned away from the players.
- "+ Zufallsfrage" adds a question from the categories allowed in the
  console. "+ Anderes" opens "In den Ablauf": a Zufallsfrage, one from a
  chosen category, a Minispiel, a Zwischenstand or a Pause. Both put it where
  the console finds the place. The "+" on the Marke puts it in as the next
  card, the "+" behind the picked card right after that one. The console says
  where something can go in; elsewhere the "+" is missing.
- Where a card was taken out, "Rückgängig" brings it back.
- A change shows as waiting: its card turns grey and "wartet auf Konsole"
  stands at the top right. If the console refuses it, its reason stands there
  for 4 s. After 3 s without an answer the card gets its colour back and
  "Konsole antwortet nicht" stands there.
- While nothing can be changed, a line says why, for example while a
  presentation leads.
- "Zurück" and "Weiter" step the console as before; "Konsole" beside them
  opens the console's settings ([Settings of the
  console](#settings-of-the-console)).
- A Tutor-Hub shows the same list and changes it the same way. The log of the
  session on the laptop names the hub where a change was made.

The lines on the cable: [usb-link.md](usb-link.md#the-clients-ablauf).

### Play

Play, the button at the bottom left of Ablauf (owner, 2026-12-19; at the
bottom right in [Querformat](#querformat)), takes the one step that leads
on, schmal and groß at the same place: "Stellen"
for the next card, "Schließen" for an open round, "Auflösen" once a right
answer is tapped, "Weiter" after a round. It is amber with its word below
when it has a step, grey without one (a Quizfrage without a tapped right
answer, nothing planned, "Zeit starten" due in Jetzt). The card it acts on carries the accent's frame:
the round on the Marke until it is done, then the next card. Jetzt keeps
the same buttons as options in their frame. A Presenter-Buzzer's big key
does what Play does, and Play carries the key's mark. Play shows in the
hub's own session, on its Tutor-Hubs too; with a laptop Jetzt keeps the amber
button.

The buzzers never show counts while a round runs: each shows its own
choice and the time. The hubs alone get the counts and the ticked answer;
the buzzers learn the right answer only with the Auflösung An alle.

The hub counts its rounds 1, 2, 3 in the session. It stores the session:
after a restart it continues the same session, the devices come back with
their numbers and the rounds go on counting. When within a minute after
the restart no device of the session comes back and no console sends it,
the hub ends the session and closes its folder in the session log (owner,
2026-12-08).

### Correct a past round

Pick a past round in Ablauf: how it went stands below, and a tap on it
opens the round as its result (owner, 2026-12-21): the question where the
hub or the log has one, the answers as bars with count and share like the
live result, the right ones framed in green, a Skala with its distribution
and average, a Schnellrunde with who pressed in their order. "Anonym, nur
Summen" marks an anonymous round. "Korrigieren", there and in Ablauf, opens
the sheet that changes it (#589, [glossary](glossary.md#corrections)). The
hub keeps the newest 24 rounds of the session.

- A round with a right answer: tap the answers that were right, one or
  more; the result counts along. "Korrigieren" takes them over, with none
  tapped "Auflösung zurücknehmen".
- A Schnellrunde: tap a player, then "Ja" or "Nein", or "Urteil zurück".
  One player wins the round: the winner before has no Urteil any more.
- "Streichen": the round counts nowhere. Its card stays, crossed out by a
  line, and so does its row in the log. "Streichen zurücknehmen" lets it
  count again; correct a struck round after that.

The points count the round again at once, and the [session
log](#session-log) gets a row. The buzzers show nothing of it: they show
the round running now. An anonymous round counts in its sums only.

With a laptop and on a Tutor-Hub without the list, Ablauf groß has the
button "Gespielte Runden", which lists the same rounds; each opens its
result first.

### After the session

When a session of this hub ends, at the hub, at the Presenter-Buzzer or on
the laptop, the hub shows the page "Sitzung beendet" (owner, 2026-12-21):

- how long it was, how many Teilnehmende and how many rounds
- the Endstand once a Quizfrage was resolved: places 1 to 3 with everybody
  who shares them, a tap shows all of them page by page. An anonymous device
  stands there as "Anonym". After a session the laptop led it is titled
  "Richtige Antworten", since the console may count its own points; after a
  restart of the hub in the session "Seit dem Neustart".
- what the SD card has of it: all rounds, not all of them, or nothing. Without
  an SD card the rounds and the Endstand stay to look at.
- "Runden ansehen" opens its Gespielte Runden, "Mitnehmen" brings the result
  to a laptop ([Take a result along](#take-a-result-along))
- "Behalten oder löschen?": "Behalten" and the cross keep the session and
  close the page. "Löschen" asks once and says what goes: the session, its
  log and its released result; its questions from the catalog count as not
  played again.
- "Neue Sitzung" starts the next one with the same group; with a console on
  the cable the console starts it.

A session without a round shows no page. In Einstellungen, at the keyboard
and while a device is taken in the page waits until that is closed. The next
session closes it. Until then "Letzte Sitzung" in Jetzt
opens it again. The Endstand is in the hub's memory only: the log names
nobody, so a saved session in Protokoll has its rounds and no Endstand.

A Tutor-Hub says "Sitzung beendet" and names the main hub that has the
result.

### Melden

Melden (owner, 2026-12-15) is raising hands in a normal lesson: start it
as a round ("Aktion wählen", Hot Button, Melden), and it stays open until
the next round.

- A player raises the hand with the big button. The ring turns white,
  then yellow once the hub has it; the next in line also lights the
  column yellow. Holding the centre key for 1 s puts the hand down; raised
  again, it goes to the end of the line.
- The hub lists the hands in line with how long each waits; the next one
  is marked in amber. Tap a hand to call that player on ("Drannehmen"):
  the hand goes down, the player's buzzer shows green, and the row "DRAN"
  names the player until "Fertig". The others keep their places.
- "Alle runter" takes every hand down and goes on with Melden; "Beenden"
  ends it, the buzzers go blank.
- The Presenter-Buzzer's Buzz calls on the next in line, the centre key
  ends Melden.
- The session log has one row for it: how many hands went up, and whom
  the hub called on after how many seconds.

With a laptop the console starts Melden and calls players on; the hub
shows the line.

### Help key

The help key (owner, 2026-12-15, #603) reports a problem or an emergency
from any device, in a session or outside one: on the Buzzerboard Rev 2
the small round side key at the bottom edge (R1, red with a yellow
collar), on Rev 1 Up and Down held together for 2 s. The device's ring
blinks amber twice; a second press within 10 s makes no new call. "Zeichen
erklärt" in Alle Geräte shows the key and both ways.

Every hub in reach shows "Wal braucht Hilfe" in red over the device strip,
on every page, until someone taps it; more calls wait behind it ("+1"),
the oldest first. The call names the device even when it plays
anonymously: it is no answer. The [technical log](#technical-log) writes
a row `problem` for each call and the device's events of the last 60 s
([Event memory](techlog.md#event-memory)), and a console gets it as an
[`input`](buzzer-api/events.md#input) of type `help`. R1 is never a game
key.

For a spontaneous session without prepared questions, ask the question
aloud or write the answers on the board and pick the matching round: Ja /
Nein for a vote, Schnellrunde for buzzing, 3 or 4 answers for a question with
options. The answers sit on the cross in the answer colours: up green, right
blue, down red, left yellow.

## Groups on the SD card

Pick a group before a session, for example one per school class, so that
each group gets every question once. Groups are folders in `/gruppen` on the
card and can sit inside each other, up to four levels deep:

```
/fragen/                                   the catalog (top level)
/kennenlernen/workshop-fragen.json         the Kennenlernfragen, for every group
/sitzungen/<Sitzung>/                      sessions without a group
/gruppen/Schule/fragen/                    the school's own questions
/gruppen/Schule/sitzungen/<Sitzung>/       sessions of the whole school
/gruppen/Schule/5A/fragen/                 the class's own questions
/gruppen/Schule/5A/sitzungen/<Sitzung>/    the class's sessions
/gruppen/Schule/5B/...
```

- Tap the "Gruppe" line in Jetzt before "Sitzung starten" and
  pick a level. "Ohne Gruppe" is the top level. The group holds for the
  next session and its log.
- In a session the hub leads, the "Gruppe" line on "Erlaubte Kategorien"
  (pencil in Ablauf, or of "Zufallsfrage") picks another group (owner,
  2026-12-15): the session's folder with its log and played list moves to
  that group's `sitzungen`, and the questions the group played count from
  then on. Making, renaming and deleting groups stay outside a session.
- "Neue Gruppe" asks for a name on the keyboard and where the group goes:
  "Oberste Ebene" or inside the picked group. The new group is picked at
  once.
- The pencil of a group opens its sheet; the pick stays as it is:
  - Name: rename it; its sessions, questions and subgroups stay in it.
  - Protokoll: how many sessions, the newest one's day; opens the list
    "Protokoll" of this group ([Session log](#session-log)).
  - Untergruppen: the groups inside it; the plus makes one there.
  - Eigene Fragen: the files in its own `fragen` folder.
  - Gruppe löschen: deletes it with its sessions; when it was picked, the
    level above is picked. Delete its subgroups first. A group with files
    in its own `fragen` folder is deleted on a computer.
- Names: up to 31 characters, without `/ \ : * ? " < > |`, not `fragen` or
  `sitzungen`, and different from the groups beside it. The keyboard names
  the reason in the field when a name cannot be taken.
- The hub stays on the picked level after a restart. Groups change only
  between sessions: a session that starts closes their sheets.
- A level plays the questions in its own `fragen` folder and in the `fragen`
  folders of every level above it: 5A plays the catalog, the school's
  questions and its own.
- A question counts as played at a level when a session of that level, of a
  level above it or of a level below it asked it. A meeting of the whole
  school ("Schule") gets no question that 5A or 5B has seen; 5A gets none that
  the school asked; 5B still gets the questions only 5A played. "Ohne Gruppe"
  counts every session on the card.
- Delete a session (at the hub or its folder on a computer) to bring its
  questions back, for example after a test session.
- "Ergebnisse löschen" ([Hand the kit on](#hand-the-kit-on)) keeps what each
  group has played: `gespielt.txt` in the level's folder (at the top level in
  the card's top folder) takes over the lists of the deleted sessions, one
  line per question asked, as in a session's own list, without persons or
  answers. "Gruppen löschen" and "Fragen freigeben" bring the questions back.
- "Fragen freigeben" on a played-out category brings its questions back at the
  picked level only, also after a restart: `vonvorn.txt` in the level's
  folder (at the top level in the card's top folder) holds one line
  `<hash> <plays>` per question, the plays it forgives. A question asked
  again after that counts as played. The sessions and their logs stay.
- Questions a console asks count the same way when the console sends them
  to the hub (`hub question`, see [usb-link.md](usb-link.md)).

## Session log

The hub writes every session to the SD card, one folder per session in the
`sitzungen` folder of the picked level, named by date, mode and content:

```
sitzungen/2026-12-06 1432 Direkt, 8 Teilnehmende, 29 min, 12 Runden/
    protokoll.csv
    gespielt.txt
```

The name grows with the session (participants, minutes, rounds) and names
the mode: Direkt for a session the hub leads, else the mode of the program
that led it (Präsentation, Showtime, API). Folders from before the mode say
"Standalone-Sitzung" or "Konsolen-Sitzung"; the hub lists them as Direkt and
Showtime. A second session with the same
name gets " (2)" at the end. The date comes from the clock the
hub has ([Date and time](#date-and-time)); without one the name starts with
"Ohne Datum" and a running number instead of the date.

`protokoll.csv` holds one row per round (semicolon-separated, opens in Excel
or Numbers): time, minute in the session, round, kind, anonymous, present,
answered, the result (the count per direction, the scale's average, or who
buzzed and the verdict), the right answer and how many had it. A question
from the catalog adds its id, category, question, answers by direction and
solution. Every given answer counts (owner, 2026-12-15): a device that
answered and then went out of reach stays in "present" and "answered", so
right, wrong and without an answer add up to "present", on the screen
("8 von 9") and in the log. Anonymous devices appear as "anonym"; the log
holds sums, never who answered what.

The last four columns follow the rule for corrections (`docs/glossary.md`,
"Corrections", #589). "Eintrag" says "Runde" for a round's first row. Each
later change of its result (another right answer, the Auflösung taken back,
another verdict, new answers after the round opened again) adds a row
"Korrektur" with the round's number and the new values, Streichen a row
"Gestrichen" and taking it back a row "Streichen zurückgenommen"; no row is changed
or deleted. Read the last row of each round; a round whose last row says
"Gestrichen" counts nowhere. "Geändert" is the time of the correction, "Vorher"
the value it replaces (the right answer, or else the result; "keine" when
there was none), "Quelle" where the result came from: `hub` (the hub's
screen), `teacher` (its Presenter-Buzzer), `tutor` (a Tutor-Hub), `console` (the
console in Präsentation and Showtime) or `api` (a program in API).

[Feedback](room-games.md#feedback) that ends with "Beenden und speichern" has
a folder of its own, "2026-12-22 1418 Feedback, 14 Rückmeldungen", also
beside a running session. Its protokoll.csv has one row: Art "Feedback",
Ergebnis "Rot 2 | Gelb 1 | Grün 11".

`gespielt.txt` lists the session's catalog questions and Kennenlernfragen,
one hash of the round id per line.

"Protokoll" (owner, 2026-12-16, #622; before "Ergebnisse löschen") opens the
saved sessions: in Jetzt outside a session for the picked group,
in a group's sheet for that group. The list shows the group (from the
zone Jetzt with a pencil to pick another one, and the list follows),
then the sessions newest first, three a page, with date, rounds, people,
minutes and mode, in Hochformat also the catalog questions each played. A
tap on a session opens its "Gespielte Runden" (#589): the newest 64 rounds
as the log's last rows have them. A round opens as its result, with the
question and the answers' texts from the log; "Korrigieren" changes it as in
the session ([Correct a past round](#correct-a-past-round)): other right
answers count again from the sums in the log, "Streichen" and "Streichen zurücknehmen" work for every
round, each adds its row to this protokoll.csv. The log holds no answers of
single persons, so a saved Schnellrunde shows its result as text and can
only be struck. A session that starts closes the sheet. Only the bin
deletes a session, after a confirmation, with its folder and its released
result; its questions count as not played again. The hub lists the newest 64; the last page names
the older ones ("Dazu 12 ältere, nur am Laptop."). "So kommst du an die
Auswertung" at the foot opens the sheet "Auswertung": how the hub writes the
log, where the group's folder lies on the card, and how a computer gets it
(the card in a card reader; on the S3 hub "An Laptop", with the button when
a computer is on the cable). If the ESP32-S3 hub's card is on the laptop as a drive, eject
it there before the session, so the hub can write to the card.

### Take a result along

"Mitnehmen" (owner, 2026-12-21), below the Gespielte Runden of a saved
session and on "Sitzung beendet", goes one step after the other by itself:

1. It releases the result (owner, 2026-12-12): `protokoll.csv` is copied to
   `/ergebnisse/<Sitzung>/protokoll.csv`, the folder a laptop finds also on a
   [card with two parts](#sd-card-with-two-parts). It is the same table, so it
   holds sums, not who chose what.
2. On the ESP32-S3 hub it says "Laptop per USB anstecken" until a laptop is on
   the cable, then gives it the SD card as with "An Laptop" ([USB
   drive](#usb-drive-esp32-s3-hub)) and shows folder and file. With a card with
   one part it asks once before, as "An Laptop" does. The ESP32-C5 hub has no
   USB drive: it says to put the card into a card reader and shows the same
   folder; tap "SD-Karte steckt wieder" afterwards.
3. Once the hub has the card again it asks "Behalten oder löschen?".

A green check marks a released session in the list. A correction after that
turns it amber at once, since the copy is older than the log: "Mitnehmen"
releases the session again and replaces the copy. "Freigabe zurücknehmen"
beside "Mitnehmen" deletes the copy.

When a row cannot be written, the header shows SD! and the hub tries again
every 5 seconds; after the first failure it mounts the card again. A card
put in while the hub runs: Info, "SD neu einlesen".

### Battery of the devices

Each device row shows the battery: on battery the percent and the runtime
left ("35 min", "3:20 h"); on a cable "LÄDT" while current flows into the
battery and "VOLL" without it (the same rule as on the devices: at least
20 mA; right after plugging in, until the device's next report, its
charger's own state), "USB-MODE" with a computer on its data lines. "!" marks a device that will not last as long as the
event still runs, or whose cell holds clearly less than the others'.

Geräte shows the device that runs out first in the tile "Akku" ("Rose
1:29 h"). Jetzt warns in amber once a device has less than 90 min
left, or a need set below does not last ("Rose hält noch 1:12 h"). Tapping
either opens the sheet "Akku":

- **Wie lange läuft es noch?**: 1 h, 2 h, 4 h, 8 h, 1 Tag or Offen. The
  hub then names the devices that fall short and marks them with "!". The
  hub keeps the choice, also over a restart: Ladeziel nach Einsatzzeit
  charges by it ([Settings for all devices](#settings-for-all-devices)).
- **Nachladen**: "Leuchten lassen" makes the 1 to 10 devices that run out
  first blink for 60 s, also in a session, and the sheet names them. Bring
  them for charging and hand out charged ones.
- **Ladeziel für alle**: "80 %" or "Voll" for every device outside a
  session, with how long the weakest one lasts on a full charge. With a
  need beyond the 80 % runtime the hub highlights "Voll". It sets the
  standard Ladeziel of Alle bedienen.

A device with "!" offers power saving on its card: first the gentle level
(at most 2 % brightness, dimming 30 s after a round, a relay for others
only without another way), the strong one (its LED strip also off while
dimmed) only when the gentle one does not reach the need.

## Settings menu

Every setting of the hub looks the same (owner, 2026-12-16): a line of
fields under the title, each with its name above and its value below and a
small triangle when it opens a list. A value away from the standard
stands in amber; a lock in the triangle's place says it waits for the end
of the session. A tap opens the field's list under the line, over the
page: the setting's name, a tag that says what it holds for ("FÜR SITZUNG
A" in the room's colour, "FÜR ALLE GERÄTE", "FÜR WAL"), one sentence on what
it says, then its choices, each with what it means, or its steps with − and
+ over a scale, and at the foot when it takes effect. A choice closes the
list; steps keep it open for a few taps. A tap beside the list closes it.
The settings line of Jetzt, the standards of Alle bedienen and the fields of
a device under Mehr use it.

## Settings for all devices

Alle bedienen (Alle Geräte with no device picked, then "Alle bedienen")
starts with four fields (owner, 2026-12-16; Vibration since 2026-12-21),
the standards for every device. In Querformat they stand in one line, in
Hochformat two by two: Lautstärke and Vibration above, Helligkeit and
Ladeziel below.

- **Lautstärke**: 0 (stumm) to 10, from the factory 2. Only Bauart V2 has a
  piezo.
- **Vibration**: Aus, Leicht, Mittel or Stark, from the factory Mittel
  ([Vibration](vibration.md)). Only Bauart V2 has a Vibrationsmotor; the
  hub sends the level only to devices that report it.
- **Helligkeit**: the steps of Hoch and Runter at the device, from the
  factory 4 %.
- **Ladeziel**: 80 % (spares the batteries), Voll, or Nach Einsatzzeit:
  the hub picks 80 % or Voll for each device. A device gets 80 % when a
  charge to 80 % lasts the time set under Akku ("Wie lange läuft es
  noch?") with a reserve of 20 %, else Voll; without that time all charge
  full. A device whose runtime the hub has not learned yet counts with
  4500 mAh (HubEnergy) (owner, 2026-12-16, option A).

A standard goes to every device in reach at once and the devices store it.
The hub keeps it, also over a restart, and gives it once to every device it
hears later; a device that still reports another value gets it again, at
most three times. Devices take a new Ladeziel only outside a session;
parked ones keep their brightness. Each hub serves only the standards set
on it.

Mehr on a device's card has the same four fields for that device alone,
with the values it reports. It keeps such a value until the next standard
of that kind: "An alle muss ja überschreiben" (owner, 2026-12-16). Nach
Einsatzzeit leaves a device with a Ladeziel of its own alone.

The devices report their volume and brightness to the hub (owner,
2026-12-17), and their vibration level (2026-12-21), in their status
outside a session and in the session's status, at once when they change,
also when Hoch and Runter or R2 at the device changed the brightness. Until
a device reported, its fields show "–"; Vibration shows "–" for a device
without the motor and for an older firmware.

## Technical log

Every hub also writes a technical log to the SD card, one file per day in
`/technik/`: per device and minute the battery, current, consumption,
reception and mesh way, the latency of the presses per mesh depth, and
events such as restarts, crashes, update errors and devices that went
missing. It holds no answers. [Technical log](techlog.md) lists the columns and how the
hub estimates the runtime left; `tools/techlog/techlog.py` turns the files
into a forecast per use case. "Ergebnisse löschen" deletes these files too.

## Quiz at the hub

Without a laptop the hub plays questions from the quiz console's catalog,
one after the other until you stop. With the console connected the console
runs its quizzes, and the hub hides the quiz mode.

1. Copy the folder `fragen` of the quiz console into the top folder of the
   SD card (`/fragen` with its `.json` files) and switch the hub on. Put a
   group's own questions (same format) into the group's `fragen` folder.
2. In a session tap "Aktion wählen", then the pencil of "Zufallsfrage":
   the sheet "Zufallsquiz" picks the level and a category and starts the
   quiz. "Zufallsfrage" itself asks one question from the categories picked
   last. Without questions on the SD card the sheet says so and names the
   way to own questions. "Alle Kategorien" mixes every
   category except the IT specialist ones and skips the last three
   categories asked.
3. Between two questions the hub shows the question it offers next with
   its answers around the ring as the question will show them, the ring
   counting who is there, how many questions are still open, and the time per
   question (ohne, 15 s, 30 s or 60 s; it applies to every question until
   changed and runs out by closing the question). With a time, "nach
   Vorlesen" beside it (in Querformat "Vorlesen") starts it with "Zeit
   starten" ([Read aloud, then the time](#read-aloud-then-the-time)). With
   Anonym on, "Anonym" or "Hardware-anonym" stands above the question.
   "Überspringen" offers
   another one, "Frage stellen" asks it. A new session first opens the
   login: players press a key.
4. The hub shows the question and its answers as a choice round does
   (owner, 2026-12-17): the ring in the middle counts who has answered or
   shows the time left, and each answer has its Antwortfeld at its
   direction and colour (up green, right blue, down red, left yellow) with
   its text, to read out or to draw on the board, and its count. The
   figures of those who chose it line up in it: up and down span the width,
   the figures beside the answer, then in rows; right and left stand beside
   the ring with the answer below the key and the figures below it; "+3" in
   the last place when they do not fit. Anonymous rounds show counts only.
   Jetzt names it "ZUFALLSFRAGE" with its category and counts it with the
   other rounds ("Runde 3"); its one button is "Auflösen" (owner,
   2026-12-19). "Zufallsquiz beenden" sits on the sheet "Sitzung" only.
5. "Auflösen" closes the question and shows the right answer in green with
   its figures, the others fainter, the ring with how many were right, and
   the solution. Below it the hub shows the question it offers next, its
   category and text, only on the hub (owner, 2026-12-15); "Überspringen"
   offers another one, "Weiter" asks it, or starts the next step of the
   flow in Ablauf. "Sitzung" opens the sheet of that name, where
   "Zufallsquiz beenden" ends the quiz mode and keeps the session. A round
   of the hub's own in between ("Aktion wählen" or the flow) keeps the
   quiz; "Weiter" after it goes on with the next question. The teacher
   device runs the same steps, see "Presenter-Buzzer".

Ablauf steers the quiz while it runs ([Ablauf: the Zeitstrahl](#ablauf-the-zeitstrahl)):
the pencil in the box under "+ Zufallsfrage" picks the category and level
the next questions come from; the question asked now stays. Without planned
cards the next card shows the question offered next with "Überspringen";
Play asks it. While a question runs, it is the card on the Jetzt-Marke;
Jetzt leads it.

A question counts as played once it was asked and closed. A question
offered and passed over, or taken back while open, stays open.

| Level | Questions |
|---|---|
| Kinder | only questions marked `"kinder": true` |
| Jugend | for 12 to 16 years (owner, 2026-12-21): only questions marked `"jugend": true`; a question may carry both marks |
| Normal | all |
| Hardcore | `"schwierigkeit": "schwer"` |

The level switch stays on the question page and applies from the next
question. The number in a category counts the questions not yet played at
this level; a grey category has none at this level ("Grau: Kategorie ohne
Kinderfragen."). With a catalog from before the mark, Jugend says "Auf
dieser SD-Karte sind keine Jugendfragen.": copy the current `fragen`
folder. A name too long for its cell takes the small type.

The hub plays the mechanics `quiz`, `wahr-falsch` and `schaetzen` of the
levels (`stufe`) `familie` and `standard`, without the themes religion,
politik, drogen and sex and without questions that carry an end date
(`gueltig_bis`).

Bonus (owner, 2026-12-12): a category whose questions carry any other level
is listed below the regular ones under "Bonus" with the note "Vorsicht,
nicht für jede Zielgruppe". Each one is off until you tap it; then it shows
"an" and its questions count, themes included. Tap a switched-on category
to take its questions, tap "an" to switch it off. "Alle Kategorien" never
takes Bonus questions, except those of the level `albern` once their
category is on. At the levels Kinder and Jugend the Bonus categories are
locked, and every one is off again after the hub starts and when a session ends. The
catalog keeps each category either regular or Bonus.

Every question comes once per group (see "Groups on the SD card"). The hub
notes each question in the session's `gespielt.txt`, so this holds after a
restart, for a new copy of the catalog and after "Ergebnisse löschen". When a category is played out,
tap it (or "Fragen freigeben" on the question page): after a confirmation that names
the group and the count, its questions come again in the picked group, also
after a restart. Tapped in the category list, the quiz then starts. To bring back the questions of one session, delete the
session in the group's sheet (see "Groups on the SD card").

### Kennenlernfragen

Questions for workshops and new groups (owner, 2026-12-21): about opinions
and the people in the room, none with a right answer and none with points.
They come from a file of their own, so the Zufallsquiz never draws one.

1. Copy the folder `kennenlernen` with `workshop-fragen.json` into the top
   folder of the SD card, beside `fragen`.
2. In a session tap "Aktion wählen" and "Kennenlernfrage". The sheet
   "Kennenlernfragen" picks the Anlass (Arbeit, Jugend, Freizeit; the hub
   keeps the last one) and a Kategorie or "Alle", each with the number of
   questions this group has not had yet.
3. The sheet shows the question before anyone else sees it: its text, its
   answers with their keys or its Skala with the Pole, and whether it runs
   anonym. "Andere Frage" draws another one, "Stellen" asks it.
4. Jetzt shows the question with what comes in: Ja / Nein as fields around
   the ring, 3 and 4 Antworten as rows with their text, who chose them and
   their share as a bar, a Skala with its columns between the Pole and the
   average. The same picture stays as the result.
5. "Nächste Frage" opens the sheet again, "Weiter" leads on as after every
   round. After an estimate ("Was schätzt ihr: Wie viele hier …?") the hub
   shows the Anschlussfrage, which asks everyone themselves:
   "Anschlussfrage" asks it, on the Presenter-Buzzer the Großer Knopf;
   "Fertig" goes on without it.

A question the file marks as anonymous runs Anonym; the settings line can
make every question anonymous. Zeit and Töne hold as for other rounds. The
round counts in "Runde n" and stands in the Protokoll with its text, on a
Skala with its Pole; a Tutor-Hub shows it with the counts and without the
text.

A question counts as played once it was asked and closed, per group like
the catalog's (see "Groups on the SD card"). Once an Anlass and Kategorie is
through, its questions come again by themselves.

The file is one `buzzer-library/0` (up to 1 MB and 2048 entries). The hub
reads the entries with the mechanics `meinung` (a Skala from `round.min` to
`round.max`, `pole` its two ends), `raum` (Ja / Nein) and `minderheit` (2 to
4 `round.answers`). `unterkategorie` is the Kategorie, `anlass` lists
`arbeit`, `jugend` and `freizeit`, `round.anonymous` makes it anonymous and
`danach` names the `round.id` of the Anschlussfrage.

### At the laptop

With the console connected (owner, 2026-12-08), Jetzt says "Laptop
verbunden": the console on the laptop starts its session. "Sitzung am Hub"
and "Quiz am Hub" start one at the hub anyway, for example with the laptop
only as a power supply. While that session runs:

- the hub leads it as without a laptop; Jetzt says "Der Laptop wartet, bis
  du hier beendest."
- the console's commands for the game answer `hub_local`, and the game's
  lines stay off the cable ([usb-link.md](usb-link.md), "The hub's own
  session")
- "Sitzung beenden" at the hub ends it. The console then takes the cable
  again with its own session, if it has one, and opens login for the
  devices.

A session the hub started keeps this after a restart of the hub.

"Sitzung beenden" at the hub also ends a session the console started, and
the hub keeps that end: a console that was away (cable out, laptop asleep)
ends the session when it comes back instead of opening it again.

Einstellungen names the program on the cable and offers "Trennen": the cable
stays closed for 60 seconds, for example when a forgotten program on the
laptop holds it. Close that program on the laptop within that time.

When the hub and the program on the laptop do not fit, the hub says which one
is older: "Hub ist älter als das Programm auf dem Laptop. Update:
Einstellungen, Firmware." or "Das Programm auf dem Laptop ist älter als der
Hub. Aktualisiere es am Laptop." The line stands on the page with the laptop
and in Einstellungen under the program's name, for two minutes more when the
program closes the link because of it. Nothing waits for it
([USB link](usb-link.md#which-part-is-older)).

When the laptop leaves a session of the console's (owner, 2026-12-11: cable
out, console or bridge closed, 10 s without a line), every page shows
"Laptop getrennt" with the seconds left on a ring. The hub ends the session
after 30 s. "Offen halten" keeps it: the hub leads it until the laptop is
back. "Sofort beenden" ends it at once. A laptop that comes back within the
30 s takes the session again.

### Settings of the console

A console that publishes its settings (owner, 2026-12-10, for example
whether players vote for topics) shows them at the hub:

- The header shows three sliders in place of "LAPTOP": a tap opens the
  settings on every page. In Jetzt without a session the line
  "KONSOLE" does the same.
- Each setting is a row with its name and value: a switch, or minus and plus
  for a number, or arrows for a choice. Six rows fit on a page; with more,
  the arrows below turn the pages.
- A tap sends the new value to the console. The value stays grey until the
  console takes it; if it does not, the console's value comes back after
  3 s.
- A small "i" after a name says the console explains the setting: a tap on
  the name shows the explanation with the setting.
- Settings the console pins (for example Drehen) show in Jetzt
  during a session too, beside "Anonym"; a tap there opens the explanation
  with the setting.

The hub shows what the console names and stores none of it; the console
keeps its settings. Without the console on the cable, the settings are gone
from the hub ([usb-link.md](usb-link.md), "Settings of the client").

### Set up the network

The devices take the hub's messages only with the same network key
([protocol.md](protocol.md)). Without a key the header says KEIN NETZ and
Jetzt says "Noch kein Funknetz":

1. "Netz einrichten": the hub creates a key and offers it for 10 seconds.
   Every device without a key in radio reach takes it.
2. More devices later: Hub, Funknetz, "Schlüssel verteilen" offers the key
   again for 10 seconds.
3. A device without a key: Geräte, the last tile "Gerät aufnehmen" (also
   at the foot of Alle Geräte). A hub taken in this way shows Mitte and the four
   directions as buttons; tap them in the order the other hub shows.
4. A device that has the key of another network: at a hub of that network
   tap the device, Mehr, "Netz verlassen". It leaves its session, deletes the
   key, the WLAN list this kit's hub gave it, its number and its Presenter role
   and restarts without them; then take it in as in 3. Without that hub, see
   [Buzzers of another hub](#buzzers-of-another-hub).
5. A new key for the whole kit, for example after lending it out (#586):
   Hub, Funknetz, "Neues Netz für alle", outside a session and after a
   confirmation. The hub sends the new key to every device of its network
   in reach, sealed under the current one, for 10 seconds; 11 seconds after
   the start all of them and the hub use it. Devices that were off or out of
   reach keep the old key and show up as another network; take these in as
   [Buzzers of another hub](#buzzers-of-another-hub), hubs over the cable.

When the hub heard another network in the last minute it creates no key of
its own: take it into that network at the other hub with Gerät aufnehmen.
The console does the same with `core offer` over the cable.

### Buzzers of another hub

Buzzers belong to their hub: they carry the key of its network. When that hub
is gone (lost, broken, at another place), another hub takes them in with a hold
of two keys and a tap (owner, 2026-12-22, #586):

1. Switch the old hub off, or go out of its reach.
2. Open "Buzzer eines anderen Hubs" at the new hub. The button is on "Kein
   Buzzer wach", on "Noch kein Funknetz", in Einstellungen > Funknetz and in
   "Gerät aufnehmen".
3. Hold Großer Knopf and Mitte on each buzzer until the Säule is full, 5 s.
4. After half a minute the buzzers appear with their figure and name as
   "sucht einen neuen Hub". "Alle 8 aufnehmen" takes in all of them, a tap on
   one takes in that one. The sheet says how far each one is.

Each buzzer turns green, restarts and is in the list. A hub without a key makes
one with the tap. The WLAN for updates comes from the new hub
([WLAN for updates](#wlan-for-updates)).

What the buzzer shows:

| Light | Meaning |
|---|---|
| Säule fills up white | the keys are held; let go early and nothing happens |
| a white light runs round the ring | it looks for its old hub, about 25 s |
| the ring blinks red twice | the old hub is near: the buzzer stays with it |
| the ring breathes white, the Säule gets shorter | it looks for a new hub, for 5 minutes; hold the keys again for 5 more |
| all green | taken in, it restarts |

- The hold works outside a session, also on the charging cable and on a parked
  buzzer. In a session the same keys leave the session after 3 s, at a
  [Feedback-Buzzer](room-games.md#without-its-hub) they first end Feedback
  after 5 s: let go and hold them again.
- Until a hub has taken the buzzer in, everything stays as it was. Time over,
  switched off, the old hub back: it belongs to the old hub.
- Once it is taken in, its number, its Presenter role, how many people share
  it, parking and the WLAN list of the old hub go, as with "Netz verlassen".
- Buzzers that ask stay with this hub while the sheet or "Gerät aufnehmen" is
  open. With both closed the hub still hears them pass by, and the button says
  "3 Buzzer suchen einen neuen Hub". In a session the hub takes in no buzzers.
- "antwortet nicht": bring the buzzer closer and tap "Noch einmal". When it is
  no longer in the list, hold its keys again.
- A buzzer whose Säule stays dark during the hold has firmware from before. It
  needs its old hub ("Netz verlassen" there) or an update over the cable first.
- A hub with firmware from before takes such a buzzer in with "Gerät aufnehmen"
  and the four directions, one after the other.

The keys at the buzzer are the only lock: whoever has a buzzer in the hand and
a hub of their own can use it, away from its hub. It does not protect against
theft ([Protocol](protocol.md#moving-to-another-hub)). Keep the case in sight
and the buzzers counted.

## Devices

Geräte groß shows every device as a tile (owner, 2026-12-15): its
figure's colour and pictogram, its name, V1 or V2 for its Bauart (board
Rev 1 or Rev 2; left out when the name needs the room), and below the
runtime left, the percent, LÄDT, VOLL or USB, or what is up with it (fehlt,
nicht dabei, geparkt). A low battery or fehlt stands
on a dark ground. Out of reach or outside the session the colour fades; a
teacher's pictogram has a ring; an amber dot marks old firmware. Fourteen
tiles fit on a page; more page with the arrows. In a round a player who
answered stands at its answer in Jetzt and leaves the tiles.

"Alle Geräte", the button at the top of Geräte groß, opens the list of
every device (owner, 2026-12-19), the ones at an answer too: number,
figure, name and battery, sorted by Nr., Name, Farbe, Punkte or Akku (the
buttons at the top). In a round each row is filled in the device's state
(gedrückt, richtig, falsch, nicht erreichbar) and names it. The circle at
the left of a row picks the device, "Alle wählen" picks every one; a pick
shows as the amber frame and circle. One device picked opens its card,
several open "3 Geräte" with Blinken, Licht aus, Licht an, Parken and
Zurückholen for those; with none or all picked the button "Alle bedienen"
opens the actions for every device ([Settings for all
devices](#settings-for-all-devices)). "Gerät aufnehmen" stands at the foot.

Tap a device for its card over the page: its Bauart ("Bauart V2"), state,
role, battery, signal (bars and stark, gut, mittel or schwach, the dBm
small beside the label), firmware and Lage, then its buttons. The cross or
a tap beside the card closes it.

| Button | The device |
|---|---|
| Blinken | blinks yellow for a few seconds |
| Licht aus / Licht an | switches its LEDs off and on |
| Rolle | Teilnehmer:in, Bediener:in or Presenter (the Presenter-Buzzer), and Kind Ja or Nein. Bediener:in and Kind hold for the session; only the main hub sets them, a Tutor-Hub sets the Presenter. Anonymous devices do not operate ([Operators](#operators)) |
| Anonym schalten | plays anonymously in this session |
| Lage | uses the chosen key mapping (hochkant, quer, quer links, liegend), or the round's again ("Lage: wie Runde") |
| Rausnehmen / Reinholen | leaves the session, or joins it without a key press |
| Herholen | shown for a device that plays in another room ("spielt bei Hubi (Gelb)"): after a confirmation it leaves the session there and joins this one ([Rooms](#rooms)) |
| Parken | goes dark, leaves the session and listens only to the hub until it is fetched back, also after a restart |
| Neu starten | restarts |
| Ausschalten | switches off (on battery only; switch it on again at the device) |
| Mehr: Lautstärke, Vibration, Helligkeit, Ladeziel | the fields of Alle bedienen for this device alone, with what it reports ([Settings for all devices](#settings-for-all-devices)) |
| Mehr > Details | runtime, last start and why, free memory, channel, transmit power, mesh hops, firmware; "Ereignisse holen" on a Buzzerboard |
| Mehr > Details > Ereignisse holen | what the device noted about itself, newest first: starts, crashes, battery, its way to the hub, reception, keys pressed (how many, not which), how it was held. The hub also writes it into the [technical log](techlog.md#event-memory). "keine Antwort": out of reach, or firmware from before |
| Mehr > Updates | its version against the newest one the hub knows; Auto-Update An or Aus (Buzzerboards; it fetches new releases while the device rests, on release firmware only). "Weboberfläche: wird nachgeladen": the firmware is in, the device loads its web interface at the next chance |
| Mehr > Ausstattung | its Bauart and board ("V2 (Buzzerboard Rev 2)"); on a Rev 1 board whether side keys are fitted (Bestückt or Nicht bestückt), stored on the device |
| Mehr > Netz verlassen | after a confirmation leaves its session, deletes the network key, the WLAN list from the hub, its number and its Presenter role and restarts without them, for another kit to take it in |
| Strom sparen / Stark sparen | shown with "!": saves power until it charges next, with the runtime it then reaches; "Sparen aus" ends it |

A device is "veraltet" when its firmware is older than the newest version
the hub knows (its own, one a device reports or the one it found, see
[Update over the internet](#update-over-the-internet)) or reports none
("vor 1.0"); its card shows the version. The hub counts itself too. With
outdated devices Alle bedienen and the sheet Firmware show "Alle
aktualisieren": after a confirmation each outdated device and hub fetches
the newest version over WLAN (from its PR for a PR build, else the latest
release) and restarts, three at a time, this hub last. The confirmation
names a single device and mentions the hub only when it is older (#623). It
also names the outdated devices without a WLAN and those with another WLAN
than the hub, and then offers "WLAN einrichten" ([WLAN for
updates](#wlan-for-updates)). Use it outside a session.

The row for the update stays in Alle bedienen (#623): a single outdated
device by name ("Hummer veraltet"), more as a number, each with the new
version. While "Alle aktualisieren" runs it says "3 von 11 fertig" and
"Zeigen" opens the sheet Firmware with every device; a device that updates
for another reason shows as "Hummer wird aktualisiert". An outdated device out of
reach shows "nicht erreichbar"; with none outdated the row says "Alle
aktuell" and the version. The count at the top of Geräte names a single
outdated device where it fits ("1 veraltet: Hummer").

To make an anonymous player visible, tap "Anonyme fragen, ob sichtbar": the
anonymous devices ask their player, and only a press on that device makes
it visible.

## Presenter-Buzzer

The Presenter-Buzzer (until 2026-12-17 Lehrer-Buzzer; code: the teacher
device) is the hub's remote (owner, 2026-12-08). It plays in no
round. Without a console each press acts at once; Buzz leads a question
through four stages and the centre key (Mitte) goes one stage back:

| Stage | Devices | Buzz | Mitte | Directions |
|---|---|---|---|---|
| Bereit | blank (idle round); Ablauf shows "Als Nächstes" | with a flow in Ablauf start "Als Nächstes" (owner, 2026-12-17); else ask the next question, with the hub's time per question, or start the kind of round as the hub's last round ran (anonymous, time) | – | with a flow Right skips "Als Nächstes" to the end of the flow, Left brings back the last one skipped; else another question or kind of round |
| Offen | the round | while the time waits nach dem Vorlesen "Zeit starten"; else as "Runde schließen": close it; a Zufallsfrage resolves; with an answer ticked at the hub, resolve with it; in Melden call on the next hand | take it back: answers lapse, the session log leaves it out, a quiz question stays open; in Melden end the round | in a choice: tick that answer at the hubs, the same again takes it out |
| Geschlossen | own answer stays | a quiz question of the catalog: resolve with the catalog's answer; after an estimate of the Kennenlernfragen ask its Anschlussfrage; a Schnellrunde waiting for Ja or Nein: nothing; with answers ticked: "Auflösen"; else as "Weiter": the flow's next step, the quiz's next question, else back to Bereit | in a Schnellrunde the last Urteil goes first (#589); else open again, answers stay, a time limit starts again | in a choice: that answer is right; with answers ticked tick it, the same again takes it out; in a Schnellrunde ("Ist Wal richtig?", owner, 2026-12-18) Up is Ja and Down is Nein, as the hub's buttons |
| Aufgelöst | right and wrong | as "Weiter" | the result goes, back to Geschlossen; in a Schnellrunde the last Urteil | in a choice: another answer is right as well, a right one again is right no more; the last one out takes the result back; a Zufallsfrage changes its one |

In the Proberunde Buzz goes on to the first round.

A choice here is one with a right answer: an Abstimmung has none, and its
directions do nothing (owner, 2026-12-17). The keys act as
`src/display/PresenterKeys.h` says; HubGame and the Presenter-Zeile both
read it.

On the Presenter-Buzzer the keys that act light white: Buzz, Left and Right
in Bereit, Mitte in a round, and in a choice the answer keys in their
colours. A Schnellrunde waiting for Ja or Nein lights Up green and Down red
and leaves Buzz dark. Each press flashes the column. A key held for
1 s goes to the console (see usb-link.md, "Presenter-Buzzer"); the column
fills while it is held. With the console connected the console decides what
the held keys do and the hub leaves the presses alone. Mitte held for 1 s
is the [Pause](#pause), with and without a console; a short press of Mitte
acts when it is let go. While the session pauses only Buzz lights: it goes
on. Add one with "Presenter hinzufügen":

- from the list,
- at random, when it does not matter which: the hub picks a device and it
  lights up,
- "Am Buzzer selbst" (until 2026-12-16 "Buzzer anlehrern", #620): press
  Mitte (X) and the three directions the hub shows, in that order, on the
  buzzer that should become the Presenter-Buzzer. A wrong key starts the
  sequence again.

While a Presenter-Buzzer is in the session, the Presenter-Zeile stands
at the bottom of Jetzt groß (owner, 2026-12-17, 2026-12-19): its
figure in the double ring, its name where it fits, then each key that acts
now with what it does. The big key does what the amber button of the hub
does, in the hub's own session Play, and carries its word: "Weiter"
between rounds and after a round, "Stellen", "Schließen" or "Auflösen" in
an open round. For
example "Weiter", "Überspringen" and "Zurück" in Bereit with a flow,
"Schließen", "Zurückziehen" and "Richtige" in an open Quizfrage. With the
console connected it starts with "1 S HALTEN" and shows the held keys. A
tap opens the sheet "Presenter-Buzzer". Play, or the hub button that does
the same as the big key, carries its mark. Each press lights the figure's ring and
the entry of that key for 1.5 s, so one press shows which buzzer is in the
hand. A Tutor-Hub shows the main hub's line. One button is filled in
amber, the step that leads on (in the hub's own session Play); every other
button is an option and outlined.

Right after a device became the Presenter-Buzzer the hub opens the sheet
"Presenter-Buzzer" (#620): the buzzer picture of #591 with every key lit and
what each does (Großer Knopf: wie der gelbe Knopf am Hub, stellen, schließen, weiter;
Mitte: one step back, held for 1 s the Pause; Links, Rechts: zurück, überspringen oder eine andere
Frage; Kreuz: die richtige Antwort, in der Schnellrunde oben Ja und unten
Nein), and that the device lights only
the keys that act. "Fertig" closes it. The sheet "Presenter" opens it again
with "Tasten am Presenter-Buzzer".

A Presenter-Buzzer belongs to the hub that made it one (owner, 2026-12-10):
without a press it joins only that hub's sessions. A Presenter-Buzzer made
by a console joins the nearest room once it heard the invites for 2.5 s.

## Pause

The Pause (owner, 2026-12-21) stops the whole session, so the person who
leads it can explain how to hold the buzzer and what its keys do. It
starts with

- "Pause" at the left of the header, in a session,
- Mitte held for 1 s on the Presenter-Buzzer, with and without a laptop,
- the console or a game on the laptop ([USB link](usb-link.md#pause-game-pause)).

It ends with "Weiter", with the big button or Mitte held for 1 s on the
Presenter-Buzzer, from the laptop, or when a new round starts. Meanwhile
the round's time stands still, given answers stay, and keys answer
nothing: each buzzer shows its keys faintly and lights the one pressed, so
everyone can try them out.

Every hub shows the Pausenblatt, a tutor hub too:

| Part | What it shows |
|---|---|
| Picture | the buzzer held as the round asks, its keys that act now in colour, the side keys at their edges |
| How to hold it | "Quer halten" with BITTE DREHEN and the turning arrow while someone still has to turn; hochkant and quer side by side where both are fine ("Halten, wie du magst"); "Hochkant halten, oder liegend auf dem Tisch" where nothing is asked for |
| Who holds it how | how many hold it hochkant, quer or liegend, in amber those who have to turn, with their names |
| Keys | what each key does in this round, taking an answer back only where the round allows it; in a game of the laptop its screen says so |
| Side keys | "Hilfe holen" and "Helligkeit" with the keys of the builds in the session: V2 has a key for each, on V1 two keys are held together for 2 s |
| dabei, Empfang, Akkus | how many of the session are in reach, with weak reception and with a low battery, and the names to look after; a tap opens Alle Geräte |

The standings stay off it. Without a session the header says "Tasten" and
opens the same page as "Tasten und Haltung".

With [shared buzzers](#shared-buzzers) the ring of the picture splits into
its parts, "Der Ring zeigt, wer dran ist" names the persons' colours, and
the keys say how to answer and pass on, or how to set the number of people.

![The side keys of Rev 2](pictures/buzzer-side-keys.svg)

## Shared buzzers

The tile "Buzzer teilen" on the session sheet lets several people take
turns at one buzzer ([Shared buzzers](shared-buzzers.md)): "Aus" (every new
session), "Zahl am Buzzer einstellen" and "An". The sheet shows the ring's
parts and the keys, and counts the shared buzzers and the people at them. A
tutor hub shows the setting and leaves out the tile.

While it is on

- a shared buzzer has a dot per person in the Geräte strip, dark until that
  person is due and filled once the answer is in,
- Jetzt shows each person at the answer: the buzzer's Zeichen with the
  person's dot, and counts persons,
- Geräte and Alle Geräte give each person points of their own,
- names read "Wal" and "Wal 2",
- a hub that restarts goes on with the setting it had.

## Operators

Besides the hub and its Presenter-Buzzer, players can move the hub's own
session on between rounds (owner, 2026-12-11, #573). The tile "Bedienen" on
the Sitzung sheet (tap the session in the header) sets who:

| Bedienen | Who moves the session on |
|---|---|
| Nur Presenter | the hub and the Presenter-Buzzer; each session starts with it |
| Mit Bediener:innen | also the devices with the role Bediener:in (the Sitzung tile shows Bediener:innen) |
| Alle | also every device that plays with its name |

Operators act in Bereit while the hub leads its session (no laptop leads).
Their Left and Right keys light white, the ring faintly: as on the
Presenter-Buzzer, Buzz starts "Als Nächstes" of the flow in Ablauf, Right
skips it and Left brings back the last one skipped; without a flow Buzz
asks the question offered or starts the kind of round offered, Left and
Right offer another. After a press the other operators wait 1 s, and a
press of the Presenter-Buzzer goes first. The header shows "WEITER: NAME"
for 2 s. While operators may act, the hub shows the next
question only by its category and number, in Jetzt and in Ablauf.

Closing, the Auflösung, verdicts and the right answer of a spontaneous
round stay with the hub and the Presenter-Buzzer. In Bereit an operator's
device is in direct mode: it shows the operator keys in place of the last
round's result.

The device list shows a check mark at the upper right of an operator's
circle (Bediener-Haken) and a "K" at the lower right for a Kind. With a
laptop the console reads the roles from the bridge (`player.set`,
`operator`, `kid`) and decides what operators do there.

## Several hubs

One hub leads, the others read along. Each hub has a role, kept over
restarts. Set it in Einstellungen: the row "Rolle" has "Zum Tutor-Hub" (or
"Zum Haupt-Hub") with what that role does below, and asks before it
switches (#627). With a second main hub in reach, Jetzt offers "Tutor-Hub von …" and "Eigener Raum" ([Rooms](#rooms)),
and a tutor hub without a main hub offers "Zum Haupt-Hub machen".

| Role | What it does |
|---|---|
| Haupt-Hub (main hub, the default) | starts the session, the quiz mode and the mesh analysis, takes the console's session, is the root of the mesh, writes the session log |
| Tutor-Hub | shows the main hub's session live and sends its actions to the main hub |

The role shows at first sight. A tutor hub draws its header as
a light band in the look's ink, with TUTOR on the session's colour at the
left and the gear in ink. A main hub keeps the dark header.

Geräte lists the other hubs first, square tiles of their own: a main hub
black with a blue frame, a tutor hub white with a black frame (owner,
2026-12-15), each with its name and its power (percent of its cell, or
Kabel), below its room's colour and its role with the word Hub in it
(Haupt-Hub, Tutor-Hub; #628). A hub's card shows its role, session, power,
signal, firmware and board, with Details and Neu starten; a main hub in its
session does not restart from another hub. A hub's role changes at that
hub only: Einstellungen, Rolle.

Keep one main hub per room and make every further hub in that room a tutor
hub. Connect the console to the main hub. Connect the hubs to the same WLAN. A hub without WiFi finds the channel
of the others by itself ([Mesh routing](mesh-routing.md), "Finding a
hub").

A main hub that runs a session, its own or the console's, keeps its role:
end the session first. A console on the cable without a session does not
block the change.

### At the tutor hub

- Jetzt and Geräte show the main hub's session: the round, its results, the
  members and, when the main hub has one, the round's question. After the
  members come the devices only the tutor hub hears. Anonymous devices come
  without name and figure, as on the main hub.
- The header is the light band of the tutor hub. Before the
  main hub's session starts, Jetzt shows the main hub's name; after it
  "Sitzung beendet" and the main hub that has the result.
- These actions go to the main hub, which carries them out as if tapped
  there: Anmeldung, start and close a round, the right answer, the verdict,
  corrections of earlier rounds ("Gespielte Runden" in Ablauf),
  the changes of the Ablauf, Play,
  Weiter and Zurück, the next quiz question and quiz stop, Figuren wählen,
  the device menu (light, park, teacher, …), take a device out or in, the
  mesh analysis, Ausschalten for all and asking anonymous players. An action
  for a round that has moved on by then is dropped, so two people tapping at
  once start one round, not two.
- Ablauf is the main hub's own list ([the Zeitstrahl](#ablauf-the-zeitstrahl)):
  "+ Zufallsfrage", "+ Eigene Frage", Früher, Später, Entfernen, Als Nächstes,
  Ändern, Überspringen and Play work as there (#593).
  - A change shows at once: its card turns grey and the top right says
    "wartet auf" and the main hub's name. The main hub's answer gives the
    card its colour. After 3 s without one the change goes back and
    "… antwortet nicht" stands there for 4 s.
  - The next Zufallsfrage shows its category. "Ansehen" fetches its text from
    the main hub, for this one question; after "Überspringen" the next text
    comes by itself. It travels over the encrypted Funknetz, and only hubs
    show it.
  - "Zufallsfrage" in "Aktion wählen" plans it as the next card. The
    Kategorien, the Fragenstufe, the start of the Zufallsquiz and the
    Kennenlernfragen stay at the main hub, the tiles say "nur am Haupt-Hub".
  - With a laptop at the main hub it is the console's Ablauf ([With a
    console](#with-a-console)). "wartet auf" names the main hub here, and
    "Öffnen" fetches the text of this one card.
  - With a main hub of 1.0, or a console without an Ablauf of its own, Ablauf
    says who leads it. So it does until the list has arrived: devices of 1.0
    between the two hubs do not pass it on, in direct reach it arrives anyway.
- Only the main hub ends the session, switches Anonym and Hardware-anonym and
  Figuren, starts the quiz mode, picks a group and updates all devices. The
  tutor hub leaves out these buttons; the session sheet and Einstellungen
  show the main hub's choice as text.
- In their place the tutor hub has its own:
  - "Wer fehlt" lists the session's players out of reach and, in an open
    round that is not anonymous, the ones in reach without an answer.
    "Blinken" lets a device blink for 20 s. The sheet "Sitzung" and an open
    round show it beside "Runde schließen" with the count; tapping the ring
    with the count opens it too.
  - "Zuruf an …" sends Zeit!, Pause?, Technik or Komm mal to the main hub.
    The main hub shows it with the tutor hub's name in amber over the
    device strip until someone taps it there; a new call replaces it, the
    end of the session takes it down. The sheet "Sitzung" has "Zuruf"
    beside "Wer fehlt".
- Light on or off for all, pairing and a device's equipment act from the
  tutor hub directly.
- Geräte, Alle Geräte, Alle bedienen, Funknetz prüfen shows the mesh analysis the main hub runs; its tree
  shows on the main hub.

### Cases

| Case | What the hubs do |
|---|---|
| Two main hubs in reach, no session, neither with a room of its own | neither starts a session, the quiz mode or the mesh analysis; Jetzt names the other one and offers "Tutor-Hub von …" and "Eigener Raum" |
| A second main hub comes into reach of a running session | the session goes on; the second hub starts none until one of them keeps its own room |
| Two main hubs, one with its own room | each leads its own session in its own colour; neither starts the mesh analysis while the other is in reach |
| Console at a tutor hub | `game session` and `mesh test` answer `hub_role` ([usb-link.md](usb-link.md#errors)); connect the console to the main hub |
| Console at the main hub | the console leads, the tutor hub shows its session as on the main hub |
| Tutor hub without a main hub in reach | Jetzt shows "Tutor-Hub allein" with "Zum Haupt-Hub machen" |
| The main hub goes off or out of reach | after 5 s the tutor hub shows no session |
| Outside a session | hubs hear each other in direct reach only; in a session the tutor hub follows the main hub anywhere in the mesh |

Run one console or one hub session per room: a buzzer or lamp with a
console at its USB port leads a session of its own as well.

## Rooms

Each main hub is a room with a colour of its own (owner, 2026-12-10). Two
rooms of one kit can run side by side, for two halls or two groups behind a
wall.

- **Colour.** A hub's colour is yellow from the factory, the standard
  session's (owner, 2026-12-15); change it under Hub,
  Einstellungen, Raumfarbe, outside a session. The header shows it as a
  bar before the name or the session number. A tutor hub shows its main
  hub's colour.
- **On the devices.** The invite ring pulses in the colour of the room a
  buzz press joins. A member shows its room's colour when it is admitted and
  for 1.5 s when Mitte is pressed between rounds. A device of an older
  bridge pulses blue.
- **Which room a press joins.** A device collects the invites of 2.5 s:
  one heard straight from its hub wins over one passed on by other devices,
  then the stronger one. The last heard no longer decides.
- **A second room.** With another main hub in reach, Jetzt offers "Tutor-Hub
  von …" (same room: this hub becomes that hub's tutor hub and follows only
  it) and "Eigener Raum" (another room: this hub keeps its own room, kept
  over restarts, and takes a colour no other room in reach has). Hub, Rolle
  shows "Haupt-Hub, eigener Raum". Making the hub a tutor hub ends its own
  room.
- **Where a device plays.** While another room runs a session in reach,
  each main hub sends its members, and the other hub shows such a device as
  "spielt bei Hubi (Gelb)" in place of "bereit" or "weg". Bereit counts it
  no more and names the other room: "nebenan Hubi (Gelb)".
- **Fetch a device.** Herholen on such a device: it says goodbye in the
  other session, restarts and joins this one. The other hub sees it leave at
  once.
- **Radio.** Each session uses its own route through the mesh: a device
  forwards only its own session's frames and picks a parent in its own
  session ([Mesh routing](mesh-routing.md)).

| Case | What happens |
|---|---|
| A player walks into the other room | stays in its session while it hears its hub; after 10 s without its hub and with the other room's invite it leaves; a buzz press then joins the nearest room |
| A device joined the wrong room | the right hub shows "spielt bei …"; Herholen brings it over, or Buzz and Mitte held 3 s on the device and a buzz press near the right hub |
| A device of another kit | at a hub of that kit: Mehr, Netz verlassen; then Gerät aufnehmen here. Without that hub: [Buzzers of another hub](#buzzers-of-another-hub) |

## Look and figures from the SD card

The firmware brings a neutral look: dark grey, an amber accent and
numbered circles for the devices. Colours, symbols and the
devices' figures come from the SD card. The hub reads them at start and
whenever the card comes back; each file is optional, and whatever is
missing stays neutral.

```
/stil/stil.json           colours of the screen and the keys, names of the hubs
/stil/symbole.bin         the design's Ja, Nein, Richtig, Falsch
/figuren/figuren.json     colour and ink per figure
/figuren/icons-16.bin     pictograms per figure, one file per diameter
/figuren/icons-20.bin
/figuren/icons-30.bin
```

`/schnellstart/schnellstart.json` is read with them ([What the SD card says
for the laptop](#what-the-sd-card-says-for-the-laptop)).

A device shows the figure it picked in a [pick round](#pick-a-figure),
else the figure with the number in its name ("buzzer-12-koi": 12), else the
figure with its device number.

`stil.json`, every colour as `#rrggbb`, each one optional:

```json
{"format":"hub-stil/1","farben":{"hintergrund":"#16191e","flaeche":"#22262d",
 "linie":"#353b45","linie2":"#4b5360","text":"#ffffff","text2":"#e6e8eb",
 "gedaempft":"#a3a9b3","grau":"#666d78","akzent":"#f5a524","tinte":"#1d2026",
 "richtig":"#2e7d4f","falsch":"#b4532a","richtig2":"#5cc28a"},
 "tasten":{"led":{"hoch":"#00ff00","rechts":"#0000ff","runter":"#ff0000",
   "links":"#ffaa00","mitte":"#ff2896"},
  "anzeige":{"hoch":"#35d07f","rechts":"#4aa8ff","runter":"#ff5a52",
   "links":"#ffb000","mitte":"#ff5fd2"}},
 "namen":["Stage left","Stage right","Back office"]}
```

`tasten` (optional) sets the colours of the answer keys Hoch, Rechts,
Runter, Links and Mitte. `led` is what the devices' LEDs show: the hub's
bridge sends the five colours to every device of its sessions
(`QuizKeyColors`, docs/mesh-compatibility.md); the hub takes them only
when all five are given. `anzeige` is the keys' colours on the hub's
screen, each one optional. Without `tasten` devices and screen keep the
built-in colours.

`namen` (optional) lists up to 64 hub names, each 1 to 15 bytes without a
space at either end; the hub skips any other entry. It picks the name for
its MAC from the list ([The hub's name](#the-hubs-name)). A name given by
hand in Einstellungen stays; NVS `hubname`/`list` keeps the last name a card
gave, so the next card may replace it.

| Key | Used for |
|---|---|
| `hintergrund` | background |
| `flaeche` | buttons and panels |
| `linie`, `linie2` | hairlines and borders, the stronger one for buttons |
| `text`, `text2` | text, softer text and the gear |
| `gedaempft`, `grau` | secondary text, disabled elements |
| `akzent` | what can be pressed or is active, warnings |
| `tinte` | text on the accent colour |
| `richtig`, `richtig2`, `falsch` | right answer (fill and on dark), wrong answer |

`symbole.bin` (version 1) carries the design's symbols for what a round
means (owner, 2026-12-19). Operating icons (arrows, gear, keys, the check of
a chosen setting) stay in the firmware. The hub draws Richtig on the right
answer in the Antwortfelder and the quiz cross at 12 px, Ja and Nein on the
two buttons of „Ist … richtig?“ at 28 px. Without the file, or without a
size, it draws its own check and the words alone.

| Bytes | Content |
|---|---|
| 4 | `BZSY` |
| 1 | version, 1 |
| 1 | size count N, 1-4 |
| 2 | 0 |
| per size | diameter d (8-64), then d × d bytes for each of Ja, Nein, Richtig, Falsch in this order, coverage 0-15 per pixel, row by row |

The card's logo shows in the corner of the header (owner, 2026-12-19);
without a `logo.bin` the corner stays free.

`figuren.json`:

```json
{"format":"buzzer-figuren-sd/1","groessen":[16,20,30],
 "figuren":[{"nr":1,"name":"…","farbe":"#0068ff","tinte":"#ffffff",
             "look":{"a":"#0068ff","b":"#00c8ff","pattern":"breathe","tempo":"slow"}}]}
```

`nr` 1-200, `farbe` the circle, `tinte` the number and the pictogram on it
(white when left out). `look` (optional) is the figure's look on the
devices' LEDs, as in the link's `game looks` ([usb-link.md](usb-link.md),
"Pick rounds and avatars"); the hub hands it to the bridge when it reads
the card. `groessen` lists the `icons-<d>.bin` files to read.

`icons-<d>.bin` (version 1, little-endian): `BZFI`, version 1, the diameter
d, u16 count N; then d × d bytes for each figure 1-N, row by row, coverage
0-15 of the whole circle. A block of zeros means no pictogram: the circle
shows the number. The hub uses the file whose diameter matches the circle
(16 and 20 px in the strip, 30 px in lists and cards).

### Pick a figure

With figures on the card, players pick their figure with the keys, for
events with devices that all look alike.

1. "Figuren wählen" on the sheet "Sitzung". With Einstellungen > Figuren
   "Wählen" every session the hub starts begins with it.
2. Jetzt shows the card's figures (1 to the highest `nr`, at most 100) on a
   grid. Each device has a frame on it in its colour mark, the colours its
   ring shows. A direction key moves the frame, Mitte takes the figure
   under it. A figure that belongs to another device is faded; the holder's
   own frame is wider.
3. "Fertig" ends the pick round. Each device keeps its figure for the
   session, also when the hub restarts.

"Fest" (the default): each device shows the figure of its name or number,
and pick rounds start only from the sheet "Sitzung".

## SD card

Both boards have a microSD slot. Use a card formatted as FAT32 with an MBR
partition table, the way cards up to 32 GB are sold; format a larger one as
FAT32 first (the hub reads no exFAT). Insert it before switching the hub on:
the hub looks for the card at start.

### SD card with two parts

A kit that goes to several people in turn needs a card with two parts
(owner, 2026-12-12). The hub uses both; a laptop at the
[USB drive](#usb-drive-esp32-s3-hub) sees the first one only:

| Part | Holds |
|---|---|
| first, for the laptop | catalog (`fragen`), look (`stil`), programs, manuals, the groups with their own questions, released results (`ergebnisse`) |
| second, for the hub | `sitzungen` of every level, `technik`, `gespielt.txt` and `vonvorn.txt` of every level |

The paths are the same on both parts: `/gruppen/Schule/fragen` lies on the
first one, `/gruppen/Schule/sitzungen` on the second. A card with one part
works as before and the drive shows all of it. The hub then asks once after
each start, at the first "An Laptop": "Auf dieser SD-Karte sieht der Laptop auch
alte Protokolle."

Make such a card on a computer; the hub never changes a card's parts:

1. Copy the card's folders to the computer.
2. `python3 tools/sd-card/sd_card.py hub-card.img` makes an image with both
   parts, 3 GB and 512 MB; `--public` and `--private` take other sizes in MB.
3. Write the image to the card with an imager such as Raspberry Pi Imager
   ("Use custom") or balenaEtcher. This erases the card.
4. Copy the folders back onto the drive `HUB`, without `sitzungen`,
   `technik` and the `sitzungen` folders inside `gruppen`.

A new card starts without played lists, so every question counts as new. To
keep them, copy the second part's files as well, on a computer that mounts
it (Linux).

The layout, for other tools: an MBR with exactly two entries, first the public
part, FAT32 (type 0x0B or 0x0C), then the private one, FAT32 with the type of
a hidden partition (0x1B or 0x1C). The parts do not overlap and lie inside the
card. The hub treats every other table as a card with one part
(`src/storage/CardLayout.h`).

## Hand the kit on

Einstellungen, page Hub, "Zurücksetzen" clears the hub for the next person
(owner, 2026-12-12). It is there on the main hub, outside a session. The
sheet says how many sessions, released results and groups are on the card
and the date of the oldest session. Each level includes the ones before:

| Level | Deletes | Keeps |
|---|---|---|
| Ergebnisse löschen | the sessions of every group with their logs, the technical log, the diagnosis (`diagnose.txt`), the released results | groups, what each group has played, settings |
| Gruppen löschen | also every group with its own questions and every played list | catalog, look, programs, settings |
| Werkseinstellung | also WLAN, network key, name and all settings | catalog, look, programs, firmware |

The confirmation names the numbers. While the hub deletes, a bar shows the
progress over every page, and the hub starts no session. If files are left,
the sheet says so: check the card on a computer, then delete again.

Werkseinstellung has a sheet of its own:

1. "Netz verlassen" sends every device in reach out of the hub's network: they
   delete the key, the WLAN list from the hub, their number and the Presenter
   role and restart. Do this first for buzzers that go with the hub: a device
   with an old key follows no new network by itself. A device that is off keeps
   its key; switch it on first, use Mehr, "Netz verlassen" at a hub of that
   network, or take it in with [Buzzers of another
   hub](#buzzers-of-another-hub). Other hubs keep the key as well.
2. Hold "3 Sekunden halten: alles löschen". Letting go earlier stops it. The
   hub deletes, then restarts with an empty configuration.
3. The next person starts with "Netz einrichten" ([Set up the
   network](#set-up-the-network)).

Without a card Werkseinstellung clears the hub's own memory only. If the card
cannot be cleared completely, the hub keeps its settings and says so.

Deleting frees the files' room on the card. To make the old data
unrecoverable too, write a new image to it as above.

## Update the firmware from the SD card

1. Download the hub's firmware file from the release (table above). Keep its
   name exactly as it is.
2. Copy it into the top folder of the SD card with a card reader. A Mac
   adds a file with the same name and `._` in front; the hub leaves it alone.
3. Insert the card and switch the hub on.
4. The display shows "Update von der SD-Karte" with the progress. Leave the
   hub on until it restarts and for 20 s after that. The hub deletes the
   file afterwards.

The card brings the firmware only. The hub loads its web interface over the
WLAN the next time it looks for updates.

## WLAN for updates

Hub and devices load their updates over the WLAN; games run over the
Funknetz, without it. Einstellungen > Hub > WLAN sets it up at the hub and
gives it to every device (#585), outside a session. At another place do the
same again with the network there.

1. "Netz suchen" lists the networks on 2.4 GHz, the strongest first, each
   name once, with its signal and a lock or "offen". "zu alt" (WEP, WPA) and
   "Firmennetz" (a login with a user name) are grey: the devices cannot use
   them. The search takes about 2 s, then the hub is back on its channel.
2. Tap a network and type its password (8 to 63 characters). The keyboard
   has three pages, "123", "#+*" and "ABC", with every character such a
   password can hold. The field shows dots, and the character just typed for
   a second. "Anderes Netz" takes the name of a network that hides it.
3. "Verbinden": the hub tries the network at once and stores it when it
   gets in. The sheet says what came of it:

| Sheet | Meaning |
|---|---|
| Verbunden mit Zuhause | with the channel, and whether the internet answers. The hub's radio channel is the router's now; the devices follow within about a minute |
| Anmeldung im Browser | the network opens a login page first, as in hotels and guest networks. The devices cannot fill one in: take another network or a phone's hotspot |
| Das Internet fehlt | the router has no way to the update server |
| Passwort passt nicht | "Passwort neu" types it again. The networks stored before stay |
| WLAN nicht gefunden | out of reach or on 5 GHz only. "Trotzdem merken" stores it for the place where the kit goes |

4. "An alle Geräte geben": the hub sends its networks to every device and
   every other hub of its Funknetz, encrypted with the network key
   ([protocol.md](protocol.md), "WiFi list for every device"). Each one
   replaces its own networks with them and stores them. The sheet counts who
   has them ("9 von 11 haben es") and names the others. A device that was
   off gets them when the hub hears it again.

"Gemerkte Netze" shows the networks of this hub, five at most: a tap
connects the hub with one, "Vergessen" deletes it. A new network comes
first, and the oldest place makes room. After a change here the devices keep
what they have until the next "An alle Geräte geben".

A device tries its networks for an update and when it is alone without a
hub, and reports how the last try ended: "Kamen zuletzt nicht ins WLAN"
names those that did not get in. Devices with a firmware from before the
list came over the radio are named as well; they take it after their next
update. Passwords show nowhere, go into no log and never leave the devices
in the clear.

## Update over the internet

Einstellungen > Hub > Firmware holds the updates for the hub and every
device. They need a WiFi network with internet access on 2.4 GHz ([WLAN for
updates](#wlan-for-updates)); each hub loads its own file,
`firmware-esp32c5-hub.bin` or `firmware-esp32s3-hub.bin`.

### Look for a new version

The main hub looks by itself, 15 s after it is in a WLAN and then once a
day, outside a session and only while it is connected anyway. A failed look
shows nothing and comes again after two hours. "Nach Updates suchen" looks at
once and connects the hub first:

| Sheet | Meaning |
|---|---|
| Neue Version | with its number. Einstellungen shows "Neue Version" on the tile, and older devices count as "veraltet" |
| Alles aktuell | the hub runs the newest version of its source |
| Kein WLAN | the hub has no network, or none in reach: "WLAN einrichten" opens the sheet |
| Nicht erreichbar | the update server does not answer: check the internet of the WLAN, or look again later |
| Eigener Build | a firmware built by hand has no source |
| Keine Updates mehr | the PR of this build is closed and its files are gone |

A hub with a release looks only at releases, a hub with a PR build only at
its PR. A lower version is never offered. The hub reads the version from a
small file of the release ([compatibility.md](compatibility.md), "Release
files").

### Update every device

1. Put the devices on USB power, or charge them: an update needs 3.5 V.
2. "Alle aktualisieren" in the sheet Firmware or in Alle bedienen, then
   "Aktualisieren". Every outdated device in reach goes into the queue. At
   most three load at the same time, the hub loads last and restarts.
3. The sheet Firmware counts ("3 von 11 fertig, 3 laden, 5 warten") and lists
   every device with its state. It may be closed, the updates go on. An
   outdated device that is switched on meanwhile joins the queue.
4. Leave the devices on until the list says "fertig": a new firmware counts
   once it has run for 20 s and radio, keys, display and touch work; a device
   where they do not goes back to its old version by itself.

| Row or button | Meaning |
|---|---|
| gleich noch einmal | the download broke off; the hub sends the device back after 1 minute, a second time after 3 minutes |
| Akku zu schwach, erst laden | under 3.5 V. Connect it to power: it goes on by itself while the queue runs, else with "Noch einmal" |
| nicht erreichbar | not heard for 5 minutes. It goes on by itself when the hub hears it while the queue runs |
| hat kein WLAN gespeichert, kam nicht ins WLAN | give it the network ([WLAN for updates](#wlan-for-updates)), then "Noch einmal" |
| Internet antwortet nicht, Download abgebrochen, hat nicht reagiert, kam nicht weiter | still so after the third try: check the WLAN, then "Noch einmal" |
| alte Version läuft wieder | the new firmware did not start properly on this device |
| fertig, Weboberfläche fehlt | the device runs the new firmware and loads its web interface at the next chance |
| Noch einmal | starts every device again that did not get through |
| Anhalten | sends nothing more. Devices that load already finish |

A session holds the queue; it goes on a minute after the session ends. The
hub keeps the queue over its own restart. After it was off, or after a
crash, it shows the queue again and waits for "Fortsetzen".

### Update from the web interface or the console

The hub's web interface updates the hub alone.

What an update says in a WiFi that does not let it through: no stored
network in reach, a wrong password or only 5 GHz `wifi_failed`, a login page
or no internet `lookup_failed` ([usb-link.md](usb-link.md), `updErr`). The
sheet WLAN names the reason in words.

The console's update for all devices sends the update to every device at
once, and the hub updates itself too when it is the bridge: it restarts,
installs its own file and restarts again. Until then Jetzt shows "Update
läuft" with the download's progress, and the hub starts no session. The
start for the update runs without the web interface; an update that ends
without a new firmware restarts the hub into normal operation.

## USB drive (ESP32-S3 hub)

Plug the ESP32-S3 hub into the laptop with one USB-C cable. The laptop sees
two things on that cable:

- a serial port: the quiz console finds the hub there by itself
- a read-only drive with the contents of the SD card, for example the
  console for Mac and Windows, after you hand the card over

The hub keeps the card, so its quiz, groups and logs work with the laptop
plugged in. To get the drive on the laptop, tap "An Laptop" beside
"SD-Karte" in Einstellungen, or in Jetzt outside a session;
"Mitnehmen" does it by itself ([Take a result along](#take-a-result-along)). The
button shows while a computer is awake on the cable and the port has USB
power (AXP2101, three readings in a row 0.5 s apart). The
drive then belongs to the laptop, and the hub
shows "am Laptop". With a [card with two parts](#sd-card-with-two-parts) the
drive holds the first part: released results, no other logs. Copy the programs to the laptop, start them there and
eject the drive. The hub takes the card back when you eject the drive or
unplug the cable, and keeps it until the next "An Laptop".

The drive runs at USB full speed, about 1 MB/s. To put files onto the card,
insert it into a card reader at the laptop or use an update.

## Battery

The hub boards charge a single Li-ion cell (18650) through their AXP2101
power chip. The hub firmware sets at every start:

| Setting | Value |
|---|---|
| Charge current | 1000 mA |
| Charge voltage | 4.2 V |
| Switch-off when the cell is empty | 3.0 V |

Use a cell with a protection circuit, or put a 1S protection board
(DW01A + FS8205A) between an unprotected cell and the hub. A switch in the
positive lead keeps the cell full in storage. Measure the polarity of the
battery plug before the first connection.

### Battery level

With a cell the header shows it left of the gear: the cell's level and its
percent, amber below 20 % or with less than 90 min left, a bolt while it
charges. The cell gives way only to the hub's name; a low battery keeps it.
The percent shows where room is left after the mode and the session.
"Strom" in Einstellungen says more:

| Shown | Meaning |
|---|---|
| Akku 78 %, noch 3:20 h | on battery, with the runtime left |
| Akku 78 % | on battery, the runtime still unknown |
| Kabel, lädt, 64 % | on the cable, the cell charges |
| Kabel, 100 % | on the cable, the cell is full |
| Kabel | on the cable, no cell |

The hub reads the cell every 5 s. The power chip measures no current, so
the hub takes the runtime from how fast the percent falls: it shows one
after at least 10 min and 2 % on battery, from the last 30 min. Each time
the hub goes on battery it starts over.

### Switch off

Hold PWR: the hub counts down 3, 2, 1 over every page, then closes the SD
card and switches itself off, in a session too. Let go before the end to
keep it on. PWR switches it on again. Held for 10 s, PWR switches the board
off in hardware whatever the firmware does.

"Ausschalten" in Alle bedienen opens a sheet with two buttons, outside a
session: "Alle ausschalten" switches off every device on battery, "Hub
ausschalten" this hub. Beside each stands how it goes on again.

### Dim and switch off by itself

A hub nobody touches saves its battery (`src/display/HubSleep.h`):

| Without a touch | Outside a session | In a session |
|---|---|---|
| 10 min | the display dims to a glimmer | dims, while no round runs |
| 1:59 h | a countdown over every page, "Antippen: an lassen" | stays dimmed |
| 2 h | switches itself off | stays dimmed |

- The first touch, BOOT or PWR on a dimmed display or in the countdown only
  wakes the hub.
- A laptop on the cable, an update, deleting, "Diagnose speichern" and the
  USB drive in use keep it awake. The time starts again when one of them
  ends, when a session or a round starts or ends, when a help call comes and
  when the cable is plugged or pulled.
- A hub with a battery stays bright on USB power. A hub without a battery
  dims and stays on.

## Date and time

The hub dates its session logs and its technical log. It takes the time from
the best source it has:

| Source | When |
|---|---|
| WLAN | with a WLAN that reaches the internet (NTP) |
| a device in the Funknetz with NTP | when it sends its time |
| by hand | Einstellungen > Mehr > "Datum und Uhrzeit" |
| Laptop | the program on the cable tells the time ([USB link](usb-link.md), `link hello`) |
| Uhr-Chip | at every start |

A better source replaces a lesser one, never the other way round. The clock
chip keeps the time for the next start; the hub sets it from every better
source and once a day. A chip that reports a stopped clock counts as having
no time.

The clock and the chip run in UTC. Screens, logs and the sheet show local
time in the hub's time zone (`timezone` in the configuration, from the
factory Central European Time), summer time included.

Without a date, "Sitzung starten" opens the sheet "Datum und Uhrzeit" once
over the session that starts, when an SD card is in. "Überspringen" closes
it; the hub asks again after its next start. "+" and "−" held go on by
themselves. While WLAN or a device in the Funknetz gives the time, the sheet
only shows it.

## Save a diagnosis

Einstellungen > Mehr > "Diagnose speichern" writes one text file,
`diagnose.txt`, to the SD card, outside a session. It replaces the one
before. Then the sheet names the next steps: plug in the laptop, tap
"An Laptop", take `diagnose.txt` from the drive into a mail. On a hub without
the USB drive (ESP32-C5) take the SD card out and use a card reader.

The file holds firmware, ids and state of the hub and its devices, the hub's
settings, its last crash, the event memories it has fetched and the end of
the last three days of the technical log. Answers, session logs, group names,
WLAN names, passwords and keys stay out ([Technical log](techlog.md#diagnosis)).
"Ergebnisse löschen" deletes it.
