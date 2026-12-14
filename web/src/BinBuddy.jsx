// A Compartment drawn as a little bin with a face. The liquid inside is the Fill level;
// the face is only decoration on top of it: happy, calm, worried, stuffed (Full) or asleep
// (no reading). All colours come from CSS variables set per `data-kind`.
import { useId } from 'react';

const BODY = 'M20 50 Q20 44 26 44 L94 44 Q100 44 100 50 L94 124 Q93 136 81 136 L39 136 Q27 136 26 124 Z';
const TOP = 44;
const BOTTOM = 136;

function Eyes({ mood }) {
  if (mood === 'asleep') {
    return (
      <>
        <path className="buddy-line" d="M40 78 q6 5 12 0" />
        <path className="buddy-line" d="M68 78 q6 5 12 0" />
      </>
    );
  }
  if (mood === 'full') {
    return (
      <>
        <path className="buddy-line" d="M41 73 l9 5 l-9 5" />
        <path className="buddy-line" d="M79 73 l-9 5 l9 5" />
      </>
    );
  }
  return (
    <g className="buddy-eyes">
      {[46, 74].map((x) => (
        <g key={x}>
          <circle className="buddy-eye" cx={x} cy="78" r="6.4" />
          <circle className="buddy-pupil" cx={x + 0.8} cy="79" r="3.5" />
          <circle className="buddy-glint" cx={x + 2.2} cy="77.3" r="1.3" />
        </g>
      ))}
    </g>
  );
}

const MOUTH = {
  happy: <path className="buddy-line" d="M51 88 q9 9 18 0" />,
  calm: <path className="buddy-line" d="M54 90 q6 4 12 0" />,
  worried: <circle className="buddy-line" cx="60" cy="91" r="3" />,
  full: <path className="buddy-line" d="M50 91 q5 -5 10 0 t10 0" />,
  asleep: <circle className="buddy-line" cx="60" cy="91" r="2.2" />,
};

// What sits on the lid tells the three apart without colour: a sprout, a loop arrow, a bag knot.
function Topper({ kind }) {
  if (kind === 'organic') {
    return (
      <g className="buddy-topper">
        <path className="buddy-stem" d="M60 32 q-1 -8 0 -15" />
        <path className="buddy-leaf" d="M60 18 q-12 -9 -17 1 q10 7 17 -1 z" />
        <path className="buddy-leaf" d="M60 18 q12 -9 17 1 q-10 7 -17 -1 z" />
      </g>
    );
  }
  if (kind === 'recyclable') {
    return (
      <g className="buddy-topper">
        <path className="buddy-stem" d="M53.5 24 a8 8 0 1 1 6.5 4" />
        <path className="buddy-arrow" d="M49 20.5 l8.5 -1 l-3 8 z" />
      </g>
    );
  }
  return (
    <g className="buddy-topper">
      <path className="buddy-leaf" d="M60 31 q-11 -16 -15 -7 q1 6 15 7 z" />
      <path className="buddy-leaf" d="M60 31 q11 -16 15 -7 q-1 6 -15 7 z" />
      <circle className="buddy-knot" cx="60" cy="29" r="4" />
    </g>
  );
}

export function BinBuddy({ kind, level, mood }) {
  const clip = useId();
  // y of the liquid surface inside the body; an empty or unread bin shows none.
  const surface = level ? BOTTOM - (Math.min(level, 100) / 100) * (BOTTOM - TOP) : BOTTOM + 12;
  return (
    <svg className="buddy" data-kind={kind} data-mood={mood} viewBox="0 0 120 150" aria-hidden="true">
      <ellipse className="buddy-shadow" cx="60" cy="143" rx="34" ry="5" />
      <g className="buddy-bob">
        <rect className="buddy-foot" x="38" y="132" width="14" height="10" rx="5" />
        <rect className="buddy-foot" x="68" y="132" width="14" height="10" rx="5" />
        <path className="buddy-body" d={BODY} />
        <clipPath id={clip}>
          <path d={BODY} />
        </clipPath>
        <g clipPath={`url(#${clip})`}>
          <g className="buddy-level" style={{ transform: `translateY(${surface}px)` }}>
            <path className="buddy-wave" d="M-60 0 q15 -7 30 0 t30 0 t30 0 t30 0 t30 0 t30 0 t30 0 t30 0 V120 H-60 Z" />
          </g>
          <path className="buddy-shine" d="M31 56 Q29 92 35 122" />
        </g>
        <path className="buddy-outline" d={BODY} />
        <ellipse className="buddy-cheek" cx="36" cy="89" rx="6.5" ry="4" />
        <ellipse className="buddy-cheek" cx="84" cy="89" rx="6.5" ry="4" />
        <Eyes mood={mood} />
        {MOUTH[mood]}
        {mood === 'worried' && <path className="buddy-sweat" d="M91 60 q5 8 0 10 q-5 -2 0 -10 z" />}
        {mood === 'asleep' && (
          <g className="buddy-zzz">
            <text x="86" y="64">z</text>
            <text x="94" y="52">z</text>
          </g>
        )}
        <g className="buddy-lid">
          <Topper kind={kind} />
          <rect className="buddy-lid-top" x="12" y="30" width="96" height="16" rx="8" />
        </g>
      </g>
    </svg>
  );
}
