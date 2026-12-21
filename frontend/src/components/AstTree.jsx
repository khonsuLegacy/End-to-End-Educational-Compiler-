import { useState } from 'react';
import { ChevronDown, ChevronRight } from 'lucide-react';
import { EmptyState } from './Panel.jsx';

/**
 * A collapsible AST view. Clicking a node highlights the source line it came
 * from, which is the fastest way to see how a piece of syntax maps to tree
 * structure.
 *
 * Nodes are rendered from the JSON the backend produces: the frontend does no
 * parsing and makes no structural decisions of its own.
 */
function AstNode({ node, depth, selectedId, onSelect, defaultCollapseDepth }) {
  const hasChildren = Array.isArray(node.children) && node.children.length > 0;
  const [expanded, setExpanded] = useState(depth < defaultCollapseDepth);

  const toggle = (event) => {
    event.stopPropagation();
    setExpanded((value) => !value);
  };

  return (
    <div className={`ast-node${depth === 0 ? ' root' : ''}`}>
      <div
        className={`ast-row${selectedId === node.id ? ' selected' : ''}`}
        onClick={() => onSelect?.(node)}
        onKeyDown={(event) => {
          if (event.key === 'Enter' || event.key === ' ') {
            event.preventDefault();
            onSelect?.(node);
          }
          if (event.key === 'ArrowRight' && hasChildren) setExpanded(true);
          if (event.key === 'ArrowLeft' && hasChildren) setExpanded(false);
        }}
        role="treeitem"
        aria-expanded={hasChildren ? expanded : undefined}
        aria-selected={selectedId === node.id}
        tabIndex={0}
      >
        <span className="twisty" onClick={hasChildren ? toggle : undefined}>
          {hasChildren ? (
            expanded ? (
              <ChevronDown size={13} />
            ) : (
              <ChevronRight size={13} />
            )
          ) : null}
        </span>
        {node.role && <span className="role">{node.role}:</span>}
        <span className="kind">{node.kind}</span>
        {node.label && node.label !== node.kind && (
          <span className="node-label">{node.label}</span>
        )}
        {node.type && <span className="type-pill">{node.type}</span>}
        <span className="loc">
          {node.line}:{node.column}
        </span>
      </div>

      {hasChildren && expanded && (
        <div role="group">
          {node.children.map((child, index) => (
            <AstNode
              key={`${child.id}-${index}`}
              node={child}
              depth={depth + 1}
              selectedId={selectedId}
              onSelect={onSelect}
              defaultCollapseDepth={defaultCollapseDepth}
            />
          ))}
        </div>
      )}
    </div>
  );
}

export default function AstTree({ ast, onSelectLine, defaultCollapseDepth = 6 }) {
  const [selectedId, setSelectedId] = useState(null);

  if (!ast) {
    return (
      <EmptyState title="No syntax tree">
        The parser did not produce a tree. Fix the lexical errors first.
      </EmptyState>
    );
  }

  const handleSelect = (node) => {
    setSelectedId(node.id);
    if (node.line > 0) {
      onSelectLine?.(node.line);
    }
  };

  return (
    <div className="ast-tree" role="tree" aria-label="Abstract syntax tree">
      <AstNode
        node={ast}
        depth={0}
        selectedId={selectedId}
        onSelect={handleSelect}
        defaultCollapseDepth={defaultCollapseDepth}
      />
    </div>
  );
}
