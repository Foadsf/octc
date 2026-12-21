function [fopt, xopt, gopt] = leastsq(varargin)
  // [fopt, xopt] = leastsq([imp,] fun [, dfun], x0): minimum of sum(fun(x)^2)
  k = 1;
  if type(varargin(1)) == 1 then k = 2; end
  fun = varargin(k); k = k + 1;
  while type(varargin(k)) == 13 | type(varargin(k)) == 130 | type(varargin(k)) == 15 | type(varargin(k)) == 10, k = k + 1; end
  x = varargin(k);
  [x, v] = %sci_lm(fun, x);
  fopt = sum(v .^ 2); xopt = x;
  J = numderivative(fun, x);
  gopt = matrix(2 * J' * v(:), size(x));
endfunction
