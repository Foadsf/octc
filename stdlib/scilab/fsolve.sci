function [x, v, info] = fsolve(x0, fct, fjac, tol)
  // zero of a system of equations: Newton steps on a finite-difference or user Jacobian, damped by backtracking
  if argn(2) < 4 then tol = 1e-10; end
  hasjac = argn(2) >= 3;
  if hasjac then hasjac = type(fjac) == 13 | type(fjac) == 15 | type(fjac) == 130; end
  if argn(2) == 3 & ~hasjac then tol = fjac; end
  x = x0; info = 4;
  v = %sci_feval1(fct, x);
  for it = 1:400
    if hasjac then J = %sci_feval1(fjac, x); else J = numderivative(fct, x, [], 2); end
    if and(v == 0) then info = 1; break; end
    if size(J, 1) == size(J, 2) then
      if rcond(J) > 1e-15 then d = -(J \ v(:)); else d = -(pinv(J) * v(:)); end
    else
      d = -(pinv(J) * v(:));
    end
    n0 = norm(v(:)); t = 1; ok = %f;
    while t > 1e-10
      xn = x + matrix(t * d, size(x));
      vn = %sci_feval1(fct, xn);
      if and(~isnan(vn)) & norm(vn(:)) < n0 then ok = %t; break; end
      t = t / 2;
    end
    if ~ok then
      if norm(d) <= 1e-8 * max(norm(x(:)), 1) then info = 1; end
      break;
    end
    dx = norm(xn(:) - x(:)); x = xn; v = vn;
    if dx <= tol * 1e-3 * max(norm(x(:)), 1) then info = 1; break; end
  end
endfunction
