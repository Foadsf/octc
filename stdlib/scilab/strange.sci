function r = strange(x, orien)
  if argn(2) == 1 then r = max(x) - min(x); else r = max(x, orien) - min(x, orien); end
endfunction
