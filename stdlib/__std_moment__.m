function [y, n] = __std_moment__ (name, x, dim, p)
  % Mean of ((X - mean) / std) .^ P along DIM without the NaN elements, and their number: skewness, kurtosis
  if (! isnumeric (x))
    error ("%s: X must be a numeric array", name);
  elseif (isinteger (x))
    error ("var: X must be a floating point numeric vector or matrix");
  end
  vd = [];
  if (! isequal (dim, "default"))
    if (isnumeric (dim) && (isempty (dim) || any (dim(:) != fix (dim(:)))))
      error ("mean: DIM must be a positive integer scalar or vector");
    end
    vd = __reduce_dims__ ("sum", x, dim);
  end
  [t, sz] = __merge_dims__ (full (x), vd);
  out = isnan (t);
  t(out) = 0;
  n = sum (! out, 1);
  t = t - sum (t, 1) ./ n;
  t(out) = 0;
  % centred twice, so that equal elements have a spread of exactly zero
  c = t - sum (t, 1) ./ n;
  c(out) = 0;
  v = sumsq (c, 1) ./ n;
  if (p == 4)
    y = sum (t .^ 4, 1) ./ (n .* v .^ 2);
  else
    y = sum (t .^ p, 1) ./ (n .* sqrt (v) .^ p);
  end
  y(v == 0) = NaN;
  y = reshape (y, sz);
  n = reshape (n, sz);
  if (issparse (x))
    y = sparse (y);
  end
end
