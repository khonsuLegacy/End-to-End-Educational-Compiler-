import { EmptyState } from './Panel.jsx';

/**
 * The lexer's output as a table: index, category, lexeme, line, column.
 * Categories are colour-coded with the same palette the AST and TAC views use,
 * so a keyword looks like a keyword everywhere in the GUI.
 */
export default function TokenTable({ tokens = [], onSelectLine }) {
  if (!tokens.length) {
    return (
      <EmptyState title="No tokens yet">
        Compile a program to see the scanner&apos;s output.
      </EmptyState>
    );
  }

  return (
    <table className="data-table">
      <thead>
        <tr>
          <th scope="col">#</th>
          <th scope="col">Category</th>
          <th scope="col">Lexeme</th>
          <th scope="col">Type</th>
          <th scope="col">Line</th>
          <th scope="col">Col</th>
        </tr>
      </thead>
      <tbody>
        {tokens.map((token) => (
          <tr
            key={token.index}
            onClick={() => onSelectLine?.(token.line)}
            style={onSelectLine ? { cursor: 'pointer' } : undefined}
            title={onSelectLine ? 'Jump to this line' : undefined}
          >
            <td className="num">{token.index}</td>
            <td>
              <span className={`cat-pill cat-${token.category}`}>{token.category}</span>
            </td>
            <td className={`cat-${token.category}`}>
              {token.lexeme === '' ? <span className="muted">&lt;eof&gt;</span> : token.lexeme}
            </td>
            <td className="muted">{token.type}</td>
            <td className="num">{token.line}</td>
            <td className="num">{token.column}</td>
          </tr>
        ))}
      </tbody>
    </table>
  );
}
