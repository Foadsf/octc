function s = nanmedian(x, o)
  if argn(2) < 2 then o = "*"; end
  function [a, b] = one(v)
    v = v(~isnan(v)); b = 0;
    if v == [] then a = %nan; else a = median(v); end
  endfunction
  s = %sci_alongdim(one, x, o);
endfunction
