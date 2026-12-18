// Sort events in the chosen period: how many, and why some were rejected.
export function Summary({ stats }) {
  const numbers = stats
    ? [
        ['Tổng', stats.total],
        ['Đã phân loại', stats.sorted],
        ['Ngăn đầy', stats.rejectedByReason.full],
        ['Không nhận diện', stats.rejectedByReason.no_label],
      ]
    : [];
  return (
    <section className="card">
      <h2>Lượt</h2>
      <dl className="numbers">
        {numbers.map(([label, value]) => (
          <div key={label}>
            <dt>{label}</dt>
            <dd>{value}</dd>
          </div>
        ))}
      </dl>
    </section>
  );
}
