function y = %sci_besselm(kind, alpha, x)
  // a scalar order or argument expands; an order row and an argument column give a table
  if size(alpha, 1) == 1 & size(x, 2) == 1 & size(alpha, "*") > 1 & size(x, "*") > 1 then
    a = ones(x) * alpha; b = x * ones(alpha);
  elseif size(alpha, "*") == 1 then a = alpha * ones(x); b = x;
  else a = alpha; b = x;
    if size(x, "*") == 1 then b = x * ones(alpha); end
  end
  y = zeros(a);
  for k = 1:size(a, "*"), y(k) = %sci_bessel(kind, a(k), b(k)); end
endfunction
