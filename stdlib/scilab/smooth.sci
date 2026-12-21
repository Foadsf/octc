function p = smooth(ptd, pas)
  // spline through the points [x; y] sampled with step pas
  if argn(2) < 2 then pas = (max(ptd(1, :)) - min(ptd(1, :))) / 100; end
  x = ptd(1, :); y = ptd(2, :);
  xi = x(1):pas:x($);
  p = [xi; interp(xi, x, y, splin(x, y))];
endfunction
