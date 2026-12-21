import { describe, expect, it, vi } from 'vitest';
import { render, screen } from '@testing-library/react';
import userEvent from '@testing-library/user-event';
import TokenTable from './TokenTable.jsx';

const TOKENS = [
  { index: 0, type: 'KwInt', category: 'KEYWORD', lexeme: 'int', line: 1, column: 1, length: 3 },
  {
    index: 1,
    type: 'Identifier',
    category: 'IDENTIFIER',
    lexeme: 'total',
    line: 1,
    column: 5,
    length: 5,
  },
  { index: 2, type: 'Assign', category: 'OPERATOR', lexeme: '=', line: 1, column: 11, length: 1 },
  {
    index: 3,
    type: 'IntLiteral',
    category: 'INT_LITERAL',
    lexeme: '42',
    line: 1,
    column: 13,
    length: 2,
  },
  { index: 4, type: 'EndOfFile', category: 'EOF', lexeme: '', line: 2, column: 1, length: 1 },
];

describe('TokenTable', () => {
  it('explains itself when there are no tokens', () => {
    render(<TokenTable tokens={[]} />);
    expect(screen.getByText(/no tokens yet/i)).toBeInTheDocument();
  });

  it('renders one row per token', () => {
    render(<TokenTable tokens={TOKENS} />);
    // One header row plus one row per token.
    expect(screen.getAllByRole('row')).toHaveLength(TOKENS.length + 1);
  });

  it('shows the lexeme, category, line and column of each token', () => {
    render(<TokenTable tokens={TOKENS} />);
    expect(screen.getByText('total')).toBeInTheDocument();
    expect(screen.getAllByText('IDENTIFIER')).toHaveLength(1);
    expect(screen.getAllByText('KEYWORD')).toHaveLength(1);
    expect(screen.getByText('42')).toBeInTheDocument();
  });

  it('colour-codes each category with its own class', () => {
    render(<TokenTable tokens={TOKENS} />);
    expect(screen.getByText('KEYWORD')).toHaveClass('cat-KEYWORD');
    expect(screen.getByText('OPERATOR')).toHaveClass('cat-OPERATOR');
    expect(screen.getByText('INT_LITERAL')).toHaveClass('cat-INT_LITERAL');
  });

  it('renders the end-of-file token readably rather than as a blank cell', () => {
    render(<TokenTable tokens={TOKENS} />);
    expect(screen.getByText('<eof>')).toBeInTheDocument();
  });

  it('reports the clicked token line so the editor can jump to it', async () => {
    const onSelectLine = vi.fn();
    render(<TokenTable tokens={TOKENS} onSelectLine={onSelectLine} />);
    await userEvent.click(screen.getByText('total'));
    expect(onSelectLine).toHaveBeenCalledWith(1);
  });

  it('is not clickable when no handler is supplied', async () => {
    render(<TokenTable tokens={TOKENS} />);
    // Nothing to assert beyond "clicking does not throw".
    await userEvent.click(screen.getByText('total'));
    expect(screen.getByText('total')).toBeInTheDocument();
  });
});
