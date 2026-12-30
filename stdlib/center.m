function y = center (x, varargin)
  % X minus its mean: center (X, DIM | VECDIM | "all", NANFLAG)
  if (nargin < 1 || nargin > 3)
    error ("Octave:invalid-fun-call", ["Invalid call to center.  Correct usage is:\n\n" ...
           " -- Y = center (X)\n -- Y = center (X, DIM)\n -- Y = center (X, VECDIM)\n" ...
           " -- Y = center (X, \"all\")\n -- Y = center (..., NANFLAG)"]);
  end
  if (! isnumeric (x))
    error ("center: X must be a numeric array");
  end
  vd = [];
  flag = "includenan";
  if (nargin > 1)
    a = varargin{1};
    if (ischar (a) && any (strcmpi (a, {"omitnan", "includenan"})))
      flag = lower (a);
    else
      if (nargin > 2)
        flag = varargin{2};
        if (! ischar (flag) || ! any (strcmpi (flag, {"omitnan", "includenan"})))
          error ("center: NANFLAG must be either 'omitnan' or 'includenan'");
        end
        flag = lower (flag);
      end
      vd = __mean_dims__ (x, a);
    end
  end
  if (isempty (x))
    y = x;
    return;
  end
  [t, sz] = __merge_dims__ (x, vd);
  y = x - reshape (mean (t, 1, flag), sz);
end
