function v = inttrap(x, s)
  if argn(2) < 2 then s = x; x = 1:size(s, "*"); end
  n = size(s, "*");
  x = matrix(x, 1, -1); s = matrix(s, 1, -1);
  v = sum((x(2:n) - x(1:n-1)) .* (s(2:n) + s(1:n-1))) / 2;
endfunction
