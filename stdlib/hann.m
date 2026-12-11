function w = hann (L, sflag)
  % HANN  Hann (raised cosine) window.
  %   w = hann(L) returns an L-point symmetric Hann window as a column vector.
  %   w = hann(L, 'symmetric') or hann(L, 'periodic').
  if (nargin < 1 || nargin > 2)
    error ('hann: expected 1 or 2 arguments');
  end
  if (nargin < 2)
    sflag = 'symmetric';
  end
  L = double (L);
  if (~isscalar (L) || L < 0 || L ~= floor (L))
    error ('hann: L must be a non-negative integer');
  end
  if (L == 0)
    w = zeros (0, 1);
    return;
  end
  if (L == 1)
    w = 1;
    return;
  end
  if (strcmpi (sflag, 'periodic'))
    n = (0:(L - 1)).';
    w = 0.5 * (1 - cos (2 * pi * n / L));
  elseif (strcmpi (sflag, 'symmetric'))
    n = (0:(L - 1)).';
    w = 0.5 * (1 - cos (2 * pi * n / (L - 1)));
  else
    error ('hann: unknown window sampling option ''%s''', sflag);
  end
end
