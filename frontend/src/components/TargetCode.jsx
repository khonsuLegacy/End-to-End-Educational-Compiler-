import { EmptyState } from './Panel.jsx';

/**
 * The generated EduMachine code. Each instruction carries the TAC it came from
 * as a trailing comment, so the mapping between the two listings is visible
 * without having to count lines.
 */
export default function TargetCode({ targetCode, onSelectTac }) {
  const instructions = targetCode?.instructions ?? [];

  if (!instructions.length) {
    return (
      <EmptyState title="No target code">
        Code generation runs last, so the program has to compile cleanly first.
      </EmptyState>
    );
  }

  return (
    <>
      <div className="stats-row">
        <div className="stat">
          <div className="stat-value">{instructions.length}</div>
          <div className="stat-label">Instructions</div>
        </div>
        <div className="stat">
          <div className="stat-value">{targetCode.registersUsed}</div>
          <div className="stat-label">Registers</div>
        </div>
        <div className="stat">
          <div className="stat-value">{targetCode.loadCount}</div>
          <div className="stat-label">Loads</div>
        </div>
        <div className="stat">
          <div className="stat-value">{targetCode.storeCount}</div>
          <div className="stat-label">Stores</div>
        </div>
        <div className={`stat${targetCode.spillCount === 0 ? ' good' : ''}`}>
          <div className="stat-value">{targetCode.spillCount}</div>
          <div className="stat-label">Spills</div>
        </div>
      </div>

      {targetCode.notes?.length > 0 && (
        <div style={{ padding: '10px 12px 0' }}>
          <div className="banner warn">
            <div>
              <strong>Register pressure</strong>
              <div className="banner-hint">
                {targetCode.notes.slice(0, 6).map((note, index) => (
                  <div key={index}>{note}</div>
                ))}
                {targetCode.notes.length > 6 && (
                  <div>…and {targetCode.notes.length - 6} more.</div>
                )}
              </div>
            </div>
          </div>
        </div>
      )}

      <pre className="code-block">
        {instructions.map((instruction) => (
          <div
            className={`code-line${onSelectTac && instruction.tacIndex >= 0 ? ' clickable' : ''}`}
            key={instruction.index}
            onClick={() =>
              instruction.tacIndex >= 0 ? onSelectTac?.(instruction.tacIndex) : undefined
            }
            title={instruction.comment ? `From: ${instruction.comment}` : undefined}
          >
            <span className="idx">{instruction.index}</span>
            <span className={instruction.isLabel ? 'label' : undefined}>
              {instruction.isLabel ? instruction.text : `  ${instruction.text}`}
            </span>
            {instruction.comment && <span className="comment">; {instruction.comment}</span>}
          </div>
        ))}
      </pre>
    </>
  );
}
