function p = nextpow2 (x)
  % NEXTPOW2  Exponent of next higher power of 2: 2.^p >= abs(x).
  if (nargin ~= 1)
    error ('nextpow2: expected 1 input argument');
  end
  x = double (x);
  [f, p] = log2 (abs (x));
  p(f == 0.5) = p(f == 0.5) - 1;
  p(x == 0) = 0;
end
