function y = sumsq (x, varargin)
  % sum of squares (of absolute values): sumsq (X, DIM | VECDIM | "all", OUTTYPE, NANFLAG)
  if (nargin < 1 || nargin > 4 || (nargin > 2 && ! all (cellfun (@ischar, varargin(2:end)))))
    error ("Octave:invalid-fun-call", ["Invalid call to sumsq.  Correct usage is:\n\n" ...
           " -- Y = sumsq (X)\n -- Y = sumsq (X, DIM)\n -- Y = sumsq (X, VECDIM)\n -- Y = sumsq (X, \"all\")\n" ...
           " -- Y = sumsq (..., OUTTYPE)\n -- Y = sumsq (..., NANFLAG)"]);
  end
  if (! (isnumeric (x) || islogical (x) || ischar (x)))
    error ("sumsq: wrong type argument '%s'", class (x));
  end
  vd = [];
  omitnan = false;
  out = "";
  for k = 1:numel (varargin)
    a = varargin{k};
    if (ischar (a) && any (strcmp (a, {"omitnan", "includenan"})))
      omitnan = strcmp (a, "omitnan");
    elseif (ischar (a) && any (strcmp (a, {"native", "double"})))
      out = a;
    else
      vd = __reduce_dims__ ("sumsq", x, a);
    end
  end
  cls = "";
  if (strcmp (out, "native") && ! ischar (x))
    cls = class (x);
  end
  if (! isfloat (x) || strcmp (out, "double"))
    x = double (x);
  end
  if (isreal (x))
    t = x .* x;
  else
    t = real (x) .^ 2 + imag (x) .^ 2;
  end
  if (omitnan)
    t(isnan (t)) = 0;
  end
  if (isempty (vd))
    y = sum (t);
  elseif (isscalar (vd))
    y = sum (t, vd);
  else
    [t, sz] = __merge_dims__ (t, vd);
    y = reshape (sum (t, 1), sz);
  end
  if (strcmp (cls, "logical"))
    y = y != 0;
  elseif (! isempty (cls))
    y = cast (y, cls);
  end
end
