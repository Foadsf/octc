function X = sylv(A, B, C, flag)
  // A*X + X*B = C ("c") or A*X*B + X = C ("d")
  n = size(A, 1); m = size(B, 1);
  if argn(2) < 4 | flag == "c" then M = eye(m, m) .*. A + B.' .*. eye(n, n); else M = B.' .*. A + eye(n * m, n * m); end
  X = matrix(M \ C(:), n, m);
endfunction
