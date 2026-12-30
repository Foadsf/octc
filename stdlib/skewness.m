function y = skewness (x, flag, dim)
  % sample skewness: skewness (X, FLAG, DIM | VECDIM | "all"); FLAG = 0 corrects the bias
  if (nargin < 1)
    error ("Octave:invalid-fun-call", ["Invalid call to skewness.  Correct usage is:\n\n" ...
           " -- Y = skewness (X)\n -- Y = skewness (X, FLAG)\n -- Y = skewness (X, FLAG, DIM)\n" ...
           " -- Y = skewness (X, FLAG, VECDIM)\n -- Y = skewness (X, FLAG, \"all\")"]);
  end
  if (! isnumeric (x))
    error ("skewness: X must be a numeric array");
  end
  if (nargin < 2 || isempty (flag))
    flag = 1;
  elseif (! isscalar (flag) || (flag != 0 && flag != 1))
    error ("skewness: FLAG must be 0 or 1");
  end
  if (nargin < 3)
    dim = "default";
  end
  [y, n] = __std_moment__ ("skewness", x, dim, 3);
  if (flag == 0)
    y = y .* sqrt (n .* (n - 1)) ./ (n - 2);
    y(n <= 2) = NaN;
  end
end
