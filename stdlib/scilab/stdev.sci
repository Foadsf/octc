function [s, m] = stdev(x, orien, w)
  if argn(2) < 2 then orien = "*"; end
  if argn(2) < 3 then w = 0; end
  [s, m] = variance(x, orien, w);
  s = sqrt(s);
endfunction
