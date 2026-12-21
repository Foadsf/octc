function subplot(m, n, p)
  if argn(2) == 1 then p = modulo(m, 10); n = modulo(floor(m / 10), 10); m = floor(m / 100); end
  %gui_subplot(m, n, p);
endfunction
