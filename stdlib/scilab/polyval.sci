function y = polyval(p, x)
  y = zeros(x);
  for i = 1:size(p, "*"), y = y .* x + p(i); end
endfunction
