function c = cov(x, y, nrm)
  // covariance matrix; the columns are the variables
  if argn(2) < 3 then nrm = 0; end
  if argn(2) >= 2 then
    if size(y, "*") == size(x, "*") & size(x, "*") > 1 then x = [x(:), y(:)]; else nrm = y; end
  end
  if size(x, 1) == 1 then x = x(:); end
  n = size(x, 1);
  d = x - ones(n, 1) * mean(x, "r");
  if nrm == 0 then c = d' * d / (n - 1); else c = d' * d / n; end
endfunction
