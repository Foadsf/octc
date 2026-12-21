function x = %sci_cdfinv(f, p, lo, hi)
  // solve f(x) = p for an increasing f by bisection
  while %sci_feval1(f, hi) < p, lo = hi; hi = 2 * hi; end
  for k = 1:200
    x = (lo + hi) / 2;
    if x == lo | x == hi then break; end
    if %sci_feval1(f, x) < p then lo = x; else hi = x; end
  end
endfunction
