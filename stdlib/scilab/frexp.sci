function [f, e] = frexp(x)
  f = x; e = zeros(x);
  k = find(x <> 0 & ~isnan(x) & ~isinf(x));
  if k <> [] then
    n = floor(log2(abs(x(k)))) + 1;
    g = x(k) ./ 2 .^ n;
    big = abs(g) >= 1; n = n + bool2s(big);
    small = abs(g) < 0.5; n = n - bool2s(small);
    e(k) = n; f(k) = x(k) ./ 2 .^ n;
  end
endfunction
