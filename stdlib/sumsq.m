function y = sumsq (x, dim)
  % sum of squares (of absolute values) along DIM
  if (nargin < 1)
    print_usage ();
  end
  cls = "";
  if (nargin > 1 && ischar (dim))
    if (strcmp (dim, "native") && ! islogical (x))
      cls = class (x);
    end
    t = double (x);
    y = sum (real (t) .^ 2 + imag (t) .^ 2);
    if (! isempty (cls))
      y = cast (y, cls);
    end
    return;
  end
  if (isinteger (x))
    x = double (x);
  end
  if (isreal (x))
    t = x .* x;
  else
    t = real (x) .^ 2 + imag (x) .^ 2;
  end
  if (nargin < 2)
    y = sum (t);
  else
    y = sum (t, dim);
  end
end
