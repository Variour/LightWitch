/**
 * An error of the Buzzer API. `code` is the bridge's error code
 * (docs/buzzer-api/commands.md#errors) or one of the client's own:
 * `timeout` (a wait ran out) and `closed` (the connection is closed).
 */
export class ApiError extends Error {
  /**
   * @param {string} code error code, e.g. `bad_args`
   * @param {string} message human-readable text
   */
  constructor(code, message) {
    super(message);
    this.name = 'ApiError';
    /** @type {string} */
    this.code = code;
  }
}
