function [z, mu, sigma] = zscore (x, opt, varargin)
  % (X - mean) / std: zscore (X, OPT, DIM | VECDIM | "all", NANFLAG)
  if (nargin < 1)
    error ("Octave:invalid-fun-call", ["Invalid call to zscore.  Correct usage is:\n\n" ...
           " -- Z = zscore (X)\n -- Z = zscore (X, OPT)\n -- Z = zscore (X, OPT, DIM)\n" ...
           " -- Z = zscore (X, OPT, VECDIM)\n -- Z = zscore (X, OPT, \"all\")\n" ...
           " -- Z = zscore (..., NANFLAG)\n -- [Z, MU, SIGMA] = zscore (...)"]);
  end
  if (! (isnumeric (x) || islogical (x)))
    error ("zscore: X must be a numeric or logical array");
  end
  if (nargin < 2 || isempty (opt))
    opt = 0;
  elseif (! isscalar (opt) || (opt != 0 && opt != 1))
    error ("zscore: normalization OPT must be empty, 0, or 1");
  elseif (! isnumeric (opt) || nargin > 4)
    error ("Octave:invalid-fun-call", "Invalid call to var");
  end
  if (isempty (x))
    z = mu = sigma = x;
    return;
  end
  if (islogical (x))
    error ("var: X must be a floating point numeric vector or matrix");
  end
  if (isinteger (x))
    x = double (x);
  end
  vd = [];
  flag = "includenan";
  isflag = @(a) ischar (a) && any (strcmpi (a, {"omitnan", "includenan"}));
  if (nargin > 3 && ! isflag (varargin{2}))
    error ("Octave:invalid-fun-call", "Invalid call to mean");
  elseif (nargin > 2 && isflag (varargin{end}))
    flag = lower (varargin{end});
  end
  if (nargin > 2 && ! isflag (varargin{1}))
    vd = __mean_dims__ (x, varargin{1});
  end
  [t, sz] = __merge_dims__ (x, vd);
  mu = mean (t, 1, flag);
  if (strcmp (flag, "omitnan"))
    n = sum (! isnan (t), 1);
    sigma = sqrt (sumsq (t - mu, 1, "omitnan") ./ (n - 1 + opt));
    sigma(n == 1) = 0 * mu(n == 1);
    sigma(n == 0) = NaN;
  elseif (isa (t, "single") && rows (t) > 1)
    sigma = sqrt (sumsq (t - mu, 1) ./ (rows (t) - 1 + opt));
  else
    sigma = std (t, opt, 1);
  end
  mu = reshape (mu, sz);
  sigma = reshape (sigma, sz);
  if (issparse (x))
    sigma = sparse (sigma);
  end
  s = sigma;
  s(s == 0) = 1;
  z = (x - mu) ./ s;
end
