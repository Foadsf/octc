function c = cont_mat(a, b)
  if argn(2) == 1 then b = a.B; a = a.A; end
  c = b; p = b;
  for k = 2:size(a, 1), p = a * p; c = [c, p]; end
endfunction
