function m = meanf(val, fre, o)
  if argn(2) < 3 then m = sum(val .* fre) / sum(fre); else m = sum(val .* fre, o) ./ sum(fre, o); end
endfunction
