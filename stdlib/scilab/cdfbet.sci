function [r, q] = cdfbet(job, x, y, a, b)
  if job <> "PQ" then error("cdfbet: only the ""PQ"" job is supported by octc"); end
  r = zeros(x);
  for i = 1:size(x, "*"), r(i) = %sci_pbeta(x(i), a, b); end
  q = 1 - r;
endfunction
