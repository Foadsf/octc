function [a, b, sig] = reglin(x, y)
  // y = a * x + b in the least-squares sense; the observations are the columns
  n = size(x, 2);
  xm = mean(x, "c"); ym = mean(y, "c");
  dx = x - xm * ones(1, n); dy = y - ym * ones(1, n);
  a = (dy * dx') / (dx * dx');
  b = ym - a * xm;
  if argn(1) > 2 then sig = stdev(y - a * x - b * ones(1, n)); end
endfunction
