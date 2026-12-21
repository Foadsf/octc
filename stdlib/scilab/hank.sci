function h = hank(m, n, v)
  h = zeros(m, n);
  for i = 1:m, for j = 1:n, h(i, j) = v(i + j - 1); end; end
endfunction
