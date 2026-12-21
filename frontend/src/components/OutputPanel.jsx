import { CheckCircle2, TriangleAlert } from 'lucide-react';
import { EmptyState } from './Panel.jsx';

/**
 * The result of actually running the generated code on the virtual machine:
 * everything the program printed, plus the final value of every variable.
 *
 * It also surfaces the backend's cross-check. The server runs the program twice
 * -- once as unoptimized three-address code in the interpreter and once as
 * generated target code on the VM -- and says whether the two agreed. A
 * disagreement is a compiler bug, and hiding it would be worse than showing it.
 */
export default function OutputPanel({ result }) {
  if (!result?.executed) {
    return (
      <EmptyState title="Not run">
        Switch on <strong>Run program</strong> and compile to execute the generated code on the
        EduMachine virtual machine.
      </EmptyState>
    );
  }

  const execution = result.execution ?? {};
  const output = execution.output ?? [];
  const variables = execution.variables ?? [];

  return (
    <>
      <div style={{ padding: '10px 12px 0' }}>
        {execution.ok ? (
          <div className="banner info">
            <CheckCircle2 size={16} style={{ flex: 'none', marginTop: 1 }} />
            <div>
              Ran to completion in {execution.steps} steps.
              {result.executionsAgree === false && (
                <div className="banner-hint" style={{ color: 'var(--error)' }}>
                  The virtual machine and the three-address interpreter produced different
                  results. That is a bug in the compiler, not in your program.
                </div>
              )}
            </div>
          </div>
        ) : (
          <div className="banner error">
            <TriangleAlert size={16} style={{ flex: 'none', marginTop: 1 }} />
            <div>
              <strong>Runtime error</strong>
              <div className="banner-hint">{execution.error}</div>
            </div>
          </div>
        )}
      </div>

      <div className="diag-group-title" style={{ marginTop: 12 }}>
        Program output ({output.length})
      </div>
      {output.length === 0 ? (
        <EmptyState>This program printed nothing.</EmptyState>
      ) : (
        <pre className="output-lines">
          {output.map((line, index) => (
            <div key={index}>
              <span className="out-index">{String(index + 1).padStart(3, ' ')} │ </span>
              {line}
            </div>
          ))}
        </pre>
      )}

      <div className="diag-group-title">Final variable values</div>
      {variables.length === 0 ? (
        <EmptyState>This program declares no variables.</EmptyState>
      ) : (
        <table className="data-table">
          <thead>
            <tr>
              <th scope="col">Variable</th>
              <th scope="col">Type</th>
              <th scope="col">Value</th>
            </tr>
          </thead>
          <tbody>
            {variables.map((variable) => (
              <tr key={variable.name}>
                <td className="cat-IDENTIFIER">{variable.name}</td>
                <td>
                  <span className="type-pill">{variable.type}</span>
                </td>
                <td className="cat-INT_LITERAL">{variable.value}</td>
              </tr>
            ))}
          </tbody>
        </table>
      )}
    </>
  );
}
