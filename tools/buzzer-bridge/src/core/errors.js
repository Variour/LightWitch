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
