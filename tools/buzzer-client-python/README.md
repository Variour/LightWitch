# Buzzer API client for Python

`lightwitch_buzzer` is a small synchronous Python library for the
[Buzzer API v1](../../docs/buzzer-api/README.md): it connects to the buzzer
bridge, keeps its state current, runs rounds and hands you their results.

## Install

From this folder, with Python 3.9 or later:

```
pip install .
```

## Example

```python
from lightwitch_buzzer import connect

with connect(client="my-quiz") as hub:
    hub.open_session()                        # buzzers join with the big button
    hub.wait_for("player.joined", timeout=60)
    rnd = hub.start_choice(4)                 # answers on up, right, down, left
    hub.wait_for("input", lambda d: d["type"] == "choice", timeout=60)  # the first answer
    rnd.reveal("right")                       # closes the round, shows right and wrong
    print(rnd.result(timeout=5))
```

The [Python client](../../docs/buzzer-api/python.md) page has a full quiz,
every function and the threading rules.

## Tests

The tests start the real bridge with its simulator:

```
cd ../buzzer-bridge && npm ci && cd ../buzzer-client-python
pip install -e .
python -m unittest discover -s tests
```
