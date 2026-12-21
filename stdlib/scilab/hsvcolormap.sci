function c = hsvcolormap(n)
  h = (0:n - 1)' / max(n, 1) * 6; c = [max(0, min(abs(h - 3) - 1, 1)), max(0, min(2 - abs(h - 2), 1)), max(0, min(2 - abs(h - 4), 1))];
endfunction
