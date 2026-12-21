function y = nthroot(x, n)
  y = sign(x) .* abs(x) .^ (1 ./ n);
  c = y - (y .^ n - x) ./ (n .* y .^ (n - 1)); // one Newton step makes exact roots exact
  k = find(x <> 0 & abs(x) < %inf);
  y(k) = c(k);
endfunction
