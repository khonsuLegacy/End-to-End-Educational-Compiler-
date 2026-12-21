import { useMemo } from 'react';

/**
 * Loads one of the backend's built-in sample programs. The list comes from
 * GET /api/examples, which is generated from backend/examples/*.edu at build
 * time, so the dropdown can never drift from the files on disk.
 */
export default function ExamplePicker({ examples = [], selectedId, onSelect, disabled = false }) {
  const selected = useMemo(
    () => examples.find((example) => example.id === selectedId),
    [examples, selectedId],
  );

  // Valid programs first, then the deliberately broken ones.
  const [working, broken] = useMemo(() => {
    const ok = [];
    const bad = [];
    for (const example of examples) {
      (example.id.includes('error') ? bad : ok).push(example);
    }
    return [ok, bad];
  }, [examples]);

  return (
    <div>
      <label className="sr-only" htmlFor="example-picker">
        Load an example program
      </label>
      <select
        id="example-picker"
        value={selectedId ?? ''}
        disabled={disabled || examples.length === 0}
        onChange={(event) => {
          const example = examples.find((candidate) => candidate.id === event.target.value);
          if (example) {
            onSelect(example);
          }
        }}
        style={{ width: '100%' }}
      >
        <option value="" disabled>
          {examples.length ? 'Load an example…' : 'Examples unavailable'}
        </option>
        {working.length > 0 && (
          <optgroup label="Programs that compile">
            {working.map((example) => (
              <option value={example.id} key={example.id}>
                {example.title}
              </option>
            ))}
          </optgroup>
        )}
        {broken.length > 0 && (
          <optgroup label="Programs with deliberate errors">
            {broken.map((example) => (
              <option value={example.id} key={example.id}>
                {example.title}
              </option>
            ))}
          </optgroup>
        )}
      </select>

      {selected?.description && <p className="example-description">{selected.description}</p>}
    </div>
  );
}
