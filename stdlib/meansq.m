function y = meansq (x, varargin)
  % mean of the squares (of absolute values): meansq (X, DIM | VECDIM | "all", NANFLAG)
  if (nargin < 1 || nargin > 3)
    error ("Octave:invalid-fun-call", ["Invalid call to meansq.  Correct usage is:\n\n" ...
           " -- Y = meansq (X)\n -- Y = meansq (X, DIM)\n -- Y = meansq (X, VECDIM)\n" ...
           " -- Y = meansq (X, \"all\")\n -- Y = meansq (..., NANFLAG)"]);
  end
  if (! isnumeric (x))
    error ("meansq: X must be a numeric array");
  end
  s = sumsq (x, varargin{:});
  vd = [];
  if (nargin > 1)
    a = varargin{1};
    if (isnumeric (a) && any (a(:) != fix (a(:))))
      error ("conversion of %g to octave_idx_type value failed", a(find (a(:) != fix (a(:)), 1)));
    elseif (! any (strcmp (a, {"omitnan", "includenan"})))
      vd = __reduce_dims__ ("sumsq", x, a);
    end
  end
  if (nargin > 1 && any (strcmp (varargin, "omitnan")))
    [ok, sz] = __merge_dims__ (! isnan (x), vd);
    n = reshape (sum (ok, 1), sz);
  elseif (! isempty (vd))
    n = 1;
    for d = vd
      n *= size (x, d);
    end
  else
    n = size (x, [find(size (x) != 1, 1), 1](1));
  end
  y = s ./ n;
end
