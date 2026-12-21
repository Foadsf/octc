function [x, v] = %sci_lm(fun, x0)
  x = x0; v = %sci_feval1(fun, x); lam = 1e-3; n = size(x, "*");
  for it = 1:400
    J = numderivative(fun, x);
    A = J' * J; g = J' * v(:);
    if norm(g) <= 1e-15 then break; end
    ok = %f;
    while lam < 1e16
      D = diag(diag(A)); D(D == 0) = 0; s = max(max(diag(A)), 1e-300);
      d = -((A + lam * (D + 1e-12 * s * eye(n, n))) \ g);
      xn = x + matrix(d, size(x));
      vn = %sci_feval1(fun, xn);
      if and(~isnan(vn)) & sum(vn .^ 2) < sum(v .^ 2) then ok = %t; break; end
      lam = lam * 10;
    end
    if ~ok then break; end
    p = norm(d); q = sum(v .^ 2) - sum(vn .^ 2);
    x = xn; v = vn; lam = max(lam / 10, 1e-14);
    if p <= 1e-14 * max(norm(x(:)), 1) then break; end
  end
endfunction
