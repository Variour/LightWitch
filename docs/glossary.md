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
- Each name has a list of [words not to use](#words-not-to-use) in its
  place. A new term brings its own row there.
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
- A role or title of a person takes the gender colon: Teilnehmer:in,
  Bediener:in, Entdecker:in, in the plural Bediener:innen, Sieger:innen
  (owner, 2026-12-20).
- Running text names people without a gendered noun: alle, niemand,
  Teilnehmende, Mitspielende, Personen (owner, 2026-12-20).
- A name of two words keeps its capital letters in every case: „den Großen
  Knopf drücken“, „auf dem Kartenblatt“.
- Keys are pressed and held (drücken, halten, loslassen), the hub's screen
  is tapped (tippen, antippen), only the Laptop is clicked (klicken).

## Words not to use

The owner asked for this list on 2026-12-21, so that everything reads the
same. The left column is the name to use, the middle one holds the words
that stay off every screen, slide, manual and picture. Names in code,
frames, files, command lines and the types of the notes block keep their
spelling (`hidden`, `teacher`, `bestenliste`).

### Buzzer

| Use | Not | Remark |
|---|---|---|
| Buzzer | Taster, Controller, Fernbedienung | „Gerät“ means hubs and buzzers together |
| Großer Knopf | große Taste, Buzz-Taste, „Buzzer“ for the key | in games too: „Großer Knopf: springen“ |
| Ring | LED-Ring, Lichtkreis | |
| Kreuz | Steuerkreuz, Tastenfeld, Pfeiltasten, D-Pad | |
| Hoch, Rechts, Runter, Links | Pfeil, Pfeiltaste, oben, unten, numbers | for any of the four „Richtung“ or „die Taste deiner Antwort“; „Pfeil rechts“ is a key of the Laptop |
| Mitte | X, Enter, OK-Taste, Mitteltaste | |
| Säule | Leiste, LED-Leiste, Balken | the coloured scale on the Leinwand is the Skala |
| Seitentasten | Schultertasten | |
| Vibrationsmotor A, Vibrationsmotor B | Motor 1, Motor 2, oberer Motor, unterer Motor | A and B follow J8 and U10, wherever the motors sit |
| Hochkant, Quer, Liegend | aufrecht, senkrecht, waagerecht, flach | Hochformat and Querformat belong to the hub's screen |
| Presenter-Buzzer, short Presenter | Lehrer-Buzzer, Lehrer, Master, Fernbedienung | the person is the Spielleitung |
| Figur | Avatar, Charakter, Icon | |
| Akku | Batterie | |
| Ein-Taste | Power-Taste, An-Taste | the hub's own key is the PWR-Taste |
| wach | online, aktiv | a buzzer the hub hears; „ausschalten“ and „geht an“ stay the verbs |

### Hub and network

| Use | Not | Remark |
|---|---|---|
| Hub | Gateway, Basis, Station, Zentrale | |
| Haupt-Hub, Tutor-Hub | Master, Zweit-Hub, Neben-Hub | |
| Zone | Reiter, Tab, Bereich | |
| Ablauf | Regie, Programm, Playlist | Regie stays the name of the Pult on a second Laptop |
| Einstellungszeile | Einstellzeile, Leiste | |
| Geräteleiste | Teilnehmende, Kreise | |
| Blatt | Seite, Fenster, Menü, Dialog | a Seite is a page of a manual |
| Karte | Kachel, Eintrag | the memory card is always the SD-Karte |
| Alle bedienen | Alle Geräte for this sheet | Alle Geräte is the list |
| Funknetz, short Netz | Mesh, Netzwerk | |
| Netzschlüssel, short Schlüssel | Passwort, Code | |
| Netz verlassen | Netz abgeben, abmelden | |
| Buzzer eines anderen Hubs, sucht einen neuen Hub | fremder Buzzer, verwaister Buzzer, umziehen, koppeln | a buzzer whose hub is gone; the hub that takes it in does „aufnehmen“ |
| WLAN | WiFi, Wi-Fi, Internet | |
| in Reichweite, nicht erreichbar | online, offline, verbunden | verbunden is said of the Laptop on its cable |
| dabei | angemeldet, eingeloggt, drin | the state after the Anmeldung |
| Update, aktualisieren | Aktualisierung, flashen | |
| Weboberfläche | Webseite, Web-UI, Oberfläche | the pages a device shows in a browser |
| Diagnose | Log, Fehlerbericht, Debug-Datei | the file `diagnose.txt` |
| Datum und Uhrzeit | Systemzeit, Zeiteinstellung | |
| Schnellstart | Assistent, Einrichtung, Tutorial, Anleitung, Hilfe | one of its pages is a Schritt |

### Modes and session

| Use | Not | Remark |
|---|---|---|
| Direkt | Hub-Modus, Standalone | |
| Präsentation | PowerPoint, Folien | PowerPoint is the program only |
| Showtime | Leinwand-Modus, Quizmodus, Gameshow | |
| Sitzung | Session, Partie | |
| Quizrunde | Block, Fragenblock | Runde alone is one question or task |
| Schnellrunde | Buzzer-Runde, Wer zuerst | as the name of the round; a sentence such as „Wer zuerst drückt, ist dran“ is fine; „buzzern“ is to press the Großer Knopf in it |
| Abstimmung | Voting, Umfrage | |
| Buzzer teilen, geteilter Buzzer | Mehrspieler-Modus, Doppelbelegung, Durchreichen | several people at one buzzer; one of them: Person 1 to Person 4 |
| Stimmen verteilen | Punkte-Voting, Mehrfachwahl | |
| Skala | Slider, Regler, Meinung | |
| Zufallsfrage | Katalogfrage | one picked by hand from the Katalog is a „Bestimmte Frage“ |
| Kennenlernfrage | Workshopfrage, Icebreaker, Eisbrecher | |
| Proberunde | Testrunde, Technikcheck | |
| Katalog | Bibliothek, Fragenpool, Datenbank | |
| Kategorie | Thema, Rubrik | a Thema is a part of a Videoskript |
| Fragenstufe | Level, Niveau | |
| Gruppe | Kreis, Teilnehmerkreis, Klasse | who gets each question once |
| Team | Mannschaft, Gruppe | who scores together in one Sitzung |
| Raum | Breakout | |
| Spielleitung | Quizleitung, Moderation, Quizmaster, Lehrer | |
| Teilnehmende, in games Mitspielende | Spieler, User, Gäste | one of them: Teilnehmer:in |
| Sichtbar, Anonym, Hardware-anonym | verborgen, geheim, ganz anonym, verdeckt | |
| abgegeben | eingeloggt, bestätigt | an answer that is in; in a Schnellrunde gedrückt |
| Auflösung, auflösen | Reveal | |
| Zwischenstand, Endstand | Rangliste, Bestenliste, Punktestand | points only; the counts of a running round are the Stand |
| Protokoll | Log, Mitschrift | |
| Ohne Sitzung | Raumspiele, Extras, Werkzeuge | the key in Jetzt and the sheet it opens |
| Feedback | Stimmungsbarometer, Umfrage, Bewertung | the presses in all are Rückmeldungen |
| Feedback-Buzzer | Feedback-Station, Station | |
| Treffer | Punkt, Crash | what a bump counts in Farben-Crash |
| Bericht | Report | |

### Programs, games and the case

| Use | Not | Remark |
|---|---|---|
| Laptop | Rechner, Computer, PC, Notebook | also for a computer that stands on a desk |
| Konsole | App, Software, Game-Console | |
| Leinwand | Bildschirm, Screen, Monitor | the Beamer is the projector, a Bildschirm the display of a device |
| Pult | Moderationsansicht, Moderatorenansicht, Moderationsfenster | |
| Brücke | Bridge, Proxy | |
| Minispiel | Minigame, Game, Quizpause | |
| Crew | Team | who shares one Figur in a Minispiel |
| Koffer | Kit, Set, Box | |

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
| Vibrationsmotor | vibration motor | cap `vibration` | the coin motor in a Rev 2 buzzer: only the person holding it feels the own answer go in, the own turn and the own result ([Vibration](vibration.md)) |
| Vibrationsmotor B, Vibrationsmotor A | vibration motor B, A | `vibration::Coil`; USB `config vibration` `motors` 1-2, `test vibration` `coil` | B is the Vibrationsmotor on J8 pins 3 and 4 (coil B of U10), in every Rev 2 buzzer with vibration; A a second one on pins 1 and 2 (coil A), where fitted. A buzzer set to two motors plays `double`, `right`, `winner` and `locate` alternating, B first, and everything else on B; one motor from the start (owner, 2026-12-23, [Vibration](vibration.md#two-motors)) |
| Vibration Aus, Leicht, Mittel, Stark | vibration off, light, medium, strong | USB `config vibration` `level` 0-3, fleet op `vibration`, `fleet::kSetVibe` | how strongly the Vibrationsmotor runs, stored per buzzer; Mittel from the start. The Standard Vibration under Alle bedienen sets it for every buzzer with the motor, the field VIBRATION under Gerät > Mehr for one; the field says „aus“, „leicht“, „mittel“ or „stark“ (owner, 2026-12-21) |
| Hilfe-Taste | help key | `r1`, cap `help` | the small round key at the bottom edge (Rev 2), red in a yellow ring; one press marks a problem or calls for help, in every state, and is never a game key. Rev 1: Hoch and Runter held together for 2 s (owner, 2026-12-15, #603) |
| Helligkeit stellen | brightness setting | `fleet::BrightKey` | in a session: R2 opens it (Rev 2), Links and Rechts held together for 2 s (Rev 1); the Säule shows the step, Hoch lights green at the step above, Runter red at the step below, each press one step. It closes after 3 s without a key, with R2, with any other key (which counts in the round) and when a round opens; a round that uses a side key keeps R2 (owner, 2026-12-17) |
| Stufen Aus, Grund, Aktiv, Highlight | stages off, base, active, highlight | `brightness::kOff`, `kBase`, `kActive`, `kHighlight`; `base`, `active`, `highlight` on the link | the four brightness stages every LED shows, the same in every zone: Grund (about 5 %) there but not meant, Aktiv (about 30 %) can be pressed or counts now, Highlight (full) the own answer and the result; half as bright is one stage lower (owner, 2026-12-19, [USB link](usb-link.md)) |
| Lichtzone | light zone | `game::LightZone`; `column`, `ring`, `directions`, `enter`, `dot` on the link | a group of LEDs with one gain: Säule, Ring, the four directions, Mitte, Punkt |
| Helligkeits-Testbild | brightness test picture | USB `test light` | every LED white at one stage; Links and Rechts choose the Lichtzone, Hoch and Runter set its gain, Mitte steps the stage; for setting the gains by eye once per board revision |
| Ein-Taste | power key | `POWER` | switches the buzzer on and off; held for about 1 s it wakes a buzzer that is off. Rev 1: at the right edge below the big button, Rev 2: at the top edge beside the Ladebuchse |
| RESET | reset | | restarts the buzzer; press with a thin pen |
| Ladebuchse | USB-C port | | charging and the cable to a computer |
| Bauart V1, V2 | build V1, V2 | `ident.board` (`kBoardBuzzerRev1`, `kBoardBuzzerRev2`) | which board a buzzer has: V1 is Rev 1, V2 is Rev 2. The tag V1 or V2 on its tile, „Bauart V2“ on its card, „V2 (Buzzerboard Rev 2)“ under Ausstattung (#625) |
| Hochkant, Quer, Liegend | upright, sideways, flat | `hochkant`, `quer`, `liegend` | how a buzzer is held: hochkant is the default for every question; quer (big button right) only when the screen or a game asks, as in all minigames ([USB link](usb-link.md)) |
| Presenter-Buzzer | presenter buzzer | role `teacher` | a buzzer that runs the session instead of playing; until 2026-12-17 Lehrer-Buzzer, renamed beside the Tutor-Hub (owner) |
| Figur | figure | `avatar` | the character of a buzzer, the same at the hub, on the Leinwand and in the Minispiele |

## Hub

| German | English | Code | What it is |
|---|---|---|---|
| Hub | hub | | the device with the touch screen that runs sessions and the radio network |
| Haupt-Hub | main hub | | the hub that leads the session and writes its Protokoll; each hub is one until it is switched ([Hub](hub.md)) |
| Tutor-Hub | tutor hub | `tutor` | a second hub that shows the Haupt-Hub's session and sends its taps there |
| SD-Karte | SD card | | the memory card in the hub: Katalog, Gruppen, Protokolle, look |
| wach | awake | `display::HubKnown` | said of a buzzer the hub hears; „4 von 12 Buzzern wach“ counts them against the ones this hub had in reach before |
| PWR-Taste | PWR key | `Axp2101` | the key on the hub's edge that switches the hub on, and off when held for 3 s |
| in Reichweite | in reach | | said of a device the hub hears now; one it does not hear is nicht erreichbar |
| Kopfzeile | header | `HubUi::_drawHeader` | the narrow band at the top in the blue of Geräte (owner, 2026-12-19): the Insel in the middle; left the session (Sitzung A) or TUTOR in its colour and hints such as KEIN NETZ, a tap opens the sheet Sitzung; right the hub's battery (Prozent or Restzeit) and the card's logo in the corner |
| Insel | island | | the dark island in the middle of the Kopfzeile with the hub's name and the gear; a tap drops Einstellungen in from the top, the gear amber while they are open (owner, 2026-12-19) |
| Geräteleiste | device strip | | Geräte schmal: the circles under the header, one per device in the session, by place, paged sideways; in a round only those still to answer, the others stand at their answer in Jetzt, so the Geräteleiste shows who is missing; no rings for pressed, right or wrong; a tap makes Geräte groß (owner, 2026-12-15, 2026-12-19) |
| Einstellungszeile | settings line | | the line under the Geräteleiste while the hub leads a session: Anonym, Zeit, Auflösung, Töne, each an Einstellungsfeld; it changes during the round too (owner, 2026-12-15) |
| Einstellungsfeld | settings field | `HubUi::SetField` | one setting in a line of them: its name above, its value below, a triangle when a tap opens its Einstellungsliste; the value in amber away from the standard, a lock while it waits for the session's end. The same in Jetzt, Alle bedienen and Gerät > Mehr (owner, 2026-12-16); four fields stand two by two where one line has too little room (Hochformat); a field a Karte changed at its start carries a frame in the accent while its round shows (owner, 2026-12-19) |
| Einstellungsliste | settings list | `HubUi::SetList` | what an Einstellungsfeld opens under its line: name, a tag for what it holds for („FÜR SITZUNG A“, „FÜR ALLE GERÄTE“, „FÜR WAL“), one sentence on what it says, its choices with what each means or its steps with − and +, when it takes effect |
| Töne | sounds | `game::Tones` | the fourth field of the Einstellungszeile: Nur Sieger:innen (from the start, „Sieger:in“ in the field), Alle, Aus; which sounds the buzzers of the session play (owner, 2026-12-16) |
| Standard | standard | `display::HubStandards` | Lautstärke, Vibration, Helligkeit or Ladeziel set under Alle bedienen for every device: sent to all in reach, stored there, given once to devices that come later; a value for one device under Mehr holds until the next standard (owner, 2026-12-16). Vibration goes only to devices with the Vibrationsmotor (owner, 2026-12-21) |
| Nach Einsatzzeit | by event time | `HubStandards::kChargeAuto` | the third Ladeziel: the hub picks 80 % or voll per device from „Wie lange läuft es noch?“ and what a charge to 80 % lasts on it, with 20 % reserve (owner, 2026-12-16) |
| Antwortfeld | answer field | `HubUi::Field` | in a round in Jetzt one per answer around the ring, as on the cross: key, count and the figures of those who chose it; all the same size while empty, each grows away from the ring as figures line up in it, „+x“ in its last place when full (owner, 2026-12-16); a Zufallsfrage's field also carries its answer, across the width up and down, beside the ring right and left (owner, 2026-12-17); a closed Abstimmung shows Ergebnisbalken in their place |
| Ergebnisbalken | result bar | `HubUi::_voteBars` | in Jetzt once an Abstimmung closes (also the console's, `hub round` with `poll`), one per answer below a smaller ring, in the order of the cross with the Mitte last: as long as its count against the answer chosen most, which stands in its key's full colour (each of them in a tie), the others fainter; count and share at the right, the figures of those who chose it inside, „+x“ in its last place; none in an anonymous round (owner, 2026-12-17) |
| Auswahlkreis | choice circle | | the round mark at the left of an Antwortfeld the hub takes a tap on: empty until the field is marked as a right answer, then filled with a tick; each tap turns it on and off, one or more; amber with an amber frame on every field while no right answer is marked (owner, 2026-12-17, 2026-12-19) |
| Aktion wählen | action picker | | the button in Jetzt and the sheet it opens: the tiles Frage, Skala, Hot Button and the rows Zufallsfrage and Kennenlernfrage (owner, 2026-12-15; Frage 2026-12-19; Kennenlernfrage 2026-12-21); in Ablauf the same tiles plan a Karte on the grey Kartenblatt |
| Frage | question tile | `HubUi::_questionTile` | the first tile of Aktion wählen and of the Kartenblatt: the rows Antworten (2, 3, 4), Richtige Antworten (0, ab 1) and Stimmen (1, 3), every value open, a tap picks it; under each choice of Richtige Antworten what it makes (0 Abstimmung, ab 1 Quizfrage, its right answers tapped during the question), Stimmen 3 makes the Abstimmung Stimmen verteilen and is greyed out with a Quizfrage; Starten, the amber button in the upper part, names the round with its answers („Quizfrage starten“, „Abstimmung starten“; white on the Kartenblatt: „… anhängen“, „… als Nächstes“, „… übernehmen“) and starts it; first 4 Antworten, Quizfrage, 1 Stimme (owner, 2026-12-19) |
| Nochmal | again | | starts the round that ran last once more |
| Weiter | next | | after a round: the console's next step, the Ablauf's next Karte (named on the button), the Zufallsquiz's next question, else back to Bereit; in the hub's own session on Play; after a Pause it goes on |
| Auflösen | resolve | | closes a Quizfrage with every right answer marked, from the first one on (owner, 2026-12-19); „Auflösen, nur am Hub“ where Auflösung is Nur am Hub |
| Bediener-Haken | operator hook | | the small check mark at the upper right of a Bediener:in's circle; a „K“ at the lower right marks a Kind in the device list (#573) |
| Zone | zone | `display::Zone`, `display::ZoneLayout` | one of the three parts of the screen under the Kopfzeile, always on screen: Geräte, Jetzt, Ablauf from top to bottom (owner, 2026-12-19, in place of the tabs Sitzung, Ablauf, Geräte); a tap makes a zone groß and the other two schmal; each in its own blue |
| Geräte | devices zone | `Zone::Devices` | the top zone: schmal the Geräteleiste, groß every device as a tile with „Alle Geräte“ |
| Jetzt | now zone | `Zone::Now` | the middle zone: the settings line, the round running or Bereit, Aktion wählen, the Presenter-Zeile; only a round's start makes it groß by itself (owner, 2026-12-19) |
| groß, schmal | large, narrow | | the tapped zone and the two others |
| Ausrichtung | orientation | `HubBoard::setLandscape`, NVS `land` | Einstellungen > Anzeige: Hochformat or Querformat, kept after a restart (owner, 2026-12-19); a device's key mapping is its Lage |
| Hochformat, Querformat | portrait, landscape | | the hub's screen 320 × 480 (the standard) or 480 × 320, turned to the right; in Querformat the zones keep their order, Jetzt groß in two columns, Geräte groß in four columns, Ablauf groß with a column at the right; every Blatt on one page, laid out for the width, with two columns where it needs them (owner, 2026-12-20) |
| Ablauf | flow | `HubView::plan`, `Zone::Flow` | the bottom zone: the Zeitstrahl with Play (called Regie until 2026-12-17; in Showtime the next items, at the hub its flow, #593): Zufallsfragen and the hub's own rounds mixed, „+ Zufallsfrage“ and „+ Eigene Frage“ add a Karte at the end, the „+“ at the Jetzt-Marke as the next one |
| Zeitstrahl | timeline | `display::Timeline` | Ablauf from left to right: the past rounds, the Jetzt-Marke with the round running, the planned Karten; a swipe pages it (owner, 2026-12-19) |
| Jetzt-Marke | now mark | | the point on the Zeitstrahl between the past and the planned; the round running stands on it as a card in Jetzt's blue with its steps Gestellt, Zu, Aufgelöst; a tap makes Jetzt groß |
| Karte | card | `display::Flow` | a planned step on the Zeitstrahl: its Symbol, name and its own Anonym, Zeit and Auflösung („wie vorher“ until set); a tap picks it for Früher, Später, Entfernen, Als Nächstes and Ändern (owner, 2026-12-19) |
| Symbol | symbol | `HubUi::_kindGlyph` | the mark of a kind of round on Karten, Zuletzt and the tiles: Sprechblase with the answers' dots (Frage), Würfel (Zufallsfrage), Balken (Skala), Knopf (Hot Button), Hand (Melden); a green tick for what has a right answer, three dots for Stimmen verteilen (owner, 2026-12-19) |
| Rückgängig | undo | `HubUi::_undoCard` | where a Karte left after Entfernen, for 5 s: puts it back at its place with its settings (owner, 2026-12-19) |
| wie vorher | as before | `display::PlanSet` | the value of a Karte's field that is not set: it takes the settings line as it stands when the Karte starts; a set value becomes the settings line's value then (owner, 2026-12-19) |
| Kartenblatt | card sheet | | the grey sheet that plans or changes a Karte („In den Ablauf“, „Als Nächstes“, „Karte ändern“): the line of the Karte's fields, each opening its list („FÜR DIESE KARTE“, „Wie vorher“ first), the tiles of Aktion wählen with white buttons; grey so it never looks like Jetzt |
| Ändern | change | `HubCmd::PlanEdit` | on a picked Karte: opens it on the Kartenblatt and replaces it in its place |
| Play | play | `HubUi::_drawPlay` | the button at the bottom left of Ablauf (in Querformat at the bottom right, groß as wide as the column there), schmal and groß at the same place: the Schritt, der weiterführt in the hub's own session (Stellen, Schließen, Auflösen, Weiter), amber with its word, grey without a step (owner, 2026-12-19) |
| Als Nächstes | up next | | on a picked Karte: makes it the next one; the sheet of the „+“ at the Jetzt-Marke; „Nochmal als Nächstes“ on a past round plans it again as the next Karte (owner, 2026-12-19). Also the question the Zufallsquiz offers next, below a resolved one |
| Stellen | ask | | starts the next Karte of the Ablauf, between rounds, on Play; the Karte flies into Jetzt (owner, 2026-12-17, 2026-12-19) |
| Zeit starten | start the time | `HubCmd::RoundClock` | the amber button of an open round whose time starts nach dem Vorlesen: the time runs from the tap (owner, 2026-12-21) |
| Offen lassen | keep open | `HubCmd::RoundClock` | while a round closes by itself because everybody has answered: it stays open until it is closed by hand (owner, 2026-12-21) |
| Überspringen | skip | | the hub draws another Zufallsfrage in place of the one offered |
| Öffnen | open | `HubUi::_drawCardOpen` | on a picked Karte while the console leads the Ablauf: shows it with the whole question, its answers and what changes the question (#593) |
| Andere Frage | another question | `CardDo::Redraw` | on an opened Karte: another question of the same Kategorie (#593) |
| Art der Frage | kind of question | `CardDo::Style` | on an opened Karte: Normale Frage, Einsatz-Frage or Frage ersteigern, as the console offers them (#593) |
| + Anderes | something else | `HubUi::_drawCardAdd` | while the console leads the Ablauf, beside „+ Zufallsfrage“: opens „In den Ablauf“ with Zufallsfrage, Kategorie wählen, Minispiel, Zwischenstand and Pause (#593) |
| Ansehen | view | `HubCmd::FlowAsk` | on a Tutor-Hub: fetches the text of the next Zufallsfrage from the Haupt-Hub (#593) |
| wartet auf …, … antwortet nicht | waiting, no answer | `HubView::planGrey`, `planLost` | at the top right of the Ablauf of a Tutor-Hub, with the Haupt-Hub's name, and while the console leads, with „Konsole“: a change is under way, its Karte is grey; it did not get through and went back (#593) |
| zuletzt … | last changed by | `HubView::planBy` | the hub that changed the picked Karte last (#593) |
| Presenter-Zeile | presenter line | `HubUi::_drawKeys`, `display::PresenterCtx` | the line at the bottom of Jetzt groß while a Presenter-Buzzer is in the session: its figure and name, then each key that acts now with what it does; the big key does what Play or the amber button does and carries its word („Weiter“, „Stellen“, „Schließen“), the others for example „Überspringen“, „Zurück“, „Richtige“; with the laptop „1 S HALTEN“ and the held keys; a press lights the figure's ring and its entry for 1.5 s; a tap opens the sheet Presenter-Buzzer. Play, or a hub button that does what the big key does, carries the big key's mark (owner, 2026-12-17, 2026-12-19) |
| Schritt, der weiterführt | step that leads on | `Btn::Primary` | the one button filled in amber: what moves the session on, in the hub's own session Play; every other button is an option and outlined, the Einstellungsfelder have a thin line (owner, 2026-12-17) |
| Blatt | sheet | | a page that opens over the zones, with its own title and a cross |
| Alle Geräte | all devices list | | the button at the top of Geräte groß and the list it opens: every device, sorted by Nr., Name, Farbe, Punkte or Akku, each row in the device's state in a round; the circle picks a device, „Alle wählen“ every one; one pick opens its card, several „3 Geräte“ (Blinken, Licht, Parken), none or all „Alle bedienen“ (owner, 2026-12-19) |
| Alle bedienen | operate all | | the sheet for every device: the Standards Lautstärke, Vibration, Helligkeit and Ladeziel, Presenter, Akku, the update of outdated devices, light and switch off for all, Funknetz prüfen, Gerät aufnehmen and Zeichen erklärt (owner, 2026-12-15, 2026-12-16; the sheet Alle Geräte until 2026-12-19) |
| Schnellstart | quick start | `Sheet::Start`, `HubStart` | the way from an empty table to the first question, one Schritt a page, that goes on by itself: „Quiz hier am Hub“, „Mit PowerPoint“, „Eigenes Quiz am Laptop“ or „Selbst programmieren“ ([Hub](hub.md#schnellstart), #582) |
| Gerät aufnehmen | take in a device | | the sheet that gives a device without the network key the key; opens from the last tile of Geräte groß, the foot of Alle Geräte and Alle bedienen; without a key of the hub's own the tile opens the network first |
| Netz verlassen | leave the network | `_confirmKey` | on a buzzer's Mehr: it drops the network key and restarts, so another hub can take it in (Netz abgeben until 2026-12-21) |
| Buzzer eines anderen Hubs | buzzers of another hub | `HubUi::Sheet::Move`, `core::move`, `fleet::MoveKey` | the sheet that takes in buzzers whose hub is gone: Großer Knopf and Mitte held for 5 s at the buzzer, then a tap at the new hub (owner, 2026-12-22, #586; [Hub](hub.md#buzzers-of-another-hub)); opens from Kein Buzzer wach, Noch kein Funknetz, Funknetz and Gerät aufnehmen |
| sucht einen neuen Hub | looks for a new hub | `core::move::Msg::Seek` | the state of such a buzzer after it found no hub of its own: its ring breathes white, the Säule shows the time left; it keeps its key until a hub takes it in |
| LÄDT, VOLL, USB-MODE | charging, full, USB mode | `d.charging`, `d.usbData` | on a device's tile and card while it is on the cable: current flows into the battery; the battery takes none; a computer is on the data lines (owner, 2026-12-15) |
| Werkseinstellung | factory reset | | planned (#584): the third step of Löschen in Einstellungen, after Ergebnisse and Gruppen; takes the WLAN, the Funknetz and the hub's name too, keeps what the SD-Karte came with |
| Knopf | button | | a tappable field; manuals write its label in quotes: „Aktion wählen“ |
| Info | info sheet | | part of Einstellungen (#590): the rows Strom, SD-Karte and Laptop on its page Hub |
| Pause | pause | `Bridge::pause`, `game pause`, `session.set` `paused` | the session stands still, started at the hub, on the Presenter-Buzzer (Mitte held 1 s), in the console or by a game: the round's time stops, no key answers, the buzzers show their keys for trying out; every screen shows its Pausenblatt until Weiter (owner, 2026-12-21). Between two rounds the session is Bereit |
| Pausenblatt | pause sheet | `HubUi::_drawPausePage`, `HubPause.h` | the page a screen shows in the Pause: the picture of the buzzer as it is held now, who holds it how in numbers, what each key does, the Hilfe-Taste and Helligkeit, and whether everyone is there (dabei, Empfang, Akkus); never the standings (owner, 2026-12-21) |
| Bedienhilfe | key help | | the small picture of the buzzer with what its keys do now, on every screen a room looks at; it moves to a corner and hides (owner, 2026-12-21). At the hub „Tasten“ in the header opens it large, as „Tasten und Haltung“ |
| Buzzer teilen | shared buzzers | `share::Mode`, `game share`, `session.set` `shared` | the option for more people than buzzers, off in every new session (owner, 2026-12-21): each person at the buzzer answers in turn and passes it on (weiterreichen). Aus, Zahl am Buzzer einstellen, An ([shared-buzzers.md](shared-buzzers.md)) |
| Person 1 to Person 4 | person | `share::personOf`, `person` | who shares a buzzer: a part of the ring and a colour each, named after the buzzer: „Fuchs“, „Fuchs 2“ |
| Hilferuf | help call | `input` type `help` | the red strip over the zones after a press of the Hilfe-Taste: who, how long ago, „OK“ takes it away |
| Ereignisse, „Ereignisse holen“ | events | `fleet::TraceKind`, `HubUi::Sheet::Events` | what a buzzer noted about itself (starts, battery, way to the hub, reception, keys pressed, how it was held); fetched with the button under Mehr > Details, also in the technical log as `verlauf` (#602) |
| Weg zum Hub, Wegwechsel | way to the hub, parent change | `failed`, `switches` | the device a buzzer sends through, or the hub itself; a Wegwechsel is a new one |
| verloren | lost | `failed` | a send of the buzzer that got no ACK; the column Verloren of the technical log counts them |
| Marke | marker | `marker.set`, `hub mark` | a moment a program notes with a running number, in the technical log and in the bridge's diagnostic file (#604) |
| liegt still, liegt unruhig, in der Hand, wird getragen, liegt auf der Vorderseite | still, restless, held, carried, face down | `fleet::Rest`; `still`, `restless`, `held`, `carried`, `face-down` | the rest state of a buzzer, provisional until its thresholds are measured (#601); its orientation is the Lage |
| Einstellungen | settings sheet | | drops in from the top with a tap on the Insel (owner, 2026-12-19); holds name, role, radio network, USB drive, power, firmware, display (with Akku oben: Prozent or Restzeit), info, WLAN and Zurücksetzen; replaces the tab Hub (#590) |
| Firmware | firmware sheet | `HubUi::_drawFirmware`, `display::HubUpdView` | opens from the tile Firmware in Einstellungen, page Hub: the version of this hub, „Nach Updates suchen“ with its result, and while an update for several devices runs how far each one is ([Hub](hub.md#update-over-the-internet)) |
| Nach Updates suchen | look for updates | `HubCmd::Kind::UpdLook`, `HubUpdateJob` | the hub asks its own source (the releases, or the PR of its build) for a newer version; it also does so by itself once a day |
| Weboberfläche | web interface | `upd::webUiMissing`, `littlefs.bin` | the part of an update after the firmware; „Weboberfläche fehlt noch“ (at the device „wird nachgeladen“): the firmware is in and runs, the device loads the rest at the next chance |
| Mehr | more | `HubUi::_drawSettingsMore` | the third page of Einstellungen: Datum und Uhrzeit, what the hub does without a touch, Diagnose speichern. On a device's card „Mehr“ opens its values |
| Datum und Uhrzeit | date and time | `HubUi::Sheet::Clock` | the sheet that sets the hub's clock by hand; it also opens once when a Sitzung starts and the hub has no date |
| Uhr-Chip | clock chip | `timesync::pcf85063` | the chip on the hub's board that keeps the time over a restart |
| Diagnose, „Diagnose speichern“ | diagnosis | `display::HubDiag`, `diagnose.txt` | one text file on the SD-Karte for the search of a fault, to mail from the Laptop; without answers, sessions, groups, WLAN names and passwords ([Technical log](techlog.md#diagnosis)) |
| Ausschalten | switch off | `HubUi::Sheet::Off` | the sheet behind Alle bedienen > Ausschalten: „Alle ausschalten“ for the devices, „Hub ausschalten“ for this hub, each with how it goes on again |
| Zurücksetzen | reset sheet | `HubReset`, `HubWipe` | in Einstellungen, page Hub, on the main hub outside a session: the three delete levels Ergebnisse löschen, Gruppen löschen and Werkseinstellung, each with the ones before it (owner, 2026-12-12, #584; [Hub](hub.md#hand-the-kit-on)) |
| Ergebnisse löschen | delete results | `HubReset::Results` | the first level: the sessions of every group, the technical log and the released results; what each group has played stays |
| Gruppen löschen | delete groups | `HubReset::Groups` | the second level: also every group with its own questions and all played lists |
| Werkseinstellung | factory reset | `HubReset::Factory` | the third level: also WLAN, network key, name and settings of the hub; held for 3 s, after the offer to send the devices out of the network („Netz verlassen“) |
| USB-Laufwerk | USB drive | | the read-only drive the hub shows on a Laptop after „An Laptop“; with an SD-Karte with two parts only the first one |
| SD-Karte mit zwei Teilen | card with two parts | `cardlayout::Layout` | an SD card whose first part the Laptop sees and whose second part keeps Protokolle, technical log and played lists on the hub ([Hub](hub.md#sd-card-with-two-parts), #584) |

## Pictures

One picture of the buzzer serves Rev 1 and Rev 2, on every screen, in every
manual, on slides and in games. `tools/buzzer-picture`
draws it from a state (pose, keys, ring, column, labels) and a look (the
design's colours, Rev 1 or Rev 2, side keys). Applications keep a copy of
that file and draw no buzzer of their own; the Spielwiese has its copy too.

| File | What it shows |
|---|---|
| [pictures/buzzer.svg](pictures/buzzer.svg) | the whole buzzer hochkant from above: Säule, Ring, Großer Knopf, Kreuz |
| [pictures/buzzer-quer.svg](pictures/buzzer-quer.svg) | the same held quer |
| [pictures/buzzer-parts.svg](pictures/buzzer-parts.svg) | hochkant with every part named |
| [pictures/buzzer-quer-parts.svg](pictures/buzzer-quer-parts.svg) | quer with the parts a game names |
| [pictures/buzzer-side-keys.svg](pictures/buzzer-side-keys.svg) | hochkant with the Hilfe-Taste and R2 (Helligkeit) as placed on Rev 2 |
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
- A page of the hub that asks for a certain key shows the buzzer with that
  key lit: the Schnellstart, „Gerät aufnehmen“, „Am Buzzer selbst“, and the
  Ein-Taste with an arrow where a buzzer has to wake.

## Modes

How the buzzers are used. The hub names the mode in Ablauf and in
Einstellungen beside Laptop, and the session log and the session report
name it. Every mode works with the
presenter's own questions, slides, quizzes and games; the kit's catalog and
examples fill gaps and serve demos.

| German | English | Code | What it is |
|---|---|---|---|
| Direkt | direct | `direct` | the hub alone, no computer: free questions, scales with a chosen range, questions from the catalog |
| Präsentation | presentation | `presentation` | question slides in the presenter's own presentation, designed in the presentation program (PowerPoint today; Keynote and LibreOffice Impress planned); the console runs alongside |
| Showtime | showtime | `showtime` | quizzes, rounds and games in real time on a browser screen at the projector |
| API | API | `api` | the presenter's own program over the Buzzer API |

## Session

| German | English | Code | What it is |
|---|---|---|---|
| Sitzung | session | `session` | everything from the start to the end, with its login and its rounds |
| Sitzung A | session letter | | the session's name on the hub: A in the room colour of a new hub (yellow), B, C … for breakouts in their colour; the session number stays in the radio frames and logs (owner, 2026-12-15) |
| Anmeldung | login | `login` | players join with a key press |
| dabei | in | | said of a buzzer that has joined the session at the Anmeldung |
| Runde | round | `round` | one question or task with its answers |
| Quizrunde | quiz block | | several questions in a row with their rules before and a Zwischenstand after, in Präsentation and Showtime |
| Rundenart | round kind | `kind` | Ja / Nein, Auswahl, Skala, Schnellrunde, Schätzen, Position, Melden, Video begleiten |
| Melden | raise | preset `raise` | hands up in a normal lesson: the big button raises a hand, Mitte takes it down; the hub lists the hands in their order with the time each waits, the first marked; no points, no verdict, no end time |
| Drannehmen | call on | `answering` | the presenter picks a raised hand: that buzzer shows it is its turn, its hand goes down |
| Alle runter | all hands down | | starts the Melden round afresh: every hand goes down |
| Quiz | quiz | | rounds with points, from the catalog or from the presenter's own questions |
| Quizfrage | quiz question | | a round with one or more right answers: 4 Antworten, 3 Antworten or Wahr/Falsch; the hub asks for them during the question, each tap marks one or takes it out, Auflösen from the first; the Frage with Richtige Antworten ab 1 (owner, 2026-12-19) |
| Mehrere richtig | several right | `multi` | a Quizfrage with more than one Richtige Antwort, from 3 Antworten: every player gives one answer, each right one counts; the hub ticks each right answer; while a device of an older firmware plays it resolves at the hub only and names those devices (owner, 2026-12-19) |
| Abstimmung | poll | | a round without a right answer: Ja / Nein, 3 or 4 Antworten; the Frage with 0 Richtige Antworten |
| Stimmen verteilen | votes | preset `votes` | an Abstimmung in which every person has 2-6 Stimmen (3 at the hub, row Stimmen of the Frage) and puts them on the Antworten with the cross, several on the same one too; Mitte held 1 s takes them all back; what lights at the close counts, Stimmen not given lapse (owner, 2026-12-19) |
| Stimme | vote | | one of the Stimmen a person puts on the Antworten in Stimmen verteilen |
| Hot Button | hot button | | Schnellrunde and Melden as one tile in Aktion wählen |
| Zufallsfrage | random question | | a question from the Katalog out of the allowed categories, started from Aktion wählen or as a step of the Ablauf |
| Kennenlernfrage | get-to-know question | `display::HubMeet` | a question without a right answer from the file for workshops on the SD-Karte: a Skala with its Pole, Ja / Nein or 3 to 4 Antworten; picked by Anlass and Kategorie in Aktion wählen, seen before it is asked, once per Gruppe (owner, 2026-12-21) |
| Anlass | occasion | `anlass` | what a Gruppe is here for: Arbeit, Jugend or Freizeit; picks which Kennenlernfragen come (owner, 2026-12-21) |
| Anschlussfrage | follow-up question | `danach` | the Kennenlernfrage that shows what the Gruppe estimated before: first „Wie viele hier …?“, then Ja / Nein for everyone (owner, 2026-12-21) |
| Pol | pole | `pole` | the words at the two ends of a Kennenlernfrage's Skala |
| Proberunde | practice round | `HubCmd::Practice` | one Ja / Nein before the first round that shows who can answer; no points, no number, not in the Protokoll, marked „Probe“ (owner, 2026-12-21) |
| nach dem Vorlesen | after reading aloud | `HubView::readFirst` | the Zeit of a round starts with „Zeit starten“; the buzzers answer from the start of the round. The other choice is „sofort“ (owner, 2026-12-21) |
| Zufallsquiz | random quiz | | catalog questions one after another in a session; its categories are the allowed categories on Ablauf; the hub's own rounds in between keep it |
| Katalog | catalog | | the questions that come with the kit, to fill gaps and for demos |
| Kategorie | category | `category` | a part of the Katalog, also where the Teilnehmende choose what comes next |
| Fragenstufe | question level | `display::QuizLevel` | which questions of the Katalog come: Kinder, Jugend, Normal, Hardcore |
| Jugend | youth | `jugend` | the Fragenstufe for 12 to 16 years: only questions marked for it; Bonus stays locked as at Kinder (owner, 2026-12-21). Also one Anlass of the Kennenlernfragen |
| Bonus | bonus | | catalog categories not for every audience (a level other than `familie` and `standard`), listed below the regular ones; each is switched on by itself, never at the levels Kinder and Jugend, and all are off after a hub start and at the end of a session (#592) |
| Glücksrad, Slotmaschine | wheel, slot machine | `los` | two ways the Leinwand draws lots: a Kategorie, a Minispiel or a person; not a round by themselves |
| Spur für Spur | track by track | `spuren` | music quiz: a song starts with one instrument, the next Spur joins until someone knows it |
| Profil-Quiz | profile quiz | `profil` | questions without right answers whose Auswertung gives each person and the group a type |
| Eigene Fragen | own questions | | questions the presenter writes |
| Gruppe | group | | the people who get each question of the Katalog once, such as a class; it has its own folder on the SD-Karte |
| Team | team | | several buzzers that score together in a Sitzung |
| Raum | room | | the people around one Haupt-Hub; each Raum has its own Sitzung and its Raumfarbe |
| Spielleitung | presenter | | the person who runs the session |
| Teilnehmende | participants | `player` | the people with a buzzer in the session; in a Minispiel Mitspielende |
| Rolle | role | | what a device does in the session: Teilnehmer:in, Bediener:in or Presenter-Buzzer; set on its card at the hub (#573) |
| Teilnehmer:in | participant | | the role of a person who plays and answers; the default |
| Bediener:in | operator | `operator` | a person who also moves the session on between rounds; holds for one session (#573) |
| Kind | kid | `kid` | a person marked as a child, so games and the quiz can balance for it; holds for one session (#573) |
| Bedienen | operating | | the session's setting on the hub: Nur Presenter, Mit Bediener:innen, Alle; who besides the hub and the Presenter-Buzzer moves the session on in „Bereit“ (#573) |
| Protokoll | session log | `protokoll.csv`, `HubLog` | what the hub writes for each session on the SD card, a folder in the `sitzungen` of the picked group; also the entry on Sitzung and in a group's sheet and the sheet it opens: the group's saved sessions, each with what it holds (mode, Teilnehmende, minutes, rounds) and opening its Gespielte Runden, deleted one by one at the bin after a confirmation (owner, 2026-12-16, #622) |
| Sitzung beendet | session ended | `Sheet::End`, `HubEnd` | the page the hub shows by itself after a session with at least one round: minutes, Teilnehmende, rounds, the Endstand, „Runden ansehen“, „Mitnehmen“, „Behalten oder löschen?“ and „Neue Sitzung“; closing it keeps the session. Outside a session „Letzte Sitzung“ in Jetzt opens it again until the next one starts (owner, 2026-12-21) |
| Mitnehmen | take along | `Sheet::Take`, `HubTake` | the one step that brings a session's result to a Laptop: it does Ergebnis freigeben, gives the Laptop the SD-Karte or says how to read it, names the file and then asks „Behalten oder löschen?“ (owner, 2026-12-21) |
| Ergebnis freigeben | release a result | `HubCmd::SessionRelease` | what „Mitnehmen“ does first: it copies the session's protokoll.csv into the Ergebnisordner; a green check marks the session in Protokoll, an amber one says the Protokoll got new rows since; „Freigabe zurücknehmen“ below its Gespielte Runden deletes the copy (owner, 2026-12-12, #584) |
| Auswertung | evaluation sheet | | the sheet behind „So kommst du an die Auswertung“ in Protokoll: how the Protokoll comes about and where a computer finds protokoll.csv (#622) |
| Ergebnis | result | | what one session produced |
| Bericht | session report | | the result as slides, web page and table |
| Ergebnisordner | result folder | `/ergebnisse/<Sitzung>/` | „Mitnehmen“ puts it on the hub's USB drive: the Bericht as slides and web page and the table, each with names and anonymous; nobody picks formats (owner, 2026-12-12). Today it holds the table, protokoll.csv |
| Video begleiten | follow a video | `video` | a round as long as a video: every press of the Großer Knopf marks the moment of the video (owner, 2026-12-15) |
| Zeitkurve | time curve | | the result of Video begleiten: how many players pressed in each stretch of the video, and per topic of the Videoskript |
| Videoskript | video script | | the topics of a video, each with the time it starts, such as „1:20 Grundlagen“ |
| Richtige Antwort | right answer | `correct` | an answer of an Auswahl or Ja / Nein that counts as right, one or more; the target of a Skala or Schätzen |
| Urteil | verdict | `verdict` | richtig or falsch for one player in a Schnellrunde |
| Auflösung | reveal | `reveal` | showing what was right, on every buzzer („An alle“) or only at the hub („Nur am Hub“: the buzzers keep showing their own choice) |
| Lösung | solution | `solution` | what was right in words, as the Auflösung shows it on the Leinwand and the Pult |
| Zwischenstand, Endstand | standings, final standings | | the points of the Teilnehmende or Teams after a Quizrunde and at the end of a Quiz; at the hub the Endstand is on Sitzung beendet, the same score shares a place, and it is kept until the next session only, the Protokoll holds sums |
| Korrigieren | correct | `correction` | changing a right answer, a verdict or the Auflösung afterwards ([Corrections](#corrections)) |
| Streichen | strike | `strike` | a round stays in the log and counts nowhere ([Corrections](#corrections)); „Streichen zurücknehmen“ lets it count again |
| Gestrichen | struck | `struck` | a round after Streichen: its card in Ablauf crossed out by a line, in the log a row „Gestrichen“ |
| Urteil zurück | take the verdict back | `VerdictBack` | the last Urteil of the running Schnellrunde goes, its player is asked again; on the Presenter-Buzzer Mitte |
| Gespielte Runden | past rounds | `HubRounds`, `HubLogBook` | the list of the rounds that are over, each opening its result, from there „Korrigieren“ and „Streichen“: of the running session with a laptop and on a Tutor-Hub without the list (else they stand left of the Jetzt-Marke), of a saved session in Protokoll |
| Ohne Sitzung | without a session | `HubAside`, `Sheet::Aside` | what the buzzers do outside a Sitzung, from the small key beside „Sitzung starten“: Feedback, Finde deine Gruppe, Farben-Crash ([room-games.md](room-games.md)) |
| Feedback | feedback | `AsideMode::Feedback` | up to three buzzers hang on the wall and count presses in red, yellow and green, also with the hub switched off; „Beenden und speichern“ puts the counts in the Protokoll |
| Feedback-Buzzer | feedback buzzer | `HubDev::feedback()` | a buzzer that counts for Feedback; it takes no part in a Sitzung until Feedback ends |
| Rückmeldung | response | | one press at a Feedback-Buzzer |
| Finde deine Gruppe | find your group | `AsideMode::Groups` | every buzzer shows one of 2 to 6 groups by colour and by the number of strokes in the Säule; „Neu mischen“ deals again |
| Farben-Crash | colour crash | `AsideMode::Crash` | two people with the same colour bump their buzzers; one total for everybody |
| Treffer | hit | | a bump of two buzzers with the same colour in Farben-Crash |
| Sichtbar, Anonym, Hardware-anonym | visible, hidden, secret | `visible`, `hidden`, `secret` | the anonymity levels ([Anonymity](buzzer-api/anonymity.md)); until 2026-12-15 Verborgen and Geheim (owner, 2026-12-15) |

## Kit papers

| German | English | Code | What it is |
|---|---|---|---|
| Anleitung | manual | | the same printed guide in every kit, without fields that change per kit |
| Rückmeldebogen | feedback form | | page of the Anleitung with tick boxes, filled in by the borrower |
| Verleihbogen | lending form | | a sheet of its own, kept by the lender: devices, to whom, when, where, out and return |
| Ladekabel | charging cable | | grey, charges only |
| Datenkabel | data cable | | blue, connects the hub to a computer |
| Koffer | case | | what is lent: buzzers, hub, cables and Anleitung together |

## Programs and networks

| German | English | Code | What it is |
|---|---|---|---|
| Konsole | console | | the program on the computer for the browser screen and the presentation program |
| Laptop | computer | | the computer the Konsole runs on, on the hub's Datenkabel |
| Hub ist älter als …, … ist älter als der Hub | which part is older | `game::LinkFit` | the line on the page with the Laptop and in Einstellungen when the hub and the Programm on the Laptop do not fit, with where to update ([USB link](usb-link.md#which-part-is-older)) |
| Leinwand | screen | | the browser page on the projector |
| Pult | desk | `/moderator` | the Spielleitung's own page on the Laptop: Lösung, next step, notes |
| Regie | second desk | `regie` | the Pult on a second Laptop in the same WLAN |
| Minispiel | minigame | `minigames` | a short game on the Leinwand that every buzzer steers a Figur in |
| Umkleide | changing room | `umkleide` | where every person picks something for their Figur at the buzzer: Figur wählen, Garderobe, Belohnung |
| Garderobe | wardrobe | `garderobe` | the clothes a Figur owns: Kopf, Oberteil, Schuhe; looks only, never points or speed |
| Crew | crew | | the people who steer one Figur together in a Minispiel |
| Brücke | bridge | | the program between other programs and the hub ([Buzzer API](buzzer-api/README.md)) |
| Spielwiese | playground | | the bridge's test page in the browser |
| Funknetz | radio network | `net` | the encrypted network of hub and buzzers, for playing; works without a router and without internet. People mix it up with the WLAN, so both sheets say in one line what theirs is for |
| Netzschlüssel | network key | | the key of that network |
| WLAN | WiFi | `display::HubWlanView` | the router's network, for updates only; Einstellungen > Hub > WLAN (#585). Always "das WLAN", never "Wi-Fi" or "Internet"; one in the list is "ein Netz" |
| Gemerkte Netze | stored networks | `Config::wifiNetworks` | the WLANs a hub or device stores, five at most; "Vergessen" deletes one |
| Anderes Netz | other network | | types the name of a WLAN that hides it |
| An alle Geräte geben | give to all devices | core `wifi` | the hub's WLANs to every device and hub of its Funknetz, in place of their own; "haben es" are those that stored them |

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
  a correction after a release turns its check amber at once; „Mitnehmen“
  releases the session again and replaces the released files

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
