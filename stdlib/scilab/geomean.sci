function m = geomean(x, orien)
  if argn(2) == 1 then m = prod(x) ^ (1 / size(x, "*")); else m = prod(x, orien) .^ (1 / size(x, orien)); end
endfunction
