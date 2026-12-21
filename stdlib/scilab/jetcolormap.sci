function c = jetcolormap(n)
  x = (0:n - 1)' / max(n - 1, 1);
  c = [max(0, min(1, 1.5 - abs(4 * x - 3))), max(0, min(1, 1.5 - abs(4 * x - 2))), max(0, min(1, 1.5 - abs(4 * x - 1)))];
endfunction
