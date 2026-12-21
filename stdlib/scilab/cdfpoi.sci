function [r, q] = cdfpoi(job, s, mu)
  if job <> "PQ" then error("cdfpoi: only the ""PQ"" job is supported by octc"); end
  r = zeros(s); q = zeros(s);
  for i = 1:size(s, "*"), [q(i), r(i)] = %sci_pgamma(mu, s(i) + 1); end
endfunction
