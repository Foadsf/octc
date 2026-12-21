function [x, v, info] = lsqrsolve(x0, fct, m, varargin)
  // least squares by Levenberg-Marquardt; fct(x, m) returns the m residuals
  deff_f = list(%sci_lsqfct, fct, m);
  [x, v] = %sci_lm(deff_f, x0);
  info = 1;
endfunction
