function [r, q] = iqr (x, dim)
  % interquartile range and the quartiles: iqr (X, DIM | VECDIM | "all")
  if (nargin < 1)
    error ("Octave:invalid-fun-call", ["Invalid call to iqr.  Correct usage is:\n\n" ...
           " -- R = iqr (X)\n -- R = iqr (X, DIM)\n -- R = iqr (X, VECDIM)\n -- R = iqr (X, \"all\")\n" ...
           " -- [R, Q] = iqr (...)"]);
  end
  if (! isnumeric (x))
    error ("iqr: X must be a numeric array");
  end
  x = full (x);
  if (nargin < 2)
    if (isscalar (x))
      r = double (x - x);
      q = [x; x];
      if (isinteger (x))
        q = double (q);
      end
      return;
    elseif (isequal (size (x), [0, 0]))
      r = NaN;
      q = [NaN; NaN];
      return;
    end
    vd = find (size (x) != 1, 1);
  elseif (ischar (dim) && strcmpi (dim, "all"))
    x = x(:);
    vd = 1;
  elseif (! isnumeric (dim) || isempty (dim) || ! isvector (dim) || any (dim != fix (dim) | dim < 1))
    error ("iqr: DIM must be a positive integer scalar, vector, or 'all'");
  else
    vd = double (dim(:).');
    if (numel (unique (vd)) != numel (vd))
      error ("iqr: VECDIM must contain non-repeating positive integers");
    end
  end
  [t, sz] = __merge_dims__ (x, vd);
  if (isempty (t))
    q = NaN (2, columns (t));
  else
    q = quantile (t, [0.25; 0.75], 1);
  end
  r = reshape (q(2,:) - q(1,:), sz);
  % the two quartiles lie along the first of the dimensions
  nd = numel (sz);
  p = [vd(1), 1:vd(1)-1, vd(1)+1:nd];
  sz(vd(1)) = 2;
  q = ipermute (reshape (q, sz(p)), p);
end
