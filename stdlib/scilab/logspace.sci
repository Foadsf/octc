function y = logspace(a, b, n)
  if argn(2) < 3 then n = 50; end
  y = 10 .^ linspace(a, b, n);
endfunction
