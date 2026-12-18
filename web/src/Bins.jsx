import { BinBuddy } from './BinBuddy.jsx';
import { LABELS, binMood } from './lib.js';

// One bin per Compartment. The liquid is the Fill level; the number says it exactly.
// While the Station is offline the bins doze, still holding the last level it reported.
export function Bins({ fill, fullAt, offline }) {
  return (
    <section className="bins">
      {LABELS.map(({ key, name }) => {
        const level = fill?.[key] ?? null;
        const awake = binMood(level, fullAt);
        const mood = offline && awake !== 'full' ? 'asleep' : awake;
        return (
          <div
            className="bin"
            key={key}
            data-kind={key}
            role="meter"
            aria-label={name}
            aria-valuemin={0}
            aria-valuemax={100}
            aria-valuenow={level ?? undefined}
          >
            <BinBuddy kind={key} level={level} mood={mood} />
            {mood === 'full' && <span className="bin-full">Đầy</span>}
            <div className="bin-name">{name}</div>
            <div className="bin-value">
              {level === null ? (
                '—'
              ) : (
                <>
                  {level}
                  <small>%</small>
                </>
              )}
            </div>
          </div>
        );
      })}
    </section>
  );
}
