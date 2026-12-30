import { Loader2 } from 'lucide-react';

/** Full-screen loader shown while a page's code is downloading. */
const PageLoader = () => (
  <div role="status" className="min-h-screen flex flex-col items-center justify-center gap-3 bg-slate-50">
    <Loader2 className="w-8 h-8 text-green-600 animate-spin" aria-hidden="true" />
    <span className="text-sm font-medium text-slate-500">Loading...</span>
  </div>
);

export default PageLoader;
