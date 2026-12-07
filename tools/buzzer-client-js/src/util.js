// Event handlers shared by Hub and Round.
/* global queueMicrotask */

/** What a wait test returns while its condition does not hold yet. */
export const WAIT = Symbol('wait');

// Adds fn for an event name ('*' for every event); returns its unsubscribe.
export function subscribe(handlers, event, fn) {
  if (typeof fn !== 'function') throw new TypeError('fn must be a function');
  if (!handlers.has(event)) handlers.set(event, new Set());
  const set = handlers.get(event);
  const entry = (data, message) => fn(data, message);
  set.add(entry);
  return () => {
    set.delete(entry);
  };
}

// Calls the handlers of message.ev and of '*' with (data, message). A handler
// that throws does not stop the others; its error is thrown again on its own,
// as an EventTarget does.
export function emit(handlers, message) {
  for (const name of [message.ev, '*']) {
    for (const fn of [...(handlers.get(name) ?? [])]) {
      try {
        fn(message.data, message);
      } catch (err) {
        queueMicrotask(() => {
          throw err;
        });
      }
    }
  }
}
