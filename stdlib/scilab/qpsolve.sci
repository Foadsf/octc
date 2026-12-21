function [x, iact, iter, f] = qpsolve(Q, p, C, b, ci, cs, me)
  p = p(:); b = b(:); n = size(p, "*"); m = size(b, "*");
  A = full(C); if A == [] then A = zeros(0, n); end
  bb = b; id = (1:m)';
  if ci <> [] then k = find(ci(:) > -1e300); if k <> [] then I = eye(n, n); A = [A; -I(k, :)]; bb = [bb; -matrix(ci(k), -1, 1)]; id = [id; m + k(:)]; end, end
  if cs <> [] then k = find(cs(:) < 1e300); if k <> [] then I = eye(n, n); A = [A; I(k, :)]; bb = [bb; matrix(cs(k), -1, 1)]; id = [id; m + n + k(:)]; end, end
  [x, lam, ok, it] = %sci_qp(full(Q), p, A, bb, me);
  if ~ok then error("qpsolve: The minimization problem has no solution."); end
  iact = id(find(lam <> 0)); iter = [it; 0]; f = x' * Q * x / 2 + p' * x;
endfunction
