function m = harmean(x, orien)
  if argn(2) == 1 then m = size(x, "*") / sum(1 ./ x); else m = size(x, orien) ./ sum(1 ./ x, orien); end
endfunction
