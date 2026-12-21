/**
 * The phase progress bar.
 *
 * Each stage is green when it ran successfully, red when it is the one that
 * failed, and grey when the pipeline never got that far. The per-phase timings
 * come straight from the backend's `timings` array.
 */
const STAGES = [
  { phase: 'lexer', label: 'Lexer' },
  { phase: 'parser', label: 'Parser' },
  { phase: 'semantic', label: 'Semantic' },
  { phase: 'ir', label: 'TAC' },
  { phase: 'optimizer', label: 'Optimizer' },
  { phase: 'codegen', label: 'CodeGen' },
  { phase: 'execution', label: 'Run' },
];

export default function PipelineBar({ result, running = false }) {
  const timings = new Map((result?.timings ?? []).map((t) => [t.phase, t]));

  return (
    <div className="pipeline" role="group" aria-label="Compiler phases">
      {STAGES.map((stage) => {
        const timing = timings.get(stage.phase);
        let state = 'pending';
        if (timing) {
          state = timing.ok ? 'ok' : 'failed';
        }
        return (
          <div className={`pipeline-stage ${state}`} key={stage.phase}>
            <span className="stage-name">{stage.label}</span>
            <span className="stage-time">
              {timing ? `${timing.milliseconds.toFixed(2)} ms` : running ? '…' : '—'}
            </span>
            <span className="sr-only">
              {state === 'ok' ? 'completed' : state === 'failed' ? 'failed' : 'not reached'}
            </span>
          </div>
        );
      })}
    </div>
  );
}
