function y = legendre(n, m, x, norm)
  if argn(2) < 4 then norm = "unnormalized"; end
  x = matrix(x, 1, -1); n = n(:); m = m(:);
  y = zeros(max(size(n, "*"), size(m, "*")), size(x, "*"));
  for k = 1:size(y, 1)
    nn = n(min(k, size(n, "*"))); mm = m(min(k, size(m, "*")));
    p = ones(x);
    for i = 1:mm, p = p .* (-(2 * i - 1) * sqrt(1 - x .^ 2)); end
    q = zeros(x);
    for l = mm+1:nn, t = ((2 * l - 1) * x .* p - (l + mm - 1) * q) / (l - mm); q = p; p = t; end
    if mm > nn then p = zeros(x); end
    if part(norm, 1:4) == "norm" then p = p * (-1) ^ mm * sqrt((nn + 0.5) * exp(gammaln(nn - mm + 1) - gammaln(nn + mm + 1))); end
    y(k, :) = p;
  end
endfunction
