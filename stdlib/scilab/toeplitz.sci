function t = toeplitz(c, r)
  if argn(2) < 2 then r = c; end
  m = size(c, "*"); n = size(r, "*"); t = zeros(m, n);
  for i = 1:m, for j = 1:n, if i >= j then t(i, j) = c(i - j + 1); else t(i, j) = r(j - i + 1); end; end; end
endfunction
