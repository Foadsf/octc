function [x, lagr, info] = qld(Q, p, C, b, ci, cs, me, tol)
  p = p(:); b = b(:); n = size(p, "*"); m = size(b, "*"); I = eye(n, n);
  A = [full(C)]; if A == [] then A = zeros(0, n); end
  if ci == [] then ci = -1e10 * ones(n, 1); end
  if cs == [] then cs = 1e10 * ones(n, 1); end
  [x, lam, ok] = %sci_qp(full(Q), p, [A; -I; I], [b; -ci(:); cs(:)], me);
  info = 0; if ~ok then info = 10; end
  lagr = lam;
endfunction
