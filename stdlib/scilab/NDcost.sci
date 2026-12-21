function [f, g, ind] = NDcost(x, ind, fun, varargin)
  // cost with a finite-difference gradient, for optim(list(NDcost, f, ...), x0)
  f = fun(x, varargin(:));
  g = matrix(numderivative(list(fun, varargin(:)), x), size(x));
endfunction
