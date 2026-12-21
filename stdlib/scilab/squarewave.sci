function y = squarewave(t, pr)
  if argn(2) < 2 then pr = 50; end
  y = -ones(t); u = pmodulo(t, 2 * %pi);
  y(u < 2 * %pi * pr / 100) = 1;
endfunction
