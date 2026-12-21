import { describe, expect, it } from 'vitest';
import { render, screen } from '@testing-library/react';
import OptimizerDiff from './OptimizerDiff.jsx';

const instr = (index, text) => ({ index, text });

const ORIGINAL = [
  instr(0, 'x = 2'),
  instr(1, 't1 = x * 3'),
  instr(2, 'y = t1'),
  instr(3, 'print y'),
];

const OPTIMIZED = [instr(0, 'x = 2'), instr(1, 'y = 6'), instr(2, 'print 6')];

const LOG = [
  {
    pass: 'constant-propagation',
    passDisplay: 'Constant Propagation',
    iteration: 1,
    index: 1,
    before: 't1 = x * 3',
    after: 't1 = 2 * 3',
    explanation: "The operand's value is known to be constant at this point.",
    removed: false,
  },
  {
    pass: 'constant-folding',
    passDisplay: 'Constant Folding',
    iteration: 2,
    index: 1,
    before: 't1 = 2 * 3',
    after: 't1 = 6',
    explanation: 'Both operands are compile-time constants.',
    removed: false,
  },
  {
    pass: 'dead-code-elimination',
    passDisplay: 'Dead Code Elimination',
    iteration: 3,
    index: 1,
    before: 't1 = 6',
    after: '',
    explanation: "The temporary 't1' is never read afterwards.",
    removed: true,
  },
];

const STATS = {
  instructionsBefore: 4,
  instructionsAfter: 3,
  reductionPercent: 25,
  iterations: 3,
  iterationLimitReached: false,
  changesPerPass: {},
};

describe('OptimizerDiff', () => {
  it('explains itself when there is no intermediate code', () => {
    render(<OptimizerDiff original={[]} optimized={[]} log={[]} />);
    expect(screen.getByText(/nothing to optimize/i)).toBeInTheDocument();
  });

  it('shows both columns side by side', () => {
    render(<OptimizerDiff original={ORIGINAL} optimized={OPTIMIZED} log={LOG} stats={STATS} />);
    expect(screen.getByText('Original')).toBeInTheDocument();
    expect(screen.getByText('Optimized')).toBeInTheDocument();
  });

  it('reports the statistics', () => {
    render(<OptimizerDiff original={ORIGINAL} optimized={OPTIMIZED} log={LOG} stats={STATS} />);
    expect(screen.getByText('25.0%')).toBeInTheDocument();
    expect(screen.getByText('Reduction')).toBeInTheDocument();
    expect(screen.getByText('Before')).toBeInTheDocument();
    expect(screen.getByText('After')).toBeInTheDocument();
  });

  it('marks changed lines on each side', () => {
    const { container } = render(
      <OptimizerDiff original={ORIGINAL} optimized={OPTIMIZED} log={LOG} stats={STATS} />,
    );
    // 'x = 2' is unchanged; the rest differ.
    expect(container.querySelectorAll('.code-line.removed').length).toBeGreaterThan(0);
    expect(container.querySelectorAll('.code-line.added').length).toBeGreaterThan(0);
    expect(container.querySelectorAll('.code-line.same').length).toBeGreaterThan(0);
  });

  it('lists every rewrite with its explanation', () => {
    render(<OptimizerDiff original={ORIGINAL} optimized={OPTIMIZED} log={LOG} stats={STATS} />);
    expect(screen.getByText(/what changed, and why \(3\)/i)).toBeInTheDocument();
    expect(screen.getByText('Constant Propagation')).toBeInTheDocument();
    expect(screen.getByText('Constant Folding')).toBeInTheDocument();
    expect(screen.getByText(/both operands are compile-time constants/i)).toBeInTheDocument();
  });

  it('shows a removal as removed rather than as an empty rewrite', () => {
    const { container } = render(
      <OptimizerDiff original={ORIGINAL} optimized={OPTIMIZED} log={LOG} stats={STATS} />,
    );
    expect(container.querySelectorAll('.pass-entry.removed')).toHaveLength(1);
    expect(screen.getByText('removed')).toBeInTheDocument();
  });

  it('lists the passes that actually applied', () => {
    render(
      <OptimizerDiff
        original={ORIGINAL}
        optimized={OPTIMIZED}
        log={LOG}
        stats={STATS}
        appliedPasses={['constant-folding', 'dead-code-elimination']}
      />,
    );
    expect(screen.getByText('constant-folding')).toBeInTheDocument();
    expect(screen.getByText('dead-code-elimination')).toBeInTheDocument();
  });

  it('says when optimization is switched off', () => {
    render(
      <OptimizerDiff
        original={ORIGINAL}
        optimized={ORIGINAL}
        log={[]}
        stats={{ ...STATS, instructionsAfter: 4, reductionPercent: 0 }}
        optimizeEnabled={false}
      />,
    );
    // The phrase appears both in the banner and in the empty change log.
    expect(screen.getAllByText(/optimization is switched off/i).length).toBeGreaterThan(0);
    expect(screen.getByText(/turn it on to see the passes at work/i)).toBeInTheDocument();
  });

  it('says when nothing was worth rewriting', () => {
    render(
      <OptimizerDiff
        original={ORIGINAL}
        optimized={ORIGINAL}
        log={[]}
        stats={{ ...STATS, instructionsAfter: 4, reductionPercent: 0 }}
      />,
    );
    expect(screen.getByText(/no rewrites/i)).toBeInTheDocument();
  });
});
