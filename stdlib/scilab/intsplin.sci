function v = intsplin(x, s)
  // integral of the not-a-knot spline through the points
  if argn(2) < 2 then s = x; x = 1:size(s, "*"); end
  x = matrix(x, 1, -1); s = matrix(s, 1, -1); n = size(x, 2);
  d = matrix(splin(x, s), 1, -1);
  h = x(2:n) - x(1:n-1);
  v = sum(h .* (s(1:n-1) + s(2:n)) / 2 + h .^ 2 .* (d(1:n-1) - d(2:n)) / 12);
endfunction
