import { useMemo } from 'react';
import { EmptyState } from './Panel.jsx';

/**
 * Side-by-side original vs optimized three-address code, with changed lines
 * highlighted, plus the per-pass change log and the statistics.
 *
 * The diff is a plain longest-common-subsequence over the rendered instruction
 * text. That is enough to mark what the optimizer did without pulling in a diff
 * library, and it keeps the highlighting honest: a line is only marked when its
 * text really differs.
 */
function diffLines(before, after) {
  const n = before.length;
  const m = after.length;

  // LCS table. The IR of a teaching program is small, so the quadratic table is
  // not worth optimizing away; it is capped so a pathological input cannot
  // allocate an enormous matrix.
  if (n * m > 4000000) {
    return {
      left: before.map((text) => ({ text, state: 'same' })),
      right: after.map((text) => ({ text, state: 'same' })),
    };
  }

  const table = Array.from({ length: n + 1 }, () => new Uint32Array(m + 1));
  for (let i = n - 1; i >= 0; i -= 1) {
    for (let j = m - 1; j >= 0; j -= 1) {
      table[i][j] =
        before[i] === after[j]
          ? table[i + 1][j + 1] + 1
          : Math.max(table[i + 1][j], table[i][j + 1]);
    }
  }

  const left = [];
  const right = [];
  let i = 0;
  let j = 0;
  while (i < n && j < m) {
    if (before[i] === after[j]) {
      left.push({ text: before[i], state: 'same' });
      right.push({ text: after[j], state: 'same' });
      i += 1;
      j += 1;
    } else if (table[i + 1][j] >= table[i][j + 1]) {
      left.push({ text: before[i], state: 'removed' });
      i += 1;
    } else {
      right.push({ text: after[j], state: 'added' });
      j += 1;
    }
  }
  while (i < n) {
    left.push({ text: before[i], state: 'removed' });
    i += 1;
  }
  while (j < m) {
    right.push({ text: after[j], state: 'added' });
    j += 1;
  }
  return { left, right };
}

function CodeColumn({ title, lines }) {
  return (
    <div>
      <div className="diff-head">{title}</div>
      <pre className="code-block">
        {lines.length === 0 ? (
          <span className="muted">(empty)</span>
        ) : (
          lines.map((line, index) => (
            <div className={`code-line ${line.state}`} key={`${index}-${line.text}`}>
              <span className="idx">{index}</span>
              <span>{line.text}</span>
            </div>
          ))
        )}
      </pre>
    </div>
  );
}

export default function OptimizerDiff({
  original = [],
  optimized = [],
  log = [],
  stats,
  appliedPasses = [],
  optimizeEnabled = true,
}) {
  const beforeText = useMemo(() => original.map((i) => i.text), [original]);
  const afterText = useMemo(() => optimized.map((i) => i.text), [optimized]);
  const { left, right } = useMemo(() => diffLines(beforeText, afterText), [beforeText, afterText]);

  if (!original.length) {
    return (
      <EmptyState title="Nothing to optimize">
        Optimization runs on the intermediate code, so the program has to compile first.
      </EmptyState>
    );
  }

  const reduction = stats?.reductionPercent ?? 0;

  return (
    <>
      <div className="stats-row">
        <div className="stat">
          <div className="stat-value">{stats?.instructionsBefore ?? original.length}</div>
          <div className="stat-label">Before</div>
        </div>
        <div className="stat">
          <div className="stat-value">{stats?.instructionsAfter ?? optimized.length}</div>
          <div className="stat-label">After</div>
        </div>
        <div className={`stat${reduction > 0 ? ' good' : ''}`}>
          <div className="stat-value">{reduction.toFixed(1)}%</div>
          <div className="stat-label">Reduction</div>
        </div>
        <div className="stat">
          <div className="stat-value">{stats?.iterations ?? 0}</div>
          <div className="stat-label">Sweeps</div>
        </div>
        <div className="stat">
          <div className="stat-value">{log.length}</div>
          <div className="stat-label">Rewrites</div>
        </div>
      </div>

      {!optimizeEnabled && (
        <div style={{ padding: '10px 12px 0' }}>
          <div className="banner info">
            <span>
              Optimization is switched off, so both columns show the same code. Turn it on to see
              the passes at work.
            </span>
          </div>
        </div>
      )}

      {appliedPasses.length > 0 && (
        <div className="applied-passes">
          {appliedPasses.map((pass) => (
            <span className="applied-pass" key={pass}>
              {pass}
            </span>
          ))}
        </div>
      )}

      <div className="diff-grid">
        <CodeColumn title="Original" lines={left} />
        <CodeColumn title="Optimized" lines={right} />
      </div>

      <div className="diag-group-title">What changed, and why ({log.length})</div>
      {log.length === 0 ? (
        <EmptyState title="No rewrites">
          {optimizeEnabled
            ? 'None of the enabled passes found anything to improve in this program.'
            : 'Optimization is switched off.'}
        </EmptyState>
      ) : (
        <div className="pass-log">
          {log.map((change, index) => (
            <div
              className={`pass-entry${change.removed ? ' removed' : ''}`}
              key={`${change.pass}-${index}`}
            >
              <div className="pass-head">
                <span className="pass-name">{change.passDisplay}</span>
                <span className="sweep">
                  sweep {change.iteration} &middot; instruction {change.index}
                </span>
              </div>
              <div className="transform">
                <span className="before">{change.before}</span>
                {change.removed ? (
                  <span className="muted">removed</span>
                ) : (
                  <>
                    <span className="muted">→</span>
                    <span className="after">{change.after}</span>
                  </>
                )}
              </div>
              <div className="why">{change.explanation}</div>
            </div>
          ))}
        </div>
      )}
    </>
  );
}
