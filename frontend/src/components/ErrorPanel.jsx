import { CheckCircle2, CircleAlert, TriangleAlert } from 'lucide-react';
import { EmptyState } from './Panel.jsx';

const GROUPS = [
  { kind: 'lexical', title: 'Lexical errors' },
  { kind: 'syntax', title: 'Syntax errors' },
  { kind: 'semantic', title: 'Semantic errors' },
  { kind: 'internal', title: 'Runtime and internal' },
];

/**
 * Diagnostics grouped by the phase that produced them, colour-coded by
 * severity, and clickable to jump to the offending line. Each entry shows the
 * hint the backend attached -- a message without a suggested fix is only half
 * an error message.
 */
export default function ErrorPanel({ diagnostics = [], onSelectLine }) {
  if (!diagnostics.length) {
    return (
      <EmptyState>
        <div
          style={{
            display: 'flex',
            gap: 8,
            alignItems: 'center',
            justifyContent: 'center',
            color: 'var(--ok)',
          }}
        >
          <CheckCircle2 size={16} />
          <span>No errors or warnings.</span>
        </div>
      </EmptyState>
    );
  }

  return (
    <div className="diagnostics">
      {GROUPS.map((group) => {
        const entries = diagnostics.filter((d) => d.kind === group.kind);
        if (!entries.length) {
          return null;
        }
        return (
          <div key={group.kind}>
            <div className="diag-group-title">
              {group.title} ({entries.length})
            </div>
            {entries.map((diagnostic, index) => (
              <button
                type="button"
                className={`diag ${diagnostic.severity}`}
                key={`${group.kind}-${index}`}
                onClick={() => onSelectLine?.(diagnostic.line)}
              >
                <span className="diag-icon">
                  {diagnostic.severity === 'error' ? (
                    <CircleAlert size={15} />
                  ) : (
                    <TriangleAlert size={15} />
                  )}
                </span>
                <span className="diag-body">
                  <span className="diag-message">{diagnostic.message}</span>{' '}
                  <span className="diag-where">
                    (line {diagnostic.line}, column {diagnostic.column})
                  </span>
                  {diagnostic.hint && <span className="diag-hint">{diagnostic.hint}</span>}
                </span>
              </button>
            ))}
          </div>
        );
      })}
    </div>
  );
}
