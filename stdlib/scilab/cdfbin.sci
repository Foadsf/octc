function [r, q] = cdfbin(job, s, n, pr, ompr)
  if job <> "PQ" then error("cdfbin: only the ""PQ"" job is supported by octc"); end
  r = zeros(s);
  for i = 1:size(s, "*"), if s(i) >= n then r(i) = 1; else r(i) = 1 - %sci_pbeta(pr, s(i) + 1, n - s(i)); end; end
  q = 1 - r;
endfunction
