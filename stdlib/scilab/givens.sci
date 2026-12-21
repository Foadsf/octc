function [U, c] = givens(x, y)
  if argn(2) < 2 then y = x(2); x = x(1); end
  r = sqrt(abs(x) ^ 2 + abs(y) ^ 2);
  if y == 0 then U = eye(2, 2); c = [x; 0]; else U = [x', y'; -y, x] / r; c = [r; 0]; end
endfunction
