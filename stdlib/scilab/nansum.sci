function s = nansum(x, o)
  if argn(2) < 2 then o = "*"; end
  function [a, b] = one(v)
    a = sum(v(~isnan(v))); b = 0;
  endfunction
  s = %sci_alongdim(one, x, o);
endfunction
