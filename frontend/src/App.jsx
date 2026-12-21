import { useCallback, useEffect, useMemo, useRef, useState } from 'react';
import {
  AlertTriangle,
  Binary,
  Braces,
  Cpu,
  FileCode2,
  GitBranch,
  Hash,
  History as HistoryIcon,
  ListTree,
  Play,
  RefreshCw,
  Settings2,
  Sparkles,
  Table2,
  Terminal,
  Workflow,
} from 'lucide-react';

import * as api from './api.js';
import { PASSES } from './api.js';
import Panel, { CopyButton, DownloadButton, EmptyState } from './components/Panel.jsx';
import Editor from './components/Editor.jsx';
import ExamplePicker from './components/ExamplePicker.jsx';
import PipelineBar from './components/PipelineBar.jsx';
import TokenTable from './components/TokenTable.jsx';
import AstTree from './components/AstTree.jsx';
import SymbolTableView from './components/SymbolTableView.jsx';
import { CfgView, QuadrupleView, TacView, TripleView } from './components/IrViews.jsx';
import OptimizerDiff from './components/OptimizerDiff.jsx';
import TargetCode from './components/TargetCode.jsx';
import OutputPanel from './components/OutputPanel.jsx';
import ErrorPanel from './components/ErrorPanel.jsx';
import HistoryView from './components/HistoryView.jsx';

const STARTER_PROGRAM = `// Welcome to EduLang.
// Press Compile (Ctrl+Enter) and explore the tabs on the right:
// every phase of the compiler shows its own output.

int a;
int b = 2;
int c = 3;
int d = 4;

a = b + c * d;
print(a);
`;

const TABS = [
  { id: 'tokens', label: 'Tokens', icon: <Hash size={14} /> },
  { id: 'ast', label: 'AST', icon: <ListTree size={14} /> },
  { id: 'symbols', label: 'Symbols', icon: <Table2 size={14} /> },
  { id: 'tac', label: 'TAC', icon: <FileCode2 size={14} /> },
  { id: 'quads', label: 'Quadruples', icon: <Braces size={14} /> },
  { id: 'triples', label: 'Triples', icon: <Braces size={14} /> },
  { id: 'cfg', label: 'CFG', icon: <GitBranch size={14} /> },
  { id: 'optimizer', label: 'Optimizer', icon: <Sparkles size={14} /> },
  { id: 'target', label: 'Target Code', icon: <Cpu size={14} /> },
  { id: 'output', label: 'Output', icon: <Terminal size={14} /> },
  { id: 'history', label: 'History', icon: <HistoryIcon size={14} /> },
];

