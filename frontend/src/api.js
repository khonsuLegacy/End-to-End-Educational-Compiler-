// =============================================================================
//  api.js -- the only place that talks to the backend.
//
//  Every call goes to a relative "/api/..." URL. In development Vite proxies
//  that to the Crow server on :8080; in production Crow serves this bundle
//  itself, so the same paths work with no configuration.
//
//  NOTE: the frontend never compiles anything. It renders exactly what the C++
//  engine returns -- there is no parser, no optimizer and no evaluator in this
//  codebase.
// =============================================================================

/** Thrown for anything the UI should show as "the request failed". */
export class ApiError extends Error {
  constructor(message, { status = 0, hint = '', unreachable = false } = {}) {
    super(message);
    this.name = 'ApiError';
    this.status = status;
    this.hint = hint;
    this.unreachable = unreachable;
  }
}

const JSON_HEADERS = { 'Content-Type': 'application/json' };

async function request(path, { method = 'GET', body, signal } = {}) {
  let response;
  try {
    response = await fetch(path, {
      method,
      headers: body ? JSON_HEADERS : undefined,
      body: body ? JSON.stringify(body) : undefined,
      signal,
    });
  } catch (error) {
    if (error.name === 'AbortError') {
      throw error;
    }
    // fetch only rejects when the request never reached a server.
    throw new ApiError('Cannot reach the compiler backend.', {
      unreachable: true,
      hint:
        'Start it with  ./build/bin/educ_server  (or scripts/run-dev.sh) and make sure it is ' +
        'listening on port 8080.',
    });
  }

  const text = await response.text();
  let payload = null;
  if (text) {
    try {
      payload = JSON.parse(text);
    } catch {
      throw new ApiError(
        `The backend returned something that is not JSON (HTTP ${response.status}).`,
        { status: response.status },
      );
    }
  }

  if (!response.ok) {
    // A compile with errors comes back as 200 with success:false, so reaching
    // here means the REQUEST was wrong, not the program.
    throw new ApiError(payload?.error ?? `Request failed with HTTP ${response.status}.`, {
      status: response.status,
      hint: payload?.hint ?? '',
    });
  }

  return payload;
}

export function getHealth(signal) {
  return request('/api/health', { signal });
}

export function getExamples(signal) {
  return request('/api/examples', { signal });
}

export function getHistory(limit = 25, signal) {
  return request(`/api/history?limit=${encodeURIComponent(limit)}`, { signal });
}

/**
 * Runs the full pipeline.
 * @param {string} source
 * @param {{optimize?: boolean, passes?: string[], runProgram?: boolean, registers?: number,
 *          fuseComparisons?: boolean}} options
 */
export function compile(source, options = {}, signal) {
  return request('/api/compile', { method: 'POST', body: { source, options }, signal });
}

export function tokenize(source, signal) {
  return request('/api/tokens', { method: 'POST', body: { source }, signal });
}

export function parse(source, signal) {
  return request('/api/parse', { method: 'POST', body: { source }, signal });
}

export function analyze(source, signal) {
  return request('/api/analyze', { method: 'POST', body: { source }, signal });
}

/** The five optimization passes, in the order the GUI lists them. */
export const PASSES = [
  { id: 'constant-folding', label: 'Constant folding' },
  { id: 'constant-propagation', label: 'Constant propagation' },
  { id: 'algebraic-simplification', label: 'Algebraic simplification' },
  { id: 'common-subexpression-elimination', label: 'Common subexpression elimination' },
  { id: 'dead-code-elimination', label: 'Dead code elimination' },
];
