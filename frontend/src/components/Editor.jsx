import { useEffect, useMemo, useRef } from 'react';

/**
 * A code editor built from a textarea plus a line-number gutter and an overlay
 * that draws squiggly underlines where the compiler reported problems.
 *
 * It is deliberately not Monaco or CodeMirror: a textarea keeps the dependency
 * list short and makes every behaviour here obvious. The three things a student
 * actually needs are implemented:
 *   - line numbers, marked where diagnostics land
 *   - Tab inserts a tab instead of moving focus (Escape then Tab still escapes,
 *     so the editor never becomes a keyboard trap)
 *   - error underlines positioned from the compiler's line/column/length
 */
export default function Editor({
  value,
  onChange,
  diagnostics = [],
  highlightLine = null,
  onScrollToLine,
  disabled = false,
}) {
  const textareaRef = useRef(null);
  const gutterRef = useRef(null);
  const overlayRef = useRef(null);
  const escapeHatchRef = useRef(false);

  const lines = useMemo(() => value.split('\n'), [value]);

  // line number -> worst severity reported on it
  const lineSeverity = useMemo(() => {
    const map = new Map();
    for (const d of diagnostics) {
      const current = map.get(d.line);
      if (current !== 'error') {
        map.set(d.line, d.severity === 'error' ? 'error' : current ?? 'warning');
      }
    }
    return map;
  }, [diagnostics]);

  // Keep the gutter and the marker overlay aligned with the textarea.
  const syncScroll = () => {
    const area = textareaRef.current;
    if (!area) return;
    if (gutterRef.current) {
      gutterRef.current.scrollTop = area.scrollTop;
    }
    if (overlayRef.current) {
      overlayRef.current.style.transform = `translate(${-area.scrollLeft}px, ${-area.scrollTop}px)`;
    }
  };

  // The textarea grows with its content so the surrounding panel scrolls as one.
  useEffect(() => {
    const area = textareaRef.current;
    if (!area) return;
    area.style.height = 'auto';
    area.style.height = `${area.scrollHeight}px`;
  }, [value]);

  useEffect(() => {
    if (highlightLine == null || !onScrollToLine) return;
    const area = textareaRef.current;
    if (!area) return;
    const lineHeight = parseFloat(getComputedStyle(area).lineHeight) || 21;
    const target = (highlightLine - 1) * lineHeight;
    const parent = area.parentElement;
    if (parent) {
      parent.scrollTop = Math.max(0, target - parent.clientHeight / 3);
    }
  }, [highlightLine, onScrollToLine]);

  const handleKeyDown = (event) => {
    // Escape arms an exit so Tab can still move focus -- without this the
    // editor would be a keyboard trap for anyone not using a mouse.
    if (event.key === 'Escape') {
      escapeHatchRef.current = true;
      return;
    }
    if (event.key !== 'Tab') {
      escapeHatchRef.current = false;
      return;
    }
    if (escapeHatchRef.current) {
      escapeHatchRef.current = false;
      return; // let the browser move focus
    }

    event.preventDefault();
    const area = event.target;
    const { selectionStart, selectionEnd } = area;
    const next = `${value.slice(0, selectionStart)}\t${value.slice(selectionEnd)}`;
    onChange(next);
    requestAnimationFrame(() => {
      area.selectionStart = selectionStart + 1;
      area.selectionEnd = selectionStart + 1;
    });
  };

  // One overlay row per source line, with <mark> spans at the reported columns.
  const markerRows = lines.map((text, index) => {
    const lineNumber = index + 1;
    const onThisLine = diagnostics
      .filter((d) => d.line === lineNumber)
      .sort((a, b) => a.column - b.column);

    if (onThisLine.length === 0) {
      return (
        <span className="marker-line" key={lineNumber}>
          {'\u200b'}
        </span>
      );
    }

    const parts = [];
    let cursor = 0;
    onThisLine.forEach((d, i) => {
      const start = Math.max(0, Math.min(d.column - 1, text.length));
      const end = Math.max(start + 1, Math.min(start + (d.length || 1), text.length || start + 1));
      if (start > cursor) {
        parts.push(<span key={`gap-${i}`}>{text.slice(cursor, start)}</span>);
      }
      if (end > cursor) {
        parts.push(
          <mark key={`mark-${i}`} className={d.severity === 'warning' ? 'warning' : 'error'}>
            {text.slice(start, end) || ' '}
          </mark>,
        );
        cursor = end;
      }
    });
    if (cursor < text.length) {
      parts.push(<span key="tail">{text.slice(cursor)}</span>);
    }
    return (
      <span className="marker-line" key={lineNumber}>
        {parts}
        {'\u200b'}
      </span>
    );
  });

  const lineHeightEm = 1.6;

  return (
    <div className="editor-shell">
      <div className="editor-gutter" ref={gutterRef} aria-hidden="true">
        {lines.map((_, index) => {
          const lineNumber = index + 1;
          const severity = lineSeverity.get(lineNumber);
          const classes = ['line-number'];
          if (severity === 'error') classes.push('has-error');
          else if (severity === 'warning') classes.push('has-warning');
          if (highlightLine === lineNumber) classes.push('highlighted');
          return (
            <span className={classes.join(' ')} key={lineNumber}>
              {lineNumber}
            </span>
          );
        })}
      </div>

      <div className="editor-scroll" onScroll={syncScroll}>
        {highlightLine != null && (
          <div
            className="editor-highlight-line"
            style={{ top: `calc(10px + ${(highlightLine - 1) * lineHeightEm}em)` }}
            aria-hidden="true"
          />
        )}
        <div className="editor-markers" ref={overlayRef} aria-hidden="true">
          {markerRows}
        </div>
        <textarea
          ref={textareaRef}
          className="editor-textarea"
          value={value}
          onChange={(event) => onChange(event.target.value)}
          onKeyDown={handleKeyDown}
          onScroll={syncScroll}
          spellCheck={false}
          autoCorrect="off"
          autoCapitalize="off"
          disabled={disabled}
          aria-label="EduLang source code"
          placeholder="Type an EduLang program, or pick one from the examples above."
        />
      </div>
    </div>
  );
}
