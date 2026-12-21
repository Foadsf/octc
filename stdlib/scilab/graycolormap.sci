function c = graycolormap(n)
  c = (0:n - 1)' / max(n - 1, 1) * ones(1, 3);
endfunction
