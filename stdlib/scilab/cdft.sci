function [r, q] = cdft(job, varargin)
  if job == "PQ" then
    t = varargin(1); n = varargin(2); r = zeros(t); q = zeros(t);
    for i = 1:size(t, "*")
      p = %sci_pbeta(n / (n + t(i) ^ 2), n / 2, 0.5) / 2;
      if t(i) > 0 then q(i) = p; r(i) = 1 - p; else r(i) = p; q(i) = 1 - p; end
    end
  elseif job == "T" then
    n = varargin(1); p = varargin(2); r = zeros(p);
    for i = 1:size(p, "*")
      if p(i) == 0.5 then continue; end
      s = 1; if p(i) < 0.5 then s = -1; end
      r(i) = s * %sci_cdfinv(list(%sci_tcdf, n), max(p(i), 1 - p(i)), 0, 1);
    end
  else
    error("cdft: only the ""PQ"" and ""T"" jobs are supported by octc");
  end
endfunction
