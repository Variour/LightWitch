# techlog

Reads the hub's technical log (`/technik/*.csv` on the hub's SD card, see
[docs/techlog.md](../../docs/techlog.md)) and prints per device the mean
battery current per mode, the learned capacity, and for a quiz evening, a
workshop day and two workshop days whether the store charge target is
enough or the event target is needed.

```
python3 tools/techlog/techlog.py /Volumes/HUB/technik/*.csv
```

Python 3.8 or later, no packages. Modes without enough data (10 min per
device) use the fleet's mean, then the estimates from the data sheets.
