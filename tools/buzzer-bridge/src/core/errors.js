// An error a command answers with: { code, message }.
export class ApiError extends Error {
  constructor(code, message) {
    super(message);
    this.code = code;
  }
}

export const bad = (message) => new ApiError('bad_args', message);
