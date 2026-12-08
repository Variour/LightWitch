// An error a command answers with: { code, message }, plus `field` when the
// gateway named the field it refused.
export class ApiError extends Error {
  constructor(code, message, field) {
    super(message);
    this.code = code;
    if (field) this.field = field;
  }
}

export const bad = (message) => new ApiError('bad_args', message);

// A refusal of the gateway as the API reports it: its code and field; a
// gateway that is away or silent as `gateway`.
export const gatewayError = (err) =>
  new ApiError(err.code === 'offline' || err.code === 'timeout' ? 'gateway' : err.code || 'gateway', err.message, err.field);
