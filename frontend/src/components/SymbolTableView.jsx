import { EmptyState } from './Panel.jsx';

/**
 * The symbol table, including scopes that have already closed -- which is the
 * whole point of the backend keeping a retained history. A variable declared
 * inside a block is still listed after the block ends, with its scope level, so
 * shadowing is visible rather than inferred.
 */
export default function SymbolTableView({ symbolTable, onSelectLine }) {
  const symbols = symbolTable?.symbols ?? [];
  const scopes = symbolTable?.scopes ?? [];

  if (!symbols.length) {
    return (
      <EmptyState title="No symbols">
        This program declares no variables, or it did not reach semantic analysis.
      </EmptyState>
    );
  }

  return (
    <>
      <table className="data-table">
        <thead>
          <tr>
            <th scope="col">Name</th>
            <th scope="col">Type</th>
            <th scope="col">Scope</th>
            <th scope="col">Level</th>
            <th scope="col">Line</th>
            <th scope="col">Offset</th>
            <th scope="col">Size</th>
            <th scope="col">Init</th>
            <th scope="col">Uses</th>
          </tr>
        </thead>
        <tbody>
          {symbols.map((symbol) => (
            <tr
              key={symbol.id}
              onClick={() => onSelectLine?.(symbol.line)}
              style={onSelectLine ? { cursor: 'pointer' } : undefined}
              title={
                symbol.shadowed
                  ? `Shadows an outer '${symbol.name}'. Renamed to '${symbol.irName}' in the intermediate code.`
                  : 'Jump to the declaration'
              }
            >
              <td className="cat-IDENTIFIER">
                {symbol.name}
                {symbol.shadowed && (
                  <span className="muted" style={{ marginLeft: 6, fontSize: 11 }}>
                    → {symbol.irName}
                  </span>
                )}
              </td>
              <td>
                <span className="type-pill">{symbol.type}</span>
              </td>
              <td className="num">{symbol.scopeId}</td>
              <td className="num">{symbol.scopeLevel}</td>
              <td className="num">{symbol.line}</td>
              <td className="num">{symbol.offset}</td>
              <td className="num">{symbol.size}</td>
              <td style={{ color: symbol.initialized ? 'var(--ok)' : 'var(--warn)' }}>
                {symbol.initialized ? 'yes' : 'no'}
              </td>
              <td className="num">{symbol.useCount}</td>
            </tr>
          ))}
        </tbody>
      </table>

      {scopes.length > 0 && (
        <>
          <div className="diag-group-title" style={{ marginTop: 14 }}>
            Scopes ({scopes.length}) &middot; {symbolTable.totalBytes} bytes allocated
          </div>
          <table className="data-table">
            <thead>
              <tr>
                <th scope="col">Id</th>
                <th scope="col">Level</th>
                <th scope="col">Parent</th>
                <th scope="col">Kind</th>
                <th scope="col">Opened at</th>
              </tr>
            </thead>
            <tbody>
              {scopes.map((scope) => (
                <tr key={scope.id}>
                  <td className="num">{scope.id}</td>
                  <td className="num">{scope.level}</td>
                  <td className="num">{scope.parentId < 0 ? '—' : scope.parentId}</td>
                  <td>{scope.description}</td>
                  <td className="num">
                    {scope.line}:{scope.column}
                  </td>
                </tr>
              ))}
            </tbody>
          </table>
        </>
      )}
    </>
  );
}
