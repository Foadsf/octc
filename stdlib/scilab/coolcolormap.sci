function c = coolcolormap(n)
  t = (0:n - 1)' / max(n - 1, 1); c = [t, 1 - t, ones(n, 1)];
endfunction
