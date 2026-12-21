import { EmptyState } from './Panel.jsx';

/** Three-address code, one clickable line per instruction. */
export function TacView({ instructions = [], onSelectLine }) {
  if (!instructions.length) {
    return (
      <EmptyState title="No intermediate code">
        Intermediate code is only generated for a program with no errors.
      </EmptyState>
    );
  }

  return (
    <pre className="code-block">
      {instructions.map((instruction) => {
        const isLabel = instruction.op === 'Label';
        return (
          <div
            className={`code-line${onSelectLine ? ' clickable' : ''}`}
            key={instruction.index}
            onClick={() => instruction.line > 0 && onSelectLine?.(instruction.line)}
            title={instruction.line > 0 ? `From source line ${instruction.line}` : undefined}
          >
            <span className="idx">{instruction.index}</span>
            <span className={isLabel ? 'label' : undefined}>
              {isLabel ? instruction.text : `  ${instruction.text}`}
            </span>
          </div>
        );
      })}
    </pre>
  );
}

/** Quadruples: (op, arg1, arg2, result), with the result named explicitly. */
export function QuadrupleView({ quadruples = [] }) {
  if (!quadruples.length) {
    return <EmptyState title="No quadruples" />;
  }
  return (
    <table className="data-table">
      <thead>
        <tr>
          <th scope="col">#</th>
          <th scope="col">Op</th>
          <th scope="col">Arg1</th>
          <th scope="col">Arg2</th>
          <th scope="col">Result</th>
        </tr>
      </thead>
      <tbody>
        {quadruples.map((quad) => (
          <tr key={quad.index}>
            <td className="num">{quad.index}</td>
            <td className="cat-OPERATOR">{quad.op}</td>
            <td>{quad.arg1}</td>
            <td>{quad.arg2}</td>
            <td className="cat-IDENTIFIER">{quad.result}</td>
          </tr>
        ))}
      </tbody>
    </table>
  );
}

/**
 * Triples: (op, arg1, arg2). There is no result column -- an instruction's
 * result IS its index, and other instructions refer to it as "(3)".
 */
export function TripleView({ triples = [] }) {
  if (!triples.length) {
    return <EmptyState title="No triples" />;
  }
  return (
    <>
      <p className="example-description" style={{ padding: '10px 12px 0' }}>
        A triple has no result column: whatever needs an earlier result refers to it by that
        instruction&apos;s index, written <code>(n)</code>.
      </p>
      <table className="data-table">
        <thead>
          <tr>
            <th scope="col">#</th>
            <th scope="col">Op</th>
            <th scope="col">Arg1</th>
            <th scope="col">Arg2</th>
          </tr>
        </thead>
        <tbody>
          {triples.map((triple) => (
            <tr key={triple.index}>
              <td className="num">({triple.index})</td>
              <td className="cat-OPERATOR">{triple.op}</td>
              <td>{triple.arg1}</td>
              <td>{triple.arg2}</td>
            </tr>
          ))}
        </tbody>
      </table>
    </>
  );
}

/** Basic blocks and their successors. */
export function CfgView({ cfg }) {
  const blocks = cfg?.blocks ?? [];
  if (!blocks.length) {
    return (
      <EmptyState title="No control-flow graph">
        The graph is built from the intermediate code, so it needs an error-free program.
      </EmptyState>
    );
  }

  return (
    <>
      <p className="example-description" style={{ padding: '10px 12px 0' }}>
        A basic block is a run of instructions with one entry and one exit. Blocks start at a
        leader: the first instruction, any label, and anything right after a jump.
      </p>
      <div className="cfg">
        {blocks.map((block) => (
          <div className={`cfg-block${block.reachable ? '' : ' unreachable'}`} key={block.id}>
            <div className="cfg-head">
              <span>B{block.id}</span>
              {block.label && <span className="label">{block.label}</span>}
              {!block.reachable && <span className="muted">unreachable</span>}
            </div>
            <pre>
              {block.instructions.map((instruction) => (
                <div key={instruction.index}>
                  <span className="idx muted">{instruction.index} </span>
                  {instruction.text}
                </div>
              ))}
            </pre>
            <div className="cfg-edges">
              →{' '}
              {block.successors.length
                ? block.successors.map((id) => `B${id}`).join(', ')
                : 'exit'}
              {block.predecessors.length > 0 && (
                <span className="muted">
                  {'  ← '}
                  {block.predecessors.map((id) => `B${id}`).join(', ')}
                </span>
              )}
            </div>
          </div>
        ))}
      </div>
    </>
  );
}
