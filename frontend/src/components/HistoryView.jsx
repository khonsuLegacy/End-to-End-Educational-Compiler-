import { CircleAlert, CircleCheck } from 'lucide-react';
import { EmptyState } from './Panel.jsx';

/** Recent compilations, from the backend's (optionally SQLite-backed) history. */
export default function HistoryView({ history, onLoad }) {
  if (!history) {
    return <EmptyState title="History not loaded" />;
  }
  if (!history.enabled) {
    return (
      <EmptyState title="History is disabled">
        Start the server without <code>--history &quot;&quot;</code> to record compilations.
      </EmptyState>
    );
  }

  const entries = history.entries ?? [];
  if (!entries.length) {
    return <EmptyState title="Nothing compiled yet">Your compilations will appear here.</EmptyState>;
  }

  return (
    <div>
      <div className="diag-group-title">
        {entries.length} recent &middot; {history.backend}
        {history.persistent ? ' (persistent)' : ' (this session only)'}
      </div>
      {entries.map((entry) => {
        const firstLine = entry.source.split('\n').find((line) => line.trim()) ?? '';
        return (
          <button
            type="button"
            className="history-entry"
            key={entry.id}
            onClick={() => onLoad?.(entry.source)}
            title="Load this program back into the editor"
          >
            <span style={{ flex: 'none', marginTop: 2, color: entry.success ? 'var(--ok)' : 'var(--error)' }}>
              {entry.success ? <CircleCheck size={14} /> : <CircleAlert size={14} />}
            </span>
            <span style={{ minWidth: 0, flex: 1 }}>
              <code>{firstLine || '(empty)'}</code>
              <span className="diag-where">
                {entry.timestamp} &middot; {entry.stageReached}
                {entry.errorCount > 0 && ` · ${entry.errorCount} error(s)`}
                {entry.warningCount > 0 && ` · ${entry.warningCount} warning(s)`}
                {entry.tacInstructions > 0 &&
                  ` · ${entry.tacInstructions}→${entry.optimizedInstructions} instr`}
              </span>
            </span>
          </button>
        );
      })}
    </div>
  );
}
