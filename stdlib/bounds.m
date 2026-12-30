function [s, l] = bounds (x, varargin)
  % smallest and largest element: bounds (X, DIM | VECDIM | "all", NANFLAG)
  if (nargin < 1 || nargin > 3)
    error ("Octave:invalid-fun-call", ["Invalid call to bounds.  Correct usage is:\n\n" ...
           " -- [S, L] = bounds (X)\n -- [S, L] = bounds (X, DIM)\n -- [S, L] = bounds (X, VECDIM)\n" ...
           " -- [S, L] = bounds (X, \"all\")\n -- [S, L] = bounds (..., NANFLAG)"]);
  end
  if (! isnumeric (x))
    error ("bounds: X must be a numeric array");
  end
  if (nargin > 2 && ! ischar (varargin{2}))
    error ("Octave:invalid-fun-call", "Invalid call to min");
  end
  vd = [];
  includenan = false;
  for k = 1:numel (varargin)
    a = varargin{k};
    if (ischar (a) && any (strcmp (a, {"omitnan", "includenan"})))
      includenan = strcmp (a, "includenan");
    else
      vd = __reduce_dims__ ("min", x, a);
    end
  end
  if (isempty (vd))
    s = min (x);
    l = max (x);
  elseif (isscalar (vd))
    s = min (x, [], vd);
    l = max (x, [], vd);
  else
    [t, sz] = __merge_dims__ (x, vd);
    s = reshape (min (t, [], 1), sz);
    l = reshape (max (t, [], 1), sz);
  end
  if (includenan && ! isempty (s) && isfloat (x))
    [bad, sz] = __merge_dims__ (isnan (x), vd);
    bad = reshape (any (bad, 1), sz);
    s(bad) = NaN;
    l(bad) = NaN;
  end
end
