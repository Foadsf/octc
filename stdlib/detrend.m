function y = detrend (x, p)
  % X minus the polynomial of degree P (default 1) fitted to each column
  if (nargin < 1)
    error ("Octave:invalid-fun-call", "Invalid call to detrend.  Correct usage is:\n\n -- Y = detrend (X, P)");
  end
  if (! isnumeric (x) || ndims (x) > 2)
    error ("detrend: X must be a numeric vector or matrix");
  end
  if (nargin < 2)
    p = 1;
  elseif (ischar (p) && strcmpi (p, "constant"))
    p = 0;
  elseif (ischar (p) && strcmpi (p, "linear"))
    p = 1;
  elseif (! isscalar (p) || iscell (p) || ! (p >= 0) || p != fix (p) || isinf (p))
    error ('detrend: P must be "constant", "linear", or a positive integer');
  end
  if (isempty (x))
    y = x;
    return;
  end
  if (isinteger (x))
    kind = {"scalar", "matrix"}{2 - isscalar (x)};
    error ("binary operator '\\' not implemented for 'matrix' by '%s %s' operations", class (x), kind);
  end
  row = isrow (x);
  if (row)
    x = x.';
  end
  b = (1:rows (x)).' .^ (0:double (p));
  y = full (x) - b * (b \ full (x));
  if (row)
    y = y.';
  end
end
