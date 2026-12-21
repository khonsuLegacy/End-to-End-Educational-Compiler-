import { useCallback, useState } from 'react';
import { Check, Copy, Download } from 'lucide-react';

/**
 * Copy-to-clipboard button. Falls back to a hidden textarea + execCommand when
 * the Clipboard API is unavailable (it needs a secure context, which a plain
 * http://localhost page does not always provide).
 */
export function CopyButton({ getText, label = 'Copy' }) {
  const [copied, setCopied] = useState(false);

  const onCopy = useCallback(async () => {
    const text = typeof getText === 'function' ? getText() : String(getText ?? '');
    try {
      if (navigator.clipboard?.writeText) {
        await navigator.clipboard.writeText(text);
      } else {
        const area = document.createElement('textarea');
        area.value = text;
        area.setAttribute('readonly', '');
        area.style.position = 'fixed';
        area.style.opacity = '0';
        document.body.appendChild(area);
        area.select();
        document.execCommand('copy');
        document.body.removeChild(area);
      }
      setCopied(true);
      setTimeout(() => setCopied(false), 1400);
    } catch {
      setCopied(false);
    }
  }, [getText]);

  return (
    <button
      type="button"
      className="btn icon"
      onClick={onCopy}
      title={copied ? 'Copied' : label}
      aria-label={copied ? 'Copied' : label}
    >
      {copied ? <Check size={15} /> : <Copy size={15} />}
    </button>
  );
}

/** Downloads the given text (or JSON) as a file. */
export function DownloadButton({ getText, filename, label = 'Download' }) {
  const onDownload = useCallback(() => {
    const text = typeof getText === 'function' ? getText() : String(getText ?? '');
    const blob = new Blob([text], { type: 'text/plain;charset=utf-8' });
    const url = URL.createObjectURL(blob);
    const link = document.createElement('a');
    link.href = url;
    link.download = filename;
    document.body.appendChild(link);
    link.click();
    document.body.removeChild(link);
    URL.revokeObjectURL(url);
  }, [getText, filename]);

  return (
    <button
      type="button"
      className="btn icon"
      onClick={onDownload}
      title={label}
      aria-label={label}
    >
      <Download size={15} />
    </button>
  );
}

/**
 * A titled panel. `copyText` / `downloadText` are functions so the (possibly
 * large) serialization only happens when the button is actually pressed.
 */
export default function Panel({
  title,
  icon,
  actions,
  copyText,
  downloadText,
  downloadName = 'output.txt',
  children,
  grow = false,
  flush = false,
  fixed = false,
  bodyClass = '',
}) {
  return (
    <section className={`panel${grow ? ' grow' : ''}${fixed ? ' fixed' : ''}`}>
      <header className="panel-header">
        <div className="panel-title">
          {icon}
          <span>{title}</span>
        </div>
        <div className="spacer" />
        {actions}
        {copyText && <CopyButton getText={copyText} />}
        {downloadText && <DownloadButton getText={downloadText} filename={downloadName} />}
      </header>
      <div className={`panel-body${flush ? ' flush' : ''}${bodyClass ? ` ${bodyClass}` : ''}`}>
        {children}
      </div>
    </section>
  );
}

export function EmptyState({ title, children }) {
  return (
    <div className="empty-state">
      {title && <div className="empty-title">{title}</div>}
      {children}
    </div>
  );
}
