const ROWS = 6;
// Roughly matches the width of real values, so the table doesn't jump.
const COLUMN_WIDTHS = ['w-36', 'w-24', 'w-20', 'w-28', 'w-28'];

/** Placeholder rows shown while transactions load. */
const TransactionsSkeleton = () => (
  <div role="status">
    <span className="sr-only">Loading transactions...</span>
    <div aria-hidden="true" className="border motion-safe:animate-pulse overflow-hidden">
      <div className="h-9 bg-green-100" />
      {Array.from({ length: ROWS }, (_, row) => (
        <div key={row} className="flex justify-between gap-4 px-4 py-3 border-t">
          {COLUMN_WIDTHS.map((width, column) => (
            <div key={column} className={`h-4 rounded bg-slate-200 ${width}`} />
          ))}
        </div>
      ))}
    </div>
  </div>
);

export default TransactionsSkeleton;
