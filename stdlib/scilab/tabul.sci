function m = tabul(x, order)
  // values and their numbers of occurrences
  if argn(2) < 2 then order = "d"; end
  [u, k, kk, nb] = unique(x(:));
  if order == "d" then u = u($:-1:1); nb = nb($:-1:1); end
  if type(x) == 10 then m = list(u, nb); else m = [u, nb]; end
endfunction