export default function App() {
  const [source, setSource] = useState(STARTER_PROGRAM);
  const [result, setResult] = useState(null);
  const [compiling, setCompiling] = useState(false);
  const [requestError, setRequestError] = useState(null);

  const [examples, setExamples] = useState([]);
  const [selectedExample, setSelectedExample] = useState('');
  const [history, setHistory] = useState(null);
  const [backendOnline, setBackendOnline] = useState(null);
  const [health, setHealth] = useState(null);

  const [activeTab, setActiveTab] = useState('tokens');
  const [highlightLine, setHighlightLine] = useState(null);

  // Compile options
  const [optimize, setOptimize] = useState(true);
  const [enabledPasses, setEnabledPasses] = useState(() => PASSES.map((pass) => pass.id));
  const [runProgram, setRunProgram] = useState(true);
  const [registers, setRegisters] = useState(4);

  const abortRef = useRef(null);

  // --- startup: health + examples ----------------------------------------
  useEffect(() => {
    const controller = new AbortController();
    (async () => {
      try {
        const [healthPayload, examplePayload] = await Promise.all([
          api.getHealth(controller.signal),
          api.getExamples(controller.signal),
        ]);
        setHealth(healthPayload);
        setExamples(examplePayload ?? []);
        setBackendOnline(true);
      } catch (error) {
        if (error.name !== 'AbortError') {
          setBackendOnline(false);
          setRequestError(error);
        }
      }
    })();
    return () => controller.abort();
  }, []);

  const refreshHistory = useCallback(async () => {
    try {
      setHistory(await api.getHistory(25));
    } catch {
      setHistory(null);
    }
  }, []);

  const doCompile = useCallback(async () => {
    abortRef.current?.abort();
    const controller = new AbortController();
    abortRef.current = controller;

    setCompiling(true);
    setRequestError(null);
    try {
      const options = {
        optimize,
        runProgram,
        registers,
        ...(optimize ? { passes: enabledPasses } : {}),
      };
      const payload = await api.compile(source, options, controller.signal);
      setResult(payload);
      setBackendOnline(true);
      refreshHistory();
    } catch (error) {
      if (error.name === 'AbortError') {
        return;
      }
      setRequestError(error);
      if (error.unreachable) {
        setBackendOnline(false);
      }
    } finally {
      setCompiling(false);
    }
  }, [source, optimize, enabledPasses, runProgram, registers, refreshHistory]);

  // Ctrl/Cmd+Enter compiles from anywhere, including inside the editor.
  useEffect(() => {
    const onKeyDown = (event) => {
      if ((event.ctrlKey || event.metaKey) && event.key === 'Enter') {
        event.preventDefault();
        doCompile();
      }
    };
    window.addEventListener('keydown', onKeyDown);
    return () => window.removeEventListener('keydown', onKeyDown);
  }, [doCompile]);

  const diagnostics = result?.diagnostics ?? [];
  const errorCount = diagnostics.filter((d) => d.severity === 'error').length;
  const warningCount = diagnostics.filter((d) => d.severity === 'warning').length;

  const togglePass = (passId) => {
    setEnabledPasses((current) =>
      current.includes(passId)
        ? current.filter((candidate) => candidate !== passId)
        : [...current, passId],
    );
  };

  const jumpToLine = useCallback((line) => {
    if (typeof line === 'number' && line > 0) {
      setHighlightLine(line);
    }
  }, []);

  const loadExample = (example) => {
    setSelectedExample(example.id);
    setSource(example.source);
    setResult(null);
    setHighlightLine(null);
  };

  const tabCounts = useMemo(
    () => ({
      tokens: result?.tokens?.length ?? 0,
      tac: result?.tac?.length ?? 0,
      quads: result?.quadruples?.length ?? 0,
      triples: result?.triples?.length ?? 0,
      cfg: result?.cfg?.blocks?.length ?? 0,
      optimizer: result?.optimizationLog?.length ?? 0,
      target: result?.targetCode?.instructions?.length ?? 0,
      output: result?.execution?.output?.length ?? 0,
      symbols: result?.symbolTable?.symbols?.length ?? 0,
      history: history?.entries?.length ?? 0,
    }),
    [result, history],
  );

  // --- per-tab panel ------------------------------------------------------
  const activeMeta = TABS.find((tab) => tab.id === activeTab) ?? TABS[0];

  const renderTab = () => {
    if (!result && activeTab !== 'history') {
      return (
        <EmptyState title="Nothing compiled yet">
          Press <strong>Compile</strong> (or Ctrl+Enter) to run the program through every phase.
        </EmptyState>
      );
    }
    switch (activeTab) {
      case 'tokens':
        return <TokenTable tokens={result.tokens} onSelectLine={jumpToLine} />;
      case 'ast':
        return <AstTree ast={result.ast} onSelectLine={jumpToLine} />;
      case 'symbols':
        return <SymbolTableView symbolTable={result.symbolTable} onSelectLine={jumpToLine} />;
      case 'tac':
        return <TacView instructions={result.tac} onSelectLine={jumpToLine} />;
      case 'quads':
        return <QuadrupleView quadruples={result.quadruples} />;
      case 'triples':
        return <TripleView triples={result.triples} />;
      case 'cfg':
        return <CfgView cfg={result.cfg} />;
      case 'optimizer':
        return (
          <OptimizerDiff
            original={result.tac}
            optimized={result.optimizedTac}
            log={result.optimizationLog}
            stats={result.optimizationStats}
            appliedPasses={result.appliedPasses}
            optimizeEnabled={optimize}
          />
        );
      case 'target':
        return <TargetCode targetCode={result.targetCode} />;
      case 'output':
        return <OutputPanel result={result} />;
      case 'history':
        return (
          <HistoryView
            history={history}
            onLoad={(text) => {
              setSource(text);
              setResult(null);
            }}
          />
        );
      default:
        return null;
    }
  };

  // Text handed to the Copy / Download buttons for the active tab.
  const tabText = useCallback(() => {
    if (!result) return '';
    switch (activeTab) {
      case 'tokens':
        return (result.tokens ?? [])
          .map((t) => `${t.index}\t${t.category}\t${t.lexeme}\t${t.line}:${t.column}`)
          .join('\n');
      case 'ast':
        return JSON.stringify(result.ast, null, 2);
      case 'symbols':
        return JSON.stringify(result.symbolTable, null, 2);
      case 'tac':
        return result.tacText ?? '';
      case 'quads':
        return (result.quadruples ?? [])
          .map((q) => `${q.index}\t${q.op}\t${q.arg1}\t${q.arg2}\t${q.result}`)
          .join('\n');
      case 'triples':
        return (result.triples ?? [])
          .map((t) => `(${t.index})\t${t.op}\t${t.arg1}\t${t.arg2}`)
          .join('\n');
      case 'cfg':
        return JSON.stringify(result.cfg, null, 2);
      case 'optimizer':
        return `--- original ---\n${result.tacText ?? ''}\n--- optimized ---\n${
          result.optimizedTacText ?? ''
        }\n--- change log ---\n${(result.optimizationLog ?? [])
          .map(
            (c) =>
              `[${c.passDisplay} #${c.iteration}] ${c.before}${
                c.removed ? ' (removed)' : ` -> ${c.after}`
              }\n    ${c.explanation}`,
          )
          .join('\n')}`;
      case 'target':
        return result.targetCode?.text ?? '';
      case 'output':
        return (result.execution?.output ?? []).join('\n');
      case 'history':
        return JSON.stringify(history, null, 2);
      default:
        return '';
    }
  }, [activeTab, result, history]);

  const tabFilename = `edulang-${activeTab}.${
    ['ast', 'symbols', 'cfg', 'history'].includes(activeTab) ? 'json' : 'txt'
  }`;

  return (
    <div className="app">
      <header className="app-header">
        <div className="app-title">
          <Workflow size={18} color="var(--accent)" />
          <span>Educational Compiler</span>
          <span className="lang">EduLang</span>
        </div>

        <div className="spacer" />

        <div className="btn-group">
          <label className="toggle" title="Run the generated code on the virtual machine">
            <input
              type="checkbox"
              checked={runProgram}
              onChange={(event) => setRunProgram(event.target.checked)}
            />
            <Play size={13} /> Run program
          </label>
          <button
            type="button"
            className="btn primary"
            onClick={doCompile}
            disabled={compiling || !source.trim()}
            title="Compile (Ctrl+Enter)"
          >
            {compiling ? <span className="spinner" /> : <RefreshCw size={15} />}
            {compiling ? 'Compiling…' : 'Compile'}
          </button>
        </div>

        <div className="backend-status" title={health ? JSON.stringify(health.features) : ''}>
          <span
            className={`status-dot${
              backendOnline === true ? ' online' : backendOnline === false ? ' offline' : ''
            }`}
          />
          {backendOnline === true
            ? `backend ${health?.version ?? ''}`
            : backendOnline === false
              ? 'backend offline'
              : 'connecting…'}
        </div>
      </header>

      {requestError && (
        <div style={{ padding: '10px 14px 0' }}>
          <div className="banner error" role="alert">
            <AlertTriangle size={16} style={{ flex: 'none', marginTop: 1 }} />
            <div>
              <strong>{requestError.message}</strong>
              {requestError.hint && <div className="banner-hint">{requestError.hint}</div>}
            </div>
          </div>
        </div>
      )}

      <div className="app-body">
        {/* ------------------------------------------------- left column */}
        <div className="left-column">
          <Panel title="Source" icon={<FileCode2 size={15} />} grow flush bodyClass="editor-body"
                 copyText={() => source}
                 downloadText={() => source}
                 downloadName="program.edu">
            <div style={{ padding: 12, borderBottom: '1px solid var(--border)' }}>
              <ExamplePicker
                examples={examples}
                selectedId={selectedExample}
                onSelect={loadExample}
                disabled={compiling}
              />
            </div>
            <Editor
              value={source}
              onChange={(next) => {
                setSource(next);
                setSelectedExample('');
              }}
              diagnostics={diagnostics}
              highlightLine={highlightLine}
              onScrollToLine={jumpToLine}
              disabled={compiling}
            />
            <div className="editor-footer">
              <span>{source.split('\n').length} lines</span>
              <span>{source.length} chars</span>
              {errorCount > 0 && <span style={{ color: 'var(--error)' }}>{errorCount} error(s)</span>}
              {warningCount > 0 && (
                <span style={{ color: 'var(--warn)' }}>{warningCount} warning(s)</span>
              )}
              <span className="spacer" style={{ flex: 1 }} />
              <span>Tab indents &middot; Esc then Tab leaves</span>
            </div>
          </Panel>

          <Panel title="Options" icon={<Settings2 size={15} />}>
            <div className="toggle-row" style={{ marginBottom: 10 }}>
              <label className="toggle">
                <input
                  type="checkbox"
                  checked={optimize}
                  onChange={(event) => setOptimize(event.target.checked)}
                />
                Optimize
              </label>
              <span className="number-field">
                <label htmlFor="registers">Registers</label>
                <input
                  id="registers"
                  type="number"
                  min={1}
                  max={16}
                  value={registers}
                  onChange={(event) =>
                    setRegisters(Math.min(16, Math.max(1, Number(event.target.value) || 1)))
                  }
                />
              </span>
            </div>
            <div className="toggle-row">
              {PASSES.map((pass) => (
                <label className={`toggle${optimize ? '' : ' disabled'}`} key={pass.id}>
                  <input
                    type="checkbox"
                    disabled={!optimize}
                    checked={enabledPasses.includes(pass.id)}
                    onChange={() => togglePass(pass.id)}
                  />
                  {pass.label}
                </label>
              ))}
            </div>
          </Panel>

          <Panel
            title={`Diagnostics${
              diagnostics.length ? ` (${errorCount} errors, ${warningCount} warnings)` : ''
            }`}
            icon={<AlertTriangle size={15} />}
            flush
            copyText={() =>
              diagnostics
                .map(
                  (d) =>
                    `${d.line}:${d.column} ${d.severity} [${d.kind}] ${d.message}${
                      d.hint ? `\n    hint: ${d.hint}` : ''
                    }`,
                )
                .join('\n')
            }
            downloadText={() => JSON.stringify(diagnostics, null, 2)}
            downloadName="diagnostics.json"
          >
            {result ? (
              <ErrorPanel diagnostics={diagnostics} onSelectLine={jumpToLine} />
            ) : (
              <EmptyState>Compile to see lexical, syntax and semantic diagnostics.</EmptyState>
            )}
          </Panel>
        </div>

        {/* ------------------------------------------------ right column */}
        <div className="right-column">
          <Panel title="Pipeline" icon={<Binary size={15} />} flush fixed>
            <PipelineBar result={result} running={compiling} />
          </Panel>

          <section className="panel grow">
            <div className="tabs" role="tablist" aria-label="Compiler phase output">
              {TABS.map((tab) => (
                <button
                  type="button"
                  className="tab"
                  role="tab"
                  id={`tab-${tab.id}`}
                  aria-selected={activeTab === tab.id}
                  aria-controls={`tabpanel-${tab.id}`}
                  key={tab.id}
                  onClick={() => setActiveTab(tab.id)}
                >
                  {tab.icon}
                  {tab.label}
                  {tabCounts[tab.id] > 0 && <span className="count">{tabCounts[tab.id]}</span>}
                </button>
              ))}
            </div>

            <div className="panel-header">
              <div className="panel-title">
                {activeMeta.icon}
                <span>{activeMeta.label}</span>
              </div>
              <div className="spacer" />
              {activeTab === 'history' && (
                <button type="button" className="btn icon" onClick={refreshHistory} title="Refresh">
                  <RefreshCw size={15} />
                </button>
              )}
              <PanelActions getText={tabText} filename={tabFilename} />
            </div>

            <div
              className="panel-body flush"
              role="tabpanel"
              id={`tabpanel-${activeTab}`}
              aria-labelledby={`tab-${activeTab}`}
            >
              {renderTab()}
            </div>
          </section>
        </div>
      </div>
    </div>
  );
}

/** Copy + download for the active tab, kept out of the tab switch above. */
function PanelActions({ getText, filename }) {
  return (
    <>
      <CopyButton getText={getText} />
      <DownloadButton getText={getText} filename={filename} />
    </>
  );
}
