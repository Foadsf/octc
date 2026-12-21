function A = companion(p)
  c = coeff(p); n = degree(p); c = c / c($);
  A = [-c(n:-1:1); eye(n - 1, n)];
endfunction
