import { describe, expect, it, vi } from 'vitest';
import { render, screen } from '@testing-library/react';
import userEvent from '@testing-library/user-event';
import ErrorPanel from './ErrorPanel.jsx';

const DIAGNOSTICS = [
  {
    kind: 'lexical',
    severity: 'error',
    message: "Invalid character '@' in source",
    line: 2,
    column: 9,
    length: 1,
    hint: 'This character is not part of EduLang. Remove it.',
  },
  {
    kind: 'syntax',
    severity: 'error',
    message: "Expected ';' after expression but found 'int'",
    line: 3,
    column: 1,
    length: 3,
    hint: "Every statement in EduLang ends with ';'.",
  },
  {
    kind: 'semantic',
    severity: 'error',
    message: "Undeclared variable 'ghost'",
    line: 5,
    column: 7,
    length: 5,
    hint: "Did you forget to declare 'ghost'?",
  },
  {
    kind: 'semantic',
    severity: 'warning',
    message: "Variable 'x' may be used before it is initialized",
    line: 6,
    column: 7,
    length: 1,
    hint: "Give 'x' a value first.",
  },
];

describe('ErrorPanel', () => {
  it('says so when the program is clean', () => {
    render(<ErrorPanel diagnostics={[]} />);
    expect(screen.getByText(/no errors or warnings/i)).toBeInTheDocument();
  });

  it('groups diagnostics by the phase that produced them', () => {
    render(<ErrorPanel diagnostics={DIAGNOSTICS} />);
    expect(screen.getByText(/lexical errors \(1\)/i)).toBeInTheDocument();
    expect(screen.getByText(/syntax errors \(1\)/i)).toBeInTheDocument();
    expect(screen.getByText(/semantic errors \(2\)/i)).toBeInTheDocument();
  });

  it('omits a group that has no diagnostics', () => {
    render(<ErrorPanel diagnostics={[DIAGNOSTICS[0]]} />);
    expect(screen.getByText(/lexical errors/i)).toBeInTheDocument();
    expect(screen.queryByText(/semantic errors/i)).not.toBeInTheDocument();
  });

  it('shows the message, position and hint for each diagnostic', () => {
    render(<ErrorPanel diagnostics={DIAGNOSTICS} />);
    expect(screen.getByText("Undeclared variable 'ghost'")).toBeInTheDocument();
    expect(screen.getByText(/line 5, column 7/)).toBeInTheDocument();
    expect(screen.getByText(/did you forget to declare 'ghost'/i)).toBeInTheDocument();
  });

  it('distinguishes warnings from errors', () => {
    const { container } = render(<ErrorPanel diagnostics={DIAGNOSTICS} />);
    expect(container.querySelectorAll('.diag.error')).toHaveLength(3);
    expect(container.querySelectorAll('.diag.warning')).toHaveLength(1);
  });

  it('jumps to the reported line when a diagnostic is clicked', async () => {
    const onSelectLine = vi.fn();
    render(<ErrorPanel diagnostics={DIAGNOSTICS} onSelectLine={onSelectLine} />);
    await userEvent.click(screen.getByText("Undeclared variable 'ghost'"));
    expect(onSelectLine).toHaveBeenCalledWith(5);
  });

  it('renders each diagnostic as a real button, so it is keyboard reachable', () => {
    render(<ErrorPanel diagnostics={DIAGNOSTICS} />);
    expect(screen.getAllByRole('button')).toHaveLength(DIAGNOSTICS.length);
  });
});
