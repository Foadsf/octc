function [x, iact, iter, f] = qp_solve(Q, p, C1, b, me)
  [x, lam, ok, it] = %sci_qp(full(Q), -p(:), -full(C1)', -b(:), me);
  if ~ok then error("qp_solve: The minimization problem has no solution."); end
  iact = find(lam <> 0)'; iter = [it; 0]; f = x' * Q * x / 2 - p(:)' * x;
endfunction
