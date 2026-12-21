function [n, d] = rat(x, tol)
  // rational approximation by continued fractions
  if argn(2) < 2 then tol = 1e-6; end
  n = zeros(x); d = ones(x);
  for i = 1:size(x, "*")
    t = x(i); n0 = 1; d0 = 0; a = round(t); n1 = a; d1 = 1; f = t - a;
    while abs(x(i) - n1 / d1) > tol * abs(x(i)) & f <> 0
      t = 1 / f; a = round(t); f = t - a;
      q = n1; n1 = a * n1 + n0; n0 = q; q = d1; d1 = a * d1 + d0; d0 = q;
    end
    n(i) = n1 * sign(d1); d(i) = abs(d1);
  end
  if argn(1) < 2 then n = n ./ d; end
endfunction
