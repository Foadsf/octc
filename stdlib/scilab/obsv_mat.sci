function o = obsv_mat(a, c)
  if argn(2) == 1 then c = a.C; a = a.A; end
  o = c; p = c;
  for k = 2:size(a, 1), p = p * a; o = [o; p]; end
endfunction
