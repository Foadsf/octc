function y = sumsq (x, dim)
  % sum of squares (of absolute values) along DIM
  if (nargin < 1)
    print_usage ();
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
