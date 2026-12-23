# sd-card

Makes the image of a hub SD card with two parts: a laptop at the hub's USB
drive sees the first one, the second one keeps the session logs, the
technical log and the played lists (see "SD card with two parts" in
[docs/hub.md](../../docs/hub.md)).

```
python3 tools/sd-card/sd_card.py hub-card.img
```

Python 3.8 or later, no packages. `--public` and `--private` set the sizes in
MB (default 3072 and 512); the rest of a larger card stays unused.

Writing the image erases the card:

1. Copy the card's folders to the computer.
2. Write the image with an imager, for example Raspberry Pi Imager ("Use
   custom") or balenaEtcher.
3. Copy the folders back onto the drive `HUB`, without `sitzungen`, `technik`
   and the `sitzungen` folders inside `gruppen`.
