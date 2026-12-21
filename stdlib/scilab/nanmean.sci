function s = nanmean(x, o)
  if argn(2) < 2 then o = "*"; end
  function [a, b] = one(v)
    v = v(~isnan(v)); b = 0;
    if v == [] then a = %nan; else a = sum(v) / size(v, "*"); end
  endfunction
  s = %sci_alongdim(one, x, o);
endfunction
