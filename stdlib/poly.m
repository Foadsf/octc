function y = poly (x)
  % POLY  Characteristic polynomial of a matrix, or polynomial with specified roots.
  if (nargin ~= 1)
    error ('poly: expected 1 input argument');
  end
  [m, n] = size (x);
  if (m == 0 && n == 0)
    y = 1;
    return;
  elseif (m == 1 || n == 1)
    v = double (x(:));
  elseif (m == n)
    v = eig (double (x));
  else
    error ('poly: argument must be a vector or a square matrix');
  end
  v = v(isfinite (v));
  k = numel (v);
  y = zeros (1, k + 1);
  y(1) = 1;
  for j = 1:k
    y(2:(j + 1)) = y(2:(j + 1)) - v(j) * y(1:j);
  end
  if (all (imag (v) == 0))
    y = real (y);
  end
end
