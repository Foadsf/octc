function [p, q] = %sci_pgamma(x, a)
  // regularized incomplete gamma function and its complement
  if x <= 0 then p = 0; q = 1; return; end
  c = exp(a * log(x) - x - gammaln(a));
  if x < a + 1 then
    t = 1 / a; s = t; k = a;
    while abs(t) > 1e-17 * abs(s), k = k + 1; t = t * x / k; s = s + t; end
    p = s * c; q = 1 - p;
  else
    b = x + 1 - a; e = 1e300; d = 1 / b; h = d;
    for i = 1:1000
      an = -i * (i - a); b = b + 2; d = 1 / (an * d + b); e = b + an / e; t = d * e; h = h * t;
      if abs(t - 1) < 1e-16 then break; end
    end
    q = h * c; p = 1 - q;
  end
endfunction
