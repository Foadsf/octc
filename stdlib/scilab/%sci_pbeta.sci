function p = %sci_pbeta(x, a, b)
  // regularized incomplete beta function
  if x <= 0 then p = 0; return; end
  if x >= 1 then p = 1; return; end
  if x > (a + 1) / (a + b + 2) then p = 1 - %sci_pbeta(1 - x, b, a); return; end
  c = 1; d = 1 - (a + b) * x / (a + 1); d = 1 / d; h = d;
  for m = 1:2000
    u = m * (b - m) * x / ((a + 2 * m - 1) * (a + 2 * m));
    d = 1 / (1 + u * d); c = 1 + u / c; h = h * d * c;
    u = -(a + m) * (a + b + m) * x / ((a + 2 * m) * (a + 2 * m + 1));
    d = 1 / (1 + u * d); c = 1 + u / c; t = d * c; h = h * t;
    if abs(t - 1) < 1e-16 then break; end
  end
  p = h * exp(gammaln(a + b) - gammaln(a) - gammaln(b) + a * log(x) + b * log(1 - x)) / a;
endfunction
