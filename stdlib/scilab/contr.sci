function [n, U] = contr(A, B, tol)
  if argn(2) < 3 then tol = 1e-10 * max(norm(A, 1), 1) * max(norm(B, 1), 1); end
  M = B; T = B;
  for k = 2:size(A, 1), T = A * T; M = [M T]; end
  [U, s] = svd(M); n = sum(diag(s) > tol);
endfunction
