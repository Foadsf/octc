function c = hotcolormap(n)
  p = int(3 / 8 * n); t = (1:n)';
  c = [min(t / p, 1), max(0, min((t - p) / p, 1)), max(0, (t - 2 * p) / (n - 2 * p))];
endfunction
