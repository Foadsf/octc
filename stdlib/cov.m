function c = cov (x, varargin)
  % covariance matrix: cov (X), cov (X, Y), cov (..., OPT), cov (..., NANFLAG)
  if (nargin < 1 || nargin > 4)
    error ("Octave:invalid-fun-call", ["Invalid call to cov.  Correct usage is:\n\n" ...
           " -- C = cov (X)\n -- C = cov (X, Y)\n -- C = cov (..., OPT)\n -- C = cov (..., NANFLAG)"]);
  end
  flag = "includenan";
  if (nargin > 1 && ischar (varargin{end}))
    flag = lower (varargin{end});
    if (! any (strcmp (flag, {"includenan", "omitrows", "partialrows"})))
      error ("cov: unknown NANFLAG parameter '%s'", varargin{end});
    end
    varargin(end) = [];
  end
  if (any (cellfun (@ischar, varargin)))
    error ("cov: NANFLAG parameter must be the last input");
  end
  if (! (isnumeric (x) || islogical (x)))
    error ("cov: X must be a numeric or logical vector or matrix");
  end
  opt = 0;
  args = numel (varargin);
  if (args == 1 && (isnumeric (varargin{1}) || islogical (varargin{1})) && isscalar (varargin{1})
      && (varargin{1} == 0 || varargin{1} == 1))
    opt = double (varargin{1});
    args = 0;
  end
  if (args > 0)
    y = varargin{1};
    if (! (isnumeric (y) || islogical (y)))
      error ("cov: Y must be a numeric or logical vector or matrix");
    elseif (numel (x) != numel (y))
      error ("cov: X and Y must have the same number of observations");
    end
    if (args > 1)
      opt = varargin{2};
      if (! (isnumeric (opt) || islogical (opt)) || ! isscalar (opt) || (opt != 0 && opt != 1))
        error ("cov: normalization parameter OPT must be 0 or 1");
      end
      opt = double (opt);
    end
    if (islogical (x))
      x = double (x);
    end
    x = [x(:), y(:)];
  elseif (ndims (x) > 2)
    error ("cov: X must be a 2-D matrix or vector");
  elseif (isrow (x) || isequal (size (x), [0, 0]))
    x = reshape (x, [], 1);
  end
  if (islogical (x))
    x = double (x);
  end
  n = rows (x);
  if (n == 1 && isinteger (x))
    c = zeros (columns (x), class (x));
    return;
  elseif (n > 1 && isinteger (x))
    error ("binary operator '*' not implemented for '%s matrix' by '%s matrix' operations", class (x), class (x));
  elseif (strcmp (flag, "partialrows") && any (isnan (x(:))))
    % each element from the rows in which both of its columns have a value
    m = columns (x);
    c = zeros (m, class (x));
    for i = 1:m
      for j = i:m
        k = ! (isnan (x(:,i)) | isnan (x(:,j)));
        p = __cov__ (x(k,[i, j]), opt);
        c(i,j) = p(1,2);
        c(j,i) = p(2,1);
      end
    end
    return;
  elseif (strcmp (flag, "omitrows"))
    x = x(! any (isnan (x), 2),:);
  end
  c = __cov__ (x, opt);
end
function c = __cov__ (x, opt)
  n = rows (x);
  if (n == 0)
    c = NaN (columns (x), class (x));
    return;
  end
  x = x - sum (x, 1) / n;
  c = x' * x;
  if (n > 1)
    c = c / (n - 1 + opt);
  end
end
