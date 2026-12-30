function y = kurtosis (x, flag, dim)
  % sample kurtosis: kurtosis (X, FLAG, DIM | VECDIM | "all"); FLAG = 0 corrects the bias
  if (nargin < 1)
    error ("Octave:invalid-fun-call", ["Invalid call to kurtosis.  Correct usage is:\n\n" ...
           " -- Y = kurtosis (X)\n -- Y = kurtosis (X, FLAG)\n -- Y = kurtosis (X, FLAG, DIM)\n" ...
           " -- Y = kurtosis (X, FLAG, VECDIM)\n -- Y = kurtosis (X, FLAG, \"all\")"]);
  end
  if (! isnumeric (x))
    error ("kurtosis: X must be a numeric array");
  end
  if (nargin < 2 || isempty (flag))
    flag = 1;
  elseif (! isscalar (flag) || (flag != 0 && flag != 1))
    error ("kurtosis: FLAG must be 0 or 1");
  end
  if (nargin < 3)
    dim = "default";
  end
  [y, n] = __std_moment__ ("kurtosis", x, dim, 4);
  if (flag == 0)
    y = 3 + (n - 1) ./ ((n - 2) .* (n - 3)) .* ((n + 1) .* y - 3 * (n - 1));
    y(n <= 3) = NaN;
  end
end
