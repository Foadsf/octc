function r = resize_matrix(m, nr, nc)
  if argn(2) == 2 then nc = nr(2); nr = nr(1); end
  if nr < 0 then nr = size(m, 1); end
  if nc < 0 then nc = size(m, 2); end
  if type(m) == 10 then r = emptystr(nr, nc); else r = zeros(nr, nc); end
  a = min(nr, size(m, 1)); b = min(nc, size(m, 2));
  r(1:a, 1:b) = m(1:a, 1:b);
endfunction
